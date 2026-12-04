#include <filesystem>
#include <fstream>
#include <sstream>

#include <catch2/catch_test_macros.hpp>
#include <sys/stat.h>

#include "borba/app/recording.hpp"
#include "borba/core/process.hpp"
#include "borba/core/text.hpp"

#include "../sources/fixture.hpp"

namespace borba::app {
namespace {

using sources::testing::TempTree;

constexpr std::size_t TEST_HISTORY = 4;
constexpr std::size_t SAMPLES_IN_HISTORY_TEST = 6;
constexpr std::uint32_t RECORDED_SAMPLES = 2;
constexpr std::uint64_t LIVE_INTERVAL_MS = 200;
constexpr std::int32_t TEMPERATURE_MILLI = 61'000;
constexpr mode_t PERMISSION_BITS = 0777;
constexpr mode_t OWNER_ONLY = 0600;

tui::Model sample_model() {
    const auto parsed =
        core::parse_process_stat("42 (x) S 1 1 1 0 -1 0 0 0 0 0 0 0 0 0 20 5 3 0 9 1 1 0");
    REQUIRE(parsed.has_value());
    tui::Model model = tui::Model::empty(TEST_HISTORY);
    model.kernel_release = "7.2.1-arch1";
    model.uptime = std::chrono::seconds(90);
    model.load =
        core::parse_loadavg("1.25 0.50 0.05 1/100 1\n")
            .value_or(core::LoadAvg(core::Hundredths(0), core::Hundredths(0), core::Hundredths(0)));
    model.cores = {core::Permille(100), core::Permille(900)};
    model.cpu_history.push(500);
    model.memory =
        core::parse_meminfo(
            "MemTotal: 1000 kB\nMemFree: 100 kB\nMemAvailable: 400 kB\n"
            "SwapTotal: 200 kB\nSwapFree: 150 kB\n")
            .value_or(
                core::MemInfo(core::Bytes(0), core::Bytes(0), core::Bytes(0), core::Bytes(0)));
    model.temperature = core::MilliCelsius(TEMPERATURE_MILLI);
    model.pressure.cpu =
        core::parse_pressure(
            "some avg10=1.50 avg60=2.00 avg300=0.10 total=1\n"
            "full avg10=0.00 avg60=0.00 avg300=0.00 total=0\n")
            .value_or(
                core::Pressure(
                    core::PressureLine(
                        core::Hundredths(0), core::Hundredths(0), core::Hundredths(0)),
                    std::nullopt));
    model.pressure.io = std::nullopt;
    model.processes = {tui::ProcessRow{
        .pid = parsed->pid(),
        .start_time = parsed->id().start_time(),
        .parent = parsed->parent(),
        .user = "borba",
        .state = core::ProcessState::Sleeping,
        .cpu = core::Permille(250),
        .memory = core::Bytes(4'096),
        .nice = parsed->nice(),
        .threads = parsed->threads(),
        .unit = "app.scope",
        .package = "pkg",
        .app = "Tool App",
        .command = R"(/usr/bin/tool --flag "quoted")",
    }};
    model.services = core::parse_systemctl_units(
        "a.service loaded failed failed The A service\nb.timer loaded active waiting B timer\n");
    core::History<std::uint64_t> received(TEST_HISTORY);
    received.push(2'048);
    core::History<std::uint64_t> sent(TEST_HISTORY);
    sent.push(0);
    model.network = {tui::NetRow{
        .name = "eth0",
        .received = core::BytesPerSecond(2'048),
        .sent = std::nullopt,
        .received_history = received,
        .sent_history = sent,
    }};
    model.disks = {tui::DiskRow{"nvme0n1", core::BytesPerSecond(1), core::BytesPerSecond(2)}};
    model.mounts = {tui::MountRow{"/", "ext4", core::Bytes(1'000), core::Bytes(400)}};
    model.cgroups = {
        tui::CgroupRow{
            .kind = core::CgroupKind::Slice,
            .name = "system.slice",
            .depth = 0,
            .cpu = core::Permille(75),
            .memory = core::Bytes(8'192),
            .read = core::BytesPerSecond(1),
            .written = std::nullopt,
            .processes = 12,
        },
        tui::CgroupRow{
            .kind = core::CgroupKind::Service,
            .name = "docker.service",
            .depth = 1,
            .cpu = std::nullopt,
            .memory = std::nullopt,
            .read = std::nullopt,
            .written = core::BytesPerSecond(2),
            .processes = std::nullopt,
        },
    };
    return model;
}

std::string line_of(CommandLines commands) {
    return model_json(sample_model(), commands).render();
}

std::string write(const TempTree& tree, std::string_view name, std::string_view contents) {
    tree.write(name, contents);
    return (tree.root() / name).string();
}

TEST_CASE("recording: a snapshot with commands loads back as the same model") {
    const TempTree tree;
    const std::string path = write(tree, "round.jsonl", line_of(CommandLines::Include) + "\n");

    const auto loaded = load_recording(path, TEST_HISTORY);

    REQUIRE(loaded.has_value());
    REQUIRE(loaded->size() == 1);
    CHECK(loaded->front() == sample_model());
}

TEST_CASE("recording: a recording from before the Cgroups tab loads with no cgroups") {
    const TempTree tree;
    std::string line = line_of(CommandLines::Omit);
    const std::size_t at = line.find(R"(,"cgroups":[)");
    REQUIRE(at != std::string::npos);
    line.erase(at, line.find(']', at) - at + 1);
    const std::string path = write(tree, "old.jsonl", line + "\n");

    const auto loaded = load_recording(path, TEST_HISTORY);

    REQUIRE(loaded.has_value());
    CHECK(loaded->front().cgroups.empty());
}

TEST_CASE("recording: without commands the program name is shown instead") {
    const TempTree tree;
    const std::string path = write(tree, "none.jsonl", line_of(CommandLines::Omit) + "\n");

    const auto loaded = load_recording(path, TEST_HISTORY);

    REQUIRE(loaded.has_value());
    CHECK(loaded->front().processes.front().command == "tool");
}

TEST_CASE("recording: histories grow along the recording and are bounded") {
    const TempTree tree;
    std::string contents;
    for (std::size_t index = 0; index < SAMPLES_IN_HISTORY_TEST; ++index) {
        contents += line_of(CommandLines::Omit) + "\n";
    }
    const std::string path = write(tree, "history.jsonl", contents);

    const auto loaded = load_recording(path, TEST_HISTORY);

    REQUIRE(loaded.has_value());
    REQUIRE(loaded->size() == SAMPLES_IN_HISTORY_TEST);
    CHECK((*loaded)[0].cpu_history.values().size() == 1);
    CHECK((*loaded)[2].cpu_history.values().size() == 3);
    CHECK((*loaded)[5].cpu_history.values().size() == TEST_HISTORY);
    CHECK((*loaded)[5].network[0].received_history.values().size() == TEST_HISTORY);
}

TEST_CASE("recording: a cut off last line is ignored but a broken middle line is an error") {
    const TempTree tree;
    const std::string line = line_of(CommandLines::Omit);
    const std::string cut = write(tree, "cut.jsonl", line + "\n" + line.substr(0, line.size() / 2));
    const auto loaded = load_recording(cut, TEST_HISTORY);
    REQUIRE(loaded.has_value());
    CHECK(loaded->size() == 1);

    const std::string broken = write(tree, "broken.jsonl", line + "\nnot json\n" + line + "\n");
    const auto failed = load_recording(broken, TEST_HISTORY);
    REQUIRE_FALSE(failed.has_value());
    const auto* syntax = std::get_if<recording_error::Syntax>(&failed.error());
    REQUIRE(syntax != nullptr);
    CHECK(syntax->line == 2);
}

TEST_CASE("recording: missing fields name the line and the field") {
    const TempTree tree;
    const auto missing =
        load_recording(write(tree, "field.jsonl", "{\"kernel\":\"x\"}\n"), TEST_HISTORY);
    REQUIRE_FALSE(missing.has_value());
    const auto* field = std::get_if<recording_error::Field>(&missing.error());
    REQUIRE(field != nullptr);
    CHECK(field->line == 1);
    CHECK(describe(missing.error()).contains("line 1"));

    const auto empty = load_recording(write(tree, "empty.jsonl", "\n\n"), TEST_HISTORY);
    REQUIRE_FALSE(empty.has_value());
    CHECK(std::holds_alternative<recording_error::Empty>(empty.error()));

    const auto absent = load_recording("/nonexistent/recording.jsonl", TEST_HISTORY);
    REQUIRE_FALSE(absent.has_value());
    CHECK(std::holds_alternative<recording_error::Io>(absent.error()));
}

TEST_CASE("recording: it refuses to overwrite and keeps the file private") {
    const TempTree tree;
    const std::string path = (tree.root() / "private.jsonl").string();
    Overrides overrides;
    overrides.interval_ms = LIVE_INTERVAL_MS;
    const auto settings = resolve_settings(FileConfig{}, overrides);
    REQUIRE(settings.has_value());

    const auto done = record(*settings, path, RECORDED_SAMPLES, CommandLines::Omit);

    REQUIRE(done.has_value());
    struct stat info{};
    REQUIRE(::stat(path.c_str(), &info) == 0);
    CHECK((info.st_mode & PERMISSION_BITS) == OWNER_ONLY);
    const auto models = load_recording(path, settings->history_len);
    REQUIRE(models.has_value());
    CHECK(models->size() == RECORDED_SAMPLES);
    CHECK_FALSE((*models)[1].processes.empty());

    const auto again = record(*settings, path, 1, CommandLines::Omit);
    REQUIRE_FALSE(again.has_value());
    CHECK(describe(again.error()).contains("exists"));
}

TEST_CASE("recording: a recording from before the APP column shows the program name") {
    const TempTree tree;
    std::string line = line_of(CommandLines::Omit);
    const std::string key = R"("app":"Tool App",)";
    const std::size_t at = line.find(key);
    REQUIRE(at != std::string::npos);
    line.erase(at, key.size());
    const std::string path = write(tree, "noapp.jsonl", line + "\n");

    const auto loaded = load_recording(path, TEST_HISTORY);

    REQUIRE(loaded.has_value());
    CHECK(loaded->front().processes.front().app == "tool");
}

} // namespace
} // namespace borba::app
