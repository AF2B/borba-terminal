#include <chrono>

#include <catch2/catch_test_macros.hpp>

#include "borba/app/alert_watcher.hpp"

namespace borba::app {
namespace {

using namespace std::chrono_literals;
using tui::Alert;
using tui::AlertKind;

constexpr std::uint32_t FIVE_SECONDS = 5;
constexpr std::uint32_t THREE_SECONDS = 3;

tui::AlertSettings settings(std::uint32_t sustain, std::uint32_t cooldown) {
    tui::AlertSettings result;
    result.sustain_seconds = sustain;
    result.cooldown_seconds = cooldown;
    return result;
}

std::vector<Alert> cpu_high() {
    return {Alert(AlertKind::Cpu, "95.0%")};
}

std::size_t fired(AlertWatcher& watcher, const std::vector<Alert>& alerts) {
    return watcher.observe(alerts, tui::AlertThresholds{}).size();
}

TEST_CASE("watcher: with no waiting an alert fires on its first sample") {
    AlertWatcher watcher(settings(0, 0), 1s);
    const auto due = watcher.observe(cpu_high(), tui::AlertThresholds{});
    REQUIRE(due.size() == 1);
    CHECK(due.front().kind == AlertKind::Cpu);
    CHECK(due.front().label == "cpu");
    CHECK(due.front().detail == "95.0%");
    CHECK(due.front().threshold == "90.0%");
}

TEST_CASE("watcher: a level must hold for the whole duration before it fires") {
    AlertWatcher watcher(settings(THREE_SECONDS, 0), 1s);
    CHECK(fired(watcher, cpu_high()) == 0);
    CHECK(fired(watcher, cpu_high()) == 0);
    CHECK(fired(watcher, cpu_high()) == 1);
}

TEST_CASE("watcher: dropping below the level starts the count again") {
    AlertWatcher watcher(settings(THREE_SECONDS, 0), 1s);
    CHECK(fired(watcher, cpu_high()) == 0);
    CHECK(fired(watcher, cpu_high()) == 0);
    CHECK(fired(watcher, {}) == 0);
    CHECK(fired(watcher, cpu_high()) == 0);
    CHECK(fired(watcher, cpu_high()) == 0);
    CHECK(fired(watcher, cpu_high()) == 1);
}

TEST_CASE("watcher: the duration is counted in samples of the sampling interval") {
    AlertWatcher watcher(settings(THREE_SECONDS, 0), 500ms);
    for (int sample = 1; sample < 6; ++sample) {
        CHECK(fired(watcher, cpu_high()) == 0);
    }
    CHECK(fired(watcher, cpu_high()) == 1);
}

TEST_CASE("watcher: after firing, the same alert stays quiet for the pause") {
    AlertWatcher watcher(settings(0, FIVE_SECONDS), 1s);
    CHECK(fired(watcher, cpu_high()) == 1);
    for (int sample = 1; sample < static_cast<int>(FIVE_SECONDS); ++sample) {
        CHECK(fired(watcher, cpu_high()) == 0);
    }
    CHECK(fired(watcher, cpu_high()) == 1);
}

TEST_CASE("watcher: the pause runs on even while the alert is gone") {
    AlertWatcher watcher(settings(0, THREE_SECONDS), 1s);
    CHECK(fired(watcher, cpu_high()) == 1);
    CHECK(fired(watcher, {}) == 0);
    CHECK(fired(watcher, {}) == 0);
    CHECK(fired(watcher, cpu_high()) == 1);
}

TEST_CASE("watcher: each kind of alert is counted on its own") {
    AlertWatcher watcher(settings(THREE_SECONDS, FIVE_SECONDS), 1s);
    const std::vector<Alert> both = {
        Alert(AlertKind::Cpu, "95.0%"), Alert(AlertKind::Memory, "91.0%")};
    CHECK(fired(watcher, both) == 0);
    CHECK(fired(watcher, {Alert(AlertKind::Memory, "91.0%")}) == 0);
    CHECK(fired(watcher, both) == 1); // memory has held three samples in a row, cpu has not
}

TEST_CASE("watcher: new settings apply to what has been counted so far") {
    AlertWatcher watcher(settings(FIVE_SECONDS, 0), 1s);
    CHECK(fired(watcher, cpu_high()) == 0);
    CHECK(fired(watcher, cpu_high()) == 0);
    watcher.configure(settings(THREE_SECONDS, 0));
    CHECK(fired(watcher, cpu_high()) == 1);
}

} // namespace
} // namespace borba::app
