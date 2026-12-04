/// @file
/// Control-group (cgroup v2) readings: what a systemd unit or slice uses as a whole.

#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

#include "borba/core/bytes.hpp"
#include "borba/core/cpu.hpp"

namespace borba::core {

/// What a cgroup directory stands for, from the suffix of its name.
enum class CgroupKind : std::uint8_t {
    Service, ///< a systemd service (`docker.service`)
    Scope,   ///< a group of processes started from outside systemd (`app-chrome.scope`)
    Slice,   ///< a node of the hierarchy that groups services and scopes (`system.slice`)
};

/// The kind of cgroup a directory name stands for.
///
/// @param name the directory name (`docker.service`)
/// @return the kind, or `std::nullopt` for any other name (mounts, sockets, `cgroup.procs`...)
[[nodiscard]] std::optional<CgroupKind> cgroup_kind_of(std::string_view name) noexcept;

/// The name of a kind in files and on screen.
///
/// @param kind the kind
[[nodiscard]] std::string_view cgroup_kind_name(CgroupKind kind) noexcept;

/// The kind with a name.
///
/// @param name `service`, `scope` or `slice`
[[nodiscard]] std::optional<CgroupKind> cgroup_kind_from_name(std::string_view name) noexcept;

/// Why a cgroup file could not be parsed.
enum class CgroupError : std::uint8_t {
    MissingField,  ///< the file lacks the counter that was asked for
    InvalidNumber, ///< a counter is not an unsigned integer, or a sum overflows
};

/// Human-readable reason for a cgroup parse error.
[[nodiscard]] std::string_view describe(CgroupError error) noexcept;

/// Bytes read from and written to block devices by a cgroup, summed over every device.
struct CgroupIo {
    Bytes read;
    Bytes written;

    [[nodiscard]] bool operator==(const CgroupIo&) const noexcept = default;
};

/// The `usage_usec` of a `cpu.stat` file: CPU time the cgroup has used since it was created.
///
/// @param text full contents of `cpu.stat`
/// @return the microseconds, or `MissingField` when there is no `usage_usec` line,
///         `InvalidNumber` when it is not an unsigned integer
[[nodiscard]] std::expected<std::uint64_t, CgroupError> parse_cpu_usage(std::string_view text);

/// A file that holds one counter, such as `memory.current` or `pids.current`.
///
/// @param text full contents of the file
/// @return the counter, or `MissingField` when the file is empty, `InvalidNumber` otherwise
[[nodiscard]] std::expected<std::uint64_t, CgroupError> parse_counter(std::string_view text);

/// An `io.stat` file: one line per block device with `rbytes=` and `wbytes=`.
///
/// @param text full contents of `io.stat`; empty when the cgroup has done no I/O
/// @return bytes read and written over all devices, or `InvalidNumber` when a counter is not an
///         unsigned integer or a sum overflows
[[nodiscard]] std::expected<CgroupIo, CgroupError> parse_io_stat(std::string_view text);

/// CPU use of a cgroup between two readings, where 1000 is one fully busy core.
///
/// @param previous `usage_usec` at the previous sample
/// @param current `usage_usec` at this sample
/// @param elapsed wall-clock time between both samples
/// @return the usage, or `std::nullopt` when no time elapsed, the counter went backwards (the
///         cgroup was recreated) or the result does not fit in 64 bits
[[nodiscard]] std::optional<Permille> cgroup_permille(
    std::uint64_t previous, std::uint64_t current, std::chrono::milliseconds elapsed) noexcept;

/// The unit name a cgroup directory stands for, with systemd's `\xNN` escapes decoded
/// (`app-brave\x2dbrowser.service` is `app-brave-browser.service`).
///
/// @param directory_name the directory name as the kernel lists it
/// @return the decoded name; a malformed escape is kept as it is
[[nodiscard]] std::string unescape_unit_name(std::string_view directory_name);

} // namespace borba::core
