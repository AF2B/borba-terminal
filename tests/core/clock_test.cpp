#include <array>
#include <format>
#include <tuple>

#include <catch2/catch_test_macros.hpp>

#include "borba/core/clock.hpp"

namespace borba::core {
namespace {

constexpr std::uint64_t SECONDS_PER_DAY = 86'400;
constexpr std::uint64_t START_OF_2024 = 1'704'067'200;
constexpr std::uint64_t DAYS_IN_LEAP_YEAR = 366;
constexpr std::uint64_t DAYS_2023_TO_2026 = 1'461;
constexpr std::uint64_t FIRST_YEAR_OF_ROUND_TRIP = 2'023;
constexpr std::uint64_t LAST_YEAR_OF_ROUND_TRIP = 2'026;
constexpr std::uint64_t MONTHS = 12;
constexpr std::uint64_t MAX_DAYS_IN_MONTH = 31;

TEST_CASE("clock: known instants match the calendar") {
    const std::array<std::pair<std::uint64_t, const char*>, 7> cases = {{
        {0, "19700101-000000"},
        {951'782'400, "20000229-000000"},
        {1'000'000'000, "20010909-014640"},
        {1'709'208'000, "20240229-120000"},
        {1'735'689'599, "20241231-235959"},
        {1'795'295'224, "20261121-210704"},
        {4'102'444'800, "21000101-000000"},
    }};
    for (const auto& [seconds, stamp] : cases) {
        CHECK(UtcDateTime::from_unix_seconds(seconds).file_stamp() == stamp);
    }
}

TEST_CASE("clock: civil dates convert back to unix seconds") {
    const auto unix_of = [](std::uint64_t year,
                            std::uint64_t month,
                            std::uint64_t day,
                            std::uint64_t hour,
                            std::uint64_t minute,
                            std::uint64_t second) {
        return unix_from_civil({year, month, day, hour, minute, second});
    };
    CHECK(unix_of(1970, 1, 1, 0, 0, 0) == 0U);
    CHECK(unix_of(2000, 2, 29, 0, 0, 0) == 951'782'400U);
    CHECK(unix_of(2001, 9, 9, 1, 46, 40) == 1'000'000'000U);
    CHECK(unix_of(2024, 2, 29, 12, 0, 0) == 1'709'208'000U);
    CHECK(unix_of(2024, 12, 31, 23, 59, 59) == 1'735'689'599U);
    CHECK(unix_of(2026, 11, 21, 21, 7, 4) == 1'795'295'224U);
}

TEST_CASE("clock: impossible dates are refused") {
    const std::array<CivilDateTime, 8> impossible = {{
        {2026, 2, 29, 0, 0, 0},
        {2026, 4, 31, 0, 0, 0},
        {2026, 13, 1, 0, 0, 0},
        {2026, 0, 1, 0, 0, 0},
        {2026, 1, 0, 0, 0, 0},
        {2026, 1, 1, 24, 0, 0},
        {1969, 12, 31, 0, 0, 0},
        {2026, 1, 1, 0, 60, 0},
    }};
    for (const CivilDateTime& moment : impossible) {
        INFO(std::format("{}-{}-{}", moment.year, moment.month, moment.day));
        CHECK_FALSE(unix_from_civil(moment).has_value());
    }
}

TEST_CASE("clock: the round trip holds for every day of a few years") {
    std::uint64_t days = 0;
    for (std::uint64_t year = FIRST_YEAR_OF_ROUND_TRIP; year <= LAST_YEAR_OF_ROUND_TRIP; ++year) {
        for (std::uint64_t month = 1; month <= MONTHS; ++month) {
            for (std::uint64_t day = 1; day <= MAX_DAYS_IN_MONTH; ++day) {
                const auto seconds = unix_from_civil({year, month, day, 0, 0, 0});
                if (!seconds.has_value()) {
                    continue;
                }
                CHECK(
                    UtcDateTime::from_unix_seconds(*seconds).file_stamp() ==
                    std::format("{:04}{:02}{:02}-000000", year, month, day));
                ++days;
            }
        }
    }
    CHECK(days == DAYS_2023_TO_2026);
}

TEST_CASE("clock: display is readable and zero padded") {
    CHECK(UtcDateTime::from_unix_seconds(1'000'000'000).to_string() == "2001-09-09 01:46:40 UTC");
}

TEST_CASE("clock: every day of a leap year is valid") {
    bool seen_29_feb = false;
    for (std::uint64_t offset = 0; offset < DAYS_IN_LEAP_YEAR; ++offset) {
        const UtcDateTime instant =
            UtcDateTime::from_unix_seconds(START_OF_2024 + offset * SECONDS_PER_DAY);
        const CivilDateTime& moment = instant.fields();
        CHECK(moment.year == 2'024);
        CHECK((moment.month >= 1 && moment.month <= MONTHS));
        CHECK((moment.day >= 1 && moment.day <= MAX_DAYS_IN_MONTH));
        seen_29_feb = seen_29_feb || (moment.month == 2 && moment.day == 29);
    }
    CHECK(seen_29_feb);
    CHECK(
        UtcDateTime::from_unix_seconds(START_OF_2024 + DAYS_IN_LEAP_YEAR * SECONDS_PER_DAY)
            .file_stamp() == "20250101-000000");
}

TEST_CASE("clock: the largest timestamp does not crash") {
    CHECK_FALSE(UtcDateTime::from_unix_seconds(UINT64_MAX).file_stamp().empty());
}

} // namespace
} // namespace borba::core
