#include <catch2/catch_test_macros.hpp>

#include "borba/core/sockets.hpp"

namespace borba::core {
namespace {

constexpr std::string_view HEADER =
    "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout "
    "inode\n";
constexpr std::uint8_t LAST_KNOWN_STATE = 0x0C;
constexpr std::uint8_t FIRST_UNKNOWN_STATE = 0x0D;

SocketTable table(SocketProtocol protocol, std::string_view rows) {
    return parse_socket_table(std::string(HEADER) + std::string(rows), protocol);
}

TEST_CASE("sockets: an ipv4 listener and an established connection") {
    const SocketTable parsed = table(
        SocketProtocol::Tcp4,
        "   0: 0100007F:1F90 00000000:0000 0A 00000000:00000000 00:00000000 00000000  1000        "
        "0 4242 1 0 100 0 0 10 0\n"
        "   1: 0A00A8C0:C350 0101A8C0:01BB 01 00000000:00000000 02:000A7214 00000000     0        "
        "0 5151 2 0 21 4 0 -1\n");
    REQUIRE(parsed.entries().size() == 2);
    const SocketEntry& listener = parsed.entries().at(0);
    const SocketEntry& established = parsed.entries().at(1);
    CHECK(format_socket_address(listener.local()) == "127.0.0.1:8080");
    CHECK(format_socket_address(listener.remote()) == "0.0.0.0:0");
    CHECK(listener.state() == SocketState::Listen);
    CHECK(listener.uid().get() == 1'000);
    CHECK(format_socket_address(established.local()) == "192.168.0.10:50000");
    CHECK(format_socket_address(established.remote()) == "192.168.1.1:443");
    CHECK(established.state() == SocketState::Established);
    CHECK(established.inode() == 5'151);
    CHECK(parsed.skipped() == 0);
}

TEST_CASE("sockets: ipv6 words keep their order") {
    const SocketTable parsed = table(
        SocketProtocol::Tcp6,
        "   0: 00000000000000000000000001000000:0050 00000000000000000000000000000000:0000 0A "
        "00000000:00000000 00:00000000 00000000     0        0 77 1 0 100 0 0 10 0\n");
    REQUIRE(parsed.entries().size() == 1);
    CHECK(format_socket_address(parsed.entries().at(0).local()) == "[::1]:80");
    CHECK(format_socket_address(parsed.entries().at(0).remote()) == "[::]:0");
}

TEST_CASE("sockets: ipv6 addresses are compressed like the standard library does") {
    const SocketAddress mapped{
        Ipv6Address{{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 10, 0, 0, 1}}, 22};
    CHECK(format_socket_address(mapped) == "[::ffff:10.0.0.1]:22");
    const SocketAddress documentation{
        Ipv6Address{{0x20, 0x01, 0x0D, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}}, 443};
    CHECK(format_socket_address(documentation) == "[2001:db8::1]:443");
}

TEST_CASE("sockets: udp sockets without a peer read as unconnected") {
    const SocketTable parsed = table(
        SocketProtocol::Udp4,
        "  12: 00000000:0044 00000000:0000 07 00000000:00000000 00:00000000 00000000     0        "
        "0 900 2 0\n");
    REQUIRE(parsed.entries().size() == 1);
    CHECK(socket_state_name(parsed.entries().at(0).state()) == "UNCONN");
    CHECK(socket_protocol_label(parsed.entries().at(0).protocol()) == "udp");
}

TEST_CASE("sockets: malformed lines are counted, not dropped silently") {
    const SocketTable parsed = table(
        SocketProtocol::Tcp4,
        "garbage\n   0: ZZZZZZZZ:1F90 00000000:0000 0A 0:0 0:0 0 0 0 4242\n"
        "   1: 0100007F:1F90 00000000:0000 FF 0:0 0:0 0 0 0 4242\n\n");
    CHECK(parsed.entries().empty());
    CHECK(parsed.skipped() == 3);
}

TEST_CASE("sockets: every known state code has a name") {
    for (std::uint8_t code = 1; code <= LAST_KNOWN_STATE; ++code) {
        const auto state = socket_state_from_code(code);
        REQUIRE(state.has_value());
        CHECK_FALSE(socket_state_name(*state).empty());
    }
    CHECK(socket_state_from_code(0) == std::unexpected(UnknownSocketState{0}));
    CHECK(
        socket_state_from_code(FIRST_UNKNOWN_STATE) ==
        std::unexpected(UnknownSocketState{FIRST_UNKNOWN_STATE}));
}

TEST_CASE("sockets: socket links yield inodes and other links do not") {
    CHECK(parse_socket_link("socket:[12345]") == 12'345U);
    CHECK_FALSE(parse_socket_link("pipe:[12345]").has_value());
    CHECK_FALSE(parse_socket_link("/home/a/file").has_value());
    CHECK_FALSE(parse_socket_link("socket:[x]").has_value());
    CHECK_FALSE(parse_socket_link("socket:[12").has_value());
    CHECK_FALSE(parse_socket_link("anon_inode:[eventpoll]").has_value());
}

TEST_CASE("sockets: every protocol has a table file") {
    std::vector<std::string_view> names;
    for (const SocketProtocol protocol : ALL_SOCKET_PROTOCOLS) {
        names.push_back(socket_protocol_file(protocol));
    }
    CHECK(names == std::vector<std::string_view>{"tcp", "tcp6", "udp", "udp6"});
}

} // namespace
} // namespace borba::core
