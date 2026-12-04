#include "features/cgroups/cgroup.hpp"

#include <array>
#include <utility>

#include "borba/core/checked.hpp"
#include "borba/core/text.hpp"

namespace borba::core {

namespace {

constexpr std::string_view SERVICE_SUFFIX = ".service";
constexpr std::string_view SCOPE_SUFFIX = ".scope";
constexpr std::string_view SLICE_SUFFIX = ".slice";
constexpr std::string_view USAGE_KEY = "usage_usec";
constexpr std::string_view READ_KEY = "rbytes";
constexpr std::string_view WRITTEN_KEY = "wbytes";
constexpr char KEY_VALUE_SEPARATOR = '=';
constexpr std::string_view ESCAPE_PREFIX = "\\x";
constexpr std::size_t ESCAPE_LENGTH = 4;
constexpr std::size_t ESCAPE_DIGITS_AT = 2;
constexpr int HEX_RADIX = 16;

bool has_suffix(std::string_view name, std::string_view suffix) noexcept {
    return name.size() > suffix.size() && name.ends_with(suffix);
}

} // namespace

std::optional<CgroupKind> cgroup_kind_of(std::string_view name) noexcept {
    if (has_suffix(name, SERVICE_SUFFIX)) {
        return CgroupKind::Service;
    }
    if (has_suffix(name, SCOPE_SUFFIX)) {
        return CgroupKind::Scope;
    }
    if (has_suffix(name, SLICE_SUFFIX)) {
        return CgroupKind::Slice;
    }
    return std::nullopt;
}

std::string_view cgroup_kind_name(CgroupKind kind) noexcept {
    switch (kind) {
    case CgroupKind::Service:
        return "service";
    case CgroupKind::Scope:
        return "scope";
    case CgroupKind::Slice:
        return "slice";
    }
    std::unreachable();
}

std::optional<CgroupKind> cgroup_kind_from_name(std::string_view name) noexcept {
    constexpr std::array<CgroupKind, 3> KINDS = {
        CgroupKind::Service, CgroupKind::Scope, CgroupKind::Slice};
    for (const CgroupKind kind : KINDS) {
        if (cgroup_kind_name(kind) == name) {
            return kind;
        }
    }
    return std::nullopt;
}

std::string_view describe(CgroupError error) noexcept {
    switch (error) {
    case CgroupError::MissingField:
        return "a counter is missing";
    case CgroupError::InvalidNumber:
        return "a counter is not an unsigned integer";
    }
    std::unreachable();
}

std::expected<std::uint64_t, CgroupError> parse_cpu_usage(std::string_view text) {
    Lines lines(text);
    while (const auto line = lines.next()) {
        Tokens fields(*line);
        const auto key = fields.next();
        if (!key.has_value() || *key != USAGE_KEY) {
            continue;
        }
        const auto value = fields.next();
        if (!value.has_value()) {
            return std::unexpected(CgroupError::MissingField);
        }
        const auto usage = parse_number<std::uint64_t>(*value);
        if (!usage.has_value()) {
            return std::unexpected(CgroupError::InvalidNumber);
        }
        return *usage;
    }
    return std::unexpected(CgroupError::MissingField);
}

std::expected<std::uint64_t, CgroupError> parse_counter(std::string_view text) {
    const std::string_view trimmed = trim(text);
    if (trimmed.empty()) {
        return std::unexpected(CgroupError::MissingField);
    }
    const auto value = parse_number<std::uint64_t>(trimmed);
    if (!value.has_value()) {
        return std::unexpected(CgroupError::InvalidNumber);
    }
    return *value;
}

std::expected<CgroupIo, CgroupError> parse_io_stat(std::string_view text) {
    std::uint64_t read = 0;
    std::uint64_t written = 0;
    Lines lines(text);
    while (const auto line = lines.next()) {
        Tokens fields(*line);
        static_cast<void>(fields.next()); // the device, `253:0`
        while (const auto field = fields.next()) {
            const auto pair = split_once(*field, KEY_VALUE_SEPARATOR);
            if (!pair.has_value()) {
                continue;
            }
            std::uint64_t* target = nullptr;
            if (pair->first == READ_KEY) {
                target = &read;
            } else if (pair->first == WRITTEN_KEY) {
                target = &written;
            }
            if (target == nullptr) {
                continue;
            }
            const auto amount = parse_number<std::uint64_t>(pair->second);
            const auto sum = amount.has_value() ? checked_add(*target, *amount) : std::nullopt;
            if (!sum.has_value()) {
                return std::unexpected(CgroupError::InvalidNumber);
            }
            *target = *sum;
        }
    }
    return CgroupIo{.read = Bytes(read), .written = Bytes(written)};
}

std::optional<Permille> cgroup_permille(
    std::uint64_t previous, std::uint64_t current, std::chrono::milliseconds elapsed) noexcept {
    if (elapsed.count() <= 0 || current < previous) {
        return std::nullopt;
    }
    return Permille((current - previous) / static_cast<std::uint64_t>(elapsed.count()));
}

std::string unescape_unit_name(std::string_view directory_name) {
    std::string name;
    name.reserve(directory_name.size());
    std::size_t position = 0;
    while (position < directory_name.size()) {
        const std::string_view rest = directory_name.substr(position);
        if (rest.starts_with(ESCAPE_PREFIX) && rest.size() >= ESCAPE_LENGTH) {
            const auto code = parse_number<std::uint8_t>(
                rest.substr(ESCAPE_DIGITS_AT, ESCAPE_LENGTH - ESCAPE_DIGITS_AT), HEX_RADIX);
            if (code.has_value()) {
                name.push_back(static_cast<char>(*code));
                position += ESCAPE_LENGTH;
                continue;
            }
        }
        name.push_back(rest.front());
        ++position;
    }
    return name;
}

} // namespace borba::core
