#include <array>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "borba/core/timestamps.hpp"

namespace borba::core {
namespace {

TEST_CASE("timestamps: rfc822 dates from feeds") {
    CHECK(parse_rfc822("Wed, 21 Oct 2026 19:29:36 +0000") == 1'792'610'976U);
    CHECK(parse_rfc822("21 Oct 2026 19:29:36 GMT") == 1'792'610'976U);
    CHECK(parse_rfc822("Wed, 21 Oct 2026 16:29:36 -0300") == 1'792'610'976U);
    CHECK(parse_rfc822("Thu, 29 Feb 2024 12:00 +0000") == 1'709'208'000U);
    CHECK(parse_rfc822("Thu, 29 Feb 2024 15:30:00 +0330") == 1'709'208'000U);
}

TEST_CASE("timestamps: broken rfc822 dates are refused") {
    const std::array<std::string_view, 8> broken = {
        "",
        "Wed, 21 Foo 2026 19:29:36 +0000",
        "Wed, 31 Feb 2026 19:29:36 +0000",
        "Wed, 21 Oct 2026 25:29:36 +0000",
        "Wed, 21 Oct 2026 19:29:36",
        "Wed, 21 Oct 2026 19:29:36 +00",
        "Wed, 21 Oct 2026 19:29:36 +0099",
        "yesterday",
    };
    for (const std::string_view text : broken) {
        INFO(text);
        CHECK_FALSE(parse_rfc822(text).has_value());
    }
}

TEST_CASE("timestamps: pacman log timestamps apply their offset") {
    CHECK(parse_log_timestamp("2026-10-27T00:06:21-0300") == 1'793'070'381U);
    CHECK(parse_log_timestamp("2026-10-07T11:59:58-0300") == 1'791'385'198U);
    CHECK(parse_log_timestamp("2026-10-27T03:06:21+0000") == 1'793'070'381U);
    CHECK(parse_log_timestamp("2026-10-27T05:06:21+0200") == 1'793'070'381U);
}

TEST_CASE("timestamps: broken log timestamps are refused") {
    const std::array<std::string_view, 6> broken = {
        "",
        "2026-10-27",
        "2026-10-27 00:06:21-0300",
        "2026-13-27T00:06:21-0300",
        "2026-10-27T00:06:21",
        "2026-10-27-1T00:06:21-0300",
    };
    for (const std::string_view text : broken) {
        INFO(text);
        CHECK_FALSE(parse_log_timestamp(text).has_value());
    }
}

} // namespace
} // namespace borba::core
