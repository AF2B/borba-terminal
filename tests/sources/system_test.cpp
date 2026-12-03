#include <algorithm>

#include <catch2/catch_test_macros.hpp>

#include "borba/sources/system.hpp"

#include "fixture.hpp"

namespace borba::sources {
namespace {

using testing::TempTree;

constexpr std::string_view STAT_LINE = "1 (a) S 0 1 1 0 -1 0 0 0 0 0 0 0 0 0 20 0 1 0 1 1 1 0";

TEST_CASE("system: collects the whole machine without a hard failure") {
    auto collector = SystemCollector::system();
    REQUIRE(collector.has_value());

    const auto snapshot = collector->collect();

    REQUIRE(snapshot.has_value());
    CHECK_FALSE(snapshot->processes.processes().empty());
    REQUIRE(snapshot->memory.has_value());
    CHECK(snapshot->memory->total().get() > 0);
    REQUIRE(snapshot->uptime.has_value());
    CHECK(snapshot->uptime->count() > 0);
    CHECK(snapshot->load.has_value());
}

TEST_CASE("system: the page size is a power of two") {
    const auto size = SystemCollector::page_size();
    REQUIRE(size.has_value());
    const auto parsed = core::parse_process_stat(STAT_LINE);
    REQUIRE(parsed.has_value());
    const auto bytes = size->bytes_in(parsed->resident_pages());
    REQUIRE(bytes.has_value());
    CHECK(std::has_single_bit(bytes->get()));
}

TEST_CASE("system: a missing sensor directory is reported") {
    const auto temperature = read_temperature("/nonexistent/hwmon");
    REQUIRE_FALSE(temperature.has_value());
    CHECK(std::holds_alternative<source_error::Io>(temperature.error()));
}

TEST_CASE("system: the best sensor wins and its reading is parsed") {
    const TempTree tree;
    tree.write("hwmon0/name", "acpitz\n");
    tree.write("hwmon0/temp1_input", "20000\n");
    tree.write("hwmon1/name", "coretemp\n");
    tree.write("hwmon1/temp1_input", "61250\n");
    tree.write("hwmon2/name", "nvme\n");
    tree.write("hwmon2/temp1_input", "99000\n");

    const auto temperature = read_temperature(tree.root().string());

    REQUIRE(temperature.has_value());
    CHECK(temperature->get() == 61'250);
}

TEST_CASE("system: a machine without a known sensor says so") {
    const TempTree tree;
    tree.write("hwmon0/name", "nvme\n");
    CHECK_FALSE(read_temperature(tree.root().string()).has_value());
}

} // namespace
} // namespace borba::sources
