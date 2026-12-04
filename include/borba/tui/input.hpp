/// @file
/// What the person can press, and what the screen asks the program to do about it.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "borba/core/process.hpp"
#include "borba/tui/alerts.hpp"
#include "borba/tui/model.hpp"
#include "borba/tui/recorder.hpp"

namespace borba::tui {

/// A key press, independent of any terminal library.
struct Key {
    /// Which key.
    enum class Kind : std::uint8_t {
        Char,      ///< a printable character (`character`)
        Up,        ///< arrow up
        Down,      ///< arrow down
        Left,      ///< arrow left
        Right,     ///< arrow right
        PageUp,    ///< page up
        PageDown,  ///< page down
        Home,      ///< home
        End,       ///< end
        Enter,     ///< enter
        Escape,    ///< escape
        Backspace, ///< backspace
        Tab,       ///< tab
        BackTab,   ///< shift+tab
    };

    Kind kind = Kind::Char;
    char32_t character = U'\0';

    /// The key for a printable character.
    ///
    /// @param character the character typed
    [[nodiscard]] static constexpr Key of(char32_t character) noexcept {
        return {Kind::Char, character};
    }

    /// A key that is not a character.
    ///
    /// @param kind which key; `Char` is not valid here
    [[nodiscard]] static constexpr Key named(Kind kind) noexcept {
        return {kind, U'\0'};
    }

    [[nodiscard]] constexpr bool operator==(const Key&) const noexcept = default;
};

/// A screen of the program.
enum class Tab : std::uint8_t {
    Processes,   ///< process table
    Services,    ///< systemd units
    Pacman,      ///< Arch package manager report
    Io,          ///< network, disks and mounts
    Connections, ///< open sockets and the processes that own them
    Boot,        ///< startup time per unit
    Logs,        ///< warnings and errors of the system journal
    Gpu,         ///< graphics cards
    Containers,  ///< containers and the processes in them
    Recording,   ///< the recorder and the way back in time
    Cgroups,     ///< what each systemd service, scope and slice uses as a whole
};

/// Every tab, in display order.
inline constexpr std::array<Tab, 11> ALL_TABS = {
    Tab::Processes,
    Tab::Services,
    Tab::Pacman,
    Tab::Io,
    Tab::Connections,
    Tab::Boot,
    Tab::Logs,
    Tab::Gpu,
    Tab::Containers,
    Tab::Recording,
    Tab::Cgroups,
};

/// Name shown in the tab bar.
[[nodiscard]] std::string_view tab_label(Tab tab) noexcept;

/// Whether the tab shows a report loaded on demand.
[[nodiscard]] bool tab_is_report(Tab tab) noexcept;

/// Lower-case name for file names (`network-disk`).
[[nodiscard]] std::string_view tab_slug(Tab tab) noexcept;

/// Zero-based position of a tab in `ALL_TABS`.
[[nodiscard]] std::size_t tab_index(Tab tab) noexcept;

/// The tab at `index`, wrapping around in both directions.
///
/// @param index zero-based position, taken modulo the number of tabs
[[nodiscard]] Tab tab_wrapping(std::ptrdiff_t index) noexcept;

/// Column the process table is sorted by.
enum class SortKey : std::uint8_t {
    Cpu,     ///< CPU usage
    Memory,  ///< resident memory
    Pid,     ///< process identifier
    Command, ///< command line
};

/// Number of sortable columns.
inline constexpr std::size_t SORT_KEY_COUNT = 4;

/// The next column in the cycle.
[[nodiscard]] SortKey next_sort_key(SortKey key) noexcept;

/// Whether the largest value comes first by default.
[[nodiscard]] bool sorts_descending_by_default(SortKey key) noexcept;

/// Column title.
[[nodiscard]] std::string_view sort_label(SortKey key) noexcept;

/// A signal offered in the dialog.
enum class SignalChoice : std::uint8_t {
    Terminate, ///< ask the process to finish cleanly
    Hangup,    ///< ask the process to reload its configuration
    Kill,      ///< end the process immediately
};

/// Choices in the order the dialog lists them.
inline constexpr std::array<SignalChoice, 3> ALL_SIGNAL_CHOICES = {
    SignalChoice::Terminate,
    SignalChoice::Hangup,
    SignalChoice::Kill,
};

/// Signal name.
[[nodiscard]] std::string_view signal_choice_name(SignalChoice choice) noexcept;

/// What the signal does, in one phrase.
[[nodiscard]] std::string_view signal_choice_effect(SignalChoice choice) noexcept;

/// An action offered for a systemd unit.
enum class ServiceAction : std::uint8_t {
    Restart, ///< stop and start the unit again
    Stop,    ///< stop the unit
    Start,   ///< start the unit
};

/// Actions in the order the dialog lists them.
inline constexpr std::array<ServiceAction, 3> ALL_SERVICE_ACTIONS = {
    ServiceAction::Restart,
    ServiceAction::Stop,
    ServiceAction::Start,
};

/// Action name.
[[nodiscard]] std::string_view service_action_name(ServiceAction action) noexcept;

/// What the action does, in one phrase.
[[nodiscard]] std::string_view service_action_effect(ServiceAction action) noexcept;

/// Which way to move through a recording.
enum class Seek : std::uint8_t {
    Backward, ///< one sample back
    Forward,  ///< one sample forward
};

/// An action offered for a container.
enum class ContainerChoice : std::uint8_t {
    Restart, ///< stop and start again
    Stop,    ///< stop it
    Start,   ///< start a stopped container
    Remove,  ///< delete a stopped container
};

/// Choices in the order the dialog lists them.
inline constexpr std::array<ContainerChoice, 4> ALL_CONTAINER_CHOICES = {
    ContainerChoice::Restart,
    ContainerChoice::Stop,
    ContainerChoice::Start,
    ContainerChoice::Remove,
};

/// Action name.
[[nodiscard]] std::string_view container_choice_name(ContainerChoice choice) noexcept;

/// What the action does, in one phrase.
[[nodiscard]] std::string_view container_choice_effect(ContainerChoice choice) noexcept;

/// What the person chose to update in the Pacman tab.
namespace update_plan {

/// A full system upgrade of the repositories.
struct Repositories {
    [[nodiscard]] bool operator==(const Repositories&) const noexcept = default;
};

/// Every pending AUR upgrade of one helper.
struct AurAll {
    std::string helper; ///< helper to run, for example `yay`

