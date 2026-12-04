#include "features/apps/read.hpp"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <unordered_set>

#include "borba/core/text.hpp"
#include "borba/sources/files.hpp"

namespace borba::sources {

namespace {

constexpr std::string_view DESKTOP_SUFFIX = ".desktop";
constexpr std::string_view APPLICATIONS = "applications";
constexpr std::string_view DEFAULT_DATA_DIRS = "/usr/local/share:/usr/share";
constexpr std::string_view FLATPAK_SYSTEM_EXPORTS = "/var/lib/flatpak/exports/share";
constexpr std::string_view LOCAL_SHARE = ".local/share";
constexpr std::string_view FLATPAK_USER_EXPORTS = ".local/share/flatpak/exports/share";
constexpr char PATH_SEPARATOR = ':';

/// An environment variable, or nothing when it is unset or empty.
std::string environment(const char* name) {
    const char* const value = std::getenv(name); // NOLINT(concurrency-mt-unsafe)
    return value == nullptr ? std::string{} : std::string(value);
}

} // namespace

std::vector<std::filesystem::path> application_directories() {
    const std::string home = environment("HOME");
    std::vector<std::filesystem::path> roots;

    const std::string data_home = environment("XDG_DATA_HOME");
    if (!data_home.empty()) {
        roots.emplace_back(data_home);
    } else if (!home.empty()) {
        roots.emplace_back(std::filesystem::path(home) / LOCAL_SHARE);
    }

    std::string data_dirs = environment("XDG_DATA_DIRS");
    if (data_dirs.empty()) {
        data_dirs = std::string(DEFAULT_DATA_DIRS);
    }
    std::string_view rest = data_dirs;
    while (!rest.empty()) {
        const auto pair = core::split_once(rest, PATH_SEPARATOR);
        const std::string_view dir = pair.has_value() ? pair->first : rest;
        rest = pair.has_value() ? pair->second : std::string_view{};
        if (!dir.empty()) {
            roots.emplace_back(dir);
        }
    }

    roots.emplace_back(FLATPAK_SYSTEM_EXPORTS);
    if (!home.empty()) {
        roots.emplace_back(std::filesystem::path(home) / FLATPAK_USER_EXPORTS);
    }

    std::vector<std::filesystem::path> directories;
    directories.reserve(roots.size());
    for (const std::filesystem::path& root : roots) {
        directories.push_back(root / APPLICATIONS);
    }
    return directories;
}

core::AppCatalog load_app_catalog(const std::vector<std::filesystem::path>& directories) {
    std::vector<core::DesktopEntry> entries;
    std::unordered_set<std::string> seen;
    for (const std::filesystem::path& directory : directories) {
        auto names = list_directory(directory);
        if (!names.has_value()) {
            continue;
        }
        std::ranges::sort(*names);
        for (const std::string& name : *names) {
            if (!name.ends_with(DESKTOP_SUFFIX)) {
                continue;
            }
            const std::string id = name.substr(0, name.size() - DESKTOP_SUFFIX.size());
            if (!seen.insert(id).second) {
                continue;
            }
            const auto text = read_text(directory / name);
            if (!text.has_value()) {
                continue;
            }
            if (auto entry = core::parse_desktop_entry(id, *text)) {
                entries.push_back(std::move(*entry));
            }
        }
    }
    return core::AppCatalog(std::move(entries));
}

} // namespace borba::sources
