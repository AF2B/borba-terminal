#include "features/cgroups/view.hpp"

#include <algorithm>
#include <utility>

namespace borba::tui {

namespace {

std::uint64_t io_of(const CgroupRow& row) noexcept {
    return row.read.value_or(core::BytesPerSecond(0)).get() +
           row.written.value_or(core::BytesPerSecond(0)).get();
}

std::uint64_t weight_of(const CgroupRow& row, CgroupSort sort) noexcept {
    switch (sort) {
    case CgroupSort::Cpu:
        return row.cpu.value_or(core::Permille(0)).get();
    case CgroupSort::Memory:
        return row.memory.value_or(core::Bytes(0)).get();
    case CgroupSort::Io:
        return io_of(row);
    case CgroupSort::Name:
        return 0;
    }
    std::unreachable();
}

} // namespace

std::string_view cgroup_view_name(CgroupView view) noexcept {
    switch (view) {
    case CgroupView::Units:
        return "units";
    case CgroupView::Slices:
        return "slices";
    }
    std::unreachable();
}

std::string_view cgroup_sort_name(CgroupSort sort) noexcept {
    switch (sort) {
    case CgroupSort::Cpu:
        return "CPU";
    case CgroupSort::Memory:
        return "memory";
    case CgroupSort::Io:
        return "I/O";
    case CgroupSort::Name:
        return "name";
    }
    std::unreachable();
}

CgroupView other_view(CgroupView view) noexcept {
    switch (view) {
    case CgroupView::Units:
        return CgroupView::Slices;
    case CgroupView::Slices:
        return CgroupView::Units;
    }
    std::unreachable();
}

CgroupSort next_cgroup_sort(CgroupSort sort) noexcept {
    switch (sort) {
    case CgroupSort::Cpu:
        return CgroupSort::Memory;
    case CgroupSort::Memory:
        return CgroupSort::Io;
    case CgroupSort::Io:
        return CgroupSort::Name;
    case CgroupSort::Name:
        return CgroupSort::Cpu;
    }
    std::unreachable();
}

std::vector<const CgroupRow*>
visible_cgroups(const Model& model, CgroupView view, CgroupSort sort) {
    const bool want_slices = view == CgroupView::Slices;
    std::vector<const CgroupRow*> rows;
    rows.reserve(model.cgroups.size());
    for (const CgroupRow& row : model.cgroups) {
        if ((row.kind == core::CgroupKind::Slice) == want_slices) {
            rows.push_back(&row);
        }
    }
    if (want_slices) {
        return rows;
    }
    std::ranges::stable_sort(rows, [sort](const CgroupRow* left, const CgroupRow* right) {
        if (sort == CgroupSort::Name) {
            return left->name < right->name;
        }
        const std::uint64_t left_weight = weight_of(*left, sort);
        const std::uint64_t right_weight = weight_of(*right, sort);
        if (left_weight != right_weight) {
            return left_weight > right_weight;
        }
        return left->name < right->name;
    });
    return rows;
}

} // namespace borba::tui
