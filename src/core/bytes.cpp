#include "borba/core/bytes.hpp"

#include <array>
#include <cstddef>
#include <string_view>

#include "borba/core/checked.hpp"

namespace borba::core {

namespace {

constexpr std::uint64_t KIB = 1'024;
constexpr std::uint64_t PERMILLE_FULL = 1'000;
constexpr std::uint64_t TENTHS = 10;
constexpr std::array<std::string_view, 6> UNIT_SUFFIXES = {"B", "K", "M", "G", "T", "P"};
constexpr std::size_t LAST_UNIT = UNIT_SUFFIXES.size() - 1;

} // namespace

std::optional<Bytes> Bytes::from_kib(std::uint64_t kib) noexcept {
    return checked_mul(kib, KIB).transform([](std::uint64_t bytes) { return Bytes(bytes); });
}

Bytes Bytes::saturating_sub(Bytes other) const noexcept {
    return Bytes(borba::core::saturating_sub(raw_, other.raw_));
}

std::uint64_t Bytes::permille_of(Bytes total) const noexcept {
    if (total.raw_ == 0) {
        return 0;
    }
    const std::uint64_t share = saturating_mul(raw_, PERMILLE_FULL) / total.raw_;
    return share < PERMILLE_FULL ? share : PERMILLE_FULL;
}

std::string format_bytes(Bytes amount) {
    std::uint64_t whole = amount.get();
    std::uint64_t tenth = 0;
    std::size_t unit = 0;

    while (whole >= KIB && unit < LAST_UNIT) {
        tenth = (whole % KIB) * TENTHS / KIB;
        whole /= KIB;
        ++unit;
    }

    const std::string_view suffix = element_at<std::string_view>(UNIT_SUFFIXES, unit).value_or("?");
    std::string text = std::to_string(whole);
    if (unit != 0) {
        text += '.';
        text += std::to_string(tenth);
    }
    text += suffix;
    return text;
}

std::expected<PageSize, ZeroPageSize> PageSize::create(std::uint64_t bytes) noexcept {
    if (bytes == 0) {
        return std::unexpected(ZeroPageSize{});
    }
    return PageSize(bytes);
}

std::optional<Bytes> PageSize::bytes_in(Pages pages) const noexcept {
    return checked_mul(pages.get(), bytes_).transform([](std::uint64_t bytes) {
        return Bytes(bytes);
    });
}

} // namespace borba::core
