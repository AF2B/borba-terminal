/// @file
/// Text-mode building blocks: bars, sparklines and fixed-width cells. Integer math only.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "borba/core/cpu.hpp"

namespace borba::tui {

/// Usage from which a value is drawn as busy.
inline constexpr std::uint64_t BUSY_PERMILLE = 300;
/// Usage from which a value is drawn as hot.
inline constexpr std::uint64_t HOT_PERMILLE = 800;

/// How loud a value should look.
enum class Heat : std::uint8_t {
    Normal,
    Busy,
    Hot,
};

/// How loud a CPU usage should look.
///
/// @param permille the usage
[[nodiscard]] Heat heat_of(core::Permille permille) noexcept;

/// Filled and empty cell counts of a bar `width` cells wide.
///
/// @param permille the share to show, 1000 being full
/// @param width cells in the bar
[[nodiscard]] std::pair<std::size_t, std::size_t>
bar_cells(std::uint64_t permille, std::size_t width) noexcept;

/// The filled and empty halves of a bar, as text.
///
/// @param permille the share to show, 1000 being full
/// @param width cells in the bar
[[nodiscard]] std::pair<std::string, std::string>
bar_text(std::uint64_t permille, std::size_t width);

/// The newest `width` values as a sparkline scaled to `max` (a zero `max` draws the floor).
///
/// @param values the series, oldest first
/// @param max the value drawn as a full block
/// @param width cells in the sparkline; shorter series are padded on the left
[[nodiscard]] std::string
sparkline(std::span<const std::uint64_t> values, std::uint64_t max, std::size_t width);

/// The largest value, at least 1, so a flat series still scales.
///
/// @param values the series
[[nodiscard]] std::uint64_t scale_of(std::span<const std::uint64_t> values) noexcept;

/// `text` with every control character replaced, so untrusted names (process titles, log lines,
/// file names) can never inject terminal escape sequences.
///
/// @param text the text to clean
[[nodiscard]] std::string safe(std::string_view text);

/// `text` cut to `width` characters (ending in `…`) or padded with spaces on the right.
///
/// @param text the text to fit
/// @param width cells to fill
[[nodiscard]] std::string fit(std::string_view text, std::size_t width);

/// `text` cut to `width` characters and padded with spaces on the left.
///
/// @param text the text to fit
/// @param width cells to fill
[[nodiscard]] std::string fit_right(std::string_view text, std::size_t width);

} // namespace borba::tui
