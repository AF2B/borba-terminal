#include "borba/sources/detail.hpp"

#include <algorithm>

#include "borba/core/text.hpp"
#include "borba/sources/connections.hpp"
#include "borba/sources/files.hpp"
#include "borba/sources/identity.hpp"

namespace borba::sources {

namespace {

constexpr std::string_view PROC_ROOT = "/proc";
constexpr std::string_view FD_DIR = "fd";
constexpr std::string_view EXE_LINK = "exe";
constexpr std::string_view CWD_LINK = "cwd";
constexpr std::string_view LIMITS_FILE = "limits";
constexpr std::string_view STATUS_FILE = "status";
constexpr std::string_view RESIDENT_KEY = "VmRSS";
constexpr std::string_view PEAK_KEY = "VmHWM";
constexpr std::string_view SWAP_KEY = "VmSwap";
constexpr std::string_view REDACTED = "<redacted>";

std::expected<void, SourceError> confirm(core::ProcessId id) {
    const auto holder = current_identity(id.pid());
    if (holder.has_value() && *holder == id) {
        return {};
    }
    if (!holder.has_value() && holder.error().kind == IdentityFailure::Kind::Unreadable) {
        return std::unexpected(io_error(
            std::string(PROC_ROOT) + '/' + std::to_string(id.pid().get()) + "/stat",
            holder.error().failure));
    }
    return std::unexpected(SourceError{source_error::ProcessGone{id.pid()}});
}

Reading<std::string> link_text(const std::string& path) {
    auto target = read_link(path);
    if (!target.has_value()) {
        return std::unexpected(io_error(path, target.error()));
    }
    return core::lossy_utf8(*target);
}

Reading<std::vector<OpenDescriptor>> read_descriptors(const std::string& directory) {
    const std::string path = directory + '/' + std::string(FD_DIR);
    const auto listing = list_directory(path);
    if (!listing.has_value()) {
        return std::unexpected(io_error(path, listing.error()));
    }

    std::vector<OpenDescriptor> found;
    found.reserve(listing->size());
    for (const std::string& name : *listing) {
        const auto fd = core::parse_number<std::uint32_t>(name);
        const auto target = read_link(path + '/' + name);
        if (fd.has_value() && target.has_value()) {
            found.emplace_back(*fd, core::classify_fd_target(core::lossy_utf8(*target)));
        }
    }
    std::ranges::sort(found, {}, &OpenDescriptor::fd);
    return found;
}

std::vector<core::SocketEntry>
sockets_of(const std::string& proc_root, const std::vector<OpenDescriptor>& descriptors) {
    std::vector<std::uint64_t> inodes;
    for (const OpenDescriptor& descriptor : descriptors) {
        if (const auto* socket = std::get_if<core::fd_kind::Socket>(&descriptor.kind())) {
            inodes.push_back(socket->inode);
        }
    }
    if (inodes.empty()) {
        return {};
    }
    // Sockets without a table entry (unix, netlink) are simply not listed here.
    auto tables = read_socket_tables(proc_root);
    if (!tables.has_value()) {
        return {};
    }
    std::vector<core::SocketEntry> mine;
    for (core::SocketEntry& entry : tables->entries) {
        if (std::ranges::find(inodes, entry.inode()) != inodes.end()) {
            mine.push_back(std::move(entry));
        }
    }
    return mine;
}

Reading<std::vector<core::Limit>> read_limits(const std::string& path) {
    const auto text = read_text(path);
    if (!text.has_value()) {
        return std::unexpected(io_error(path, text.error()));
    }
    return core::parse_limits(*text);
}

} // namespace

std::string OpenDescriptor::redacted() const {
    return "OpenDescriptor { fd: " + std::to_string(fd_) + ", kind: " + std::string(REDACTED) +
           " }";
}

std::string ProcessDetail::redacted() const {
    std::string text =
        "ProcessDetail { exe: " + std::string(REDACTED) + ", cwd: " + std::string(REDACTED) +
        ", descriptors: " + std::string(REDACTED) + ", sockets: " + std::to_string(sockets.size());
    if (resident.has_value()) {
        text += ", resident: " + std::to_string(resident->get());
    }
    return text + " }";
}

Reading<ProcessDetail> process_detail(core::ProcessId id) {
    return process_detail_in(std::string(PROC_ROOT), id);
}

Reading<ProcessDetail> process_detail_in(const std::string& proc_root, core::ProcessId id) {
    if (auto before = confirm(id); !before.has_value()) {
        return std::unexpected(before.error());
    }
    const std::string directory = proc_root + '/' + std::to_string(id.pid().get());

    auto descriptors = read_descriptors(directory);
    std::vector<core::SocketEntry> sockets;
    if (descriptors.has_value()) {
        sockets = sockets_of(proc_root, *descriptors);
    }
    const std::string status =
        read_text(directory + '/' + std::string(STATUS_FILE)).value_or(std::string{});
    ProcessDetail detail{
        .exe = link_text(directory + '/' + std::string(EXE_LINK)),
        .cwd = link_text(directory + '/' + std::string(CWD_LINK)),
        .descriptors = std::move(descriptors),
        .sockets = std::move(sockets),
        .limits = read_limits(directory + '/' + std::string(LIMITS_FILE)),
        .resident = core::status_size(status, RESIDENT_KEY),
        .peak_resident = core::status_size(status, PEAK_KEY),
        .swapped = core::status_size(status, SWAP_KEY),
    };

    if (auto after = confirm(id); !after.has_value()) {
        return std::unexpected(after.error());
    }
    return detail;
}

} // namespace borba::sources
