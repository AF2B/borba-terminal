/// @file
/// Calendar date and time of day from a Unix timestamp (UTC), without a date library.

#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace borba::core {

/// Calendar fields of a moment, read as UTC.
struct CivilDateTime {
    std::uint64_t year;   ///< full year, 1970 or later
    std::uint64_t month;  ///< 1 to 12
    std::uint64_t day;    ///< 1 to 31, and valid for the month
    std::uint64_t hour;   ///< 0 to 23
    std::uint64_t minute; ///< 0 to 59
    std::uint64_t second; ///< 0 to 60 (a leap second counts as the last second of the minute)

    [[nodiscard]] constexpr bool operator==(const CivilDateTime&) const noexcept = default;
};

/// A moment in UTC, to the second.
class UtcDateTime {
public:
    /// The moment `seconds` after 1970-01-01 00:00:00 UTC.
    ///
    /// @param seconds seconds since the Unix epoch
    [[nodiscard]] static UtcDateTime from_unix_seconds(std::uint64_t seconds) noexcept;

    /// The calendar fields of this moment.
    [[nodiscard]] constexpr const CivilDateTime& fields() const noexcept {
        return fields_;
    }

    /// `YYYYMMDD-HHMMSS`, safe to use in a file name and sortable.
    [[nodiscard]] std::string file_stamp() const;

    /// `YYYY-MM-DD HH:MM:SS UTC`.
    [[nodiscard]] std::string to_string() const;

    [[nodiscard]] constexpr bool operator==(const UtcDateTime&) const noexcept = default;

private:
    constexpr explicit UtcDateTime(CivilDateTime fields) noexcept
        : fields_(fields) {}

    CivilDateTime fields_;
};

/// Seconds since the Unix epoch of a calendar date and time (UTC).
///
/// @param moment the calendar fields
/// @return the seconds, or `std::nullopt` when a field is out of range, the day does not exist
///         in the month, or the date is before 1970
[[nodiscard]] std::optional<std::uint64_t> unix_from_civil(const CivilDateTime& moment) noexcept;

} // namespace borba::core
