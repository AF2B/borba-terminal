#include "borba/core/sockets.hpp"

#include <algorithm>
#include <bit>
#include <format>
#include <utility>

#include "borba/core/text.hpp"

namespace borba::core {

namespace {

constexpr std::size_t HEADER_LINES = 1;
constexpr std::size_t LOCAL_INDEX = 1;
constexpr std::size_t REMOTE_INDEX = 2;
constexpr std::size_t STATE_INDEX = 3;
constexpr std::size_t UID_INDEX = 7;
constexpr std::size_t INODE_INDEX = 9;
constexpr std::size_t MIN_FIELDS = 10;
constexpr char ADDRESS_SEPARATOR = ':';
constexpr int HEX_RADIX = 16;
constexpr std::size_t IPV4_HEX_DIGITS = 8;
constexpr std::size_t IPV6_HEX_DIGITS = 32;
constexpr std::size_t WORD_HEX_DIGITS = 8;
constexpr std::size_t IPV6_WORDS = IPV6_HEX_DIGITS / WORD_HEX_DIGITS;
constexpr std::size_t BYTES_PER_WORD = 4;
constexpr std::size_t IPV6_SEGMENTS = 8;
constexpr std::string_view SOCKET_LINK_PREFIX = "socket:[";
constexpr std::string_view SOCKET_LINK_SUFFIX = "]";
constexpr std::uint8_t CODE_ESTABLISHED = 0x01;
constexpr std::uint8_t CODE_SYN_SENT = 0x02;
constexpr std::uint8_t CODE_SYN_RECEIVED = 0x03;
constexpr std::uint8_t CODE_FIN_WAIT1 = 0x04;
constexpr std::uint8_t CODE_FIN_WAIT2 = 0x05;
constexpr std::uint8_t CODE_TIME_WAIT = 0x06;
constexpr std::uint8_t CODE_CLOSE = 0x07;
constexpr std::uint8_t CODE_CLOSE_WAIT = 0x08;
constexpr std::uint8_t CODE_LAST_ACK = 0x09;
constexpr std::uint8_t CODE_LISTEN = 0x0A;
constexpr std::uint8_t CODE_CLOSING = 0x0B;
constexpr std::uint8_t CODE_NEW_SYN_RECEIVED = 0x0C;
constexpr std::size_t MIN_COMPRESSIBLE_RUN = 2;
constexpr std::size_t MAPPED_PREFIX_SEGMENTS = 5;
constexpr std::uint16_t MAPPED_MARKER = 0xFFFF;
constexpr unsigned BITS_PER_BYTE = 8;
constexpr std::size_t BYTES_PER_SEGMENT = 2;

bool is_ipv6(SocketProtocol protocol) noexcept {
    switch (protocol) {
    case SocketProtocol::Tcp6:
    case SocketProtocol::Udp6:
        return true;
    case SocketProtocol::Tcp4:
    case SocketProtocol::Udp4:
        return false;
    }
    std::unreachable();
}

/// A 32-bit word as the kernel prints it (host byte order) back into memory order.
std::optional<std::array<std::uint8_t, BYTES_PER_WORD>> word_bytes(std::string_view hex) {
    const auto word = parse_number<std::uint32_t>(hex, HEX_RADIX);
    if (!word.has_value()) {
        return std::nullopt;
    }
    return std::bit_cast<std::array<std::uint8_t, BYTES_PER_WORD>>(*word);
}

std::optional<Ipv4Address> parse_ipv4(std::string_view hex) {
    if (hex.size() != IPV4_HEX_DIGITS) {
        return std::nullopt;
    }
    const auto bytes = word_bytes(hex);
    if (!bytes.has_value()) {
        return std::nullopt;
    }
    return Ipv4Address{*bytes};
}

std::optional<Ipv6Address> parse_ipv6(std::string_view hex) {
    if (hex.size() != IPV6_HEX_DIGITS) {
        return std::nullopt;
    }
    Ipv6Address address{};
    for (std::size_t word = 0; word < IPV6_WORDS; ++word) {
        const auto bytes = word_bytes(hex.substr(word * WORD_HEX_DIGITS, WORD_HEX_DIGITS));
        if (!bytes.has_value()) {
            return std::nullopt;
        }
        for (std::size_t offset = 0; offset < BYTES_PER_WORD; ++offset) {
            address.octets[(word * BYTES_PER_WORD) + offset] = (*bytes)[offset];
        }
    }
    return address;
}

/// `ADDRESS:PORT` with the address as the kernel prints it: each 32-bit word in host byte order.
std::optional<SocketAddress> parse_address(std::string_view token, SocketProtocol protocol) {
    const auto pair = split_once(token, ADDRESS_SEPARATOR);
    if (!pair.has_value()) {
        return std::nullopt;
    }
    const auto port = parse_number<std::uint16_t>(pair->second, HEX_RADIX);
    if (!port.has_value()) {
        return std::nullopt;
    }
    if (is_ipv6(protocol)) {
        const auto ip = parse_ipv6(pair->first);
        return ip.has_value() ? std::optional<SocketAddress>(SocketAddress{*ip, *port})
                              : std::nullopt;
    }
    const auto ip = parse_ipv4(pair->first);
    return ip.has_value() ? std::optional<SocketAddress>(SocketAddress{*ip, *port}) : std::nullopt;
}

std::optional<SocketEntry> parse_line(std::string_view line, SocketProtocol protocol) {
    std::array<std::string_view, MIN_FIELDS> fields{};
    Tokens tokens(line);
    for (std::string_view& field : fields) {
        const auto token = tokens.next();
        if (!token.has_value()) {
            return std::nullopt;
        }
        field = *token;
    }

    const auto state_code = parse_number<std::uint8_t>(fields[STATE_INDEX], HEX_RADIX);
    const auto local = parse_address(fields[LOCAL_INDEX], protocol);
    const auto remote = parse_address(fields[REMOTE_INDEX], protocol);
    const auto uid = parse_number<std::uint32_t>(fields[UID_INDEX]);
    const auto inode = parse_number<std::uint64_t>(fields[INODE_INDEX]);
    if (!state_code.has_value() || !local.has_value() || !remote.has_value() || !uid.has_value() ||
        !inode.has_value()) {
        return std::nullopt;
    }
    const auto state = socket_state_from_code(*state_code);
    if (!state.has_value()) {
        return std::nullopt;
    }
    return SocketEntry(protocol, *local, *remote, *state, Uid(*uid), *inode);
}

std::string format_ipv4(const std::array<std::uint8_t, IPV4_OCTETS>& octets) {
    std::string text;
    for (const std::uint8_t octet : octets) {
        if (!text.empty()) {
            text += '.';
        }
        text += std::to_string(octet);
    }
    return text;
}

std::array<std::uint16_t, IPV6_SEGMENTS> segments_of(const Ipv6Address& address) {
    std::array<std::uint16_t, IPV6_SEGMENTS> segments{};
    for (std::size_t index = 0; index < IPV6_SEGMENTS; ++index) {
        const unsigned high = address.octets[index * BYTES_PER_SEGMENT];
        const unsigned low = address.octets[(index * BYTES_PER_SEGMENT) + 1];
        segments[index] = static_cast<std::uint16_t>((high << BITS_PER_BYTE) | low);
    }
    return segments;
}

bool is_ipv4_mapped(const std::array<std::uint16_t, IPV6_SEGMENTS>& segments) {
    for (std::size_t index = 0; index < MAPPED_PREFIX_SEGMENTS; ++index) {
        if (segments[index] != 0) {
            return false;
        }
    }
    return segments[MAPPED_PREFIX_SEGMENTS] == MAPPED_MARKER;
}

/// RFC 5952: the longest run of zero groups (at least two) becomes `::`; the first one wins ties.
std::string format_ipv6(const Ipv6Address& address) {
    const auto segments = segments_of(address);

    if (is_ipv4_mapped(segments)) {
        std::array<std::uint8_t, IPV4_OCTETS> embedded{};
        for (std::size_t index = 0; index < IPV4_OCTETS; ++index) {
            embedded[index] = address.octets[IPV6_OCTETS - IPV4_OCTETS + index];
        }
        return "::ffff:" + format_ipv4(embedded);
    }

    std::size_t best_start = 0;
    std::size_t best_length = 0;
    std::size_t index = 0;
    while (index < IPV6_SEGMENTS) {
        if (segments[index] != 0) {
            ++index;
            continue;
        }
        std::size_t end = index;
        while (end < IPV6_SEGMENTS && segments[end] == 0) {
            ++end;
        }
        if (end - index > best_length) {
            best_start = index;
            best_length = end - index;
        }
        index = end;
    }

    std::string text;
    for (std::size_t position = 0; position < IPV6_SEGMENTS; ++position) {
        if (best_length >= MIN_COMPRESSIBLE_RUN && position == best_start) {
            text += "::";
            position += best_length - 1;
            continue;
        }
        if (!text.empty() && !text.ends_with(':')) {
            text += ':';
        }
        text += std::format("{:x}", segments[position]);
    }
    return text;
}

} // namespace

std::string format_socket_address(const SocketAddress& address) {
    if (const auto* v4 = std::get_if<Ipv4Address>(&address.ip)) {
        return format_ipv4(v4->octets) + ':' + std::to_string(address.port);
    }
    const auto& v6 = std::get<Ipv6Address>(address.ip);
    return '[' + format_ipv6(v6) + "]:" + std::to_string(address.port);
}

std::string_view socket_protocol_label(SocketProtocol protocol) noexcept {
    switch (protocol) {
    case SocketProtocol::Tcp4:
        return "tcp";
    case SocketProtocol::Tcp6:
        return "tcp6";
    case SocketProtocol::Udp4:
        return "udp";
    case SocketProtocol::Udp6:
        return "udp6";
    }
    std::unreachable();
}

std::string_view socket_protocol_file(SocketProtocol protocol) noexcept {
    return socket_protocol_label(protocol);
}

std::expected<SocketState, UnknownSocketState> socket_state_from_code(std::uint8_t code) noexcept {
    switch (code) {
    case CODE_ESTABLISHED:
        return SocketState::Established;
    case CODE_SYN_SENT:
        return SocketState::SynSent;
    case CODE_SYN_RECEIVED:
        return SocketState::SynReceived;
    case CODE_FIN_WAIT1:
        return SocketState::FinWait1;
    case CODE_FIN_WAIT2:
        return SocketState::FinWait2;
    case CODE_TIME_WAIT:
        return SocketState::TimeWait;
    case CODE_CLOSE:
        return SocketState::Close;
    case CODE_CLOSE_WAIT:
        return SocketState::CloseWait;
    case CODE_LAST_ACK:
        return SocketState::LastAck;
    case CODE_LISTEN:
        return SocketState::Listen;
    case CODE_CLOSING:
        return SocketState::Closing;
    case CODE_NEW_SYN_RECEIVED:
        return SocketState::NewSynReceived;
    default:
        return std::unexpected(UnknownSocketState{code});
    }
}

std::string_view socket_state_name(SocketState state) noexcept {
    switch (state) {
    case SocketState::Established:
        return "ESTAB";
    case SocketState::SynSent:
        return "SYN-SENT";
    case SocketState::SynReceived:
        return "SYN-RECV";
    case SocketState::FinWait1:
        return "FIN-WAIT-1";
    case SocketState::FinWait2:
        return "FIN-WAIT-2";
    case SocketState::TimeWait:
        return "TIME-WAIT";
    case SocketState::Close:
        return "UNCONN";
    case SocketState::CloseWait:
        return "CLOSE-WAIT";
    case SocketState::LastAck:
        return "LAST-ACK";
    case SocketState::Listen:
        return "LISTEN";
    case SocketState::Closing:
        return "CLOSING";
    case SocketState::NewSynReceived:
        return "NEW-SYN-RECV";
    }
    std::unreachable();
}

SocketTable parse_socket_table(std::string_view text, SocketProtocol protocol) {
    std::vector<SocketEntry> entries;
    std::size_t skipped = 0;

    Lines lines(text);
    for (std::size_t header = 0; header < HEADER_LINES; ++header) {
        if (!lines.next().has_value()) {
            return {std::move(entries), skipped};
        }
    }
    while (const auto line = lines.next()) {
        if (trim(*line).empty()) {
            continue;
        }
        if (auto entry = parse_line(*line, protocol)) {
            entries.push_back(*entry);
        } else {
            ++skipped;
        }
    }
    return {std::move(entries), skipped};
}

std::optional<std::uint64_t> parse_socket_link(std::string_view link) noexcept {
    const auto after_prefix = strip_prefix(link, SOCKET_LINK_PREFIX);
    if (!after_prefix.has_value()) {
        return std::nullopt;
    }
    const auto digits = strip_suffix(*after_prefix, SOCKET_LINK_SUFFIX);
    if (!digits.has_value()) {
        return std::nullopt;
    }
    return parse_number<std::uint64_t>(*digits);
}

} // namespace borba::core
