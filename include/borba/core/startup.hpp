/// @file
/// Boot time per unit: a parser for `systemd-analyze blame` and for systemd's duration text.

#pragma once

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace borba::core {

/// One unit and how long it took to start.
class UnitStartup {
public:
    /// A startup record from known values.
    ///
    /// @param duration time the unit took to initialize
    /// @param unit unit name
    UnitStartup(std::chrono::nanoseconds duration, std::string unit)
        : duration_(duration)
        , unit_(std::move(unit)) {}

    /// Time the unit took to initialize.
    [[nodiscard]] std::chrono::nanoseconds duration() const noexcept {
        return duration_;
    }

    /// Unit name.
    [[nodiscard]] const std::string& unit() const noexcept {
        return unit_;
    }

    [[nodiscard]] bool operator==(const UnitStartup&) const noexcept = default;

private:
    std::chrono::nanoseconds duration_;
    std::string unit_;
};

/// The parsed output of `systemd-analyze blame`.
class StartupBlame {
public:
    /// A blame list from known entries.
    ///
    /// @param units units from the slowest to the fastest
    /// @param skipped lines that were not understood
    StartupBlame(std::vector<UnitStartup> units, std::size_t skipped)
        : units_(std::move(units))
        , skipped_(skipped) {}

    /// Units from the slowest to the fastest, as the command prints them.
    [[nodiscard]] const std::vector<UnitStartup>& units() const noexcept {
        return units_;
    }

    /// Lines that were not understood, counted instead of dropped silently.
    [[nodiscard]] std::size_t skipped() const noexcept {
        return skipped_;
    }

private:
    std::vector<UnitStartup> units_;
    std::size_t skipped_;
};

/// Parses the output of `systemd-analyze blame`.
///
/// @param text standard output of the command
[[nodiscard]] StartupBlame parse_startup_blame(std::string_view text);

/// Parses durations as systemd prints them: `1min 2.345s`, `345ms`, `12us`, `2h 5min`.
///
/// @param text one or more `<number><unit>` parts separated by spaces; units are `us`, `ms`,
///             `s`, `min`, `h` and `d`
/// @return the duration, or `std::nullopt` for an unknown unit, a malformed number, empty text
///         or a value that overflows
[[nodiscard]] std::optional<std::chrono::nanoseconds>
parse_systemd_duration(std::string_view text) noexcept;

} // namespace borba::core
