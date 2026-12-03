/// @file
/// systemd units and their logs, through `systemctl` and `journalctl`.

#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

#include "borba/core/services.hpp"
#include "borba/sources/error.hpp"

namespace borba::sources {

/// Lists services and timers, loaded or not.
///
/// @return the units, or the failure of `systemctl`
[[nodiscard]] std::expected<core::UnitList, CommandError> list_units();

/// The most recent journal lines of one unit.
///
/// The journal can hold personal data: show it to the person at the keyboard, never log it.
///
/// @param unit unit name as `systemctl` printed it
/// @param lines how many of the latest lines to return
/// @return the text, `InvalidUnitName` when `unit` has characters no unit name can have, or the
///         failure of `journalctl`
[[nodiscard]] std::expected<std::string, CommandError>
unit_logs(std::string_view unit, std::uint16_t lines);

/// What can be done to a unit.
enum class UnitAction : std::uint8_t {
    Restart, ///< `systemctl restart`
    Stop,    ///< `systemctl stop`
    Start,   ///< `systemctl start`
};

/// The `systemctl` verb of an action.
[[nodiscard]] std::string_view unit_action_verb(UnitAction action) noexcept;

/// Starts, stops or restarts a unit.
///
/// `systemctl` runs with `--no-ask-password`: a terminal program cannot answer a polkit prompt,
/// so an unprivileged call fails at once with the reason instead of hanging.
///
/// @param unit unit name as `systemctl` printed it
/// @param action what to do with it
/// @return nothing on success, `InvalidUnitName` when `unit` has characters no unit name can
///         have, or the failure of `systemctl` (for example, authentication is required)
[[nodiscard]] std::expected<void, CommandError>
control_unit(std::string_view unit, UnitAction action);

/// Whether `unit` can be a systemd unit name: letters, digits and `-_.@:`, no leading dash.
///
/// @param unit the text to check
[[nodiscard]] bool is_valid_unit_name(std::string_view unit) noexcept;

} // namespace borba::sources
