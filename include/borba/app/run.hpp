/// @file
/// The interactive loop on the real terminal: setup, events, and teardown.

#pragma once

#include <expected>
#include <vector>

#include "borba/app/commands.hpp"
#include "borba/app/config.hpp"
#include "borba/tui/model.hpp"

namespace borba::app {

/// Opens the screen over the live machine and runs until the person quits.
///
/// @param settings validated settings
/// @return nothing when the person quit, or why the screen could not run
[[nodiscard]] std::expected<void, RunError> run_live(const Settings& settings);

/// Opens the screen over a recording and runs until the person quits.
///
/// The samples advance one per interval; Space pauses and the left and right arrows step.
///
/// @param settings validated settings; the interval paces the playback
/// @param models the recorded samples, oldest first; must not be empty
/// @return nothing when the person quit, or why the screen could not run
[[nodiscard]] std::expected<void, RunError>
run_replay(const Settings& settings, std::vector<tui::Model> models);

} // namespace borba::app
