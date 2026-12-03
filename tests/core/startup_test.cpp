#include <array>

#include <catch2/catch_test_macros.hpp>

#include "borba/core/startup.hpp"

namespace borba::core {
namespace {

using std::chrono::hours;
using std::chrono::microseconds;
using std::chrono::milliseconds;
using std::chrono::minutes;
using std::chrono::nanoseconds;
using std::chrono::seconds;

TEST_CASE("startup: durations in every unit systemd prints") {
    CHECK(parse_systemd_duration("12us") == microseconds(12));
    CHECK(parse_systemd_duration("345ms") == milliseconds(345));
    CHECK(parse_systemd_duration("2.345s") == milliseconds(2'345));
    CHECK(parse_systemd_duration("1min 2.5s") == milliseconds(62'500));
    CHECK(parse_systemd_duration("2h 5min") == minutes(125));
    CHECK(parse_systemd_duration("1d") == hours(24));
}

TEST_CASE("startup: malformed durations are refused") {
    const std::array<std::string_view, 10> broken = {
        "", "  ", "5", "s", "5parsecs", "1..2s", "-3s", "1,5s", "1.s5", ".5s"};
    for (const std::string_view text : broken) {
        INFO(text);
        CHECK_FALSE(parse_systemd_duration(text).has_value());
    }
    CHECK_FALSE(parse_systemd_duration("99999999999999999999d").has_value());
}

TEST_CASE("startup: a trailing dot or more digits than nanoseconds do not crash") {
    CHECK(parse_systemd_duration("1.s") == seconds(1));
    CHECK(parse_systemd_duration("1.1234567891234s") == nanoseconds(1'123'456'789));
}

TEST_CASE("startup: blame keeps its order and counts what it cannot read") {
    const StartupBlame blame = parse_startup_blame(
        "  5.2s NetworkManager-wait-online.service\n 1min 3s plymouth.service\n"
        "  45ms a.service\nnot a line\n\n");
    REQUIRE(blame.units().size() == 3);
    CHECK(blame.units().at(0).unit() == "NetworkManager-wait-online.service");
    CHECK(blame.units().at(1).unit() == "plymouth.service");
    CHECK(blame.units().at(2).unit() == "a.service");
    CHECK(blame.units().at(1).duration() == seconds(63));
    CHECK(blame.skipped() == 1);
}

} // namespace
} // namespace borba::core
