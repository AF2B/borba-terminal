#include "borba/core/json.hpp"

#include <format>
#include <limits>
#include <utility>

#include "borba/core/checked.hpp"
#include "borba/core/text.hpp"

namespace borba::core {

namespace {

constexpr std::uint32_t HUNDRED = 100;
constexpr std::uint32_t TENTHS_SCALE = HUNDRED / 10;
constexpr std::size_t MAX_DEPTH = 32;
constexpr std::size_t MAX_FRACTION_DIGITS = 2;
constexpr std::size_t UNICODE_ESCAPE_DIGITS = 4;
constexpr std::uint32_t HEX_RADIX = 16;
constexpr char32_t CONTROL_LIMIT = 0x20;
constexpr char32_t FIRST_SURROGATE = 0xD800;
constexpr char32_t LAST_SURROGATE = 0xDFFF;
constexpr std::uint32_t DECIMAL_RADIX = 10;
constexpr std::uint32_t LETTER_DIGIT_OFFSET = 10;
constexpr char32_t BACKSPACE = 0x08;
constexpr char32_t FORM_FEED = 0x0C;

void write_string(std::string_view text, std::string& output) {
    output += '"';
    for (const char character : text) {
        switch (character) {
        case '"':
            output += "\\\"";
            break;
        case '\\':
            output += "\\\\";
            break;
        case '\n':
            output += "\\n";
            break;
        case '\r':
            output += "\\r";
            break;
        case '\t':
            output += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(character) < CONTROL_LIMIT) {
                output += std::format("\\u{:04x}", static_cast<unsigned>(character));
            } else {
                output += character;
            }
            break;
        }
    }
    output += '"';
}

template <typename Item, typename WriteItem>
void write_list(
    const std::vector<Item>& items,
    std::string& output,
    char open,
    char close,
    WriteItem write_item) {
    output += open;
    bool first = true;
    for (const Item& item : items) {
        if (!first) {
            output += ',';
        }
        first = false;
        write_item(item);
    }
    output += close;
}

std::optional<std::uint32_t> hex_digit(char32_t character) {
    if (character >= U'0' && character <= U'9') {
        return character - U'0';
    }
    if (character >= U'a' && character <= U'f') {
        return character - U'a' + LETTER_DIGIT_OFFSET;
    }
    if (character >= U'A' && character <= U'F') {
        return character - U'A' + LETTER_DIGIT_OFFSET;
    }
    return std::nullopt;
}

/// Reads JSON text byte by byte, keeping the offset of the first problem.
class Parser {
public:
    explicit Parser(std::string_view text) noexcept
        : text_(text) {}

    std::expected<Json, JsonError> parse_document() {
        auto value = value_at(0);
        if (!value.has_value()) {
            return value;
        }
        skip_whitespace();
        if (peek().has_value()) {
            return std::unexpected(
                JsonError{
                    .kind = JsonError::Kind::TrailingData,
                    .position = position_,
                });
        }
        return value;
    }

private:
    using Failure = std::unexpected<JsonError>;

    [[nodiscard]] std::optional<char32_t> peek() const noexcept {
        if (position_ >= text_.size()) {
            return std::nullopt;
        }
        return decode_utf8(text_, position_).code_point;
    }

    std::optional<char32_t> bump() noexcept {
        if (position_ >= text_.size()) {
            return std::nullopt;
        }
        const DecodedChar decoded = decode_utf8(text_, position_);
        position_ += decoded.length;
        return decoded.code_point;
    }

    void skip_whitespace() noexcept {
        while (position_ < text_.size() && is_ascii_whitespace(text_[position_])) {
            ++position_;
        }
    }

    [[nodiscard]] Failure unexpected(char32_t found) const {
        return std::unexpected(
            JsonError{
                .kind = JsonError::Kind::Unexpected,
                .found = found,
                .position = position_,
            });
    }

    [[nodiscard]] static Failure failure(JsonError::Kind kind, std::size_t position = 0) {
        return std::unexpected(JsonError{.kind = kind, .position = position});
    }

    std::expected<void, JsonError> expect(char32_t wanted) {
        const std::optional<char32_t> found = peek();
        if (!found.has_value()) {
            return failure(JsonError::Kind::UnexpectedEnd);
        }
        if (*found != wanted) {
            return unexpected(*found);
        }
        bump();
        return {};
    }

