/// @file
/// CPU accounting: cumulative counters, deltas and usage.

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "borba/core/strong.hpp"

namespace borba::core {

struct CpuTicksTag;
struct ElapsedTicksTag;
struct PermilleTag;

/// Cumulative CPU time (utime + stime, in clock ticks) of one process.
using CpuTicks = Strong<CpuTicksTag, std::uint64_t>;

/// Wall-clock time between two samples, in clock ticks.
using ElapsedTicks = Strong<ElapsedTicksTag, std::uint64_t>;

/// CPU usage in permille of one core: 1000 is one fully busy core, 2000 is two.
using Permille = Strong<PermilleTag, std::uint64_t>;

/// Formats a usage as a percentage with one decimal digit (`3519` becomes `351.9`).
///
/// @param usage the usage to format
[[nodiscard]] std::string format_permille(Permille usage);

/// Two consecutive readings of the same counter.
///
/// Carrying both in one value, with named accessors, keeps `previous` and `current`
/// from being swapped at a call site.
///
/// @tparam Reading type of one reading
template <typename Reading> class SamplePair {
public:
    /// Pairs two readings.
    ///
    /// @param previous reading taken first
    /// @param current reading taken last
    constexpr SamplePair(Reading previous, Reading current) noexcept
        : previous_(previous)
        , current_(current) {}

    /// The reading taken first.
    [[nodiscard]] constexpr Reading previous() const noexcept {
        return previous_;
    }

    /// The reading taken last.
    [[nodiscard]] constexpr Reading current() const noexcept {
        return current_;
    }

private:
    Reading previous_;
    Reading current_;
};

/// Why a CPU usage delta could not be computed.
enum class SampleError : std::uint8_t {
    NoTimeElapsed,
    CounterWentBackwards,
    Overflow,
    NoCores,
};

/// Human-readable reason for a sampling error.
[[nodiscard]] std::string_view describe(SampleError error) noexcept;

/// CPU usage of one process over the sampling window.
///
/// @param window cumulative ticks at the previous and at the current sample
/// @param elapsed wall-clock ticks between both samples, as seen by one core
/// @return the usage, or `NoTimeElapsed` when `elapsed` is zero, `CounterWentBackwards` when
///         the counter decreased (a reused PID), `Overflow` when the scaled delta exceeds 64 bits
[[nodiscard]] std::expected<Permille, SampleError>
cpu_permille(SamplePair<CpuTicks> window, ElapsedTicks elapsed) noexcept;

/// Cumulative busy and idle ticks of the whole machine or of one core.
///
/// `busy` is user + nice + system + irq + softirq + steal; `idle` is idle + iowait.
/// Guest time is already counted inside user time by the kernel, so it is not added again.
class CpuTimes {
public:
    /// Builds a pair of cumulative counters.
    ///
    /// @param busy cumulative ticks spent doing work
    /// @param idle cumulative ticks spent idle or waiting on I/O
    constexpr CpuTimes(std::uint64_t busy, std::uint64_t idle) noexcept
        : busy_(busy)
        , idle_(idle) {}

    /// Cumulative ticks spent doing work.
    [[nodiscard]] constexpr std::uint64_t busy() const noexcept {
        return busy_;
    }

    /// Cumulative ticks spent idle or waiting on I/O.
    [[nodiscard]] constexpr std::uint64_t idle() const noexcept {
        return idle_;
    }

    /// Busy plus idle ticks, or `Overflow` when the sum exceeds 64 bits.
    [[nodiscard]] std::expected<std::uint64_t, SampleError> all_ticks() const noexcept;

    [[nodiscard]] constexpr bool operator==(const CpuTimes&) const noexcept = default;

private:
    std::uint64_t busy_;
    std::uint64_t idle_;
};

/// Machine-wide usage over the sampling window, in permille (1000 = fully busy).
///
/// @param window machine-wide counters at the previous and at the current sample
/// @return the usage, or `CounterWentBackwards` (CPU hotplug), `NoTimeElapsed` or `Overflow`
[[nodiscard]] std::expected<Permille, SampleError>
busy_permille(SamplePair<CpuTimes> window) noexcept;

/// Wall-clock ticks elapsed between two machine-wide samples, as seen by a single core.
///
/// Dividing the machine-wide delta by the core count is what makes a per-process
/// `cpu_permille` read 1000 for one fully busy core and 2000 for two.
///
/// @param window machine-wide counters at the previous and at the current sample
/// @param cores number of cores accounted in the counters
/// @return the ticks, or `NoCores` when `cores` is zero, `CounterWentBackwards` when the total
///         decreased, `Overflow` when a sum exceeds 64 bits
[[nodiscard]] std::expected<ElapsedTicks, SampleError>
elapsed_per_core(SamplePair<CpuTimes> window, std::size_t cores) noexcept;

/// Why `/proc/stat` could not be parsed.
enum class CpuStatError : std::uint8_t {
    MissingAggregate,
    MissingField,
    InvalidNumber,
    Overflow,
};

/// Human-readable reason for a `/proc/stat` error.
[[nodiscard]] std::string_view describe(CpuStatError error) noexcept;

/// Machine-wide and per-core counters read from `/proc/stat`.
class CpuSnapshot {
public:
    /// Builds a snapshot.
    ///
    /// @param total counters of the whole machine
    /// @param cores counters of each core, in kernel order
    CpuSnapshot(CpuTimes total, std::vector<CpuTimes> cores)
        : total_(total)
        , cores_(std::move(cores)) {}

    /// Counters of the whole machine.
    [[nodiscard]] CpuTimes total() const noexcept {
        return total_;
    }

    /// Counters of each core, in kernel order.
    [[nodiscard]] const std::vector<CpuTimes>& cores() const noexcept {
        return cores_;
    }

    [[nodiscard]] bool operator==(const CpuSnapshot&) const noexcept = default;

private:
    CpuTimes total_;
    std::vector<CpuTimes> cores_;
};

/// Parses the leading `cpu` lines of `/proc/stat` (see `proc_stat(5)`).
///
/// @param text full contents of `/proc/stat`
/// @return the counters, or `MissingAggregate` when the first line is not `cpu ...`,
///         `MissingField` when a cpu line has fewer than four counters, `InvalidNumber` when a
///         counter is not an unsigned integer, `Overflow` when summing counters exceeds 64 bits
[[nodiscard]] std::expected<CpuSnapshot, CpuStatError> parse_cpu_stat(std::string_view text);

} // namespace borba::core
