/// @file
/// Alerts: conditions of the machine that deserve attention without anyone looking at a tab.

#pragma once

#include <cstdint>
#include <string>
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

    /// The alert as one phrase, such as `cpu 95.0%`.
    [[nodiscard]] std::string to_string() const;

    [[nodiscard]] bool operator==(const Alert&) const noexcept = default;

private:
    AlertKind kind_;
    std::string detail_;
};

/// The alerts raised by `model`, in a fixed order.
///
/// @param model the sample to check
/// @param thresholds levels from which a reading counts
[[nodiscard]] std::vector<Alert> evaluate(const Model& model, const AlertThresholds& thresholds);

} // namespace borba::tui
