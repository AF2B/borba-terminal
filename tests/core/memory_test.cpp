#include <catch2/catch_test_macros.hpp>

#include "borba/core/memory.hpp"
#include "borba/core/text.hpp"

namespace borba::core {
namespace {

constexpr std::string_view MEMINFO = "MemTotal:       16215896 kB\nMemFree:          665168 kB\n"
                                     "MemAvailable:    4123708 kB\nBuffers:              16 kB\n"
                                     "SwapTotal:      16215036 kB\nSwapFree:        8657452 kB\n";

Bytes kib(std::uint64_t amount) {
    const auto bytes = Bytes::from_kib(amount);
    REQUIRE(bytes.has_value());
    return *bytes;
}

MemInfoError missing(MemField field) {
    return {MemInfoError::Kind::Missing, field};
}

MemInfoError invalid(MemField field) {
    return {MemInfoError::Kind::Invalid, field};
}

TEST_CASE("memory: meminfo computes used memory and used swap") {
    const auto info = parse_meminfo(MEMINFO);
    REQUIRE(info.has_value());
    CHECK(info->total() == kib(16'215'896));
    CHECK(info->used() == kib(16'215'896 - 4'123'708));
    CHECK(info->swap_used() == kib(16'215'036 - 8'657'452));
}

TEST_CASE("memory: meminfo reports the missing or invalid field") {
    CHECK(
        parse_meminfo(replace_all(MEMINFO, "MemAvailable:", "Nope:")) ==
        std::unexpected(missing(MemField::Available)));
    CHECK(
        parse_meminfo(replace_all(MEMINFO, "16215036 kB", "many kB")) ==
        std::unexpected(invalid(MemField::SwapTotal)));
    CHECK(
        parse_meminfo("MemTotal: 18446744073709551615 kB\n") ==
        std::unexpected(invalid(MemField::Total)));
    CHECK(describe(missing(MemField::SwapFree)) == "/proc/meminfo is missing SwapFree");
}

TEST_CASE("memory: loadavg and uptime") {
    const auto load = parse_loadavg("3.91 5.13 4.87 3/1488 50250\n");
    REQUIRE(load.has_value());
    CHECK(load->one().get() == 391);
    CHECK(load->fifteen().get() == 487);
    CHECK(format_hundredths(load->five()) == "5.13");
    CHECK(parse_loadavg("x 1 2") == std::unexpected(ProcTextError::Malformed));
    CHECK(parse_loadavg("1.0 2.0") == std::unexpected(ProcTextError::Malformed));
    CHECK(parse_uptime("36365.04 1.0") == std::chrono::seconds(36'365));
    CHECK(parse_uptime("soon") == std::unexpected(ProcTextError::Malformed));
    CHECK(parse_uptime("") == std::unexpected(ProcTextError::Malformed));
}

TEST_CASE("memory: pressure with and without a full line") {
    const auto both = parse_pressure(
        "some avg10=1.50 avg60=0.14 avg300=0.40 total=1\n"
        "full avg10=0.20 avg60=0.00 avg300=0.00 total=0\n");
    REQUIRE(both.has_value());
    CHECK(both->some().avg10().get() == 150);
    REQUIRE(both->full().has_value());
    CHECK(both->full()->avg10().get() == 20);

    const auto only_some = parse_pressure("some avg10=0.00 avg60=0.00 avg300=0.00 total=0\n");
    REQUIRE(only_some.has_value());
    CHECK_FALSE(only_some->full().has_value());
    CHECK(parse_pressure("") == std::unexpected(ProcTextError::Malformed));
    CHECK(parse_pressure("some avg10=0.00\n") == std::unexpected(ProcTextError::Malformed));
}

TEST_CASE("memory: the temperature rounds to the nearest degree") {
    CHECK(format_millicelsius(*parse_millicelsius("61250\n")) == "61°C");
    CHECK(format_millicelsius(*parse_millicelsius("61500")) == "62°C");
    CHECK(format_millicelsius(*parse_millicelsius("-1500")) == "-2°C");
    CHECK(parse_millicelsius("hot") == std::unexpected(ProcTextError::Malformed));
}

} // namespace
} // namespace borba::core
