#include "borba/core/startup.hpp"

#include <algorithm>
#include <limits>

#include "borba/core/text.hpp"

namespace borba::core {

namespace {

__extension__ using Wide = unsigned __int128;

constexpr Wide NANOS_PER_MICRO = 1'000;
constexpr Wide NANOS_PER_MILLI = 1'000'000;
constexpr Wide NANOS_PER_SECOND = 1'000'000'000;
constexpr Wide SECONDS_PER_MINUTE = 60;
constexpr Wide MINUTES_PER_HOUR = 60;
constexpr Wide HOURS_PER_DAY = 24;
constexpr Wide NANOS_PER_MINUTE = SECONDS_PER_MINUTE * NANOS_PER_SECOND;
constexpr Wide NANOS_PER_HOUR = MINUTES_PER_HOUR * NANOS_PER_MINUTE;
constexpr Wide NANOS_PER_DAY = HOURS_PER_DAY * NANOS_PER_HOUR;
constexpr Wide DECIMAL_BASE = 10;
constexpr std::size_t FRACTION_DIGITS_KEPT = 9;

std::optional<Wide> unit_nanos(std::string_view unit) noexcept {
    if (unit == "us") {
        return NANOS_PER_MICRO;
    }
    if (unit == "ms") {
        return NANOS_PER_MILLI;
    }
    if (unit == "s") {
        return NANOS_PER_SECOND;
    }
    if (unit == "min") {
        return NANOS_PER_MINUTE;
    }
    if (unit == "h") {
        return NANOS_PER_HOUR;
    }
    if (unit == "d") {
        return NANOS_PER_DAY;
    }
    return std::nullopt;
}

std::optional<Wide> parse_wide(std::string_view digits) noexcept {
    if (digits.empty()) {
        return std::nullopt;
    }
    Wide value = 0;
    for (const char digit : digits) {
        if (!is_ascii_digit(digit) || __builtin_mul_overflow(value, DECIMAL_BASE, &value) ||
            __builtin_add_overflow(value, static_cast<Wide>(digit - '0'), &value)) {
            return std::nullopt;
        }
    }
    return value;
}

std::optional<Wide> part_nanos(std::string_view part) noexcept {
    const std::size_t split = part.find_first_not_of("0123456789.");
    if (split == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view number = part.substr(0, split);
    const auto nanos_in_unit = unit_nanos(part.substr(split));
    if (!nanos_in_unit.has_value()) {
        return std::nullopt;
    }

    const auto [whole_text, fraction_text] =
        split_once(number, '.').value_or(SplitPair{number, {}});
    if (whole_text.empty() || (!fraction_text.empty() && !all_ascii_digits(fraction_text))) {
        return std::nullopt;
    }
    const std::string_view fraction = fraction_text.substr(0, FRACTION_DIGITS_KEPT);

    Wide scale = 1;
    for (std::size_t digit = 0; digit < fraction.size(); ++digit) {
        scale *= DECIMAL_BASE;
    }
    const auto whole = parse_wide(whole_text);
    const auto fraction_value = fraction.empty() ? std::optional<Wide>(0) : parse_wide(fraction);
    Wide scaled = 0;
    if (!whole.has_value() || !fraction_value.has_value() ||
        __builtin_mul_overflow(*whole, scale, &scaled) ||
        __builtin_add_overflow(scaled, *fraction_value, &scaled)) {
        return std::nullopt;
    }
    Wide nanos = 0;
    if (__builtin_mul_overflow(scaled, *nanos_in_unit, &nanos)) {
        return std::nullopt;
    }
    return nanos / scale;
}

std::optional<UnitStartup> parse_blame_line(std::string_view line) {
    const std::string_view trimmed = trim(line);
    const std::size_t split = trimmed.find_last_of(" \t");
    if (split == std::string_view::npos) {
        return std::nullopt;
    }
    const auto duration = parse_systemd_duration(trimmed.substr(0, split));
    if (!duration.has_value()) {
        return std::nullopt;
    }
    return UnitStartup(*duration, std::string(trim(trimmed.substr(split))));
}

} // namespace

StartupBlame parse_startup_blame(std::string_view text) {
    std::vector<UnitStartup> units;
    std::size_t skipped = 0;

    Lines lines(text);
    while (const auto line = lines.next()) {
        if (trim(*line).empty()) {
            continue;
        }
        if (auto startup = parse_blame_line(*line)) {
            units.push_back(std::move(*startup));
        } else {
            ++skipped;
        }
    }
    return {std::move(units), skipped};
}

std::optional<std::chrono::nanoseconds> parse_systemd_duration(std::string_view text) noexcept {
    Wide total = 0;
    std::size_t parts = 0;

    Tokens tokens(text);
    while (const auto part = tokens.next()) {
        const auto nanos = part_nanos(*part);
        if (!nanos.has_value() || __builtin_add_overflow(total, *nanos, &total)) {
            return std::nullopt;
        }
        ++parts;
    }
    constexpr auto LIMIT = static_cast<Wide>(std::numeric_limits<std::int64_t>::max());
    if (parts == 0 || total > LIMIT) {
        return std::nullopt;
    }
    return std::chrono::nanoseconds(static_cast<std::int64_t>(total));
}

} // namespace borba::core
