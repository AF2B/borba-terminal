#include <catch2/catch_test_macros.hpp>

#include "borba/core/identity.hpp"

namespace borba::core {
namespace {

TEST_CASE("identity: the first passwd entry wins and bad lines are counted") {
    const UserTable table = UserTable::parse(
        "# comment\n\nroot:x:0:0::/root:/bin/bash\nborba:x:1000:1000::/home/borba:/bin/bash\n"
        "alias:x:1000:1000::/home/x:/bin/sh\nbroken-line\n:x:5:5\nnouid:x:abc:1\n");
    CHECK(table.name_of(Uid(0)) == "root");
    CHECK(table.name_of(Uid(1'000)) == "borba");
    CHECK_FALSE(table.name_of(Uid(7)).has_value());
    CHECK(table.skipped() == 3);
}

TEST_CASE("identity: the cgroup unit handles v1 noise and the root") {
    CHECK(
        parse_cgroup_unit("12:cpu:/user.slice\n0::/system.slice/sddm.service\n") == "sddm.service");
    CHECK_FALSE(parse_cgroup_unit("12:cpu:/user.slice\n").has_value());
    CHECK_FALSE(parse_cgroup_unit("").has_value());
    CHECK(parse_cgroup_unit("0::/a/b/\n") == "b");
    CHECK(
        parse_cgroup_unit(
            "0::/user.slice/user-1000.slice/user@1000.service/app.slice/"
            "app-firefox-3310.scope\n") == "app-firefox-3310.scope");
    CHECK(parse_cgroup_unit("0::/init.scope\n") == "init.scope");
    CHECK_FALSE(parse_cgroup_unit("0::/\n").has_value());
}

TEST_CASE("identity: a process in a group its program made inside a unit belongs to the unit") {
    CHECK(
        parse_cgroup_unit(
            "0::/user.slice/user-1000.slice/user@1000.service/user.slice/"
            "libpod-0a1b2c3d.scope/container\n") == "libpod-0a1b2c3d.scope");
    CHECK(
        parse_cgroup_unit("0::/system.slice/docker-abc123.scope/init/payload\n") ==
        "docker-abc123.scope");
    CHECK(parse_cgroup_unit("0::/system.slice/foo.service/worker\n") == "foo.service");
}

TEST_CASE("identity: a name systemd gave to the last component is never replaced") {
    CHECK(
        parse_cgroup_unit("0::/user.slice/user-1000.slice/user@1000.service/app.slice\n") ==
        "app.slice");
    CHECK(parse_cgroup_unit("0::/system.slice/foo.service/bar.service\n") == "bar.service");
    CHECK(parse_cgroup_unit("0::/system.slice\n") == "system.slice");
}

TEST_CASE("identity: without a service or scope above, the last component stands") {
    CHECK(parse_cgroup_unit("0::/custom/group/leaf\n") == "leaf");
    CHECK(parse_cgroup_unit("0::/user.slice/leaf\n") == "leaf");
}

} // namespace
} // namespace borba::core
