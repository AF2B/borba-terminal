#include <catch2/catch_test_macros.hpp>

#include "borba/core/json.hpp"

namespace borba::core {
namespace {

constexpr std::size_t DEEP_NESTING = 1'000;
constexpr std::size_t FINE_NESTING = 10;

std::string nested(std::size_t depth) {
    return std::string(depth, '[') + std::string(depth, ']');
}

JsonError error(JsonError::Kind kind, std::size_t position = 0) {
    return {.kind = kind, .position = position};
}

TEST_CASE("json: scalars render as json literals") {
    CHECK(Json::null().render() == "null");
    CHECK(Json::boolean(true).render() == "true");
    CHECK(Json::boolean(false).render() == "false");
    CHECK(Json::unsigned_number(UINT64_MAX).render() == "18446744073709551615");
    CHECK(Json::signed_number(-7).render() == "-7");
}

TEST_CASE("json: hundredths keep two decimals") {
    CHECK(Json::hundredths(0).render() == "0.00");
    CHECK(Json::hundredths(5).render() == "0.05");
    CHECK(Json::hundredths(123).render() == "1.23");
    CHECK(Json::hundredths(1'000).render() == "10.00");
}

TEST_CASE("json: strings escape quotes, backslashes and controls") {
    CHECK(Json::text("a\"b\\c").render() == R"("a\"b\\c")");
    CHECK(Json::text("l1\nl2\t\r").render() == R"("l1\nl2\t\r")");
    CHECK(Json::text("\x1b[31m").render() == R"("\u001b[31m")");
    CHECK(Json::text("ação").render() == "\"ação\"");
}

TEST_CASE("json: containers keep their order and separate with commas") {
    const Json value = Json::object({
        {"b", Json::array({Json::unsigned_number(1), Json::null()})},
        {"a", Json::object({})},
        {"c", Json::array({})},
    });
    CHECK(value.render() == R"({"b":[1,null],"a":{},"c":[]})");
}

TEST_CASE("json: or_null maps absence to null") {
    CHECK(Json::or_null(std::nullopt).render() == "null");
    CHECK(Json::or_null(Json::unsigned_number(3)).render() == "3");
}

TEST_CASE("json: what render writes, parse reads back") {
    const Json value = Json::object({
        {"n", Json::null()},
        {"yes", Json::boolean(true)},
        {"no", Json::boolean(false)},
        {"big", Json::unsigned_number(UINT64_MAX)},
        {"neg", Json::signed_number(-42)},
        {"load", Json::hundredths(1'234)},
        {"text", Json::text("a\"b\\c\nd\x1b\xC3\xA9")},
        {"list", Json::array({Json::unsigned_number(1), Json::array({})})},
        {"empty", Json::object({})},
    });
    CHECK(Json::parse(value.render()) == value);
}

TEST_CASE("json: whitespace and escapes are accepted") {
    const auto value = Json::parse(" { \"a\" : [ 1 , 2.5 , \"\\u00e9\\/\" ] }\n");
    REQUIRE(value.has_value());
    const Json* list = value->get("a");
    REQUIRE(list != nullptr);
    const Json::Array* items = list->as_array();
    REQUIRE(items != nullptr);
    REQUIRE(items->size() == 3);
    CHECK(items->at(0).as_u64() == 1U);
    CHECK(items->at(1).as_hundredths() == 250U);
    CHECK(items->at(2).as_str() == "é/");
}

TEST_CASE("json: a single fraction digit means tenths") {
    CHECK(Json::parse("0.5") == Json::hundredths(50));
    CHECK(Json::parse("0.05") == Json::hundredths(5));
    CHECK(Json::parse("3.00") == Json::hundredths(300));
}

TEST_CASE("json: broken or unsupported text is an error with a position") {
    using Kind = JsonError::Kind;
    CHECK(Json::parse("") == std::unexpected(error(Kind::UnexpectedEnd)));
    CHECK(Json::parse("[1,") == std::unexpected(error(Kind::UnexpectedEnd)));
    CHECK(Json::parse("\"abc") == std::unexpected(error(Kind::UnexpectedEnd)));
    CHECK(Json::parse("tru") == std::unexpected(error(Kind::UnexpectedEnd)));
    CHECK(Json::parse("1.234") == std::unexpected(error(Kind::InvalidNumber, 0)));
    CHECK(Json::parse("1.") == std::unexpected(error(Kind::InvalidNumber, 0)));
    CHECK(Json::parse("-1.5") == std::unexpected(error(Kind::InvalidNumber, 0)));
    CHECK(Json::parse("-") == std::unexpected(error(Kind::InvalidNumber, 0)));
    CHECK(Json::parse("1e5") == std::unexpected(error(Kind::TrailingData, 1)));
    CHECK(Json::parse("[1] x") == std::unexpected(error(Kind::TrailingData, 4)));
    CHECK(Json::parse("\"\\q\"") == std::unexpected(error(Kind::InvalidEscape, 1)));
    CHECK(Json::parse("\"\\ud800\"") == std::unexpected(error(Kind::InvalidEscape, 1)));
    CHECK(Json::parse("18446744073709551616") == std::unexpected(error(Kind::InvalidNumber, 0)));

    const auto key = Json::parse("{1:2}");
    REQUIRE_FALSE(key.has_value());
    CHECK(key.error().kind == Kind::Unexpected);
    CHECK(key.error().found == U'1');

    const auto control = Json::parse("\"a\nb\"");
    REQUIRE_FALSE(control.has_value());
    CHECK(control.error().kind == Kind::Unexpected);
}

TEST_CASE("json: deep nesting is refused instead of overflowing the stack") {
    CHECK(Json::parse(nested(DEEP_NESTING)) == std::unexpected(error(JsonError::Kind::TooDeep)));
    CHECK(Json::parse(nested(FINE_NESTING)).has_value());
}

TEST_CASE("json: accessors return nothing for the wrong kind") {
    const auto parsed = Json::parse(R"({"a": 1, "b": "x", "c": null, "d": -2})");
    REQUIRE(parsed.has_value());
    const Json& value = *parsed;
    CHECK_FALSE(value.get("a")->as_str().has_value());
    CHECK_FALSE(value.get("b")->as_u64().has_value());
    CHECK(value.get("c")->is_null());
    CHECK(value.get("d")->as_i64() == -2);
    CHECK(value.get("a")->as_i64() == 1);
    CHECK(value.get("zzz") == nullptr);
    CHECK(Json::unsigned_number(1).get("a") == nullptr);
    CHECK(value.get("a")->as_hundredths() == 100U);
}

TEST_CASE("json: errors read as sentences") {
    CHECK(describe(error(JsonError::Kind::TooDeep)) == "json is nested too deeply");
    CHECK(
        describe(JsonError{.kind = JsonError::Kind::Unexpected, .found = U'x', .position = 3}) ==
        "unexpected 'x' at byte 3");
}

} // namespace
} // namespace borba::core
