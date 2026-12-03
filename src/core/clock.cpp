#include "borba/core/clock.hpp"

#include <format>
#include <tuple>

#include "borba/core/checked.hpp"

namespace borba::core {

namespace {

constexpr std::uint64_t SECONDS_PER_MINUTE = 60;
constexpr std::uint64_t SECONDS_PER_HOUR = 3'600;
constexpr std::uint64_t SECONDS_PER_DAY = 86'400;
/// Days from 0000-03-01 to 1970-01-01 (the civil calendar of Howard Hinnant's algorithm).
constexpr std::uint64_t DAYS_TO_UNIX_EPOCH = 719'468;
constexpr std::uint64_t DAYS_PER_ERA = 146'097;
constexpr std::uint64_t YEARS_PER_ERA = 400;
constexpr std::uint64_t DAYS_PER_YEAR = 365;
constexpr std::uint64_t DAYS_PER_4_YEARS = 1'460;
constexpr std::uint64_t DAYS_PER_100_YEARS = 36'524;
constexpr std::uint64_t DAYS_PER_400_MINUS_ONE = 146'096;
constexpr std::uint64_t YEARS_PER_LEAP_CYCLE = 4;
constexpr std::uint64_t YEARS_PER_CENTURY = 100;
constexpr std::uint64_t MONTHS_PER_YEAR = 12;
constexpr std::uint64_t MONTH_STEP_NUMERATOR = 153;
constexpr std::uint64_t MONTH_STEP_OFFSET = 2;
constexpr std::uint64_t MONTH_STEP_DENOMINATOR = 5;
constexpr std::uint64_t MONTH_STEP_DAY_FACTOR = 5;
constexpr std::uint64_t FIRST_MONTH_OF_CIVIL_YEAR = 3;
constexpr std::uint64_t MONTHS_BEFORE_MARCH_SHIFT = 9;
constexpr std::uint64_t MARCH_SHIFT_LIMIT = 10;
constexpr std::uint64_t FEBRUARY = 2;
constexpr std::uint64_t LAST_HOUR = 23;
constexpr std::uint64_t LAST_MINUTE = 59;
constexpr std::uint64_t LAST_SECOND_WITH_LEAP = 60;

using Date = std::tuple<std::uint64_t, std::uint64_t, std::uint64_t>;

/// Year, month (1-12) and day (1-31) of a count of days since 1970-01-01.
Date civil_from_days(std::uint64_t days) noexcept {
    const std::uint64_t shifted = saturating_add(days, DAYS_TO_UNIX_EPOCH);
    const std::uint64_t era = shifted / DAYS_PER_ERA;
    const std::uint64_t day_of_era = shifted % DAYS_PER_ERA;
    const std::uint64_t year_of_era =
        saturating_sub(
            saturating_add(
                saturating_sub(day_of_era, day_of_era / DAYS_PER_4_YEARS),
                day_of_era / DAYS_PER_100_YEARS),
            day_of_era / DAYS_PER_400_MINUS_ONE) /
        DAYS_PER_YEAR;
    const std::uint64_t year = saturating_add(year_of_era, saturating_mul(era, YEARS_PER_ERA));
    const std::uint64_t day_of_year = saturating_sub(
        day_of_era,
        saturating_sub(
            saturating_add(
                saturating_mul(DAYS_PER_YEAR, year_of_era), year_of_era / YEARS_PER_LEAP_CYCLE),
            year_of_era / YEARS_PER_CENTURY));
    const std::uint64_t month_index =
        saturating_add(saturating_mul(day_of_year, MONTH_STEP_DAY_FACTOR), MONTH_STEP_OFFSET) /
        MONTH_STEP_NUMERATOR;
    const std::uint64_t day = saturating_add(
        saturating_sub(
            day_of_year,
            saturating_add(saturating_mul(month_index, MONTH_STEP_NUMERATOR), MONTH_STEP_OFFSET) /
                MONTH_STEP_DENOMINATOR),
        1);
    const std::uint64_t month = month_index < MARCH_SHIFT_LIMIT
                                    ? saturating_add(month_index, FIRST_MONTH_OF_CIVIL_YEAR)
                                    : saturating_sub(month_index, MONTHS_BEFORE_MARCH_SHIFT);
    // January and February belong to the next civil year in this March-based calendar.
    return {month <= FEBRUARY ? saturating_add(year, 1) : year, month, day};
}

/// Days since 1970-01-01 of a civil date; the inverse of `civil_from_days`.
std::optional<std::uint64_t> days_from_civil(const CivilDateTime& moment) noexcept {
    // The civil year of this algorithm starts in March, so January and February belong to the
    // previous one.
    const bool early = moment.month <= FEBRUARY;
    if (early && moment.year == 0) {
        return std::nullopt;
    }
    const std::uint64_t shifted_year = early ? moment.year - 1 : moment.year;
    const std::uint64_t era = shifted_year / YEARS_PER_ERA;
    const std::uint64_t year_of_era = shifted_year % YEARS_PER_ERA;
    const std::uint64_t month_index =
        early ? moment.month + MONTHS_BEFORE_MARCH_SHIFT : moment.month - FIRST_MONTH_OF_CIVIL_YEAR;
    if (moment.day == 0) {
        return std::nullopt;
    }
    const auto scaled = checked_mul(month_index, MONTH_STEP_NUMERATOR);
    if (!scaled.has_value()) {
        return std::nullopt;
    }
    const std::uint64_t day_of_year =
        ((*scaled + MONTH_STEP_OFFSET) / MONTH_STEP_DENOMINATOR) + (moment.day - 1);
    const std::uint64_t day_of_era = (year_of_era * DAYS_PER_YEAR) +
                                     (year_of_era / YEARS_PER_LEAP_CYCLE) -
                                     (year_of_era / YEARS_PER_CENTURY) + day_of_year;
    const auto era_days = checked_mul(era, DAYS_PER_ERA);
    if (!era_days.has_value()) {
        return std::nullopt;
    }
    const auto total = checked_add(*era_days, day_of_era);
    if (!total.has_value() || *total < DAYS_TO_UNIX_EPOCH) {
        return std::nullopt;
    }
    return *total - DAYS_TO_UNIX_EPOCH;
}

bool is_in_range(const CivilDateTime& moment) noexcept {
    return moment.month >= 1 && moment.month <= MONTHS_PER_YEAR && moment.hour <= LAST_HOUR &&
           moment.minute <= LAST_MINUTE && moment.second <= LAST_SECOND_WITH_LEAP;
}

} // namespace

UtcDateTime UtcDateTime::from_unix_seconds(std::uint64_t seconds) noexcept {
    const std::uint64_t days = seconds / SECONDS_PER_DAY;
    const std::uint64_t in_day = seconds % SECONDS_PER_DAY;
    const auto [year, month, day] = civil_from_days(days);
    return UtcDateTime(
        CivilDateTime{
            .year = year,
            .month = month,
            .day = day,
            .hour = in_day / SECONDS_PER_HOUR,
            .minute = (in_day % SECONDS_PER_HOUR) / SECONDS_PER_MINUTE,
            .second = in_day % SECONDS_PER_MINUTE,
        });
}

std::string UtcDateTime::file_stamp() const {
    return std::format(
        "{:04}{:02}{:02}-{:02}{:02}{:02}",
        fields_.year,
        fields_.month,
        fields_.day,
        fields_.hour,
        fields_.minute,
        fields_.second);
}

std::string UtcDateTime::to_string() const {
    return std::format(
        "{:04}-{:02}-{:02} {:02}:{:02}:{:02} UTC",
        fields_.year,
        fields_.month,
        fields_.day,
        fields_.hour,
        fields_.minute,
        fields_.second);
}

std::optional<std::uint64_t> unix_from_civil(const CivilDateTime& moment) noexcept {
    if (!is_in_range(moment)) {
        return std::nullopt;
    }
    const std::optional<std::uint64_t> days = days_from_civil(moment);
    if (!days.has_value()) {
        return std::nullopt;
    }
    // The reverse trip rejects days the month does not have (31 February).
    if (civil_from_days(*days) != Date{moment.year, moment.month, moment.day}) {
        return std::nullopt;
    }

    const auto day_seconds = checked_mul(*days, SECONDS_PER_DAY);
    if (!day_seconds.has_value()) {
        return std::nullopt;
    }
    return checked_add(
        *day_seconds,
        (moment.hour * SECONDS_PER_HOUR) + (moment.minute * SECONDS_PER_MINUTE) + moment.second);
}

} // namespace borba::core
