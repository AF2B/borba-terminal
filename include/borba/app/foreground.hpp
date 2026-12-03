/// @file
/// Running a command with the terminal's own input and output.
///
/// Updates may ask for a password (`sudo`) or a confirmation (the AUR helpers), so they cannot run
/// with their output captured.

#pragma once

#include <expected>
#include <string>

#include "borba/sources/error.hpp"
#include "borba/sources/updater.hpp"

namespace borba::app {

/// How a command that ran in the foreground ended.
struct ForegroundResult {
    bool success;       ///< it exited with status zero
    std::string status; ///< for example `exit status 1` or `signal 9`

    [[nodiscard]] bool operator==(const ForegroundResult&) const noexcept = default;
};

/// Runs `command` with this process's standard input, output and error, and waits for it.
///
/// @param command the program and its arguments
/// @return how it ended, or the failure to start it (for example, the program is not installed)
[[nodiscard]] std::expected<ForegroundResult, sources::IoFailure>
run_foreground(const sources::UpdateCommand& command);

} // namespace borba::app
