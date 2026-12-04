/// @file
/// Reader of the cgroup v2 tree: what each slice, service and scope uses as a whole.

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "borba/core/bytes.hpp"
#include "borba/sources/error.hpp"

#include "features/cgroups/cgroup.hpp"

namespace borba::sources {

/// Cumulative counters of one cgroup, read at one moment.
struct CgroupCounters {
    std::string path; ///< where it is under the root (`system.slice/docker.service`)
    core::CgroupKind kind = core::CgroupKind::Slice; ///< slice, service or scope
    std::string name;                                ///< unit name, with systemd escapes decoded
    std::uint8_t depth = 0;                          ///< how many shown slices contain it
    std::optional<std::uint64_t> cpu_usec;           ///< CPU time used since it was created
    std::optional<core::Bytes> memory;               ///< memory in use, page cache included
    std::optional<core::CgroupIo> io;       ///< bytes read from and written to block devices
    std::optional<std::uint64_t> processes; ///< processes and threads it holds

    [[nodiscard]] bool operator==(const CgroupCounters&) const noexcept = default;
};

/// Reads every slice and every innermost service or scope under `root`.
///
/// A service or scope that holds other units is not listed itself (its children are), so adding
/// up the listed units never counts a process twice. Slices are listed too, parents before
/// children, with the totals of everything inside them. A controller that is not enabled for a
/// cgroup, or a cgroup that disappears while it is read, leaves the matching counters empty.
///
/// @param root the cgroup v2 mount, `/sys/fs/cgroup`
/// @return the cgroups in tree order, or `Io` when `root` is not a cgroup v2 mount or cannot be
///         read
[[nodiscard]] Reading<std::vector<CgroupCounters>> read_cgroups(const std::filesystem::path& root);

} // namespace borba::sources
