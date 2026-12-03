#include "borba/sources/connections.hpp"

#include <unordered_map>
#include <unordered_set>

#include "borba/core/text.hpp"
#include "borba/sources/files.hpp"

namespace borba::sources {

namespace {

constexpr std::string_view PROC_ROOT = "/proc";
constexpr std::string_view NET_DIR = "net";
constexpr std::string_view FD_DIR = "fd";
constexpr std::string_view COMM_FILE = "comm";
constexpr std::string_view UNKNOWN_COMM = "?";

using Holders = std::unordered_map<std::uint64_t, std::vector<core::Pid>>;

struct HolderScan {
    Holders holders;
    std::size_t unreadable;
};

/// Which processes hold which socket inode, and how many processes could not be inspected.
HolderScan socket_holders(const std::string& proc_root) {
    HolderScan scan{{}, 0};
    const auto listing = list_directory(proc_root);
    if (!listing.has_value()) {
        return scan;
    }

    for (const std::string& name : *listing) {
        const auto raw = core::parse_number<std::uint32_t>(name);
        if (!raw.has_value()) {
            continue;
        }
        const core::Pid pid(*raw);
        const std::string fd_directory = proc_root + '/' + name + '/' + std::string(FD_DIR);
        const auto descriptors = list_directory(fd_directory);
        if (!descriptors.has_value()) {
            if (!descriptors.error().is_not_found()) {
                ++scan.unreadable;
            }
            continue;
        }

        std::unordered_set<std::uint64_t> seen;
        for (const std::string& descriptor : *descriptors) {
            const auto target = read_link(fd_directory + '/' + descriptor);
            if (!target.has_value()) {
                continue;
            }
            const auto inode = core::parse_socket_link(*target);
            if (inode.has_value() && seen.insert(*inode).second) {
                scan.holders[*inode].push_back(pid);
            }
        }
    }
    return scan;
}

std::string read_comm(const std::string& proc_root, core::Pid pid) {
    const auto text =
        read_text(proc_root + '/' + std::to_string(pid.get()) + '/' + std::string(COMM_FILE));
    if (!text.has_value()) {
        return std::string(UNKNOWN_COMM);
    }
    return std::string(core::trim(*text));
}

} // namespace

Reading<SocketTables> read_socket_tables(const std::string& proc_root) {
    SocketTables tables{{}, 0};
    std::optional<SourceError> first_error;

    for (const core::SocketProtocol protocol : core::ALL_SOCKET_PROTOCOLS) {
        const std::string path = proc_root + '/' + std::string(NET_DIR) + '/' +
                                 std::string(core::socket_protocol_file(protocol));
        const auto text = read_text(path);
        if (!text.has_value()) {
            ++tables.missing;
            if (!first_error.has_value()) {
                first_error = io_error(path, text.error());
            }
            continue;
        }
        const core::SocketTable parsed = core::parse_socket_table(*text, protocol);
        tables.entries.insert(
            tables.entries.end(), parsed.entries().begin(), parsed.entries().end());
    }

    if (first_error.has_value() && tables.missing == core::ALL_SOCKET_PROTOCOLS.size()) {
        return std::unexpected(*first_error);
    }
    return tables;
}

Reading<ConnectionReport> collect_connections() {
    return collect_connections_in(std::string(PROC_ROOT));
}

Reading<ConnectionReport> collect_connections_in(const std::string& proc_root) {
    auto tables = read_socket_tables(proc_root);
    if (!tables.has_value()) {
        return std::unexpected(tables.error());
    }
    const HolderScan scan = socket_holders(proc_root);

    std::unordered_map<core::Pid, std::string> names;
    std::vector<Connection> connections;
    connections.reserve(tables->entries.size());
    for (core::SocketEntry& entry : tables->entries) {
        std::vector<SocketOwner> owners;
        if (const auto holders = scan.holders.find(entry.inode()); holders != scan.holders.end()) {
            owners.reserve(holders->second.size());
            for (const core::Pid pid : holders->second) {
                const auto known = names.try_emplace(pid, std::string{});
                if (known.second) {
                    known.first->second = read_comm(proc_root, pid);
                }
                owners.emplace_back(pid, known.first->second);
            }
        }
        connections.emplace_back(std::move(entry), std::move(owners));
    }
    return ConnectionReport(std::move(connections), scan.unreadable, tables->missing);
}

} // namespace borba::sources
