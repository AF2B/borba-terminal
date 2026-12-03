#include "borba/core/text.hpp"

#include <algorithm>
#include <cstring>

namespace borba::core {

namespace {

constexpr unsigned char UTF8_CONTINUATION_MASK = 0xC0;
constexpr unsigned char UTF8_CONTINUATION_TAG = 0x80;
constexpr char32_t REPLACEMENT = 0xFFFD;
constexpr char32_t MAX_CODE_POINT = 0x10FFFF;
constexpr char32_t ONE_BYTE_LIMIT = 0x80;
constexpr char32_t TWO_BYTE_LIMIT = 0x800;
constexpr char32_t THREE_BYTE_LIMIT = 0x10000;
constexpr unsigned SIX_BITS = 6;
constexpr unsigned TWELVE_BITS = 12;
constexpr unsigned EIGHTEEN_BITS = 18;
constexpr unsigned CONTINUATION_PAYLOAD = 0x3F;
constexpr unsigned TWO_BYTE_LEAD = 0xC0;
constexpr unsigned THREE_BYTE_LEAD = 0xE0;
constexpr unsigned FOUR_BYTE_LEAD = 0xF0;
constexpr unsigned TWO_BYTE_MASK = 0xE0;
constexpr unsigned THREE_BYTE_MASK = 0xF0;
constexpr unsigned FOUR_BYTE_MASK = 0xF8;
constexpr unsigned TWO_BYTE_PAYLOAD = 0x1F;
constexpr unsigned THREE_BYTE_PAYLOAD = 0x0F;
constexpr unsigned FOUR_BYTE_PAYLOAD = 0x07;
constexpr std::size_t TWO_BYTES = 2;
constexpr std::size_t THREE_BYTES = 3;
constexpr std::size_t FOUR_BYTES = 4;

bool is_continuation(unsigned char byte) noexcept {
    return (byte & UTF8_CONTINUATION_MASK) == UTF8_CONTINUATION_TAG;
}

} // namespace

bool all_ascii_digits(std::string_view text) noexcept {
    return !text.empty() && std::ranges::all_of(text, is_ascii_digit);
}

std::optional<SplitPair> split_once(std::string_view text, char separator) noexcept {
    const std::size_t position = text.find(separator);
    if (position == std::string_view::npos) {
        return std::nullopt;
    }
    return SplitPair{text.substr(0, position), text.substr(position + 1)};
}

std::optional<SplitPair> rsplit_once(std::string_view text, char separator) noexcept {
    const std::size_t position = text.rfind(separator);
    if (position == std::string_view::npos) {
        return std::nullopt;
    }
    return SplitPair{text.substr(0, position), text.substr(position + 1)};
}

std::optional<std::string_view>
strip_prefix(std::string_view text, std::string_view prefix) noexcept {
    if (!text.starts_with(prefix)) {
        return std::nullopt;
    }
    return text.substr(prefix.size());
}

std::optional<std::string_view>
strip_suffix(std::string_view text, std::string_view suffix) noexcept {
    if (!text.ends_with(suffix)) {
        return std::nullopt;
    }
    return text.substr(0, text.size() - suffix.size());
}

std::string_view trim_start(std::string_view text) noexcept {
    while (!text.empty() && is_ascii_whitespace(text.front())) {
        text.remove_prefix(1);
    }
    return text;
}

std::string_view trim_end(std::string_view text) noexcept {
    while (!text.empty() && is_ascii_whitespace(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

std::string_view trim(std::string_view text) noexcept {
    return trim_end(trim_start(text));
}

std::optional<std::string_view> Tokens::next() noexcept {
    rest_ = trim_start(rest_);
    if (rest_.empty()) {
        return std::nullopt;
    }
    std::size_t length = 0;
    while (length < rest_.size() && !is_ascii_whitespace(rest_[length])) {
        ++length;
    }
    const std::string_view token = rest_.substr(0, length);
    rest_.remove_prefix(length);
    return token;
}

std::optional<std::string_view> Lines::next() noexcept {
    if (rest_.empty()) {
        return std::nullopt;
    }
    const std::size_t newline = rest_.find('\n');
    std::string_view line = rest_.substr(0, newline);
    rest_ = newline == std::string_view::npos ? std::string_view{} : rest_.substr(newline + 1);
    if (line.ends_with('\r')) {
        line.remove_suffix(1);
    }
    return line;
}

DecodedChar decode_utf8(std::string_view text, std::size_t position) noexcept {
    const DecodedChar invalid{REPLACEMENT, 1};
    if (position >= text.size()) {
        return invalid;
    }
    const auto lead = static_cast<unsigned char>(text[position]);
    if (lead < ONE_BYTE_LIMIT) {
        return {lead, 1};
    }

    std::size_t length = 0;
    char32_t code_point = 0;
    if ((lead & TWO_BYTE_MASK) == TWO_BYTE_LEAD) {
        length = TWO_BYTES;
        code_point = lead & TWO_BYTE_PAYLOAD;
    } else if ((lead & THREE_BYTE_MASK) == THREE_BYTE_LEAD) {
        length = THREE_BYTES;
        code_point = lead & THREE_BYTE_PAYLOAD;
    } else if ((lead & FOUR_BYTE_MASK) == FOUR_BYTE_LEAD) {
        length = FOUR_BYTES;
        code_point = lead & FOUR_BYTE_PAYLOAD;
    } else {
        return invalid;
    }
    if (position + length > text.size()) {
        return invalid;
    }
    for (std::size_t offset = 1; offset < length; ++offset) {
        const auto next = static_cast<unsigned char>(text[position + offset]);
        if (!is_continuation(next)) {
            return invalid;
        }
        code_point = (code_point << SIX_BITS) | (next & CONTINUATION_PAYLOAD);
    }
    return {code_point, length};
}

void append_utf8(std::string& text, char32_t code_point) {
    if (code_point > MAX_CODE_POINT) {
        code_point = REPLACEMENT;
    }
    if (code_point < ONE_BYTE_LIMIT) {
        text += static_cast<char>(code_point);
    } else if (code_point < TWO_BYTE_LIMIT) {
        text += static_cast<char>(TWO_BYTE_LEAD | (code_point >> SIX_BITS));
        text += static_cast<char>(UTF8_CONTINUATION_TAG | (code_point & CONTINUATION_PAYLOAD));
    } else if (code_point < THREE_BYTE_LIMIT) {
        text += static_cast<char>(THREE_BYTE_LEAD | (code_point >> TWELVE_BITS));
        text += static_cast<char>(
            UTF8_CONTINUATION_TAG | ((code_point >> SIX_BITS) & CONTINUATION_PAYLOAD));
        text += static_cast<char>(UTF8_CONTINUATION_TAG | (code_point & CONTINUATION_PAYLOAD));
    } else {
        text += static_cast<char>(FOUR_BYTE_LEAD | (code_point >> EIGHTEEN_BITS));
        text += static_cast<char>(
            UTF8_CONTINUATION_TAG | ((code_point >> TWELVE_BITS) & CONTINUATION_PAYLOAD));
        text += static_cast<char>(
            UTF8_CONTINUATION_TAG | ((code_point >> SIX_BITS) & CONTINUATION_PAYLOAD));
        text += static_cast<char>(UTF8_CONTINUATION_TAG | (code_point & CONTINUATION_PAYLOAD));
    }
}

bool is_valid_utf8(std::string_view bytes) noexcept {
    constexpr std::size_t WORD = sizeof(std::uint64_t);
    constexpr std::uint64_t HIGH_BITS = 0x8080808080808080ULL;
    std::size_t position = 0;
    while (position < bytes.size()) {
        if (position + WORD <= bytes.size()) {
            std::uint64_t word = 0;
            std::memcpy(&word, bytes.substr(position, WORD).data(), WORD);
            if ((word & HIGH_BITS) == 0) {
                position += WORD;
                continue;
            }
        }
        const DecodedChar decoded = decode_utf8(bytes, position);
        if (decoded.code_point == REPLACEMENT && decoded.length == 1) {
            return false;
        }
        position += decoded.length;
    }
    return true;
}

std::string_view valid_utf8(std::string_view bytes, std::string& scratch) {
    if (is_valid_utf8(bytes)) {
        return bytes;
    }
    scratch = lossy_utf8(bytes);
    return scratch;
}

std::string lossy_utf8(std::string_view bytes) {
    if (is_valid_utf8(bytes)) {
        return std::string(bytes);
    }
    std::string valid;
    valid.reserve(bytes.size());
    std::size_t position = 0;
    while (position < bytes.size()) {
        const DecodedChar decoded = decode_utf8(bytes, position);
        if (decoded.code_point == REPLACEMENT && decoded.length == 1) {
            append_utf8(valid, REPLACEMENT);
        } else {
            valid.append(bytes.substr(position, decoded.length));
        }
        position += decoded.length;
    }
    return valid;
}

std::size_t display_width(std::string_view text) noexcept {
    return static_cast<std::size_t>(std::ranges::count_if(text, [](char byte) {
        return (static_cast<unsigned char>(byte) & UTF8_CONTINUATION_MASK) != UTF8_CONTINUATION_TAG;
    }));
}

std::string pad_left(std::string_view text, std::size_t width) {
    const std::size_t current = display_width(text);
    std::string padded(current < width ? width - current : 0, ' ');
    padded += text;
    return padded;
}

std::string pad_right(std::string_view text, std::size_t width) {
    const std::size_t current = display_width(text);
    std::string padded(text);
    padded.append(current < width ? width - current : 0, ' ');
    return padded;
}

namespace {

char lower_ascii(char character) noexcept {
    return character >= 'A' && character <= 'Z' ? static_cast<char>(character - 'A' + 'a')
                                                : character;
}

} // namespace

bool contains_ignoring_ascii_case(std::string_view text, std::string_view lowered_needle) noexcept {
    return !std::ranges::search(
                text,
                lowered_needle,
                [](char left, char right) { return lower_ascii(left) == right; })
                .empty() ||
           lowered_needle.empty();
}

std::string to_lower_ascii(std::string_view text) {
    std::string lowered(text);
    std::ranges::transform(lowered, lowered.begin(), [](char character) {
        return character >= 'A' && character <= 'Z' ? static_cast<char>(character - 'A' + 'a')
                                                    : character;
    });
    return lowered;
}

std::string to_upper_ascii(std::string_view text) {
    std::string raised(text);
    std::ranges::transform(raised, raised.begin(), [](char character) {
        return character >= 'a' && character <= 'z' ? static_cast<char>(character - 'a' + 'A')
                                                    : character;
    });
    return raised;
}

std::string replace_all(std::string_view text, std::string_view from, std::string_view to) {
    if (from.empty()) {
        return std::string(text);
    }
    std::string rewritten;
    rewritten.reserve(text.size());
    while (true) {
        const std::size_t position = text.find(from);
        if (position == std::string_view::npos) {
            break;
        }
        rewritten.append(text.substr(0, position));
        rewritten.append(to);
        text.remove_prefix(position + from.size());
    }
    rewritten.append(text);
    return rewritten;
}

} // namespace borba::core
