/// @file
/// Rendering: turns the `App` state into styled cells on a `Canvas`.

#pragma once

#include <string_view>

#include "borba/tui/app.hpp"
#include "borba/tui/canvas.hpp"

namespace borba::tui {

/// The logo: the wordmark followed by an Electric Blue dot.
inline constexpr std::string_view WORDMARK = "BORBA";

/// Draws the whole screen, and records in `app.hits` where tabs, titles and rows were put.
///
/// @param canvas the cells to draw on
/// @param app the state to show
void draw(Canvas& canvas, const App& app);

} // namespace borba::tui
