/// @file
/// The interactive session: what the screen asks for, and what the program does about it.
///
/// Nothing here touches the terminal library: the caller feeds in keys, mouse actions and ticks,
/// and gives a gate to run commands on the real terminal. That keeps every decision testable.

#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "borba/app/alert_watcher.hpp"
#include "borba/app/config.hpp"
#include "borba/app/private_file.hpp"
#include "borba/app/worker.hpp"
#include "borba/tui/app.hpp"
#include "borba/tui/recorder.hpp"

namespace borba::app {

/// A recording being played back: where it is and when the next sample is due.
class Replay {
public:
    /// Playback over `models`.
    ///
    /// @param models the recorded samples, oldest first; must not be empty
    /// @param interval time each sample stays on screen
    /// @param labels what to say about each sample in the header (parallel to `models`); empty
    ///        for a plain recording
    Replay(
        std::vector<tui::Model> models,
        std::chrono::milliseconds interval,
        std::vector<std::string> labels = {});

    /// Moves to the newest sample.
    ///
    /// @param app the screen state to update
    void jump_to_last(tui::App& app);

    /// Puts the sample at the current position on the screen.
    ///
    /// @param app the screen state to update
    void show(tui::App& app) const;

    /// Moves one sample back or forward, staying inside the recording.
    ///
    /// @param direction which way to go
    /// @param app the screen state to update
    void seek(tui::Seek direction, tui::App& app);

    /// Moves to the next sample when it is due; a paused screen and the last sample stay put.
    ///
    /// @param app the screen state to update
    /// @param now the current time
    void tick(tui::App& app, std::chrono::steady_clock::time_point now);

private:
    std::vector<tui::Model> models_;
    std::vector<std::string> labels_;
    std::size_t position_ = 0;
    std::chrono::milliseconds interval_;
    std::chrono::steady_clock::time_point shown_at_;
};

/// Runs a function with the terminal given back to the program being run, then takes it again.
using TerminalGate = std::function<void(const std::function<void()>&)>;

/// What to do after handling an input.
enum class Flow : std::uint8_t {
    Continue, ///< keep the screen open
    Quit,     ///< leave the program
};

/// The state of one interactive run: the screen, the worker events and an optional recording.
class Session {
public:
    /// A session.
    ///
    /// @param settings validated settings
    /// @param events where background threads report; the session reads from it
    /// @param replay the recording to play back, or nothing for the live machine
    /// @param gate how to run a command on the real terminal
    Session(
        const Settings& settings, Events events, std::optional<Replay> replay, TerminalGate gate);

    /// The screen state.
    [[nodiscard]] tui::App& app() noexcept {
        return app_;
    }

    /// The screen state.
    [[nodiscard]] const tui::App& app() const noexcept {
        return app_;
    }

    /// Handles a key press.
    ///
    /// @param key what was pressed
    [[nodiscard]] Flow press(tui::Key key);

    /// Handles a mouse action.
    ///
    /// @param mouse what the mouse did
    [[nodiscard]] Flow click(tui::Mouse mouse);

    /// Carries out a command the screen asked for.
    ///
    /// @param command what the screen asked for
    [[nodiscard]] Flow run(tui::Command command);

    /// Between inputs: advance a replay when due and show what the workers sent meanwhile.
    void idle();

private:
    [[nodiscard]] Flow handle(std::optional<tui::Command> command);
    [[nodiscard]] Flow dispatch(tui::Command command);
    [[nodiscard]] Flow execute(tui::Command command);
    void run_background(const tui::Command& command);
    void run_update(const tui::UpdatePlan& plan);
    void apply(WorkerEvent update);
    void drain_events();
    void export_current(const tui::ExportRequest& request);
    void refuse_on_recording();
    void record_sample(const tui::Model& model);
    void apply_recorder(const tui::RecorderSettings& settings);
    void export_history();
    void open_history();
    void close_history();
    void refresh_recording_view();
    void write_permanent(const tui::Model& model, std::chrono::system_clock::time_point at);
    void fire_due_alerts();
    void save_alert_settings(const tui::AlertSettings& settings);
    void test_alert_action(const tui::AlertSettings& settings);

    tui::App app_;
    Events events_;
    tui::AlertSettings alert_settings_;
    AlertWatcher watcher_;
    std::optional<std::string> state_file_;
    tui::RecorderSettings recorder_settings_;
    tui::Recorder recorder_;
    std::optional<PrivateFile> permanent_file_;
    std::optional<std::string> permanent_path_;
    std::uint64_t permanent_bytes_ = 0;
    std::optional<std::string> last_export_;
    bool browsing_history_ = false;
    std::optional<Replay> replay_;
    TerminalGate gate_;
};

/// CPU and memory of every process, to total up per container.
///
/// @param model the sample to read
[[nodiscard]] std::vector<ProcessUsage> usage_of(const tui::Model& model);

/// PID and program name of every process, to look for stale libraries.
///
/// @param model the sample to read
[[nodiscard]] std::vector<sources::ProcessName> pacman_inputs(const tui::Model& model);

} // namespace borba::app
