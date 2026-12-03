#include <catch2/catch_test_macros.hpp>
#include <unistd.h>

#include "borba/sources/files.hpp"
#include "borba/sources/identity.hpp"
#include "borba/sources/schedule.hpp"

#include "fixture.hpp"

namespace borba::sources {
namespace {

using testing::SleepingChild;

core::ProcessId identity_of(pid_t pid) {
    const auto identity = current_identity(core::Pid(static_cast<std::uint32_t>(pid)));
    REQUIRE(identity.has_value());
    return *identity;
}

core::ProcessSample sample_of(pid_t pid) {
    const auto text = read_text("/proc/" + std::to_string(pid) + "/stat");
    REQUIRE(text.has_value());
    auto sample = core::parse_process_stat(*text);
    REQUIRE(sample.has_value());
    return *sample;
}

TEST_CASE("schedule: lowering priority is allowed and visible in proc") {
    SleepingChild child;
    const core::ProcessId id = identity_of(child.pid());

    REQUIRE(set_nice(id, core::Nice::clamped(7)).has_value());

    CHECK(sample_of(child.pid()).nice().get() == 7);
}

TEST_CASE("schedule: affinity is applied to the process") {
    SleepingChild child;
    const core::ProcessId id = identity_of(child.pid());
    const std::array<std::size_t, 1> cpus = {0};

    const auto result = set_affinity(id, cpus);

    // A restricted cpuset (some containers) may refuse CPU 0; anything else must work.
    if (!result.has_value()) {
        CHECK(std::holds_alternative<schedule_error::Os>(result.error()));
        return;
    }
    const auto status = read_text("/proc/" + std::to_string(child.pid()) + "/status");
    REQUIRE(status.has_value());
    CHECK(status->find("Cpus_allowed_list:\t0\n") != std::string::npos);
}

TEST_CASE("schedule: empty and out-of-range cpu lists are rejected") {
    SleepingChild child;
    const core::ProcessId id = identity_of(child.pid());
    const std::array<std::size_t, 1> too_high = {MAX_CPU};

    CHECK(
        set_affinity(id, std::span<const std::size_t>{}) ==
        std::unexpected(ScheduleError{schedule_error::NoCpuSelected{}}));
    CHECK(
        set_affinity(id, too_high) ==
        std::unexpected(ScheduleError{schedule_error::CpuOutOfRange{MAX_CPU}}));
}

TEST_CASE("schedule: a reused pid is left alone") {
    SleepingChild child;
    const core::ProcessId real = identity_of(child.pid());
    const core::ProcessId impostor(real.pid(), core::StartTime(real.start_time().get() + 1));

    CHECK(
        set_nice(impostor, core::Nice::clamped(10)) ==
        std::unexpected(ScheduleError{schedule_error::NoSuchProcess{}}));
    CHECK(sample_of(child.pid()).nice().get() == 0);
}

TEST_CASE("schedule: pid zero and init are refused") {
    const core::ProcessId zero(core::Pid(0), core::StartTime(0));
    CHECK(
        set_nice(zero, core::Nice::clamped(1)) ==
        std::unexpected(ScheduleError{schedule_error::InvalidPid{core::Pid(0)}}));

    if (::geteuid() == 0) {
        SUCCEED("root may renice init");
        return;
    }
    CHECK(
        set_nice(identity_of(1), core::Nice::clamped(1)) ==
        std::unexpected(ScheduleError{schedule_error::NotPermitted{}}));
}

} // namespace
} // namespace borba::sources
