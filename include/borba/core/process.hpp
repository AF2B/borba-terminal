/// @file
/// Process identity and the parser of `/proc/[pid]/stat`.

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

#include "borba/core/cpu.hpp"
#include "borba/core/pages.hpp"
#include "borba/core/strong.hpp"

namespace borba::core {

struct PidTag;
struct StartTimeTag;
struct ThreadCountTag;

/// Process identifier.
using Pid = Strong<PidTag, std::uint32_t>;

/// Moment a process started, in clock ticks after boot.
using StartTime = Strong<StartTimeTag, std::uint64_t>;

/// Number of threads in a process.
using ThreadCount = Strong<ThreadCountTag, std::uint32_t>;

/// One incarnation of a process: a PID plus its start time, so a reused PID is a new identity.
class ProcessId {
public:
    /// Pairs a PID with its start time.
    ///
    /// @param pid the process identifier
    /// @param start_time when this incarnation started
    constexpr ProcessId(Pid pid, StartTime start_time) noexcept
        : pid_(pid)
        , start_time_(start_time) {}

    /// The process identifier.
    [[nodiscard]] constexpr Pid pid() const noexcept {
        return pid_;
    }

    /// When this incarnation started.
    [[nodiscard]] constexpr StartTime start_time() const noexcept {
        return start_time_;
    }

    [[nodiscard]] constexpr bool operator==(const ProcessId&) const noexcept = default;

private:
    Pid pid_;
    StartTime start_time_;
};

/// Scheduling niceness, kept between -20 (most favoured) and 19 (least favoured).
class Nice {
public:
    /// Lowest niceness.
    static constexpr std::int8_t MIN = -20;
    /// Highest niceness.
    static constexpr std::int8_t MAX = 19;

    /// Builds a niceness, moving an out-of-range value to the nearest limit.
    ///
    /// @param raw the niceness read from the kernel or typed by the person
    [[nodiscard]] static constexpr Nice clamped(std::int8_t raw) noexcept {
        if (raw < MIN) {
            return Nice(MIN);
        }
        return Nice(raw > MAX ? MAX : raw);
    }

    /// The raw niceness.
    [[nodiscard]] constexpr std::int8_t get() const noexcept {
        return raw_;
    }

    [[nodiscard]] constexpr auto operator<=>(const Nice&) const noexcept = default;
    [[nodiscard]] constexpr bool operator==(const Nice&) const noexcept = default;

private:
    constexpr explicit Nice(std::int8_t raw) noexcept
        : raw_(raw) {}

    std::int8_t raw_;
};

/// Process state, the third field of `/proc/[pid]/stat` (see `proc_pid_stat(5)`).
enum class ProcessState : std::uint8_t {
    Running,
    Sleeping,
    DiskSleep,
    Zombie,
    Stopped,
    TracingStop,
    Dead,
    Idle,
};

/// State code that no `ProcessState` recognizes.
struct UnknownStateCode {
    char code;

    [[nodiscard]] constexpr bool operator==(const UnknownStateCode&) const noexcept = default;
};

/// Parses the state character read from `/proc/[pid]/stat`.
///
/// @param code raw state character
/// @return the state, or `UnknownStateCode` when `code` matches no state
[[nodiscard]] std::expected<ProcessState, UnknownStateCode>
process_state_from_code(char code) noexcept;

/// The single character the kernel uses for a state.
///
/// @param state the state to encode
[[nodiscard]] char process_state_code(ProcessState state) noexcept;

/// A field of `/proc/[pid]/stat` that the parser reads.
enum class StatField : std::uint8_t {
    Identifier,
    State,
    ParentPid,
    UserTime,
    SystemTime,
    Niceness,
    Threads,
    StartTicks,
    ResidentPages,
};

/// Short name of a field, as `proc_pid_stat(5)` calls it.
[[nodiscard]] std::string_view field_name(StatField field) noexcept;

/// What went wrong while reading one `/proc/[pid]/stat` line.
namespace stat_error {

/// The parenthesized command name is absent.
struct MissingComm {
    [[nodiscard]] constexpr bool operator==(const MissingComm&) const noexcept = default;
};

/// The line ends before this field.
struct MissingField {
    StatField field;

    [[nodiscard]] constexpr bool operator==(const MissingField&) const noexcept = default;
};

/// This field is not a valid number.
struct InvalidNumber {
    StatField field;

    [[nodiscard]] constexpr bool operator==(const InvalidNumber&) const noexcept = default;
};

/// The state code is unknown.
struct UnknownState {
    UnknownStateCode state;

