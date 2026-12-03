/// @file
/// Decides when an alert has lasted long enough, and been quiet long enough, to act on.

#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "borba/tui/alerts.hpp"

namespace borba::app {

/// An alert that is due: what it is about, the reading and the level it crossed.
struct Firing {
    tui::AlertKind kind;   ///< what it is about
    std::string label;     ///< `cpu`, `memory`, `failed units`
    std::string detail;    ///< the reading, such as `95.0%`
    std::string threshold; ///< the level, such as `90.0%`

    [[nodiscard]] bool operator==(const Firing&) const noexcept = default;
};

/// Counts, sample by sample, how long each alert has held and when it last fired.
///
/// Time is counted in samples (converted from the configured seconds and the sampling interval),
/// so the logic needs no clock and is exact in tests.
class AlertWatcher {
public:
    /// A watcher with no history.
    ///
    /// @param settings how long a level must hold and how long to pause after firing
    /// @param interval time between two samples
    AlertWatcher(const tui::AlertSettings& settings, std::chrono::milliseconds interval);

    /// Applies new settings; what each alert has accumulated so far is kept.
    ///
    /// @param settings how long a level must hold and how long to pause after firing
    void configure(const tui::AlertSettings& settings);

    /// Feeds one sample.
    ///
    /// @param alerts the alerts raised by that sample
    /// @param thresholds the levels, to say what each alert crossed
    /// @return the alerts that are due now: held for the whole duration and out of their pause
    [[nodiscard]] std::vector<Firing>
    observe(const std::vector<tui::Alert>& alerts, const tui::AlertThresholds& thresholds);

private:
    struct State {
        std::uint32_t held = 0;       ///< consecutive samples the alert was present
        std::uint32_t pause_left = 0; ///< samples until it may fire again
    };

    [[nodiscard]] std::uint32_t samples_in(std::uint32_t seconds) const noexcept;

    std::chrono::milliseconds interval_;
    std::uint32_t sustain_samples_ = 1;
    std::uint32_t cooldown_samples_ = 0;
    std::map<tui::AlertKind, State> states_;
};

} // namespace borba::app
