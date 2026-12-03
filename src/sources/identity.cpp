#include "borba/sources/identity.hpp"

#include <cerrno>

#include "borba/core/text.hpp"
#include "borba/sources/files.hpp"

namespace borba::sources {

namespace {

constexpr std::string_view PROC_ROOT = "/proc";
constexpr std::string_view STAT_FILE = "stat";

} // namespace

std::expected<core::ProcessId, IdentityFailure> current_identity(core::Pid pid) {
    const std::string path =
        std::string(PROC_ROOT) + '/' + std::to_string(pid.get()) + '/' + std::string(STAT_FILE);
    const auto bytes = read_file(path);
    if (!bytes.has_value()) {
        return std::unexpected(
            IdentityFailure{
                bytes.error().is_not_found() ? IdentityFailure::Kind::Gone
                                             : IdentityFailure::Kind::Unreadable,
                bytes.error(),
            });
    }
    const auto sample = core::parse_process_stat(core::lossy_utf8(*bytes));
    if (!sample.has_value()) {
        return std::unexpected(
            IdentityFailure{IdentityFailure::Kind::Unreadable, IoFailure{EINVAL}});
    }
    return sample->id();
}

} // namespace borba::sources