    [[nodiscard]] bool operator==(const AurAll&) const noexcept = default;
};

/// Chosen AUR packages of one helper.
struct AurPackages {
    std::string helper;                ///< helper to run, for example `yay`
    std::vector<std::string> packages; ///< packages to upgrade; never empty

    [[nodiscard]] bool operator==(const AurPackages&) const noexcept = default;
};

/// A snapshot of the system.
struct Snapshot {
    std::string tool; ///< snapshot tool to run, `snapper` or `timeshift`

    [[nodiscard]] bool operator==(const Snapshot&) const noexcept = default;
};

/// A snapshot, then the full repository upgrade.
struct RepositoriesAfterSnapshot {
    std::string tool; ///< snapshot tool to run, `snapper` or `timeshift`

    [[nodiscard]] bool operator==(const RepositoriesAfterSnapshot&) const noexcept = default;
};

/// Merge the `.pacnew` files with `pacdiff`.
struct MergeConfigs {
    [[nodiscard]] bool operator==(const MergeConfigs&) const noexcept = default;
};

/// Restart systemd units.
struct RestartUnits {
    std::vector<std::string> units; ///< units to restart; never empty

    [[nodiscard]] bool operator==(const RestartUnits&) const noexcept = default;
};

} // namespace update_plan

/// What the person chose to update in the Pacman tab.
using UpdatePlan = std::variant<
    update_plan::Repositories,
    update_plan::AurAll,
    update_plan::AurPackages,
    update_plan::Snapshot,
    update_plan::RepositoriesAfterSnapshot,
    update_plan::MergeConfigs,
    update_plan::RestartUnits>;

/// What the Update Doctor looks at: the Pacman report as it is on screen, and the services that
/// still run with a replaced library.
struct DoctorRequest {
    PacmanView pacman; ///< the Pacman report
    std::vector<std::string>
        stale_units; ///< services that map a replaced library; restarting them picks up the new one

