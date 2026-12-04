/// @file
/// The data the screen shows: a plain, already-derived snapshot of the machine.

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

#include "borba/core/bytes.hpp"
#include "borba/core/cpu.hpp"
#include "borba/core/io_stats.hpp"
#include "borba/core/memory.hpp"
#include "borba/core/process.hpp"
#include "borba/core/services.hpp"
#include "borba/core/tree.hpp"

#include "features/cgroups/cgroup.hpp"

namespace borba::tui {

/// A value that is there or a reason it is not, as the screens receive readings.
template <typename Value> using Shown = std::expected<Value, std::string>;

/// One row of the process table.
///
/// The command line often carries passwords and personal data, so `redacted()` is the only
/// printable form and it leaves the command line out.
struct ProcessRow {
    core::Pid pid; ///< process identifier
    core::StartTime
        start_time;   ///< when this incarnation started; with `pid` it identifies the process
    core::Pid parent; ///< parent process identifier
    std::string user; ///< owner name, or numeric UID when unknown
    core::ProcessState state;  ///< scheduler state
    core::Permille cpu;        ///< CPU usage over the last window, in permille of one core
    core::Bytes memory;        ///< resident memory
    core::Nice nice;           ///< scheduling niceness
    core::ThreadCount threads; ///< number of threads
    std::string unit;          ///< systemd unit that runs the process
    std::string package;       ///< package that owns the executable
    std::string app;           ///< the name a person would give the program (`Brave`)
    std::string command;       ///< full command line

    /// Text safe for logs: every field except the command line.
    [[nodiscard]] std::string redacted() const;

    [[nodiscard]] bool operator==(const ProcessRow&) const noexcept = default;
};

/// Pressure-stall information of the three resources.
struct PressureView {
    std::optional<core::Pressure> cpu;
    std::optional<core::Pressure> memory;
    std::optional<core::Pressure> io;

    [[nodiscard]] bool operator==(const PressureView&) const noexcept = default;
};

/// One network interface with its recent throughput.
struct NetRow {
    std::string name;                              ///< interface name
    std::optional<core::BytesPerSecond> received;  ///< current receive rate
    std::optional<core::BytesPerSecond> sent;      ///< current send rate
    core::History<std::uint64_t> received_history; ///< receive rate history, in bytes per second
    core::History<std::uint64_t> sent_history;     ///< send rate history, in bytes per second

    [[nodiscard]] bool operator==(const NetRow&) const noexcept = default;
};

/// One physical disk with its recent throughput.
struct DiskRow {
    std::string name;                            ///< device name
    std::optional<core::BytesPerSecond> read;    ///< current read rate
    std::optional<core::BytesPerSecond> written; ///< current write rate

    [[nodiscard]] bool operator==(const DiskRow&) const noexcept = default;
};

/// One slice, service or scope with what it uses as a whole.
struct CgroupRow {
    core::CgroupKind kind = core::CgroupKind::Slice;
    std::string name;                                 ///< unit name (`docker.service`)
    std::uint8_t depth = 0;                           ///< how many shown slices contain it
    std::optional<core::Permille> cpu = std::nullopt; ///< CPU use, 1000 for one fully busy core
    std::optional<core::Bytes> memory = std::nullopt; ///< memory in use, page cache included
    std::optional<core::BytesPerSecond> read = std::nullopt;    ///< current read rate
    std::optional<core::BytesPerSecond> written = std::nullopt; ///< current write rate
    std::optional<std::uint64_t> processes = std::nullopt;      ///< processes and threads it holds

    [[nodiscard]] bool operator==(const CgroupRow&) const noexcept = default;
};

/// One mounted filesystem and its fill level.
struct MountRow {
    std::string mount_point;
    std::string fs_type;
    core::Bytes total; ///< filesystem size
    core::Bytes used;  ///< space in use

    [[nodiscard]] bool operator==(const MountRow&) const noexcept = default;
};

/// Running kernel versus installed modules.
struct KernelView {
    std::string running;             ///< release of the running kernel
    bool reboot_recommended = false; ///< whether a reboot is recommended

    [[nodiscard]] bool operator==(const KernelView&) const noexcept = default;
};

/// A process that maps a replaced library.
struct StaleView {
    core::Pid pid;       ///< process to restart
    std::string comm;    ///< its command name
    std::string library; ///< the replaced library

    [[nodiscard]] bool operator==(const StaleView&) const noexcept = default;
};

/// Upgrades of AUR packages and the helper that found them.
struct AurView {
    std::string helper; ///< helper that answered, for example `yay`
    Shown<std::vector<core::Upgrade>>
        upgrades; ///< packages with a newer version, or why the helper could not tell

