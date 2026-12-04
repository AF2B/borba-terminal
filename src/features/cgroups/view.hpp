/// @file
/// The Cgroups tab: which rows are shown and in what order.

#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "borba/tui/model.hpp"

namespace borba::tui {

/// What the Cgroups tab lists.
enum class CgroupView : std::uint8_t {
    Units,  ///< services and scopes, heaviest first
    Slices, ///< the slice hierarchy, parents before children
};

/// What the unit list is ordered by.
enum class CgroupSort : std::uint8_t {
    Cpu,    ///< CPU use, highest first
    Memory, ///< memory in use, highest first
    Io,     ///< bytes read plus written per second, highest first
    Name,   ///< unit name, alphabetical
};

/// The name of a view on screen.
///
/// @param view the view
[[nodiscard]] std::string_view cgroup_view_name(CgroupView view) noexcept;

/// The name of an ordering on screen.
///
/// @param sort the ordering
[[nodiscard]] std::string_view cgroup_sort_name(CgroupSort sort) noexcept;

/// The other view.
///
/// @param view the view now shown
[[nodiscard]] CgroupView other_view(CgroupView view) noexcept;

/// The ordering after `sort`, wrapping around.
///
/// @param sort the ordering now in use
[[nodiscard]] CgroupSort next_cgroup_sort(CgroupSort sort) noexcept;

/// The rows a view shows, in display order.
///
/// The units view is ordered by `sort`; the slices view keeps the tree order, because moving a
/// slice away from its children would hide what it contains.
///
/// @param model the sample the rows come from; valid for as long as the pointers are used
/// @param view which rows to list
/// @param sort how to order the units view
[[nodiscard]] std::vector<const CgroupRow*>
visible_cgroups(const Model& model, CgroupView view, CgroupSort sort);

} // namespace borba::tui
