/// @file
/// A grid of styled terminal cells, and the small toolkit the screens are drawn with: colors,
/// styles, spans, lines, rectangles, layouts, blocks and paragraphs.
///
/// Drawing never touches a terminal: it fills a `Canvas`, which tests can read back as text and
/// the terminal backend can paint.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace borba::tui {

/// A terminal color.
struct Color {
    /// Which color.
    enum class Kind : std::uint8_t {
        Reset,      ///< the terminal's own default
        Black,      ///< ANSI black
        White,      ///< ANSI white
        Gray,       ///< ANSI bright black / light gray
        DarkGray,   ///< ANSI dark gray
        LightBlue,  ///< ANSI bright blue
        LightRed,   ///< ANSI bright red
        LightGreen, ///< ANSI bright green
        Rgb,        ///< 24-bit color
    };

    Kind kind = Kind::Reset;
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;

    /// A 24-bit color.
    ///
    /// @param red red channel
    /// @param green green channel
    /// @param blue blue channel
    [[nodiscard]] static constexpr Color
    rgb(std::uint8_t red, std::uint8_t green, std::uint8_t blue) noexcept {
        return {Kind::Rgb, red, green, blue};
    }

    /// One of the named ANSI colors.
    ///
    /// @param kind which color; `Rgb` is not valid here
    [[nodiscard]] static constexpr Color named(Kind kind) noexcept {
        return {kind, 0, 0, 0};
    }

    [[nodiscard]] constexpr bool operator==(const Color&) const noexcept = default;
};

/// How a run of cells looks: colors and text modifiers. Unset parts keep what is underneath.
class Style {
public:
    /// A style that changes nothing.
    constexpr Style() noexcept = default;

    /// The same style with a foreground color.
    [[nodiscard]] constexpr Style with_fg(Color color) const noexcept {
        Style copy = *this;
        copy.fg_ = color;
        return copy;
    }

    /// The same style with a background color.
    [[nodiscard]] constexpr Style with_bg(Color color) const noexcept {
        Style copy = *this;
        copy.bg_ = color;
        return copy;
    }

    /// The same style in bold.
    [[nodiscard]] constexpr Style bold() const noexcept {
        Style copy = *this;
        copy.bold_ = true;
        return copy;
    }

    /// The same style with foreground and background swapped.
    [[nodiscard]] constexpr Style reversed() const noexcept {
        Style copy = *this;
        copy.reversed_ = true;
        return copy;
    }

    /// The same style underlined.
    [[nodiscard]] constexpr Style underlined() const noexcept {
        Style copy = *this;
        copy.underlined_ = true;
        return copy;
    }

    /// This style with `other` laid over it: what `other` sets wins, the rest stays.
    ///
    /// @param other the style on top
    [[nodiscard]] constexpr Style patched(const Style& other) const noexcept {
        Style copy = *this;
        if (other.fg_.has_value()) {
            copy.fg_ = other.fg_;
        }
        if (other.bg_.has_value()) {
            copy.bg_ = other.bg_;
        }
        copy.bold_ = copy.bold_ || other.bold_;
        copy.underlined_ = copy.underlined_ || other.underlined_;
        copy.reversed_ = copy.reversed_ || other.reversed_;
        return copy;
    }

    /// The foreground color, if this style sets one.
    [[nodiscard]] constexpr const std::optional<Color>& fg() const noexcept {
        return fg_;
    }
    /// The background color, if this style sets one.
    [[nodiscard]] constexpr const std::optional<Color>& bg() const noexcept {
        return bg_;
    }
    /// Whether the text is bold.
    [[nodiscard]] constexpr bool is_bold() const noexcept {
        return bold_;
    }
    /// Whether the text is underlined.
    [[nodiscard]] constexpr bool is_underlined() const noexcept {
        return underlined_;
    }
    /// Whether foreground and background are swapped.
    [[nodiscard]] constexpr bool is_reversed() const noexcept {
        return reversed_;
    }

    [[nodiscard]] constexpr bool operator==(const Style&) const noexcept = default;

private:
    std::optional<Color> fg_;
    std::optional<Color> bg_;
    bool bold_ = false;
    bool underlined_ = false;
    bool reversed_ = false;
};

/// A piece of text in one style.
struct Span {
    std::string text;
    Style style;

    /// Text with the default style.
    ///
    /// @param text the text
    [[nodiscard]] static Span raw(std::string text) {
        return {std::move(text), Style{}};
    }

    /// Text in `style`.
    ///
    /// @param text the text
    /// @param style how it looks
    [[nodiscard]] static Span styled(std::string text, Style style) {
        return {std::move(text), style};
    }

    [[nodiscard]] bool operator==(const Span&) const noexcept = default;
};

/// A row of spans.
struct Line {
    std::vector<Span> spans;

    /// A line of one styled span.
    ///
    /// @param text the text
    /// @param style how it looks
    [[nodiscard]] static Line styled(std::string text, Style style) {
        return Line{{Span::styled(std::move(text), style)}};
    }

    /// A line of plain text.
    ///
    /// @param text the text
    [[nodiscard]] static Line plain(std::string text) {
        return Line{{Span::raw(std::move(text))}};
    }

    /// Number of cells the line needs.
    [[nodiscard]] std::size_t width() const;

    /// The line as unstyled text.
    [[nodiscard]] std::string text() const;

    [[nodiscard]] bool operator==(const Line&) const noexcept = default;
};

/// A rectangle of cells.
struct Rect {
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint16_t width = 0;
    std::uint16_t height = 0;

