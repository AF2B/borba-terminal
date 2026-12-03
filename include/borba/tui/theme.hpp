/// @file
/// Colors of the Borba Design System and a plain 16-color fallback.

#pragma once

#include <cstdint>

#include "borba/tui/canvas.hpp"

namespace borba::tui {

/// Which palette to draw with.
enum class ThemeKind : std::uint8_t {
    Borba, ///< the Borba palette in 24-bit color
    Ansi,  ///< the terminal's own 16 colors, for terminals without truecolor
};

/// The colors the screen is drawn with.
struct Theme {
    Color background;          ///< terminal background
    Color foreground;          ///< main text
    Color secondary;           ///< secondary text
    Color accent;              ///< labels, bars and highlights (Electric Blue)
    Color border;              ///< panel borders
    Color danger;              ///< errors and hot values
    Color ok;                  ///< healthy status
    Color selected_background; ///< background of the selected row
    Color selected_foreground; ///< text of the selected row

    /// The palette for `kind`.
    ///
    /// @param kind palette to use
    [[nodiscard]] static Theme of(ThemeKind kind) noexcept;

    /// Borba Design System: black terminal, white text, Electric Blue labels, grey borders.
    [[nodiscard]] static Theme borba() noexcept;

    /// The terminal's own palette.
    [[nodiscard]] static Theme ansi() noexcept;

    [[nodiscard]] constexpr bool operator==(const Theme&) const noexcept = default;
};

} // namespace borba::tui
