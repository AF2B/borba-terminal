#include <catch2/catch_test_macros.hpp>

#include "borba/core/decimal.hpp"

namespace borba::core {
namespace {

TEST_CASE("decimal: parses and prints round trip") {
    CHECK(parse_hundredths("3.91") == Hundredths(391));
    CHECK(parse_hundredths("0.00") == Hundredths(0));
    CHECK(parse_hundredths("12") == Hundredths(1'200));
    CHECK(parse_hundredths("0.5") == Hundredths(50));
    CHECK(parse_hundredths("1.239") == Hundredths(123));
    CHECK(format_hundredths(Hundredths(391)) == "3.91");
    CHECK(format_hundredths(Hundredths(5)) == "0.05");
}

TEST_CASE("decimal: rejects garbage and overflow") {
    CHECK_FALSE(parse_hundredths("").has_value());
    CHECK_FALSE(parse_hundredths("x.1").has_value());
    CHECK_FALSE(parse_hundredths("1.x").has_value());
    CHECK_FALSE(parse_hundredths("-1.0").has_value());
    CHECK_FALSE(parse_hundredths("99999999999").has_value());
    CHECK_FALSE(parse_hundredths("99999999.99").has_value());
}

} // namespace
} // namespace borba::core
