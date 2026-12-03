/// @file
/// Checked and saturating integer arithmetic, and bounds-safe element access.

#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>

namespace borba::core {

/// Multiplies two counters, refusing to wrap around.
///
/// @param left first factor
/// @param right second factor
/// @return the product, or `std::nullopt` when it exceeds 64 bits
[[nodiscard]] constexpr std::optional<std::uint64_t>
checked_mul(std::uint64_t left, std::uint64_t right) noexcept {
    std::uint64_t product = 0;
    if (__builtin_mul_overflow(left, right, &product)) {
        return std::nullopt;
    }
    return product;
}

/// Adds two counters, refusing to wrap around.
///
/// @param left first addend
/// @param right second addend
/// @return the sum, or `std::nullopt` when it exceeds 64 bits
[[nodiscard]] constexpr std::optional<std::uint64_t>
checked_add(std::uint64_t left, std::uint64_t right) noexcept {
    std::uint64_t sum = 0;
    if (__builtin_add_overflow(left, right, &sum)) {
        return std::nullopt;
    }
    return sum;
}

/// Subtracts and stops at zero instead of wrapping.
///
/// @param minuend amount to subtract from
/// @param subtrahend amount to subtract
/// @return `minuend - subtrahend`, or zero when the result would be negative
[[nodiscard]] constexpr std::uint64_t
saturating_sub(std::uint64_t minuend, std::uint64_t subtrahend) noexcept {
    return minuend > subtrahend ? minuend - subtrahend : 0;
}

/// Adds and stops at the maximum instead of wrapping.
///
/// @param left first addend
/// @param right second addend
/// @return the sum, or `UINT64_MAX` when it would overflow
[[nodiscard]] constexpr std::uint64_t
saturating_add(std::uint64_t left, std::uint64_t right) noexcept {
    return checked_add(left, right).value_or(std::numeric_limits<std::uint64_t>::max());
}

/// Multiplies and stops at the maximum instead of wrapping.
///
/// @param left first factor
/// @param right second factor
/// @return the product, or `UINT64_MAX` when it would overflow
[[nodiscard]] constexpr std::uint64_t
saturating_mul(std::uint64_t left, std::uint64_t right) noexcept {
    return checked_mul(left, right).value_or(std::numeric_limits<std::uint64_t>::max());
}

/// Reads an element without ever indexing out of bounds.
///
/// @tparam Element type of the elements; copied out
/// @param elements the sequence to read
/// @param index position to read
/// @return the element at `index`, or `std::nullopt` when the sequence is shorter
template <typename Element>
[[nodiscard]] constexpr std::optional<Element>
element_at(std::span<const Element> elements, std::size_t index) {
    if (index >= elements.size()) {
        return std::nullopt;
    }
    return elements.subspan(index, 1).front();
}

} // namespace borba::core
