#include "borba/app/session.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <format>
#include <functional>
#include <iostream>
#include <system_error>
#include <utility>

#include "borba/app/alert_action.hpp"
#include "borba/app/convert.hpp"
#include "borba/app/export.hpp"
#include "borba/app/foreground.hpp"
#include "borba/app/overloaded.hpp"
#include "borba/app/recording.hpp"
#include "borba/app/snapshot.hpp"
#include "borba/core/clock.hpp"
#include "borba/sources/schedule.hpp"
#include "borba/sources/signal.hpp"
#include "borba/sources/updater.hpp"

namespace borba::app {

namespace {

constexpr std::string_view RECORDING_REFUSAL = "this is a recording: nothing here can be acted on";
constexpr char32_t REFRESH_KEY = U'R';
constexpr std::size_t CLOCK_TEXT_BYTES = 16;
constexpr std::int64_t SECONDS_PER_MINUTE = 60;
constexpr std::uint64_t BYTES_PER_MEGABYTE = 1'048'576;
/// A sample of the history stays on screen until the person moves: none is due within a day.
constexpr std::chrono::hours HISTORY_STAYS{24};
constexpr std::string_view PERMANENT_FILE_PREFIX = "recording-";
constexpr std::string_view PERMANENT_FILE_SUFFIX = ".jsonl";

/// The `YYYYMMDD-HHMMSS` stamp (UTC) of a moment, for file names.
std::string stamp_of(std::chrono::system_clock::time_point moment) {
    const auto since_epoch =
        std::chrono::duration_cast<std::chrono::seconds>(moment.time_since_epoch());
    const auto seconds =
        static_cast<std::uint64_t>(std::max<std::chrono::seconds::rep>(since_epoch.count(), 0));
    return core::UtcDateTime::from_unix_seconds(seconds).file_stamp();
}

/// `14:32:10 (-12 s)`: the clock time of a sample and how long before the newest it was taken.
std::string history_label_of(
    std::chrono::system_clock::time_point at, std::chrono::system_clock::time_point newest) {
    const std::time_t clock = std::chrono::system_clock::to_time_t(at);
    std::tm local{};
    localtime_r(&clock, &local);
    std::array<char, CLOCK_TEXT_BYTES> time_text{};
    const std::size_t written =
        std::strftime(time_text.data(), time_text.size(), "%H:%M:%S", &local);
    const std::string_view clock_text(time_text.data(), written);
    const auto behind = std::chrono::duration_cast<std::chrono::seconds>(newest - at).count();
    if (behind < SECONDS_PER_MINUTE) {
        return std::format("{} (-{} s)", clock_text, behind);
    }
    return std::format(
        "{} (-{}m {:02}s)", clock_text, behind / SECONDS_PER_MINUTE, behind % SECONDS_PER_MINUTE);
}

std::string os_message(int code) {
    return std::generic_category().message(code);
}

std::string describe_spawn(const SpawnError& error) {
    return os_message(error.code);
}

/// Tells the person when a background thread could not be started.
void report_start(
    tui::App& app, std::string_view what, const std::expected<void, SpawnError>& started) {
    if (!started.has_value()) {
        app.notify(
            std::format("cannot {}: {}", what, describe_spawn(started.error())),
            tui::MessageKind::Error);
    }
}

/// How far a sequence of commands got: the last one that ran (the one that failed, or the final
/// one) and how it ended.
struct Outcome {
    sources::UpdateCommand last;
    std::expected<ForegroundResult, sources::IoFailure> status;
};

/// Runs the commands one after another with the terminal's own input and output, stopping at the
/// first that fails, then waits for Enter so the person can read what they printed.
std::optional<Outcome> run_on_terminal(const std::vector<sources::UpdateCommand>& commands) {
    std::optional<Outcome> outcome;
    for (const sources::UpdateCommand& command : commands) {
        std::cout << std::format("\nborbaterminal: running `{}`\n\n", command.to_string())
                  << std::flush;
        auto status = run_foreground(command);
        const bool worked = status.has_value() && status->success;
        outcome = Outcome{command, std::move(status)};
        if (!worked) {
            break;
        }
    }
    std::cout << "\nborbaterminal: press Enter to return to the screen.\n" << std::flush;
    // Any answer, or none at all (input closed), brings the screen back.
    std::string ignored;
    std::getline(std::cin, ignored);
    return outcome;
}

void report_update(
    tui::App& app,
    const std::vector<sources::UpdateCommand>& commands,
    const std::optional<Outcome>& outcome) {
    if (!outcome.has_value()) {
        app.notify("nothing to run", tui::MessageKind::Error);
        return;
    }
    if (!outcome->status.has_value()) {
        app.notify(
            std::format(
                "cannot run {}: {}", outcome->last.program(), outcome->status.error().message()),
            tui::MessageKind::Error);
        return;
    }
    if (!outcome->status->success) {
        app.notify(
            std::format("`{}` ended with {}", outcome->last.to_string(), outcome->status->status),
            tui::MessageKind::Error);
        return;
    }
    std::string shown;
    for (const sources::UpdateCommand& command : commands) {
        if (!shown.empty()) {
            shown += " && ";
        }
        shown += command.to_string();
    }
    app.notify(std::format("`{}` finished", shown), tui::MessageKind::Info);
}

void deliver(tui::App& app, core::ProcessId id, tui::SignalChoice choice) {
    const std::uint32_t pid = id.pid().get();
    const std::string_view name = tui::signal_choice_name(choice);
    const auto sent = sources::send_signal(id, signal_of(choice));
    if (sent.has_value()) {
        app.notify(std::format("{} sent to PID {}", name, pid), tui::MessageKind::Info);
    } else {
        app.notify(
            std::format("{} to PID {} failed: {}", name, pid, sources::describe(sent.error())),
            tui::MessageKind::Error);
    }
}

void report_schedule(
    tui::App& app,
    const std::expected<void, sources::ScheduleError>& result,
    const std::string& done,
    const std::string& failed) {
    if (result.has_value()) {
        app.notify(done, tui::MessageKind::Info);
    } else {
        app.notify(
            std::format("{}: {}", failed, sources::describe(result.error())),
            tui::MessageKind::Error);
    }
}

void renice(tui::App& app, core::ProcessId id, core::Nice nice) {
    const std::uint32_t pid = id.pid().get();
    report_schedule(
        app,
        sources::set_nice(id, nice),
        std::format("PID {} nice set to {}", pid, static_cast<int>(nice.get())),
        std::format("renice PID {} failed", pid));
}

void pin(tui::App& app, core::ProcessId id, const std::vector<std::size_t>& cpus) {
    const std::uint32_t pid = id.pid().get();
    report_schedule(
        app,
        sources::set_affinity(id, cpus),
        std::format("PID {} pinned to {} CPU(s)", pid, cpus.size()),
        std::format("pinning PID {} failed", pid));
}

} // namespace

Replay::Replay(
    std::vector<tui::Model> models,
    std::chrono::milliseconds interval,
    std::vector<std::string> labels)
    : models_(std::move(models))
    , labels_(std::move(labels))
    , interval_(interval)
    , shown_at_(std::chrono::steady_clock::now()) {}

void Replay::show(tui::App& app) const {
    if (position_ < models_.size()) {
        app.show_model(models_[position_]);
        app.set_replay(position_, models_.size());
        if (position_ < labels_.size()) {
            app.history_label = labels_[position_];
        }
    }
}

void Replay::jump_to_last(tui::App& app) {
    position_ = models_.empty() ? 0 : models_.size() - 1;
    shown_at_ = std::chrono::steady_clock::now();
    show(app);
}

void Replay::seek(tui::Seek direction, tui::App& app) {
    const std::size_t last = models_.empty() ? 0 : models_.size() - 1;
    switch (direction) {
    case tui::Seek::Backward:
        position_ = position_ == 0 ? 0 : position_ - 1;
        break;
    case tui::Seek::Forward:
        position_ = std::min(position_ + 1, last);
        break;
    }
    shown_at_ = std::chrono::steady_clock::now();
    show(app);
}

void Replay::tick(tui::App& app, std::chrono::steady_clock::time_point now) {
    const bool has_next = position_ + 1 < models_.size();
    if (!app.is_paused() && has_next && now - shown_at_ >= interval_) {
        seek(tui::Seek::Forward, app);
    }
}

Session::Session(
    const Settings& settings, Events events, std::optional<Replay> replay, TerminalGate gate)
    : app_(settings.ui())
    , events_(std::move(events))
    , alert_settings_(settings.alerts)
    , watcher_(settings.alerts, settings.interval)
    , state_file_(settings.state_file)
    , recorder_settings_(settings.recorder)
    , replay_(std::move(replay))
    , gate_(std::move(gate)) {
    recorder_.set_window(std::chrono::seconds(recorder_settings_.window_seconds));
    refresh_recording_view();
    if (replay_.has_value()) {
        replay_->show(app_);
    }
}

Flow Session::press(tui::Key key) {
    return handle(app_.handle_key(key));
}

Flow Session::click(tui::Mouse mouse) {
    return handle(app_.handle_mouse(mouse));
}

Flow Session::run(tui::Command command) {
    return handle(std::move(command));
}

void Session::idle() {
    if (replay_.has_value()) {
        replay_->tick(app_, std::chrono::steady_clock::now());
    }
    drain_events();
}

Flow Session::handle(std::optional<tui::Command> command) {
    if (!command.has_value()) {
        return Flow::Continue;
    }
    if (const auto* update = std::get_if<tui::command::RunUpdate>(&*command)) {
        if (replay_.has_value()) {
            refuse_on_recording();
        } else {
            run_update(update->plan);
        }
        return Flow::Continue;
    }
    return dispatch(std::move(*command));
}

void Session::refuse_on_recording() {
    app_.notify(std::string(RECORDING_REFUSAL), tui::MessageKind::Error);
}

/// Routes a command: steps a recording, refuses to act on recorded data, or runs it for real.
Flow Session::dispatch(tui::Command command) {
    if (!replay_.has_value()) {
        return execute(std::move(command));
    }
    namespace cmd = tui::command;
    struct Recorded {
        std::reference_wrapper<Session> handle;

        [[nodiscard]] Session& session() const {
            return handle.get();
        }

        Flow operator()(const cmd::Quit& /*quit*/) const {
            return Flow::Quit;
        }
        Flow operator()(const cmd::SeekTo& seek) const {
            if (session().replay_.has_value()) {
                session().replay_->seek(seek.direction, session().app_);
            }
            return Flow::Continue;
        }
        Flow operator()(const cmd::LoadReport& command) const {
            return session().execute(command);
        }
        Flow operator()(const cmd::RefreshPacman& command) const {
            return session().execute(command);
        }
        Flow operator()(const cmd::LoadLogs& command) const {
            return session().execute(command);
        }
        Flow operator()(const cmd::LoadContainers& command) const {
            return session().execute(command);
        }
        Flow operator()(const cmd::LoadContainerLogs& command) const {
            return session().execute(command);
        }
        Flow operator()(const cmd::LoadDoctor& command) const {
            return session().execute(command);
        }
        Flow operator()(const cmd::LoadPacnewDiffs& command) const {
            return session().execute(command);
        }
        Flow operator()(const cmd::Export& command) const {
            return session().execute(command);
        }
        Flow operator()(const cmd::SendSignal& /*command*/) const {
            return refuse();
        }
        Flow operator()(const cmd::SetNice& /*command*/) const {
            return refuse();
        }
        Flow operator()(const cmd::SetAffinity& /*command*/) const {
            return refuse();
        }
        Flow operator()(const cmd::ControlUnit& /*command*/) const {
            return refuse();
        }
        Flow operator()(const cmd::ControlContainer& /*command*/) const {
            return refuse();
        }
        Flow operator()(const cmd::RunUpdate& /*command*/) const {
            return refuse();
        }
        Flow operator()(const cmd::LoadDetail& /*command*/) const {
            return refuse();
        }
        Flow operator()(const cmd::SaveAlertSettings& /*command*/) const {
            return refuse();
        }
        Flow operator()(const cmd::TestAlertAction& /*command*/) const {
            return refuse();
        }
        Flow operator()(const cmd::SetRecorder& command) const {
            return session().execute(command);
        }
        Flow operator()(const cmd::ExportRecording& command) const {
            return session().execute(command);
        }
        Flow operator()(const cmd::OpenHistory& command) const {
            return session().execute(command);
        }
        Flow operator()(const cmd::CloseHistory& command) const {
            return session().execute(command);
        }

        [[nodiscard]] Flow refuse() const {
            session().refuse_on_recording();
            return Flow::Continue;
        }
    };
    return std::visit(Recorded{*this}, command);
}

/// Runs a command for real.
Flow Session::execute(tui::Command command) {
    namespace cmd = tui::command;
    if (std::holds_alternative<cmd::Quit>(command)) {
        return Flow::Quit;
    }
    // Only a recording has samples to step through, and updates run on the terminal before a
    // command reaches this point.
    if (std::holds_alternative<cmd::SeekTo>(command) ||
        std::holds_alternative<cmd::RunUpdate>(command)) {
        return Flow::Continue;
    }
    if (const auto* signal = std::get_if<cmd::SendSignal>(&command)) {
        deliver(app_, signal->id, signal->signal);
    } else if (const auto* nice = std::get_if<cmd::SetNice>(&command)) {
        renice(app_, nice->id, nice->nice);
    } else if (const auto* affinity = std::get_if<cmd::SetAffinity>(&command)) {
        pin(app_, affinity->id, affinity->cpus);
    } else if (const auto* export_command = std::get_if<cmd::Export>(&command)) {
        export_current(export_command->request);
    } else if (const auto* save = std::get_if<cmd::SaveAlertSettings>(&command)) {
        save_alert_settings(save->settings);
    } else if (const auto* test = std::get_if<cmd::TestAlertAction>(&command)) {
        test_alert_action(test->settings);
    } else if (const auto* recorder = std::get_if<cmd::SetRecorder>(&command)) {
        apply_recorder(recorder->settings);
    } else if (std::holds_alternative<cmd::ExportRecording>(command)) {
        export_history();
    } else if (std::holds_alternative<cmd::OpenHistory>(command)) {
        open_history();
    } else if (std::holds_alternative<cmd::CloseHistory>(command)) {
        close_history();
    } else {
        run_background(command);
    }
    return Flow::Continue;
}

/// Starts the worker thread that carries out a slow command and reports back by event.
void Session::run_background(const tui::Command& command) {
    namespace cmd = tui::command;
    struct Starter {
        std::reference_wrapper<Session> handle;

        [[nodiscard]] Session& session() const {
            return handle.get();
        }

        void operator()(const cmd::ControlUnit& unit) const {
            report(
                "start systemctl",
                spawn_unit_action(session().events_, unit.unit, unit_action_of(unit.action)));
        }
        void operator()(const cmd::LoadLogs& logs) const {
            report("start journalctl", spawn_logs(session().events_, logs.unit));
        }
        void operator()(const cmd::LoadDetail& detail) const {
            report(
                "read process details", spawn_detail(session().events_, detail.id, detail.label));
        }
        void operator()(const cmd::LoadReport& load) const {
            report(
                std::format("build the {} report", tui::tab_label(load.tab)),
                spawn_report(session().events_, load.tab));
        }
        void operator()(const cmd::RefreshPacman& /*refresh*/) const {
            report(
                "start the pacman report",
                spawn_pacman(session().events_, pacman_inputs(session().app_.model)));
        }
        void operator()(const cmd::LoadContainers& /*load*/) const {
            report(
                "list the containers",
                spawn_containers(session().events_, usage_of(session().app_.model)));
        }
        void operator()(const cmd::ControlContainer& control) const {
            report(
                "run the container command",
                spawn_container_action(
                    session().events_,
                    control.runtime,
                    control.id,
                    container_action_of(control.action),
                    usage_of(session().app_.model)));
        }
        void operator()(const cmd::LoadContainerLogs& logs) const {
            report(
                "read the container logs",
                spawn_container_logs(session().events_, logs.runtime, logs.id, logs.name));
        }
        void operator()(const cmd::LoadDoctor& doctor) const {
            report("start the update doctor", spawn_doctor(session().events_, doctor.request));
        }
        void operator()(const cmd::LoadPacnewDiffs& diffs) const {
            report("compare the .pacnew files", spawn_pacnew_diffs(session().events_, diffs.files));
        }
        // The other commands never reach this function.
        void operator()(const cmd::Quit& /*command*/) const {}
        void operator()(const cmd::SeekTo& /*command*/) const {}
        void operator()(const cmd::SendSignal& /*command*/) const {}
        void operator()(const cmd::SetNice& /*command*/) const {}
        void operator()(const cmd::SetAffinity& /*command*/) const {}
        void operator()(const cmd::Export& /*command*/) const {}
        void operator()(const cmd::RunUpdate& /*command*/) const {}
        void operator()(const cmd::SaveAlertSettings& /*command*/) const {}
        void operator()(const cmd::TestAlertAction& /*command*/) const {}
        void operator()(const cmd::SetRecorder& /*command*/) const {}
        void operator()(const cmd::ExportRecording& /*command*/) const {}
        void operator()(const cmd::OpenHistory& /*command*/) const {}
        void operator()(const cmd::CloseHistory& /*command*/) const {}

        void report(std::string_view what, const std::expected<void, SpawnError>& started) const {
            report_start(session().app_, what, started);
        }
    };
    std::visit(Starter{*this}, command);
}

/// Runs an update on the real terminal: the screen steps aside, the command talks to the person
/// directly (password, confirmation), and the screen comes back and refreshes the report.
void Session::run_update(const tui::UpdatePlan& plan) {
    const auto commands = sources::update_commands(update_request_of(plan));
    if (!commands.has_value()) {
        app_.notify(
            std::format("update refused: {}", sources::describe(commands.error())),
            tui::MessageKind::Error);
        return;
    }

    std::optional<Outcome> outcome;
    gate_([&outcome, &commands] { outcome = run_on_terminal(*commands); });

    // The sampler kept running meanwhile: catch up first, or the samples queued during a long
    // update would make the result message fade the moment it appears.
    drain_events();
    report_update(app_, *commands, outcome);
    if (const auto refresh = app_.handle_key(tui::Key::of(REFRESH_KEY))) {
        (void)execute(*refresh);
    }
}

void Session::apply(WorkerEvent update) {
    std::visit(
        Overloaded{
            [this](event::Model& model) {
                if (!replay_.has_value() || browsing_history_) {
                    record_sample(model.model);
                }
                if (browsing_history_) {
                    return;
                }
                app_.apply_model(std::move(model.model));
                app_.tick();
                if (!replay_.has_value()) {
                    fire_due_alerts();
                }
            },
            [this](event::Failure& failure) {
                app_.notify(std::move(failure.reason), tui::MessageKind::Error);
            },
            [this](event::Pacman& pacman) { app_.set_pacman(std::move(pacman.view)); },
            [this](event::Logs& logs) { app_.set_logs(logs.unit, logs.result); },
            [this](event::Overlay& overlay) {
                app_.set_overlay(std::move(overlay.title), overlay.result);
            },
            [this](event::Report& report) {
                app_.set_report(report.tab, std::move(report.result));
            },
            [this](event::Containers& containers) {
                app_.set_containers(std::move(containers.result));
            },
            [this](event::Outcome& outcome) {
                if (outcome.result.has_value()) {
                    app_.notify(std::move(*outcome.result), tui::MessageKind::Info);
                } else {
                    app_.notify(std::move(outcome.result.error()), tui::MessageKind::Error);
                }
            },
        },
        update);
}

void Session::drain_events() {
    while (auto update = events_->try_receive()) {
        apply(std::move(*update));
    }
}

/// Runs the notification and the command of every alert that is due.
void Session::fire_due_alerts() {
    const auto due = watcher_.observe(app_.alerts(), alert_settings_.thresholds);
    if (!alert_settings_.notify && alert_settings_.command.empty()) {
        return;
    }
    for (const Firing& firing : due) {
        report_start(
            app_,
            "run the alert action",
            spawn_alert_action(
                events_,
                alert_settings_,
                firing,
                top_processes(app_.model, firing.kind, TOP_PROCESSES),
                false));
    }
}

/// Uses the adjusted alert settings from now on and keeps them for the next run.
void Session::save_alert_settings(const tui::AlertSettings& settings) {
    alert_settings_ = settings;
    app_.config.alerts = settings;
    watcher_.configure(settings);
    if (!state_file_.has_value()) {
        app_.notify(
            "alert settings applied, but there is nowhere to keep them (HOME is not set)",
            tui::MessageKind::Error);
        return;
    }
    const auto saved = borba::app::save_alert_settings(*state_file_, settings);
    if (saved.has_value()) {
        app_.notify(
            std::format("alert settings saved to {}", *state_file_), tui::MessageKind::Info);
    } else {
        app_.notify(
            std::format("alert settings applied, but not saved: {}", describe(saved.error())),
            tui::MessageKind::Error);
    }
}

/// Adds a sample to the queue, and to the permanent file when asked to.
void Session::record_sample(const tui::Model& model) {
    if (!recorder_settings_.enabled) {
        return;
    }
    const auto now = std::chrono::system_clock::now();
    tui::Model reduced = tui::reduced_for_recording(model, recorder_settings_.kept_processes);
    if (recorder_settings_.mode == tui::RecorderMode::Permanent) {
        write_permanent(reduced, now);
    }
    recorder_.push(now, std::move(reduced));
    refresh_recording_view();
}

/// Writes one sample to the permanent file, opening it on the first one. When the file cannot be
/// written or reaches its cap, the recorder goes back to keeping only the queue.
void Session::write_permanent(const tui::Model& model, std::chrono::system_clock::time_point at) {
    const auto stop = [this](const std::string& reason) {
        permanent_file_.reset();
        recorder_settings_.mode = tui::RecorderMode::Rolling;
        app_.notify(reason, tui::MessageKind::Error);
        if (state_file_.has_value()) {
            const auto saved = save_recorder_settings(*state_file_, recorder_settings_);
            if (!saved.has_value()) {
                app_.notify(
                    std::format("recorder settings not saved: {}", describe(saved.error())),
                    tui::MessageKind::Error);
            }
        }
    };
    if (!permanent_file_.has_value()) {
        if (!state_file_.has_value()) {
            stop("cannot record permanently: HOME is not set, so there is nowhere to write");
            return;
        }
        const std::filesystem::path directory = std::filesystem::path(*state_file_).parent_path();
        std::error_code failure;
        std::filesystem::create_directories(directory, failure);
        const std::string path =
            (directory /
             std::format("{}{}{}", PERMANENT_FILE_PREFIX, stamp_of(at), PERMANENT_FILE_SUFFIX))
                .string();
        auto created = PrivateFile::create_new(path);
        if (!created.has_value()) {
            stop(std::format("cannot start {}: {}", path, created.error().message()));
            return;
        }
        permanent_file_.emplace(std::move(*created));
        permanent_path_ = path;
        permanent_bytes_ = 0;
    }
    const std::string line = model_json(model, CommandLines::Omit).render() + '\n';
    const std::uint64_t cap =
        static_cast<std::uint64_t>(recorder_settings_.max_megabytes) * BYTES_PER_MEGABYTE;
    if (permanent_bytes_ + line.size() > cap) {
        stop(
            std::format(
                "the recording file reached {} MB: recording is rolling again",
                recorder_settings_.max_megabytes));
        return;
    }
    const auto written = permanent_file_->write_all(line);
    if (!written.has_value()) {
        stop(std::format("the recording file could not be written: {}", written.error().message()));
        return;
    }
    permanent_bytes_ += line.size();
}

/// Uses new recorder settings from now on and keeps them for the next run.
void Session::apply_recorder(const tui::RecorderSettings& settings) {
    const bool keeps_writing = settings.enabled && settings.mode == tui::RecorderMode::Permanent;
    recorder_settings_ = settings;
    recorder_.set_window(std::chrono::seconds(settings.window_seconds));
    if (!keeps_writing) {
        permanent_file_.reset();
    }
    refresh_recording_view();
    app_.notify(
        settings.enabled ? std::format("recording on ({})", tui::recorder_mode_name(settings.mode))
                         : std::string("recording off"),
        tui::MessageKind::Info);
    if (!state_file_.has_value()) {
        return;
    }
    const auto saved = save_recorder_settings(*state_file_, settings);
    if (!saved.has_value()) {
        app_.notify(
            std::format("recorder settings applied, but not saved: {}", describe(saved.error())),
            tui::MessageKind::Error);
    }
}

/// Saves what the queue holds to a file in the current directory.
void Session::export_history() {
    std::error_code failure;
    const std::filesystem::path directory = std::filesystem::current_path(failure);
    if (failure) {
        app_.notify(
            std::format("export failed: cannot find the current directory: {}", failure.message()),
            tui::MessageKind::Error);
        return;
    }
    const auto written =
        export_recording(directory.string(), recorder_.samples(), std::chrono::system_clock::now());
    if (!written.has_value()) {
        app_.notify(
            std::format("export failed: {}", describe(written.error())), tui::MessageKind::Error);
        return;
    }
    last_export_ = *written;
    refresh_recording_view();
    app_.notify(std::format("recording exported to {}", *written), tui::MessageKind::Info);
}

/// Shows the recorded samples, oldest to newest, starting at the newest, and pauses the live ones.
void Session::open_history() {
    if (browsing_history_) {
        return;
    }
    if (replay_.has_value()) {
        app_.notify("a recording is already being shown", tui::MessageKind::Error);
        return;
    }
    const auto& samples = recorder_.samples();
    if (samples.empty()) {
        app_.notify(
            "nothing has been recorded yet: turn the recorder on with g", tui::MessageKind::Error);
        return;
    }
    std::vector<tui::Model> models;
    std::vector<std::string> labels;
    models.reserve(samples.size());
    labels.reserve(samples.size());
    const auto newest = samples.back().at;
    for (const tui::Recorded& sample : samples) {
        models.push_back(sample.model);
        labels.push_back(history_label_of(sample.at, newest));
    }
    replay_.emplace(std::move(models), HISTORY_STAYS, std::move(labels));
    browsing_history_ = true;
    app_.playback = tui::Playback::Paused;
    replay_->jump_to_last(app_);
}

/// Goes back to the live machine.
void Session::close_history() {
    if (!browsing_history_) {
        return;
    }
    replay_.reset();
    browsing_history_ = false;
    app_.replay.reset();
    app_.history_label.reset();
    app_.playback = tui::Playback::Live;
}

/// Tells the Recording tab what the recorder holds now.
void Session::refresh_recording_view() {
    app_.recording = tui::RecordingView{
        .settings = recorder_settings_,
        .samples = recorder_.samples().size(),
        .span = recorder_.span(),
        .bytes = recorder_.approximate_bytes(),
        .file = permanent_file_.has_value() ? permanent_path_ : std::nullopt,
        .file_bytes = permanent_bytes_,
        .last_export = last_export_,
    };
}

/// Fires the action once with sample values, so the person can see it work.
void Session::test_alert_action(const tui::AlertSettings& settings) {
    if (!settings.notify && settings.command.empty()) {
        app_.notify(
            "nothing to test: turn the notification on or set a command", tui::MessageKind::Error);
        return;
    }
    const Firing sample{
        .kind = tui::AlertKind::Cpu,
        .label = "cpu",
        .detail = "95.0%",
        .threshold = tui::threshold_text(tui::AlertKind::Cpu, settings.thresholds),
    };
    report_start(
        app_,
        "run the alert action",
        spawn_alert_action(
            events_,
            settings,
            sample,
            top_processes(app_.model, sample.kind, TOP_PROCESSES),
            true));
}

/// Writes the tab being shown to a JSON file in the current directory and says where it went.
void Session::export_current(const tui::ExportRequest& request) {
    std::error_code failure;
    const std::filesystem::path directory = std::filesystem::current_path(failure);
    if (failure) {
        app_.notify(
            std::format("export failed: cannot find the current directory: {}", failure.message()),
            tui::MessageKind::Error);
        return;
    }
    const auto written =
        write_export(directory.string(), request, app_.model, std::chrono::system_clock::now());
    if (written.has_value()) {
        app_.notify(std::format("exported to {}", *written), tui::MessageKind::Info);
    } else {
        app_.notify(
            std::format("export failed: {}", describe(written.error())), tui::MessageKind::Error);
    }
}

std::vector<ProcessUsage> usage_of(const tui::Model& model) {
    std::vector<ProcessUsage> usage;
    usage.reserve(model.processes.size());
    for (const tui::ProcessRow& process : model.processes) {
        usage.push_back(ProcessUsage{process.unit, process.cpu, process.memory});
    }
    return usage;
}

std::vector<sources::ProcessName> pacman_inputs(const tui::Model& model) {
    std::vector<sources::ProcessName> names;
    names.reserve(model.processes.size());
    for (const tui::ProcessRow& process : model.processes) {
        names.push_back(sources::ProcessName{process.pid, process_name(process.command)});
    }
    return names;
}

} // namespace borba::app
