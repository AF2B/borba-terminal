#include <catch2/catch_test_macros.hpp>

#include "features/cgroups/view.hpp"

namespace borba::tui {
namespace {

CgroupRow
row(std::string name,
    core::CgroupKind kind,
    std::uint64_t cpu,
    std::uint64_t memory,
    std::uint64_t io) {
    return CgroupRow{
        .kind = kind,
        .name = std::move(name),
        .depth = 0,
        .cpu = core::Permille(cpu),
        .memory = core::Bytes(memory),
        .read = core::BytesPerSecond(io),
        .written = core::BytesPerSecond(0),
        .processes = 1,
    };
}

Model machine() {
    Model model = Model::empty(4);
    model.cgroups = {
        row("system.slice", core::CgroupKind::Slice, 900, 900, 900),
        row("b.service", core::CgroupKind::Service, 100, 300, 5),
        row("a.service", core::CgroupKind::Service, 500, 100, 5),
        row("c.scope", core::CgroupKind::Scope, 500, 200, 50),
    };
    return model;
}

std::vector<std::string> names(const std::vector<const CgroupRow*>& rows) {
    std::vector<std::string> found;
    for (const CgroupRow* shown : rows) {
        found.push_back(shown->name);
    }
    return found;
}

TEST_CASE("cgroups: the units view lists services and scopes, heaviest CPU first") {
    const Model model = machine();
    CHECK(
        names(visible_cgroups(model, CgroupView::Units, CgroupSort::Cpu)) ==
        std::vector<std::string>{"a.service", "c.scope", "b.service"});
}

TEST_CASE("cgroups: memory, I/O and name orderings") {
    const Model model = machine();
    CHECK(
        names(visible_cgroups(model, CgroupView::Units, CgroupSort::Memory)) ==
        std::vector<std::string>{"b.service", "c.scope", "a.service"});
    CHECK(
        names(visible_cgroups(model, CgroupView::Units, CgroupSort::Io)) ==
        std::vector<std::string>{"c.scope", "a.service", "b.service"});
    CHECK(
        names(visible_cgroups(model, CgroupView::Units, CgroupSort::Name)) ==
        std::vector<std::string>{"a.service", "b.service", "c.scope"});
}

TEST_CASE("cgroups: the slices view keeps the tree order whatever the ordering") {
    Model model = machine();
    model.cgroups.push_back(row("a.slice", core::CgroupKind::Slice, 1, 1, 1));
    CHECK(
        names(visible_cgroups(model, CgroupView::Slices, CgroupSort::Memory)) ==
        std::vector<std::string>{"system.slice", "a.slice"});
}

TEST_CASE("cgroups: a row with no reading counts as zero when ordering") {
    Model model = machine();
    model.cgroups[2].cpu = std::nullopt;
    CHECK(names(visible_cgroups(model, CgroupView::Units, CgroupSort::Cpu)).back() == "a.service");
}

TEST_CASE("cgroups: the orderings and the views take turns") {
    CHECK(next_cgroup_sort(CgroupSort::Cpu) == CgroupSort::Memory);
    CHECK(next_cgroup_sort(CgroupSort::Memory) == CgroupSort::Io);
    CHECK(next_cgroup_sort(CgroupSort::Io) == CgroupSort::Name);
    CHECK(next_cgroup_sort(CgroupSort::Name) == CgroupSort::Cpu);
    CHECK(other_view(CgroupView::Units) == CgroupView::Slices);
    CHECK(other_view(CgroupView::Slices) == CgroupView::Units);
    CHECK(cgroup_view_name(CgroupView::Units) == "units");
    CHECK(cgroup_sort_name(CgroupSort::Io) == "I/O");
}

} // namespace
} // namespace borba::tui
