#include <chrono>

#include <catch2/catch_test_macros.hpp>

#include "features/cgroups/cgroup.hpp"

namespace borba::core {
namespace {

using namespace std::chrono_literals;

TEST_CASE("cgroup: the kind comes from the suffix of the name") {
    CHECK(cgroup_kind_of("docker.service") == CgroupKind::Service);
    CHECK(cgroup_kind_of("app-chrome.scope") == CgroupKind::Scope);
    CHECK(cgroup_kind_of("system.slice") == CgroupKind::Slice);
    CHECK_FALSE(cgroup_kind_of("boot.mount").has_value());
    CHECK_FALSE(cgroup_kind_of("cgroup.procs").has_value());
    CHECK_FALSE(cgroup_kind_of(".service").has_value());
}

TEST_CASE("cgroup: kind names round trip") {
    for (const CgroupKind kind : {CgroupKind::Service, CgroupKind::Scope, CgroupKind::Slice}) {
        CHECK(cgroup_kind_from_name(cgroup_kind_name(kind)) == kind);
    }
    CHECK_FALSE(cgroup_kind_from_name("mount").has_value());
}

TEST_CASE("cgroup: cpu.stat gives the total CPU time in microseconds") {
    CHECK(parse_cpu_usage("usage_usec 9158441\nuser_usec 6597712\n") == 9'158'441);
    CHECK(parse_cpu_usage("user_usec 1\n") == std::unexpected(CgroupError::MissingField));
    CHECK(parse_cpu_usage("usage_usec\n") == std::unexpected(CgroupError::MissingField));
    CHECK(parse_cpu_usage("usage_usec many\n") == std::unexpected(CgroupError::InvalidNumber));
}

TEST_CASE("cgroup: a counter file holds one number") {
    CHECK(parse_counter("5341184\n") == 5'341'184);
    CHECK(parse_counter("\n") == std::unexpected(CgroupError::MissingField));
    CHECK(parse_counter("max\n") == std::unexpected(CgroupError::InvalidNumber));
}

TEST_CASE("cgroup: io.stat adds up every device") {
    const auto io = parse_io_stat(
        "253:0 rbytes=100 wbytes=10 rios=1 wios=2 dbytes=0 dios=0\n"
        "259:0 rbytes=200 wbytes=20 rios=3 wios=4 dbytes=0 dios=0\n");
    REQUIRE(io.has_value());
    CHECK(io->read == Bytes(300));
    CHECK(io->written == Bytes(30));
}

TEST_CASE("cgroup: no I/O at all is zero, a broken or overflowing counter is an error") {
    const auto none = parse_io_stat("");
    REQUIRE(none.has_value());
    CHECK(none->read == Bytes(0));
    CHECK(parse_io_stat("8:0 rbytes=x\n") == std::unexpected(CgroupError::InvalidNumber));
    CHECK(
        parse_io_stat("8:0 rbytes=18446744073709551615\n9:0 rbytes=1\n") ==
        std::unexpected(CgroupError::InvalidNumber));
}

TEST_CASE("cgroup: CPU use is microseconds per millisecond, so 1000 is one busy core") {
    CHECK(cgroup_permille(1'000'000, 1'500'000, 1'000ms) == Permille(500));
    CHECK(cgroup_permille(0, 2'000'000, 1'000ms) == Permille(2'000));
    CHECK(cgroup_permille(5, 5, 1'000ms) == Permille(0));
}

TEST_CASE("cgroup: no CPU use is told when time stood still or the counter went back") {
    CHECK_FALSE(cgroup_permille(0, 1, 0ms).has_value());
    CHECK_FALSE(cgroup_permille(10, 9, 1'000ms).has_value());
}

TEST_CASE("cgroup: systemd escapes in a directory name are decoded") {
    CHECK(
        unescape_unit_name(R"(app-brave\x2dbrowser@35c.service)") ==
        "app-brave-browser@35c.service");
    CHECK(unescape_unit_name("plain.service") == "plain.service");
    CHECK(unescape_unit_name(R"(bad\xZZ.service)") == R"(bad\xZZ.service)");
    CHECK(unescape_unit_name(R"(cut\x2)") == R"(cut\x2)");
}

} // namespace
} // namespace borba::core
