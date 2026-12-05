#include "borba/tui/widgets.hpp"

#include <algorithm>
#include <array>

#include "borba/core/checked.hpp"
#include "borba/core/text.hpp"

namespace borba::tui {

namespace {

constexpr char32_t REPLACEMENT_CHARACTER = U'\uFFFD';

constexpr std::string_view BAR_FILLED = "█";
constexpr std::string_view BAR_EMPTY = "░";
constexpr std::array<std::string_view, 8> SPARK_GLYPHS = {"▁", "▂", "▃", "▄", "▅", "▆", "▇", "█"};
constexpr std::string_view ELLIPSIS = "…";
constexpr char32_t CONTROL_LIMIT = 0x20;
constexpr char32_t DELETE_CHARACTER = 0x7F;
constexpr char32_t C1_FIRST = 0x80;
constexpr char32_t C1_LAST = 0x9F;
constexpr std::uint64_t FULL_SCALE = 1'000;
constexpr std::uint64_t HALF_SCALE = 500;

std::string repeat(std::string_view piece, std::size_t times) {
    std::string text;
    text.reserve(piece.size() * times);
    for (std::size_t count = 0; count < times; ++count) {
        text += piece;
    }
    return text;
}

bool is_control(char32_t character) noexcept {
    return character < CONTROL_LIMIT || character == DELETE_CHARACTER ||
           (character >= C1_FIRST && character <= C1_LAST);
}

/// The longest start of `text` that fits in `columns` columns, with the combining marks that
/// belong to its last character.
std::string take_columns(std::string_view text, std::size_t columns) {
    std::size_t position = 0;
    std::size_t used = 0;
    while (position < text.size()) {
        const core::DecodedChar next = core::decode_utf8(text, position);
        const std::size_t width = core::char_width(next.code_point);
        if (used + width > columns) {
            break;
        }
        used += width;
        position += next.length;
    }
    return std::string(text.substr(0, position));
}

} // namespace

Heat heat_of(core::Permille permille) noexcept {
    if (permille.get() >= HOT_PERMILLE) {
        return Heat::Hot;
    }
    if (permille.get() >= BUSY_PERMILLE) {
        return Heat::Busy;
    }
    return Heat::Normal;
}

std::pair<std::size_t, std::size_t> bar_cells(std::uint64_t permille, std::size_t width) noexcept {
    const std::uint64_t scaled =
        core::saturating_add(
            core::saturating_mul(std::min(permille, FULL_SCALE), width), HALF_SCALE) /
        FULL_SCALE;
    const auto filled = static_cast<std::size_t>(std::min<std::uint64_t>(scaled, width));
    return {filled, width - filled};
}

std::pair<std::string, std::string> bar_text(std::uint64_t permille, std::size_t width) {
    const auto [filled, empty] = bar_cells(permille, width);
    return {repeat(BAR_FILLED, filled), repeat(BAR_EMPTY, empty)};
}

std::string sparkline(std::span<const std::uint64_t> values, std::uint64_t max, std::size_t width) {
    const std::size_t skip = values.size() > width ? values.size() - width : 0;
    const std::uint64_t top = SPARK_GLYPHS.size() - 1;

    std::string glyphs;
    std::size_t drawn = 0;
    for (const std::uint64_t value : values.subspan(skip)) {
        const std::uint64_t level =
            max == 0 ? 0 : std::min(core::saturating_mul(value, top) / max, top);
        glyphs += SPARK_GLYPHS[static_cast<std::size_t>(level)];
        ++drawn;
    }
    return std::string(width > drawn ? width - drawn : 0, ' ') + glyphs;
}

std::uint64_t scale_of(std::span<const std::uint64_t> values) noexcept {
    std::uint64_t largest = 1;
    for (const std::uint64_t value : values) {
        largest = std::max(largest, value);
    }
    return largest;
}

std::string safe(std::string_view text) {
    std::string cleaned;
    cleaned.reserve(text.size());
    std::size_t position = 0;
    while (position < text.size()) {
        const core::DecodedChar next = core::decode_utf8(text, position);
        if (is_control(next.code_point)) {
            core::append_utf8(cleaned, REPLACEMENT_CHARACTER);
        } else {
            cleaned.append(text.substr(position, next.length));
        }
        position += next.length;
    }
    return cleaned;
}

std::string fit(std::string_view text, std::size_t width) {
    const std::string cleaned = safe(text);
    const std::size_t length = core::display_width(cleaned);
    if (length <= width) {
        return cleaned + std::string(width - length, ' ');
    }
    if (width == 0) {
        return {};
    }
    // A wide character may leave one column over; the padding keeps the cell the width asked for.
    std::string kept = take_columns(cleaned, width - 1);
    kept.append(width - 1 - core::display_width(kept), ' ');
    return kept + std::string(ELLIPSIS);
}

std::string fit_right(std::string_view text, std::size_t width) {
    const std::string cleaned = safe(text);
    const std::size_t length = core::display_width(cleaned);
    if (length <= width) {
        return std::string(width - length, ' ') + cleaned;
    }
    const std::string kept = take_columns(cleaned, width);
    return std::string(width - core::display_width(kept), ' ') + kept;
}

} // namespace borba::tui
