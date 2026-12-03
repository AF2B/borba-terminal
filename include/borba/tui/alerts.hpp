/// @file
/// Alerts: conditions of the machine that deserve attention without anyone looking at a tab.

#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "borba/core/cpu.hpp"
#include "borba/core/decimal.hpp"
#include "borba/tui/model.hpp"

namespace borba::tui {

/// Default usage level for an alert, in permille.
inline constexpr std::uint64_t DEFAULT_USAGE_ALERT = 900;             // 90.0 %
inline constexpr std::uint32_t DEFAULT_PRESSURE_ALERT = 2'000;        // 20.00 %
inline constexpr std::int32_t DEFAULT_TEMPERATURE_ALERT_DEGREES = 85; // degrees Celsius

/// The levels from which a reading raises an alert.
struct AlertThresholds {
    core::Permille cpu{DEFAULT_USAGE_ALERT};           ///< machine-wide CPU usage
    core::Permille memory{DEFAULT_USAGE_ALERT};        ///< share of memory in use
    core::Permille swap{DEFAULT_USAGE_ALERT};          ///< share of swap in use
    core::Hundredths pressure{DEFAULT_PRESSURE_ALERT}; ///< share of the last 10 seconds some task
                                                       ///< stalled (PSI `some`, `avg10`)
    std::int32_t temperature_degrees =
        DEFAULT_TEMPERATURE_ALERT_DEGREES; ///< CPU temperature, in degrees Celsius

    /// Thresholds given in whole percent (and degrees), as a configuration file states them.
    ///
    /// @param cpu_percent machine-wide CPU usage
    /// @param memory_percent share of memory in use
    /// @param swap_percent share of swap in use
    /// @param pressure_percent PSI `some` `avg10`
    /// @param temperature_degrees CPU temperature in degrees Celsius
    [[nodiscard]] static AlertThresholds from_percent(
        std::uint32_t cpu_percent,
        std::uint32_t memory_percent,
        std::uint32_t swap_percent,
        std::uint32_t pressure_percent,
        std::int32_t temperature_degrees);

    [[nodiscard]] bool operator==(const AlertThresholds&) const noexcept = default;
};

/// What an alert is about.
enum class AlertKind : std::uint8_t {
    Cpu,            ///< machine-wide CPU usage
    Memory,         ///< memory in use
    Swap,           ///< swap in use
    CpuPressure,    ///< CPU pressure stall
    MemoryPressure, ///< memory pressure stall
    IoPressure,     ///< I/O pressure stall
    Temperature,    ///< CPU temperature
    FailedUnits,    ///< systemd units in the failed state
};

/// A condition above its threshold, with the reading that caused it.
class Alert {
public:
    /// An alert.
    ///
    /// @param kind what it is about
    /// @param detail the reading that caused it, ready to show
    Alert(AlertKind kind, std::string detail)
        : kind_(kind)
        , detail_(std::move(detail)) {}

    /// What it is about.
    [[nodiscard]] AlertKind kind() const noexcept {
        return kind_;
    }

    /// What it is about, in words (`cpu`, `memory`, `failed units`).
    [[nodiscard]] std::string_view label() const noexcept;

    /// The reading that caused it, such as `95.0%`.
    [[nodiscard]] const std::string& detail() const noexcept {
        return detail_;
    }

    /// The alert as one phrase, such as `cpu 95.0%`.
    [[nodiscard]] std::string to_string() const;

