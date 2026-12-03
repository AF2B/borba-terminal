#include "borba/sources/owners.hpp"

#include <algorithm>
#include <array>

#include "borba/core/services.hpp"
#include "borba/core/text.hpp"
#include "borba/sources/files.hpp"

namespace borba::sources {

namespace {

constexpr std::string_view FILES_LIST = "files";
/// Only paths that can hold a running executable are indexed, to keep the index small.
constexpr std::array<std::string_view, 6> EXECUTABLE_PREFIXES = {
    "usr/bin/", "usr/sbin/", "usr/lib/", "usr/lib32/", "usr/libexec/", "opt/"};
constexpr std::size_t INITIAL_INDEX_CAPACITY = 65'536;

bool is_executable_path(std::string_view path) {
    return std::ranges::any_of(
        EXECUTABLE_PREFIXES, [path](std::string_view prefix) { return path.starts_with(prefix); });
}

} // namespace

Reading<FileOwners> FileOwners::load(const std::string& database) {
    const auto entries = list_directory(database);
    if (!entries.has_value()) {
        if (entries.error().is_not_found()) {
            return FileOwners{};
        }
        return std::unexpected(io_error(database, entries.error()));
    }

    FileOwners owners;
    owners.by_path_.reserve(INITIAL_INDEX_CAPACITY);
    for (const std::string& directory : *entries) {
        const auto package = core::package_name_from_dir(directory);
        if (!package.has_value()) {
            continue;
        }
        const std::string list_path = database + '/' + directory + '/' + std::string(FILES_LIST);
        const auto list = read_text(list_path);
        if (list.has_value()) {
            owners.index_package(*package, *list);
        } else if (!list.error().is_not_found()) {
            // A package being upgraded right now may briefly lack its file list: only that
            // case is tolerated.
            return std::unexpected(io_error(list_path, list.error()));
        }
    }
    return owners;
}

void FileOwners::index_package(std::string_view package, std::string_view file_list) {
    const std::size_t slot = packages_.size();
    bool used = false;
    for (const std::string_view path : core::package_files(file_list)) {
        if (is_executable_path(path)) {
            by_path_.insert_or_assign(std::string(path), slot);
            used = true;
        }
    }
    if (used) {
        packages_.emplace_back(package);
    }
}

std::optional<std::string_view> FileOwners::package_of(std::string_view path) const noexcept {
    const auto relative = core::strip_prefix(path, "/");
    if (!relative.has_value()) {
        return std::nullopt;
    }
    const auto found = by_path_.find(*relative);
    if (found == by_path_.end() || found->second >= packages_.size()) {
        return std::nullopt;
    }
    return std::string_view(packages_[found->second]);
}

} // namespace borba::sources
