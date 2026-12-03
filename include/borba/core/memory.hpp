/// @file
/// Parsers for `/proc/meminfo`, `/proc/loadavg`, `/proc/uptime`, PSI and hwmon temperatures.

#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

#include "borba/core/bytes.hpp"
#include "borba/core/decimal.hpp"
#include "borba/core/strong.hpp"

namespace borba::core {

/// A `/proc/meminfo` field that the parser requires.
enum class MemField : std::uint8_t {
    Total,
    Available,
    SwapTotal,
    SwapFree,
};

/// The key of a field as `/proc/meminfo` prints it (`MemTotal`).
[[nodiscard]] std::string_view field_name(MemField field) noexcept;

/// Why `/proc/meminfo` could not be parsed.
struct MemInfoError {
    /// How the required field failed.
    enum class Kind : std::uint8_t {
        Missing, ///< the field is absent
        Invalid, ///< the field is not an unsigned integer, or overflows when turned into bytes
    };

    Kind kind;
    MemField field;

    [[nodiscard]] constexpr bool operator==(const MemInfoError&) const noexcept = default;
};

/// Human-readable reason for a `/proc/meminfo` error.
[[nodiscard]] std::string describe(const MemInfoError& error);

/// Memory and swap, as reported by `/proc/meminfo`.
class MemInfo {
public:
    /// Memory and swap from already-known amounts (for example, a recorded sample).
    ///
    /// @param total physical memory installed
    /// @param available memory that can be given to programs without swapping
    /// @param swap_total swap space configured
    /// @param swap_free swap space not in use
    constexpr MemInfo(Bytes total, Bytes available, Bytes swap_total, Bytes swap_free) noexcept
        : total_(total)
        , available_(available)
        , swap_total_(swap_total)
        , swap_free_(swap_free) {}

    /// Physical memory installed.
    [[nodiscard]] constexpr Bytes total() const noexcept {
        return total_;
    }

    /// Memory that can be given to programs without swapping.
    [[nodiscard]] constexpr Bytes available() const noexcept {
        return available_;
    }

    /// Memory in use: total minus available.
    [[nodiscard]] Bytes used() const noexcept {
        return total_.saturating_sub(available_);
    }

    /// Swap space configured.
    [[nodiscard]] constexpr Bytes swap_total() const noexcept {
        return swap_total_;
    }

    /// Swap space in use.
    [[nodiscard]] Bytes swap_used() const noexcept {
        return swap_total_.saturating_sub(swap_free_);
    }

    [[nodiscard]] constexpr bool operator==(const MemInfo&) const noexcept = default;

private:
    Bytes total_;
    Bytes available_;
    Bytes swap_total_;
    Bytes swap_free_;
};

/// Parses `/proc/meminfo`.
///
/// @param text full contents of `/proc/meminfo`
/// @return the memory, or an error naming the field that is `Missing` or `Invalid`
[[nodiscard]] std::expected<MemInfo, MemInfoError> parse_meminfo(std::string_view text) noexcept;

/// Why a small procfs file could not be parsed.
enum class ProcTextError : std::uint8_t {
    Malformed, ///< the file does not have the expected shape
};

/// Human-readable reason for a procfs text error.
[[nodiscard]] std::string_view describe(ProcTextError error) noexcept;

/// The three load averages of `/proc/loadavg`.
class LoadAvg {
public:
    /// Load averages from known values.
    ///
    /// @param one average over the last minute
    /// @param five average over the last five minutes
    /// @param fifteen average over the last fifteen minutes
    constexpr LoadAvg(Hundredths one, Hundredths five, Hundredths fifteen) noexcept
        : one_(one)
        , five_(five)
        , fifteen_(fifteen) {}

    /// Average over the last minute.
    [[nodiscard]] constexpr Hundredths one() const noexcept {
        return one_;
    }

    /// Average over the last five minutes.
    [[nodiscard]] constexpr Hundredths five() const noexcept {
        return five_;
    }

    /// Average over the last fifteen minutes.
    [[nodiscard]] constexpr Hundredths fifteen() const noexcept {
        return fifteen_;
    }

