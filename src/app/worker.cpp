#include "borba/app/worker.hpp"

#include <format>
#include <system_error>
#include <utility>

#include "borba/app/alert_action.hpp"
#include "borba/app/convert.hpp"
#include "borba/app/snapshot.hpp"
#include "borba/sources/detail.hpp"
#include "borba/sources/diagnostics.hpp"
#include "borba/sources/doctor.hpp"
#include "borba/sources/system.hpp"

namespace borba::app {

namespace {

constexpr std::uint32_t SERVICES_EVERY_SAMPLES = 5;
constexpr std::uint16_t JOURNAL_LINES = 300;
constexpr std::uint16_t SYSTEM_JOURNAL_LINES = 100;
constexpr std::uint16_t CONTAINER_LOG_LINES = 300;

using Task = std::function<void()>;

/// Runs `task` on a thread of its own that nobody waits for: the screen only needs its event.
std::expected<void, SpawnError> run_detached(Task task) {
    try {
        std::thread(std::move(task)).detach();
    } catch (const std::system_error& failure) {
        return std::unexpected(SpawnError{failure.code().value()});
    }
    return {};
}

template <typename Value>
tui::Shown<Value> shown_of(std::expected<Value, sources::CommandError> result) {
    if (!result.has_value()) {
        return std::unexpected(sources::describe(result.error()));
    }
    return std::move(*result);
}

tui::Shown<std::string> outcome_of(
    const std::expected<void, sources::CommandError>& result,
    std::string_view verb,
    std::string_view target) {
    if (!result.has_value()) {
        return std::unexpected(
            std::format("{} {} failed: {}", verb, target, sources::describe(result.error())));
    }
    return std::format("{} {}: done", verb, target);
}

CommandText text_of(std::expected<std::string, sources::CommandError> result) {
    return shown_of(std::move(result));
}

void sample_forever(const Settings& settings, const Events& events, const std::stop_token& stop) {
    auto sampler = LiveSampler::create(settings.history_len);
    if (!sampler.has_value()) {
        events->send(event::Failure{sources::describe(sampler.error())});
        return;
    }

    std::mutex sleeper;
    std::condition_variable_any awake;
    std::uint32_t sample_number = 0;
    while (!stop.stop_requested()) {
        if (sample_number % SERVICES_EVERY_SAMPLES == 0) {
            sampler->set_services(shown_of(sources::list_units()));
        }
        auto model = sampler->sample();
        const bool delivered = model.has_value()
                                   ? events->send(event::Model{std::move(*model)})
                                   : events->send(event::Failure{sources::describe(model.error())});
        if (!delivered) {
            return;
        }
        ++sample_number;

        std::unique_lock lock(sleeper);
        awake.wait_for(lock, stop, settings.interval, [] { return false; });
    }
}

} // namespace

void EventQueue::set_wakeup(std::function<void()> wakeup) {
    const std::scoped_lock lock(mutex_);
    wakeup_ = std::move(wakeup);
}

bool EventQueue::send(WorkerEvent event) {
    std::function<void()> wakeup;
    {
        const std::scoped_lock lock(mutex_);
        if (closed_) {
            return false;
        }
        events_.push_back(std::move(event));
        wakeup = wakeup_;
    }
    ready_.notify_one();
    if (wakeup) {
        wakeup();
    }
    return true;
}

std::optional<WorkerEvent> EventQueue::try_receive() {
    const std::scoped_lock lock(mutex_);
    if (events_.empty()) {
        return std::nullopt;
    }
    WorkerEvent event = std::move(events_.front());
    events_.pop_front();
    return event;
}

std::optional<WorkerEvent> EventQueue::receive_for(std::chrono::milliseconds timeout) {
    std::unique_lock lock(mutex_);
    ready_.wait_for(lock, timeout, [this] { return !events_.empty() || closed_; });
    if (events_.empty()) {
        return std::nullopt;
    }
    WorkerEvent event = std::move(events_.front());
    events_.pop_front();
    return event;
}

void EventQueue::close() {
    {
        const std::scoped_lock lock(mutex_);
        closed_ = true;
    }
    ready_.notify_all();
}

std::expected<SamplerHandle, SpawnError> spawn_sampler(const Settings& settings, Events events) {
    try {
        return SamplerHandle(
            std::jthread([settings, events = std::move(events)](const std::stop_token& stop) {
                sample_forever(settings, events, stop);
            }));
    } catch (const std::system_error& failure) {
        return std::unexpected(SpawnError{failure.code().value()});
    }
}

std::expected<void, SpawnError>
spawn_pacman(Events events, std::vector<sources::ProcessName> processes) {
    return run_detached([events = std::move(events), processes = std::move(processes)] {
        // A closed queue means the program is quitting.
        events->send(event::Pacman{pacman_view(sources::collect_pacman_report(processes))});
    });
}

std::expected<void, SpawnError> spawn_logs(Events events, std::string unit) {
    return run_detached([events = std::move(events), unit = std::move(unit)] {
        auto result = shown_of(sources::unit_logs(unit, JOURNAL_LINES));
        events->send(event::Logs{unit, std::move(result)});
    });
}

std::expected<void, SpawnError> spawn_detail(Events events, core::ProcessId id, std::string label) {
    return run_detached([events = std::move(events), id, label = std::move(label)] {
        const auto detail = sources::process_detail(id);
        tui::Shown<std::string> result =
            detail.has_value()
                ? tui::Shown<std::string>(detail_text(*detail))
                : tui::Shown<std::string>(std::unexpected(sources::describe(detail.error())));
        events->send(event::Overlay{std::format("PROCESS · {}", label), std::move(result)});
    });
}

tui::Shown<tui::Report> build_report(tui::Tab tab) {
    switch (tab) {
    case tui::Tab::Connections: {
        const auto report = sources::collect_connections();
        if (!report.has_value()) {
            return std::unexpected(sources::describe(report.error()));
        }
        return connections_report(*report);
    }
    case tui::Tab::Boot: {
        const CommandText summary = text_of(sources::startup_summary());
        const auto blame = shown_of(sources::startup_blame());
        return boot_report(summary, blame);
    }
    case tui::Tab::Logs: {
        const CommandText errors =
            text_of(sources::system_journal(sources::JournalLevel::Errors, SYSTEM_JOURNAL_LINES));
        const CommandText warnings =
            text_of(sources::system_journal(sources::JournalLevel::Warnings, SYSTEM_JOURNAL_LINES));
        return logs_report(errors, warnings);
    }
    case tui::Tab::Gpu:
        return gpu_report(sources::collect_gpus());
    case tui::Tab::Processes:
    case tui::Tab::Services:
    case tui::Tab::Pacman:
    case tui::Tab::Io:
    case tui::Tab::Containers:
    case tui::Tab::Recording:
    case tui::Tab::Cgroups:
        return std::unexpected(std::format("{} has no on-demand report", tui::tab_label(tab)));
    }
    std::unreachable();
}

std::expected<void, SpawnError> spawn_report(Events events, tui::Tab tab) {
    return run_detached(
        [events = std::move(events), tab] { events->send(event::Report{tab, build_report(tab)}); });
}

std::expected<void, SpawnError> spawn_doctor(Events events, tui::DoctorRequest request) {
    return run_detached([events = std::move(events), request = std::move(request)] mutable {
        DoctorFacts facts{
            .request = std::move(request),
            .news = shown_of(sources::fetch_news()),
            .last_upgrade = {},
            .disks = {},
        };
        const auto last_upgrade = sources::last_upgrade_time();
        facts.last_upgrade =
            last_upgrade.has_value()
                ? std::expected<std::optional<std::uint64_t>, std::string>(*last_upgrade)
                : std::unexpected(sources::describe(last_upgrade.error()));
        for (auto& room : sources::disk_headroom()) {
            facts.disks.push_back(
                room.has_value() ? std::expected<sources::Headroom, std::string>(*room)
                                 : std::unexpected(sources::describe(room.error())));
        }
        events->send(event::Overlay{"UPDATE DOCTOR", doctor_text(facts)});
    });
}

std::expected<void, SpawnError> spawn_pacnew_diffs(Events events, std::vector<std::string> files) {
    return run_detached([events = std::move(events), files = std::move(files)] {
        std::vector<std::pair<std::string, std::expected<std::string, std::string>>> diffs;
        diffs.reserve(files.size());
        for (const std::string& file : files) {
            diffs.emplace_back(file, shown_of(sources::pacnew_diff(file)));
        }
        events->send(event::Overlay{"PACNEW DIFFS", pacnew_text(diffs)});
    });
}

std::expected<void, SpawnError> spawn_containers(Events events, std::vector<ProcessUsage> usage) {
    return run_detached([events = std::move(events), usage = std::move(usage)] {
        events->send(event::Containers{containers_view(sources::list_containers(), usage)});
    });
}

std::expected<void, SpawnError> spawn_container_action(
    Events events,
    std::string runtime,
    std::string container,
    sources::ContainerAction action,
    std::vector<ProcessUsage> usage) {
    return run_detached([events = std::move(events),
                         runtime = std::move(runtime),
                         container = std::move(container),
                         action,
                         usage = std::move(usage)] {
        const std::string_view verb = sources::container_action_verb(action);
        events->send(
            event::Outcome{outcome_of(
                sources::control_container(runtime, container, action), verb, container)});
        events->send(event::Containers{containers_view(sources::list_containers(), usage)});
    });
}

std::expected<void, SpawnError>
spawn_container_logs(Events events, std::string runtime, std::string container, std::string name) {
    return run_detached([events = std::move(events),
                         runtime = std::move(runtime),
                         container = std::move(container),
                         name = std::move(name)] {
        auto result = shown_of(sources::container_logs(runtime, container, CONTAINER_LOG_LINES));
        events->send(event::Overlay{std::format("CONTAINER LOGS · {}", name), std::move(result)});
    });
}

std::expected<void, SpawnError> spawn_alert_action(
    Events events, tui::AlertSettings settings, Firing firing, std::string top, bool announce) {
    return run_detached([events = std::move(events),
                         settings = std::move(settings),
                         firing = std::move(firing),
                         top = std::move(top),
                         announce] {
        const auto done = run_alert_action(settings, firing, top);
        if (!done.has_value()) {
            events->send(event::Outcome{std::unexpected("alert action failed: " + done.error())});
        } else if (announce) {
            events->send(
                event::Outcome{
                    std::string("alert action ran: ") + firing.label + ' ' + firing.detail});
        }
    });
}

std::expected<void, SpawnError>
spawn_unit_action(Events events, std::string unit, sources::UnitAction action) {
    return run_detached([events = std::move(events), unit = std::move(unit), action] {
        const std::string_view verb = sources::unit_action_verb(action);
        events->send(event::Outcome{outcome_of(sources::control_unit(unit, action), verb, unit)});
    });
}

} // namespace borba::app
