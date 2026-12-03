#include "borba/core/io_stats.hpp"

#include <array>
#include <utility>

#include "borba/core/checked.hpp"
#include "borba/core/text.hpp"

namespace borba::core {

namespace {

constexpr std::size_t NET_HEADER_LINES = 2;
constexpr std::size_t NET_RX_BYTES_INDEX = 0;
constexpr std::size_t NET_TX_BYTES_INDEX = 8;
constexpr std::size_t NET_TX_GAP = NET_TX_BYTES_INDEX - NET_RX_BYTES_INDEX - 1;
constexpr std::size_t DISK_NAME_INDEX = 2;
constexpr std::size_t DISK_SECTORS_READ_INDEX = 5;
constexpr std::size_t DISK_SECTORS_WRITTEN_INDEX = 9;
constexpr std::size_t DISK_MIN_FIELDS = 10;
/// Sector size `/proc/diskstats` always uses, regardless of the device's real sector size.
constexpr std::uint64_t DISKSTATS_SECTOR_BYTES = 512;
constexpr std::uint64_t MILLIS_PER_SECOND = 1'000;
constexpr std::size_t MOUNT_FIELDS = 3;
constexpr char MOUNT_ESCAPE = '\\';
constexpr std::size_t OCTAL_ESCAPE_DIGITS = 3;
constexpr unsigned OCTAL_RADIX = 8;
constexpr std::string_view BLOCK_DEVICE_PREFIX = "/dev/";
constexpr std::string_view SQUASHFS = "squashfs";
constexpr unsigned UTF8_TWO_BYTE_LIMIT = 0x800;
constexpr unsigned ASCII_LIMIT = 0x80;
constexpr unsigned UTF8_TWO_BYTE_LEAD = 0xC0;
constexpr unsigned UTF8_CONTINUATION = 0x80;
constexpr unsigned UTF8_SIX_BITS = 6;
constexpr unsigned UTF8_SIX_BITS_MASK = 0x3F;

__extension__ using Wide = unsigned __int128;

/// Skips `skip` fields and parses the next one as an unsigned counter.
std::expected<std::uint64_t, IoStatsError> nth_counter(Tokens& fields, std::size_t skip) {
    for (std::size_t skipped = 0; skipped < skip; ++skipped) {
        if (!fields.next().has_value()) {
            return std::unexpected(IoStatsError::MissingField);
        }
    }
    const auto token = fields.next();
    if (!token.has_value()) {
        return std::unexpected(IoStatsError::MissingField);
    }
    const auto counter = parse_number<std::uint64_t>(*token);
    if (!counter.has_value()) {
        return std::unexpected(IoStatsError::InvalidNumber);
    }
    return *counter;
}

std::expected<Bytes, IoStatsError> sectors_to_bytes(std::string_view field) {
    const auto sectors = parse_number<std::uint64_t>(field);
    if (!sectors.has_value()) {
        return std::unexpected(IoStatsError::InvalidNumber);
    }
    const auto bytes = checked_mul(*sectors, DISKSTATS_SECTOR_BYTES);
    if (!bytes.has_value()) {
        return std::unexpected(IoStatsError::InvalidNumber);
    }
    return Bytes(*bytes);
}

std::size_t count_lines(std::string_view text) {
    std::size_t count = 0;
    Lines lines(text);
    while (lines.next().has_value()) {
        ++count;
    }
    return count;
}

void append_code_point(std::string& text, unsigned code_point) {
    if (code_point < ASCII_LIMIT) {
        text += static_cast<char>(code_point);
    } else if (code_point < UTF8_TWO_BYTE_LIMIT) {
        text += static_cast<char>(UTF8_TWO_BYTE_LEAD | (code_point >> UTF8_SIX_BITS));
        text += static_cast<char>(UTF8_CONTINUATION | (code_point & UTF8_SIX_BITS_MASK));
    }
}

std::optional<unsigned> octal_value(std::string_view digits) {
    unsigned value = 0;
    for (const char digit : digits) {
        if (digit < '0' || digit >= static_cast<char>('0' + OCTAL_RADIX)) {
            return std::nullopt;
        }
        value = value * OCTAL_RADIX + static_cast<unsigned>(digit - '0');
    }
    return value;
}

std::string unescape_mount(std::string_view raw) {
    std::string decoded;
    decoded.reserve(raw.size());

    std::size_t position = 0;
    while (position < raw.size()) {
        const char character = raw[position];
        if (character != MOUNT_ESCAPE) {
            decoded += character;
            ++position;
            continue;
        }
        const std::string_view digits = raw.substr(position + 1, OCTAL_ESCAPE_DIGITS);
        const auto escaped =
            digits.size() == OCTAL_ESCAPE_DIGITS ? octal_value(digits) : std::nullopt;
        if (escaped.has_value()) {
            append_code_point(decoded, *escaped);
            position += 1 + OCTAL_ESCAPE_DIGITS;
        } else {
            decoded += character;
            ++position;
        }
    }
    return decoded;
}

} // namespace

std::string_view describe(IoStatsError error) noexcept {
    switch (error) {
    case IoStatsError::MissingField:
        return "i/o statistics line has too few fields";
    case IoStatsError::InvalidNumber:
        return "i/o statistics counter is not a number";
    }
    std::unreachable();
}

std::expected<std::vector<NetCounters>, IoStatsError> parse_net_dev(std::string_view text) {
    std::vector<NetCounters> interfaces;
    interfaces.reserve(count_lines(text));

    Lines lines(text);
    for (std::size_t header = 0; header < NET_HEADER_LINES; ++header) {
        if (!lines.next().has_value()) {
            return interfaces;
        }
    }
    while (const auto line = lines.next()) {
        const auto name_and_counters = split_once(*line, ':');
        if (!name_and_counters.has_value()) {
            continue;
        }
        Tokens fields(name_and_counters->second);
        const auto received = nth_counter(fields, NET_RX_BYTES_INDEX);
        if (!received.has_value()) {
            return std::unexpected(received.error());
        }
        const auto sent = nth_counter(fields, NET_TX_GAP);
        if (!sent.has_value()) {
            return std::unexpected(sent.error());
        }
        interfaces.emplace_back(
            std::string(trim(name_and_counters->first)), Bytes(*received), Bytes(*sent));
    }
    return interfaces;
}

std::expected<std::vector<DiskCounters>, IoStatsError> parse_diskstats(std::string_view text) {
    std::vector<DiskCounters> disks;
    disks.reserve(count_lines(text));

    Lines lines(text);
    while (const auto line = lines.next()) {
        if (trim(*line).empty()) {
            continue;
        }
        std::array<std::string_view, DISK_MIN_FIELDS> fields{};
        Tokens tokens(*line);
        for (std::string_view& field : fields) {
            const auto token = tokens.next();
            if (!token.has_value()) {
                return std::unexpected(IoStatsError::MissingField);
            }
            field = *token;
        }
        const auto read = sectors_to_bytes(fields[DISK_SECTORS_READ_INDEX]);
        if (!read.has_value()) {
            return std::unexpected(read.error());
        }
        const auto written = sectors_to_bytes(fields[DISK_SECTORS_WRITTEN_INDEX]);
        if (!written.has_value()) {
            return std::unexpected(written.error());
        }
        disks.emplace_back(std::string(fields[DISK_NAME_INDEX]), *read, *written);
    }
    return disks;
}

std::string format_rate(BytesPerSecond rate) {
    return format_bytes(Bytes(rate.get())) + "/s";
}

std::optional<BytesPerSecond>
bytes_per_second(Bytes previous, Bytes current, std::chrono::milliseconds elapsed) noexcept {
    if (current.get() < previous.get() || elapsed.count() <= 0) {
        return std::nullopt;
    }
    const Wide delta = current.get() - previous.get();
    const Wide rate = delta * MILLIS_PER_SECOND / static_cast<Wide>(elapsed.count());
    if (rate > UINT64_MAX) {
        return std::nullopt;
    }
    return BytesPerSecond(static_cast<std::uint64_t>(rate));
}

std::vector<Mount> parse_mounts(std::string_view text) {
    std::vector<Mount> mounts;

    Lines lines(text);
    while (const auto line = lines.next()) {
        Tokens tokens(*line);
        const auto device = tokens.next();
        const auto mount_point = tokens.next();
        const auto fs_type = tokens.next();
        if (!device.has_value() || !mount_point.has_value() || !fs_type.has_value()) {
            continue;
        }
        if (!device->starts_with(BLOCK_DEVICE_PREFIX) || *fs_type == SQUASHFS) {
            continue;
        }
        mounts.emplace_back(
            unescape_mount(*device), unescape_mount(*mount_point), std::string(*fs_type));
    }
    return mounts;
}

} // namespace borba::core