    [[nodiscard]] constexpr bool operator==(const LoadAvg&) const noexcept = default;

private:
    Hundredths one_;
    Hundredths five_;
    Hundredths fifteen_;
};

/// Parses `/proc/loadavg`.
///
/// @param text full contents of `/proc/loadavg`
/// @return the averages, or `Malformed` when the first three tokens are not decimals
[[nodiscard]] std::expected<LoadAvg, ProcTextError> parse_loadavg(std::string_view text) noexcept;

/// Time since boot, from `/proc/uptime`.
///
/// @param text full contents of `/proc/uptime`
/// @return whole seconds, or `Malformed` when the first token is not a decimal number
[[nodiscard]] std::expected<std::chrono::seconds, ProcTextError>
parse_uptime(std::string_view text) noexcept;

/// Averages of one `/proc/pressure/*` line over 10, 60 and 300 seconds, in percent.
class PressureLine {
public:
    /// A pressure line from known averages.
    ///
    /// @param avg10 share of the last 10 seconds spent stalled, in percent
    /// @param avg60 share of the last 60 seconds
    /// @param avg300 share of the last 300 seconds
    constexpr PressureLine(Hundredths avg10, Hundredths avg60, Hundredths avg300) noexcept
        : avg10_(avg10)
        , avg60_(avg60)
        , avg300_(avg300) {}

    /// Share of the last 10 seconds spent stalled, in percent.
    [[nodiscard]] constexpr Hundredths avg10() const noexcept {
        return avg10_;
    }

    /// Share of the last 60 seconds spent stalled, in percent.
    [[nodiscard]] constexpr Hundredths avg60() const noexcept {
        return avg60_;
    }

    /// Share of the last 300 seconds spent stalled, in percent.
    [[nodiscard]] constexpr Hundredths avg300() const noexcept {
        return avg300_;
    }

    [[nodiscard]] constexpr bool operator==(const PressureLine&) const noexcept = default;

private:
    Hundredths avg10_;
    Hundredths avg60_;
    Hundredths avg300_;
};

/// Pressure-stall information of one resource (CPU, memory or I/O).
class Pressure {
public:
    /// Pressure of one resource from known lines.
    ///
    /// @param some time when at least one task was stalled
    /// @param full time when every task was stalled, when the kernel reports it
    constexpr Pressure(PressureLine some, std::optional<PressureLine> full) noexcept
        : some_(some)
        , full_(full) {}

    /// Time when at least one task was stalled.
    [[nodiscard]] constexpr PressureLine some() const noexcept {
        return some_;
    }

    /// Time when every task was stalled; absent on older kernels for CPU.
    [[nodiscard]] constexpr std::optional<PressureLine> full() const noexcept {
        return full_;
    }

    [[nodiscard]] constexpr bool operator==(const Pressure&) const noexcept = default;

private:
    PressureLine some_;
    std::optional<PressureLine> full_;
};

/// Parses one of `/proc/pressure/{cpu,memory,io}`.
///
/// @param text full contents of the pressure file
/// @return the pressure, or `Malformed` when the `some` line is absent or lacks an average
[[nodiscard]] std::expected<Pressure, ProcTextError> parse_pressure(std::string_view text) noexcept;

/// A temperature in thousandths of a degree Celsius, as hwmon reports it.
class MilliCelsius {
public:
    /// Wraps a raw hwmon reading.
    ///
    /// @param raw thousandths of a degree Celsius
    constexpr explicit MilliCelsius(std::int32_t raw) noexcept
        : raw_(raw) {}

    /// The raw reading.
    [[nodiscard]] constexpr std::int32_t get() const noexcept {
        return raw_;
    }

    /// Whole degrees, rounded to the nearest (halves away from zero).
    [[nodiscard]] std::int32_t rounded_degrees() const noexcept;

    [[nodiscard]] constexpr auto operator<=>(const MilliCelsius&) const noexcept = default;
    [[nodiscard]] constexpr bool operator==(const MilliCelsius&) const noexcept = default;

private:
    std::int32_t raw_;
};

/// Formats a temperature as whole degrees, `61°C`.
///
/// @param temperature the reading to format
[[nodiscard]] std::string format_millicelsius(MilliCelsius temperature);

/// Parses an hwmon `temp*_input` file.
///
/// @param text contents of the file, an integer in thousandths of a degree
/// @return the temperature, or `Malformed` when `text` is not an integer
[[nodiscard]] std::expected<MilliCelsius, ProcTextError>
parse_millicelsius(std::string_view text) noexcept;

} // namespace borba::core
