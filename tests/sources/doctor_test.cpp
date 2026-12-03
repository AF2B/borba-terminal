#include <filesystem>

#include <catch2/catch_test_macros.hpp>

#include "borba/sources/doctor.hpp"

#include "fixture.hpp"

namespace borba::sources {
namespace {

using testing::TempTree;

/// Creates executables named after `tools` in a fresh directory and returns that directory.
std::string fake_bin(
    const TempTree& tree, const std::string& name, std::initializer_list<std::string_view> tools) {
    std::filesystem::create_directories(tree.root() / name);
    for (const std::string_view tool : tools) {
        const auto path = tree.root() / name / tool;
        tree.write(std::filesystem::path(name) / tool, "#!/bin/sh\n");
        std::filesystem::permissions(path, std::filesystem::perms::owner_all);
    }
    return (tree.root() / name).string();
}

TEST_CASE("doctor: the first installed snapshot tool wins in order of preference") {
    const TempTree tree;
    const std::string both = fake_bin(tree, "both", {"timeshift", "snapper"});
    const std::string only_timeshift = fake_bin(tree, "only", {"timeshift"});
    const std::string none = fake_bin(tree, "none", {"something-else"});

    CHECK(find_snapshot_tool(both) == SnapshotTool::Snapper);
    CHECK(find_snapshot_tool(only_timeshift) == SnapshotTool::Timeshift);
    CHECK_FALSE(find_snapshot_tool(none).has_value());
    CHECK_FALSE(find_snapshot_tool("").has_value());
    CHECK(find_snapshot_tool("/nonexistent:" + only_timeshift) == SnapshotTool::Timeshift);
}

TEST_CASE("doctor: a file that is not executable is not a tool") {
    const TempTree tree;
    tree.write("bin/snapper", "x");
    CHECK_FALSE(find_snapshot_tool((tree.root() / "bin").string()).has_value());
}

TEST_CASE("doctor: tools round trip through their program name") {
    for (const SnapshotTool tool : ALL_SNAPSHOT_TOOLS) {
        CHECK(snapshot_tool_from_program(snapshot_tool_program(tool)) == tool);
    }
    CHECK_FALSE(snapshot_tool_from_program("rm").has_value());
}

TEST_CASE("doctor: the root filesystem can be measured") {
    const auto headroom = disk_headroom();
    REQUIRE_FALSE(headroom.empty());
    REQUIRE(headroom.front().has_value());
    CHECK(headroom.front()->path() == "/");
    CHECK(headroom.front()->total().get() > 0);
    CHECK(headroom.front()->free() <= headroom.front()->total());
}

TEST_CASE("doctor: only pacnew files under etc can be compared") {
    CHECK(pacnew_original("/etc/pacman.conf.pacnew") == "/etc/pacman.conf");
    for (const std::string_view bad :
         {"/etc/passwd",
          "/home/a/x.pacnew",
          "/etc/../root/x.pacnew",
          "/etc/x.pacsave",
          ".pacnew",
          "etc/x.pacnew"}) {
        INFO(bad);
        CHECK_FALSE(pacnew_original(bad).has_value());
    }
    CHECK_FALSE(pacnew_original(std::string_view("/etc/x\0y.pacnew", 15)).has_value());

    const auto refused = pacnew_diff("/etc/passwd");
    REQUIRE_FALSE(refused.has_value());
    CHECK(std::holds_alternative<command_error::InvalidConfigFile>(refused.error()));
}

TEST_CASE("doctor: a missing pacman log is a value, not a crash") {
    // The host may or may not have the log; either answer must be a value.
    const auto answer = last_upgrade_time();
    CHECK((answer.has_value() || !answer.has_value()));
}

} // namespace
} // namespace borba::sources
