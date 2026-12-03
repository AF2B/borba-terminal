#include "borba/core/memory.hpp"

#include <limits>
#include <utility>

#include "borba/core/checked.hpp"
#include "borba/core/text.hpp"

namespace borba::core {

namespace {

constexpr std::string_view TOTAL_KEY = "MemTotal";
constexpr std::string_view AVAILABLE_KEY = "MemAvailable";
constexpr std::string_view SWAP_TOTAL_KEY = "SwapTotal";
constexpr std::string_view SWAP_FREE_KEY = "SwapFree";
constexpr std::int32_t MILLIDEGREES_PER_DEGREE = 1'000;
constexpr std::int32_t HALF_DEGREE = 500;
constexpr std::string_view SOME_LABEL = "some";
constexpr std::string_view FULL_LABEL = "full";
constexpr std::string_view AVG10_KEY = "avg10";
constexpr std::string_view AVG60_KEY = "avg60";
constexpr std::string_view AVG300_KEY = "avg300";

MemInfoError missing(MemField field) {
    return {MemInfoError::Kind::Missing, field};
}

MemInfoError invalid(MemField field) {
    return {MemInfoError::Kind::Invalid, field};
}

std::expected<Bytes, MemInfoError> parse_kib(std::string_view rest, MemField field) {
    Tokens tokens(rest);
    const auto token = tokens.next();
    const auto kib =
        token.and_then([](std::string_view text) { return parse_number<std::uint64_t>(text); });
    const auto bytes = kib.and_then(Bytes::from_kib);
    if (!bytes.has_value()) {
        return std::unexpected(invalid(field));
    }
    return *bytes;
}

std::optional<PressureLine> parse_pressure_line(std::string_view rest) {
    std::optional<Hundredths> avg10;
    std::optional<Hundredths> avg60;
    std::optional<Hundredths> avg300;

    Tokens tokens(rest);
    while (const auto token = tokens.next()) {
        const auto pair = split_once(*token, '=');
        if (!pair.has_value()) {
            continue;
        }
        if (pair->first == AVG10_KEY) {
            avg10 = parse_hundredths(pair->second);
        } else if (pair->first == AVG60_KEY) {
            avg60 = parse_hundredths(pair->second);
        } else if (pair->first == AVG300_KEY) {
            avg300 = parse_hundredths(pair->second);
        }
    }

    if (!avg10.has_value() || !avg60.has_value() || !avg300.has_value()) {
        return std::nullopt;
    }
    return PressureLine(*avg10, *avg60, *avg300);
}

} // namespace

std::string_view field_name(MemField field) noexcept {
    switch (field) {
    case MemField::Total:
        return TOTAL_KEY;
    case MemField::Available:
        return AVAILABLE_KEY;
    case MemField::SwapTotal:
        return SWAP_TOTAL_KEY;
    case MemField::SwapFree:
        return SWAP_FREE_KEY;
    }
    std::unreachable();
}

std::string describe(const MemInfoError& error) {
    const std::string name(field_name(error.field));
    switch (error.kind) {
    case MemInfoError::Kind::Missing:
        return "/proc/meminfo is missing " + name;
    case MemInfoError::Kind::Invalid:
        return "/proc/meminfo has an invalid " + name;
    }
    std::unreachable();
}

std::expected<MemInfo, MemInfoError> parse_meminfo(std::string_view text) noexcept {
    std::optional<Bytes> total;
    std::optional<Bytes> available;
    std::optional<Bytes> swap_total;
    std::optional<Bytes> swap_free;

    Lines lines(text);
    while (const auto line = lines.next()) {
        const auto pair = split_once(*line, ':');
        if (!pair.has_value()) {
            continue;
        }
        std::optional<Bytes>* slot = nullptr;
        MemField field = MemField::Total;
        if (pair->first == TOTAL_KEY) {
            slot = &total;
            field = MemField::Total;
        } else if (pair->first == AVAILABLE_KEY) {
            slot = &available;
            field = MemField::Available;
        } else if (pair->first == SWAP_TOTAL_KEY) {
            slot = &swap_total;
            field = MemField::SwapTotal;
        } else if (pair->first == SWAP_FREE_KEY) {
            slot = &swap_free;
            field = MemField::SwapFree;
        } else {
            continue;
        }
        const auto amount = parse_kib(pair->second, field);
        if (!amount.has_value()) {
            return std::unexpected(amount.error());
        }
        *slot = *amount;
    }

    if (!total.has_value()) {
        return std::unexpected(missing(MemField::Total));
    }
    if (!available.has_value()) {
        return std::unexpected(missing(MemField::Available));
    }
    if (!swap_total.has_value()) {
        return std::unexpected(missing(MemField::SwapTotal));
    }
    if (!swap_free.has_value()) {
        return std::unexpected(missing(MemField::SwapFree));
    }
    return MemInfo(*total, *available, *swap_total, *swap_free);
}

std::string_view describe(ProcTextError error) noexcept {
    switch (error) {
    case ProcTextError::Malformed:
        return "procfs file is malformed";
    }
    std::unreachable();
}

std::expected<LoadAvg, ProcTextError> parse_loadavg(std::string_view text) noexcept {
    Tokens tokens(text);
    const auto one = tokens.next().and_then(parse_hundredths);
    const auto five = tokens.next().and_then(parse_hundredths);
    const auto fifteen = tokens.next().and_then(parse_hundredths);
    if (!one.has_value() || !five.has_value() || !fifteen.has_value()) {
        return std::unexpected(ProcTextError::Malformed);
    }
    return LoadAvg(*one, *five, *fifteen);
}

std::expected<std::chrono::seconds, ProcTextError> parse_uptime(std::string_view text) noexcept {
    Tokens tokens(text);
    const auto token = tokens.next();
    if (!token.has_value()) {
        return std::unexpected(ProcTextError::Malformed);
    }
    const std::string_view whole = split_once(*token, '.').value_or(SplitPair{*token, {}}).first;
    const auto seconds = parse_number<std::int64_t>(whole);
    if (!seconds.has_value()) {
        return std::unexpected(ProcTextError::Malformed);
    }
    return std::chrono::seconds(*seconds);
}

std::expected<Pressure, ProcTextError> parse_pressure(std::string_view text) noexcept {
    std::optional<PressureLine> some;
    std::optional<PressureLine> full;

    Lines lines(text);
    while (const auto line = lines.next()) {
        Tokens tokens(*line);
        const auto label = tokens.next();
        if (!label.has_value() || (*label != SOME_LABEL && *label != FULL_LABEL)) {
            continue;
        }
        const auto parsed = parse_pressure_line(tokens.rest());
        if (!parsed.has_value()) {
            return std::unexpected(ProcTextError::Malformed);
        }
        (*label == SOME_LABEL ? some : full) = *parsed;
    }

    if (!some.has_value()) {
        return std::unexpected(ProcTextError::Malformed);
    }
    return Pressure(*some, full);
}

std::int32_t MilliCelsius::rounded_degrees() const noexcept {
    constexpr std::int32_t MAX = std::numeric_limits<std::int32_t>::max();
    constexpr std::int32_t MIN = std::numeric_limits<std::int32_t>::min();
    if (raw_ >= 0) {
        const std::int32_t up = raw_ > MAX - HALF_DEGREE ? MAX : raw_ + HALF_DEGREE;
        return up / MILLIDEGREES_PER_DEGREE;
    }
    const std::int32_t down = raw_ < MIN + HALF_DEGREE ? MIN : raw_ - HALF_DEGREE;
    return down / MILLIDEGREES_PER_DEGREE;
}

std::string format_millicelsius(MilliCelsius temperature) {
    return std::to_string(temperature.rounded_degrees()) + "°C";
}

std::expected<MilliCelsius, ProcTextError> parse_millicelsius(std::string_view text) noexcept {
    const auto raw = parse_number<std::int32_t>(trim(text));
    if (!raw.has_value()) {
        return std::unexpected(ProcTextError::Malformed);
    }
    return MilliCelsius(*raw);
}

} // namespace borba::core
