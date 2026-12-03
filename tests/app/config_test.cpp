#include <chrono>
#include <filesystem>
#include <string>

#include <catch2/catch_test_macros.hpp>
#include <sys/stat.h>

#include "borba/app/config.hpp"
#include "borba/sources/files.hpp"

#include "../sources/fixture.hpp"

namespace borba::app {
namespace {

using sources::testing::TempTree;
using std::chrono::milliseconds;

constexpr std::string_view TEST_PATH = "config.toml";
constexpr std::size_t DEFAULT_HISTORY_LEN = 60;
constexpr std::size_t CUSTOM_HISTORY_LEN = 120;
constexpr std::int32_t CUSTOM_TEMPERATURE = 70;
constexpr std::uint64_t CUSTOM_INTERVAL_MS = 500;
constexpr std::uint64_t TOO_SMALL_INTERVAL_MS = 1;

Overrides flagged(bool Overrides::* flag) {
    Overrides overrides;
    overrides.*flag = true;
    return overrides;
}

Overrides interval(std::uint64_t milliseconds_value) {
    Overrides overrides;
    overrides.interval_ms = milliseconds_value;
    return overrides;
}

FileConfig file(std::string_view text) {
    auto parsed = parse_config(text, TEST_PATH);
    REQUIRE(parsed.has_value());
    return *parsed;
}

Settings settings_of(const FileConfig& config, const Overrides& overrides = {}) {
    auto resolved = resolve_settings(config, overrides);
    REQUIRE(resolved.has_value());
    return *resolved;
}

std::optional<std::string> out_of_range_field(const FileConfig& config) {
    const auto resolved = resolve_settings(config, {});
    if (resolved.has_value()) {
        return std::nullopt;
    }
    const auto* range = std::get_if<config_error::OutOfRange>(&resolved.error());
    return range == nullptr ? std::nullopt : std::optional<std::string>(range->field);
}

TEST_CASE("config: defaults apply without a file") {
    const Settings settings = settings_of(FileConfig{});
    CHECK(settings.interval == milliseconds(1'000));
    CHECK(settings.theme == tui::ThemeKind::Borba);
    CHECK_FALSE(settings.tree);
    CHECK(settings.show_package);
    CHECK(settings.mouse);
    CHECK(settings.history_len == DEFAULT_HISTORY_LEN);
}

TEST_CASE("config: the file overrides defaults and the command line overrides the file") {
    const FileConfig config = file(
        "interval_ms = 2000\ntheme = \"ansi\"\ntree = true\nshow_package = false\nhistory = 120\n");
    const Settings from_file = settings_of(config);
    CHECK(from_file.interval == milliseconds(2'000));
    CHECK(from_file.theme == tui::ThemeKind::Ansi);
    CHECK(from_file.tree);
    CHECK_FALSE(from_file.show_package);
    CHECK(from_file.history_len == CUSTOM_HISTORY_LEN);

    const Settings overridden = settings_of(
        config,
        Overrides{
            .interval_ms = CUSTOM_INTERVAL_MS,
            .theme = ThemeName::Borba,
            .tree = false,
            .hide_package = false,
            .no_mouse = false,
        });
    CHECK(overridden.interval == milliseconds(CUSTOM_INTERVAL_MS));
    CHECK(overridden.theme == tui::ThemeKind::Borba);
    CHECK(overridden.tree); // a flag cannot switch off what the file switched on
}

TEST_CASE("config: the no-package flag hides the column") {
    const Settings settings = settings_of(FileConfig{}, flagged(&Overrides::hide_package));
    CHECK_FALSE(settings.show_package);
}

TEST_CASE("config: the mouse is captured unless the file or the flag says otherwise") {
    CHECK(settings_of(FileConfig{}).mouse);
    CHECK_FALSE(settings_of(file("mouse = false")).mouse);
    CHECK_FALSE(settings_of(file("mouse = true"), flagged(&Overrides::no_mouse)).mouse);
}

TEST_CASE("config: out of range numbers are rejected with the field name") {
    CHECK(out_of_range_field(file("interval_ms = 10")) == "interval_ms");
    CHECK(out_of_range_field(file("interval_ms = 99999")) == "interval_ms");
    CHECK(out_of_range_field(file("history = 1")) == "history");
    CHECK(out_of_range_field(file("history = 9999")) == "history");
    CHECK_FALSE(resolve_settings(FileConfig{}, interval(TOO_SMALL_INTERVAL_MS)).has_value());
}

TEST_CASE("config: unknown keys and wrong types are parse errors") {
    for (const std::string_view text : {
             "colour = \"red\"",
             "interval_ms = \"fast\"",
             "interval_ms = -5",
             "theme = \"neon\"",
             "tree = 3",
             "[",
             "alerts = 1",
         }) {
        const auto parsed = parse_config(text, TEST_PATH);
        REQUIRE_FALSE(parsed.has_value());
        CHECK(std::holds_alternative<config_error::Parse>(parsed.error()));
    }
}

TEST_CASE("config: parse errors name the file and the problem") {
    const auto parsed = parse_config("colour = 1", "/x/config.toml");
    REQUIRE_FALSE(parsed.has_value());
    const std::string message = describe(parsed.error());
    CHECK(message.contains("/x/config.toml"));
    CHECK(message.contains("colour"));
}

TEST_CASE("config: the shipped example is valid and matches the defaults") {
    const std::string path = std::string(BORBA_SOURCE_DIR) + "/packaging/config.example.toml";
    const auto loaded = load_config(path);
    REQUIRE(loaded.has_value());
    CHECK(settings_of(*loaded) == settings_of(FileConfig{}));
}

TEST_CASE("config: alert thresholds default to the screen's defaults and can be changed") {
    CHECK(settings_of(FileConfig{}).alerts == tui::AlertSettings{});

    const Settings custom =
        settings_of(file("[alerts]\ncpu_percent = 75\ntemperature_celsius = 70\n"));
    CHECK(custom.alerts.thresholds.cpu.get() == 750);
    CHECK(custom.alerts.thresholds.temperature_degrees == CUSTOM_TEMPERATURE);
    CHECK(custom.alerts.thresholds.memory == tui::AlertThresholds{}.memory);
}

TEST_CASE("config: alert duration, pause, notification and command come from the file") {
    const Settings none = settings_of(FileConfig{});
    CHECK(none.alerts.sustain_seconds == 0);
    CHECK(none.alerts.cooldown_seconds == tui::DEFAULT_COOLDOWN_SECONDS);
    CHECK_FALSE(none.alerts.notify);
    CHECK(none.alerts.command.empty());

    const Settings custom = settings_of(file(
        "[alerts]\nsustain_seconds = 30\ncooldown_seconds = 600\nnotify = true\n"
        "on_alert = [\"logger\", \"-t\", \"borba terminal\", \"{kind}\"]\n"));
    CHECK(custom.alerts.sustain_seconds == 30);
    CHECK(custom.alerts.cooldown_seconds == 600);
    CHECK(custom.alerts.notify);
    CHECK(
        custom.alerts.command ==
        std::vector<std::string>{"logger", "-t", "borba terminal", "{kind}"});
}

TEST_CASE("config: the new alert keys are checked like the others") {
    CHECK(out_of_range_field(file("[alerts]\nsustain_seconds = 3601")) == "alerts.sustain_seconds");
    CHECK(
        out_of_range_field(file("[alerts]\ncooldown_seconds = 86401")) ==
        "alerts.cooldown_seconds");
    CHECK_FALSE(parse_config("[alerts]\nnotify = 1", TEST_PATH).has_value());
    CHECK_FALSE(parse_config("[alerts]\non_alert = \"logger\"", TEST_PATH).has_value());
    CHECK_FALSE(parse_config("[alerts]\non_alert = [1, 2]", TEST_PATH).has_value());
}

TEST_CASE("config: the settings file path follows XDG state, then home") {
    CHECK(default_state_path("/state", "/home/a") == "/state/borba-terminal/settings.toml");
    CHECK(
        default_state_path(std::nullopt, "/home/a") ==
        "/home/a/.local/state/borba-terminal/settings.toml");
    CHECK(default_state_path("", "/home/a") == "/home/a/.local/state/borba-terminal/settings.toml");
    CHECK_FALSE(default_state_path(std::nullopt, std::nullopt).has_value());
}

TEST_CASE("config: what was adjusted on screen wins over the file, key by key") {
    const FileConfig written =
        file("interval_ms = 2000\n[alerts]\ncpu_percent = 80\nnotify = true\n");
    const FileConfig adjusted = file("[alerts]\ncpu_percent = 70\nsustain_seconds = 10\n");

    const Settings merged = settings_of(merge_config(written, adjusted));

    CHECK(merged.interval == std::chrono::milliseconds(2'000));
    CHECK(merged.alerts.thresholds.cpu.get() == 700);
    CHECK(merged.alerts.sustain_seconds == 10);
    CHECK(merged.alerts.notify);
}

TEST_CASE("config: saved alert settings are written privately and read back identically") {
    const TempTree tree;
    const std::string path = (tree.root() / "state" / "settings.toml").string();
    tui::AlertSettings settings;
    settings.thresholds = tui::AlertThresholds::from_percent(75, 80, 85, 30, 70);
    settings.sustain_seconds = 20;
    settings.cooldown_seconds = 90;
    settings.notify = true;
    settings.command = {"logger", "-t", "borba terminal", "{kind} {value}"};

    REQUIRE(save_alert_settings(path, settings).has_value());
    REQUIRE(save_alert_settings(path, settings).has_value()); // replacing is fine

    struct stat info{};
    REQUIRE(::stat(path.c_str(), &info) == 0);
    CHECK((info.st_mode & 0777) == 0600);
    CHECK_FALSE(std::filesystem::exists(path + ".tmp"));
    const auto loaded = load_config(path);
    REQUIRE(loaded.has_value());
    CHECK(settings_of(*loaded).alerts == settings);
}

TEST_CASE("config: alert values out of range name their field") {
    CHECK(out_of_range_field(file("[alerts]\ncpu_percent = 0")) == "alerts.cpu_percent");
    CHECK(out_of_range_field(file("[alerts]\nmemory_percent = 101")) == "alerts.memory_percent");
    CHECK(
        out_of_range_field(file("[alerts]\ntemperature_celsius = 5")) ==
        "alerts.temperature_celsius");
    CHECK_FALSE(parse_config("[alerts]\ncolour = 1", TEST_PATH).has_value());
}

TEST_CASE("config: the recorder is off by default with a three minute window") {
    const Settings none = settings_of(FileConfig{});
    CHECK_FALSE(none.recorder.enabled);
    CHECK(none.recorder.mode == tui::RecorderMode::Rolling);
    CHECK(none.recorder.window_seconds == 180);
    CHECK(none.recorder.max_megabytes == 256);
    CHECK(none.recorder.kept_processes == 40);
}

TEST_CASE("config: the recorder keys are read and checked") {
    const Settings custom = settings_of(file(
        "[recorder]\nenabled = true\nmode = \"permanent\"\nwindow_seconds = 600\n"
        "max_megabytes = 64\ntop_processes = 20\n"));
    CHECK(custom.recorder.enabled);
    CHECK(custom.recorder.mode == tui::RecorderMode::Permanent);
    CHECK(custom.recorder.window_seconds == 600);
    CHECK(custom.recorder.max_megabytes == 64);
    CHECK(custom.recorder.kept_processes == 20);

    CHECK(out_of_range_field(file("[recorder]\nwindow_seconds = 29")) == "recorder.window_seconds");
    CHECK(out_of_range_field(file("[recorder]\nmax_megabytes = 0")) == "recorder.max_megabytes");
    CHECK(out_of_range_field(file("[recorder]\ntop_processes = 201")) == "recorder.top_processes");
    CHECK_FALSE(parse_config("[recorder]\nmode = \"forever\"", TEST_PATH).has_value());
    CHECK_FALSE(parse_config("[recorder]\nenabled = 1", TEST_PATH).has_value());
    CHECK_FALSE(parse_config("[recorder]\ncolour = 1", TEST_PATH).has_value());
    CHECK_FALSE(parse_config("recorder = 1", TEST_PATH).has_value());
}

TEST_CASE("config: recorder settings are kept without losing the alert settings, and back") {
    const TempTree tree;
    const std::string path = (tree.root() / "settings.toml").string();
    tui::AlertSettings alerts;
    alerts.thresholds = tui::AlertThresholds::from_percent(70, 90, 90, 20, 85);
    tui::RecorderSettings recorder;
    recorder.enabled = true;
    recorder.mode = tui::RecorderMode::Permanent;
    recorder.window_seconds = 90;

    REQUIRE(save_alert_settings(path, alerts).has_value());
    REQUIRE(save_recorder_settings(path, recorder).has_value());
    auto loaded = load_config(path);
    REQUIRE(loaded.has_value());
    CHECK(settings_of(*loaded).alerts == alerts);
    CHECK(settings_of(*loaded).recorder == recorder);

    recorder.enabled = false;
    REQUIRE(save_recorder_settings(path, recorder).has_value());
    tui::AlertSettings other = alerts;
    other.cooldown_seconds = 5;
    REQUIRE(save_alert_settings(path, other).has_value());
    loaded = load_config(path);
    REQUIRE(loaded.has_value());
    CHECK(settings_of(*loaded).alerts == other);
    CHECK(settings_of(*loaded).recorder == recorder);
}

TEST_CASE("config: what the recorder adjusted on screen wins over the file, key by key") {
    const FileConfig written = file("[recorder]\nenabled = false\nwindow_seconds = 300\n");
    const FileConfig adjusted = file("[recorder]\nenabled = true\n");
    const Settings merged = settings_of(merge_config(written, adjusted));
    CHECK(merged.recorder.enabled);
    CHECK(merged.recorder.window_seconds == 300);
}

TEST_CASE("config: the path follows XDG, then home") {
    CHECK(default_path("/xdg", "/home/a") == "/xdg/borba-terminal/config.toml");
    CHECK(default_path(std::nullopt, "/home/a") == "/home/a/.config/borba-terminal/config.toml");
    CHECK(default_path("", "/home/a") == "/home/a/.config/borba-terminal/config.toml");
    CHECK_FALSE(default_path(std::nullopt, std::nullopt).has_value());
    CHECK_FALSE(default_path(std::nullopt, "").has_value());
}

TEST_CASE("config: a missing file is all defaults and a directory is a read error") {
    const auto missing = load_config("/nonexistent/borba-terminal.toml");
    REQUIRE(missing.has_value());
    CHECK(*missing == FileConfig{});

    const auto directory = load_config("/tmp");
    REQUIRE_FALSE(directory.has_value());
    CHECK(std::holds_alternative<config_error::Read>(directory.error()));
}

} // namespace
} // namespace borba::app
