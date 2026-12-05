#include "borba/tui/canvas.hpp"

#include <algorithm>

#include "borba/core/text.hpp"

namespace borba::tui {

namespace {

constexpr std::string_view TOP_LEFT = "┌";
constexpr std::string_view TOP_RIGHT = "┐";
constexpr std::string_view BOTTOM_LEFT = "└";
constexpr std::string_view BOTTOM_RIGHT = "┘";
constexpr std::string_view HORIZONTAL = "─";
constexpr std::string_view VERTICAL = "│";
constexpr std::uint16_t PERCENT_SCALE = 100;
constexpr std::uint16_t BORDER = 1;

} // namespace

std::size_t Line::width() const {
    std::size_t total = 0;
    for (const Span& span : spans) {
        total += core::display_width(span.text);
    }
    return total;
}

std::string Line::text() const {
    std::string joined;
    for (const Span& span : spans) {
        joined += span.text;
    }
    return joined;
}

Rect Rect::shrunk(std::uint16_t horizontal, std::uint16_t vertical) const noexcept {
    const auto twice_horizontal = static_cast<std::uint32_t>(horizontal) * 2U;
    const auto twice_vertical = static_cast<std::uint32_t>(vertical) * 2U;
    if (twice_horizontal >= width || twice_vertical >= height) {
        return {
            static_cast<std::uint16_t>(x + std::min(horizontal, width)),
            static_cast<std::uint16_t>(y + std::min(vertical, height)),
            0,
            0};
    }
    return {
        static_cast<std::uint16_t>(x + horizontal),
        static_cast<std::uint16_t>(y + vertical),
        static_cast<std::uint16_t>(width - twice_horizontal),
        static_cast<std::uint16_t>(height - twice_vertical),
    };
}

std::vector<Rect>
split(Direction direction, const std::vector<Constraint>& constraints, Rect area) {
    const std::uint16_t total = direction == Direction::Vertical ? area.height : area.width;

    std::vector<std::uint16_t> sizes(constraints.size(), 0);
    std::uint32_t remaining = total;
    std::size_t flexible = 0;
    for (std::size_t index = 0; index < constraints.size(); ++index) {
        const Constraint& constraint = constraints[index];
        if (constraint.kind == Constraint::Kind::Min) {
            ++flexible;
            continue;
        }
        const std::uint32_t wanted =
            constraint.kind == Constraint::Kind::Length
                ? constraint.value
                : static_cast<std::uint32_t>(total) * constraint.value / PERCENT_SCALE;
        const std::uint32_t given = std::min(wanted, remaining);
        sizes[index] = static_cast<std::uint16_t>(given);
        remaining -= given;
    }
    if (flexible > 0) {
        // Each flexible part first gets its minimum while room lasts, then they share the rest.
        for (std::size_t index = 0; index < constraints.size(); ++index) {
            if (constraints[index].kind != Constraint::Kind::Min) {
                continue;
            }
            const std::uint32_t given =
                std::min<std::uint32_t>(constraints[index].value, remaining);
            sizes[index] = static_cast<std::uint16_t>(given);
            remaining -= given;
        }
        std::size_t served = 0;
        for (std::size_t index = 0; index < constraints.size(); ++index) {
            if (constraints[index].kind != Constraint::Kind::Min) {
                continue;
            }
            const std::size_t left_to_serve = flexible - served;
            if (left_to_serve == 0) {
                break;
            }
            const auto extra = static_cast<std::uint32_t>(remaining / left_to_serve);
            sizes[index] = static_cast<std::uint16_t>(sizes[index] + extra);
            remaining -= extra;
            ++served;
        }
    }

    std::vector<Rect> parts;
    parts.reserve(constraints.size());
    std::uint16_t offset = 0;
    for (const std::uint16_t size : sizes) {
        if (direction == Direction::Vertical) {
            parts.push_back(
                {area.x, static_cast<std::uint16_t>(area.y + offset), area.width, size});
        } else {
            parts.push_back(
                {static_cast<std::uint16_t>(area.x + offset), area.y, size, area.height});
        }
        offset = static_cast<std::uint16_t>(offset + size);
    }
    return parts;
}

Canvas::Canvas(std::uint16_t width, std::uint16_t height)
    : width_(width)
    , height_(height)
    , cells_(static_cast<std::size_t>(width) * height) {}

Cell* Canvas::at(std::uint16_t column, std::uint16_t row) noexcept {
    if (column >= width_ || row >= height_) {
        return nullptr;
    }
    return &cells_[(static_cast<std::size_t>(row) * width_) + column];
}

const Cell& Canvas::cell(std::uint16_t column, std::uint16_t row) const noexcept {
    if (column >= width_ || row >= height_) {
        return blank_;
    }
    return cells_[(static_cast<std::size_t>(row) * width_) + column];
}

void Canvas::paint(Rect area, const Style& style) {
    for (std::uint16_t row = area.y; row < area.y + area.height; ++row) {
        for (std::uint16_t column = area.x; column < area.x + area.width; ++column) {
            if (Cell* target = at(column, row)) {
                target->style = target->style.patched(style);
            }
        }
    }
}

void Canvas::clear(Rect area) {
    for (std::uint16_t row = area.y; row < area.y + area.height; ++row) {
        for (std::uint16_t column = area.x; column < area.x + area.width; ++column) {
            if (Cell* target = at(column, row)) {
                *target = Cell{};
            }
        }
    }
}

std::uint16_t Canvas::write(
    Rect area, std::uint16_t column, std::uint16_t row, std::string_view text, const Style& style) {
    // The glyph of a wide character's second column: it prints nothing, the first column does.
    constexpr std::string_view CONTINUATION{};
    const std::uint32_t right_edge = static_cast<std::uint32_t>(area.x) + area.width;
    const std::uint32_t bottom_edge = static_cast<std::uint32_t>(area.y) + area.height;
    const auto cell_at = [this, row](std::uint32_t where) -> Cell* {
        return where < UINT16_MAX ? at(static_cast<std::uint16_t>(where), row) : nullptr;
    };

    // Puts one character in one or two columns, and cleans up what it covers: a wide character it
    // lands on half of must not leave the other half behind.
    const auto put = [&](std::uint32_t where, std::string_view glyph, std::size_t width) {
        Cell* target = cell_at(where);
        if (target == nullptr) {
            return;
        }
        if (target->glyph == CONTINUATION && where > 0) {
            if (Cell* lead = cell_at(where - 1)) {
                lead->glyph = " ";
            }
        }
        if (Cell* after = cell_at(where + 1); after != nullptr && after->glyph == CONTINUATION) {
            after->glyph = " ";
        }
        target->glyph = std::string(glyph);
        target->style = target->style.patched(style);
        if (width == 2) {
            if (Cell* second = cell_at(where + 1)) {
                second->glyph = std::string(CONTINUATION);
                second->style = second->style.patched(style);
            }
        }
    };

    // A combining mark or a zero-width character joins the character before it.
    const auto attach = [&](std::uint32_t where, std::string_view glyph) {
        if (where <= area.x) {
            return;
        }
        Cell* previous = cell_at(where - 1);
        if (previous != nullptr && previous->glyph == CONTINUATION && where - 1 > area.x) {
            previous = cell_at(where - 2);
        }
        if (previous != nullptr) {
            previous->glyph += std::string(glyph);
        }
    };

    std::size_t position = 0;
    std::uint32_t current = column;
    while (position < text.size() && current < right_edge && row >= area.y && row < bottom_edge) {
        const core::DecodedChar next = core::decode_utf8(text, position);
        const std::string_view glyph = text.substr(position, next.length);
        const std::size_t width = core::char_width(next.code_point);
        position += next.length;
        if (width == 0) {
            attach(current, glyph);
            continue;
        }
        // A wide character that would stick out of the area leaves a blank instead.
        const bool fits = width == 1 || current + 1 < right_edge;
        put(current, fits ? glyph : std::string_view(" "), fits ? width : 1);
        current += fits ? static_cast<std::uint32_t>(width) : 1;
    }
    return static_cast<std::uint16_t>(std::min<std::uint32_t>(current, UINT16_MAX));
}

void Canvas::draw_line(Rect area, const Line& line, Alignment alignment) {
    if (area.width == 0 || area.height == 0) {
        return;
    }
    const std::size_t width = line.width();
    std::uint16_t column = area.x;
    if (alignment == Alignment::Right && width < area.width) {
        column = static_cast<std::uint16_t>(area.x + (area.width - width));
    }
    for (const Span& span : line.spans) {
        column = write(area, column, area.y, span.text, span.style);
    }
}

void Canvas::draw_lines(Rect area, const std::vector<Line>& lines, std::size_t first_line) {
    if (first_line >= lines.size()) {
        return;
    }
    const std::size_t rows = std::min<std::size_t>(lines.size() - first_line, area.height);
    for (std::size_t index = 0; index < rows; ++index) {
        draw_line(
            {area.x, static_cast<std::uint16_t>(area.y + index), area.width, 1},
            lines[first_line + index]);
    }
}

std::string Canvas::row_text(std::uint16_t row) const {
    std::string text;
    for (std::uint16_t column = 0; column < width_; ++column) {
        text += cell(column, row).glyph;
    }
    return text;
}

std::string Canvas::to_text() const {
    std::string text;
    for (std::uint16_t row = 0; row < height_; ++row) {
        std::string line = row_text(row);
        while (line.ends_with(' ')) {
            line.pop_back();
        }
        text += line;
        text += '\n';
    }
    return text;
}

void Block::draw(Canvas& canvas, Rect area) const {
    if (area.width == 0 || area.height == 0) {
        return;
    }
    canvas.paint(area, fill);
    const auto last_column = static_cast<std::uint16_t>(area.x + area.width - 1);
    const auto last_row = static_cast<std::uint16_t>(area.y + area.height - 1);

    const auto put =
        [&canvas, &area, this](std::uint16_t column, std::uint16_t row, std::string_view glyph) {
            canvas.write(area, column, row, glyph, border);
        };
    for (std::uint16_t column = area.x; column <= last_column; ++column) {
        put(column, area.y, HORIZONTAL);
        put(column, last_row, HORIZONTAL);
    }
    for (std::uint16_t row = area.y; row <= last_row; ++row) {
        put(area.x, row, VERTICAL);
        put(last_column, row, VERTICAL);
    }
    put(area.x, area.y, TOP_LEFT);
    put(last_column, area.y, TOP_RIGHT);
    put(area.x, last_row, BOTTOM_LEFT);
    put(last_column, last_row, BOTTOM_RIGHT);

    if (!title.empty() && area.width > 2 * BORDER) {
        const Rect title_area{
            static_cast<std::uint16_t>(area.x + BORDER),
            area.y,
            static_cast<std::uint16_t>(area.width - (2 * BORDER)),
            1,
        };
        canvas.write(title_area, title_area.x, area.y, title, title_style);
    }
}

} // namespace borba::tui
