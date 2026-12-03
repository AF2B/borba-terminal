#include <catch2/catch_test_macros.hpp>

#include "borba/core/command_line.hpp"

namespace borba::core {
namespace {

using Words = std::vector<std::string>;

Words split(std::string_view line) {
    const auto words = split_command_line(line);
    REQUIRE(words.has_value());
    return *words;
}

TEST_CASE("command line: words are split on spaces and tabs") {
    CHECK(split("logger -t borba") == Words{"logger", "-t", "borba"});
    CHECK(split("  a \t b  ") == Words{"a", "b"});
    CHECK(split("").empty());
    CHECK(split("   ").empty());
}

TEST_CASE("command line: quotes keep spaces and an empty pair is an empty word") {
    CHECK(split(R"(notify-send "high load" body)") == Words{"notify-send", "high load", "body"});
    CHECK(split(R"(a "" b)") == Words{"a", "", "b"});
    CHECK(split(R"(pre"fix and"post)") == Words{"prefix andpost"});
}

TEST_CASE("command line: an unclosed quote is an error") {
    const auto words = split_command_line(R"(a "b c)");
    REQUIRE_FALSE(words.has_value());
    CHECK(words.error() == CommandLineError::UnclosedQuote);
    CHECK(describe(words.error()).contains("quote"));
}

TEST_CASE("command line: joining quotes only what needs it and reads back the same") {
    const Words words = {"logger", "-t", "borba terminal", "", "plain"};
    const std::string line = join_command_line(words);
    CHECK(line == R"(logger -t "borba terminal" "" plain)");
    CHECK(split(line) == words);
    CHECK(join_command_line({}).empty());
}

} // namespace
} // namespace borba::core
