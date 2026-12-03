/// @file
/// The terminal backend: translates FTXUI events into the program's own input types and paints a
/// `Canvas` onto an FTXUI screen. Nothing else in the program depends on FTXUI.

#pragma once

#include <functional>
#include <optional>

#include <ftxui/component/event.hpp>
#include <ftxui/dom/node.hpp>
#include <ftxui/screen/color.hpp>

#include "borba/tui/canvas.hpp"
#include "borba/tui/input.hpp"
#include "borba/tui/mouse.hpp"

namespace borba::tui {

/// Whether `event` is Ctrl+C, the universal way out.
///
/// @param event the event read from the terminal
[[nodiscard]] bool is_interrupt(const ftxui::Event& event);

/// The program's key for a terminal event, if it means anything.
///
/// Combinations with Ctrl or Alt, function keys and everything that is not a single character or
/// one of the listed keys are ignored.
///
/// @param event the event read from the terminal
[[nodiscard]] std::optional<Key> key_from_event(const ftxui::Event& event);

/// The program's mouse action for a terminal event, if it means anything.
///
/// Only a left-button press and the vertical wheel count; moves, drags and releases do not.
///
/// @param event the event read from the terminal
[[nodiscard]] std::optional<Mouse> mouse_from_event(const ftxui::Event& event);

/// The FTXUI color for a program color.
///
/// @param color the color to translate
[[nodiscard]] ftxui::Color to_ftxui_color(Color color) noexcept;

/// Paints every cell of `canvas` on `screen`, starting at the screen's top-left corner.
///
/// @param canvas the cells to show
/// @param screen where to paint; cells outside it are dropped
/// @param origin_column screen column of the canvas's first column
/// @param origin_row screen row of the canvas's first row
void paint(const Canvas& canvas, ftxui::Screen& screen, int origin_column, int origin_row);

/// An FTXUI element that fills the space it is given and lets `draw` fill a canvas of that size.
///
/// @param draw called on every render with a blank canvas as large as the space given
[[nodiscard]] ftxui::Element canvas_element(std::function<void(Canvas&)> draw);

} // namespace borba::tui
