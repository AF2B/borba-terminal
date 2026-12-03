#include "borba/tui/theme.hpp"

#include <utility>

namespace borba::tui {

namespace {

constexpr std::uint8_t FULL = 0xFF;
constexpr std::uint8_t NONE = 0x00;

} // namespace

Theme Theme::of(ThemeKind kind) noexcept {
    switch (kind) {
    case ThemeKind::Borba:
        return borba();
    case ThemeKind::Ansi:
        return ansi();
    }
    std::unreachable();
}

// NOLINTBEGIN(readability-magic-numbers): the Borba Design System color tokens.
Theme Theme::borba() noexcept {
    return {
        .background = Color::rgb(NONE, NONE, NONE),
        .foreground = Color::rgb(FULL, FULL, FULL),
        .secondary = Color::rgb(0x88, 0x99, 0xA6),
        .accent = Color::rgb(0x00, 0x74, 0xD9),
        .border = Color::rgb(0x33, 0x33, 0x33),
        .danger = Color::rgb(0xEF, 0x44, 0x44),
        .ok = Color::rgb(0x22, 0xC5, 0x5E),
        .selected_background = Color::rgb(FULL, FULL, FULL),
        .selected_foreground = Color::rgb(NONE, NONE, NONE),
    };
}
// NOLINTEND(readability-magic-numbers)

Theme Theme::ansi() noexcept {
    using Kind = Color::Kind;
    return {
        .background = Color::named(Kind::Reset),
        .foreground = Color::named(Kind::White),
        .secondary = Color::named(Kind::Gray),
        .accent = Color::named(Kind::LightBlue),
        .border = Color::named(Kind::DarkGray),
        .danger = Color::named(Kind::LightRed),
        .ok = Color::named(Kind::LightGreen),
        .selected_background = Color::named(Kind::White),
        .selected_foreground = Color::named(Kind::Black),
    };
}

} // namespace borba::tui
