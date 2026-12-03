#include <filesystem>

#include <catch2/catch_test_macros.hpp>

#include "borba/sources/units.hpp"

namespace borba::sources {
namespace {

bool systemd_booted() {
    return std::filesystem::exists("/run/systemd/system");
}

TEST_CASE("units: real unit names are accepted") {
    CHECK(is_valid_unit_name("sshd.service"));
    CHECK(is_valid_unit_name("user@1000.service"));
    CHECK(is_valid_unit_name("systemd-fsck@dev-disk-by2duuid.service"));
}

TEST_CASE("units: option injection and junk are rejected") {
    CHECK_FALSE(is_valid_unit_name(""));
    CHECK_FALSE(is_valid_unit_name("--output=json"));
    CHECK_FALSE(is_valid_unit_name("a b"));
    CHECK_FALSE(is_valid_unit_name("x;rm"));
    CHECK_FALSE(is_valid_unit_name(std::string(300, 'a')));
}

TEST_CASE("units: an invalid name never reaches the command") {
    CHECK(
        unit_logs("-n 1", 10) ==
        std::unexpected(CommandError{command_error::InvalidUnitName{"-n 1"}}));
}

TEST_CASE("units: verbs match systemctl") {
    CHECK(unit_action_verb(UnitAction::Restart) == "restart");
    CHECK(unit_action_verb(UnitAction::Stop) == "stop");
    CHECK(unit_action_verb(UnitAction::Start) == "start");
}

TEST_CASE("units: an invalid name is refused before systemctl runs") {
    for (const UnitAction action : {UnitAction::Restart, UnitAction::Stop, UnitAction::Start}) {
        const auto result = control_unit("--now", action);
        REQUIRE_FALSE(result.has_value());
        CHECK(std::holds_alternative<command_error::InvalidUnitName>(result.error()));
    }
}

TEST_CASE("units: unprivileged control of a missing unit fails instead of hanging") {
    if (!systemd_booted()) {
        SUCCEED("not booted with systemd");
        return;
    }
    // Stopping a nonexistent unit fails for everyone, privileged or not.
    const auto result = control_unit("borba-no-such-unit.service", UnitAction::Stop);
    REQUIRE_FALSE(result.has_value());
    CHECK(std::holds_alternative<command_error::Failed>(result.error()));
}

TEST_CASE("units: lists the units of this machine") {
    if (!systemd_booted()) {
        SUCCEED("not booted with systemd");
        return;
    }
    const auto list = list_units();
    REQUIRE(list.has_value());
    CHECK_FALSE(list->units().empty());
}

} // namespace
} // namespace borba::sources
