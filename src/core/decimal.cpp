#include "borba/core/decimal.hpp"

#include <cstddef>

#include "borba/core/checked.hpp"
#include "borba/core/text.hpp"

namespace borba::core {

namespace {

constexpr std::uint32_t SCALE = 100;
constexpr std::size_t DECIMAL_DIGITS = 2;
constexpr std::uint32_t DECIMAL_BASE = 10;

} // namespace

std::optional<Hundredths> parse_hundredths(std::string_view token) noexcept {
    const auto [whole_text, fraction] = split_once(token, '.').value_or(SplitPair{token, {}});
    if (!fraction.empty() && !all_ascii_digits(fraction)) {
        return std::nullopt;
    }

    const std::optional<std::uint32_t> whole = parse_number<std::uint32_t>(whole_text);
    if (!whole.has_value()) {
        return std::nullopt;
    }

    std::uint32_t hundredths = 0;
    for (std::size_t position = 0; position < DECIMAL_DIGITS; ++position) {
        const char digit = position < fraction.size() ? fraction[position] : '0';
        hundredths = (hundredths * DECIMAL_BASE) + static_cast<std::uint32_t>(digit - '0');
    }

    const std::optional<std::uint64_t> scaled = checked_mul(*whole, SCALE);
    constexpr std::uint64_t LIMIT = UINT32_MAX;
    if (!scaled.has_value() || *scaled + hundredths > LIMIT) {
        return std::nullopt;
    }
    return Hundredths(static_cast<std::uint32_t>(*scaled + hundredths));
}

std::string format_hundredths(Hundredths value) {
    const std::uint32_t whole = value.get() / SCALE;
    const std::uint32_t fraction = value.get() % SCALE;
    std::string text = std::to_string(whole);
    text += '.';
    if (fraction < DECIMAL_BASE) {
        text += '0';
    }
    text += std::to_string(fraction);
    return text;
}

} // namespace borba::core
