/// @file
/// Running external commands with a bounded, typed result.

#pragma once

#include <expected>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>

#include "borba/sources/error.hpp"

namespace borba::sources {

/// Runs `program` and returns its standard output, with invalid UTF-8 replaced by U+FFFD.
///
/// The program is looked up in `PATH` and started without a shell; its standard input is
/// `/dev/null`.
///
/// @param program executable name
/// @param arguments arguments, passed as they are
/// @param accepted_empty_codes exit codes that mean "nothing found" when standard output is
///        empty (`pacman -Qu` exits with 1 when there is no upgrade)
/// @return the standard output, or `Spawn` when the program cannot be started, `Failed` when it
///         exits with any other non-zero status
[[nodiscard]] std::expected<std::string, CommandError>
run(std::string_view program,
    std::span<const std::string_view> arguments,
    std::span<const int> accepted_empty_codes = {});

/// Same as the span form, for argument lists written inline.
///
/// @param program executable name
/// @param arguments arguments, passed as they are
/// @param accepted_empty_codes exit codes that mean "nothing found" when output is empty
[[nodiscard]] std::expected<std::string, CommandError>
run(std::string_view program,
    std::initializer_list<std::string_view> arguments,
    std::initializer_list<int> accepted_empty_codes = {});

/// Runs `program` with standard output and standard error written to one stream, so lines keep
/// the order the program wrote them (container logs).
///
/// @param program executable name
/// @param arguments arguments, passed as they are
/// @return both streams as one text, or `Spawn` when the program cannot be started, `Failed`
///         (carrying the first line of the text) when it exits with a non-zero status
[[nodiscard]] std::expected<std::string, CommandError>
run_merged(std::string_view program, std::span<const std::string_view> arguments);

} // namespace borba::sources
