#include "borba/app/alert_watcher.hpp"

#include <algorithm>

namespace borba::app {

namespace {

constexpr std::int64_t MILLIS_PER_SECOND = 1'000;

} // namespace

AlertWatcher::AlertWatcher(const tui::AlertSettings& settings, std::chrono::milliseconds interval)
    : interval_(std::max(interval, std::chrono::milliseconds(1))) {
    configure(settings);
}

std::uint32_t AlertWatcher::samples_in(std::uint32_t seconds) const noexcept {
    const std::int64_t millis = static_cast<std::int64_t>(seconds) * MILLIS_PER_SECOND;
    const std::int64_t step = interval_.count();
    return static_cast<std::uint32_t>((millis + step - 1) / step);
}

void AlertWatcher::configure(const tui::AlertSettings& settings) {
    // Even "no waiting" needs the alert to be present in the sample that fires it.
    sustain_samples_ = std::max<std::uint32_t>(samples_in(settings.sustain_seconds), 1);
    cooldown_samples_ = samples_in(settings.cooldown_seconds);
}

std::vector<Firing> AlertWatcher::observe(
    const std::vector<tui::Alert>& alerts, const tui::AlertThresholds& thresholds) {
    for (auto& [kind, state] : states_) {
        if (state.pause_left > 0) {
            --state.pause_left;
        }
        const bool present = std::ranges::any_of(
            alerts, [kind](const tui::Alert& alert) { return alert.kind() == kind; });
        if (!present) {
            state.held = 0;
        }
    }

    std::vector<Firing> due;
    for (const tui::Alert& alert : alerts) {
        State& state = states_[alert.kind()];
        ++state.held;
        if (state.held >= sustain_samples_ && state.pause_left == 0) {
            state.pause_left = cooldown_samples_;
            due.push_back(
                Firing{
                    .kind = alert.kind(),
                    .label = std::string(alert.label()),
                    .detail = alert.detail(),
                    .threshold = tui::threshold_text(alert.kind(), thresholds),
                });
        }
    }
    return due;
}

} // namespace borba::app
