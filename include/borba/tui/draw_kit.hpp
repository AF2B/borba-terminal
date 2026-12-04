/// @file
/// The pieces every tab's screen is drawn with: styles, panels, paragraphs and scrolling.

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "borba/core/io_stats.hpp"
#include "borba/tui/app.hpp"
#include "borba/tui/canvas.hpp"
#include "borba/tui/theme.hpp"
#include "borba/tui/widgets.hpp"

namespace borba::tui {

/// Shown where a reading does not exist.
inline constexpr std::string_view NOT_AVAILABLE = "n/a";
/// Widths of the numeric columns that tabs share.
inline constexpr std::size_t CPU_WIDTH = 6;
inline constexpr std::size_t MEMORY_WIDTH = 7;
inline constexpr std::size_t RATE_WIDTH = 10;

/// The colors and weights the screens use.
struct Styles {
    Style base;
    Style secondary;
    Style accent;
    Style border;
    Style danger;
    Style ok;
    Style selected;
    Style strong;

    [[nodiscard]] static Styles of(const Theme& theme) {
        const Style base = Style{}.with_fg(theme.foreground).with_bg(theme.background);
        return {
            .base = base,
            .secondary = base.with_fg(theme.secondary),
            .accent = base.with_fg(theme.accent),
            .border = base.with_fg(theme.border),
            .danger = base.with_fg(theme.danger),
            .ok = base.with_fg(theme.ok),
            .selected =
                Style{}.with_fg(theme.selected_foreground).with_bg(theme.selected_background),
            .strong = base.bold(),
        };
    }

    [[nodiscard]] Style heat(Heat heat) const noexcept {
        switch (heat) {
        case Heat::Normal:
            return base;
        case Heat::Busy:
            return accent;
        case Heat::Hot:
            return danger;
        }
        std::unreachable();
    }

    [[nodiscard]] Style bar(Heat heat) const noexcept {
        return heat == Heat::Hot ? danger : accent;
    }
};

/// A piece of text with a style.
///
/// @param text what to write
/// @param style how to write it
[[nodiscard]] Span span(std::string text, const Style& style);

/// Paints `area` with `base`, then draws `lines` from `first_line` down.
///
/// @param canvas the cells to draw on
/// @param area where to paint and draw
/// @param lines the text to draw
/// @param base the style of the background
/// @param first_line the first line to draw, to scroll
void paragraph(
    Canvas& canvas,
    Rect area,
    const std::vector<Line>& lines,
    const Style& base,
    std::size_t first_line = 0);

/// A bordered block with an upper-case title.
///
/// @param title the title, without the padding
/// @param styles the colors to use
[[nodiscard]] Block panel(std::string_view title, const Styles& styles);

/// Draws `lines` in `area`, scrolled by the app's offset, and tells the app how far it can go.
///
/// @param canvas the cells to draw on
/// @param area where to draw
/// @param lines all the lines of the tab
/// @param app the state, whose scroll offset is used and whose limit is updated
/// @param styles the colors to use
void draw_scrolling(
    Canvas& canvas,
    Rect area,
    const std::vector<Line>& lines,
    const App& app,
    const Styles& styles);

/// A rate as text, or `NOT_AVAILABLE`.
///
/// @param rate the rate, when it is known
[[nodiscard]] std::string rate_text(const std::optional<core::BytesPerSecond>& rate);

} // namespace borba::tui