    std::expected<Json, JsonError> value_at(std::size_t depth) {
        skip_whitespace();
        const std::optional<char32_t> first = peek();
        if (!first.has_value()) {
            return failure(JsonError::Kind::UnexpectedEnd);
        }
        switch (*first) {
        case U'n':
            return word("null", Json::null());
        case U't':
            return word("true", Json::boolean(true));
        case U'f':
            return word("false", Json::boolean(false));
        case U'"':
            return string().transform([](const std::string& text) { return Json::text(text); });
        case U'[':
            return array(depth);
        case U'{':
            return object(depth);
        default:
            break;
        }
        if (*first == U'-' || (*first >= U'0' && *first <= U'9')) {
            return number();
        }
        return unexpected(*first);
    }

    std::expected<Json, JsonError> word(std::string_view word, Json value) {
        for (const char wanted : word) {
            if (const auto matched = expect(static_cast<char32_t>(wanted)); !matched.has_value()) {
                return std::unexpected(matched.error());
            }
        }
        return value;
    }

    std::string digits() {
        std::string collected;
        while (position_ < text_.size() && is_ascii_digit(text_[position_])) {
            collected += text_[position_];
            ++position_;
        }
        return collected;
    }

    std::expected<Json, JsonError> number() {
        const std::size_t start = position_;
        const auto invalid = [start] {
            return failure(JsonError::Kind::InvalidNumber, start);
        };

        const bool negative = peek() == U'-';
        if (negative) {
            bump();
        }
        const std::string whole = digits();
        if (whole.empty()) {
            return invalid();
        }

        std::optional<std::string> fraction;
        if (peek() == U'.') {
            bump();
            fraction = digits();
            if (fraction->empty() || fraction->size() > MAX_FRACTION_DIGITS) {
                return invalid();
            }
        }

        if (negative) {
            if (fraction.has_value()) {
                return invalid();
            }
            const auto signed_value =
                parse_number<std::int64_t>(text_.substr(start, position_ - start));
            return signed_value.has_value()
                       ? std::expected<Json, JsonError>(Json::signed_number(*signed_value))
                       : invalid();
        }
        if (!fraction.has_value()) {
            const auto unsigned_value = parse_number<std::uint64_t>(whole);
            return unsigned_value.has_value()
                       ? std::expected<Json, JsonError>(Json::unsigned_number(*unsigned_value))
                       : invalid();
        }

        const std::uint32_t scale = fraction->size() == 1 ? TENTHS_SCALE : 1;
        const auto whole_value = parse_number<std::uint32_t>(whole);
        const auto fraction_value = parse_number<std::uint32_t>(*fraction);
        if (!whole_value.has_value() || !fraction_value.has_value()) {
            return invalid();
        }
        const auto hundreds = checked_mul(*whole_value, HUNDRED);
        if (!hundreds.has_value()) {
            return invalid();
        }
        const std::uint64_t total =
            *hundreds + (static_cast<std::uint64_t>(*fraction_value) * scale);
        if (total > std::numeric_limits<std::uint32_t>::max()) {
            return invalid();
        }
        return Json::hundredths(static_cast<std::uint32_t>(total));
    }

    std::expected<std::string, JsonError> string() {
        if (const auto opened = expect(U'"'); !opened.has_value()) {
            return std::unexpected(opened.error());
        }
        std::string text;
        while (true) {
            const std::size_t at = position_;
            const std::optional<char32_t> character = bump();
            if (!character.has_value()) {
                return failure(JsonError::Kind::UnexpectedEnd);
            }
            if (*character == U'"') {
                return text;
            }
            if (*character == U'\\') {
                const auto escaped = escape(at);
                if (!escaped.has_value()) {
                    return std::unexpected(escaped.error());
                }
                append_utf8(text, *escaped);
            } else if (*character < CONTROL_LIMIT) {
                return unexpected(*character);
            } else {
                append_utf8(text, *character);
            }
        }
    }

    std::expected<char32_t, JsonError> escape(std::size_t at) {
        const auto invalid = [at] {
            return failure(JsonError::Kind::InvalidEscape, at);
        };
        const std::optional<char32_t> kind = bump();
        if (!kind.has_value()) {
            return failure(JsonError::Kind::UnexpectedEnd);
        }
        switch (*kind) {
        case U'"':
            return U'"';
        case U'\\':
            return U'\\';
        case U'/':
            return U'/';
        case U'b':
            return BACKSPACE;
        case U'f':
            return FORM_FEED;
        case U'n':
            return U'\n';
        case U'r':
            return U'\r';
        case U't':
            return U'\t';
        case U'u':
            return unicode_escape(at);
        default:
            return invalid();
        }
    }

