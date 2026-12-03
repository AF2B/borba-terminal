#include <catch2/catch_test_macros.hpp>

#include "borba/core/bytes.hpp"
#include "borba/core/pages.hpp"

namespace borba::core {
namespace {

constexpr std::uint64_t ONE_KIB = 1'024;
constexpr std::uint64_t PAGE_BYTES = 4'096;
constexpr std::uint64_t SAMPLE_PAGES = 25;

TEST_CASE("bytes: each unit is formatted with one truncated digit") {
    CHECK(format_bytes(Bytes(0)) == "0B");
    CHECK(format_bytes(Bytes(1'023)) == "1023B");
    CHECK(format_bytes(Bytes(1'024)) == "1.0K");
    CHECK(format_bytes(Bytes(1'536)) == "1.5K");
    CHECK(format_bytes(Bytes(1'048'576)) == "1.0M");
    CHECK(format_bytes(Bytes(17'179'869'184)) == "16.0G");
    CHECK(format_bytes(Bytes(UINT64_MAX)) == "16383.9P");
}

TEST_CASE("bytes: kibibytes convert with an overflow guard") {
    CHECK(Bytes::from_kib(2) == Bytes(2 * ONE_KIB));
    CHECK_FALSE(Bytes::from_kib(UINT64_MAX).has_value());
}

TEST_CASE("bytes: the share is clamped and safe against a zero total") {
    CHECK(Bytes(1).permille_of(Bytes(4)) == 250);
    CHECK(Bytes(9).permille_of(Bytes(4)) == 1'000);
    CHECK(Bytes(9).permille_of(Bytes(0)) == 0);
}

TEST_CASE("bytes: subtraction stops at zero") {
    CHECK(Bytes(3).saturating_sub(Bytes(5)) == Bytes(0));
    CHECK(Bytes(5).saturating_sub(Bytes(3)) == Bytes(2));
}

TEST_CASE("page size: rejects zero and scales pages") {
    CHECK(PageSize::create(0) == std::unexpected(ZeroPageSize{}));

    const auto size = PageSize::create(PAGE_BYTES);
    REQUIRE(size.has_value());
    CHECK(size->bytes_in(Pages(SAMPLE_PAGES)) == Bytes(PAGE_BYTES * SAMPLE_PAGES));
    CHECK_FALSE(size->bytes_in(Pages(UINT64_MAX)).has_value());
}

} // namespace
} // namespace borba::core
