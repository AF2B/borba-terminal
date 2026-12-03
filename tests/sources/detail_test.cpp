#include <algorithm>

#include <arpa/inet.h>
#include <catch2/catch_test_macros.hpp>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "borba/sources/detail.hpp"
#include "borba/sources/identity.hpp"

namespace borba::sources {
namespace {

core::ProcessId own_id() {
    const auto identity = current_identity(core::Pid(static_cast<std::uint32_t>(::getpid())));
    REQUIRE(identity.has_value());
    return *identity;
}

TEST_CASE("detail: this process reports its executable, files and limits") {
    const int listener = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t length = sizeof(address);
    REQUIRE(::bind(listener, reinterpret_cast<sockaddr*>(&address), length) == 0); // NOLINT
    REQUIRE(::listen(listener, 1) == 0);
    REQUIRE(::getsockname(listener, reinterpret_cast<sockaddr*>(&address), &length) == 0); // NOLINT
    const std::uint16_t port = ntohs(address.sin_port);

    const auto detail = process_detail(own_id());

    REQUIRE(detail.has_value());
    REQUIRE(detail->exe.has_value());
    CHECK(detail->exe->find("borba_sources_tests") != std::string::npos);
    REQUIRE(detail->cwd.has_value());
    CHECK(detail->cwd->starts_with('/'));
    REQUIRE(detail->descriptors.has_value());
    CHECK(std::ranges::any_of(*detail->descriptors, [](const OpenDescriptor& item) {
        return std::holds_alternative<core::fd_kind::Socket>(item.kind());
    }));
    CHECK(std::ranges::any_of(detail->sockets, [port](const core::SocketEntry& socket) {
        return socket.local().port == port;
    }));
    REQUIRE(detail->limits.has_value());
    CHECK(std::ranges::any_of(*detail->limits, [](const core::Limit& limit) {
        return limit.name == "Max open files";
    }));
    REQUIRE(detail->resident.has_value());
    CHECK(detail->resident->get() > 0);
    REQUIRE(detail->peak_resident.has_value());
    CHECK(*detail->peak_resident >= *detail->resident);
    ::close(listener);
}

TEST_CASE("detail: the printable form hides paths") {
    const auto detail = process_detail(own_id());
    REQUIRE(detail.has_value());
    REQUIRE(detail->cwd.has_value());

    const std::string printed = detail->redacted();

    CHECK(printed.find(*detail->cwd) == std::string::npos);
    CHECK(printed.find("<redacted>") != std::string::npos);
    REQUIRE(detail->descriptors.has_value());
    REQUIRE_FALSE(detail->descriptors->empty());
    CHECK(detail->descriptors->front().redacted().find("<redacted>") != std::string::npos);
}

TEST_CASE("detail: a reused pid is refused") {
    const core::ProcessId real = own_id();
    const core::ProcessId impostor(real.pid(), core::StartTime(real.start_time().get() + 1));
    const auto detail = process_detail(impostor);
    REQUIRE_FALSE(detail.has_value());
    CHECK(detail.error() == SourceError{source_error::ProcessGone{real.pid()}});
}

TEST_CASE("detail: another user's process reports unreadable parts, not a failure") {
    const auto init = current_identity(core::Pid(1));
    REQUIRE(init.has_value());
    const auto detail = process_detail(*init);
    REQUIRE(detail.has_value());
    // pid 1 belongs to root: descriptors and exe are unreadable for a normal user.
    if (::geteuid() != 0) {
        CHECK_FALSE(detail->descriptors.has_value());
        CHECK(detail->sockets.empty());
    }
}

} // namespace
} // namespace borba::sources
