/// @file
/// Timestamps as they appear in the files and feeds the program reads.

#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace borba::core {

/// Seconds since the Unix epoch of an RFC 822 date as RSS feeds write it
/// (`Wed, 21 Oct 2026 19:29:36 +0000`); the weekday is optional.
///
/// @param text the date, with a numeric offset or `GMT`/`UTC`
/// @return the seconds, or `std::nullopt` when the text is not a valid date
[[nodiscard]] std::optional<std::uint64_t> parse_rfc822(std::string_view text) noexcept;

/// Seconds since the Unix epoch of a timestamp in `pacman.log` (`2026-10-27T00:06:21-0300`).
///
/// @param text the date and time with a numeric offset such as `-0300`
/// @return the seconds, or `std::nullopt` when the text is not a valid timestamp
[[nodiscard]] std::optional<std::uint64_t> parse_log_timestamp(std::string_view text) noexcept;

} // namespace borba::core
