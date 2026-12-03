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

TEST_CASE("alerts: every field has a distinct command-line name that finds it again") {
    for (const AlertField field : ALL_ALERT_FIELDS) {
        CHECK(alert_field_from_key(alert_field_key(field)) == field);
    }
    CHECK_FALSE(alert_field_from_key("nope").has_value());
}

TEST_CASE("alerts: a numeric field is set from text, in range, and read back") {
    AlertSettings settings;
    REQUIRE(set_alert_field(settings, AlertField::Cpu, "75").has_value());
    CHECK(settings.thresholds.cpu.get() == 750);
    CHECK(alert_field_number(settings, AlertField::Cpu) == 75);
    REQUIRE(set_alert_field(settings, AlertField::Pressure, " 30 ").has_value());
    CHECK(alert_field_text(settings, AlertField::Pressure) == "30");
    REQUIRE(set_alert_field(settings, AlertField::Temperature, "70").has_value());
    CHECK(settings.thresholds.temperature_degrees == 70);
    REQUIRE(set_alert_field(settings, AlertField::Sustain, "45").has_value());
    CHECK(settings.sustain_seconds == 45);
    REQUIRE(set_alert_field(settings, AlertField::Cooldown, "0").has_value());
    CHECK(settings.cooldown_seconds == 0);
}

TEST_CASE("alerts: a value out of range or not a number is refused and changes nothing") {
    AlertSettings settings;
    const AlertSettings before = settings;
    for (const std::string_view bad : {"0", "101", "-5", "ten", "", "7.5"}) {
        const auto result = set_alert_field(settings, AlertField::Cpu, bad);
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error().contains("from 1 to 100"));
    }
    CHECK_FALSE(set_alert_field(settings, AlertField::Temperature, "29").has_value());
    CHECK_FALSE(set_alert_field(settings, AlertField::Sustain, "3601").has_value());
    CHECK(settings == before);
}

TEST_CASE("alerts: the switch and the command are set from text") {
    AlertSettings settings;
    REQUIRE(set_alert_field(settings, AlertField::Notify, "on").has_value());
    CHECK(settings.notify);
    CHECK(alert_field_text(settings, AlertField::Notify) == "on");
    REQUIRE(set_alert_field(settings, AlertField::Notify, "No").has_value());
    CHECK_FALSE(settings.notify);
    CHECK_FALSE(set_alert_field(settings, AlertField::Notify, "maybe").has_value());

    REQUIRE(
        set_alert_field(settings, AlertField::Action, R"(logger -t "borba terminal")").has_value());
    CHECK(settings.command == std::vector<std::string>{"logger", "-t", "borba terminal"});
    CHECK(alert_field_text(settings, AlertField::Action) == R"(logger -t "borba terminal")");
    CHECK_FALSE(set_alert_field(settings, AlertField::Action, "a \"b").has_value());
    REQUIRE(set_alert_field(settings, AlertField::Action, "").has_value());
    CHECK(settings.command.empty());
}

TEST_CASE("alerts: each kind states its threshold the way the reading is written") {
    const AlertThresholds levels;
    CHECK(threshold_text(AlertKind::Cpu, levels) == "90.0%");
    CHECK(threshold_text(AlertKind::CpuPressure, levels) == "20.00%");
    CHECK(threshold_text(AlertKind::Temperature, levels) == "85°C");
    CHECK(threshold_text(AlertKind::FailedUnits, levels) == "1");
}

} // namespace
} // namespace borba::tui
