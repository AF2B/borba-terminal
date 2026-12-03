#include <chrono>
#include <fstream>
#include <sstream>
#include <thread>

#include <catch2/catch_test_macros.hpp>
#include <unistd.h>

#include "borba/app/worker.hpp"
#include "borba/core/process.hpp"

namespace borba::app {
namespace {

using namespace std::chrono_literals;

constexpr auto PATIENCE = 20s;
constexpr auto SHORT_WAIT = 2s;
constexpr std::uint64_t SAMPLER_INTERVAL_MS = 200;
constexpr std::size_t MAX_DRAINED = 10;

Settings sampler_settings() {
    Overrides overrides;
    overrides.interval_ms = SAMPLER_INTERVAL_MS;
    const auto settings = resolve_settings(FileConfig{}, overrides);
    REQUIRE(settings.has_value());
    return *settings;
}

WorkerEvent next(const Events& events) {
    auto event =
        events->receive_for(std::chrono::duration_cast<std::chrono::milliseconds>(PATIENCE));
    REQUIRE(event.has_value());
    return std::move(*event);
}

template <typename Wanted> Wanted expect_event(const Events& events) {
    WorkerEvent event = next(events);
    auto* wanted = std::get_if<Wanted>(&event);
    REQUIRE(wanted != nullptr);
    return std::move(*wanted);
}

TEST_CASE("worker: the queue hands events over in order and wakes the receiver") {
    EventQueue queue;
    int wakeups = 0;
    queue.set_wakeup([&wakeups] { ++wakeups; });

    CHECK_FALSE(queue.try_receive().has_value());
    CHECK(queue.send(event::Failure{"first"}));
    CHECK(queue.send(event::Failure{"second"}));
    CHECK(wakeups == 2);

    const auto first = queue.try_receive();
    REQUIRE(first.has_value());
    CHECK(std::get<event::Failure>(*first).reason == "first");
    const auto second = queue.receive_for(0ms);
    REQUIRE(second.has_value());
    CHECK(std::get<event::Failure>(*second).reason == "second");
}

TEST_CASE("worker: a closed queue refuses events and releases waiters") {
    EventQueue queue;
    queue.close();
    CHECK_FALSE(queue.send(event::Failure{"late"}));
    CHECK_FALSE(queue.receive_for(PATIENCE).has_value());
}

TEST_CASE("worker: the sampler streams models until its handle is dropped") {
    const Events events = std::make_shared<EventQueue>();
    {
        auto handle = spawn_sampler(sampler_settings(), events);
        REQUIRE(handle.has_value());
        for (int received = 0; received < 2; ++received) {
            const auto model = expect_event<event::Model>(events);
            CHECK_FALSE(model.model.processes.empty());
        }
    }
    std::size_t drained = 0;
    while (events->receive_for(200ms).has_value()) {
        ++drained;
        REQUIRE(drained < MAX_DRAINED);
    }
}

TEST_CASE("worker: the pacman report arrives as an event") {
    const Events events = std::make_shared<EventQueue>();
    REQUIRE(spawn_pacman(events, {}).has_value());
    (void)expect_event<event::Pacman>(events);
}

TEST_CASE("worker: every on-demand tab builds a report on this machine") {
    for (const tui::Tab tab : tui::ALL_TABS) {
        if (!tui::tab_is_report(tab)) {
            continue;
        }
        const auto report = build_report(tab);
        REQUIRE(report.has_value());
        CHECK_FALSE(report->lines.empty());
    }
    CHECK_FALSE(build_report(tui::Tab::Processes).has_value());
}

TEST_CASE("worker: process detail arrives as an overlay event") {
    const Events events = std::make_shared<EventQueue>();
    std::ifstream stat("/proc/self/stat");
    std::stringstream contents;
    contents << stat.rdbuf();
    const auto parsed = core::parse_process_stat(contents.str());
    REQUIRE(parsed.has_value());

    REQUIRE(spawn_detail(events, parsed->id(), "me").has_value());

    const auto overlay = expect_event<event::Overlay>(events);
    CHECK(overlay.title == "PROCESS · me");
    REQUIRE(overlay.result.has_value());
    CHECK(overlay.result->contains("Executable"));
    CHECK(overlay.result->contains("Descriptors"));
}

TEST_CASE("worker: an invalid unit name is reported as a failed outcome") {
    const Events events = std::make_shared<EventQueue>();
    REQUIRE(spawn_unit_action(events, "--bad", sources::UnitAction::Stop).has_value());
    const auto outcome = expect_event<event::Outcome>(events);
    REQUIRE_FALSE(outcome.result.has_value());
    CHECK(outcome.result.error().contains("stop --bad failed"));
}

TEST_CASE("worker: the journal of an invalid unit comes back as a failure message") {
    const Events events = std::make_shared<EventQueue>();
    REQUIRE(spawn_logs(events, "--bad").has_value());
    const auto logs = expect_event<event::Logs>(events);
    CHECK(logs.unit == "--bad");
    REQUIRE_FALSE(logs.result.has_value());
    CHECK(logs.result.error().contains("invalid unit name"));
}

} // namespace
} // namespace borba::app