    [[nodiscard]] bool operator==(const DoctorRequest&) const noexcept = default;
};

/// How the process table was ordered when it was exported.
struct ExportOrder {
    SortKey column;  ///< column the table was sorted by
    bool descending; ///< largest value first
    bool tree;       ///< rows were arranged as a tree, so the column did not apply

    [[nodiscard]] constexpr bool operator==(const ExportOrder&) const noexcept = default;
};

/// What one tab holds, as the person was seeing it.
namespace export_content {

/// Processes that passed the filter, in display order.
struct Processes {
    std::vector<core::Pid> pids;

    [[nodiscard]] bool operator==(const Processes&) const noexcept = default;
};

/// Units that passed the filter, in display order.
struct Services {
    std::vector<std::string> units;

    [[nodiscard]] bool operator==(const Services&) const noexcept = default;
};

/// The Pacman report.
struct Pacman {
    PacmanView view;

    [[nodiscard]] bool operator==(const Pacman&) const noexcept = default;
};

/// Network, disks and mounts of the current sample.
struct Io {
    [[nodiscard]] bool operator==(const Io&) const noexcept = default;
};

/// The slices, services and scopes of the view that was shown, in the order it was shown.
struct Cgroups {
    std::vector<CgroupRow> rows;

    [[nodiscard]] bool operator==(const Cgroups&) const noexcept = default;
};

/// The containers, with their state and usage.
struct Containers {
    ContainersView view;

    [[nodiscard]] bool operator==(const Containers&) const noexcept = default;
};

/// The report of an on-demand tab.
struct ReportContent {
    Report report;

    [[nodiscard]] bool operator==(const ReportContent&) const noexcept = default;
};

} // namespace export_content

/// What one tab holds, as the person was seeing it.
using ExportContent = std::variant<
    export_content::Processes,
    export_content::Services,
    export_content::Pacman,
    export_content::Io,
    export_content::Cgroups,
    export_content::Containers,
    export_content::ReportContent>;

/// What to write when the person asks to export the tab being shown.
struct ExportRequest {
    Tab tab;                          ///< the tab being exported
    std::string filter;               ///< filter text in effect, empty when none
    std::optional<ExportOrder> order; ///< ordering of the process table; empty on other tabs
    ExportContent content;            ///< the content itself

    [[nodiscard]] bool operator==(const ExportRequest&) const noexcept = default;
};

/// What the screen asks the program to do.
namespace command {

/// Leave the program.
struct Quit {
    [[nodiscard]] bool operator==(const Quit&) const noexcept = default;
};

/// Step through a recording; ignored while showing live data.
struct SeekTo {
    Seek direction;

    [[nodiscard]] bool operator==(const SeekTo&) const noexcept = default;
};

/// Deliver a signal to a process.
struct SendSignal {
    core::ProcessId id; ///< PID plus start time, so a reused PID is never hit
    SignalChoice signal = SignalChoice::Terminate; ///< signal to send

    [[nodiscard]] bool operator==(const SendSignal&) const noexcept = default;
};

/// Change the niceness of a process.
struct SetNice {
    core::ProcessId id;                       ///< PID plus start time
    core::Nice nice = core::Nice::clamped(0); ///< new niceness

    [[nodiscard]] bool operator==(const SetNice&) const noexcept = default;
};

/// Restrict a process to some CPUs.
struct SetAffinity {
    core::ProcessId id;            ///< PID plus start time
    std::vector<std::size_t> cpus; ///< indices of the CPUs the process may use; never empty

    [[nodiscard]] bool operator==(const SetAffinity&) const noexcept = default;
};

/// Start, stop or restart a unit.
struct ControlUnit {
    std::string unit;     ///< unit to act on
    ServiceAction action; ///< what to do

    [[nodiscard]] bool operator==(const ControlUnit&) const noexcept = default;
};

/// Write the tab being shown to a JSON file.
struct Export {
    ExportRequest request;

