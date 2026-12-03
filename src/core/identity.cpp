#include "borba/core/identity.hpp"

#include "borba/core/text.hpp"

namespace borba::core {

namespace {

constexpr char PASSWD_SEPARATOR = ':';
constexpr char COMMENT_PREFIX = '#';
constexpr std::string_view CGROUP_V2_PREFIX = "0::";
constexpr char CGROUP_SEPARATOR = '/';

struct PasswdEntry {
    std::string_view name;
    Uid uid;
};

std::optional<PasswdEntry> parse_passwd_line(std::string_view line) {
    const auto name_and_rest = split_once(line, PASSWD_SEPARATOR);
    if (!name_and_rest.has_value() || name_and_rest->first.empty()) {
        return std::nullopt;
    }
    // Fields: name, password, uid, ...
    const auto password_and_rest = split_once(name_and_rest->second, PASSWD_SEPARATOR);
    if (!password_and_rest.has_value()) {
        return std::nullopt;
    }
    const std::string_view uid_field =
        password_and_rest->second.substr(0, password_and_rest->second.find(PASSWD_SEPARATOR));
    const auto uid = parse_number<std::uint32_t>(uid_field);
    if (!uid.has_value()) {
        return std::nullopt;
    }
    return PasswdEntry{name_and_rest->first, Uid(*uid)};
}

} // namespace

UserTable UserTable::parse(std::string_view text) {
    std::size_t line_count = 0;
    Lines counter(text);
    while (counter.next().has_value()) {
        ++line_count;
    }

    UserTable table;
    table.names_.reserve(line_count);

    Lines lines(text);
    while (const std::optional<std::string_view> line = lines.next()) {
        const std::string_view trimmed = trim(*line);
        if (trimmed.empty() || trimmed.front() == COMMENT_PREFIX) {
            continue;
        }
        const auto entry = parse_passwd_line(trimmed);
        if (!entry.has_value()) {
            ++table.skipped_;
            continue;
        }
        table.names_.try_emplace(entry->uid, std::string(entry->name));
    }
    return table;
}

std::optional<std::string_view> UserTable::name_of(Uid uid) const noexcept {
    const auto found = names_.find(uid);
    if (found == names_.end()) {
        return std::nullopt;
    }
    return std::string_view(found->second);
}

std::optional<std::string_view> parse_cgroup_unit(std::string_view text) noexcept {
    Lines lines(text);
    while (const std::optional<std::string_view> line = lines.next()) {
        const auto path = strip_prefix(*line, CGROUP_V2_PREFIX);
        if (!path.has_value()) {
            continue;
        }
        std::string_view remaining = *path;
        while (!remaining.empty() && remaining.back() == CGROUP_SEPARATOR) {
            remaining.remove_suffix(1);
        }
        if (remaining.empty()) {
            return std::nullopt;
        }
        const std::size_t slash = remaining.rfind(CGROUP_SEPARATOR);
        return slash == std::string_view::npos ? remaining : remaining.substr(slash + 1);
    }
    return std::nullopt;
}

} // namespace borba::core