    [[nodiscard]] bool operator==(const AurView&) const noexcept = default;
};

/// How the list of pending repository upgrades was found.
enum class RepoSource : std::uint8_t {
    Checkupdates,  ///< `checkupdates`: a temporary copy of the database, so the list is fresh
    LocalDatabase, ///< `pacman -Qu`: only what the last synchronization knows
};

/// Everything the Pacman tab shows; each part may have failed on its own.
struct PacmanView {
    Shown<std::vector<core::Upgrade>> upgrades; ///< pending upgrades, or why they are unknown
    RepoSource repo_source = RepoSource::LocalDatabase;
    std::optional<std::string> snapshot_tool;       ///< `snapper` or `timeshift` when installed
    std::vector<AurView> aur;                       ///< one entry per installed AUR helper
    Shown<std::vector<std::string>> orphans;        ///< orphaned packages, or why they are unknown
    Shown<KernelView> kernel;                       ///< kernel status, or why it is unknown
    Shown<std::vector<std::string>> pending_config; ///< leftover `.pacnew` and `.pacsave` files
    Shown<core::Bytes> cache;                       ///< size of the package cache
    std::vector<StaleView> stale;                   ///< processes using replaced libraries
    std::size_t stale_unreadable = 0;               ///< processes that could not be inspected

    [[nodiscard]] bool operator==(const PacmanView&) const noexcept = default;
};

/// One container as the runtime lists it, with what its processes use.
struct ContainerView {
    std::string runtime; ///< runtime that owns it (`podman` or `docker`)
    std::string id;      ///< identifier, as the runtime prints it
    std::string name;    ///< name given to the container
    std::string image;   ///< image it was created from
    std::string status;  ///< status text, for example `Up 3 hours`
    bool running;        ///< whether it is running now
    std::string usage;   ///< CPU and memory of its processes, ready to show

    [[nodiscard]] bool operator==(const ContainerView&) const noexcept = default;
};

/// Everything the Containers tab shows.
struct ContainersView {
    std::vector<ContainerView>
        containers; ///< containers of every installed runtime, running or not
    std::vector<std::string>
        problems;             ///< runtimes that could not list their containers, with the reason
    bool has_runtime = false; ///< whether at least one runtime answered
    std::vector<std::string>
        unlisted; ///< container scopes that run processes but that no runtime listed

    [[nodiscard]] bool operator==(const ContainersView&) const noexcept = default;
};

/// How a line of a report should look.
enum class ReportTone : std::uint8_t {
    Heading, ///< a section title
    Normal,  ///< ordinary text
    Dim,     ///< secondary text
    Good,    ///< something that is fine
    Bad,     ///< something that needs attention
};

/// One line of a report: text already formatted for the screen, and how loud it is.
struct ReportLine {
    std::string text; ///< the text; control characters are replaced when drawn
    ReportTone tone;  ///< how it should look

    [[nodiscard]] bool operator==(const ReportLine&) const noexcept = default;
};

/// The content of a tab that is built on demand: ready-to-draw lines.
struct Report {
    std::vector<ReportLine> lines; ///< top to bottom

    [[nodiscard]] bool operator==(const Report&) const noexcept = default;
};

/// Everything the screen shows for one sample.
struct Model {
    std::vector<ProcessRow> processes;        ///< process table rows
    std::size_t vanished = 0;                 ///< processes that exited between listing and reading
    std::size_t failed = 0;                   ///< processes that could not be read
    std::vector<core::Permille> cores;        ///< per-core usage
    core::History<std::uint64_t> cpu_history; ///< machine-wide usage over time, in permille
    std::optional<core::MemInfo> memory;      ///< memory and swap
    std::optional<core::LoadAvg> load;        ///< load averages
    std::optional<std::chrono::seconds> uptime;    ///< time since boot
    std::optional<core::MilliCelsius> temperature; ///< CPU temperature
    PressureView pressure;                         ///< pressure-stall information
    std::string kernel_release;                    ///< release of the running kernel
    Shown<core::UnitList> services;                ///< systemd units, or why they are unknown
    std::vector<NetRow> network;                   ///< network interfaces
    std::vector<DiskRow> disks;                    ///< physical disks
    std::vector<MountRow> mounts;                  ///< mounted filesystems
    std::vector<CgroupRow> cgroups;                ///< slices, services and scopes, in tree order

    /// An empty model, shown before the first sample arrives.
    ///
    /// @param history_len number of samples kept for sparklines
    [[nodiscard]] static Model empty(std::size_t history_len);

    [[nodiscard]] bool operator==(const Model&) const noexcept = default;
};

} // namespace borba::tui
