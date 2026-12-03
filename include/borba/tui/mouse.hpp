/// @file
/// Mouse input and the map of what sits under each cell of the last drawn frame.
///
/// Drawing records where tabs, column titles and list rows were put; a click is then resolved
/// against that record, so the geometry lives in one place (the drawing code).

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <variant>
#include <vector>

#include "borba/tui/input.hpp"

namespace borba::tui {

/// A mouse action, independent of any terminal library.
namespace mouse_action {

/// Left button pressed at a cell.
struct Click {
    std::uint16_t column; ///< zero-based column of the cell
    std::uint16_t row;    ///< zero-based row of the cell

    [[nodiscard]] constexpr bool operator==(const Click&) const noexcept = default;
};

/// Wheel turned away from the person.
struct WheelUp {
    [[nodiscard]] constexpr bool operator==(const WheelUp&) const noexcept = default;
};

/// Wheel turned towards the person.
struct WheelDown {
    [[nodiscard]] constexpr bool operator==(const WheelDown&) const noexcept = default;
};

} // namespace mouse_action

/// A mouse action, independent of any terminal library.
using Mouse = std::variant<mouse_action::Click, mouse_action::WheelUp, mouse_action::WheelDown>;

/// A horizontal run of cells on one row that stands for a value.
///
/// @tparam Value what the run stands for
template <typename Value> struct Run {
    std::uint16_t start; ///< first column
    std::uint16_t end;   ///< one past the last column
    Value value;

    [[nodiscard]] bool operator==(const Run&) const noexcept = default;
};

/// The rows of a list as they were drawn.
struct ListRows {
    std::uint16_t top; ///< screen row of the first list row
    std::size_t first; ///< position, within the whole list, of the first row shown
    std::size_t shown; ///< number of rows shown

    [[nodiscard]] bool operator==(const ListRows&) const noexcept = default;
};

/// What was drawn where, in the last frame.
struct HitMap {
    std::uint16_t tab_row = 0;
    std::vector<Run<Tab>> tabs;
    std::uint16_t header_row = 0;
    std::vector<Run<SortKey>> sortable;
    std::optional<ListRows> list;

    /// The tab drawn at a cell.
    ///
    /// @param column zero-based column
    /// @param row zero-based row
    [[nodiscard]] std::optional<Tab> tab_at(std::uint16_t column, std::uint16_t row) const;

    /// The sort column whose title is drawn at a cell.
    ///
    /// @param column zero-based column
    /// @param row zero-based row
    [[nodiscard]] std::optional<SortKey> sort_at(std::uint16_t column, std::uint16_t row) const;

    /// The position, within the whole list, of the row drawn at screen row `row`.
    ///
    /// @param row zero-based screen row
    [[nodiscard]] std::optional<std::size_t> list_position_at(std::uint16_t row) const;

    [[nodiscard]] bool operator==(const HitMap&) const noexcept = default;
};

} // namespace borba::tui
