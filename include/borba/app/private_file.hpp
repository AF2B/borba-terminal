/// @file
/// Files that only their owner can read, and that are never overwritten.
///
/// Exports and recordings list every process and user of the machine, so they are created with
/// mode 0600, and an existing file is an error rather than something to replace.

#pragma once

#include <expected>
#include <string>
#include <string_view>

#include "borba/sources/error.hpp"

namespace borba::app {

/// A newly created file open for writing; closed when the object goes out of scope.
class PrivateFile {
public:
    /// Creates `path`, readable and writable by its owner only; fails when it already exists.
    ///
    /// @param path file to create
    /// @return the open file, or the failure of the system call (`EEXIST` when the name is taken)
    [[nodiscard]] static std::expected<PrivateFile, sources::IoFailure>
    create_new(const std::string& path);

    PrivateFile(const PrivateFile&) = delete;
    PrivateFile& operator=(const PrivateFile&) = delete;
    PrivateFile(PrivateFile&& other) noexcept;
    PrivateFile& operator=(PrivateFile&& other) noexcept;
    ~PrivateFile();

    /// Writes all of `text`, retrying after partial writes and interrupted calls.
    ///
    /// @param text what to write
    /// @return nothing on success, or the failure of the system call
    [[nodiscard]] std::expected<void, sources::IoFailure> write_all(std::string_view text) const;

private:
    explicit PrivateFile(int descriptor) noexcept
        : descriptor_(descriptor) {}

    int descriptor_;
};

} // namespace borba::app
