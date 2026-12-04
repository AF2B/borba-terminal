/// @file
/// Loads the applications that menus and launchers know, from the `.desktop` files on disk.

#pragma once

#include <filesystem>
#include <vector>

#include "features/apps/desktop.hpp"

namespace borba::sources {

/// Where the `.desktop` files are, most important first: the user's own, then the system's,
/// then Flatpak's, following the XDG data directories.
[[nodiscard]] std::vector<std::filesystem::path> application_directories();

/// Reads every `.desktop` file in `directories`.
///
/// A directory that does not exist or cannot be read is skipped, and so is a file that is not a
/// visible application. When the same file name is in two directories, the first directory wins,
/// as the XDG specification says.
///
/// @param directories where to look, most important first
/// @return the catalog of what was found; empty when nothing was
[[nodiscard]] core::AppCatalog
load_app_catalog(const std::vector<std::filesystem::path>& directories);

} // namespace borba::sources
