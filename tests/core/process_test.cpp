#include <catch2/catch_test_macros.hpp>

#include "borba/core/process.hpp"
#include "borba/core/text.hpp"

namespace borba::core {
namespace {

constexpr std::string_view LINE =
    "10 (init) S 0 1 1 0 -1 4194560 0 0 0 0 7 3 0 0 20 0 2 0 1 100 50 18446744073709551615";

std::string with(std::string_view from, std::string_view to) {
    return replace_all(LINE, from, to);
}

ProcessSample sample_of(std::string_view line) {
    auto sample = parse_process_stat(line);
    REQUIRE(sample.has_value());
    return *sample;
}

StatParseError error_of(std::string_view line) {
    const auto sample = parse_process_stat(line);
    REQUIRE_FALSE(sample.has_value());
    return sample.error();
}

TEST_CASE("process: every known state code parses") {
    CHECK(process_state_from_code('R') == ProcessState::Running);
    CHECK(process_state_from_code('I') == ProcessState::Idle);
    CHECK(process_state_from_code('t') == ProcessState::TracingStop);
}

TEST_CASE("process: code is the inverse of from_code") {
    for (const char code : {'R', 'S', 'D', 'Z', 'T', 't', 'X', 'I'}) {
        const auto state = process_state_from_code(code);
        REQUIRE(state.has_value());
        CHECK(process_state_code(*state) == code);
    }
}

TEST_CASE("process: rejects an unknown state code") {
    CHECK(process_state_from_code('?') == std::unexpected(UnknownStateCode{'?'}));
}

TEST_CASE("process: parses a regular line") {
    const ProcessSample sample = sample_of(LINE);
    CHECK(sample.pid() == Pid(10));
    CHECK(sample.parent() == Pid(0));
    CHECK(sample.id().start_time() == StartTime(1));
    CHECK(sample.comm() == "init");
    CHECK(sample.state() == ProcessState::Sleeping);
    CHECK(sample.cpu_ticks() == CpuTicks(10));
    CHECK(sample.threads() == ThreadCount(2));
    CHECK(sample.resident_pages() == Pages(50));
}

TEST_CASE("process: a reused pid has a different identity") {
    const ProcessSample first = sample_of(LINE);
    const ProcessSample second = sample_of(with(" 0 1 100 50 ", " 0 9 100 50 "));
    CHECK(first.pid() == second.pid());
    CHECK(first.id() != second.id());
}

TEST_CASE("process: comm may contain spaces and parentheses") {
    const ProcessSample sample = sample_of(with("(init)", "(a) b (c)"));
    CHECK(sample.comm() == "a) b (c");
    CHECK(sample.cpu_ticks() == CpuTicks(10));
}

TEST_CASE("process: a negative rss is clamped to zero") {
    CHECK(sample_of(with(" 100 50 ", " 100 -3 ")).resident_pages() == Pages(0));
}

TEST_CASE("process: the printable form hides the command name") {
    const std::string printed = sample_of(with("(init)", "(secret-name)")).redacted();
    CHECK(printed.find("secret-name") == std::string::npos);
    CHECK(printed.find("<redacted>") != std::string::npos);
}

TEST_CASE("process: nice is read from the line and clamped") {
    const auto line = [](std::string_view nice) {
        return "10 (x) S 0 1 1 0 -1 0 0 0 0 0 7 3 0 0 20 " + std::string(nice) + " 2 0 1 100 50 0";
    };
    CHECK(sample_of(line("-20")).nice().get() == -20);
    CHECK(sample_of(line("19")).nice().get() == 19);
    CHECK(Nice::clamped(100).get() == Nice::MAX);
    CHECK(Nice::clamped(-100).get() == Nice::MIN);
    CHECK(error_of(line("x")) == StatParseError{stat_error::InvalidNumber{StatField::Niceness}});
}

TEST_CASE("process: rejects a missing comm") {
    CHECK(error_of("10 init S 0") == StatParseError{stat_error::MissingComm{}});
    CHECK(error_of("10 (init S 0") == StatParseError{stat_error::MissingComm{}});
}

TEST_CASE("process: rejects a bad pid") {
    CHECK(
        error_of("x (init) S") == StatParseError{stat_error::InvalidNumber{StatField::Identifier}});
}

TEST_CASE("process: rejects a truncated line") {
    CHECK(
        error_of("10 (init) S 0 1 1") ==
        StatParseError{stat_error::MissingField{StatField::UserTime}});
}

TEST_CASE("process: rejects an unknown state and a garbled number") {
    CHECK(
        error_of(with(") S ", ") Q ")) ==
        StatParseError{stat_error::UnknownState{UnknownStateCode{'Q'}}});
    CHECK(
        error_of(with(" 7 3 ", " x 3 ")) ==
        StatParseError{stat_error::InvalidNumber{StatField::UserTime}});
}

TEST_CASE("process: cpu time overflow is an error") {
    const std::string max = std::to_string(UINT64_MAX);
    CHECK(
        error_of(with(" 7 3 ", " " + max + " 3 ")) ==
        StatParseError{stat_error::CpuTimeOverflow{}});
}

TEST_CASE("process: errors read as sentences") {
    CHECK(
        describe(StatParseError{stat_error::MissingField{StatField::StartTicks}}) ==
        "stat line is missing starttime");
    CHECK(
        describe(StatParseError{stat_error::UnknownState{UnknownStateCode{'Q'}}}) ==
        "unknown process state code: 'Q'");
}

} // namespace
} // namespace borba::core
