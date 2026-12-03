/// @file
/// Command line: flags and subcommands, plus the generated completion scripts and manual page.

#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "borba/app/config.hpp"

namespace borba::app {

/// Name of the executable, as installed.
inline constexpr std::string_view BINARY_NAME = "borbaterminal";

/// Samples `record` takes when `--samples` is not given.
inline constexpr std::uint32_t DEFAULT_RECORDED_SAMPLES = 60;

/// Most samples one `record` can take.
inline constexpr std::uint32_t MAX_RECORDED_SAMPLES = 3'600;

/// Shells a completion script can be generated for.
enum class Shell : std::uint8_t {
    Bash, ///< bash
    Zsh,  ///< zsh
    Fish, ///< fish
};

/// What to do once the command line is read.
namespace subcommand {

/// Open the live screen (the default when no subcommand is given).
struct Top {
    [[nodiscard]] bool operator==(const Top&) const noexcept = default;
};

/// Take one sample, print it as JSON and exit.
struct Snapshot {
    bool with_commands; ///< include full command lines (they may contain secrets)

    [[nodiscard]] bool operator==(const Snapshot&) const noexcept = default;
};

/// Record samples to a new file.
struct Record {
    std::string file;      ///< file to create; it must not exist
    std::uint32_t samples; ///< how many samples to take, one per interval
    bool with_commands;    ///< include full command lines

    [[nodiscard]] bool operator==(const Record&) const noexcept = default;
};

/// Open the screen over a recording instead of the live machine.
struct Replay {
    std::string file; ///< recording made by `record` (or a single `snapshot`)

    [[nodiscard]] bool operator==(const Replay&) const noexcept = default;
};

/// Print the alert settings in force.
struct AlertsShow {
    [[nodiscard]] bool operator==(const AlertsShow&) const noexcept = default;
};

/// Change one alert setting and keep it for the next run.
struct AlertsSet {
    std::string key;   ///< `cpu`, `memory`, `swap`, `pressure`, `temperature`, `sustain`,
                       ///< `cooldown`, `notify` or `command`
    std::string value; ///< the new value, as text

    [[nodiscard]] bool operator==(const AlertsSet&) const noexcept = default;
};

/// Print a shell completion script.
struct Completions {
    Shell shell; ///< shell to generate the script for

    [[nodiscard]] bool operator==(const Completions&) const noexcept = default;
};

/// Print the manual page (roff).
struct Man {
    [[nodiscard]] bool operator==(const Man&) const noexcept = default;
};

} // namespace subcommand

/// A subcommand with its arguments.
using Subcommand = std::variant<
    subcommand::Top,
    subcommand::Snapshot,
    subcommand::Record,
    subcommand::Replay,
    subcommand::AlertsShow,
    subcommand::AlertsSet,
    subcommand::Completions,
    subcommand::Man>;

/// What the command line asked for.
struct Cli {
    std::optional<std::string> config; ///< `--config`: configuration file instead of the default
    Overrides overrides;               ///< flags that win over the configuration file
    Subcommand command;                ///< what to run

    [[nodiscard]] bool operator==(const Cli&) const noexcept = default;
};

/// The command line asked for something that ends the program right away.
struct CliExit {
    int code;           ///< process exit code: zero for `--help` and `--version`
    std::string output; ///< text for standard output
    std::string error;  ///< text for standard error

    [[nodiscard]] bool operator==(const CliExit&) const noexcept = default;
};

/// Reads the command line.
///
/// @param arguments the arguments after the program name
/// @return what was asked, or how to leave right away (help, version, or a usage error)
[[nodiscard]] std::expected<Cli, CliExit> parse_cli(std::span<const std::string_view> arguments);

/// One option of the command line, as the generated scripts describe it.
struct OptionSpec {
    std::string_view long_name;                ///< name after the two dashes
    char short_name;                           ///< one-letter name, or zero when it has none
    std::string_view value_name;               ///< placeholder for its value, empty for a flag
    std::string_view help;                     ///< one-line description
    std::span<const std::string_view> choices; ///< accepted values, empty for free text
};

/// One subcommand, as the generated scripts describe it.
struct SubcommandSpec {
    std::string_view name;               ///< name typed after the program
    std::string_view help;               ///< one-line description
    std::span<const OptionSpec> options; ///< its own options
    std::string_view argument;           ///< placeholder of its positional argument, or empty
    std::span<const std::string_view> argument_choices; ///< accepted values of that argument
    bool argument_is_file; ///< whether the argument completes as a path
};

/// The options accepted before any subcommand.
[[nodiscard]] std::span<const OptionSpec> global_options() noexcept;

/// Every subcommand.
[[nodiscard]] std::span<const SubcommandSpec> subcommands() noexcept;

/// The completion script for a shell.
///
/// @param shell shell to generate the script for
[[nodiscard]] std::string completion_script(Shell shell);

/// The manual page, as roff source.
///
/// @param version version to print in the footer
[[nodiscard]] std::string man_page(std::string_view version);

} // namespace borba::app
