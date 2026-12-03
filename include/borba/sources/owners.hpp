/// @file
/// Which installed package owns an executable, read from the pacman local database.

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "borba/sources/error.hpp"

namespace borba::sources {

/// Pacman's local database: one directory per installed package.
inline constexpr std::string_view PACMAN_LOCAL_DB = "/var/lib/pacman/local";

/// Maps executable paths to the package that installed them.
class FileOwners {
public:
    /// An empty index (not an Arch system).
    FileOwners() = default;

    /// Builds the index from the pacman local database.
    ///
    /// A machine without pacman (no database directory) yields an empty index.
    ///
    /// @param database directory holding one `name-version-release` folder per package
    /// @return the index, or `Io` when the directory exists but cannot be read
    [[nodiscard]] static Reading<FileOwners> load(const std::string& database);

    /// Package that owns the file at `path`, if any.
    ///
    /// @param path absolute path of an executable, as `/proc/[pid]/exe` reports it
    /// @return the package name, valid while this index lives
    [[nodiscard]] std::optional<std::string_view> package_of(std::string_view path) const noexcept;

    /// Number of indexed paths.
    [[nodiscard]] std::size_t size() const noexcept {
        return by_path_.size();
    }

    /// Whether nothing is indexed (not an Arch system, or an empty database).
    [[nodiscard]] bool empty() const noexcept {
        return by_path_.empty();
    }

private:
    /// Hashes and compares keys as text, so a `string_view` finds a `std::string` key.
    struct TextHash {
        using is_transparent = void;
        [[nodiscard]] std::size_t operator()(std::string_view text) const noexcept {
            return std::hash<std::string_view>{}(text);
        }
    };

    void index_package(std::string_view package, std::string_view file_list);

    std::vector<std::string> packages_;
    std::unordered_map<std::string, std::size_t, TextHash, std::equal_to<>> by_path_;
};

} // namespace borba::sources
