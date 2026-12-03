#include "borba/sources/files.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <climits>
#include <memory>
#include <span>
#include <system_error>

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include "borba/core/checked.hpp"
#include "borba/core/text.hpp"

namespace borba::sources {

namespace {

constexpr std::size_t READ_CHUNK = 16'384;
constexpr mode_t PRIVATE_FILE_MODE = 0600;
constexpr std::size_t DIRECTORY_NAME_HINT = 512;
constexpr std::string_view CURRENT_DIRECTORY = ".";
constexpr std::string_view PARENT_DIRECTORY = "..";

/// Closes a file descriptor when it goes out of scope.
class Descriptor {
public:
    explicit Descriptor(int value) noexcept
        : value_(value) {}
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
    Descriptor(Descriptor&&) = delete;
    Descriptor& operator=(Descriptor&&) = delete;
    ~Descriptor() {
        if (value_ >= 0) {
            ::close(value_);
        }
    }

    [[nodiscard]] int get() const noexcept {
        return value_;
    }
    [[nodiscard]] bool valid() const noexcept {
        return value_ >= 0;
    }

private:
    int value_;
};

/// Closes a directory stream when its owner goes away.
struct DirectoryCloser {
    void operator()(DIR* stream) const noexcept {
        ::closedir(stream);
    }
};

std::unexpected<IoFailure> failure_from_errno() {
    return std::unexpected(IoFailure{errno});
}

} // namespace

std::expected<void, IoFailure>
read_file_into(const std::filesystem::path& path, std::string& buffer, std::size_t limit) {
    return read_file_at(path.native(), buffer, limit);
}

std::expected<void, IoFailure>
read_file_at(const std::string& path, std::string& buffer, std::size_t limit) {
    buffer.clear();
    const Descriptor file(
        ::open(path.c_str(), O_RDONLY | O_CLOEXEC)); // NOLINT(cppcoreguidelines-pro-type-vararg)
    if (!file.valid()) {
        return failure_from_errno();
    }

    while (limit == 0 || buffer.size() < limit) {
        const std::size_t wanted =
            limit == 0 ? READ_CHUNK : std::min(READ_CHUNK, limit - buffer.size());
        const std::size_t before = buffer.size();
        ssize_t received = 0;
        int failed_with = 0;
        // Read straight into the buffer: no intermediate chunk to zero and copy.
        buffer.resize_and_overwrite(before + wanted, [&](char* data, std::size_t capacity) {
            const std::span<char> room(data, capacity);
            received = ::read(file.get(), room.subspan(before).data(), wanted);
            failed_with = received < 0 ? errno : 0;
            return received > 0 ? before + static_cast<std::size_t>(received) : before;
        });
        if (failed_with == EINTR) {
            continue;
        }
        if (failed_with != 0) {
            return std::unexpected(IoFailure{failed_with});
        }
        if (received == 0) {
            break;
        }
    }
    return {};
}

std::expected<std::string, IoFailure> read_file(const std::filesystem::path& path) {
    std::string contents;
    const auto read = read_file_into(path, contents);
    if (!read.has_value()) {
        return std::unexpected(read.error());
    }
    return contents;
}

std::expected<std::string, IoFailure> read_text(const std::filesystem::path& path) {
    return read_file(path).transform(
        [](const std::string& bytes) { return core::lossy_utf8(bytes); });
}

std::expected<std::string, IoFailure> read_link(const std::filesystem::path& path) {
    std::array<char, PATH_MAX> target{};
    const ssize_t length = ::readlink(path.c_str(), target.data(), target.size());
    if (length < 0) {
        return failure_from_errno();
    }
    return std::string(target.data(), static_cast<std::size_t>(length));
}

std::expected<std::vector<std::string>, IoFailure>
list_directory(const std::filesystem::path& directory) {
    // `readdir` hands out names directly: no per-entry `path` objects to build and take apart.
    const std::unique_ptr<DIR, DirectoryCloser> handle(::opendir(directory.c_str()));
    if (handle == nullptr) {
        return failure_from_errno();
    }

    std::vector<std::string> names;
    names.reserve(DIRECTORY_NAME_HINT);
    while (true) {
        errno = 0;
        // NOLINTNEXTLINE(concurrency-mt-unsafe): the stream belongs to this call alone.
        const dirent* entry = ::readdir(handle.get());
        if (entry == nullptr) {
            if (errno != 0) {
                return failure_from_errno();
            }
            break;
        }
        const std::string_view name(&entry->d_name[0]);
        if (name != CURRENT_DIRECTORY && name != PARENT_DIRECTORY) {
            names.emplace_back(name);
        }
    }
    return names;
}

std::expected<core::Uid, IoFailure> owner_of(const std::filesystem::path& path) {
    struct stat info{};
    if (::stat(path.c_str(), &info) != 0) {
        return failure_from_errno();
    }
    return core::Uid(info.st_uid);
}

std::expected<void, IoFailure>
create_private_file(const std::filesystem::path& path, std::string_view contents) {
    const Descriptor file(::open(  // NOLINT(cppcoreguidelines-pro-type-vararg)
        path.c_str(),
        O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC,
        PRIVATE_FILE_MODE
    ));
    if (!file.valid()) {
        return failure_from_errno();
    }

    while (!contents.empty()) {
        const ssize_t written = ::write(file.get(), contents.data(), contents.size());
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            const IoFailure failure{errno};
            ::unlink(path.c_str());
            return std::unexpected(failure);
        }
        contents.remove_prefix(static_cast<std::size_t>(written));
    }
    return {};
}

std::expected<FilesystemSpace, IoFailure> filesystem_space(const std::filesystem::path& path) {
    struct statvfs stats{};
    if (::statvfs(path.c_str(), &stats) != 0) {
        return failure_from_errno();
    }
    const auto total = core::checked_mul(stats.f_blocks, stats.f_frsize);
    const auto free = core::checked_mul(stats.f_bfree, stats.f_frsize);
    const auto available = core::checked_mul(stats.f_bavail, stats.f_frsize);
    if (!total.has_value() || !free.has_value() || !available.has_value()) {
        return std::unexpected(IoFailure{EOVERFLOW});
    }
    return FilesystemSpace{*total, *free, *available};
}

} // namespace borba::sources
