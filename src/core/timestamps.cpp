#include "borba/core/timestamps.hpp"

#include <array>
#include <cstddef>

#include "borba/core/checked.hpp"
#include "borba/core/clock.hpp"
#include "borba/core/text.hpp"

namespace borba::core {

namespace {

constexpr std::int64_t SECONDS_PER_MINUTE = 60;
constexpr std::int64_t SECONDS_PER_HOUR = 3'600;
constexpr std::int64_t LAST_OFFSET_MINUTE = 59;
constexpr std::size_t OFFSET_DIGITS = 4;
constexpr std::size_t OFFSET_HOURS_DIGITS = 2;
constexpr std::array<std::string_view, 12> MONTH_NAMES = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

struct ClockTime {
    std::uint64_t hour;
    std::uint64_t minute;
    std::uint64_t second;
};

bool equals_ignoring_case(std::string_view left, std::string_view right) {
    return to_lower_ascii(left) == to_lower_ascii(right);
}

std::optional<std::uint64_t> month_number(std::string_view name) {
    std::uint64_t number = 1;
    for (const std::string_view month : MONTH_NAMES) {
        if (equals_ignoring_case(month, name)) {
            return number;
        }
        ++number;
    }
    return std::nullopt;
}

std::optional<ClockTime> clock_time(std::string_view text) {
    const auto hour_and_rest = split_once(text, ':');
    if (!hour_and_rest.has_value()) {
        return std::nullopt;
    }
    const auto minute_and_rest =
        split_once(hour_and_rest->second, ':')
            .value_or(SplitPair{hour_and_rest->second, std::string_view{}});
    const bool has_seconds = split_once(hour_and_rest->second, ':').has_value();
    const auto hour = parse_number<std::uint64_t>(hour_and_rest->first);
    const auto minute = parse_number<std::uint64_t>(minute_and_rest.first);
    if (!hour.has_value() || !minute.has_value()) {
        return std::nullopt;
    }
    if (!has_seconds) {
        return ClockTime{*hour, *minute, 0};
    }
    // A fourth part (`h:m:s:x`) is not a time.
    if (minute_and_rest.second.contains(':')) {
        return std::nullopt;
    }
    const auto second = parse_number<std::uint64_t>(minute_and_rest.second);
    if (!second.has_value()) {
        return std::nullopt;
    }
    return ClockTime{*hour, *minute, *second};
}

/// `+0000`, `-0300`, `GMT` or `UTC`, in seconds east of UTC.
std::optional<std::int64_t> offset_seconds(std::string_view text) {
    if (equals_ignoring_case(text, "GMT") || equals_ignoring_case(text, "UTC") || text == "Z") {
        return 0;
    }
    if (text.empty() || (text.front() != '+' && text.front() != '-')) {
        return std::nullopt;
    }
    const std::int64_t sign = text.front() == '+' ? 1 : -1;
    const std::string_view digits = text.substr(1);
    if (digits.size() != OFFSET_DIGITS || !all_ascii_digits(digits)) {
        return std::nullopt;
    }
    const auto hours = parse_number<std::int64_t>(digits.substr(0, OFFSET_HOURS_DIGITS));
    const auto minutes = parse_number<std::int64_t>(digits.substr(OFFSET_HOURS_DIGITS));
    if (!hours.has_value() || !minutes.has_value() || *minutes > LAST_OFFSET_MINUTE) {
        return std::nullopt;
    }
    return sign * ((*hours * SECONDS_PER_HOUR) + (*minutes * SECONDS_PER_MINUTE));
}

/// Local time minus its offset east of UTC is UTC.
std::optional<std::uint64_t> apply_offset(std::uint64_t local, std::int64_t offset_east) {
    if (offset_east >= 0) {
        const auto behind = static_cast<std::uint64_t>(offset_east);
        return local >= behind ? std::optional<std::uint64_t>(local - behind) : std::nullopt;
    }
    return checked_add(local, static_cast<std::uint64_t>(-offset_east));
}

std::optional<std::uint64_t>
to_utc(const CivilDateTime& local, std::optional<std::int64_t> offset) {
    const auto seconds = unix_from_civil(local);
    if (!seconds.has_value() || !offset.has_value()) {
        return std::nullopt;
    }
    return apply_offset(*seconds, *offset);
}

} // namespace

std::optional<std::uint64_t> parse_rfc822(std::string_view text) noexcept {
    text = trim(text);
    if (const auto after_weekday = split_once(text, ',')) {
        text = trim(after_weekday->second);
    }

    Tokens parts(text);
    const auto day_token = parts.next();
    const auto month_token = parts.next();
    const auto year_token = parts.next();
    const auto time_token = parts.next();
    const auto offset_token = parts.next();
    if (!day_token.has_value() || !month_token.has_value() || !year_token.has_value() ||
        !time_token.has_value() || !offset_token.has_value()) {
        return std::nullopt;
    }

    const auto day = parse_number<std::uint64_t>(*day_token);
    const auto month = month_number(*month_token);
    const auto year = parse_number<std::uint64_t>(*year_token);
    const auto time = clock_time(*time_token);
    if (!day.has_value() || !month.has_value() || !year.has_value() || !time.has_value()) {
        return std::nullopt;
    }
    return to_utc(
        CivilDateTime{
            .year = *year,
            .month = *month,
            .day = *day,
            .hour = time->hour,
            .minute = time->minute,
            .second = time->second,
        },
        offset_seconds(*offset_token));
}

std::optional<std::uint64_t> parse_log_timestamp(std::string_view text) noexcept {
    const auto date_and_rest = split_once(trim(text), 'T');
    if (!date_and_rest.has_value()) {
        return std::nullopt;
    }
    const std::string_view rest = date_and_rest->second;
    const std::size_t split = rest.find_first_of("+-");
    if (split == std::string_view::npos) {
        return std::nullopt;
    }

    const auto year_and_rest = split_once(date_and_rest->first, '-');
    if (!year_and_rest.has_value()) {
        return std::nullopt;
    }
    const auto month_and_day = split_once(year_and_rest->second, '-');
    if (!month_and_day.has_value() || month_and_day->second.contains('-')) {
        return std::nullopt;
    }

    const auto year = parse_number<std::uint64_t>(year_and_rest->first);
    const auto month = parse_number<std::uint64_t>(month_and_day->first);
    const auto day = parse_number<std::uint64_t>(month_and_day->second);
    const auto time = clock_time(rest.substr(0, split));
    if (!year.has_value() || !month.has_value() || !day.has_value() || !time.has_value()) {
        return std::nullopt;
    }
    return to_utc(
        CivilDateTime{
            .year = *year,
            .month = *month,
            .day = *day,
            .hour = time->hour,
            .minute = time->minute,
            .second = time->second,
        },
        offset_seconds(rest.substr(split)));
}

} // namespace borba::core
