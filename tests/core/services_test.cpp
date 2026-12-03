#include <array>

#include <catch2/catch_test_macros.hpp>

#include "borba/core/services.hpp"

namespace borba::core {
namespace {

TEST_CASE("services: units with long descriptions and bad lines") {
    const UnitList list = parse_systemctl_units(
        "audit-rules.service loaded inactive dead Load Audit Rules\n\n"
        "cups.service loaded failed failed CUPS Scheduler\n"
        "odd.service loaded weird dead Nope\nshort.service loaded\n"
        "nodesc.service loaded active running\n");
    REQUIRE(list.units().size() == 3);
    CHECK(list.skipped() == 2);
    CHECK(list.units().at(0).name() == "audit-rules.service");
    CHECK(list.units().at(0).sub() == "dead");
    CHECK(list.units().at(0).description() == "Load Audit Rules");
    CHECK(active_state_name(list.units().at(1).active()) == "failed");
    CHECK(list.units().at(2).description().empty());
}

TEST_CASE("services: upgrades reject a malformed line") {
    const auto ok = parse_upgrades("a 1 -> 2\nb 3 -> 4 [ignored]\n");
    REQUIRE(ok.has_value());
    CHECK(ok->size() == 2);
    CHECK(ok->at(0).from() == "1");
    const auto error = parse_upgrades("a 1 => 2\n");
    REQUIRE_FALSE(error.has_value());
    CHECK(error.error().line == "a 1 => 2");
    CHECK(parse_upgrades("")->empty());
    CHECK(
        parse_upgrades("linux 7.2.11.arch1-1 -> 7.2.12.arch1-1\n")->at(0).to() == "7.2.12.arch1-1");
}

TEST_CASE("services: a name list is trimmed and blanks are dropped") {
    CHECK(parse_name_list("lld\n \nopencv\n") == std::vector<std::string>{"lld", "opencv"});
}

TEST_CASE("services: package directories keep dashes in the name") {
    CHECK(package_name_from_dir("7zip-26.05-1") == "7zip");
    CHECK(package_name_from_dir("a-b-c-1.0-2") == "a-b-c");
    CHECK(package_name_from_dir("aardvark-dns-2.1.0-3") == "aardvark-dns");
    CHECK_FALSE(package_name_from_dir("noversion").has_value());
    CHECK_FALSE(package_name_from_dir("-1.0-2").has_value());
    CHECK_FALSE(package_name_from_dir("ALPM_DB_VERSION").has_value());
}

TEST_CASE("services: the files section stops at the next section") {
    const std::vector<std::string_view> expected = {"etc/bash.bashrc", "usr/bin/bash"};
    CHECK(
        package_files(
            "%FILES%\netc/\netc/bash.bashrc\nusr/bin/bash\n\n%BACKUP%\netc/bash.bashrc\thash\n") ==
        expected);
    CHECK(package_files("%NAME%\nbash\n").empty());
}

TEST_CASE("services: pending config and kernel checks") {
    const std::array<std::string_view, 2> both = {"7.2.11-arch1-1", "7.2.12-arch1-1"};
    CHECK(is_pending_config("pacman.conf.pacsave"));
    CHECK(is_pending_config("mirrorlist.pacnew"));
    CHECK_FALSE(is_pending_config("pacman.conf"));
    CHECK_FALSE(reboot_recommended("7.2.11-arch1-1\n", both));
    CHECK(reboot_recommended("7.2.11-arch1-1", std::span<const std::string_view>{}));
    const std::array<std::string_view, 1> newer = {"7.2.12-arch1-1"};
    CHECK(reboot_recommended("7.2.11-arch1-1", newer));
}

TEST_CASE("services: deleted libraries ignore data files and duplicates") {
    const std::vector<std::string_view> expected = {"/usr/lib/libssl.so.3"};
    CHECK(
        deleted_libraries(
            "a-b r-xp 0 fd:01 1   /usr/lib/libssl.so.3 (deleted)\n"
            "c-d r--p 0 fd:01 1   /usr/lib/libssl.so.3 (deleted)\n"
            "e-f rw-s 0 00:01 9   /memfd:x (deleted)\n"
            "g-h r-xp 0 fd:01 2   /usr/lib/ok.so\n"
            "i-j r-xp 0 00:00 0\n") == expected);
}

} // namespace
} // namespace borba::core
