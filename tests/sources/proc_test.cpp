#include <algorithm>

#include <catch2/catch_test_macros.hpp>
#include <unistd.h>

#include "borba/sources/proc.hpp"

#include "fixture.hpp"

namespace borba::sources {
namespace {

using testing::TempTree;

constexpr std::string_view CPU_FIXTURE = "cpu  100 5 50 800 20 3 2 1 0 0\n"
                                         "cpu0 50 2 25 400 10 1 1 0 0 0\n"
                                         "cpu1 50 3 25 400 10 2 1 1 0 0\n"
                                         "intr 12345 1 2\n";
constexpr std::string_view VALID_STAT =
    "10 (init) S 0 1 1 0 -1 4194560 0 0 0 0 7 3 0 0 20 0 2 0 1 100 50 18446744073709551615";

TEST_CASE("proc: collects valid processes and cpu") {
    const TempTree tree;
    tree.write("stat", CPU_FIXTURE);
    tree.write("10/stat", VALID_STAT);
    tree.write("20/stat", "20 (sh)" + std::string(VALID_STAT.substr(VALID_STAT.find(')') + 1)));

    ProcCollector collector(tree.root());
    const auto snapshot = collector.collect();

    REQUIRE(snapshot.has_value());
    std::vector<std::uint32_t> pids;
    for (const ProcessRecord& record : snapshot->processes()) {
        pids.push_back(record.sample().pid().get());
    }
    std::ranges::sort(pids);
    CHECK(pids == std::vector<std::uint32_t>{10, 20});
    CHECK(snapshot->cpu().cores().size() == 2);
    CHECK(snapshot->vanished() == 0);
    CHECK(snapshot->failures().empty());
}

TEST_CASE("proc: non-numeric entries are ignored") {
    const TempTree tree;
    tree.write("stat", CPU_FIXTURE);
    tree.write("10/stat", VALID_STAT);
    tree.write("self/stat", "garbage");
    tree.write("thread-self/stat", "garbage");
    tree.write("uptime", "1.0 1.0");

    ProcCollector collector(tree.root());
    const auto snapshot = collector.collect();

    REQUIRE(snapshot.has_value());
    CHECK(snapshot->processes().size() == 1);
    CHECK(snapshot->failures().empty());
}

TEST_CASE("proc: a process without a stat file counts as vanished") {
    const TempTree tree;
    tree.write("stat", CPU_FIXTURE);
    tree.write("10/stat", VALID_STAT);
    tree.directory("11");

    ProcCollector collector(tree.root());
    const auto snapshot = collector.collect();

    REQUIRE(snapshot.has_value());
    CHECK(snapshot->processes().size() == 1);
    CHECK(snapshot->vanished() == 1);
    CHECK(snapshot->failures().empty());
}

TEST_CASE("proc: a malformed process is reported, not dropped") {
    const TempTree tree;
    tree.write("stat", CPU_FIXTURE);
    tree.write("10/stat", VALID_STAT);
    tree.write("12/stat", "12 (broken) S 0 1");

    ProcCollector collector(tree.root());
    const auto snapshot = collector.collect();

    REQUIRE(snapshot.has_value());
    CHECK(snapshot->processes().size() == 1);
    REQUIRE(snapshot->failures().size() == 1);
    CHECK(snapshot->failures().at(0).pid() == core::Pid(12));
    CHECK(std::holds_alternative<process_failure::Parse>(snapshot->failures().at(0).cause()));
}

TEST_CASE("proc: a command name cut inside a multibyte character is still listed") {
    const TempTree tree;
    tree.write("stat", CPU_FIXTURE);
    // The kernel keeps 15 bytes of `comm`; here the 2-byte "ã" (0xC3 0xA3) lost its tail.
    tree.write("42/stat", "42 (a\xC3) S 0 1 1 0 -1 0 0 0 0 0 7 3 0 0 20 0 2 0 1 100 50\n");

    ProcCollector collector(tree.root());
    const auto snapshot = collector.collect();

    REQUIRE(snapshot.has_value());
    CHECK(snapshot->failures().empty());
    REQUIRE(snapshot->processes().size() == 1);
    CHECK(snapshot->processes().at(0).sample().comm() == "a\xEF\xBF\xBD");
}

TEST_CASE("proc: the collector remembers the process count across calls") {
    const TempTree tree;
    tree.write("stat", CPU_FIXTURE);
    tree.write("10/stat", VALID_STAT);
    ProcCollector collector(tree.root());

    const auto first = collector.collect();
    const auto second = collector.collect();

    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(first->processes().size() == 1);
    CHECK(second->processes().size() == 1);
    CHECK(collector.process_hint() == 1);
}

TEST_CASE("proc: a missing root is a hard error") {
    const TempTree tree;
    ProcCollector collector(tree.root() / "nope");
    const auto snapshot = collector.collect();
    REQUIRE_FALSE(snapshot.has_value());
    CHECK(std::holds_alternative<source_error::Io>(snapshot.error()));
}

TEST_CASE("proc: a malformed cpu stat is a hard error") {
    const TempTree tree;
    tree.write("stat", "intr 1\n");
    ProcCollector collector(tree.root());
    const auto snapshot = collector.collect();
    REQUIRE_FALSE(snapshot.has_value());
    CHECK(
        snapshot.error() ==
        SourceError{source_error::CpuStat{core::CpuStatError::MissingAggregate}});
}

constexpr std::uint32_t MANY_PROCESSES = 600;
constexpr std::uint32_t CHANGED_PID = 7;

std::string stat_of(std::uint32_t pid, std::uint32_t user_ticks) {
    return std::to_string(pid) + " (task) S 0 1 1 0 -1 4194560 0 0 0 0 " +
           std::to_string(user_ticks) + " 3 0 0 20 0 2 0 1 100 50 18446744073709551615";
}

std::vector<std::uint32_t> sorted_pids(const Snapshot& snapshot) {
    std::vector<std::uint32_t> pids;
    for (const ProcessRecord& record : snapshot.processes()) {
        pids.push_back(record.sample().pid().get());
    }
    std::ranges::sort(pids);
    return pids;
}

TEST_CASE("proc: many processes are read in parallel and none is lost or repeated") {
    const TempTree tree;
    tree.write("stat", CPU_FIXTURE);
    std::vector<std::uint32_t> expected;
    for (std::uint32_t pid = 1; pid <= MANY_PROCESSES; ++pid) {
        tree.write(std::to_string(pid) + "/stat", stat_of(pid, pid));
        expected.push_back(pid);
    }

    ProcCollector collector(tree.root());
    const auto first = collector.collect();
    const auto second = collector.collect();

    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(sorted_pids(*first) == expected);
    CHECK(sorted_pids(*second) == expected);
    CHECK(first->failures().empty());
    CHECK(second->vanished() == 0);
}

TEST_CASE("proc: a process whose stat is unchanged is reused, and a changed one is read again") {
    const TempTree tree;
    tree.write("stat", CPU_FIXTURE);
    for (std::uint32_t pid = 1; pid <= MANY_PROCESSES; ++pid) {
        tree.write(std::to_string(pid) + "/stat", stat_of(pid, 1));
    }
    ProcCollector collector(tree.root());
    REQUIRE(collector.collect().has_value());

    tree.write(std::to_string(CHANGED_PID) + "/stat", stat_of(CHANGED_PID, 99));
    const auto next = collector.collect();

    REQUIRE(next.has_value());
    for (const ProcessRecord& record : next->processes()) {
        const std::uint64_t expected_ticks =
            record.sample().pid().get() == CHANGED_PID ? 99 + 3 : 1 + 3;
        CHECK(record.sample().cpu_ticks().get() == expected_ticks);
    }
}

TEST_CASE("proc: a process that exits between scans is forgotten") {
    const TempTree tree;
    tree.write("stat", CPU_FIXTURE);
    tree.write("10/stat", VALID_STAT);
    tree.write("20/stat", stat_of(20, 1));
    ProcCollector collector(tree.root());
    REQUIRE(collector.collect().has_value());

    std::filesystem::remove_all(tree.root() / "20");
    const auto next = collector.collect();

    REQUIRE(next.has_value());
    CHECK(sorted_pids(*next) == std::vector<std::uint32_t>{10});
}

TEST_CASE("proc: the real /proc contains this process") {
    auto collector = ProcCollector::system();
    REQUIRE(collector.has_value());
    const auto snapshot = collector->collect();
    REQUIRE(snapshot.has_value());

    const core::Pid own(static_cast<std::uint32_t>(::getpid()));
    const auto found =
        std::ranges::find_if(snapshot->processes(), [own](const ProcessRecord& record) {
            return record.sample().pid() == own;
        });
    REQUIRE(found != snapshot->processes().end());
    CHECK(found->sample().threads().get() >= 1);
    CHECK_FALSE(found->sample().comm().empty());
    CHECK_FALSE(snapshot->cpu().cores().empty());
}

} // namespace
} // namespace borba::sources
