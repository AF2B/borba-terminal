#include <array>

#include <catch2/catch_test_macros.hpp>

#include "borba/core/containers.hpp"

namespace borba::core {
namespace {

TEST_CASE("containers: scopes of the known runtimes yield their ids") {
    CHECK(container_id_of_unit("libpod-abc123.scope") == "abc123");
    CHECK(container_id_of_unit("docker-abc123.scope") == "abc123");
    CHECK(container_id_of_unit("cri-containerd-abc123.scope") == "abc123");
    CHECK(container_id_of_unit("crio-abc123.scope") == "abc123");
}

TEST_CASE("containers: other units are not containers") {
    const std::array<std::string_view, 5> others = {
        "sshd.service", "libpod-abc123.service", "libpod-.scope", "app-x.scope", ""};
    for (const std::string_view unit : others) {
        INFO(unit);
        CHECK_FALSE(container_id_of_unit(unit).has_value());
    }
}

TEST_CASE("containers: short ids match by prefix and empty ones match nothing") {
    CHECK(same_container("0a1b2c3d4e5f6789", "0a1b2c3d4e5f"));
    CHECK_FALSE(same_container("0a1b2c3d4e5f6789", "ffffffffffff"));
    CHECK_FALSE(same_container("0a1b2c3d4e5f6789", ""));
}

TEST_CASE("containers: listings parse and malformed rows are left out") {
    const std::vector<ContainerInfo> rows = parse_container_list(
        "0a1b2c3d4e5f\tweb\tdocker.io/library/nginx:latest\tUp 3 hours\trunning\n"
        "broken line\n\tno-id\timg\tUp\trunning\n"
        "abc\tdb\tpostgres\tUp 1 hour\trunning\textra\n"
        "9e8d7c6b5a49\told\talpine\tExited (0) 2 days ago\texited\n");
    REQUIRE(rows.size() == 2);
    CHECK(rows.at(0).name == "web");
    CHECK(rows.at(0).status == "Up 3 hours");
    CHECK(rows.at(0).is_running());
    CHECK(rows.at(1).state == "exited");
    CHECK_FALSE(rows.at(1).is_running());
}

} // namespace
} // namespace borba::core