    [[nodiscard]] constexpr bool operator==(const UnknownState&) const noexcept = default;
};

/// User plus system time exceeds 64 bits.
struct CpuTimeOverflow {
    [[nodiscard]] constexpr bool operator==(const CpuTimeOverflow&) const noexcept = default;
};

} // namespace stat_error

/// Why a `/proc/[pid]/stat` line could not be parsed.
using StatParseError = std::variant<
    stat_error::MissingComm,
    stat_error::MissingField,
    stat_error::InvalidNumber,
    stat_error::UnknownState,
    stat_error::CpuTimeOverflow>;

/// Human-readable reason for a parse error.
[[nodiscard]] std::string describe(const StatParseError& error);

/// One process as seen in a single read of `/proc/[pid]/stat`.
///
/// The command name is user-controlled text that may carry personal data, so `redacted()`
/// is the only printable form and it leaves the name out.
class ProcessSample {
public:
    /// Identity of this process incarnation (PID plus start time).
    [[nodiscard]] ProcessId id() const noexcept {
        return id_;
    }

    /// Process identifier.
    [[nodiscard]] Pid pid() const noexcept {
        return id_.pid();
    }

    /// Identifier of the parent process (0 for kernel threads and init).
    [[nodiscard]] Pid parent() const noexcept {
        return parent_;
    }

    /// Executable name, truncated by the kernel to 15 bytes.
    [[nodiscard]] const std::string& comm() const noexcept {
        return comm_;
    }

    /// Scheduler state.
    [[nodiscard]] ProcessState state() const noexcept {
        return state_;
    }

    /// Cumulative user plus kernel CPU time.
    [[nodiscard]] CpuTicks cpu_ticks() const noexcept {
        return cpu_ticks_;
    }

    /// Scheduling niceness.
    [[nodiscard]] Nice nice() const noexcept {
        return nice_;
    }

    /// Number of threads in the process.
    [[nodiscard]] ThreadCount threads() const noexcept {
        return threads_;
    }

    /// Resident set size; the kernel may report a transiently negative value, clamped to zero.
    [[nodiscard]] Pages resident_pages() const noexcept {
        return resident_pages_;
    }

    /// Text safe for logs: every field except the command name, which shows as `<redacted>`.
    [[nodiscard]] std::string redacted() const;

    [[nodiscard]] bool operator==(const ProcessSample&) const noexcept = default;

private:
    friend std::expected<ProcessSample, StatParseError> parse_process_stat(std::string_view line);

    ProcessSample(
        ProcessId id,
        Pid parent,
        std::string comm,
        ProcessState state,
        CpuTicks cpu_ticks,
        Nice nice,
        ThreadCount threads,
        Pages resident_pages)
        : id_(id)
        , parent_(parent)
        , comm_(std::move(comm))
        , state_(state)
        , cpu_ticks_(cpu_ticks)
        , nice_(nice)
        , threads_(threads)
        , resident_pages_(resident_pages) {}

    ProcessId id_;
    Pid parent_;
    std::string comm_;
    ProcessState state_;
    CpuTicks cpu_ticks_;
    Nice nice_;
    ThreadCount threads_;
    Pages resident_pages_;
};

/// Parses one `/proc/[pid]/stat` line.
///
/// The command name sits between the first `(` and the **last** `)`: it may itself contain
/// spaces and parentheses, so the line cannot be split on whitespace from the start.
///
/// @param line full contents of `/proc/[pid]/stat`, already decoded to text
/// @return the sample, or a `StatParseError`: `MissingComm` when `(` or `)` is absent,
///         `MissingField` when the line ends before a required field, `InvalidNumber` when a
///         numeric field is malformed, `UnknownState` for an unknown state code,
///         `CpuTimeOverflow` when utime + stime exceeds 64 bits
[[nodiscard]] std::expected<ProcessSample, StatParseError>
parse_process_stat(std::string_view line);

} // namespace borba::core

template <> struct std::hash<borba::core::ProcessId> {
    [[nodiscard]] std::size_t operator()(const borba::core::ProcessId& id) const noexcept {
        constexpr std::size_t MIX = 0x9E3779B97F4A7C15ULL;
        constexpr unsigned LEFT_SHIFT = 6;
        constexpr unsigned RIGHT_SHIFT = 2;
        const std::size_t pid_hash = std::hash<borba::core::Pid>{}(id.pid());
        const std::size_t start_hash = std::hash<borba::core::StartTime>{}(id.start_time());
        return pid_hash ^ (start_hash + MIX + (pid_hash << LEFT_SHIFT) + (pid_hash >> RIGHT_SHIFT));
    }
};
