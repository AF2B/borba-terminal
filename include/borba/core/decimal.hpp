/// @file
/// Fixed-point numbers with two decimal digits, parsed from kernel text without floats.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "borba/core/strong.hpp"

namespace borba::core {

struct HundredthsTag;

/// A number with two decimal digits, stored as hundredths (`3.91` is `391`).
using Hundredths = Strong<HundredthsTag, std::uint32_t>;

/// Parses a non-negative decimal such as `3.91`, `12` or `0.5`; extra digits are truncated.
///
/// @param token the text to parse, with no sign and no whitespace
/// @return the value, or `std::nullopt` when the text is malformed or does not fit in 32 bits
[[nodiscard]] std::optional<Hundredths> parse_hundredths(std::string_view token) noexcept;

/// Formats with exactly two decimal digits (`391` becomes `3.91`).
///
/// @param value the value to format
[[nodiscard]] std::string format_hundredths(Hundredths value);

} // namespace borba::core
