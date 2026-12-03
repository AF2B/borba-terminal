#include <catch2/catch_test_macros.hpp>

#include "borba/core/text.hpp"

namespace borba::core {
namespace {

TEST_CASE("text: splits at the first and at the last separator") {
    CHECK(split_once("a.b.c", '.') == SplitPair{"a", "b.c"});
    CHECK(rsplit_once("a.b.c", '.') == SplitPair{"a.b", "c"});
    CHECK_FALSE(split_once("abc", '.').has_value());
    CHECK_FALSE(rsplit_once("", '.').has_value());
}

TEST_CASE("text: prefixes and suffixes are stripped only when present") {
    CHECK(strip_prefix("cpu0 1", "cpu") == "0 1");
    CHECK_FALSE(strip_prefix("mem", "cpu").has_value());
    CHECK(strip_suffix("a.pacnew", ".pacnew") == "a");
    CHECK_FALSE(strip_suffix("a.pacsave", ".pacnew").has_value());
}

TEST_CASE("text: trimming removes ASCII whitespace on the requested side") {
    CHECK(trim("  a b \n") == "a b");
    CHECK(trim_start("  a ") == "a ");
    CHECK(trim_end("  a ") == "  a");
    CHECK(trim("   ").empty());
}

TEST_CASE("text: numbers must be whole, in range and unsigned when asked") {
    CHECK(parse_number<std::uint32_t>("42") == 42U);
    CHECK_FALSE(parse_number<std::uint32_t>("").has_value());
    CHECK_FALSE(parse_number<std::uint32_t>("4x").has_value());
    CHECK_FALSE(parse_number<std::uint32_t>("-1").has_value());
    CHECK_FALSE(parse_number<std::uint32_t>("99999999999").has_value());
    CHECK(parse_number<std::int8_t>("-20") == std::int8_t{-20});
}

TEST_CASE("text: tokens skip runs of whitespace and report what is left") {
    Tokens tokens("  one\ttwo   three ");
    CHECK(tokens.next() == "one");
    CHECK(tokens.next() == "two");
    CHECK(tokens.rest() == "   three ");
    CHECK(tokens.next() == "three");
    CHECK_FALSE(tokens.next().has_value());
}

TEST_CASE("text: lines drop the carriage return and the empty tail") {
    Lines lines("a\r\nb\n\nc\n");
    CHECK(lines.next() == "a");
    CHECK(lines.next() == "b");
    CHECK(lines.next() == "");
    CHECK(lines.next() == "c");
    CHECK_FALSE(lines.next().has_value());
}

TEST_CASE("text: padding counts characters, not bytes") {
    CHECK(pad_left("4.9", 7) == "    4.9");
    CHECK(pad_right("ab", 4) == "ab  ");
    CHECK(pad_left("açaí", 6) == "  açaí");
    CHECK(pad_left("long text", 3) == "long text");
}

TEST_CASE("text: lower-casing and replacing") {
    CHECK(to_lower_ascii("Manual Intervention") == "manual intervention");
    CHECK(replace_all("a b a", "a", "x") == "x b x");
    CHECK(replace_all("abc", "", "x") == "abc");
}

} // namespace
} // namespace borba::core
