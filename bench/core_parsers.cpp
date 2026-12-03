/// Cost of the hot parsers: run with `make bench`.

#include <format>
#include <string>
#include <vector>

#include <catch2/benchmark/catch_benchmark.hpp>
#include <catch2/catch_test_macros.hpp>

#include "borba/core/cpu.hpp"
#include "borba/core/memory.hpp"
#include "borba/core/process.hpp"
#include "borba/core/services.hpp"
#include "borba/core/tree.hpp"

namespace borba::core {
namespace {

constexpr std::string_view STAT_LINE =
    "5120 (compiler) R 2051 5120 2051 34817 5120 4194560 98765 0 12 0 6420 311 0 0 20 0 12 0 "
    "4012345 1030000000 251000 18446744073709551615 1 1 0 0 0 0 0 4096 17 3 0 0 0 0 0 0 0 0 0 0 "
    "0 0 0";
constexpr std::string_view MEMINFO =
    "MemTotal: 16215896 kB\nMemFree: 665168 kB\nMemAvailable: 4123708 kB\nBuffers: 16 kB\n"
    "Cached: 4236676 kB\nSwapTotal: 16215036 kB\nSwapFree: 8657452 kB\n";
constexpr std::uint32_t PROCESS_COUNT = 400;
constexpr std::uint32_t PARENT_DIVISOR = 3;
constexpr std::uint32_t CORE_COUNT = 12;
constexpr std::uint32_t UNIT_COUNT = 120;

std::string cpu_stat_text() {
    std::string text = "cpu  4705 150 3407 8750 120 30 50 0 0 0\n";
    for (std::uint32_t core = 0; core < CORE_COUNT; ++core) {
        text += std::format("cpu{} 392 12 283 729 10 2 4 0 0 0\n", core);
    }
    text += "intr 1234567 0 0 0\nctxt 99999\nbtime 1700000000\n";
    return text;
}

std::string unit_text() {
    std::string text;
    for (std::uint32_t unit = 0; unit < UNIT_COUNT; ++unit) {
        text += std::format(
            "service-{0}.service loaded active running Description of service {0}\n", unit);
    }
    return text;
}

TEST_CASE("parsers", "[!benchmark]") {
    const std::string cpu = cpu_stat_text();
    const std::string units = unit_text();
    std::vector<PidLink> links;
    for (std::uint32_t pid = 1; pid <= PROCESS_COUNT; ++pid) {
        links.push_back(PidLink{Pid(pid), Pid(pid / PARENT_DIVISOR)});
    }

    BENCHMARK("parse_process_stat") {
        return parse_process_stat(STAT_LINE);
    };
    BENCHMARK("parse_cpu_stat_12_cores") {
        return parse_cpu_stat(cpu);
    };
    BENCHMARK("parse_meminfo") {
        return parse_meminfo(MEMINFO);
    };
    BENCHMARK("parse_systemctl_units_120") {
        return parse_systemctl_units(units);
    };
    BENCHMARK("order_as_tree_400") {
        return order_as_tree(links);
    };
}

} // namespace
} // namespace borba::core
