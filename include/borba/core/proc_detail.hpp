/// @file
/// What a process holds open and how it is limited: parsers for `/proc/[pid]/fd` link targets,
/// `/proc/[pid]/limits` and `/proc/[pid]/status`.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "borba/core/bytes.hpp"

namespace borba::core {

/// What a file descriptor points at.
namespace fd_kind {

/// A socket, with its inode.
struct Socket {
    std::uint64_t inode;

    [[nodiscard]] bool operator==(const Socket&) const noexcept = default;
};

/// One end of a pipe.
struct Pipe {
    [[nodiscard]] bool operator==(const Pipe&) const noexcept = default;
};

/// A kernel object without a path (`eventpoll`, `signalfd`, ...), with its type.
struct Anonymous {
    std::string kind;

    [[nodiscard]] bool operator==(const Anonymous&) const noexcept = default;
};

/// A file, directory or device, with its path.
struct Path {
    std::string path;

    [[nodiscard]] bool operator==(const Path&) const noexcept = default;
};

/// Anything else (for example `net:[4026531840]`).
struct Other {
    std::string target;

    [[nodiscard]] bool operator==(const Other&) const noexcept = default;
};

} // namespace fd_kind

/// What a file descriptor points at.
using FdKind =
    std::variant<fd_kind::Socket, fd_kind::Pipe, fd_kind::Anonymous, fd_kind::Path, fd_kind::Other>;

/// Classifies the target of a `/proc/[pid]/fd/N` link.
///
/// @param target what `readlink` returned
[[nodiscard]] FdKind classify_fd_target(std::string_view target);

/// One resource limit of a process.
struct Limit {
    std::string name; ///< for example `Max open files`
    std::string soft; ///< soft limit, or `unlimited`
    std::string hard; ///< hard limit, or `unlimited`
    std::string unit; ///< unit, empty when the limit is a plain count

    [[nodiscard]] bool operator==(const Limit&) const noexcept = default;
};

/// Parses `/proc/[pid]/limits`; the header and malformed lines are left out.
///
/// @param text full contents of the file
[[nodiscard]] std::vector<Limit> parse_limits(std::string_view text);

/// A size field of `/proc/[pid]/status` such as `VmRSS:   1234 kB`.
///
/// @param text full contents of the file
/// @param key field name without the colon, for example `VmRSS`
/// @return the size, or `std::nullopt` when the field is absent or not a number of kibibytes
[[nodiscard]] std::optional<Bytes>
status_size(std::string_view text, std::string_view key) noexcept;

} // namespace borba::core
