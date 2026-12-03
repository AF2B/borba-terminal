#include <catch2/catch_test_macros.hpp>

#include "borba/sources/owners.hpp"

#include "fixture.hpp"

namespace borba::sources {
namespace {

using testing::TempTree;

TEST_CASE("owners: executables are indexed and documentation is ignored") {
    const TempTree tree;
    tree.write(
        "bash-5.3.20-1/files",
        "%FILES%\nusr/\nusr/bin/\nusr/bin/bash\nusr/share/doc/bash/README\n");
    tree.directory("half-installed-1-1");
    tree.directory("ALPM_DB_VERSION");

    const auto owners = FileOwners::load(tree.root().string());

    REQUIRE(owners.has_value());
    CHECK(owners->package_of("/usr/bin/bash") == "bash");
    CHECK_FALSE(owners->package_of("/usr/share/doc/bash/README").has_value());
    CHECK_FALSE(owners->package_of("usr/bin/bash").has_value());
    CHECK(owners->size() == 1);
}

TEST_CASE("owners: a missing database is an empty index") {
    const auto owners = FileOwners::load("/nonexistent/borba/db");
    REQUIRE(owners.has_value());
    CHECK(owners->empty());
}

TEST_CASE("owners: the real database resolves the shell") {
    const auto owners = FileOwners::load(std::string(PACMAN_LOCAL_DB));
    REQUIRE(owners.has_value());
    if (owners->empty()) {
        SUCCEED("not an Arch machine");
        return;
    }
    CHECK(owners->package_of("/usr/bin/bash") == "bash");
}

} // namespace
} // namespace borba::sources
