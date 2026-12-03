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

} // namespace
} // namespace borba::app
