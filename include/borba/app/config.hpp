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
#include "borba/tui/recorder.hpp"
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
    std::optional<std::uint64_t> sustain_seconds;
    std::optional<std::uint64_t> cooldown_seconds;
    std::optional<bool> notify;
    std::optional<std::vector<std::string>> on_alert;

    [[nodiscard]] bool operator==(const AlertsFile&) const noexcept = default;
};

/// The `[recorder]` table of the configuration file; every key is optional.
struct RecorderFile {
    std::optional<bool> enabled;
    std::optional<tui::RecorderMode> mode;
    std::optional<std::uint64_t> window_seconds;
    std::optional<std::uint64_t> max_megabytes;
    std::optional<std::uint64_t> top_processes;

    [[nodiscard]] bool operator==(const RecorderFile&) const noexcept = default;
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
    std::optional<RecorderFile> recorder;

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
    std::chrono::milliseconds interval;    ///< time between samples
    tui::ThemeKind theme;                  ///< palette
    bool tree;                             ///< start in tree mode
    bool show_package;                     ///< show the owning package column
    bool mouse;                            ///< capture the mouse (clicks and wheel)
    std::size_t history_len;               ///< samples kept for sparklines
    tui::AlertSettings alerts;             ///< levels, duration and action of the alerts
    tui::RecorderSettings recorder;        ///< the recorder
    std::optional<std::string> state_file; ///< where adjustments made on screen are saved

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

/// Where the settings adjusted on screen are kept: `$XDG_STATE_HOME/borba-terminal/settings.toml`,
/// or `~/.local/state/borba-terminal/settings.toml` when `XDG_STATE_HOME` is unset or empty.
///
/// @param xdg_state_home value of `XDG_STATE_HOME`
/// @param home value of `HOME`
/// @return the path, or nothing when neither variable is usable
[[nodiscard]] std::optional<std::string> default_state_path(
    std::optional<std::string_view> xdg_state_home, std::optional<std::string_view> home);

/// The keys of `overlay` laid over those of `base`: every key `overlay` sets wins, the rest stay.
///
/// @param base the lower layer (the configuration file)
/// @param overlay the upper layer (what was adjusted on screen)
[[nodiscard]] FileConfig merge_config(const FileConfig& base, const FileConfig& overlay);

/// Writes the alert settings to the file where on-screen adjustments are kept.
///
/// The file is replaced atomically, created readable by its owner only, with its directory made
/// when missing. The hand-written configuration file is never touched.
///
/// @param path the settings file
/// @param settings what to write
/// @return nothing on success, or `Read` carrying the failed system call
[[nodiscard]] std::expected<void, ConfigError>
save_alert_settings(const std::string& path, const tui::AlertSettings& settings);

/// Keeps the recorder settings in the file where on-screen adjustments are kept, leaving the
/// alert settings in it as they were.
///
/// @param path the settings file; it need not exist yet
/// @param settings what to keep
/// @return nothing on success, `Parse` when the existing file is not valid, or `Read` for a
///         failed system call
[[nodiscard]] std::expected<void, ConfigError>
save_recorder_settings(const std::string& path, const tui::RecorderSettings& settings);

/// Copies one value of `settings` into the keys of a file, replacing what the file had for it.
///
/// @param file the keys to change
/// @param field the value to copy
/// @param settings where the value is read from
void put_alert_field(AlertsFile& file, tui::AlertField field, const tui::AlertSettings& settings);

/// Changes one value in the file where on-screen adjustments are kept, leaving the others as
/// they were (including those that are not there).
///
/// @param path the settings file; it need not exist yet
/// @param field the value to change
/// @param settings where the new value is read from
/// @return nothing on success, `Parse` when the existing file is not valid, or `Read` for a
///         failed system call
[[nodiscard]] std::expected<void, ConfigError> save_alert_field(
    const std::string& path, tui::AlertField field, const tui::AlertSettings& settings);

/// Reads the configuration file; a file that does not exist means all defaults.
///
/// @param path file to read
/// @return the file's keys; `config_error::Read` when it exists but cannot be read, or
///         `config_error::Parse` when it is not valid
[[nodiscard]] std::expected<FileConfig, ConfigError> load_config(const std::string& path);

/// Reads a configuration file the person named, which must exist.
///
/// A file in the default place may be missing, because nobody has to write one. A path given on
/// the command line is different: a missing file there is a typo, and quietly using the defaults
/// would hide it.
///
/// @param path file to read
/// @return the file's keys; `config_error::Read` when it does not exist or cannot be read, or
///         `config_error::Parse` when it is not valid
[[nodiscard]] std::expected<FileConfig, ConfigError> load_required_config(const std::string& path);

/// Combines defaults, the file and the command line, in that order of priority.
///
/// @param file contents of the configuration file
/// @param overrides values given on the command line
/// @return the settings, or `config_error::OutOfRange` for an interval outside 200..=10000 ms, a
///         history outside 8..=600 samples, or an alert level outside its range
[[nodiscard]] std::expected<Settings, ConfigError>
resolve_settings(const FileConfig& file, const Overrides& overrides);

} // namespace borba::app