    std::expected<char32_t, JsonError> unicode_escape(std::size_t at) {
        char32_t code = 0;
        for (std::size_t digit_index = 0; digit_index < UNICODE_ESCAPE_DIGITS; ++digit_index) {
            const std::optional<char32_t> character = bump();
            const std::optional<std::uint32_t> digit =
                character.has_value() ? hex_digit(*character) : std::nullopt;
            if (!digit.has_value()) {
                return failure(JsonError::Kind::InvalidEscape, at);
            }
            code = (code * HEX_RADIX) + *digit;
        }
        if (code >= FIRST_SURROGATE && code <= LAST_SURROGATE) {
            return failure(JsonError::Kind::InvalidEscape, at);
        }
        return code;
    }

    static std::expected<std::size_t, JsonError> deeper(std::size_t depth) {
        if (depth + 1 > MAX_DEPTH) {
            return failure(JsonError::Kind::TooDeep);
        }
        return depth + 1;
    }

    /// After an element: `,` continues the list, `closing` ends it, anything else is an error.
    std::expected<bool, JsonError> separator(char32_t closing) {
        skip_whitespace();
        const std::optional<char32_t> next = bump();
        if (!next.has_value()) {
            return failure(JsonError::Kind::UnexpectedEnd);
        }
        if (*next == U',') {
            return true;
        }
        if (*next == closing) {
            return false;
        }
        return unexpected(*next);
    }

    std::expected<Json, JsonError> array(std::size_t depth) {
        const auto inner = deeper(depth);
        if (!inner.has_value()) {
            return std::unexpected(inner.error());
        }
        if (const auto opened = expect(U'['); !opened.has_value()) {
            return std::unexpected(opened.error());
        }
        Json::Array items;
        skip_whitespace();
        if (peek() == U']') {
            bump();
            return Json::array(std::move(items));
        }
        while (true) {
            auto item = value_at(*inner);
            if (!item.has_value()) {
                return item;
            }
            items.push_back(std::move(*item));
            const auto more = separator(U']');
            if (!more.has_value()) {
                return std::unexpected(more.error());
            }
            if (!*more) {
                return Json::array(std::move(items));
            }
        }
    }

    std::expected<Json, JsonError> object(std::size_t depth) {
        const auto inner = deeper(depth);
        if (!inner.has_value()) {
            return std::unexpected(inner.error());
        }
        if (const auto opened = expect(U'{'); !opened.has_value()) {
            return std::unexpected(opened.error());
        }
        Json::Members members;
        skip_whitespace();
        if (peek() == U'}') {
            bump();
            return Json::object_from(std::move(members));
        }
        while (true) {
            skip_whitespace();
            auto key = string();
            if (!key.has_value()) {
                return std::unexpected(key.error());
            }
            skip_whitespace();
            if (const auto colon = expect(U':'); !colon.has_value()) {
                return std::unexpected(colon.error());
            }
            auto member = value_at(*inner);
            if (!member.has_value()) {
                return member;
            }
            members.emplace_back(std::move(*key), std::move(*member));
            const auto more = separator(U'}');
            if (!more.has_value()) {
                return std::unexpected(more.error());
            }
            if (!*more) {
                return Json::object_from(std::move(members));
            }
        }
    }

    std::string_view text_;
    std::size_t position_ = 0;
};

std::string debug_char(char32_t character) {
    switch (character) {
    case U'\n':
        return "'\\n'";
    case U'\r':
        return "'\\r'";
    case U'\t':
        return "'\\t'";
    case U'\'':
        return "'\\''";
    case U'\\':
        return "'\\\\'";
    default:
        break;
    }
    if (character < CONTROL_LIMIT) {
        return std::format("'\\u{{{:x}}}'", static_cast<unsigned>(character));
    }
    std::string text = "'";
    append_utf8(text, character);
    return text + "'";
}

} // namespace

std::string describe(const JsonError& error) {
    switch (error.kind) {
    case JsonError::Kind::UnexpectedEnd:
        return "json ends too early";
    case JsonError::Kind::Unexpected:
        return std::format("unexpected {} at byte {}", debug_char(error.found), error.position);
    case JsonError::Kind::InvalidNumber:
        return std::format("unsupported number at byte {}", error.position);
    case JsonError::Kind::InvalidEscape:
        return std::format("invalid string escape at byte {}", error.position);
    case JsonError::Kind::TooDeep:
        return "json is nested too deeply";
    case JsonError::Kind::TrailingData:
        return std::format("data after the json value at byte {}", error.position);
    }
    std::unreachable();
}

