/// @file
/// Changing how the kernel schedules a process: niceness and CPU affinity.
///
/// Linux keeps both per thread, so every function here walks `/proc/<pid>/task` and applies the
/// change to each thread. The process is identified by PID plus start time; the start time is
/// checked right before the change. Unlike signals there is no pidfd form of these syscalls, so
/// a PID reused in the microseconds after the check is a residual risk (the effect is a changed
/// priority or CPU mask, not a terminated process).

#pragma once

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <variant>

#include "borba/core/process.hpp"
#include "borba/sources/error.hpp"

namespace borba::sources {

/// The number of CPUs the kernel's affinity mask can hold.
inline constexpr std::size_t MAX_CPU = 1'024;

/// Why a scheduling change was not applied.
namespace schedule_error {

/// The process belongs to another user, or raising priority needs privileges.
struct NotPermitted {
    [[nodiscard]] bool operator==(const NotPermitted&) const noexcept = default;
};

/// The process exited, or its PID now belongs to a different process.
struct NoSuchProcess {
    [[nodiscard]] bool operator==(const NoSuchProcess&) const noexcept = default;
};

/// The PID is zero or does not fit the kernel's PID type.
struct InvalidPid {
    core::Pid pid;

    [[nodiscard]] bool operator==(const InvalidPid&) const noexcept = default;
};

/// The CPU list is empty: a process cannot run nowhere.
struct NoCpuSelected {
    [[nodiscard]] bool operator==(const NoCpuSelected&) const noexcept = default;
};

/// A CPU index beyond what the kernel's mask can hold.
struct CpuOutOfRange {
    std::size_t cpu;

    [[nodiscard]] bool operator==(const CpuOutOfRange&) const noexcept = default;
};

/// Any other OS error.
struct Os {
    IoFailure failure;

    [[nodiscard]] bool operator==(const Os&) const noexcept = default;
};

} // namespace schedule_error

/// Why a scheduling change was not applied.
using ScheduleError = std::variant<
    schedule_error::NotPermitted,
    schedule_error::NoSuchProcess,
    schedule_error::InvalidPid,
    schedule_error::NoCpuSelected,
    schedule_error::CpuOutOfRange,
    schedule_error::Os>;

/// Human-readable reason for a scheduling error.
[[nodiscard]] std::string describe(const ScheduleError& error);

/// Sets the niceness of every thread of the process.
///
/// @param id PID plus start time of the process
/// @param nice new niceness; lowering it below the current value needs privileges
/// @return nothing on success, or `InvalidPid`, `NoSuchProcess` (exited or PID reused),
///         `NotPermitted` or `Os`
[[nodiscard]] std::expected<void, ScheduleError> set_nice(core::ProcessId id, core::Nice nice);

/// Restricts every thread of the process to the given CPUs.
///
/// @param id PID plus start time of the process
/// @param cpus indices of the CPUs the process may run on; must not be empty
/// @return nothing on success, or `NoCpuSelected`, `CpuOutOfRange`, `InvalidPid`,
///         `NoSuchProcess`, `NotPermitted` or `Os` (for example a CPU the cgroup does not allow)
[[nodiscard]] std::expected<void, ScheduleError>
set_affinity(core::ProcessId id, std::span<const std::size_t> cpus);

} // namespace borba::sources
