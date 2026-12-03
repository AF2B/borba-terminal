/// @file
/// Background threads: the sampler, the pacman report, the journal reader and the one-shot jobs.
///
/// The screen never waits for I/O: every slow read runs here and arrives as a `WorkerEvent`.

#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#include "borba/app/alert_watcher.hpp"
#include "borba/app/config.hpp"
#include "borba/app/reports.hpp"
#include "borba/core/process.hpp"
#include "borba/sources/containers.hpp"
#include "borba/sources/pacman.hpp"
#include "borba/sources/units.hpp"
#include "borba/tui/input.hpp"
#include "borba/tui/model.hpp"

namespace borba::app {

/// What a background thread reports to the screen.
namespace event {

/// A new sample.
struct Model {
    tui::Model model;
};

/// A sample could not be taken.
struct Failure {
    std::string reason;
};

/// A freshly built Pacman report.
struct Pacman {
    tui::PacmanView view;
};

/// The journal of a unit, or why it could not be read.
struct Logs {
    std::string unit;               ///< unit the text belongs to
    tui::Shown<std::string> result; ///< journal text, or the failure message
};

/// The outcome of an action: a confirmation, or why it failed.
struct Outcome {
    tui::Shown<std::string> result;
};

/// Text for the overlay: everything known about one process, or why it is unknown.
struct Overlay {
    std::string title;              ///< what the text is about
    tui::Shown<std::string> result; ///< the text, or the failure message
};

/// The listed containers, or why they could not be listed.
struct Containers {
    tui::Shown<tui::ContainersView> result;
};

/// The report of an on-demand tab.
struct Report {
    tui::Tab tab;                   ///< the tab it belongs to
    tui::Shown<tui::Report> result; ///< the report, or why it could not be built
};

} // namespace event

/// What a background thread reports to the screen.
using WorkerEvent = std::variant<
    event::Model,
    event::Failure,
    event::Pacman,
    event::Logs,
    event::Outcome,
    event::Overlay,
    event::Containers,
    event::Report>;

/// A thread-safe queue of events from many threads to one.
///
/// Sending after `close` is refused, so a thread that outlives the screen cannot pile up events.
class EventQueue {
public:
    EventQueue() = default;
    EventQueue(const EventQueue&) = delete;
    EventQueue& operator=(const EventQueue&) = delete;
    EventQueue(EventQueue&&) = delete;
    EventQueue& operator=(EventQueue&&) = delete;
    ~EventQueue() = default;

    /// Sets what runs after each event is queued, for example waking the screen's loop.
    ///
    /// @param wakeup called on the sending thread, outside the queue's lock
    void set_wakeup(std::function<void()> wakeup);

    /// Queues an event.
    ///
    /// @param event what happened
    /// @return `false` when the queue is closed and the event was dropped
    bool send(WorkerEvent event);

    /// The oldest event, if there is one.
    [[nodiscard]] std::optional<WorkerEvent> try_receive();

    /// Waits for the oldest event.
    ///
    /// @param timeout longest time to wait
    /// @return the event, or nothing after `timeout` (or once the queue is closed and empty)
    [[nodiscard]] std::optional<WorkerEvent> receive_for(std::chrono::milliseconds timeout);

    /// Refuses further events and wakes everyone waiting.
    void close();

private:
    std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<WorkerEvent> events_;
    std::function<void()> wakeup_;
    bool closed_ = false;
};

/// Keeps the sampler running; dropping it asks the thread to stop and waits for it.
class SamplerHandle {
public:
    explicit SamplerHandle(std::jthread thread) noexcept
        : thread_(std::move(thread)) {}

private:
    std::jthread thread_;
};

/// The queue every spawn function reports to.
using Events = std::shared_ptr<EventQueue>;

/// Why a thread could not be started.
struct SpawnError {
    int code; ///< the `errno` value

