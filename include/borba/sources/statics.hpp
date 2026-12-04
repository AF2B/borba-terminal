/// @file
/// Facts about a process that never change during its life, resolved once and cached.

#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "borba/core/identity.hpp"
#include "borba/core/process.hpp"
#include "borba/sources/owners.hpp"

#include "features/apps/desktop.hpp"

namespace borba::sources {

/// Shown where a fact does not exist (a kernel thread has no unit, executable or package).
inline constexpr std::string_view NOT_AVAILABLE = "—";

/// Owner, unit, package, friendly name and command line of a process.
///
/// The command line often carries passwords, tokens and personal data, so `redacted()` is the
/// only printable form and it leaves the command line out.
class ProcessStatics {
public:
    /// Facts from known values.
    ///
    /// @param user name of the owning user, or the numeric UID when the name is unknown
    /// @param unit systemd unit (service or scope), or `NOT_AVAILABLE`
    /// @param package package that owns the executable, or `NOT_AVAILABLE`
    /// @param app name a person would give the program (`Brave`)
    /// @param command full command line, or `[name]` for kernel threads
    ProcessStatics(
        std::string user,
        std::string unit,
        std::string package,
        std::string app,
        std::string command)
        : user_(std::move(user))
        , unit_(std::move(unit))
        , package_(std::move(package))
        , app_(std::move(app))
        , command_(std::move(command)) {}

    /// Name of the owning user, or the numeric UID when the name is unknown.
    [[nodiscard]] const std::string& user() const noexcept {
        return user_;
    }

    /// Systemd unit (service or scope), or `NOT_AVAILABLE`.
    [[nodiscard]] const std::string& unit() const noexcept {
        return unit_;
    }

    /// Package that owns the executable, or `NOT_AVAILABLE`.
    [[nodiscard]] const std::string& package() const noexcept {
        return package_;
    }

    /// The name a person would give the program: the menu name when a `.desktop` file knows it
    /// (`Brave`), otherwise the executable's name.
    [[nodiscard]] const std::string& app() const noexcept {
        return app_;
    }

    /// Full command line, or `[name]` for kernel threads.
    [[nodiscard]] const std::string& command() const noexcept {
        return command_;
    }

    /// Text safe for logs: every field except the command line, which shows as `<redacted>`.
    [[nodiscard]] std::string redacted() const;

    [[nodiscard]] bool operator==(const ProcessStatics&) const noexcept = default;

private:
    std::string user_;
    std::string unit_;
    std::string package_;
    std::string app_;
    std::string command_;
};

/// Resolves `ProcessStatics` once per process incarnation and forgets finished processes.
class StaticsResolver {
public:
    /// A resolver with its lookups.
    ///
    /// @param users names to show instead of numeric UIDs
    /// @param owners package that owns each executable
    /// @param apps friendly names of the applications
    StaticsResolver(core::UserTable users, FileOwners owners, core::AppCatalog apps)
        : users_(std::move(users))
        , owners_(std::move(owners))
        , apps_(std::move(apps)) {}

    /// Starts a scan: entries not touched before `end_scan` are dropped.
    void begin_scan() noexcept {
        ++generation_;
    }

    /// Drops cached facts of processes that were not seen in this scan.
    void end_scan();

    /// The cached facts of a process, without reading anything; marks it as seen in this scan.
    ///
    /// @param id the process incarnation to look up
    /// @return the facts, or null when this incarnation was never resolved
    [[nodiscard]] std::shared_ptr<const ProcessStatics> find(const core::ProcessId& id);

    /// Facts of `sample`, reading procfs only on the first sight of this incarnation.
    ///
    /// @param directory the process's `/proc/[pid]` directory
    /// @param sample the process as the last scan saw it
    [[nodiscard]] std::shared_ptr<const ProcessStatics>
    resolve(const std::filesystem::path& directory, const core::ProcessSample& sample);

private:
    struct Cached {
        std::shared_ptr<const ProcessStatics> statics;
        std::uint64_t seen;
    };

    [[nodiscard]] ProcessStatics
    read(const std::filesystem::path& directory, const core::ProcessSample& sample) const;

    core::UserTable users_;
    FileOwners owners_;
    core::AppCatalog apps_;
    std::unordered_map<core::ProcessId, Cached> cache_;
    std::uint64_t generation_ = 0;
};

} // namespace borba::sources
