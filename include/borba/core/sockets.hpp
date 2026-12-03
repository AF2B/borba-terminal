/// @file
/// Open sockets: parsers for `/proc/net/{tcp,tcp6,udp,udp6}` and for the `socket:[inode]`
/// links in `/proc/[pid]/fd`, which together say which process owns which connection.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "borba/core/identity.hpp"

namespace borba::core {

/// Bytes in an IPv4 address.
inline constexpr std::size_t IPV4_OCTETS = 4;
/// Bytes in an IPv6 address.
inline constexpr std::size_t IPV6_OCTETS = 16;

/// An IPv4 address, four bytes in network order.
struct Ipv4Address {
    std::array<std::uint8_t, IPV4_OCTETS> octets;

    [[nodiscard]] constexpr bool operator==(const Ipv4Address&) const noexcept = default;
};

/// An IPv6 address, sixteen bytes in network order.
struct Ipv6Address {
    std::array<std::uint8_t, IPV6_OCTETS> octets;

    [[nodiscard]] constexpr bool operator==(const Ipv6Address&) const noexcept = default;
};

/// An address and a port.
struct SocketAddress {
    std::variant<Ipv4Address, Ipv6Address> ip;
    std::uint16_t port;

    [[nodiscard]] constexpr bool operator==(const SocketAddress&) const noexcept = default;
};

/// Formats an address the way `ss` does: `127.0.0.1:8080`, `[::1]:80`.
///
/// @param address the address to format
[[nodiscard]] std::string format_socket_address(const SocketAddress& address);

/// Transport protocol and address family of a socket table.
enum class SocketProtocol : std::uint8_t {
    Tcp4, ///< TCP over IPv4 (`/proc/net/tcp`)
    Tcp6, ///< TCP over IPv6 (`/proc/net/tcp6`)
    Udp4, ///< UDP over IPv4 (`/proc/net/udp`)
    Udp6, ///< UDP over IPv6 (`/proc/net/udp6`)
};

/// Every table, in the order they are listed.
inline constexpr std::array<SocketProtocol, 4> ALL_SOCKET_PROTOCOLS = {
    SocketProtocol::Tcp4,
    SocketProtocol::Tcp6,
    SocketProtocol::Udp4,
    SocketProtocol::Udp6,
};

/// Short name for tables on screen.
[[nodiscard]] std::string_view socket_protocol_label(SocketProtocol protocol) noexcept;

/// File under `/proc/net` that holds the table.
[[nodiscard]] std::string_view socket_protocol_file(SocketProtocol protocol) noexcept;

/// Connection state, the `st` column (the kernel's `TCP_*` states; UDP reuses two of them).
enum class SocketState : std::uint8_t {
    Established,    ///< connection established
    SynSent,        ///< connection request sent
    SynReceived,    ///< connection request received
    FinWait1,       ///< first half of an active close
    FinWait2,       ///< second half of an active close
    TimeWait,       ///< waiting out late packets after closing
    Close,          ///< closed; for UDP, a socket with no peer
    CloseWait,      ///< the peer closed; the local side has not yet
    LastAck,        ///< waiting for the last acknowledgement
    Listen,         ///< waiting for connections
    Closing,        ///< both sides closed at once
    NewSynReceived, ///< request received and tracked in the SYN queue
};

/// A state code that no `SocketState` recognizes.
struct UnknownSocketState {
    std::uint8_t code;

    [[nodiscard]] constexpr bool operator==(const UnknownSocketState&) const noexcept = default;
};

/// Parses the two-digit hexadecimal state code.
///
/// @param code the kernel's state number
/// @return the state, or `UnknownSocketState` when the code is not one of the kernel's states
[[nodiscard]] std::expected<SocketState, UnknownSocketState>
socket_state_from_code(std::uint8_t code) noexcept;

/// Name of a state as `ss` prints it.
[[nodiscard]] std::string_view socket_state_name(SocketState state) noexcept;

/// One line of a socket table.
class SocketEntry {
public:
    /// An entry from known values.
    ///
    /// @param protocol protocol and address family
    /// @param local local address and port
    /// @param remote remote address and port; all zeros when there is no peer
    /// @param state connection state
    /// @param uid owner of the socket, as the kernel records it
    /// @param inode inode that links the socket to the `socket:[inode]` entries in `/proc/[pid]/fd`
    SocketEntry(
        SocketProtocol protocol,
        SocketAddress local,
        SocketAddress remote,
        SocketState state,
        Uid uid,
        std::uint64_t inode)
        : protocol_(protocol)
        , local_(local)
        , remote_(remote)
        , state_(state)
        , uid_(uid)
        , inode_(inode) {}

    /// Protocol and address family.
    [[nodiscard]] SocketProtocol protocol() const noexcept {
        return protocol_;
    }

    /// Local address and port.
    [[nodiscard]] const SocketAddress& local() const noexcept {
        return local_;
    }

    /// Remote address and port; all zeros when there is no peer.
    [[nodiscard]] const SocketAddress& remote() const noexcept {
        return remote_;
    }

    /// Connection state.
    [[nodiscard]] SocketState state() const noexcept {
        return state_;
    }

    /// Owner of the socket, as the kernel records it.
    [[nodiscard]] Uid uid() const noexcept {
        return uid_;
    }

    /// Inode that links the socket to the `socket:[inode]` entries in `/proc/[pid]/fd`.
    [[nodiscard]] std::uint64_t inode() const noexcept {
        return inode_;
    }

    [[nodiscard]] bool operator==(const SocketEntry&) const noexcept = default;

private:
    SocketProtocol protocol_;
    SocketAddress local_;
    SocketAddress remote_;
    SocketState state_;
    Uid uid_;
    std::uint64_t inode_;
};

/// The parsed contents of one socket table.
class SocketTable {
public:
    /// A table from known entries.
    ///
    /// @param entries the sockets, in file order
    /// @param skipped lines that were not understood
    SocketTable(std::vector<SocketEntry> entries, std::size_t skipped)
        : entries_(std::move(entries))
        , skipped_(skipped) {}

    /// The sockets, in file order.
    [[nodiscard]] const std::vector<SocketEntry>& entries() const noexcept {
        return entries_;
    }

    /// Lines that were not understood, counted instead of dropped silently.
    [[nodiscard]] std::size_t skipped() const noexcept {
        return skipped_;
    }

private:
    std::vector<SocketEntry> entries_;
    std::size_t skipped_;
};

/// Parses one of `/proc/net/{tcp,tcp6,udp,udp6}`.
///
/// @param text full contents of the file, header line included
/// @param protocol which table the text came from; decides the address width
[[nodiscard]] SocketTable parse_socket_table(std::string_view text, SocketProtocol protocol);

/// The inode in a `/proc/[pid]/fd` link such as `socket:[12345]`.
///
/// @param link target of the symbolic link
/// @return the inode, or `std::nullopt` when the link is not a socket (a file, a pipe, ...)
[[nodiscard]] std::optional<std::uint64_t> parse_socket_link(std::string_view link) noexcept;

} // namespace borba::core
