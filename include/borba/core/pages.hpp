/// @file
/// A count of memory pages.

#pragma once

#include <cstdint>

namespace borba::core {

/// A number of memory pages, as the kernel reports them.
class Pages {
public:
    /// Wraps a raw page count.
    ///
    /// @param count number of pages
    constexpr explicit Pages(std::uint64_t count) noexcept
        : count_(count) {}

    /// The raw page count.
    [[nodiscard]] constexpr std::uint64_t get() const noexcept {
        return count_;
    }

    [[nodiscard]] constexpr auto operator<=>(const Pages&) const noexcept = default;

private:
    std::uint64_t count_;
};

} // namespace borba::core
