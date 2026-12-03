#include <catch2/benchmark/catch_benchmark.hpp>
#include <catch2/catch_test_macros.hpp>

#include "borba/sources/proc.hpp"
#include "borba/sources/system.hpp"

namespace borba::sources {
namespace {

TEST_CASE("collect", "[!benchmark]") {
    auto processes = ProcCollector::system();
    REQUIRE(processes.has_value());
    // The first read fills the per-process cache, like the second sample of a real run.
    REQUIRE(processes->collect().has_value());

    BENCHMARK("collect_processes_warm") {
        return processes->collect();
    };

    auto system = SystemCollector::system();
    REQUIRE(system.has_value());
    REQUIRE(system->collect().has_value());

    BENCHMARK("collect_system_warm") {
        return system->collect();
    };
}

} // namespace
} // namespace borba::sources
