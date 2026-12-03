/// @file
/// Open sockets and the processes that own them, from `/proc/net` and `/proc/[pid]/fd`.

#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "borba/core/process.hpp"
#include "borba/core/sockets.hpp"
#include "borba/sources/error.hpp"

namespace borba::sources {

/// A process that holds a socket open.
class SocketOwner {
public:
    /// An owner, for callers that build reports from their own data.
    ///
    /// @param pid the process
    /// @param comm its command name
    SocketOwner(core::Pid pid, std::string comm)
        : pid_(pid)
        , comm_(std::move(comm)) {}

    /// The process.
    [[nodiscard]] core::Pid pid() const noexcept {
        return pid_;
    }

    /// Its command name.
    [[nodiscard]] const std::string& comm() const noexcept {
        return comm_;
    }

    [[nodiscard]] bool operator==(const SocketOwner&) const noexcept = default;

private:
    core::Pid pid_;
    std::string comm_;
};

/// One socket and who holds it; `owners` is empty when the owner is not visible to this user.
class Connection {
public:
    /// A connection with the processes known to hold it.
    ///
    /// @param entry the socket table line
    /// @param owners processes holding the socket; empty when unknown
    Connection(core::SocketEntry entry, std::vector<SocketOwner> owners)
        : entry_(std::move(entry))
        , owners_(std::move(owners)) {}

    /// The socket table line.
    [[nodiscard]] const core::SocketEntry& entry() const noexcept {
        return entry_;
    }

    /// Processes holding the socket (a socket can be shared with child processes).
    [[nodiscard]] const std::vector<SocketOwner>& owners() const noexcept {
        return owners_;
    }

    [[nodiscard]] bool operator==(const Connection&) const noexcept = default;

private:
    core::SocketEntry entry_;
    std::vector<SocketOwner> owners_;
};

/// Every socket of the machine, with owners where this user can see them.
class ConnectionReport {
public:
    /// A report from sockets already read.
    ///
    /// @param connections sockets with their owners
    /// @param unreadable_processes processes whose descriptors could not be read
    /// @param missing_tables socket tables that could not be read
    ConnectionReport(
        std::vector<Connection> connections,
        std::size_t unreadable_processes,
        std::size_t missing_tables)
        : connections_(std::move(connections))
        , unreadable_processes_(unreadable_processes)
        , missing_tables_(missing_tables) {}

    /// The sockets, in table order.
    [[nodiscard]] const std::vector<Connection>& connections() const noexcept {
        return connections_;
    }

    /// Processes whose descriptors this user cannot read: their sockets show no owner.
    [[nodiscard]] std::size_t unreadable_processes() const noexcept {
        return unreadable_processes_;
    }

    /// Socket tables that could not be read (for example IPv6 disabled).
    [[nodiscard]] std::size_t missing_tables() const noexcept {
        return missing_tables_;
    }

    [[nodiscard]] bool operator==(const ConnectionReport&) const noexcept = default;

private:
    std::vector<Connection> connections_;
    std::size_t unreadable_processes_;
    std::size_t missing_tables_;
};

/// The sockets of every table that could be read.
struct SocketTables {
    std::vector<core::SocketEntry> entries;
    std::size_t missing; ///< tables that could not be read
};

/// Reads every socket table that exists; the second part counts the ones that did not.
///
/// @param proc_root the procfs directory (`/proc`)
/// @return the entries, or the first read error when no table at all could be read
[[nodiscard]] Reading<SocketTables> read_socket_tables(const std::string& proc_root);

/// Builds the connection report over the real `/proc`. Walks every process's descriptors, so
/// call it on demand.
///
/// @return the report, or `Io` when no socket table under `/proc/net` can be read
[[nodiscard]] Reading<ConnectionReport> collect_connections();

/// Same as `collect_connections`, over another procfs-shaped directory.
///
/// @param proc_root the procfs directory
[[nodiscard]] Reading<ConnectionReport> collect_connections_in(const std::string& proc_root);

} // namespace borba::sources
