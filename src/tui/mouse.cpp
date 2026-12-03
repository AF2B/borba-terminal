#include "borba/tui/mouse.hpp"

namespace borba::tui {

namespace {

template <typename Value>
std::optional<Value> value_at(const std::vector<Run<Value>>& runs, std::uint16_t column) {
    for (const Run<Value>& run : runs) {
        if (column >= run.start && column < run.end) {
            return run.value;
        }
    }
    return std::nullopt;
}

} // namespace

std::optional<Tab> HitMap::tab_at(std::uint16_t column, std::uint16_t row) const {
    if (row != tab_row) {
        return std::nullopt;
    }
    return value_at(tabs, column);
}

std::optional<SortKey> HitMap::sort_at(std::uint16_t column, std::uint16_t row) const {
    if (row != header_row) {
        return std::nullopt;
    }
    return value_at(sortable, column);
}

std::optional<std::size_t> HitMap::list_position_at(std::uint16_t row) const {
    if (!list.has_value() || row < list->top) {
        return std::nullopt;
    }
    const std::size_t offset = row - list->top;
    if (offset >= list->shown) {
        return std::nullopt;
    }
    return list->first + offset;
}

} // namespace borba::tui
