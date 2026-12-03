/// @file
/// What each subcommand does once the command line is read.

#pragma once

#include <expected>
#include <functional>
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

#include "borba/app/cli.hpp"
#include "borba/app/config.hpp"
#include "borba/tui/model.hpp"

namespace borba::app {

/// The parts of the process environment the program reads.
struct Environment {
    std::optional<std::string> xdg_config_home; ///< value of `XDG_CONFIG_HOME`
    std::optional<std::string> xdg_state_home;  ///< value of `XDG_STATE_HOME`
    std::optional<std::string> home;            ///< value of `HOME`
};

/// Why the interactive screen stopped.
struct RunError {
    std::string message; ///< what went wrong, already worded
};

/// How the interactive screens are opened; the program supplies the real ones, tests fake them.
struct InteractiveRunner {
    bool stdout_is_terminal; ///< whether standard output is a terminal
    std::function<std::expected<void, RunError>(const Settings&)> live; ///< the live screen
    std::function<std::expected<void, RunError>(const Settings&, std::vector<tui::Model>)>
        replay; ///< the screen over a recording
};

/// Defaults, then the configuration file, then the command line.
///
/// @param cli what the command line asked for
/// @param environment where to look for the default configuration file
/// @return the settings, or why the file could not be read or a value is out of range
[[nodiscard]] std::expected<Settings, ConfigError>
load_settings(const Cli& cli, const Environment& environment);

/// Runs what the command line asked for.
///
/// @param cli what the command line asked for
/// @param environment where to look for the default configuration file
/// @param out standard output
/// @param err standard error
/// @param interactive how to open the live screen and the replay screen
/// @return the process exit code
[[nodiscard]] int run_command(
    const Cli& cli,
    const Environment& environment,
    std::ostream& out,
    std::ostream& err,
    const InteractiveRunner& interactive);

} // namespace borba::app
