#include "borba/core/identity.hpp"

#include <algorithm>
#include <array>
#include <span>

#include "borba/core/text.hpp"

namespace borba::core {

namespace {

constexpr char PASSWD_SEPARATOR = ':';
constexpr char COMMENT_PREFIX = '#';
constexpr std::string_view CGROUP_V2_PREFIX = "0::";
constexpr char CGROUP_SEPARATOR = '/';
/// Endings of a name that systemd gave to a cgroup, as opposed to a group a program made inside it.
constexpr std::array<std::string_view, 10> SYSTEMD_SUFFIXES = {
    ".service",
    ".scope",
    ".slice",
    ".mount",
    ".socket",
    ".swap",
    ".path",
    ".timer",
    ".target",
    ".automount"};
constexpr std::array<std::string_view, 2> RUNNING_UNIT_SUFFIXES = {".service", ".scope"};

bool ends_with_any(std::string_view name, std::span<const std::string_view> suffixes) noexcept {
    return std::ranges::any_of(
        suffixes, [name](std::string_view suffix) { return name.ends_with(suffix); });
}

/// The unit a cgroup path stands for.
///
/// A program may make groups of its own inside a unit (`libpod-<id>.scope/container`), and a
/// process in one of them still belongs to the unit around it. So when the last component is not a
/// name systemd gave, the nearest service or scope above it is the unit; without one, the last
/// component stands.
std::string_view unit_of_path(std::string_view path) noexcept {
    const std::size_t last_slash = path.rfind(CGROUP_SEPARATOR);
    const std::string_view leaf =
        last_slash == std::string_view::npos ? path : path.substr(last_slash + 1);
    if (ends_with_any(leaf, SYSTEMD_SUFFIXES)) {
        return leaf;
    }
    std::string_view above =
        last_slash == std::string_view::npos ? std::string_view{} : path.substr(0, last_slash);
    while (!above.empty()) {
        const std::size_t slash = above.rfind(CGROUP_SEPARATOR);
        const std::string_view component =
            slash == std::string_view::npos ? above : above.substr(slash + 1);
        if (ends_with_any(component, RUNNING_UNIT_SUFFIXES)) {
            return component;
        }
        above = slash == std::string_view::npos ? std::string_view{} : above.substr(0, slash);
    }
    return leaf;
}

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
        return unit_of_path(remaining);
    }
    return std::nullopt;
}

} // namespace borba::core
