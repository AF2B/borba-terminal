#include <algorithm>

#include <catch2/catch_test_macros.hpp>

#include "borba/sources/pacman.hpp"

#include "fixture.hpp"

namespace borba::sources {
namespace {

using testing::TempTree;

TEST_CASE("pacman: the kernel status compares the release with the module directories") {
    const TempTree tree;
    tree.directory("modules/7.2.12-arch1-1");
    tree.write("osrelease", "7.2.11-arch1-1\n");
    const std::string release = (tree.root() / "osrelease").string();
    const std::string modules = (tree.root() / "modules").string();

    const auto stale = kernel_status(release, modules);
    REQUIRE(stale.has_value());
    CHECK(*stale == KernelStatus{"7.2.11-arch1-1", true});

    tree.directory("modules/7.2.11-arch1-1");
    const auto current = kernel_status(release, modules);
    REQUIRE(current.has_value());
    CHECK(*current == KernelStatus{"7.2.11-arch1-1", false});
}

TEST_CASE("pacman: pending config is found in nested directories") {
    const TempTree tree;
    tree.write("pacman.d/mirrorlist.pacnew", "x");
    tree.write("pacman.d/mirrorlist", "x");
    tree.write("fstab.pacsave", "x");

    const auto found = scan_pending_config(tree.root().string());

    REQUIRE(found.has_value());
    CHECK(found->files.size() == 2);
    CHECK(found->unreadable_directories == 0);
    CHECK(std::ranges::is_sorted(found->files));
    CHECK_FALSE(scan_pending_config((tree.root() / "absent").string()).has_value());
}

TEST_CASE("pacman: the cache size sums files and tolerates a missing cache") {
    const TempTree tree;
    tree.write("a.pkg.tar.zst", std::string(100, 'x'));
    tree.write("b.pkg.tar.zst", std::string(28, 'x'));
    tree.directory("sub");

    CHECK(cache_size(tree.root().string()) == core::Bytes(128));
    CHECK(cache_size((tree.root() / "absent").string()) == core::Bytes(0));
}

TEST_CASE("pacman: the stale scan reports findings and unreadable processes") {
    const TempTree tree;
    tree.write("7/maps", "a-b r-xp 0 fd:01 1   /usr/lib/libssl.so.3 (deleted)\n");
    const std::vector<ProcessName> processes = {
        {core::Pid(7), "nginx"},
        {core::Pid(8), "gone"},
    };

    const StaleScan scan = scan_stale(tree.root().string(), processes);

    REQUIRE(scan.findings.size() == 1);
    CHECK(scan.findings.at(0) == StaleProcess{core::Pid(7), "nginx", "/usr/lib/libssl.so.3"});
    CHECK(scan.unreadable == 1);
}

TEST_CASE("pacman: the real report reads pacman without failing") {
    const PacmanReport report = collect_pacman_report({});
    for (const AurUpgrades& helper : report.aur) {
        CHECK((helper.helper == "yay" || helper.helper == "paru"));
    }
    // Kernel and upgrades depend on the host (containers have no modules or sync database).
    CHECK(report.cache_size.has_value());
    CHECK(report.stale.unreadable == 0);
}

} // namespace
} // namespace borba::sources
