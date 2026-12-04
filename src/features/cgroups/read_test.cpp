#include <algorithm>

#include <catch2/catch_test_macros.hpp>

#include "features/cgroups/read.hpp"
#include "sources/fixture.hpp"

namespace borba::sources {
namespace {

using testing::TempTree;

void unit(
    const TempTree& tree,
    std::string_view path,
    std::uint64_t usage,
    std::uint64_t memory,
    std::uint64_t processes) {
    tree.write(std::string(path) + "/cpu.stat", "usage_usec " + std::to_string(usage) + "\n");
    tree.write(std::string(path) + "/memory.current", std::to_string(memory) + "\n");
    tree.write(std::string(path) + "/pids.current", std::to_string(processes) + "\n");
}

const CgroupCounters* find(const std::vector<CgroupCounters>& cgroups, std::string_view name) {
    const auto found = std::ranges::find(cgroups, name, &CgroupCounters::name);
    return found == cgroups.end() ? nullptr : &*found;
}

TEST_CASE("cgroups: a tree without cgroup v2 is an error that says what is missing") {
    const TempTree tree;
    const auto read = read_cgroups(tree.root());
    REQUIRE_FALSE(read.has_value());
    CHECK(describe(read.error()).contains("cgroup.controllers"));
}

TEST_CASE("cgroups: slices and the innermost units are listed in tree order") {
    const TempTree tree;
    tree.write("cgroup.controllers", "cpu memory io\n");
    unit(tree, "system.slice", 100, 1'000, 5);
    unit(tree, "system.slice/docker.service", 60, 600, 3);
    unit(tree, "system.slice/ssh.service", 40, 400, 2);
    tree.write("system.slice/ssh.service/io.stat", "8:0 rbytes=10 wbytes=20 rios=1\n");
    tree.directory("system.slice/boot.mount");

    const auto read = read_cgroups(tree.root());

    REQUIRE(read.has_value());
    REQUIRE(read->size() == 3);
    CHECK((*read)[0].name == "system.slice");
    CHECK((*read)[0].kind == core::CgroupKind::Slice);
    CHECK((*read)[0].depth == 0);
    CHECK((*read)[1].name == "docker.service");
    CHECK((*read)[1].depth == 1);
    CHECK((*read)[1].path == "system.slice/docker.service");
    CHECK((*read)[2].name == "ssh.service");
    CHECK((*read)[2].cpu_usec == 40);
    CHECK((*read)[2].memory == core::Bytes(400));
    CHECK((*read)[2].processes == 2);
    CHECK((*read)[2].io == core::CgroupIo{core::Bytes(10), core::Bytes(20)});
}

TEST_CASE("cgroups: a unit that holds other units is not listed itself, so nothing counts twice") {
    const TempTree tree;
    tree.write("cgroup.controllers", "cpu\n");
    unit(tree, "user.slice", 100, 1'000, 5);
    unit(tree, "user.slice/user@1000.service", 90, 900, 4);
    unit(tree, "user.slice/user@1000.service/app.slice", 80, 800, 3);
    unit(tree, "user.slice/user@1000.service/app.slice/app-chrome.scope", 70, 700, 2);

    const auto read = read_cgroups(tree.root());

    REQUIRE(read.has_value());
    CHECK(find(*read, "user@1000.service") == nullptr);
    const CgroupCounters* chrome = find(*read, "app-chrome.scope");
    REQUIRE(chrome != nullptr);
    CHECK(chrome->kind == core::CgroupKind::Scope);
    const CgroupCounters* app = find(*read, "app.slice");
    REQUIRE(app != nullptr);
    CHECK(app->depth == 1);
    CHECK(chrome->depth == 2);
}

TEST_CASE("cgroups: a controller that is not enabled leaves its counters empty") {
    const TempTree tree;
    tree.write("cgroup.controllers", "cpu\n");
    tree.write("a.slice/cpu.stat", "usage_usec 7\n");

    const auto read = read_cgroups(tree.root());

    REQUIRE(read.has_value());
    REQUIRE(read->size() == 1);
    CHECK((*read)[0].cpu_usec == 7);
    CHECK_FALSE((*read)[0].memory.has_value());
    CHECK_FALSE((*read)[0].io.has_value());
    CHECK_FALSE((*read)[0].processes.has_value());
}

TEST_CASE("cgroups: the real machine reads when cgroup v2 is mounted") {
    const auto read = read_cgroups("/sys/fs/cgroup");
    if (!read.has_value()) {
        SUCCEED("cgroup v2 is not mounted here");
        return;
    }
    // A container may expose a cgroup tree with no slice in it, so only the shape is checked.
    CHECK(std::ranges::all_of(*read, [](const CgroupCounters& cgroup) {
        return !cgroup.name.empty() && !cgroup.path.empty();
    }));
}

} // namespace
} // namespace borba::sources
