/// @file
/// Settings: defaults, the optional TOML file and command-line overrides, validated once.

#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "borba/sources/error.hpp"
#include "borba/tui/alerts.hpp"
#include "borba/tui/app.hpp"
#include "borba/tui/theme.hpp"

namespace borba::app {

/// Palette names accepted in the file and on the command line.
enum class ThemeName : std::uint8_t {
    Borba, ///< the Borba palette in 24-bit color
    Ansi,  ///< the terminal's own 16 colors
};

/// The `[alerts]` table of the configuration file; every key is optional.
struct AlertsFile {
    std::optional<std::uint64_t> cpu_percent;
    std::optional<std::uint64_t> memory_percent;
    std::optional<std::uint64_t> swap_percent;
    std::optional<std::uint64_t> pressure_percent;
    std::optional<std::uint64_t> temperature_celsius;

    [[nodiscard]] bool operator==(const AlertsFile&) const noexcept = default;
};

/// Contents of the configuration file; every key is optional and unknown keys are rejected.
struct FileConfig {
    std::optional<std::uint64_t> interval_ms;
    std::optional<ThemeName> theme;
    std::optional<bool> tree;
    std::optional<bool> show_package;
    std::optional<bool> mouse;
    std::optional<std::uint64_t> history;
    std::optional<AlertsFile> alerts;

    [[nodiscard]] bool operator==(const FileConfig&) const noexcept = default;
};

/// Values given on the command line, which win over the file.
struct Overrides {
    std::optional<std::uint64_t> interval_ms; ///< `--interval-ms`
    std::optional<ThemeName> theme;           ///< `--theme`
    bool tree = false;                        ///< `--tree`
    bool hide_package = false;                ///< `--no-package`
    bool no_mouse = false;                    ///< `--no-mouse`

    [[nodiscard]] bool operator==(const Overrides&) const noexcept = default;
};

/// Validated settings.
struct Settings {
    std::chrono::milliseconds interval; ///< time between samples
    tui::ThemeKind theme;               ///< palette
    bool tree;                          ///< start in tree mode
    bool show_package;                  ///< show the owning package column
    bool mouse;                         ///< capture the mouse (clicks and wheel)
    std::size_t history_len;            ///< samples kept for sparklines
    tui::AlertThresholds alerts;        ///< levels from which a reading raises an alert

    /// The part of the settings the screen needs.
    [[nodiscard]] tui::UiConfig ui() const;

    [[nodiscard]] bool operator==(const Settings&) const noexcept = default;
};

/// Why the settings could not be loaded.
namespace config_error {

/// The file exists but cannot be read.
struct Read {
    std::string path;
    sources::IoFailure failure;

    [[nodiscard]] bool operator==(const Read&) const noexcept = default;
};

/// The file is not valid TOML, or has unknown keys or wrong types.
struct Parse {
    std::string path;
    std::string message; ///< parser message, with line and column

    [[nodiscard]] bool operator==(const Parse&) const noexcept = default;
};

/// A number is outside the range the program supports.
struct OutOfRange {
    std::string field;
    std::uint64_t value;
    std::uint64_t min;
    std::uint64_t max;

    [[nodiscard]] bool operator==(const OutOfRange&) const noexcept = default;
};

} // namespace config_error

/// Why the settings could not be loaded.
using ConfigError = std::variant<config_error::Read, config_error::Parse, config_error::OutOfRange>;

/// A one-line description of a configuration error, naming the file or the field.
///
/// @param error what went wrong
[[nodiscard]] std::string describe(const ConfigError& error);

/// Where the configuration file lives: `$XDG_CONFIG_HOME/borba-terminal/config.toml`, or
/// `~/.config/borba-terminal/config.toml` when `XDG_CONFIG_HOME` is unset or empty.
///
/// @param xdg_config_home value of `XDG_CONFIG_HOME`
/// @param home value of `HOME`
/// @return the path, or nothing when neither variable is usable
[[nodiscard]] std::optional<std::string>
default_path(std::optional<std::string_view> xdg_config_home, std::optional<std::string_view> home);

/// Parses the text of a configuration file.
///
/// @param text the TOML text
/// @param path file the text came from, for error messages
/// @return the file's keys, or `config_error::Parse` for invalid TOML, unknown keys or wrong types
[[nodiscard]] std::expected<FileConfig, ConfigError>
parse_config(std::string_view text, std::string_view path);

/// Reads the configuration file; a file that does not exist means all defaults.
///
/// @param path file to read
/// @return the file's keys; `config_error::Read` when it exists but cannot be read, or
///         `config_error::Parse` when it is not valid
[[nodiscard]] std::expected<FileConfig, ConfigError> load_config(const std::string& path);

/// Combines defaults, the file and the command line, in that order of priority.
///
/// @param file contents of the configuration file
/// @param overrides values given on the command line
/// @return the settings, or `config_error::OutOfRange` for an interval outside 200..=10000 ms, a
///         history outside 8..=600 samples, or an alert level outside its range
[[nodiscard]] std::expected<Settings, ConfigError>
resolve_settings(const FileConfig& file, const Overrides& overrides);

} // namespace borba::app
