/// @file
/// Reading files, links and directories with typed failures.

#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <vector>

#include "borba/core/identity.hpp"
#include "borba/sources/error.hpp"

namespace borba::sources {

/// Reads a whole file into `buffer`, replacing what it held.
///
/// @param path file to read
/// @param buffer receives the bytes; its capacity is reused between calls
/// @param limit stop after this many bytes; zero reads everything
/// @return nothing on success, or the failed system call
[[nodiscard]] std::expected<void, IoFailure>
read_file_into(const std::filesystem::path& path, std::string& buffer, std::size_t limit = 0);

/// Same as `read_file_into`, for a path that is already a string: no `path` object is built.
///
/// @param path file to read
/// @param buffer receives the bytes; its capacity is reused between calls
/// @param limit stop after this many bytes; zero reads everything
[[nodiscard]] std::expected<void, IoFailure>
read_file_at(const std::string& path, std::string& buffer, std::size_t limit = 0);

/// Reads a whole file.
///
/// @param path file to read
[[nodiscard]] std::expected<std::string, IoFailure> read_file(const std::filesystem::path& path);

/// Reads a file as text, replacing invalid UTF-8 with U+FFFD.
///
/// @param path file to read
[[nodiscard]] std::expected<std::string, IoFailure> read_text(const std::filesystem::path& path);

/// The target of a symbolic link.
///
/// @param path the link
[[nodiscard]] std::expected<std::string, IoFailure> read_link(const std::filesystem::path& path);

/// The names (not paths) of what a directory holds, in no particular order.
///
/// @param directory the directory to list
[[nodiscard]] std::expected<std::vector<std::string>, IoFailure>
list_directory(const std::filesystem::path& directory);

/// The user that owns a file or directory.
///
/// @param path the file or directory
[[nodiscard]] std::expected<core::Uid, IoFailure> owner_of(const std::filesystem::path& path);

/// Writes a whole file, creating it with owner-only permissions; refuses to overwrite.
///
/// @param path file to create; it must not exist
/// @param contents the bytes to write
[[nodiscard]] std::expected<void, IoFailure>
create_private_file(const std::filesystem::path& path, std::string_view contents);

/// Space on the filesystem that holds `path`.
struct FilesystemSpace {
    std::uint64_t total_bytes;
    std::uint64_t free_bytes;      ///< free for the superuser
    std::uint64_t available_bytes; ///< free for ordinary programs
};

/// Measures the filesystem that holds `path`.
///
/// @param path any path on the filesystem
/// @return the space, or the failed call; a size that does not fit in 64 bits is `EOVERFLOW`
[[nodiscard]] std::expected<FilesystemSpace, IoFailure>
filesystem_space(const std::filesystem::path& path);

} // namespace borba::sources
