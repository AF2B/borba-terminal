#include "borba/tui/terminal.hpp"

#include <algorithm>
#include <utility>

#include <ftxui/component/mouse.hpp>
#include <ftxui/screen/screen.hpp>

#include "borba/core/text.hpp"

namespace borba::tui {

namespace {

constexpr int MAX_DIMENSION = UINT16_MAX;

/// Draws a canvas as large as the box it is given.
class CanvasNode final : public ftxui::Node {
public:
    explicit CanvasNode(std::function<void(Canvas&)> draw)
        : draw_(std::move(draw)) {}

    void ComputeRequirement() override {
        requirement_.flex_grow_x = 1;
        requirement_.flex_grow_y = 1;
    }

    void Render(ftxui::Screen& screen) override {
        const int width = box_.x_max - box_.x_min + 1;
        const int height = box_.y_max - box_.y_min + 1;
        if (width <= 0 || height <= 0) {
            return;
        }
        Canvas canvas(
            static_cast<std::uint16_t>(std::min(width, MAX_DIMENSION)),
            static_cast<std::uint16_t>(std::min(height, MAX_DIMENSION)));
        draw_(canvas);
        paint(canvas, screen, box_.x_min, box_.y_min);
    }

private:
    std::function<void(Canvas&)> draw_;
};

struct NamedKey {
    const ftxui::Event* event;
    Key::Kind kind;
};

} // namespace

bool is_interrupt(const ftxui::Event& event) {
    return event == ftxui::Event::CtrlC;
}

std::optional<Key> key_from_event(const ftxui::Event& event) {
    if (event.is_character()) {
        const std::string text = event.character();
        const core::DecodedChar decoded = core::decode_utf8(text, 0);
        const bool single = !text.empty() && decoded.length == text.size();
        if (!single) {
            return std::nullopt;
        }
        return Key::of(decoded.code_point);
    }
    if (event.is_mouse()) {
        return std::nullopt;
    }

    const std::array<NamedKey, 14> named = {{
        {&ftxui::Event::ArrowUp, Key::Kind::Up},
        {&ftxui::Event::ArrowDown, Key::Kind::Down},
        {&ftxui::Event::ArrowLeft, Key::Kind::Left},
        {&ftxui::Event::ArrowRight, Key::Kind::Right},
        {&ftxui::Event::PageUp, Key::Kind::PageUp},
        {&ftxui::Event::PageDown, Key::Kind::PageDown},
        {&ftxui::Event::Home, Key::Kind::Home},
        {&ftxui::Event::End, Key::Kind::End},
        {&ftxui::Event::Return, Key::Kind::Enter},
        {&ftxui::Event::Escape, Key::Kind::Escape},
        {&ftxui::Event::Backspace, Key::Kind::Backspace},
        {&ftxui::Event::Tab, Key::Kind::Tab},
        {&ftxui::Event::TabReverse, Key::Kind::BackTab},
        {&ftxui::Event::Delete, Key::Kind::Backspace},
    }};
    for (const NamedKey& candidate : named) {
        if (event == *candidate.event) {
            return Key::named(candidate.kind);
        }
    }
    return std::nullopt;
}

std::optional<Mouse> mouse_from_event(const ftxui::Event& event) {
    if (!event.is_mouse()) {
        return std::nullopt;
    }
    const ftxui::Mouse& mouse = const_cast<ftxui::Event&>(event).mouse();
    if (mouse.control || mouse.meta || mouse.shift) {
        return std::nullopt;
    }
    const auto column = static_cast<std::uint16_t>(std::clamp(mouse.x, 0, MAX_DIMENSION));
    const auto row = static_cast<std::uint16_t>(std::clamp(mouse.y, 0, MAX_DIMENSION));
    switch (mouse.button) {
    case ftxui::Mouse::Left:
        if (mouse.motion == ftxui::Mouse::Pressed) {
            return Mouse{mouse_action::Click{column, row}};
        }
        return std::nullopt;
    case ftxui::Mouse::WheelUp:
        return Mouse{mouse_action::WheelUp{}};
    case ftxui::Mouse::WheelDown:
        return Mouse{mouse_action::WheelDown{}};
    case ftxui::Mouse::Middle:
    case ftxui::Mouse::Right:
    case ftxui::Mouse::None:
    case ftxui::Mouse::WheelLeft:
    case ftxui::Mouse::WheelRight:
        return std::nullopt;
    }
    std::unreachable();
}

ftxui::Color to_ftxui_color(Color color) noexcept {
    switch (color.kind) {
    case Color::Kind::Reset:
        return ftxui::Color::Default;
    case Color::Kind::Black:
        return ftxui::Color::Black;
    case Color::Kind::White:
        return ftxui::Color::White;
    case Color::Kind::Gray:
        return ftxui::Color::GrayLight;
    case Color::Kind::DarkGray:
        return ftxui::Color::GrayDark;
    case Color::Kind::LightBlue:
        return ftxui::Color::BlueLight;
    case Color::Kind::LightRed:
        return ftxui::Color::RedLight;
    case Color::Kind::LightGreen:
        return ftxui::Color::GreenLight;
    case Color::Kind::Rgb:
        return ftxui::Color::RGB(color.red, color.green, color.blue);
    }
    std::unreachable();
}

void paint(const Canvas& canvas, ftxui::Screen& screen, int origin_column, int origin_row) {
    for (std::uint16_t row = 0; row < canvas.height(); ++row) {
        for (std::uint16_t column = 0; column < canvas.width(); ++column) {
            const int screen_column = origin_column + column;
            const int screen_row = origin_row + row;
            const bool inside = screen_column >= 0 && screen_row >= 0 &&
                                screen_column < screen.dimx() && screen_row < screen.dimy();
            if (!inside) {
                continue;
            }
            const Cell& cell = canvas.cell(column, row);
            ftxui::Cell& target = screen.CellAt(screen_column, screen_row);
            target.character = cell.glyph;
            target.bold = cell.style.is_bold();
            target.underlined = cell.style.is_underlined();
            target.inverted = cell.style.is_reversed();
            if (cell.style.fg().has_value()) {
                target.foreground_color = to_ftxui_color(*cell.style.fg());
            }
            if (cell.style.bg().has_value()) {
                target.background_color = to_ftxui_color(*cell.style.bg());
            }
        }
    }
}

ftxui::Element canvas_element(std::function<void(Canvas&)> draw) {
    return std::make_shared<CanvasNode>(std::move(draw));
}

} // namespace borba::tui
