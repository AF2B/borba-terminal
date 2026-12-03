#include <algorithm>

#include <arpa/inet.h>
#include <catch2/catch_test_macros.hpp>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "borba/sources/connections.hpp"

namespace borba::sources {
namespace {

/// A TCP socket listening on a free port of the loopback interface, closed on scope exit.
class Listener {
public:
    Listener() {
        fd_ = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = 0;
        socklen_t length = sizeof(address);
        if (fd_ >= 0 && ::bind(fd_, reinterpret_cast<sockaddr*>(&address), length) == 0 && // NOLINT
            ::listen(fd_, 1) == 0 &&
            ::getsockname(fd_, reinterpret_cast<sockaddr*>(&address), &length) == 0) { // NOLINT
            port_ = ntohs(address.sin_port);
        }
    }
    Listener(const Listener&) = delete;
    Listener& operator=(const Listener&) = delete;
    Listener(Listener&&) = delete;
    Listener& operator=(Listener&&) = delete;
    ~Listener() {
        if (fd_ >= 0) {
            ::close(fd_);
        }
    }

    [[nodiscard]] std::uint16_t port() const noexcept {
        return port_;
    }

private:
    int fd_ = -1;
    std::uint16_t port_ = 0;
};

TEST_CASE("connections: a listener of this process is found with its owner") {
    const Listener listener;
    REQUIRE(listener.port() != 0);

    const auto report = collect_connections();

    REQUIRE(report.has_value());
    const auto found =
        std::ranges::find_if(report->connections(), [&listener](const Connection& item) {
            return item.entry().local().port == listener.port();
        });
    REQUIRE(found != report->connections().end());
    const core::Pid me(static_cast<std::uint32_t>(::getpid()));
    CHECK(std::ranges::any_of(found->owners(), [me](const SocketOwner& owner) {
        return owner.pid() == me;
    }));
    CHECK(core::socket_state_name(found->entry().state()) == "LISTEN");
}

TEST_CASE("connections: a missing proc net is an error") {
    const auto report = collect_connections_in("/nonexistent-proc");
    REQUIRE_FALSE(report.has_value());
    CHECK(std::holds_alternative<source_error::Io>(report.error()));
}

} // namespace
} // namespace borba::sources
