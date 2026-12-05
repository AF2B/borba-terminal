/// @file
/// Text helpers for parsing kernel files: splitting, trimming, numbers and padding.

#pragma once

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace borba::core {

/// Radix of ordinary decimal numbers.
inline constexpr int DECIMAL_RADIX = 10;

/// Two halves of a text split around a separator.
using SplitPair = std::pair<std::string_view, std::string_view>;

/// Whether `character` is ASCII whitespace (space, tab, newline, carriage return, FF, VT).
[[nodiscard]] constexpr bool is_ascii_whitespace(char character) noexcept {
    return character == ' ' || (character >= '\t' && character <= '\r');
}

/// Whether `character` is an ASCII decimal digit.
[[nodiscard]] constexpr bool is_ascii_digit(char character) noexcept {
    return character >= '0' && character <= '9';
}

/// Whether `text` is non-empty and made only of ASCII digits.
///
/// @param text the text to check
[[nodiscard]] bool all_ascii_digits(std::string_view text) noexcept;

/// Splits at the first occurrence of `separator`.
///
/// @param text the text to split
/// @param separator the character to look for
/// @return the parts before and after it, or `std::nullopt` when it is absent
[[nodiscard]] std::optional<SplitPair> split_once(std::string_view text, char separator) noexcept;

/// Splits at the last occurrence of `separator`.
///
/// @param text the text to split
/// @param separator the character to look for
/// @return the parts before and after it, or `std::nullopt` when it is absent
[[nodiscard]] std::optional<SplitPair> rsplit_once(std::string_view text, char separator) noexcept;

/// Removes `prefix` from the start of `text`.
///
/// @param text the text to strip
/// @param prefix what to remove
/// @return the rest, or `std::nullopt` when `text` does not start with `prefix`
[[nodiscard]] std::optional<std::string_view>
strip_prefix(std::string_view text, std::string_view prefix) noexcept;

/// Removes `suffix` from the end of `text`.
///
/// @param text the text to strip
/// @param suffix what to remove
/// @return the rest, or `std::nullopt` when `text` does not end with `suffix`
[[nodiscard]] std::optional<std::string_view>
strip_suffix(std::string_view text, std::string_view suffix) noexcept;

/// Removes ASCII whitespace from the start of `text`.
[[nodiscard]] std::string_view trim_start(std::string_view text) noexcept;

/// Removes ASCII whitespace from the end of `text`.
[[nodiscard]] std::string_view trim_end(std::string_view text) noexcept;

/// Removes ASCII whitespace from both ends of `text`.
[[nodiscard]] std::string_view trim(std::string_view text) noexcept;

/// Parses a whole integer; the entire text must be consumed.
///
/// @tparam Number integral target type
/// @param text the text to parse
/// @param base the radix, 10 unless the text is hexadecimal or octal
/// @return the number, or `std::nullopt` when the text is empty, malformed or out of range
template <typename Number>
[[nodiscard]] std::optional<Number>
parse_number(std::string_view text, int base = DECIMAL_RADIX) noexcept {
    Number value{};
    const char* const begin = std::to_address(text.begin());
    const char* const end = std::to_address(text.end());
    const auto result = std::from_chars(begin, end, value, base);
    if (text.empty() || result.ec != std::errc{} || result.ptr != end) {
        return std::nullopt;
    }
    return value;
}

/// Walks the whitespace-separated words of a text, without allocating.
class Tokens {
public:
    /// Starts at the beginning of `text`.
    ///
    /// @param text the text to walk; must outlive this object
    explicit Tokens(std::string_view text) noexcept
        : rest_(text) {}

    /// The next word, or `std::nullopt` once the text is used up.
    [[nodiscard]] std::optional<std::string_view> next() noexcept;

    /// What has not been consumed yet, whitespace included.
    [[nodiscard]] std::string_view rest() const noexcept {
        return rest_;
    }

private:
    std::string_view rest_;
};

/// Walks the lines of a text (split on `\n`, a trailing `\r` removed), without allocating.
class Lines {
public:
    /// Starts at the beginning of `text`.
    ///
    /// @param text the text to walk; must outlive this object
    explicit Lines(std::string_view text) noexcept
        : rest_(text) {}

    /// The next line, or `std::nullopt` once the text is used up.
    [[nodiscard]] std::optional<std::string_view> next() noexcept;

private:
    std::string_view rest_;
};

/// A code point read from UTF-8 text, and how many bytes it took.
struct DecodedChar {
    char32_t code_point;
    std::size_t length;

    [[nodiscard]] constexpr bool operator==(const DecodedChar&) const noexcept = default;
};

/// Reads the UTF-8 character that starts at `position`.
///
/// @param text the text to read
/// @param position byte offset of the first byte of the character
/// @return the character; an invalid or truncated sequence reads as U+FFFD, one byte long
[[nodiscard]] DecodedChar decode_utf8(std::string_view text, std::size_t position) noexcept;

/// Appends a code point to `text`, encoded as UTF-8.
///
/// @param text where the bytes go
/// @param code_point the character; values above U+10FFFF are written as U+FFFD
void append_utf8(std::string& text, char32_t code_point);

/// Whether every byte of `bytes` belongs to a well-formed UTF-8 character.
///
/// ASCII, by far the commonest text in kernel files, is checked eight bytes at a time.
///
/// @param bytes text of unknown encoding
[[nodiscard]] bool is_valid_utf8(std::string_view bytes) noexcept;

/// `bytes` itself when it is valid UTF-8, otherwise a repaired copy kept in `scratch`.
///
/// Avoids the copy that `lossy_utf8` makes, for the usual case of text that needs no repair.
///
/// @param bytes text of unknown encoding; must outlive the result
/// @param scratch holds the repaired copy when one is needed; must outlive the result
/// @return a view of valid UTF-8 text
[[nodiscard]] std::string_view valid_utf8(std::string_view bytes, std::string& scratch);

/// Copies `bytes`, replacing every byte that is not part of valid UTF-8 with U+FFFD.
///
/// @param bytes text of unknown encoding, such as a process name cut by the kernel
[[nodiscard]] std::string lossy_utf8(std::string_view bytes);

/// Terminal columns a character takes: 0 for a combining mark or a zero-width character, 2 for a
/// wide one (Chinese, Japanese and Korean text, most emoji), 1 for everything else.
///
/// This is a compact table of the common ranges, not the whole Unicode database, and it does not
/// depend on the locale.
///
/// @param code_point the character
[[nodiscard]] std::size_t char_width(char32_t code_point) noexcept;

/// Terminal columns `text` takes when it is read as UTF-8 and printed: the sum of `char_width` of
/// its characters, so a wide character counts twice and a combining mark not at all.
[[nodiscard]] std::size_t display_width(std::string_view text) noexcept;

/// Pads on the left with spaces until `text` is `width` columns wide.
///
/// @param text the text to pad
/// @param width the minimum width, in columns
[[nodiscard]] std::string pad_left(std::string_view text, std::size_t width);

/// Pads on the right with spaces until `text` is `width` characters wide.
///
/// @param text the text to pad
/// @param width the minimum width, in characters
[[nodiscard]] std::string pad_right(std::string_view text, std::size_t width);

/// Lower-cases the ASCII letters of `text`.
[[nodiscard]] std::string to_lower_ascii(std::string_view text);

/// Whether `text` holds `lowered_needle`, ignoring the case of ASCII letters; allocates nothing.
///
/// @param text the text to search
/// @param lowered_needle what to look for, already in lower case (see `to_lower_ascii`)
[[nodiscard]] bool
contains_ignoring_ascii_case(std::string_view text, std::string_view lowered_needle) noexcept;

/// Upper-cases the ASCII letters of `text`.
[[nodiscard]] std::string to_upper_ascii(std::string_view text);

/// Replaces every occurrence of `from` with `to`.
///
/// @param text the text to rewrite
/// @param from what to look for; an empty value leaves the text unchanged
/// @param to what to put in its place
[[nodiscard]] std::string
replace_all(std::string_view text, std::string_view from, std::string_view to);

} // namespace borba::core
