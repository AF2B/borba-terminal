#include "borba/app/private_file.hpp"

#include <cerrno>
#include <utility>

#include <fcntl.h>
#include <unistd.h>

namespace borba::app {

namespace {

constexpr mode_t OWNER_ONLY = S_IRUSR | S_IWUSR;
constexpr int NO_DESCRIPTOR = -1;

} // namespace

std::expected<PrivateFile, sources::IoFailure> PrivateFile::create_new(const std::string& path) {
    constexpr int CREATE_NEW_FLAGS = O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC;
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): `open` takes the mode as a variadic.
    const int descriptor = ::open(path.c_str(), CREATE_NEW_FLAGS, OWNER_ONLY);
    if (descriptor < 0) {
        return std::unexpected(sources::IoFailure{errno});
    }
    return PrivateFile(descriptor);
}

PrivateFile::PrivateFile(PrivateFile&& other) noexcept
    : descriptor_(std::exchange(other.descriptor_, NO_DESCRIPTOR)) {}

PrivateFile& PrivateFile::operator=(PrivateFile&& other) noexcept {
    if (this != &other) {
        if (descriptor_ >= 0) {
            ::close(descriptor_);
        }
        descriptor_ = std::exchange(other.descriptor_, NO_DESCRIPTOR);
    }
    return *this;
}

PrivateFile::~PrivateFile() {
    if (descriptor_ >= 0) {
        ::close(descriptor_);
    }
}

std::expected<void, sources::IoFailure> PrivateFile::write_all(std::string_view text) const {
    while (!text.empty()) {
        const ssize_t written = ::write(descriptor_, text.data(), text.size());
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            return std::unexpected(sources::IoFailure{errno});
        }
        text.remove_prefix(static_cast<std::size_t>(written));
    }
    return {};
}

} // namespace borba::app