    [[nodiscard]] bool operator==(const Alert&) const noexcept = default;

private:
    AlertKind kind_;
    std::string detail_;
};

/// The level at which `kind` raises an alert, written like its reading (`90.0%`, `85°C`).
///
/// @param kind what the alert is about
/// @param thresholds the configured levels
[[nodiscard]] std::string threshold_text(AlertKind kind, const AlertThresholds& thresholds);

/// Smallest and largest accepted percent for a usage or pressure level.
inline constexpr std::uint32_t MIN_ALERT_PERCENT = 1;
inline constexpr std::uint32_t MAX_ALERT_PERCENT = 100;
/// Smallest and largest accepted temperature level, in degrees Celsius.
inline constexpr std::int32_t MIN_ALERT_TEMPERATURE = 30;
inline constexpr std::int32_t MAX_ALERT_TEMPERATURE = 120;
/// Longest a level may be required to hold before it counts, in seconds.
inline constexpr std::uint32_t MAX_SUSTAIN_SECONDS = 3'600;
/// Longest pause between two firings of the same alert, in seconds.
inline constexpr std::uint32_t MAX_COOLDOWN_SECONDS = 86'400;
/// How long a level must hold before it counts, unless configured.
inline constexpr std::uint32_t DEFAULT_SUSTAIN_SECONDS = 0;
/// The pause between two firings of the same alert, unless configured.
inline constexpr std::uint32_t DEFAULT_COOLDOWN_SECONDS = 300;

/// Everything about alerts the person can adjust: the levels, how long they must hold, and what
/// to do when one fires.
struct AlertSettings {
    AlertThresholds thresholds;                              ///< levels from which a reading counts
    std::uint32_t sustain_seconds = DEFAULT_SUSTAIN_SECONDS; ///< how long a level must hold
    std::uint32_t cooldown_seconds = DEFAULT_COOLDOWN_SECONDS; ///< pause between two firings
    bool notify = false;                                       ///< send a desktop notification
    std::vector<std::string> command; ///< program and arguments to run; empty for none

    [[nodiscard]] bool operator==(const AlertSettings&) const noexcept = default;
};

/// One adjustable value of the alert settings.
enum class AlertField : std::uint8_t {
    Cpu,         ///< machine-wide CPU usage level, in percent
    Memory,      ///< memory level, in percent
    Swap,        ///< swap level, in percent
    Pressure,    ///< pressure-stall level, in percent
    Temperature, ///< CPU temperature level, in degrees
    Sustain,     ///< seconds a level must hold
    Cooldown,    ///< seconds between two firings
    Notify,      ///< desktop notification on or off
    Action,      ///< the command to run
};

/// Every field, in the order the settings screen lists them.
inline constexpr std::array<AlertField, 9> ALL_ALERT_FIELDS = {
    AlertField::Cpu,
    AlertField::Memory,
    AlertField::Swap,
    AlertField::Pressure,
    AlertField::Temperature,
    AlertField::Sustain,
    AlertField::Cooldown,
    AlertField::Notify,
    AlertField::Action,
};

/// The name shown on the settings screen.
///
/// @param field the value
[[nodiscard]] std::string_view alert_field_label(AlertField field) noexcept;

/// The short name used on the command line (`cpu`, `sustain`, `command`).
///
/// @param field the value
[[nodiscard]] std::string_view alert_field_key(AlertField field) noexcept;

/// The field with a command-line name.
///
/// @param key the name
[[nodiscard]] std::optional<AlertField> alert_field_from_key(std::string_view key) noexcept;

/// The unit shown after a numeric field (`%`, `°C`, `s`); empty for the others.
///
/// @param field the value
[[nodiscard]] std::string_view alert_field_unit(AlertField field) noexcept;

/// What a numeric field accepts and how far one step moves it.
struct AlertFieldRange {
    std::uint32_t min;
    std::uint32_t max;
    std::uint32_t step;
};

/// The range of a numeric field.
///
/// @param field the value
/// @return the range, or nothing for the switch and the command
[[nodiscard]] std::optional<AlertFieldRange> alert_field_range(AlertField field) noexcept;

/// A value as text: `90`, `on`, or the command line.
///
/// @param settings the settings to read
/// @param field the value
[[nodiscard]] std::string alert_field_text(const AlertSettings& settings, AlertField field);

/// A numeric value as a number.
///
/// @param settings the settings to read
/// @param field the value
/// @return the number, or nothing for the switch and the command
[[nodiscard]] std::optional<std::uint32_t>
alert_field_number(const AlertSettings& settings, AlertField field);

/// Sets one value from text typed by the person, checking it.
///
/// @param settings the settings to change; left untouched on failure
/// @param field the value
/// @param text a whole number in range, `on`/`off`, or a command line
/// @return nothing on success, or a sentence saying what is accepted
[[nodiscard]] std::expected<void, std::string>
set_alert_field(AlertSettings& settings, AlertField field, std::string_view text);

/// The alerts raised by `model`, in a fixed order.
///
/// @param model the sample to check
/// @param thresholds levels from which a reading counts
[[nodiscard]] std::vector<Alert> evaluate(const Model& model, const AlertThresholds& thresholds);

} // namespace borba::tui
