#include <catch2/catch_test_macros.hpp>

#include "borba/app/convert.hpp"

namespace borba::app {
namespace {

TEST_CASE("convert: every update plan maps to the matching request") {
    CHECK(
        update_request_of(tui::update_plan::Repositories{}) ==
        sources::UpdateRequest{sources::update_request::Repositories{}});
    CHECK(
        update_request_of(tui::update_plan::AurPackages{"yay", {"a"}}) ==
        sources::UpdateRequest{sources::update_request::AurPackages{"yay", {"a"}}});
    CHECK(
        update_request_of(tui::update_plan::AurAll{"paru"}) ==
        sources::UpdateRequest{sources::update_request::AurAll{"paru"}});
    CHECK(
        update_request_of(tui::update_plan::Snapshot{"snapper"}) ==
        sources::UpdateRequest{sources::update_request::Snapshot{"snapper"}});
    CHECK(
        update_request_of(tui::update_plan::RepositoriesAfterSnapshot{"timeshift"}) ==
        sources::UpdateRequest{sources::update_request::RepositoriesAfterSnapshot{"timeshift"}});
    CHECK(
        update_request_of(tui::update_plan::MergeConfigs{}) ==
        sources::UpdateRequest{sources::update_request::MergeConfigs{}});
    CHECK(
        update_request_of(tui::update_plan::RestartUnits{{"a.service"}}) ==
        sources::UpdateRequest{sources::update_request::RestartUnits{{"a.service"}}});
}

TEST_CASE("convert: every container choice maps to the matching verb") {
    std::vector<std::string_view> verbs;
    for (const tui::ContainerChoice choice : tui::ALL_CONTAINER_CHOICES) {
        verbs.push_back(sources::container_action_verb(container_action_of(choice)));
    }
    CHECK(verbs == std::vector<std::string_view>{"restart", "stop", "start", "rm"});
}

TEST_CASE("convert: every service choice maps to the matching verb") {
    for (const tui::ServiceAction action : tui::ALL_SERVICE_ACTIONS) {
        CHECK(
            sources::unit_action_verb(unit_action_of(action)) == tui::service_action_name(action));
    }
}

TEST_CASE("convert: every dialog choice maps to the matching signal") {
    for (const tui::SignalChoice choice : tui::ALL_SIGNAL_CHOICES) {
        CHECK(sources::signal_name(signal_of(choice)) == tui::signal_choice_name(choice));
    }
}

TEST_CASE("convert: a pacman report converts without losing parts") {
    sources::PacmanReport report{
        .upgrades = std::vector<core::Upgrade>{},
        .upgrade_source = sources::UpgradeSource::Checkupdates,
        .snapshot_tool = sources::SnapshotTool::Snapper,
        .aur = {},
        .orphans = std::vector<std::string>{"orphan"},
        .kernel = sources::KernelStatus{"6.1.0", true},
        .pending_config = std::unexpected(sources::parse_error("/etc", "unreadable")),
        .cache_size = core::Bytes(1'024),
        .stale = {{{core::Pid(7), "daemon", "libc.so"}}, 2},
    };
    const tui::PacmanView view = pacman_view(report);
    CHECK(view.repo_source == tui::RepoSource::Checkupdates);
    CHECK(view.snapshot_tool == "snapper");
    CHECK(view.orphans.has_value());
    REQUIRE(view.kernel.has_value());
    CHECK(view.kernel->reboot_recommended);
    REQUIRE_FALSE(view.pending_config.has_value());
    CHECK(view.pending_config.error().contains("/etc"));
    CHECK(view.cache == core::Bytes(1'024));
    REQUIRE(view.stale.size() == 1);
    CHECK(view.stale.front().library == "libc.so");
    CHECK(view.stale_unreadable == 2);
}

} // namespace
} // namespace borba::app
