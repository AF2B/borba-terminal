/// @file
/// A command typed as one line of text, and back: words separated by spaces, double quotes to
/// keep spaces inside a word. There is no shell: nothing else (variables, pipes, escapes) is
/// interpreted.

#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace borba::core {

/// Why a line could not be read as a command.
enum class CommandLineError : std::uint8_t {
    UnclosedQuote, ///< a double quote was opened and never closed
};

/// A one-line description of the error.
///
/// @param error what went wrong
[[nodiscard]] std::string_view describe(CommandLineError error) noexcept;

/// Splits a line into words.
///
/// Words are separated by spaces or tabs; a double-quoted part keeps its spaces and the quotes
/// are dropped; `""` is an empty word.
///
/// @param line the text to split
/// @return the words (none for a blank line), or `UnclosedQuote`
[[nodiscard]] std::expected<std::vector<std::string>, CommandLineError>
split_command_line(std::string_view line);

/// Joins words into a line that `split_command_line` reads back as the same words.
///
/// A word is quoted when it is empty or has a space or a tab. A word that holds a double quote
/// cannot be written in this notation, so it is left as it is and may not round-trip.
///
/// @param words the words to join
[[nodiscard]] std::string join_command_line(const std::vector<std::string>& words);

} // namespace borba::core
