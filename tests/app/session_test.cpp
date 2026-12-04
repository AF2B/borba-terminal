#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "borba/app/session.hpp"
#include "borba/core/process.hpp"

#include "../sources/fixture.hpp"

namespace borba::app {
namespace {

using namespace std::chrono_literals;
namespace cmd = tui::command;

constexpr std::size_t RECORDED_SAMPLES = 3;
constexpr std::uint32_t TEST_PID = 42;
constexpr std::uint64_t TEST_START_TIME = 1;

Settings settings() {
    const auto resolved = resolve_settings(FileConfig{}, Overrides{});
    REQUIRE(resolved.has_value());
    return *resolved;
}

std::vector<tui::Model> recorded(std::size_t samples) {
    std::vector<tui::Model> models;
    for (std::size_t index = 0; index < samples; ++index) {
        tui::Model model = tui::Model::empty(4);
        model.kernel_release = "sample-" + std::to_string(index);
        models.push_back(std::move(model));
    }
    return models;
}

TerminalGate direct_gate() {
    return [](const std::function<void()>& work) {
        work();
    };
}

Session live() {
    return Session(settings(), std::make_shared<EventQueue>(), std::nullopt, direct_gate());
}

Session
replaying(std::chrono::milliseconds interval, Events events = std::make_shared<EventQueue>()) {
    return Session(
        settings(), std::move(events), Replay(recorded(RECORDED_SAMPLES), interval), direct_gate());
}

core::ProcessId some_process() {
    return core::ProcessId(core::Pid(TEST_PID), core::StartTime(TEST_START_TIME));
}

std::string message_of(const Session& session) {
    return session.app().message.has_value() ? session.app().message->text : std::string{};
}

TEST_CASE("session: q quits and an ordinary key does not") {
    Session session = live();
    CHECK(session.press(tui::Key::of(U'j')) == Flow::Continue);
    CHECK(session.press(tui::Key::of(U'q')) == Flow::Quit);
    CHECK(session.run(cmd::Quit{}) == Flow::Quit);
}

TEST_CASE("session: a worker failure becomes a visible error message") {
    const Events events = std::make_shared<EventQueue>();
    Session session(settings(), events, std::nullopt, direct_gate());

    REQUIRE(events->send(event::Failure{"sampler broke"}));
    session.idle();

    CHECK(message_of(session) == "sampler broke");
    REQUIRE(session.app().message.has_value());
    CHECK(session.app().message->kind == tui::MessageKind::Error);
}

TEST_CASE("session: an outcome becomes an info or an error message") {
    const Events events = std::make_shared<EventQueue>();
    Session session(settings(), events, std::nullopt, direct_gate());

    REQUIRE(events->send(event::Outcome{std::string("restart a.service: done")}));
    session.idle();
    CHECK(message_of(session) == "restart a.service: done");
    CHECK(session.app().message->kind == tui::MessageKind::Info);

    REQUIRE(events->send(event::Outcome{std::unexpected(std::string("stop b failed"))}));
    session.idle();
    CHECK(session.app().message->kind == tui::MessageKind::Error);
}

TEST_CASE("session: a new sample reaches the screen") {
    const Events events = std::make_shared<EventQueue>();
    Session session(settings(), events, std::nullopt, direct_gate());
    tui::Model model = tui::Model::empty(4);
    model.kernel_release = "fresh";

    REQUIRE(events->send(event::Model{std::move(model)}));
    session.idle();

    CHECK(session.app().model.kernel_release == "fresh");
}

TEST_CASE("session: a recording starts on its first sample and steps with the arrows") {
    Session session = replaying(1h);
    CHECK(session.app().model.kernel_release == "sample-0");
    CHECK(session.app().replay == std::pair<std::size_t, std::size_t>{0, RECORDED_SAMPLES});

    (void)session.press(tui::Key::named(tui::Key::Kind::Right));
    CHECK(session.app().model.kernel_release == "sample-1");
    (void)session.press(tui::Key::named(tui::Key::Kind::Right));
    (void)session.press(tui::Key::named(tui::Key::Kind::Right));
    CHECK(session.app().model.kernel_release == "sample-2");
    (void)session.press(tui::Key::named(tui::Key::Kind::Left));
    CHECK(session.app().model.kernel_release == "sample-1");
}

TEST_CASE("session: a recording advances by itself unless paused") {
    Session running = replaying(0ms);
    running.idle();
    CHECK(running.app().model.kernel_release == "sample-1");

    Session paused = replaying(0ms);
    (void)paused.press(tui::Key::of(U' '));
    paused.idle();
    CHECK(paused.app().model.kernel_release == "sample-0");
}

TEST_CASE("session: nothing can be acted on while showing a recording") {
    Session session = replaying(1h);

    CHECK(session.run(cmd::SendSignal{some_process(), tui::SignalChoice::Kill}) == Flow::Continue);
    CHECK(message_of(session) == "this is a recording: nothing here can be acted on");

    session.app().notify("clear", tui::MessageKind::Info);
    CHECK(session.run(cmd::RunUpdate{tui::update_plan::Repositories{}}) == Flow::Continue);
    CHECK(message_of(session) == "this is a recording: nothing here can be acted on");

    session.app().notify("clear", tui::MessageKind::Info);
    CHECK(session.run(cmd::ControlUnit{"a.service", tui::ServiceAction::Stop}) == Flow::Continue);
    CHECK(message_of(session) == "this is a recording: nothing here can be acted on");
    CHECK(session.run(cmd::Quit{}) == Flow::Quit);
}

TEST_CASE("session: an update that cannot be built is refused before the terminal is touched") {
    bool terminal_used = false;
    Session session(
        settings(),
        std::make_shared<EventQueue>(),
        std::nullopt,
        [&terminal_used](const std::function<void()>&) { terminal_used = true; });

    CHECK(session.run(cmd::RunUpdate{tui::update_plan::AurAll{"not-a-helper"}}) == Flow::Continue);

    CHECK_FALSE(terminal_used);
    CHECK(message_of(session).starts_with("update refused:"));
}

constexpr auto PATIENCE = 10s;

void wait_for_file(const std::filesystem::path& path) {
    const auto deadline = std::chrono::steady_clock::now() + PATIENCE;
    while (!std::filesystem::exists(path) && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(20ms);
    }
}

Settings settings_with_action(const std::filesystem::path& marker, std::uint32_t sustain_seconds) {
    Settings result = settings();
    result.alerts.sustain_seconds = sustain_seconds;
    result.alerts.command = {
        "sh", "-c", R"(echo "$0" > ")" + marker.string() + R"(")", "{kind} {value}"};
    return result;
}

tui::Model hot_cpu_model() {
    tui::Model model = tui::Model::empty(4);
    model.cpu_history.push(950);
    return model;
}

TEST_CASE("session: an alert that is due runs the configured command") {
    const sources::testing::TempTree tree;
    const std::filesystem::path marker = tree.root() / "fired";
    const Events events = std::make_shared<EventQueue>();
    Session session(settings_with_action(marker, 0), events, std::nullopt, direct_gate());

    REQUIRE(events->send(event::Model{hot_cpu_model()}));
    session.idle();
    wait_for_file(marker);

    REQUIRE(std::filesystem::exists(marker));
    std::ifstream written(marker);
    std::string line;
    std::getline(written, line);
    CHECK(line == "cpu 95.0%");
}

TEST_CASE("session: an alert must hold for the configured time before the command runs") {
    const sources::testing::TempTree tree;
    const std::filesystem::path marker = tree.root() / "fired";
    const Events events = std::make_shared<EventQueue>();
    constexpr std::uint32_t TWO_SAMPLES_AT_ONE_SECOND = 2;
    Session session(
        settings_with_action(marker, TWO_SAMPLES_AT_ONE_SECOND),
        events,
        std::nullopt,
        direct_gate());

    REQUIRE(events->send(event::Model{hot_cpu_model()}));
    session.idle();
    std::this_thread::sleep_for(300ms);
    CHECK_FALSE(std::filesystem::exists(marker));

    REQUIRE(events->send(event::Model{hot_cpu_model()}));
    session.idle();
    wait_for_file(marker);
    CHECK(std::filesystem::exists(marker));
}

TEST_CASE("session: no command runs while showing a recording") {
    const sources::testing::TempTree tree;
    const std::filesystem::path marker = tree.root() / "fired";
    const Events events = std::make_shared<EventQueue>();
    Session session(
        settings_with_action(marker, 0),
        events,
        Replay(recorded(RECORDED_SAMPLES), 1h),
        direct_gate());

    REQUIRE(events->send(event::Model{hot_cpu_model()}));
    session.idle();
    std::this_thread::sleep_for(300ms);

    CHECK_FALSE(std::filesystem::exists(marker));
    CHECK(session.run(cmd::SaveAlertSettings{tui::AlertSettings{}}) == Flow::Continue);
    CHECK(message_of(session) == "this is a recording: nothing here can be acted on");
}

TEST_CASE("session: saved alert settings are applied at once and kept in the state file") {
    const sources::testing::TempTree tree;
    Settings configured = settings();
    configured.state_file = (tree.root() / "state" / "settings.toml").string();
    Session session(configured, std::make_shared<EventQueue>(), std::nullopt, direct_gate());
    tui::AlertSettings adjusted;
    adjusted.thresholds = tui::AlertThresholds::from_percent(70, 90, 90, 20, 85);

    CHECK(session.run(cmd::SaveAlertSettings{adjusted}) == Flow::Continue);

    CHECK(session.app().config.alerts == adjusted);
    CHECK(message_of(session).starts_with("alert settings saved to"));
    const auto reloaded = load_config(*configured.state_file);
    REQUIRE(reloaded.has_value());
    CHECK(resolve_settings(*reloaded, Overrides{})->alerts == adjusted);
}

TEST_CASE("session: without a place to keep them, saved settings still apply but say so") {
    Settings configured = settings();
    configured.state_file = std::nullopt;
    Session session(configured, std::make_shared<EventQueue>(), std::nullopt, direct_gate());
    tui::AlertSettings adjusted;
    adjusted.cooldown_seconds = 5;

    (void)session.run(cmd::SaveAlertSettings{adjusted});

    CHECK(session.app().config.alerts == adjusted);
    CHECK(message_of(session).contains("nowhere to keep them"));
    CHECK(session.app().message->kind == tui::MessageKind::Error);
}

TEST_CASE("session: testing with no notification and no command says there is nothing to test") {
    Session session = live();
    (void)session.run(cmd::TestAlertAction{tui::AlertSettings{}});
    CHECK(message_of(session).starts_with("nothing to test"));
}

TEST_CASE("session: testing the action runs it once and reports back") {
    const sources::testing::TempTree tree;
    const std::filesystem::path marker = tree.root() / "tested";
    const Events events = std::make_shared<EventQueue>();
    Session session(settings(), events, std::nullopt, direct_gate());

    (void)session.run(cmd::TestAlertAction{settings_with_action(marker, 0).alerts});
    wait_for_file(marker);
    const auto deadline = std::chrono::steady_clock::now() + PATIENCE;
    while (!events->try_receive().has_value() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(20ms);
    }

    CHECK(std::filesystem::exists(marker));
}

TEST_CASE("session: usage and pacman inputs are taken from the shown processes") {
    tui::Model model = tui::Model::empty(4);
    const auto sample =
        core::parse_process_stat("42 (x) S 1 1 1 0 -1 0 0 0 0 0 0 0 0 0 20 0 3 0 9 1 1 0");
    REQUIRE(sample.has_value());
    model.processes = {tui::ProcessRow{
        .pid = sample->pid(),
        .start_time = sample->id().start_time(),
        .parent = sample->parent(),
        .user = "borba",
        .state = core::ProcessState::Sleeping,
        .cpu = core::Permille(7),
        .memory = core::Bytes(9),
        .nice = sample->nice(),
        .threads = sample->threads(),
        .unit = "app.scope",
        .package = "pkg",
        .app = {},
        .command = "/usr/bin/tool --flag",
    }};

    const auto usage = usage_of(model);
    REQUIRE(usage.size() == 1);
    CHECK(usage[0].unit == "app.scope");
    CHECK(usage[0].cpu.get() == 7);

    const auto names = pacman_inputs(model);
    REQUIRE(names.size() == 1);
    CHECK(names[0].comm == "tool");
    CHECK(names[0].pid.get() == TEST_PID);
}

/// Moves the process into a directory for the test and back afterwards.
class WorkingDirectory {
public:
    explicit WorkingDirectory(const std::filesystem::path& directory)
        : previous_(std::filesystem::current_path()) {
        std::filesystem::current_path(directory);
    }
    WorkingDirectory(const WorkingDirectory&) = delete;
    WorkingDirectory& operator=(const WorkingDirectory&) = delete;
    ~WorkingDirectory() {
        std::error_code ignored;
        std::filesystem::current_path(previous_, ignored);
    }

private:
    std::filesystem::path previous_;
};

tui::RecorderSettings recorder_on(tui::RecorderMode mode = tui::RecorderMode::Rolling) {
    tui::RecorderSettings recorder;
    recorder.enabled = true;
    recorder.mode = mode;
    return recorder;
}

void feed(Session& session, const Events& events, std::string_view release) {
    tui::Model model = tui::Model::empty(4);
    model.kernel_release = std::string(release);
    REQUIRE(events->send(event::Model{std::move(model)}));
    session.idle();
}

std::size_t lines_in(const std::filesystem::path& path) {
    std::ifstream file(path);
    return static_cast<std::size_t>(
        std::count(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>(), '\n'));
}

TEST_CASE("session: nothing is recorded until the recorder is turned on") {
    const Events events = std::make_shared<EventQueue>();
    Session session(settings(), events, std::nullopt, direct_gate());

    feed(session, events, "one");
    CHECK(session.app().recording.samples == 0);

    (void)session.run(cmd::SetRecorder{recorder_on()});
    feed(session, events, "two");
    feed(session, events, "three");
    CHECK(session.app().recording.samples == 2);
    CHECK(session.app().recording.settings.enabled);
}

TEST_CASE("session: recorder choices are kept in the state file and leave config.toml alone") {
    const sources::testing::TempTree tree;
    Settings configured = settings();
    configured.state_file = (tree.root() / "state" / "settings.toml").string();
    Session session(configured, std::make_shared<EventQueue>(), std::nullopt, direct_gate());
    tui::RecorderSettings chosen = recorder_on();
    chosen.window_seconds = 90;

    (void)session.run(cmd::SetRecorder{chosen});

    const auto reloaded = load_config(*configured.state_file);
    REQUIRE(reloaded.has_value());
    CHECK(resolve_settings(*reloaded, Overrides{})->recorder == chosen);
}

TEST_CASE("session: the history can be browsed while samples keep arriving, then closed") {
    const Events events = std::make_shared<EventQueue>();
    Session session(settings(), events, std::nullopt, direct_gate());
    (void)session.run(cmd::SetRecorder{recorder_on()});
    feed(session, events, "first");
    feed(session, events, "second");

    (void)session.run(cmd::OpenHistory{});
    CHECK(session.app().model.kernel_release == "second");
    CHECK(session.app().history_label.has_value());
    CHECK(session.app().is_paused());

    feed(session, events, "third");
    CHECK(session.app().model.kernel_release == "second");
    CHECK(session.app().recording.samples == 3);

    (void)session.press(tui::Key::named(tui::Key::Kind::Left));
    CHECK(session.app().model.kernel_release == "first");

    (void)session.run(cmd::CloseHistory{});
    CHECK_FALSE(session.app().history_label.has_value());
    CHECK_FALSE(session.app().is_paused());
    feed(session, events, "fourth");
    CHECK(session.app().model.kernel_release == "fourth");
}

TEST_CASE("session: opening the history with nothing recorded says so") {
    Session session = live();

    (void)session.run(cmd::OpenHistory{});

    CHECK(message_of(session).starts_with("nothing has been recorded yet"));
    CHECK_FALSE(session.app().history_label.has_value());
}

TEST_CASE("session: an export writes one line per held sample to the current directory") {
    const sources::testing::TempTree tree;
    const WorkingDirectory here(tree.root());
    const Events events = std::make_shared<EventQueue>();
    Session session(settings(), events, std::nullopt, direct_gate());
    (void)session.run(cmd::SetRecorder{recorder_on()});
    feed(session, events, "first");
    feed(session, events, "second");

    (void)session.run(cmd::ExportRecording{});

    REQUIRE(session.app().recording.last_export.has_value());
    CHECK(message_of(session).starts_with("recording exported to"));
    CHECK(lines_in(*session.app().recording.last_export) == 2);
}

TEST_CASE("session: exporting with nothing recorded is an error") {
    const sources::testing::TempTree tree;
    const WorkingDirectory here(tree.root());
    Session session = live();

    (void)session.run(cmd::ExportRecording{});

    CHECK(message_of(session).contains("nothing has been recorded yet"));
    CHECK(session.app().message->kind == tui::MessageKind::Error);
}

TEST_CASE("session: permanent mode writes every sample to a private file next to the state file") {
    const sources::testing::TempTree tree;
    Settings configured = settings();
    configured.state_file = (tree.root() / "state" / "settings.toml").string();
    const Events events = std::make_shared<EventQueue>();
    Session session(configured, events, std::nullopt, direct_gate());
    (void)session.run(cmd::SetRecorder{recorder_on(tui::RecorderMode::Permanent)});

    feed(session, events, "first");
    feed(session, events, "second");

    REQUIRE(session.app().recording.file.has_value());
    CHECK(lines_in(*session.app().recording.file) == 2);
    CHECK(session.app().recording.file_bytes > 0);
}

TEST_CASE("session: permanent mode without a state directory falls back to rolling") {
    Settings configured = settings();
    configured.state_file = std::nullopt;
    const Events events = std::make_shared<EventQueue>();
    Session session(configured, events, std::nullopt, direct_gate());
    (void)session.run(cmd::SetRecorder{recorder_on(tui::RecorderMode::Permanent)});

    feed(session, events, "first");

    CHECK(session.app().recording.settings.mode == tui::RecorderMode::Rolling);
    CHECK(session.app().recording.samples == 1);
    CHECK(session.app().message->kind == tui::MessageKind::Error);
}

TEST_CASE("session: a replayed recording is never recorded again") {
    Settings configured = settings();
    configured.recorder.enabled = true;
    const Events events = std::make_shared<EventQueue>();
    Session session(configured, events, Replay(recorded(RECORDED_SAMPLES), 1h), direct_gate());

    feed(session, events, "late");

    CHECK(session.app().recording.samples == 0);
}

} // namespace
} // namespace borba::app
