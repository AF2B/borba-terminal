/// @file
/// Everything the main screen shows, read in one call: processes, memory, pressure, I/O.

#pragma once

#include <chrono>
#include <cstddef>
#include <vector>

#include "borba/core/bytes.hpp"
#include "borba/core/io_stats.hpp"
#include "borba/core/memory.hpp"
#include "borba/sources/error.hpp"
#include "borba/sources/proc.hpp"

#include "features/cgroups/read.hpp"

namespace borba::sources {

/// Space used on one mounted filesystem.
class MountUsage {
public:
    /// Usage from known values.
    ///
    /// @param mount the mounted filesystem
    /// @param total size of the filesystem
    /// @param used space in use
    MountUsage(core::Mount mount, core::Bytes total, core::Bytes used)
        : mount_(std::move(mount))
        , total_(total)
        , used_(used) {}

    /// The mounted filesystem.
    [[nodiscard]] const core::Mount& mount() const noexcept {
        return mount_;
    }

    /// Size of the filesystem.
    [[nodiscard]] core::Bytes total() const noexcept {
        return total_;
    }

    /// Space in use.
    [[nodiscard]] core::Bytes used() const noexcept {
        return used_;
    }

private:
    core::Mount mount_;
    core::Bytes total_;
    core::Bytes used_;
};

/// Usage of every mounted block-device filesystem, plus how many could not be queried.
class MountReport {
public:
    /// A report from its parts.
    ///
    /// @param usages one entry per distinct device, in mount order
    /// @param unreadable mounts that `statvfs` refused or reported inconsistently
    MountReport(std::vector<MountUsage> usages, std::size_t unreadable)
        : usages_(std::move(usages))
        , unreadable_(unreadable) {}

    /// One entry per distinct device, in mount order.
    [[nodiscard]] const std::vector<MountUsage>& usages() const noexcept {
        return usages_;
    }

    /// Mounts that `statvfs` refused or reported inconsistently.
    [[nodiscard]] std::size_t unreadable() const noexcept {
        return unreadable_;
    }

private:
    std::vector<MountUsage> usages_;
    std::size_t unreadable_;
};

/// One consistent-enough read of the whole machine.
struct SystemSnapshot {
    std::chrono::steady_clock::time_point taken_at;  ///< when the read finished
    Snapshot processes;                              ///< processes and CPU counters
    Reading<core::MemInfo> memory;                   ///< memory and swap
    Reading<core::LoadAvg> load;                     ///< load averages
    Reading<std::chrono::seconds> uptime;            ///< time since boot
    Reading<core::Pressure> cpu_pressure;            ///< CPU pressure (PSI)
    Reading<core::Pressure> memory_pressure;         ///< memory pressure (PSI)
    Reading<core::Pressure> io_pressure;             ///< I/O pressure (PSI)
    Reading<core::MilliCelsius> temperature;         ///< CPU package temperature
    Reading<std::vector<core::NetCounters>> network; ///< cumulative network counters per interface
    Reading<std::vector<core::DiskCounters>> disks;  ///< cumulative I/O counters per physical disk
    Reading<MountReport> mounts;                     ///< space used per mounted filesystem
    Reading<std::vector<CgroupCounters>> cgroups;    ///< what each slice, service and scope uses
};

/// Reads the whole machine; the process part is the only one that can fail the call.
class SystemCollector {
public:
    /// Collector over the real `/proc`, `/sys` and `/etc`.
    ///
    /// @return the collector, or the errors of `ProcCollector::system`
    [[nodiscard]] static Reading<SystemCollector> system();

    /// The memory page size of this machine.
    ///
    /// @return the size, or `PageSize` if the kernel reports zero
    [[nodiscard]] static Reading<core::PageSize> page_size();

    /// Reads processes, CPU, memory, pressure, temperature, network, disks and mounts.
    ///
    /// @return the snapshot; only the process and CPU reading is mandatory, every other reading
    ///         reports its own failure inside the snapshot
    [[nodiscard]] Reading<SystemSnapshot> collect();

private:
    explicit SystemCollector(ProcCollector processes)
        : processes_(std::move(processes)) {}

    ProcCollector processes_;
};

/// The temperature of the best CPU sensor under an hwmon directory.
///
/// @param hwmon directory holding one folder per sensor (`/sys/class/hwmon`)
[[nodiscard]] Reading<core::MilliCelsius> read_temperature(const std::string& hwmon);

} // namespace borba::sources
