#include <algorithm>
#include <chrono>
#include <thread>

#include <catch2/catch_test_macros.hpp>
#include <unistd.h>

#include "borba/app/model_builder.hpp"

namespace borba::app {
namespace {

constexpr std::size_t TEST_HISTORY = 8;
constexpr std::uint64_t BUSY_THRESHOLD_PERMILLE = 100;
constexpr std::uint64_t FULL_PERMILLE = 1'000;
constexpr auto SPIN_TIME = std::chrono::milliseconds(600);
constexpr auto SETTLE_TIME = std::chrono::milliseconds(300);
constexpr std::string_view TEST_KERNEL = "7.2.11-test";

sources::SystemCollector collector() {
    auto system = sources::SystemCollector::system();
    REQUIRE(system.has_value());
    return std::move(*system);
}

ModelBuilder builder() {
    const auto page_size = sources::SystemCollector::page_size();
    REQUIRE(page_size.has_value());
    return ModelBuilder(TEST_HISTORY, *page_size, std::string(TEST_KERNEL));
}

sources::SystemSnapshot sample(sources::SystemCollector& system) {
    auto snapshot = system.collect();
    REQUIRE(snapshot.has_value());
    return std::move(*snapshot);
}

TEST_CASE("model builder: the first sample reads zero usage but has everything else") {
    auto system = collector();
    auto models = builder();

    const tui::Model model = models.build(sample(system));

    CHECK_FALSE(model.processes.empty());
    CHECK(std::ranges::all_of(model.cores, [](core::Permille usage) { return usage.get() == 0; }));
    CHECK(std::ranges::all_of(model.processes, [](const tui::ProcessRow& row) {
        return row.cpu.get() == 0;
    }));
    CHECK(model.memory.has_value());
    CHECK(model.kernel_release == TEST_KERNEL);
}

TEST_CASE("model builder: the second sample measures a busy loop and bounds the histories") {
    auto system = collector();
    auto models = builder();
    const auto own = static_cast<std::uint32_t>(::getpid());
    (void)models.build(sample(system));

    std::thread spinner([] {
        const auto end = std::chrono::steady_clock::now() + SPIN_TIME;
        std::uint64_t counter = 0;
        while (std::chrono::steady_clock::now() < end) {
            counter = counter + 1;
            asm volatile("" : "+r"(counter));
        }
    });
    std::this_thread::sleep_for(SETTLE_TIME);
    const tui::Model model = models.build(sample(system));
    spinner.join();

    const auto me = std::ranges::find_if(
        model.processes, [own](const tui::ProcessRow& row) { return row.pid.get() == own; });
    REQUIRE(me != model.processes.end());
    CHECK(me->cpu.get() > BUSY_THRESHOLD_PERMILLE);
    CHECK(me->memory.get() > 0);
    CHECK(std::ranges::any_of(model.cores, [](core::Permille usage) { return usage.get() > 0; }));
    CHECK(model.cpu_history.values().size() <= TEST_HISTORY);
    CHECK(model.cpu_history.values().size() >= 2);
    CHECK(model.cpu_history.latest().value_or(0) <= FULL_PERMILLE);
}

TEST_CASE("model builder: services are passed through") {
    auto system = collector();
    auto models = builder();
    models.set_services(std::unexpected(std::string("no systemd")));
    const tui::Model model = models.build(sample(system));
    REQUIRE_FALSE(model.services.has_value());
    CHECK(model.services.error() == "no systemd");
}

TEST_CASE("model builder: services say they are not loaded before the first list") {
    auto system = collector();
    auto models = builder();
    const tui::Model model = models.build(sample(system));
    REQUIRE_FALSE(model.services.has_value());
    CHECK(model.services.error().contains("not loaded"));
}

sources::CgroupCounters counters(
    std::string path,
    core::CgroupKind kind,
    std::uint64_t cpu_usec,
    std::uint64_t read_bytes,
    std::uint64_t written_bytes) {
    sources::CgroupCounters cgroup;
    cgroup.name = path;
    cgroup.path = std::move(path);
    cgroup.kind = kind;
    cgroup.cpu_usec = cpu_usec;
    cgroup.memory = core::Bytes(4'096);
    cgroup.io = core::CgroupIo{core::Bytes(read_bytes), core::Bytes(written_bytes)};
    cgroup.processes = 3;
    return cgroup;
}

TEST_CASE("model builder: a service's CPU and I/O come from two readings of its cgroup") {
    auto system = collector();
    auto models = builder();
    auto first = sample(system);
    first.cgroups = std::vector<sources::CgroupCounters>{
        counters("a.service", core::CgroupKind::Service, 1'000'000, 1'000, 0)};
    auto second = sample(system);
    second.taken_at = first.taken_at + std::chrono::seconds(2);
    second.cgroups = std::vector<sources::CgroupCounters>{
        counters("a.service", core::CgroupKind::Service, 2'000'000, 5'000, 2'000)};

    const tui::Model before = models.build(first);
    const tui::Model after = models.build(second);

    REQUIRE(before.cgroups.size() == 1);
    CHECK_FALSE(before.cgroups.front().cpu.has_value());
    CHECK_FALSE(before.cgroups.front().read.has_value());
    REQUIRE(after.cgroups.size() == 1);
    const tui::CgroupRow& row = after.cgroups.front();
    CHECK(row.kind == core::CgroupKind::Service);
    CHECK(row.cpu == core::Permille(500)); // one second of CPU in two: half a core
    CHECK(row.read == core::BytesPerSecond(2'000));
    CHECK(row.written == core::BytesPerSecond(1'000));
    CHECK(row.memory == core::Bytes(4'096));
    CHECK(row.processes == 3);
}

TEST_CASE("model builder: a cgroup that was not there before has no rate yet") {
    auto system = collector();
    auto models = builder();
    auto first = sample(system);
    first.cgroups = std::vector<sources::CgroupCounters>{};
    auto second = sample(system);
    second.taken_at = first.taken_at + std::chrono::seconds(1);
    second.cgroups = std::vector<sources::CgroupCounters>{
        counters("new.scope", core::CgroupKind::Scope, 9, 0, 0)};
    (void)models.build(first);

    const tui::Model after = models.build(second);

    REQUIRE(after.cgroups.size() == 1);
    CHECK_FALSE(after.cgroups.front().cpu.has_value());
}

TEST_CASE("model builder: without cgroup v2 the table is empty") {
    auto system = collector();
    auto models = builder();
    auto only = sample(system);
    only.cgroups = std::unexpected(sources::parse_error("/sys/fs/cgroup", "not cgroup v2"));

    CHECK(models.build(only).cgroups.empty());
}

} // namespace
} // namespace borba::app
