/// @file
/// Who owns a process and which systemd unit runs it.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "borba/core/strong.hpp"

namespace borba::core {

struct UidTag;

/// Numeric user identifier.
using Uid = Strong<UidTag, std::uint32_t>;

/// User names indexed by UID, read from `/etc/passwd`.
class UserTable {
public:
    /// Parses the contents of `/etc/passwd`.
    ///
    /// Blank lines and comments are ignored. A malformed line is counted in `skipped()`
    /// instead of being dropped silently. When two entries share a UID the first one wins,
    /// as in `getpwuid`.
    ///
    /// @param text full contents of `/etc/passwd`
    [[nodiscard]] static UserTable parse(std::string_view text);

    /// Name of the user that owns `uid`, if the table knows it.
    ///
    /// @param uid numeric user identifier
    /// @return the name, valid while this table lives, or `std::nullopt`
    [[nodiscard]] std::optional<std::string_view> name_of(Uid uid) const noexcept;

    /// Number of malformed lines that were not loaded.
    [[nodiscard]] std::size_t skipped() const noexcept {
        return skipped_;
    }

private:
    std::unordered_map<Uid, std::string> names_;
    std::size_t skipped_ = 0;
};

/// Name of the systemd unit (service or scope) that a process belongs to.
///
/// Reads the unified (v2) line of `/proc/[pid]/cgroup`: the unit is the last path component, or
/// the nearest service or scope above it when the last one is a group a program made inside a unit
/// (`libpod-<id>.scope/container` is `libpod-<id>.scope`).
///
/// @param text full contents of `/proc/[pid]/cgroup`
/// @return the unit, valid while `text` lives; `std::nullopt` when there is no v2 line or the
///         process sits at the cgroup root
[[nodiscard]] std::optional<std::string_view> parse_cgroup_unit(std::string_view text) noexcept;

} // namespace borba::core
