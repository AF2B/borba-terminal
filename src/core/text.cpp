#include "borba/core/text.hpp"

#include <algorithm>

namespace borba::core {

namespace {

constexpr unsigned char UTF8_CONTINUATION_MASK = 0xC0;
constexpr unsigned char UTF8_CONTINUATION_TAG = 0x80;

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

std::string to_lower_ascii(std::string_view text) {
    std::string lowered(text);
    std::ranges::transform(lowered, lowered.begin(), [](char character) {
        return character >= 'A' && character <= 'Z' ? static_cast<char>(character - 'A' + 'a')
                                                    : character;
    });
    return lowered;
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
