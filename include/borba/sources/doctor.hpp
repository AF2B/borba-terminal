/// @file
/// What the Update Doctor looks at: the news feed, when the system was last upgraded, free disk
/// space, and which snapshot tool is installed.

#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "borba/core/bytes.hpp"
#include "borba/core/news.hpp"
#include "borba/sources/error.hpp"

namespace borba::sources {

/// A tool that can snapshot the system before an upgrade.
enum class SnapshotTool : std::uint8_t {
    Snapper,   ///< `snapper`
    Timeshift, ///< `timeshift`
};

/// Every tool, in order of preference.
inline constexpr std::array<SnapshotTool, 2> ALL_SNAPSHOT_TOOLS = {
    SnapshotTool::Snapper,
    SnapshotTool::Timeshift,
};

/// The program name of a tool.
[[nodiscard]] std::string_view snapshot_tool_program(SnapshotTool tool) noexcept;

/// The tool with this program name.
///
/// @param name program name, for example `snapper`
[[nodiscard]] std::optional<SnapshotTool>
snapshot_tool_from_program(std::string_view name) noexcept;

/// The first snapshot tool found in `path_variable` (the value of `PATH`).
///
/// @param path_variable colon-separated directories to search
[[nodiscard]] std::optional<SnapshotTool> find_snapshot_tool(std::string_view path_variable);

/// The snapshot tool installed on this machine, if any.
[[nodiscard]] std::optional<SnapshotTool> installed_snapshot_tool();

/// Fetches the Arch Linux news feed.
///
/// Uses `curl` with a 10-second limit, so a missing network answers quickly.
///
/// @return the feed, or the failure when `curl` is missing, cannot connect, or the server
///         answers with an error
[[nodiscard]] std::expected<core::NewsFeed, CommandError> fetch_news();

/// When the last full system upgrade started, from `/var/log/pacman.log`.
///
/// @return the moment in seconds since the Unix epoch, `std::nullopt` when the log has no full
///         upgrade in it (a fresh install, or a rotated log), or `Io` when it cannot be read
[[nodiscard]] Reading<std::optional<std::uint64_t>> last_upgrade_time();

/// Free and total space of one filesystem.
class Headroom {
public:
    /// A measurement, for callers that build reports from their own data.
    ///
    /// @param path the path that was measured
    /// @param free space available to a normal user
    /// @param total size of the filesystem
    constexpr Headroom(std::string_view path, core::Bytes free, core::Bytes total) noexcept
        : path_(path)
        , free_(free)
        , total_(total) {}

    /// The path that was measured.
    [[nodiscard]] constexpr std::string_view path() const noexcept {
        return path_;
    }

    /// Space available to a normal user.
    [[nodiscard]] constexpr core::Bytes free() const noexcept {
        return free_;
    }

    /// Size of the filesystem.
    [[nodiscard]] constexpr core::Bytes total() const noexcept {
        return total_;
    }

    [[nodiscard]] constexpr bool operator==(const Headroom&) const noexcept = default;

private:
    std::string_view path_;
    core::Bytes free_;
    core::Bytes total_;
};

/// Free space where an upgrade writes: the root filesystem and the package cache.
///
/// A path that cannot be measured is reported with its own error.
[[nodiscard]] std::vector<Reading<Headroom>> disk_headroom();

/// What changed between a configuration file and the `.pacnew` the package left beside it.
///
/// @param pacnew absolute path of a `.pacnew` file under `/etc`
/// @return the unified diff (empty when the files are equal), `InvalidConfigFile` when the path
///         is not a `.pacnew` under `/etc` (no `..` either, so nothing else can be read through
///         this function), or the failure of `diff`
[[nodiscard]] std::expected<std::string, CommandError> pacnew_diff(std::string_view pacnew);

/// The configuration file a `.pacnew` belongs to, or nothing when `pacnew` is not a plain
/// `.pacnew` path under `/etc`.
///
/// @param pacnew the candidate path
[[nodiscard]] std::optional<std::string_view> pacnew_original(std::string_view pacnew) noexcept;

} // namespace borba::sources
