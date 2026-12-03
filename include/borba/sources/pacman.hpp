/// @file
/// The Arch package manager's view of the machine: upgrades, orphans, kernel, leftovers.

#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "borba/core/bytes.hpp"
#include "borba/core/process.hpp"
#include "borba/core/services.hpp"
#include "borba/sources/doctor.hpp"
#include "borba/sources/error.hpp"

namespace borba::sources {

/// Whether the running kernel matches what is installed.
struct KernelStatus {
    std::string running;     ///< release of the running kernel
    bool reboot_recommended; ///< the running kernel's modules are gone from disk: reboot to use the
                             ///< new one

    [[nodiscard]] bool operator==(const KernelStatus&) const noexcept = default;
};

/// Configuration files left for review (`.pacnew`, `.pacsave`).
struct PendingConfig {
    std::vector<std::string> files;     ///< files found, sorted
    std::size_t unreadable_directories; ///< directories or entries that could not be read

    [[nodiscard]] bool operator==(const PendingConfig&) const noexcept = default;
};

/// A running process that still maps a replaced or removed shared library.
struct StaleProcess {
    core::Pid pid;       ///< the process to restart
    std::string comm;    ///< its command name
    std::string library; ///< the library whose file was replaced

    [[nodiscard]] bool operator==(const StaleProcess&) const noexcept = default;
};

/// Processes that map stale libraries, plus how many could not be inspected.
struct StaleScan {
    std::vector<StaleProcess> findings; ///< one entry per process and library
    std::size_t unreadable;             ///< processes whose `maps` file this user cannot read

    [[nodiscard]] bool operator==(const StaleScan&) const noexcept = default;
};

/// A running process to inspect for stale libraries.
struct ProcessName {
    core::Pid pid;
    std::string comm;
};

/// Upgrades of packages built from the AUR, as one installed AUR helper reports them.
struct AurUpgrades {
    std::string helper; ///< `yay` or `paru`
    Reading<std::vector<core::Upgrade>>
        upgrades; ///< packages with a newer version, or why the helper could not tell
};

/// Where the list of pending repository upgrades came from.
enum class UpgradeSource : std::uint8_t {
    /// `checkupdates` (pacman-contrib): reads a temporary copy of the database, so the list is
    /// fresh and the system is never left half-synchronized.
    Checkupdates,
    /// `pacman -Qu`: only what the last synchronization of the local database knows.
    LocalDatabase,
};

/// Everything the Pacman tab shows, each part with its own success or failure.
struct PacmanReport {
    Reading<std::vector<core::Upgrade>> upgrades; ///< repository packages with a newer version
    UpgradeSource upgrade_source;                 ///< how the repository upgrades were found
    std::optional<SnapshotTool> snapshot_tool;    ///< the snapshot tool installed here, if any
    std::vector<AurUpgrades> aur;                 ///< one entry per installed AUR helper
    Reading<std::vector<std::string>> orphans;    ///< dependencies nothing needs any more
    Reading<KernelStatus> kernel;                 ///< running kernel versus installed modules
    Reading<PendingConfig> pending_config;        ///< `.pacnew` and `.pacsave` files under `/etc`
    Reading<core::Bytes> cache_size;              ///< size of the downloaded package cache
    StaleScan stale; ///< processes using libraries replaced after they started
};

/// Builds the Pacman report. Runs `pacman` twice and scans `/etc`, so call it on demand.
///
/// @param processes the running processes to inspect for stale libraries
[[nodiscard]] PacmanReport collect_pacman_report(std::span<const ProcessName> processes);

/// Compares the running kernel with the module directories on disk.
///
/// @param osrelease file holding the running release (`/proc/sys/kernel/osrelease`)
/// @param modules directory with one folder per installed kernel (`/usr/lib/modules`)
[[nodiscard]] Reading<KernelStatus>
kernel_status(const std::string& osrelease, const std::string& modules);

/// Finds `.pacnew` and `.pacsave` files below `root`, at most eight levels deep.
///
/// @param root the directory to walk (`/etc`)
/// @return the files, or `Io` when `root` itself cannot be read
[[nodiscard]] Reading<PendingConfig> scan_pending_config(const std::string& root);

/// The size of the regular files directly inside `cache`; a missing cache is empty.
///
/// @param cache the package cache directory
[[nodiscard]] Reading<core::Bytes> cache_size(const std::string& cache);

/// Looks for processes that map a replaced or removed shared library.
///
/// @param proc_root the procfs directory
/// @param processes the processes to inspect
[[nodiscard]] StaleScan
scan_stale(const std::string& proc_root, std::span<const ProcessName> processes);

} // namespace borba::sources
