#include <catch2/catch_test_macros.hpp>

#include "borba/tui/canvas.hpp"
#include "borba/tui/theme.hpp"

namespace borba::tui {
namespace {

TEST_CASE("canvas: text is written one cell per character and cut at the edge") {
    Canvas canvas(6, 2);
    const std::uint16_t end = canvas.write(canvas.area(), 1, 0, "ação!!!", Style{});
    CHECK(end == 6);
    CHECK(canvas.row_text(0) == " ação!");
    CHECK(canvas.row_text(1) == "      ");
}

TEST_CASE("canvas: styles lay over what is underneath") {
    Canvas canvas(4, 1);
    const Style base =
        Style{}.with_fg(Color::named(Color::Kind::White)).with_bg(Color::named(Color::Kind::Black));
    canvas.paint(canvas.area(), base);
    canvas.write(
        canvas.area(), 0, 0, "ab", Style{}.with_fg(Color::named(Color::Kind::LightBlue)).bold());

    const Cell& first = canvas.cell(0, 0);
    CHECK(first.style.fg() == Color::named(Color::Kind::LightBlue));
    CHECK(first.style.bg() == Color::named(Color::Kind::Black));
    CHECK(first.style.is_bold());
    CHECK(canvas.cell(3, 0).style.fg() == Color::named(Color::Kind::White));
}

TEST_CASE("canvas: a right-aligned line hugs the right edge") {
    Canvas canvas(8, 1);
    canvas.draw_line(canvas.area(), Line::plain("end"), Alignment::Right);
    CHECK(canvas.row_text(0) == "     end");
    canvas.clear(canvas.area());
    canvas.draw_line(canvas.area(), Line::plain("toolongtext"), Alignment::Right);
    CHECK(canvas.row_text(0) == "toolongt");
}

TEST_CASE("canvas: a block draws its border, title and inner area") {
    Canvas canvas(10, 4);
    const Block block{.title = " CPU ", .border = Style{}, .title_style = Style{}, .fill = Style{}};
    const Rect area = canvas.area();
    block.draw(canvas, area);
    CHECK(canvas.to_text() == "┌ CPU ───┐\n│        │\n│        │\n└────────┘\n");
    CHECK(Block::inner(area) == Rect{1, 1, 8, 2});
    CHECK(Block::inner({0, 0, 1, 1}).width == 0);
}

TEST_CASE("canvas: a layout gives fixed parts first and the rest to the flexible one") {
    const Rect area{0, 0, 80, 24};
    const auto rows = split(
        Direction::Vertical,
        {Constraint::length(1),
         Constraint::length(8),
         Constraint::length(1),
         Constraint::min(3),
         Constraint::length(1)},
        area);
    REQUIRE(rows.size() == 5);
    CHECK(rows[0] == Rect{0, 0, 80, 1});
    CHECK(rows[1] == Rect{0, 1, 80, 8});
    CHECK(rows[3] == Rect{0, 10, 80, 13});
    CHECK(rows[4] == Rect{0, 23, 80, 1});

    const auto columns = split(
        Direction::Horizontal, {Constraint::percentage(55), Constraint::percentage(45)}, area);
    CHECK(columns[0].width == 44);
    CHECK(columns[1] == Rect{44, 0, 36, 24});
}

TEST_CASE("canvas: parts that no longer fit get what is left") {
    const auto parts = split(
        Direction::Horizontal,
        {Constraint::length(60), Constraint::length(60), Constraint::min(0)},
        {0, 0, 100, 5});
    CHECK(parts[0].width == 60);
    CHECK(parts[1].width == 40);
    CHECK(parts[2].width == 0);
}

TEST_CASE("canvas: the Borba palette matches the design tokens") {
    const Theme theme = Theme::of(ThemeKind::Borba);
    CHECK(theme.accent == Color::rgb(0x00, 0x74, 0xD9));
    CHECK(theme.secondary == Color::rgb(0x88, 0x99, 0xA6));
    CHECK(theme.border == Color::rgb(0x33, 0x33, 0x33));
    CHECK(theme.danger == Color::rgb(0xEF, 0x44, 0x44));
    CHECK(theme.ok == Color::rgb(0x22, 0xC5, 0x5E));
    CHECK(Theme::of(ThemeKind::Ansi).background == Color::named(Color::Kind::Reset));
}

TEST_CASE("canvas: reversed is part of a style and survives patching") {
    const Style plain;
    const Style reversed = plain.reversed();
    CHECK_FALSE(plain.is_reversed());
    CHECK(reversed.is_reversed());
    CHECK(plain.patched(reversed).is_reversed());
    CHECK(reversed.patched(plain).is_reversed());
}

TEST_CASE("canvas: draw_lines skips the first lines when scrolled") {
    Canvas canvas(6, 2);
    const std::vector<Line> lines = {Line::plain("one"), Line::plain("two"), Line::plain("three")};
    canvas.draw_lines(Rect{0, 0, 6, 2}, lines, 1);
    CHECK(canvas.row_text(0).starts_with("two"));
    CHECK(canvas.row_text(1).starts_with("three"));
}

TEST_CASE("canvas: a wide character takes two cells and the second prints nothing") {
    Canvas canvas(8, 1);
    canvas.write(canvas.area(), 0, 0, "a日b", Style{});

    CHECK(canvas.cell(0, 0).glyph == "a");
    CHECK(canvas.cell(1, 0).glyph == "日");
    CHECK(canvas.cell(2, 0).glyph.empty());
    CHECK(canvas.cell(3, 0).glyph == "b");
    CHECK(canvas.row_text(0) == "a日b    ");
}

TEST_CASE("canvas: a wide character that does not fit leaves a blank at the edge") {
    Canvas canvas(4, 1);
    const std::uint16_t end = canvas.write(canvas.area(), 0, 0, "abc日", Style{});

    CHECK(canvas.row_text(0) == "abc ");
    CHECK(end == 4);
}

TEST_CASE("canvas: a combining mark joins the character before it") {
    Canvas canvas(4, 1);
    canvas.write(canvas.area(), 0, 0, "e\xCC\x81x", Style{});

    CHECK(canvas.cell(0, 0).glyph == "e\xCC\x81");
    CHECK(canvas.cell(1, 0).glyph == "x");
}

TEST_CASE("canvas: writing over half of a wide character does not leave the other half") {
    Canvas canvas(6, 1);
    canvas.write(canvas.area(), 0, 0, "日本", Style{});

    canvas.write(canvas.area(), 1, 0, "x", Style{}); // on the right half of 日
    CHECK(canvas.cell(0, 0).glyph == " ");
    CHECK(canvas.cell(1, 0).glyph == "x");

    canvas.write(canvas.area(), 1, 0, "日", Style{});
    canvas.write(canvas.area(), 3, 0, "y", Style{}); // on the left half of 本
    CHECK(canvas.cell(3, 0).glyph == "y");
    CHECK(canvas.cell(4, 0).glyph == " ");
}

TEST_CASE("canvas: a line with wide text is as wide as its columns") {
    Canvas canvas(10, 1);
    canvas.draw_line(canvas.area(), Line::plain("日本"), Alignment::Right);

    CHECK(canvas.row_text(0) == "      日本");
}

} // namespace
} // namespace borba::tui
