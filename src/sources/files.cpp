#include "borba/sources/files.hpp"

#include <array>
#include <cerrno>
#include <system_error>

#include <fcntl.h>
#include <limits.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include "borba/core/checked.hpp"
#include "borba/core/text.hpp"

namespace borba::sources {

namespace {

constexpr std::size_t READ_CHUNK = 16 * 1'024;
constexpr mode_t PRIVATE_FILE_MODE = 0600;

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

std::unexpected<IoFailure> failure_from_errno() {
    return std::unexpected(IoFailure{errno});
}

} // namespace

std::expected<void, IoFailure>
read_file_into(const std::filesystem::path& path, std::string& buffer, std::size_t limit) {
    buffer.clear();
    const Descriptor file(
        ::open(path.c_str(), O_RDONLY | O_CLOEXEC)); // NOLINT(cppcoreguidelines-pro-type-vararg)
    if (!file.valid()) {
        return failure_from_errno();
    }

    std::array<char, READ_CHUNK> chunk{};
    while (limit == 0 || buffer.size() < limit) {
        const std::size_t wanted =
            limit == 0 ? chunk.size() : std::min(chunk.size(), limit - buffer.size());
        const ssize_t received = ::read(file.get(), chunk.data(), wanted);
        if (received < 0) {
            if (errno == EINTR) {
                continue;
            }
            return failure_from_errno();
        }
        if (received == 0) {
            break;
        }
        buffer.append(chunk.data(), static_cast<std::size_t>(received));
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
    std::error_code error;
    std::filesystem::directory_iterator iterator(directory, error);
    if (error) {
        return std::unexpected(IoFailure{error.value()});
    }

    std::vector<std::string> names;
    for (const std::filesystem::directory_iterator end; iterator != end;
         iterator.increment(error)) {
        if (error) {
            return std::unexpected(IoFailure{error.value()});
        }
        names.push_back(iterator->path().filename().string());
    }
    if (error) {
        return std::unexpected(IoFailure{error.value()});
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