    /// The rectangle shrunk by `margin` cells on every side.
    ///
    /// @param horizontal cells to remove on the left and on the right
    /// @param vertical cells to remove on the top and on the bottom
    [[nodiscard]] Rect shrunk(std::uint16_t horizontal, std::uint16_t vertical) const noexcept;

    [[nodiscard]] constexpr bool operator==(const Rect&) const noexcept = default;
};

/// How much room a part of a layout asks for.
struct Constraint {
    /// What the number means.
    enum class Kind : std::uint8_t {
        Length,     ///< exactly this many cells
        Min,        ///< at least this many cells; shares what the others leave
        Percentage, ///< this percent of the whole
    };

    Kind kind;
    std::uint16_t value;

    /// A part of exactly `cells` cells.
    ///
    /// @param cells size of the part
    [[nodiscard]] static constexpr Constraint length(std::uint16_t cells) noexcept {
        return {Kind::Length, cells};
    }
    /// A flexible part that gets at least `cells` cells and shares what is left.
    ///
    /// @param cells smallest size of the part
    [[nodiscard]] static constexpr Constraint min(std::uint16_t cells) noexcept {
        return {Kind::Min, cells};
    }
    /// A part that takes `percent` of the space being split.
    ///
    /// @param percent share of the space, 0 to 100
    [[nodiscard]] static constexpr Constraint percentage(std::uint16_t percent) noexcept {
        return {Kind::Percentage, percent};
    }
};

/// Which way a layout runs.
enum class Direction : std::uint8_t {
    Vertical,   ///< top to bottom
    Horizontal, ///< left to right
};

/// Splits `area` into one rectangle per constraint.
///
/// Fixed lengths and percentages are served first, in order; what is left is shared equally by
/// the `Min` parts, each getting at least its minimum while room remains. Parts that no longer
/// fit get what is left, possibly nothing.
///
/// @param direction which way to split
/// @param constraints what each part asks for, in order
/// @param area the rectangle to split
[[nodiscard]] std::vector<Rect>
split(Direction direction, const std::vector<Constraint>& constraints, Rect area);

/// One cell of the canvas.
struct Cell {
    std::string glyph = " ";
    Style style;

    [[nodiscard]] bool operator==(const Cell&) const noexcept = default;
};

/// Where a line sits inside a wider area.
enum class Alignment : std::uint8_t {
    Left,  ///< against the left edge
    Right, ///< against the right edge
};

/// A grid of cells that screens are drawn on.
class Canvas {
public:
    /// An empty canvas, every cell a space.
    ///
    /// @param width columns
    /// @param height rows
    Canvas(std::uint16_t width, std::uint16_t height);

    /// Columns.
    [[nodiscard]] std::uint16_t width() const noexcept {
        return width_;
    }

    /// Rows.
    [[nodiscard]] std::uint16_t height() const noexcept {
        return height_;
    }

    /// The whole canvas as a rectangle.
    [[nodiscard]] Rect area() const noexcept {
        return {0, 0, width_, height_};
    }

    /// The cell at a position, or a blank cell when outside the canvas.
    ///
    /// @param column zero-based column
    /// @param row zero-based row
    [[nodiscard]] const Cell& cell(std::uint16_t column, std::uint16_t row) const noexcept;

    /// Lays `style` over every cell of `area`.
    ///
    /// @param area the cells to paint
    /// @param style what to lay over them
    void paint(Rect area, const Style& style);

    /// Blanks every cell of `area`: a space with the default style.
    ///
    /// @param area the cells to clear
    void clear(Rect area);

    /// Writes text starting at a cell, one cell per character, cut at the edge of `area`.
    ///
    /// @param area the cells that may be written
    /// @param column first column
    /// @param row row
    /// @param text what to write
    /// @param style how it looks, laid over what is underneath
    /// @return the first column after the text
    std::uint16_t write(
        Rect area,
        std::uint16_t column,
        std::uint16_t row,
        std::string_view text,
        const Style& style);

    /// Draws a line of spans on the first row of `area`.
    ///
    /// @param area where the line goes
    /// @param line what to draw
    /// @param alignment where it sits when narrower than `area`
    void draw_line(Rect area, const Line& line, Alignment alignment = Alignment::Left);

    /// Draws lines top to bottom in `area`, one per row, cut at the edges.
    ///
    /// @param area where the lines go
    /// @param lines what to draw
    /// @param first_line how many lines to skip at the top (scrolling)
    void draw_lines(Rect area, const std::vector<Line>& lines, std::size_t first_line = 0);

    /// The text of one row, without styles.
    ///
    /// @param row zero-based row
    [[nodiscard]] std::string row_text(std::uint16_t row) const;

    /// The whole canvas as text, rows separated by newlines, trailing spaces removed.
    [[nodiscard]] std::string to_text() const;

private:
    [[nodiscard]] Cell* at(std::uint16_t column, std::uint16_t row) noexcept;

    std::uint16_t width_;
    std::uint16_t height_;
    std::vector<Cell> cells_;
    Cell blank_;
};

/// A bordered frame with a title on the top edge.
struct Block {
    std::string title;
    Style border;
    Style title_style;
    Style fill;

    /// The room inside the border.
    ///
    /// @param area the rectangle the block fills
    [[nodiscard]] static Rect inner(Rect area) noexcept {
        return area.shrunk(1, 1);
    }

    /// Draws the border and title, and fills the inside with `fill`.
    ///
    /// @param canvas where to draw
    /// @param area the rectangle the block fills
    void draw(Canvas& canvas, Rect area) const;
};

} // namespace borba::tui