    [[nodiscard]] bool operator==(const SpawnError&) const noexcept = default;
};

/// Starts the sampler thread.
///
/// The thread loads the user and package tables first, so the screen opens at once and the first
/// sample arrives a moment later.
///
/// @param settings sampling interval and history length
/// @param events where samples are sent
/// @return the handle that stops the thread, or the error if the thread cannot be created
[[nodiscard]] std::expected<SamplerHandle, SpawnError>
spawn_sampler(const Settings& settings, Events events);

/// Builds the Pacman report on its own thread.
///
/// @param events where the report is sent
/// @param processes PID and name of the running processes, to look for stale libraries
[[nodiscard]] std::expected<void, SpawnError>
spawn_pacman(Events events, std::vector<sources::ProcessName> processes);

/// Reads the journal of `unit` on its own thread.
///
/// @param events where the text is sent
/// @param unit unit to read
[[nodiscard]] std::expected<void, SpawnError> spawn_logs(Events events, std::string unit);

/// Reads everything known about one process on its own thread.
///
/// @param events where the text is sent
/// @param id process to inspect: PID plus start time
/// @param label short name for the overlay title
[[nodiscard]] std::expected<void, SpawnError>
spawn_detail(Events events, core::ProcessId id, std::string label);

/// Builds the report of an on-demand tab on its own thread.
///
/// @param events where the report is sent
/// @param tab the tab to build
[[nodiscard]] std::expected<void, SpawnError> spawn_report(Events events, tui::Tab tab);

/// The report of an on-demand tab, built on the calling thread.
///
/// @param tab the tab to build
/// @return the report, or why it could not be built (also for a tab that has no report)
[[nodiscard]] tui::Shown<tui::Report> build_report(tui::Tab tab);

/// Gathers what the Update Doctor needs (the news needs the network, so it takes a moment) and
/// sends the write-up as overlay text.
///
/// @param events where the text is sent
/// @param request the Pacman report and the stale services the screen had
[[nodiscard]] std::expected<void, SpawnError>
spawn_doctor(Events events, tui::DoctorRequest request);

/// Compares each `.pacnew` file with the configuration it belongs to, on its own thread.
///
/// @param events where the text is sent
/// @param files `.pacnew` files, as the Pacman report listed them
[[nodiscard]] std::expected<void, SpawnError>
spawn_pacnew_diffs(Events events, std::vector<std::string> files);

/// Lists the containers of every installed runtime on its own thread.
///
/// @param events where the list is sent
/// @param usage the running processes, to total up per container
[[nodiscard]] std::expected<void, SpawnError>
spawn_containers(Events events, std::vector<ProcessUsage> usage);

/// Acts on one container on its own thread, then lists the containers again so the screen shows
/// the new state.
///
/// @param events where the outcome and the new list are sent
/// @param runtime runtime that owns the container
/// @param container identifier of the container
/// @param action what to do with it
/// @param usage the running processes, to total up per container
[[nodiscard]] std::expected<void, SpawnError> spawn_container_action(
    Events events,
    std::string runtime,
    std::string container,
    sources::ContainerAction action,
    std::vector<ProcessUsage> usage);

/// Reads the latest log lines of a container on its own thread.
///
/// @param events where the text is sent
/// @param runtime runtime that owns the container
/// @param container identifier of the container
/// @param name container name, for the overlay title
[[nodiscard]] std::expected<void, SpawnError>
spawn_container_logs(Events events, std::string runtime, std::string container, std::string name);

/// Carries out what an alert asks for (notification, command) on its own thread.
///
/// Only a failure is reported, unless `announce` is set, which also reports success.
///
/// @param events where the outcome is sent
/// @param settings what to do
/// @param firing the alert that fired
/// @param top the heaviest processes, already worded
/// @param announce whether to say so when everything worked
[[nodiscard]] std::expected<void, SpawnError> spawn_alert_action(
    Events events, tui::AlertSettings settings, Firing firing, std::string top, bool announce);

/// Runs a start, stop or restart on its own thread: `systemctl` can take seconds.
///
/// @param events where the outcome is sent
/// @param unit unit to act on
/// @param action what to do with it
[[nodiscard]] std::expected<void, SpawnError>
spawn_unit_action(Events events, std::string unit, sources::UnitAction action);

} // namespace borba::app
