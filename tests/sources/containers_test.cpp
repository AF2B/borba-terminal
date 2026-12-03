#include <algorithm>

#include <catch2/catch_test_macros.hpp>

#include "borba/sources/containers.hpp"

namespace borba::sources {
namespace {

TEST_CASE("containers: every installed runtime answers with a list or an error") {
    for (const RuntimeListing& listing : list_containers()) {
        CHECK((listing.runtime() == "podman" || listing.runtime() == "docker"));
        if (listing.containers().has_value()) {
            CHECK(std::ranges::all_of(*listing.containers(), [](const core::ContainerInfo& item) {
                return !item.id.empty();
            }));
        }
    }
}

TEST_CASE("containers: verbs match the runtime sub-commands") {
    CHECK(container_action_verb(ContainerAction::Start) == "start");
    CHECK(container_action_verb(ContainerAction::Stop) == "stop");
    CHECK(container_action_verb(ContainerAction::Restart) == "restart");
    CHECK(container_action_verb(ContainerAction::Remove) == "rm");
}

TEST_CASE("containers: identifiers and names are validated before anything runs") {
    for (const std::string_view good : {"0a1b2c3d4e5f", "web", "my_app-1.2", "A9"}) {
        INFO(good);
        CHECK(is_valid_container(good));
    }
    for (const std::string_view bad : {"", "-f", "--all", "a b", "x;rm", "a/b", "$(id)"}) {
        INFO(bad);
        CHECK_FALSE(is_valid_container(bad));
    }
    CHECK_FALSE(is_valid_container(std::string(200, 'a')));
}

TEST_CASE("containers: bad input never reaches a runtime") {
    for (const ContainerAction action :
         {ContainerAction::Start, ContainerAction::Stop, ContainerAction::Remove}) {
        const auto result = control_container("docker", "--all", action);
        REQUIRE_FALSE(result.has_value());
        CHECK(std::holds_alternative<command_error::InvalidContainer>(result.error()));
    }
    const auto unknown = control_container("rm", "web", ContainerAction::Stop);
    REQUIRE_FALSE(unknown.has_value());
    CHECK(std::holds_alternative<command_error::UnknownRuntime>(unknown.error()));
    const auto logs = container_logs("podman", "-x", 10);
    REQUIRE_FALSE(logs.has_value());
    CHECK(std::holds_alternative<command_error::InvalidContainer>(logs.error()));
}

TEST_CASE("containers: logs of a missing container fail with the runtime message") {
    for (const RuntimeListing& listing : list_containers()) {
        const auto result = container_logs(listing.runtime(), "borba-no-such-container", 5);
        REQUIRE_FALSE(result.has_value());
        CHECK(std::holds_alternative<command_error::Failed>(result.error()));
    }
}

} // namespace
} // namespace borba::sources
