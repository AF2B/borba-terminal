/// @file
/// Memory amounts, in bytes, with human-readable formatting.

#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>

#include "borba/core/pages.hpp"

namespace borba::core {

/// An amount of memory or storage, in bytes.
class Bytes {
public:
    /// Wraps a raw byte count.
    ///
    /// @param raw number of bytes
    constexpr explicit Bytes(std::uint64_t raw = 0) noexcept
        : raw_(raw) {}

    /// Converts a count of kibibytes, as printed by `/proc/meminfo`.
    ///
    /// @param kib number of kibibytes
    /// @return the amount, or `std::nullopt` when the byte count exceeds 64 bits
    [[nodiscard]] static std::optional<Bytes> from_kib(std::uint64_t kib) noexcept;

    /// The raw byte count.
    [[nodiscard]] constexpr std::uint64_t get() const noexcept {
        return raw_;
    }

    /// Difference that stops at zero instead of going negative.
    ///
    /// @param other amount to subtract
    [[nodiscard]] Bytes saturating_sub(Bytes other) const noexcept;

    /// Share of `total` that this amount represents, in permille, clamped to 1000.
    ///
    /// @param total the whole; zero yields zero
    [[nodiscard]] std::uint64_t permille_of(Bytes total) const noexcept;

    [[nodiscard]] constexpr auto operator<=>(const Bytes&) const noexcept = default;

private:
    std::uint64_t raw_;
};

/// Formats in binary units with one truncated decimal digit (`1.5G`); plain bytes below 1 KiB.
///
/// @param amount the amount to format
/// @return text such as `512B` or `1.5G`
[[nodiscard]] std::string format_bytes(Bytes amount);

/// The page size is zero, which no machine has.
struct ZeroPageSize {
    [[nodiscard]] constexpr bool operator==(const ZeroPageSize&) const noexcept = default;
};

/// Size of a memory page on this machine, in bytes.
class PageSize {
public:
    /// Validates a page size.
    ///
    /// @param bytes size of one page, as the kernel reports it
    /// @return the page size, or `ZeroPageSize` when `bytes` is zero
    [[nodiscard]] static std::expected<PageSize, ZeroPageSize> create(std::uint64_t bytes) noexcept;

    /// Memory covered by `pages` pages of this size.
    ///
    /// @param pages number of pages
    /// @return the memory, or `std::nullopt` when the product exceeds 64 bits
    [[nodiscard]] std::optional<Bytes> bytes_in(Pages pages) const noexcept;

    [[nodiscard]] constexpr bool operator==(const PageSize&) const noexcept = default;

private:
    constexpr explicit PageSize(std::uint64_t bytes) noexcept
        : bytes_(bytes) {}

    std::uint64_t bytes_;
};

} // namespace borba::core
