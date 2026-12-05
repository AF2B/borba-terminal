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
    CHECK(to_upper_ascii("Pending upgrades é") == "PENDING UPGRADES é");
    CHECK(replace_all("a b a", "a", "x") == "x b x");
    CHECK(replace_all("abc", "", "x") == "abc");
}

TEST_CASE("text: valid utf-8 is recognized and repaired text is a copy") {
    CHECK(is_valid_utf8(""));
    CHECK(is_valid_utf8("plain ascii that is longer than one eight byte word"));
    CHECK(is_valid_utf8("açaí ünïcode, mixed with ascii padding to cross a word"));
    CHECK_FALSE(is_valid_utf8("cut \xC3"));
    CHECK_FALSE(is_valid_utf8("padding padding padding \xFF tail"));

    std::string scratch;
    const std::string_view valid = "already fine";
    CHECK(valid_utf8(valid, scratch).data() == valid.data());
    const std::string_view repaired = valid_utf8("bad \xFF byte", scratch);
    CHECK(repaired == "bad \xEF\xBF\xBD byte");
    CHECK(lossy_utf8("bad \xFF byte") == repaired);
    CHECK(lossy_utf8("açaí") == "açaí");
}

TEST_CASE("text: a case-insensitive search needs no copy and matches ascii letters only") {
    CHECK(contains_ignoring_ascii_case("Manual Intervention", "intervention"));
    CHECK(contains_ignoring_ascii_case("/usr/bin/FireFox", "firefox"));
    CHECK(contains_ignoring_ascii_case("anything", ""));
    CHECK_FALSE(contains_ignoring_ascii_case("short", "longer than the text"));
    CHECK_FALSE(contains_ignoring_ascii_case("firefox", "chrome"));
    CHECK_FALSE(contains_ignoring_ascii_case("ÁRVORE", "árvore"));
}

TEST_CASE("text: utf-8 characters are decoded and encoded") {
    CHECK(decode_utf8("a", 0) == DecodedChar{U'a', 1});
    CHECK(decode_utf8("\xC3\xA9", 0) == DecodedChar{U'\u00e9', 2});
    CHECK(decode_utf8("\xE2\x82\xAC", 0) == DecodedChar{U'\u20ac', 3});
    CHECK(decode_utf8("\xF0\x9F\x98\x80", 0) == DecodedChar{U'\U0001F600', 4});
    CHECK(decode_utf8("\xC3", 0) == DecodedChar{U'\uFFFD', 1});
    CHECK(decode_utf8("", 0) == DecodedChar{U'\uFFFD', 1});

    std::string text;
    append_utf8(text, U'a');
    append_utf8(text, U'\u00e9');
    append_utf8(text, U'\u20ac');
    append_utf8(text, U'\U0001F600');
    CHECK(text == "a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80");
}

TEST_CASE("text: invalid bytes become the replacement character") {
    CHECK(lossy_utf8("a\xC3") == "a\xEF\xBF\xBD");
    CHECK(lossy_utf8("ação") == "ação");
    CHECK(lossy_utf8("").empty());
}

TEST_CASE("text: wide characters take two columns and combining marks none") {
    CHECK(char_width(U'a') == 1);
    CHECK(char_width(U'é') == 1);
    CHECK(char_width(U'日') == 2);
    CHECK(char_width(U'한') == 2);
    CHECK(char_width(U'Ａ') == 2);         // fullwidth
    CHECK(char_width(U'\U0001F44D') == 2); // thumbs up
    CHECK(char_width(U'\u0301') == 0);     // combining acute accent
    CHECK(char_width(U'\u200D') == 0);     // zero width joiner
    CHECK(char_width(U'\uFE0F') == 0);     // variation selector
    CHECK(char_width(U'\U0001F3FD') == 0); // skin tone modifier
}

TEST_CASE("text: the display width is what a terminal draws") {
    CHECK(display_width("") == 0);
    CHECK(display_width("abc") == 3);
    CHECK(display_width("coração") == 7);
    CHECK(display_width("日本語") == 6);
    CHECK(display_width("e\xCC\x81") == 1);                        // e + combining acute
    CHECK(display_width("\xF0\x9F\x91\x8D") == 2);                 // thumbs up
    CHECK(display_width("\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD") == 2); // with a skin tone
    CHECK(
        display_width(
            "a\xFF"
            "b") == 3); // an invalid byte shows as one cell
}

TEST_CASE("text: padding counts columns, so wide text still lines up") {
    CHECK(pad_right("日本", 6) == "日本  ");
    CHECK(pad_left("日本", 6) == "  日本");
    CHECK(pad_right("日本語日本語", 4) == "日本語日本語");
}

} // namespace
} // namespace borba::core
