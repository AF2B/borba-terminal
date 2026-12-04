/// @file
/// The Cgroups tab's screen.

#pragma once

#include "borba/tui/app.hpp"
#include "borba/tui/canvas.hpp"
#include "borba/tui/draw_kit.hpp"

namespace borba::tui {

/// Draws the Cgroups tab: the units or the slice tree, with their totals.
///
/// @param canvas the cells to draw on
/// @param area where the tab goes
/// @param app the state to show
/// @param styles the colors to use
void draw_cgroups(Canvas& canvas, Rect area, const App& app, const Styles& styles);

} // namespace borba::tui
