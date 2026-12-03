/// @file
/// Who currently holds a PID: the check that keeps actions off a reused PID.

#pragma once

#include <expected>

#include "borba/core/process.hpp"
#include "borba/sources/error.hpp"

namespace borba::sources {

/// Why the identity behind a PID could not be read.
struct IdentityFailure {
    /// What happened.
    enum class Kind : std::uint8_t {
        Gone,       ///< no process has this PID any more
        Unreadable, ///< the stat file exists but cannot be read or understood
    };

    Kind kind;
    IoFailure failure; ///< the system call behind `Unreadable`

    [[nodiscard]] constexpr bool operator==(const IdentityFailure&) const noexcept = default;
};

/// Identity (PID plus start time) of whatever process currently holds `pid`.
///
/// @param pid the process identifier to look up
/// @return the identity, or `Gone` when `/proc/<pid>/stat` does not exist, `Unreadable` for any
///         other read or parse failure
[[nodiscard]] std::expected<core::ProcessId, IdentityFailure> current_identity(core::Pid pid);

} // namespace borba::sources
