#include <catch2/catch_test_macros.hpp>
#include <sys/wait.h>
#include <unistd.h>

#include "borba/sources/identity.hpp"
#include "borba/sources/signal.hpp"

#include "fixture.hpp"

namespace borba::sources {
namespace {

using testing::SleepingChild;

core::ProcessId identity_of(pid_t pid) {
    const auto identity = current_identity(core::Pid(static_cast<std::uint32_t>(pid)));
    REQUIRE(identity.has_value());
    return *identity;
}

TEST_CASE("signal: pid zero is rejected") {
    const core::ProcessId id(core::Pid(0), core::StartTime(0));
    CHECK(
        send_signal(id, Signal::Terminate) ==
        std::unexpected(SignalError{signal_error::InvalidPid{core::Pid(0)}}));
}

TEST_CASE("signal: init belongs to root") {
    if (::geteuid() == 0) {
        SUCCEED("root may signal init");
        return;
    }
    CHECK(
        send_signal(identity_of(1), Signal::Hangup) ==
        std::unexpected(SignalError{signal_error::NotPermitted{}}));
}

TEST_CASE("signal: terminates a child and then reports it gone") {
    SleepingChild child;
    const core::ProcessId id = identity_of(child.pid());

    CHECK(send_signal(id, Signal::Terminate).has_value());
    const int status = child.wait();

    CHECK(WIFSIGNALED(status));
    CHECK(
        send_signal(id, Signal::Terminate) ==
        std::unexpected(SignalError{signal_error::NoSuchProcess{}}));
}

TEST_CASE("signal: a reused pid is never signalled") {
    SleepingChild child;
    const core::ProcessId real = identity_of(child.pid());
    const core::ProcessId impostor(real.pid(), core::StartTime(real.start_time().get() + 1));

    CHECK(
        send_signal(impostor, Signal::Kill) ==
        std::unexpected(SignalError{signal_error::NoSuchProcess{}}));
    CHECK(child.alive());
}

TEST_CASE("signal: names match kill -l") {
    CHECK(signal_name(Signal::Kill) == "SIGKILL");
    CHECK(signal_name(Signal::Terminate) == "SIGTERM");
    CHECK(signal_name(Signal::Hangup) == "SIGHUP");
}

} // namespace
} // namespace borba::sources
