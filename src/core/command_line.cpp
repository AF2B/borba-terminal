#include "borba/core/command_line.hpp"

#include <utility>

namespace borba::core {

namespace {

constexpr char QUOTE = '"';

bool is_separator(char character) noexcept {
    return character == ' ' || character == '\t';
}

bool needs_quotes(const std::string& word) noexcept {
    if (word.empty()) {
        return true;
    }
    return word.find_first_of(" \t") != std::string::npos && !word.contains(QUOTE);
}

} // namespace

std::string_view describe(CommandLineError error) noexcept {
    switch (error) {
    case CommandLineError::UnclosedQuote:
        return "a double quote is never closed";
    }
    std::unreachable();
}

std::expected<std::vector<std::string>, CommandLineError>
split_command_line(std::string_view line) {
    std::vector<std::string> words;
    std::string word;
    bool in_word = false;
    bool in_quotes = false;
    for (const char character : line) {
        if (character == QUOTE) {
            in_quotes = !in_quotes;
            in_word = true;
        } else if (!in_quotes && is_separator(character)) {
            if (in_word) {
                words.push_back(std::move(word));
                word.clear();
                in_word = false;
            }
        } else {
            word.push_back(character);
            in_word = true;
        }
    }
    if (in_quotes) {
        return std::unexpected(CommandLineError::UnclosedQuote);
    }
    if (in_word) {
        words.push_back(std::move(word));
    }
    return words;
}

std::string join_command_line(const std::vector<std::string>& words) {
    std::string line;
    for (const std::string& word : words) {
        if (!line.empty()) {
            line += ' ';
        }
        if (needs_quotes(word)) {
            line += QUOTE;
            line += word;
            line += QUOTE;
        } else {
            line += word;
        }
    }
    return line;
}

} // namespace borba::core
