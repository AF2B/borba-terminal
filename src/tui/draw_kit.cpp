#include "borba/tui/draw_kit.hpp"

#include <algorithm>

#include "borba/core/text.hpp"

namespace borba::tui {

Span span(std::string text, const Style& style) {
    return Span::styled(std::move(text), style);
}

/// Paints `area` with `base`, then draws `lines` from `first_line` down.
void paragraph(
    Canvas& canvas,
    Rect area,
    const std::vector<Line>& lines,
    const Style& base,
    std::size_t first_line) {
    canvas.paint(area, base);
    canvas.draw_lines(area, lines, first_line);
}

Block panel(std::string_view title, const Styles& styles) {
    return Block{
        .title = " " + core::to_upper_ascii(title) + " ",
        .border = styles.border,
        .title_style = styles.accent,
        .fill = styles.base,
    };
}

void draw_scrolling(
    Canvas& canvas,
    Rect area,
    const std::vector<Line>& lines,
    const App& app,
    const Styles& styles) {
    const std::size_t height = area.height;
    const std::size_t max_scroll = lines.size() > height ? lines.size() - height : 0;
    app.max_scroll = max_scroll;
    paragraph(canvas, area, lines, styles.base, std::min(app.scroll, max_scroll));
}

std::string rate_text(const std::optional<core::BytesPerSecond>& rate) {
    return rate.has_value() ? core::format_rate(*rate) : std::string(NOT_AVAILABLE);
}

} // namespace borba::tui
