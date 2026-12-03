/// @file
/// A minimal JSON value, writer and reader, so snapshots can be exchanged without a library.
///
/// Numbers are integers or fixed two-decimal values: the program never uses floating point.

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace borba::core {

/// A value in hundredths, written with two decimals (`123` becomes `1.23`).
struct JsonHundredths {
    std::uint32_t raw;

    [[nodiscard]] constexpr bool operator==(const JsonHundredths&) const noexcept = default;
};

/// Why a text could not be read as JSON.
struct JsonError {
    /// What went wrong.
    enum class Kind : std::uint8_t {
        UnexpectedEnd, ///< the text ended inside a value
        Unexpected,    ///< a character that cannot start or continue the value (`found`)
        InvalidNumber, ///< only integers and decimals with up to two fraction digits are read
        InvalidEscape, ///< a string escape that is not valid JSON, or a surrogate half
        TooDeep,       ///< arrays or objects nested deeper than the reader allows
        TrailingData,  ///< text after the end of the value
    };

    Kind kind = Kind::UnexpectedEnd;
    char32_t found = U'\0';   ///< the character found, for `Unexpected`
    std::size_t position = 0; ///< byte offset in the text

    [[nodiscard]] constexpr bool operator==(const JsonError&) const noexcept = default;
};

/// Human-readable reason for a JSON error, with the byte offset when there is one.
[[nodiscard]] std::string describe(const JsonError& error);

/// A JSON value.
class Json {
public:
    /// An ordered list.
    using Array = std::vector<Json>;
    /// An object whose keys keep their insertion order.
    using Members = std::vector<std::pair<std::string, Json>>;

    /// `null`: a reading that is not available.
    Json() = default;

    /// `null`.
    [[nodiscard]] static Json null();

    /// `true` or `false`.
    ///
    /// @param value the boolean
    [[nodiscard]] static Json boolean(bool value);

    /// An unsigned integer.
    ///
    /// @param value the number
    [[nodiscard]] static Json unsigned_number(std::uint64_t value);

    /// A signed integer.
    ///
    /// @param value the number
    [[nodiscard]] static Json signed_number(std::int64_t value);

    /// A value in hundredths, written with two decimals.
    ///
    /// @param raw hundredths (`123` is written `1.23`)
    [[nodiscard]] static Json hundredths(std::uint32_t raw);

    /// A string; quotes, backslashes and control characters are escaped when written.
    ///
    /// @param text the text, unescaped
    [[nodiscard]] static Json text(std::string_view text);

    /// An array.
    ///
    /// @param items the elements, in order
    [[nodiscard]] static Json array(Array items);

    /// An object from `(key, value)` pairs.
    ///
    /// @param fields the members, in the order they are written
    [[nodiscard]] static Json
    object(std::initializer_list<std::pair<std::string_view, Json>> fields);

    /// An object from already-built members.
    ///
    /// @param members the members, in the order they are written
    [[nodiscard]] static Json object_from(Members members);

    /// A value, or `null` when there is none.
    ///
    /// @param value the optional value
    [[nodiscard]] static Json or_null(std::optional<Json> value);

    /// Writes the value as compact JSON.
    ///
    /// @param output text the value is appended to
    void write_to(std::string& output) const;

    /// The value as compact JSON text.
    [[nodiscard]] std::string render() const;

    /// Reads one JSON value.
    ///
    /// The reader accepts what `render` writes plus ordinary whitespace: integers, decimals with
    /// up to two fraction digits (read as hundredths), strings with the standard escapes, arrays
    /// and objects. Exponents and longer decimals are refused rather than rounded.
    ///
    /// @param text one JSON value, nothing after it
    /// @return the value, or a `JsonError` with the byte offset of the first problem
    [[nodiscard]] static std::expected<Json, JsonError> parse(std::string_view text);

    /// The member `key` of an object.
    ///
    /// @param key member name
    /// @return the member, valid while this value lives; null when absent or not an object
    [[nodiscard]] const Json* get(std::string_view key) const noexcept;

    /// Whether the value is `null`.
    [[nodiscard]] bool is_null() const noexcept;

    /// The value as an unsigned integer.
    [[nodiscard]] std::optional<std::uint64_t> as_u64() const noexcept;

    /// The value as a signed integer.
    [[nodiscard]] std::optional<std::int64_t> as_i64() const noexcept;

    /// The value in hundredths; a whole number counts as that many hundreds.
    [[nodiscard]] std::optional<std::uint32_t> as_hundredths() const noexcept;

    /// The value as text, valid while this value lives.
    [[nodiscard]] std::optional<std::string_view> as_str() const noexcept;

    /// The items of an array, valid while this value lives; null when it is not an array.
    [[nodiscard]] const Array* as_array() const noexcept;

    [[nodiscard]] bool operator==(const Json&) const noexcept = default;

private:
    using Storage = std::variant<
        std::monostate,
        bool,
        std::uint64_t,
        std::int64_t,
        JsonHundredths,
        std::string,
        Array,
        Members>;

    explicit Json(Storage storage)
        : storage_(std::move(storage)) {}

    Storage storage_;
};

} // namespace borba::core
