#include "borba/app/session.hpp"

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
#include "borba/app/snapshot.hpp"
#include "borba/sources/schedule.hpp"
#include "borba/sources/signal.hpp"
#include "borba/sources/updater.hpp"

namespace borba::app {

namespace {

constexpr std::string_view RECORDING_REFUSAL = "this is a recording: nothing here can be acted on";
constexpr char32_t REFRESH_KEY = U'R';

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

Replay::Replay(std::vector<tui::Model> models, std::chrono::milliseconds interval)
    : models_(std::move(models))
    , interval_(interval)
    , shown_at_(std::chrono::steady_clock::now()) {}

void Replay::show(tui::App& app) const {
    if (position_ < models_.size()) {
        app.show_model(models_[position_]);
        app.set_replay(position_, models_.size());
    }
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
    , replay_(std::move(replay))
    , gate_(std::move(gate)) {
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
