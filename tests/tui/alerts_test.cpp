#include <catch2/catch_test_macros.hpp>

#include "borba/tui/alerts.hpp"

namespace borba::tui {
namespace {

constexpr std::string_view MEMINFO =
    "MemTotal: 1000 kB\nMemFree: 0 kB\nMemAvailable: 40 kB\nSwapTotal: 1000 kB\nSwapFree: 900 kB\n";

Model calm() {
    Model model = Model::empty(4);
    model.cpu_history.push(100);
    return model;
}

std::vector<std::string> texts(const Model& model, const AlertThresholds& thresholds = {}) {
    std::vector<std::string> shown;
    for (const Alert& alert : evaluate(model, thresholds)) {
        shown.push_back(alert.to_string());
    }
    return shown;
}

TEST_CASE("alerts: a calm machine raises nothing") {
    CHECK(texts(calm()).empty());
}

TEST_CASE("alerts: each reading above its threshold raises one alert") {
    Model model = calm();
    model.cpu_history.push(950);
    model.memory = *core::parse_meminfo(MEMINFO);
    model.pressure.memory = *core::parse_pressure(
        "some avg10=31.50 avg60=1.00 avg300=0.00 total=1\n"
        "full avg10=0.00 avg60=0.00 avg300=0.00 total=0\n");
    model.temperature = core::MilliCelsius(91'000);
    model.services = core::parse_systemctl_units(
        "a.service loaded failed failed A\nb.service loaded failed failed B\n"
        "c.service loaded active running C\n");

    CHECK(
        texts(model) == std::vector<std::string>{
                            "cpu 95.0%",
                            "memory 96.0%",
                            "memory pressure 31.50%",
                            "temperature 91°C",
                            "failed units 2",
                        });
}

TEST_CASE("alerts: swap only counts when there is swap") {
    Model model = calm();
    model.memory = *core::parse_meminfo(
        "MemTotal: 1000 kB\nMemFree: 900 kB\nMemAvailable: 900 kB\nSwapTotal: 0 kB\nSwapFree: 0 "
        "kB\n");
    CHECK(texts(model).empty());

    model.memory = *core::parse_meminfo(
        "MemTotal: 1000 kB\nMemFree: 900 kB\nMemAvailable: 900 kB\nSwapTotal: 1000 kB\nSwapFree: "
        "50 kB\n");
    CHECK(texts(model) == std::vector<std::string>{"swap 95.0%"});
}

TEST_CASE("alerts: thresholds come from percent and are inclusive") {
    const AlertThresholds thresholds = AlertThresholds::from_percent(50, 60, 70, 80, 90);
    CHECK(thresholds.cpu.get() == 500);
    CHECK(thresholds.pressure.get() == 8'000);

    Model model = calm();
    model.cpu_history.push(500);
    CHECK(evaluate(model, thresholds).size() == 1);
    model.cpu_history.push(499);
    CHECK(evaluate(model, thresholds).empty());
}

TEST_CASE("alerts: missing readings raise nothing") {
    Model model = Model::empty(4);
    model.services = std::unexpected(std::string("no systemd"));
    CHECK(texts(model).empty());
}

} // namespace
} // namespace borba::tui
