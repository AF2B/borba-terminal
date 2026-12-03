/// @file
/// Turning what the data sources found into the lines each tab and overlay shows.
///
/// Everything here is pure formatting: no I/O, so each report can be tested with made-up data.

#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "borba/core/bytes.hpp"
#include "borba/core/cpu.hpp"
#include "borba/core/news.hpp"
#include "borba/core/startup.hpp"
#include "borba/sources/connections.hpp"
#include "borba/sources/containers.hpp"
#include "borba/sources/detail.hpp"
#include "borba/sources/doctor.hpp"
#include "borba/sources/gpu.hpp"
#include "borba/tui/input.hpp"
#include "borba/tui/model.hpp"

namespace borba::app {

/// The text of a command's output, or why the command failed.
using CommandText = std::expected<std::string, std::string>;

/// The CPU and memory of one running process, to total up per container.
struct ProcessUsage {
    std::string unit;   ///< systemd unit that runs the process
    core::Permille cpu; ///< CPU usage over the last window
    core::Bytes memory; ///< resident memory
};

/// Everything the Update Doctor gathered, ready to be written up.
struct DoctorFacts {
    tui::DoctorRequest request; ///< the Pacman report and the stale services
    std::expected<core::NewsFeed, std::string>
        news; ///< the news feed, or why it could not be fetched
    std::expected<std::optional<std::uint64_t>, std::string>
        last_upgrade; ///< when the last full upgrade started (empty inside: never found), or why
    std::vector<std::expected<sources::Headroom, std::string>>
        disks; ///< free space where an upgrade writes
};

/// The Connections tab: every socket with the process that owns it.
///
/// @param report sockets read from `/proc/net` and matched to processes
[[nodiscard]] tui::Report connections_report(const sources::ConnectionReport& report);

/// The overlay text for one process: executable, memory, descriptors, sockets and limits.
///
/// @param detail what the kernel says about the process
[[nodiscard]] std::string detail_text(const sources::ProcessDetail& detail);

/// The Boot tab: the startup summary and the slowest units.
///
/// @param summary output of `systemd-analyze time`, or why it failed
/// @param blame the per-unit startup times, or why they are unknown
[[nodiscard]] tui::Report boot_report(
    const CommandText& summary, const std::expected<core::StartupBlame, std::string>& blame);

/// The Logs tab: errors and warnings of the system journal since boot.
///
/// @param errors emergency to error lines, or why they could not be read
/// @param warnings warning lines, or why they could not be read
[[nodiscard]] tui::Report logs_report(const CommandText& errors, const CommandText& warnings);

/// The GPU tab.
///
/// @param report the cards found under `/sys/class/drm` and by `nvidia-smi`
[[nodiscard]] tui::Report gpu_report(const sources::GpuReport& report);

/// The overlay text of the Update Doctor.
///
/// @param facts what was gathered about the machine, the news and the disks
[[nodiscard]] std::string doctor_text(const DoctorFacts& facts);

/// The overlay text for the `.pacnew` comparisons: one section per file.
///
/// @param diffs the file and its diff text, or why the comparison failed, per `.pacnew` file
[[nodiscard]] std::string pacnew_text(
    const std::vector<std::pair<std::string, std::expected<std::string, std::string>>>& diffs);

/// The Containers tab: what each runtime lists, with the processes found in each container.
///
/// @param listings what every installed runtime answered
/// @param usage CPU and memory of the running processes, matched to containers by their unit
[[nodiscard]] tui::ContainersView containers_view(
    const std::vector<sources::RuntimeListing>& listings, const std::vector<ProcessUsage>& usage);

} // namespace borba::app
