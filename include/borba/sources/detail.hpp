/// @file
/// Everything the kernel says about one process: files, sockets, limits and memory.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "borba/core/bytes.hpp"
#include "borba/core/proc_detail.hpp"
#include "borba/core/process.hpp"
#include "borba/core/sockets.hpp"
#include "borba/sources/error.hpp"

namespace borba::sources {

/// One open file descriptor.
///
/// What the descriptor points at often carries personal data (file names), so `redacted()` is
/// the only printable form and it leaves the target out.
class OpenDescriptor {
public:
    /// A descriptor from known values.
    ///
    /// @param fd descriptor number
    /// @param kind what it points at
    OpenDescriptor(std::uint32_t fd, core::FdKind kind)
        : fd_(fd)
        , kind_(std::move(kind)) {}

    /// Descriptor number.
    [[nodiscard]] std::uint32_t fd() const noexcept {
        return fd_;
    }

    /// What it points at.
    [[nodiscard]] const core::FdKind& kind() const noexcept {
        return kind_;
    }

    /// Text safe for logs: the number, with the target shown as `<redacted>`.
    [[nodiscard]] std::string redacted() const;

    [[nodiscard]] bool operator==(const OpenDescriptor&) const noexcept = default;

private:
    std::uint32_t fd_;
    core::FdKind kind_;
};

/// What the kernel says about one process; each part may be unreadable on its own.
///
/// Paths often carry personal data, so `redacted()` is the only printable form and it leaves the
/// executable, directory and descriptors out.
struct ProcessDetail {
    Reading<std::string> exe; ///< path of the executable; ends in ` (deleted)` when replaced
    Reading<std::string> cwd; ///< working directory
    Reading<std::vector<OpenDescriptor>> descriptors; ///< open descriptors, in descriptor order
    std::vector<core::SocketEntry> sockets;           ///< sockets among the descriptors
    Reading<std::vector<core::Limit>> limits;         ///< resource limits
    std::optional<core::Bytes> resident;              ///< resident memory now
    std::optional<core::Bytes> peak_resident;         ///< highest resident memory reached
    std::optional<core::Bytes> swapped;               ///< memory pushed out to swap

    /// Text safe for logs.
    [[nodiscard]] std::string redacted() const;
};

/// Reads what the kernel says about one process.
///
/// The identity (PID plus start time) is checked before and after reading, so the answer never
/// mixes two processes that held the same PID.
///
/// @param id the process to inspect
/// @return the detail, `ProcessGone` when the process exited or its PID was reused, `Io` when its
///         stat file cannot be read at all; parts that are merely unreadable (another user's
///         descriptors) are reported inside the `ProcessDetail`
[[nodiscard]] Reading<ProcessDetail> process_detail(core::ProcessId id);

/// Same as `process_detail`, over another procfs-shaped directory.
///
/// @param proc_root the procfs directory
/// @param id the process to inspect
[[nodiscard]] Reading<ProcessDetail>
process_detail_in(const std::string& proc_root, core::ProcessId id);

} // namespace borba::sources
