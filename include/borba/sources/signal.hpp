/// @file
/// Sending signals to processes through pidfds, without PID-reuse races.

#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <variant>

#include "borba/core/process.hpp"
#include "borba/sources/error.hpp"

namespace borba::sources {

/// The signals a task manager offers.
enum class Signal : std::uint8_t {
    Terminate, ///< `SIGTERM`: ask the process to finish cleanly
    Hangup,    ///< `SIGHUP`: ask the process to reload its configuration
    Kill,      ///< `SIGKILL`: end the process immediately, without cleanup
};

/// Name of a signal as `kill -l` prints it.
[[nodiscard]] std::string_view signal_name(Signal signal) noexcept;

/// Why a signal was not delivered.
namespace signal_error {

/// The process belongs to another user (`EPERM`).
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

/// Any other OS error.
struct Os {
    IoFailure failure;

    [[nodiscard]] bool operator==(const Os&) const noexcept = default;
};

} // namespace signal_error

/// Why a signal was not delivered.
using SignalError = std::variant<
    signal_error::NotPermitted,
    signal_error::NoSuchProcess,
    signal_error::InvalidPid,
    signal_error::Os>;

/// Human-readable reason for a signal error.
[[nodiscard]] std::string describe(const SignalError& error);

/// Sends `signal` to the process identified by `id`, and to no other.
///
/// A bare PID is not enough: between the moment a person picks a process and the moment the
/// signal leaves, the process may exit and the kernel may hand its PID to a stranger. This
/// function pins the process with a pidfd, then checks that the PID still has the start time in
/// `id`, and only then signals the pidfd.
///
/// @param id PID plus start time of the process to signal; zero PIDs are rejected so a process
///        group is never hit by accident
/// @param signal signal to deliver
/// @return nothing on success, or `InvalidPid`, `NotPermitted`, `NoSuchProcess` (the process
///         exited or its PID was reused) or `Os`
[[nodiscard]] std::expected<void, SignalError> send_signal(core::ProcessId id, Signal signal);

} // namespace borba::sources
