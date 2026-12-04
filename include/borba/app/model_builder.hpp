/// @file
/// Turns raw system snapshots into the screen's `Model`: usage from counter deltas, throughput
/// from byte deltas and bounded histories for sparklines.

#pragma once

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

#include "borba/core/bytes.hpp"
#include "borba/core/cpu.hpp"
#include "borba/core/process.hpp"
#include "borba/core/tree.hpp"
#include "borba/sources/system.hpp"
#include "borba/tui/model.hpp"

namespace borba::app {

/// Builds one `Model` per sample, remembering what the next one needs.
class ModelBuilder {
public:
    /// A builder for a machine with the given page size.
    ///
    /// @param history_len samples kept for sparklines
    /// @param page_size memory page size, to turn resident pages into bytes
    /// @param kernel_release running kernel release, shown in the header
    ModelBuilder(std::size_t history_len, core::PageSize page_size, std::string kernel_release);

    /// Replaces the unit list shown in the Services tab.
    ///
    /// @param services the units, or why they could not be listed
    void set_services(tui::Shown<core::UnitList> services);

    /// Builds the model of `snapshot`.
    ///
    /// The first call has nothing to compare with, so every usage and rate reads zero.
    ///
    /// @param snapshot the newest read of the machine
    [[nodiscard]] tui::Model build(const sources::SystemSnapshot& snapshot);

private:
    using Counters = std::unordered_map<std::string, std::pair<core::Bytes, core::Bytes>>;
    using Elapsed = std::optional<std::chrono::milliseconds>;

    /// What the previous sample looked like, to compute deltas against.
    struct Previous {
        std::chrono::steady_clock::time_point taken_at;
        core::CpuSnapshot cpu;
        std::unordered_map<core::ProcessId, core::CpuTicks> ticks;
        Counters network;
        Counters disks;
        std::unordered_map<std::string, sources::CgroupCounters> cgroups;
    };

    [[nodiscard]] std::vector<core::Permille> core_usage(const core::CpuSnapshot& cpu) const;
    [[nodiscard]] core::Permille total_usage(const core::CpuSnapshot& cpu) const;
    [[nodiscard]] std::vector<tui::ProcessRow> process_rows(
        const std::vector<sources::ProcessRecord>& records, const core::CpuSnapshot& cpu) const;
    [[nodiscard]] core::Permille process_usage(
        const core::ProcessId& id,
        core::CpuTicks ticks,
        const std::optional<core::ElapsedTicks>& elapsed) const;
    [[nodiscard]] std::vector<tui::NetRow>
    network_rows(const sources::SystemSnapshot& snapshot, const Elapsed& elapsed);
    [[nodiscard]] std::vector<tui::DiskRow>
    disk_rows(const sources::SystemSnapshot& snapshot, const Elapsed& elapsed) const;
    [[nodiscard]] std::vector<tui::CgroupRow>
    cgroup_rows(const sources::SystemSnapshot& snapshot, const Elapsed& elapsed) const;
    void remember(const sources::SystemSnapshot& snapshot);

    std::size_t history_len_;
    core::PageSize page_size_;
    std::string kernel_release_;
    std::optional<Previous> previous_;
    core::History<std::uint64_t> cpu_history_;
    std::unordered_map<
        std::string,
        std::pair<core::History<std::uint64_t>, core::History<std::uint64_t>>>
        network_history_;
    tui::Shown<core::UnitList> services_;
};

} // namespace borba::app
