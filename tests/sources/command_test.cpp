#include <catch2/catch_test_macros.hpp>

#include "borba/sources/command.hpp"

namespace borba::sources {
namespace {

TEST_CASE("command: returns the standard output on success") {
    CHECK(run("echo", {"hi"}) == "hi\n");
}

TEST_CASE("command: an accepted code with empty output is an empty result") {
    CHECK(run("false", {}, {1}) == "");
}

TEST_CASE("command: an unaccepted failure reports the exit code") {
    const auto result = run("false", {});
    REQUIRE_FALSE(result.has_value());
    const auto* failed = std::get_if<command_error::Failed>(&result.error());
    REQUIRE(failed != nullptr);
    CHECK(failed->code == 1);
}

TEST_CASE("command: the first line of standard error is kept for context") {
    const auto result = run("sh", {"-c", "echo oops >&2; echo second >&2; exit 3"});
    REQUIRE_FALSE(result.has_value());
    const auto* failed = std::get_if<command_error::Failed>(&result.error());
    REQUIRE(failed != nullptr);
    CHECK(failed->code == 3);
    CHECK(failed->stderr_line == "oops");
    CHECK(describe(result.error()) == "sh exited with 3: oops");
}

TEST_CASE("command: a missing program is a spawn error") {
    const auto result = run("borba-no-such-program", {});
    REQUIRE_FALSE(result.has_value());
    CHECK(std::holds_alternative<command_error::Spawn>(result.error()));
}

TEST_CASE("command: a program killed by a signal has no exit code") {
    const auto result = run("sh", {"-c", "kill -KILL $$"});
    REQUIRE_FALSE(result.has_value());
    const auto* failed = std::get_if<command_error::Failed>(&result.error());
    REQUIRE(failed != nullptr);
    CHECK_FALSE(failed->code.has_value());
}

TEST_CASE("command: large output on both streams does not deadlock") {
    const auto result =
        run("sh", {"-c", "yes line | head -c 300000; yes err | head -c 300000 >&2"});
    REQUIRE(result.has_value());
    CHECK(result->size() == 300'000);
}

} // namespace
} // namespace borba::sources
