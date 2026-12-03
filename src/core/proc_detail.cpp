#include "borba/core/proc_detail.hpp"

#include "borba/core/sockets.hpp"
#include "borba/core/text.hpp"

namespace borba::core {

namespace {

constexpr std::size_t LIMIT_NAME_WIDTH = 25;
constexpr std::string_view PIPE_PREFIX = "pipe:[";
constexpr std::string_view ANON_PREFIX = "anon_inode:";
constexpr char PATH_ROOT = '/';
constexpr char STATUS_SEPARATOR = ':';

std::optional<Limit> parse_limit_line(std::string_view line) {
    if (line.size() < LIMIT_NAME_WIDTH) {
        return std::nullopt;
    }
    const std::string_view name = trim(line.substr(0, LIMIT_NAME_WIDTH));
    Tokens values(line.substr(LIMIT_NAME_WIDTH));
    const auto soft = values.next();
    const auto hard = values.next();
    if (name.empty() || !soft.has_value() || !hard.has_value()) {
        return std::nullopt;
    }
    return Limit{
        .name = std::string(name),
        .soft = std::string(*soft),
        .hard = std::string(*hard),
        .unit = std::string(values.next().value_or(std::string_view{})),
    };
}

std::string_view trim_brackets(std::string_view text) noexcept {
    while (text.starts_with('[')) {
        text.remove_prefix(1);
    }
    while (text.ends_with(']')) {
        text.remove_suffix(1);
    }
    return text;
}

} // namespace

FdKind classify_fd_target(std::string_view target) {
    if (const auto inode = parse_socket_link(target)) {
        return fd_kind::Socket{*inode};
    }
    if (target.starts_with(PIPE_PREFIX)) {
        return fd_kind::Pipe{};
    }
    if (const auto kind = strip_prefix(target, ANON_PREFIX)) {
        return fd_kind::Anonymous{std::string(trim_brackets(*kind))};
    }
    if (target.starts_with(PATH_ROOT)) {
        return fd_kind::Path{std::string(target)};
    }
    return fd_kind::Other{std::string(target)};
}

std::vector<Limit> parse_limits(std::string_view text) {
    std::vector<Limit> limits;

    Lines lines(text);
    if (!lines.next().has_value()) { // the header line
        return limits;
    }
    while (const auto line = lines.next()) {
        if (auto limit = parse_limit_line(*line)) {
            limits.push_back(std::move(*limit));
        }
    }
    return limits;
}

std::optional<Bytes> status_size(std::string_view text, std::string_view key) noexcept {
    Lines lines(text);
    while (const auto line = lines.next()) {
        const auto pair = split_once(*line, STATUS_SEPARATOR);
        if (!pair.has_value() || pair->first != key) {
            continue;
        }
        Tokens value(pair->second);
        const auto kib = value.next().and_then(
            [](std::string_view token) { return parse_number<std::uint64_t>(token); });
        if (!kib.has_value()) {
            return std::nullopt;
        }
        return Bytes::from_kib(*kib);
    }
    return std::nullopt;
}

} // namespace borba::core
