#include <catch2/catch_test_macros.hpp>

#include "borba/core/cpu.hpp"
#include "borba/core/text.hpp"

namespace borba::core {
namespace {

constexpr const char* FIXTURE = "cpu  100 5 50 800 20 3 2 1 0 0\n"
                                "cpu0 50 2 25 400 10 1 1 0 0 0\n"
                                "cpu1 50 3 25 400 10 2 1 1 0 0\n"
                                "intr 12345 1 2\nctxt 999\n";

SamplePair<CpuTicks> ticks(std::uint64_t previous, std::uint64_t current) {
    return {CpuTicks(previous), CpuTicks(current)};
}

SamplePair<CpuTimes> times(
    std::pair<std::uint64_t, std::uint64_t> previous,
    std::pair<std::uint64_t, std::uint64_t> current) {
    return {CpuTimes(previous.first, previous.second), CpuTimes(current.first, current.second)};
}

TEST_CASE("cpu: detects pid reuse") {
    CHECK(
        cpu_permille(ticks(500, 10), ElapsedTicks(100)) ==
        std::unexpected(SampleError::CounterWentBackwards));
}

TEST_CASE("cpu: rejects a zero window") {
    CHECK(
        cpu_permille(ticks(1, 2), ElapsedTicks(0)) == std::unexpected(SampleError::NoTimeElapsed));
}

TEST_CASE("cpu: a multi-threaded process exceeds one core") {
    CHECK(cpu_permille(ticks(0, 300), ElapsedTicks(100)) == Permille(3'000));
    CHECK(cpu_permille(ticks(100, 150), ElapsedTicks(100)) == Permille(500));
}

TEST_CASE("cpu: overflow is an error") {
    CHECK(
        cpu_permille(ticks(0, UINT64_MAX), ElapsedTicks(1)) ==
        std::unexpected(SampleError::Overflow));
}

TEST_CASE("cpu: permille shows one decimal digit and honors the width") {
    CHECK(format_permille(Permille(0)) == "0.0");
    CHECK(format_permille(Permille(1'000)) == "100.0");
    CHECK(format_permille(Permille(3'519)) == "351.9");
    CHECK(pad_left(format_permille(Permille(49)), 7) == "    4.9");
}

TEST_CASE("cpu: parses the aggregate and the cores") {
    const auto snapshot = parse_cpu_stat(FIXTURE);
    REQUIRE(snapshot.has_value());
    CHECK(snapshot->total() == CpuTimes(161, 820));
    CHECK(snapshot->cores() == std::vector<CpuTimes>{CpuTimes(79, 410), CpuTimes(82, 410)});
}

TEST_CASE("cpu: an old kernel with four counters is accepted") {
    const auto snapshot = parse_cpu_stat("cpu  1 2 3 4\n");
    REQUIRE(snapshot.has_value());
    CHECK(snapshot->total() == CpuTimes(6, 4));
    CHECK(snapshot->cores().empty());
}

TEST_CASE("cpu: the core scan stops at the first non-core line") {
    const auto snapshot =
        parse_cpu_stat("cpu  1 2 3 4\ncpu0 1 2 3 4\ncpufoo 9 9 9 9\ncpu1 1 2 3 4\n");
    REQUIRE(snapshot.has_value());
    CHECK(snapshot->cores() == std::vector<CpuTimes>{CpuTimes(6, 4)});
}

TEST_CASE("cpu: rejects a missing aggregate line") {
    CHECK(parse_cpu_stat("intr 1\n") == std::unexpected(CpuStatError::MissingAggregate));
    CHECK(parse_cpu_stat("") == std::unexpected(CpuStatError::MissingAggregate));
    CHECK(parse_cpu_stat("cpu0 1 2 3 4\n") == std::unexpected(CpuStatError::MissingAggregate));
}

TEST_CASE("cpu: rejects short and garbled lines") {
    CHECK(parse_cpu_stat("cpu  1 2 3\n") == std::unexpected(CpuStatError::MissingField));
    CHECK(parse_cpu_stat("cpu  1 2 x 4\n") == std::unexpected(CpuStatError::InvalidNumber));
}

TEST_CASE("cpu: machine usage is the busy share of the window") {
    CHECK(busy_permille(times({100, 900}, {300, 1'700})) == Permille(200));
}

TEST_CASE("cpu: machine usage rejects an idle window and hotplug") {
    CHECK(busy_permille(times({5, 5}, {5, 5})) == std::unexpected(SampleError::NoTimeElapsed));
    CHECK(
        busy_permille(times({9, 9}, {1, 1})) == std::unexpected(SampleError::CounterWentBackwards));
}

TEST_CASE("cpu: elapsed time is the machine delta per core") {
    CHECK(elapsed_per_core(times({0, 0}, {300, 500}), 4) == ElapsedTicks(200));
    CHECK(elapsed_per_core(times({0, 0}, {1, 1}), 0) == std::unexpected(SampleError::NoCores));
}

TEST_CASE("cpu: elapsed time rejects a total that went backwards") {
    CHECK(
        elapsed_per_core(times({10, 10}, {1, 1}), 2) ==
        std::unexpected(SampleError::CounterWentBackwards));
}

} // namespace
} // namespace borba::core