Json Json::null() {
    return Json(Storage{std::monostate{}});
}

Json Json::boolean(bool value) {
    return Json(Storage{value});
}

Json Json::unsigned_number(std::uint64_t value) {
    return Json(Storage{value});
}

Json Json::signed_number(std::int64_t value) {
    return Json(Storage{value});
}

Json Json::hundredths(std::uint32_t raw) {
    return Json(Storage{JsonHundredths{raw}});
}

Json Json::text(std::string_view text) {
    return Json(Storage{std::string(text)});
}

Json Json::array(Array items) {
    return Json(Storage{std::move(items)});
}

Json Json::object(std::initializer_list<std::pair<std::string_view, Json>> fields) {
    Members members;
    members.reserve(fields.size());
    for (const auto& [key, value] : fields) {
        members.emplace_back(std::string(key), value);
    }
    return Json(Storage{std::move(members)});
}

Json Json::object_from(Members members) {
    return Json(Storage{std::move(members)});
}

Json Json::or_null(std::optional<Json> value) {
    return value.has_value() ? std::move(*value) : null();
}

void Json::write_to(std::string& output) const {
    struct Writer {
        // A short-lived visitor local to this function: the reference cannot dangle.
        // NOLINTNEXTLINE(cppcoreguidelines-avoid-const-or-ref-data-members)
        std::string& output;

        void operator()(std::monostate /*unused*/) const {
            output += "null";
        }
        void operator()(bool value) const {
            output += value ? "true" : "false";
        }
        void operator()(std::uint64_t value) const {
            output += std::to_string(value);
        }
        void operator()(std::int64_t value) const {
            output += std::to_string(value);
        }
        void operator()(JsonHundredths value) const {
            output += std::format("{}.{:02}", value.raw / HUNDRED, value.raw % HUNDRED);
        }
        void operator()(const std::string& value) const {
            write_string(value, output);
        }
        void operator()(const Array& items) const {
            write_list(
                items, output, '[', ']', [this](const Json& item) { item.write_to(output); });
        }
        void operator()(const Members& members) const {
            write_list(members, output, '{', '}', [this](const auto& member) {
                write_string(member.first, output);
                output += ':';
                member.second.write_to(output);
            });
        }
    };
    std::visit(Writer{output}, storage_);
}

std::string Json::render() const {
    std::string output;
    write_to(output);
    return output;
}

std::expected<Json, JsonError> Json::parse(std::string_view text) {
    return Parser(text).parse_document();
}

const Json* Json::get(std::string_view key) const noexcept {
    const auto* members = std::get_if<Members>(&storage_);
    if (members == nullptr) {
        return nullptr;
    }
    for (const auto& [name, value] : *members) {
        if (name == key) {
            return &value;
        }
    }
    return nullptr;
}

bool Json::is_null() const noexcept {
    return std::holds_alternative<std::monostate>(storage_);
}

std::optional<std::uint64_t> Json::as_u64() const noexcept {
    if (const auto* value = std::get_if<std::uint64_t>(&storage_)) {
        return *value;
    }
    return std::nullopt;
}

std::optional<std::int64_t> Json::as_i64() const noexcept {
    if (const auto* value = std::get_if<std::int64_t>(&storage_)) {
        return *value;
    }
    const auto* value = std::get_if<std::uint64_t>(&storage_);
    if (value != nullptr &&
        *value <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        return static_cast<std::int64_t>(*value);
    }
    return std::nullopt;
}

std::optional<std::uint32_t> Json::as_hundredths() const noexcept {
    if (const auto* value = std::get_if<JsonHundredths>(&storage_)) {
        return value->raw;
    }
    if (const auto* whole = std::get_if<std::uint64_t>(&storage_)) {
        if (*whole > std::numeric_limits<std::uint32_t>::max()) {
            return std::nullopt;
        }
        const auto scaled = checked_mul(*whole, HUNDRED);
        if (scaled.has_value() && *scaled <= std::numeric_limits<std::uint32_t>::max()) {
            return static_cast<std::uint32_t>(*scaled);
        }
    }
    return std::nullopt;
}

std::optional<std::string_view> Json::as_str() const noexcept {
    if (const auto* value = std::get_if<std::string>(&storage_)) {
        return std::string_view(*value);
    }
    return std::nullopt;
}

const Json::Array* Json::as_array() const noexcept {
    return std::get_if<Array>(&storage_);
}

} // namespace borba::core
