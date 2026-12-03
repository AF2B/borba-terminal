#include "borba/core/services.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "borba/core/text.hpp"

namespace borba::core {

namespace {

constexpr std::string_view ARROW = "->";
constexpr std::string_view FILES_HEADER = "%FILES%";
constexpr char SECTION_MARK = '%';
constexpr char DIRECTORY_SUFFIX = '/';
constexpr char PACKAGE_SEPARATOR = '-';
constexpr std::array<std::string_view, 2> PACNEW_SUFFIXES = {".pacnew", ".pacsave"};
constexpr std::string_view DELETED_MARK = " (deleted)";
constexpr std::string_view SHARED_OBJECT_MARK = ".so";
constexpr std::size_t MAPS_PATH_FIELDS = 6;
constexpr std::size_t UNIT_COLUMNS = 4;
constexpr std::string_view WHITESPACE = " \t";

std::optional<UnitRow> parse_unit_line(std::string_view line) {
    Tokens tokens(line);
    std::array<std::string_view, UNIT_COLUMNS> columns{};
    for (std::string_view& column : columns) {
        column = tokens.next().value_or(std::string_view{});
    }
    [[maybe_unused]] const auto [name, load, active, sub] = columns;

    const std::optional<ActiveState> state = active_state_from_name(active);
    if (!state.has_value()) {
        return std::nullopt;
    }
    return UnitRow(
        std::string(name),
        *state,
        std::string(sub),
        std::string(trim_end(trim_start(tokens.rest()))));
}

/// The text after `skipped` single-whitespace separators, as `splitn` leaves it.
std::optional<std::string_view> after_separators(std::string_view line, std::size_t skipped) {
    std::string_view rest = line;
    for (std::size_t index = 0; index < skipped; ++index) {
        const std::size_t split = rest.find_first_of(WHITESPACE);
        if (split == std::string_view::npos) {
            return std::nullopt;
        }
        rest = rest.substr(split + 1);
    }
    return rest;
}

} // namespace

std::optional<ActiveState> active_state_from_name(std::string_view text) noexcept {
    if (text == "active") {
        return ActiveState::Active;
    }
    if (text == "reloading") {
        return ActiveState::Reloading;
    }
    if (text == "inactive") {
        return ActiveState::Inactive;
    }
    if (text == "failed") {
        return ActiveState::Failed;
    }
    if (text == "activating") {
        return ActiveState::Activating;
    }
    if (text == "deactivating") {
        return ActiveState::Deactivating;
    }
    if (text == "maintenance") {
        return ActiveState::Maintenance;
    }
    if (text == "refreshing") {
        return ActiveState::Refreshing;
    }
    return std::nullopt;
}

std::string_view active_state_name(ActiveState state) noexcept {
    switch (state) {
    case ActiveState::Active:
        return "active";
    case ActiveState::Reloading:
        return "reloading";
    case ActiveState::Inactive:
        return "inactive";
    case ActiveState::Failed:
        return "failed";
    case ActiveState::Activating:
        return "activating";
    case ActiveState::Deactivating:
        return "deactivating";
    case ActiveState::Maintenance:
        return "maintenance";
    case ActiveState::Refreshing:
        return "refreshing";
    }
    std::unreachable();
}

UnitList parse_systemctl_units(std::string_view text) {
    std::vector<UnitRow> units;
    std::size_t skipped = 0;

    Lines lines(text);
    while (const auto line = lines.next()) {
        if (trim(*line).empty()) {
            continue;
        }
        if (auto unit = parse_unit_line(*line)) {
            units.push_back(std::move(*unit));
        } else {
            ++skipped;
        }
    }
    return {std::move(units), skipped};
}

std::string describe(const PackageLineError& error) {
    return "unrecognized package line: \"" + error.line + "\"";
}

std::expected<std::vector<Upgrade>, PackageLineError> parse_upgrades(std::string_view text) {
    std::vector<Upgrade> upgrades;

    Lines lines(text);
    while (const auto line = lines.next()) {
        if (trim(*line).empty()) {
            continue;
        }
        Tokens tokens(*line);
        const auto name = tokens.next();
        const auto from = tokens.next();
        const auto arrow = tokens.next();
        const auto to = tokens.next();
        if (!name.has_value() || !from.has_value() || arrow != ARROW || !to.has_value()) {
            return std::unexpected(PackageLineError{std::string(*line)});
        }
        upgrades.emplace_back(std::string(*name), std::string(*from), std::string(*to));
    }
    return upgrades;
}

std::vector<std::string> parse_name_list(std::string_view text) {
    std::vector<std::string> names;
    Lines lines(text);
    while (const auto line = lines.next()) {
        const std::string_view name = trim(*line);
        if (!name.empty()) {
            names.emplace_back(name);
        }
    }
    return names;
}

std::optional<std::string_view> package_name_from_dir(std::string_view directory) noexcept {
    // name-version-release: drop the last two dash-separated parts.
    const auto release_split = rsplit_once(directory, PACKAGE_SEPARATOR);
    if (!release_split.has_value()) {
        return std::nullopt;
    }
    const auto version_split = rsplit_once(release_split->first, PACKAGE_SEPARATOR);
    if (!version_split.has_value() || version_split->first.empty()) {
        return std::nullopt;
    }
    return version_split->first;
}

std::vector<std::string_view> package_files(std::string_view text) {
    std::vector<std::string_view> files;

    Lines lines(text);
    bool in_files = false;
    while (const auto line = lines.next()) {
        if (!in_files) {
            in_files = *line == FILES_HEADER;
            continue;
        }
        if (line->empty() || line->front() == SECTION_MARK) {
            break;
        }
        if (line->back() != DIRECTORY_SUFFIX) {
            files.push_back(*line);
        }
    }
    return files;
}

bool is_pending_config(std::string_view file_name) noexcept {
    return std::ranges::any_of(PACNEW_SUFFIXES, [file_name](std::string_view suffix) {
        return file_name.ends_with(suffix);
    });
}

bool reboot_recommended(
    std::string_view running_release,
    std::span<const std::string_view> installed_releases) noexcept {
    const std::string_view running = trim(running_release);
    return std::ranges::find(installed_releases, running) == installed_releases.end();
}

std::vector<std::string_view> deleted_libraries(std::string_view maps) {
    std::vector<std::string_view> libraries;

    Lines lines(maps);
    while (const auto line = lines.next()) {
        const auto tail = after_separators(*line, MAPS_PATH_FIELDS - 1);
        if (!tail.has_value()) {
            continue;
        }
        const auto path = strip_suffix(trim_start(*tail), DELETED_MARK);
        if (!path.has_value() || !path->contains(SHARED_OBJECT_MARK)) {
            continue;
        }
        if (std::ranges::find(libraries, *path) == libraries.end()) {
            libraries.push_back(*path);
        }
    }
    return libraries;
}

} // namespace borba::core
