/// @file
/// Network, disk and mount parsers, and rate computation.

#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "borba/core/bytes.hpp"
#include "borba/core/strong.hpp"

namespace borba::core {

/// Why an I/O statistics file could not be parsed.
enum class IoStatsError : std::uint8_t {
    MissingField,  ///< a line has fewer fields than the format requires
    InvalidNumber, ///< a counter is not an unsigned integer
};

/// Human-readable reason for an I/O statistics error.
[[nodiscard]] std::string_view describe(IoStatsError error) noexcept;

/// Cumulative bytes received and sent by one network interface.
class NetCounters {
public:
    /// Builds the counters of one interface.
    ///
    /// @param interface interface name (`wlan0`, `eno1`)
    /// @param received bytes received since boot
    /// @param sent bytes sent since boot
    NetCounters(std::string interface, Bytes received, Bytes sent)
        : interface_(std::move(interface))
        , received_(received)
        , sent_(sent) {}

    /// Interface name (`wlan0`, `eno1`).
    [[nodiscard]] const std::string& interface() const noexcept {
        return interface_;
    }

    /// Bytes received since boot.
    [[nodiscard]] Bytes received() const noexcept {
        return received_;
    }

    /// Bytes sent since boot.
    [[nodiscard]] Bytes sent() const noexcept {
        return sent_;
    }

    [[nodiscard]] bool operator==(const NetCounters&) const noexcept = default;

private:
    std::string interface_;
    Bytes received_;
    Bytes sent_;
};

/// Parses `/proc/net/dev`.
///
/// @param text full contents of `/proc/net/dev`, headers included
/// @return one entry per interface, or `MissingField` when a line has fewer than nine counters,
///         `InvalidNumber` when a counter is not an unsigned integer
[[nodiscard]] std::expected<std::vector<NetCounters>, IoStatsError>
parse_net_dev(std::string_view text);

/// Cumulative bytes read from and written to one block device.
class DiskCounters {
public:
    /// Builds the counters of one device.
    ///
    /// @param device device name (`nvme0n1`, `sda`)
    /// @param read bytes read since boot
    /// @param written bytes written since boot
    DiskCounters(std::string device, Bytes read, Bytes written)
        : device_(std::move(device))
        , read_(read)
        , written_(written) {}

    /// Device name (`nvme0n1`, `sda`).
    [[nodiscard]] const std::string& device() const noexcept {
        return device_;
    }

    /// Bytes read since boot.
    [[nodiscard]] Bytes read() const noexcept {
        return read_;
    }

    /// Bytes written since boot.
    [[nodiscard]] Bytes written() const noexcept {
        return written_;
    }

    [[nodiscard]] bool operator==(const DiskCounters&) const noexcept = default;

private:
    std::string device_;
    Bytes read_;
    Bytes written_;
};

/// Parses `/proc/diskstats`.
///
/// @param text full contents of `/proc/diskstats`
/// @return one entry per device, or `MissingField` when a line has fewer than ten fields,
///         `InvalidNumber` when a sector counter is not an unsigned integer or the byte count
///         overflows
[[nodiscard]] std::expected<std::vector<DiskCounters>, IoStatsError>
parse_diskstats(std::string_view text);

struct BytesPerSecondTag;

/// Throughput in bytes per second.
using BytesPerSecond = Strong<BytesPerSecondTag, std::uint64_t>;

/// Formats a rate in binary units, `2.0K/s`.
///
/// @param rate the rate to format
[[nodiscard]] std::string format_rate(BytesPerSecond rate);

/// Throughput between two readings of a cumulative byte counter.
///
/// @param previous counter at the previous sample
/// @param current counter at this sample
/// @param elapsed wall-clock time between both samples
/// @return the rate, or `std::nullopt` when no time elapsed, the counter went backwards
///         (interface reset) or the rate does not fit in 64 bits
[[nodiscard]] std::optional<BytesPerSecond>
bytes_per_second(Bytes previous, Bytes current, std::chrono::milliseconds elapsed) noexcept;

/// A mounted block-device filesystem.
class Mount {
public:
    /// Builds a mount.
    ///
    /// @param device device node (`/dev/nvme0n1p2`)
    /// @param mount_point where the filesystem is mounted
    /// @param fs_type filesystem type (`ext4`, `btrfs`)
    Mount(std::string device, std::string mount_point, std::string fs_type)
        : device_(std::move(device))
        , mount_point_(std::move(mount_point))
        , fs_type_(std::move(fs_type)) {}

    /// Device node (`/dev/nvme0n1p2`).
    [[nodiscard]] const std::string& device() const noexcept {
        return device_;
    }

    /// Where the filesystem is mounted.
    [[nodiscard]] const std::string& mount_point() const noexcept {
        return mount_point_;
    }

    /// Filesystem type (`ext4`, `btrfs`).
    [[nodiscard]] const std::string& fs_type() const noexcept {
        return fs_type_;
    }

    [[nodiscard]] bool operator==(const Mount&) const noexcept = default;

private:
    std::string device_;
    std::string mount_point_;
    std::string fs_type_;
};

/// Parses `/proc/mounts`, keeping only filesystems backed by a real block device.
///
/// Pseudo filesystems (`proc`, `tmpfs`, ...) and read-only `squashfs` images are dropped.
/// Octal escapes such as `\040` in mount points are decoded.
///
/// @param text full contents of `/proc/mounts`
[[nodiscard]] std::vector<Mount> parse_mounts(std::string_view text);

} // namespace borba::core