    [[nodiscard]] bool operator==(const Export&) const noexcept = default;
};

/// Run an update on the real terminal, where passwords and confirmations can be answered.
struct RunUpdate {
    UpdatePlan plan;

    [[nodiscard]] bool operator==(const RunUpdate&) const noexcept = default;
};

/// Check what to know before and after an update: news, disk, snapshot, restarts, configs.
struct LoadDoctor {
    DoctorRequest request;

    [[nodiscard]] bool operator==(const LoadDoctor&) const noexcept = default;
};

/// Show what changed between each `.pacnew` file and the configuration it belongs to.
struct LoadPacnewDiffs {
    std::vector<std::string> files;

    [[nodiscard]] bool operator==(const LoadPacnewDiffs&) const noexcept = default;
};

/// Show everything known about one process.
struct LoadDetail {
    core::ProcessId id; ///< PID plus start time
    std::string label;  ///< short name for the overlay title

    [[nodiscard]] bool operator==(const LoadDetail&) const noexcept = default;
};

/// Build the report of a tab that loads on demand.
struct LoadReport {
    Tab tab;

    [[nodiscard]] bool operator==(const LoadReport&) const noexcept = default;
};

/// List the containers of every installed runtime.
struct LoadContainers {
    [[nodiscard]] bool operator==(const LoadContainers&) const noexcept = default;
};

/// Start, stop, restart or remove a container.
struct ControlContainer {
    std::string runtime; ///< runtime that owns the container
    std::string id;      ///< container identifier
    ContainerChoice action;

    [[nodiscard]] bool operator==(const ControlContainer&) const noexcept = default;
};

/// Show the latest log lines of a container.
struct LoadContainerLogs {
    std::string runtime; ///< runtime that owns the container
    std::string id;      ///< container identifier
    std::string name;    ///< container name, for the overlay title

    [[nodiscard]] bool operator==(const LoadContainerLogs&) const noexcept = default;
};

/// Keep these alert settings: use them from now on and remember them for the next run.
struct SaveAlertSettings {
    AlertSettings settings;

    [[nodiscard]] bool operator==(const SaveAlertSettings&) const noexcept = default;
};

/// Fire the notification and the command of these alert settings once, with sample values.
struct TestAlertAction {
    AlertSettings settings;

    [[nodiscard]] bool operator==(const TestAlertAction&) const noexcept = default;
};

/// Use these recorder settings from now on and remember them for the next run.
struct SetRecorder {
    RecorderSettings settings;

    [[nodiscard]] bool operator==(const SetRecorder&) const noexcept = default;
};

/// Save what the recorder holds to a JSON Lines file in the current directory.
struct ExportRecording {
    [[nodiscard]] bool operator==(const ExportRecording&) const noexcept = default;
};

/// Show the recorded samples, starting from the newest.
struct OpenHistory {
    [[nodiscard]] bool operator==(const OpenHistory&) const noexcept = default;
};

/// Go back to the live machine.
struct CloseHistory {
    [[nodiscard]] bool operator==(const CloseHistory&) const noexcept = default;
};

/// Rebuild the Pacman report.
struct RefreshPacman {
    [[nodiscard]] bool operator==(const RefreshPacman&) const noexcept = default;
};

/// Fetch the journal of a unit.
struct LoadLogs {
    std::string unit; ///< unit whose journal is wanted

    [[nodiscard]] bool operator==(const LoadLogs&) const noexcept = default;
};

} // namespace command

/// What the screen asks the program to do.
using Command = std::variant<
    command::Quit,
    command::SeekTo,
    command::SendSignal,
    command::SetNice,
    command::SetAffinity,
    command::ControlUnit,
    command::Export,
    command::RunUpdate,
    command::LoadDoctor,
    command::LoadPacnewDiffs,
    command::LoadDetail,
    command::LoadReport,
    command::LoadContainers,
    command::ControlContainer,
    command::LoadContainerLogs,
    command::RefreshPacman,
    command::LoadLogs,
    command::SaveAlertSettings,
    command::TestAlertAction,
    command::SetRecorder,
    command::ExportRecording,
    command::OpenHistory,
    command::CloseHistory>;

} // namespace borba::tui
