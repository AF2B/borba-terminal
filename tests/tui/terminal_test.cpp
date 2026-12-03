#include <catch2/catch_test_macros.hpp>
#include <ftxui/component/mouse.hpp>
#include <ftxui/screen/screen.hpp>

#include "borba/tui/terminal.hpp"

namespace borba::tui {
namespace {

constexpr int MOUSE_COLUMN = 4;
constexpr int MOUSE_ROW = 9;

ftxui::Event mouse_event(ftxui::Mouse::Button button, ftxui::Mouse::Motion motion) {
    ftxui::Mouse mouse;
    mouse.button = button;
    mouse.motion = motion;
    mouse.x = MOUSE_COLUMN;
    mouse.y = MOUSE_ROW;
    return ftxui::Event::Mouse("", mouse);
}

TEST_CASE("terminal: plain keys map one to one") {
    CHECK(key_from_event(ftxui::Event::Character('q')) == Key::of(U'q'));
    CHECK(key_from_event(ftxui::Event::Character('K')) == Key::of(U'K'));
    CHECK(key_from_event(ftxui::Event::Character("ç")) == Key::of(U'ç'));
    CHECK(key_from_event(ftxui::Event::Escape) == Key::named(Key::Kind::Escape));
    CHECK(key_from_event(ftxui::Event::TabReverse) == Key::named(Key::Kind::BackTab));
    CHECK(key_from_event(ftxui::Event::ArrowDown) == Key::named(Key::Kind::Down));
    CHECK(key_from_event(ftxui::Event::Return) == Key::named(Key::Kind::Enter));
    CHECK(key_from_event(ftxui::Event::PageUp) == Key::named(Key::Kind::PageUp));
}

TEST_CASE("terminal: unknown keys and control combinations are ignored") {
    CHECK_FALSE(key_from_event(ftxui::Event::F5).has_value());
    CHECK_FALSE(key_from_event(ftxui::Event::CtrlQ).has_value());
    CHECK_FALSE(key_from_event(mouse_event(ftxui::Mouse::Left, ftxui::Mouse::Pressed)).has_value());
}

TEST_CASE("terminal: ctrl+c is an interrupt and nothing else is") {
    CHECK(is_interrupt(ftxui::Event::CtrlC));
    CHECK_FALSE(is_interrupt(ftxui::Event::Character('c')));
}

TEST_CASE("terminal: a left press and the wheel are the only mouse actions") {
    CHECK(
        mouse_from_event(mouse_event(ftxui::Mouse::Left, ftxui::Mouse::Pressed)) ==
        Mouse{mouse_action::Click{MOUSE_COLUMN, MOUSE_ROW}});
    CHECK(
        mouse_from_event(mouse_event(ftxui::Mouse::WheelUp, ftxui::Mouse::Pressed)) ==
        Mouse{mouse_action::WheelUp{}});
    CHECK(
        mouse_from_event(mouse_event(ftxui::Mouse::WheelDown, ftxui::Mouse::Pressed)) ==
        Mouse{mouse_action::WheelDown{}});
    CHECK_FALSE(mouse_from_event(mouse_event(ftxui::Mouse::Left, ftxui::Mouse::Released)));
    CHECK_FALSE(mouse_from_event(mouse_event(ftxui::Mouse::Right, ftxui::Mouse::Pressed)));
    CHECK_FALSE(mouse_from_event(mouse_event(ftxui::Mouse::Left, ftxui::Mouse::Moved)));
    CHECK_FALSE(mouse_from_event(ftxui::Event::Character('q')));
}

TEST_CASE("terminal: a canvas is painted cell by cell with its styles") {
    Canvas canvas(3, 1);
    const Style style = Style{}.with_fg(Color::rgb(0, 0x74, 0xD9)).bold().underlined().reversed();
    canvas.draw_line(canvas.area(), Line::styled("ab", style), Alignment::Left);

    ftxui::Screen screen(4, 2);
    paint(canvas, screen, 1, 1);

    CHECK(screen.CellAt(1, 1).character == "a");
    CHECK(screen.CellAt(2, 1).character == "b");
    CHECK(screen.CellAt(1, 1).bold);
    CHECK(screen.CellAt(1, 1).underlined);
    CHECK(screen.CellAt(1, 1).inverted);
    CHECK(screen.CellAt(1, 1).foreground_color == ftxui::Color::RGB(0, 0x74, 0xD9));
    CHECK(screen.CellAt(0, 0).character.empty());
}

TEST_CASE("terminal: cells that fall outside the screen are dropped") {
    Canvas canvas(5, 3);
    canvas.draw_line(canvas.area(), Line::plain("hello"), Alignment::Left);
    ftxui::Screen screen(2, 1);
    paint(canvas, screen, 0, 0);
    CHECK(screen.CellAt(1, 0).character == "e");
}

TEST_CASE("terminal: named colors map to the ANSI palette") {
    CHECK(to_ftxui_color(Color::named(Color::Kind::Reset)) == ftxui::Color::Default);
    CHECK(to_ftxui_color(Color::named(Color::Kind::DarkGray)) == ftxui::Color::GrayDark);
    CHECK(to_ftxui_color(Color::rgb(1, 2, 3)) == ftxui::Color::RGB(1, 2, 3));
}

} // namespace
} // namespace borba::tui
