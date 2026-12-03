/// @file
/// Translation between the data sources' types and the screen's types.

#pragma once

#include "borba/sources/containers.hpp"
#include "borba/sources/pacman.hpp"
#include "borba/sources/signal.hpp"
#include "borba/sources/units.hpp"
#include "borba/sources/updater.hpp"
#include "borba/tui/input.hpp"
#include "borba/tui/model.hpp"

namespace borba::app {

/// The screen's view of a Pacman report; every failed part keeps its own message.
///
/// @param report the report built by the data sources
[[nodiscard]] tui::PacmanView pacman_view(const sources::PacmanReport& report);

/// The data sources' signal for a choice made in the dialog.
///
/// @param choice signal picked on screen
[[nodiscard]] sources::Signal signal_of(tui::SignalChoice choice) noexcept;

/// The data sources' unit action for a choice made in the service dialog.
///
/// @param action action picked on screen
[[nodiscard]] sources::UnitAction unit_action_of(tui::ServiceAction action) noexcept;

/// The data sources' update request for what was chosen in the update dialog.
///
/// @param plan what the person chose to update
[[nodiscard]] sources::UpdateRequest update_request_of(const tui::UpdatePlan& plan);

/// The data sources' container action for a choice made in the container dialog.
///
/// @param choice action picked on screen
[[nodiscard]] sources::ContainerAction container_action_of(tui::ContainerChoice choice) noexcept;

} // namespace borba::app
