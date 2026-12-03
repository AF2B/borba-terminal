/// @file
/// Boot time and the system journal, through `systemd-analyze` and `journalctl`.

#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

#include "borba/core/startup.hpp"
#include "borba/sources/error.hpp"

namespace borba::sources {

/// How serious the journal lines to fetch must be.
enum class JournalLevel : std::uint8_t {
    Errors,   ///< emergency, alert, critical and error messages
    Warnings, ///< warnings only (errors are fetched separately)
};

/// The `journalctl --priority` argument of a level.
[[nodiscard]] std::string_view journal_priority(JournalLevel level) noexcept;

/// The summary line of `systemd-analyze time`: firmware, loader, kernel and userspace time.
///
/// @return the text, or the failure of `systemd-analyze`
[[nodiscard]] std::expected<std::string, CommandError> startup_summary();

/// Every unit with the time it took to start, slowest first.
///
/// @return the units, or the failure of `systemd-analyze`
[[nodiscard]] std::expected<core::StartupBlame, CommandError> startup_blame();

/// The newest system journal lines of one level since the current boot.
///
/// The journal can hold personal data: show it to the person at the keyboard, never log it.
///
/// @param level which messages to fetch
/// @param lines how many of the latest lines to return
/// @return the text, or the failure of `journalctl` (for example, the user may not read the
///         system journal)
[[nodiscard]] std::expected<std::string, CommandError>
system_journal(JournalLevel level, std::uint16_t lines);

} // namespace borba::sources
