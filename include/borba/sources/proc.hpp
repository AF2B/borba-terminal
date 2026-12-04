/// @file
/// Collector over procfs: one call, one consistent-enough snapshot of every process.

#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

#include "borba/core/cpu.hpp"
#include "borba/core/identity.hpp"
#include "borba/core/process.hpp"
#include "borba/sources/error.hpp"
#include "borba/sources/owners.hpp"
#include "borba/sources/statics.hpp"

namespace borba::sources {

/// Why one process could not be sampled; the rest of the snapshot is still valid.
namespace process_failure {

/// Reading `/proc/[pid]/stat` failed for a reason other than the process exiting.
struct Io {
    IoFailure failure;

    [[nodiscard]] bool operator==(const Io&) const noexcept = default;
};

/// The file was read but its contents are malformed.
struct Parse {
    core::StatParseError error;

    [[nodiscard]] bool operator==(const Parse&) const noexcept = default;
};

} // namespace process_failure

/// Why one process could not be sampled.
using ProcessFailureCause = std::variant<process_failure::Io, process_failure::Parse>;

/// A process that was listed but could not be sampled.
class ProcessFailure {
public:
    /// A failure of one process.
    ///
    /// @param pid process that failed
    /// @param cause reason it failed
    ProcessFailure(core::Pid pid, const ProcessFailureCause& cause)
        : pid_(pid)
        , cause_(cause) {}

    /// Process that failed.
    [[nodiscard]] core::Pid pid() const noexcept {
        return pid_;
    }

    /// Reason it failed.
    [[nodiscard]] const ProcessFailureCause& cause() const noexcept {
        return cause_;
    }

private:
    core::Pid pid_;
    ProcessFailureCause cause_;
};

/// A sampled process together with the facts that never change during its life.
class ProcessRecord {
public:
    /// A record from a sample and its facts.
    ///
    /// @param sample what `/proc/[pid]/stat` said at this sample
    /// @param statics owner, unit, package and command line
    ProcessRecord(core::ProcessSample sample, std::shared_ptr<const ProcessStatics> statics)
        : sample_(std::move(sample))
        , statics_(std::move(statics)) {}

    /// What `/proc/[pid]/stat` said at this sample.
    [[nodiscard]] const core::ProcessSample& sample() const noexcept {
        return sample_;
    }

    /// Owner, unit, package and command line.
    [[nodiscard]] const ProcessStatics& statics() const noexcept {
        return *statics_;
    }

private:
    core::ProcessSample sample_;
    std::shared_ptr<const ProcessStatics> statics_;
};

/// One read of the whole system.
class Snapshot {
public:
    /// A snapshot from its parts.
    ///
    /// @param processes processes sampled successfully
    /// @param failures processes that were listed but could not be sampled
    /// @param vanished processes that exited between being listed and being read
    /// @param cpu machine-wide and per-core counters
    Snapshot(
        std::vector<ProcessRecord> processes,
        std::vector<ProcessFailure> failures,
        std::size_t vanished,
        core::CpuSnapshot cpu)
        : processes_(std::move(processes))
        , failures_(std::move(failures))
        , vanished_(vanished)
        , cpu_(std::move(cpu)) {}

    /// Processes sampled successfully.
    [[nodiscard]] const std::vector<ProcessRecord>& processes() const noexcept {
        return processes_;
    }

    /// Processes that were listed but could not be sampled.
    [[nodiscard]] const std::vector<ProcessFailure>& failures() const noexcept {
        return failures_;
    }

    /// Number of processes that exited between being listed and being read; expected noise.
    [[nodiscard]] std::size_t vanished() const noexcept {
        return vanished_;
    }

    /// Machine-wide and per-core CPU counters.
    [[nodiscard]] const core::CpuSnapshot& cpu() const noexcept {
        return cpu_;
    }

private:
    std::vector<ProcessRecord> processes_;
    std::vector<ProcessFailure> failures_;
    std::size_t vanished_;
    core::CpuSnapshot cpu_;
};

/// Reads procfs, reusing the byte buffer and the previous process count across calls.
class ProcCollector {
public:
    /// Collector over an arbitrary procfs-shaped directory, with no user names or packages
    /// (tests use a fixture tree).
    ///
    /// @param root directory holding `stat` and one numeric directory per process
    explicit ProcCollector(std::filesystem::path root);

    /// Collector with user names and package ownership lookups.
    ///
    /// @param root directory holding `stat` and one numeric directory per process
    /// @param users names to show instead of numeric UIDs
    /// @param owners package that owns each executable
    /// @param apps friendly names of the applications
    ProcCollector(
        std::filesystem::path root,
        core::UserTable users,
        FileOwners owners,
        core::AppCatalog apps);

    /// Collector over the real `/proc`, with `/etc/passwd` and the pacman database loaded.
    ///
    /// Loading the package index takes a noticeable fraction of a second; a machine without
    /// pacman simply gets no package names.
    ///
    /// @return the collector, or `Io` when `/etc/passwd` or the pacman database exists but
    ///         cannot be read
    [[nodiscard]] static Reading<ProcCollector> system();

    /// Reads `/proc/stat` and `/proc/[pid]/stat` of every process.
    ///
    /// A process that exits mid-scan is counted in `Snapshot::vanished`. Any other per-process
    /// problem is returned as data in `Snapshot::failures`, never dropped. Files are decoded as
    /// lossy UTF-8: the kernel cuts the command name at 15 bytes, which can split a multibyte
    /// character, and such a process must still be listed.
    ///
    /// @return the snapshot, or `Io` when `/proc/stat` or the process directory cannot be read,
    ///         `CpuStat` when `/proc/stat` is malformed
    [[nodiscard]] Reading<Snapshot> collect();

    /// The number of processes the last `collect` found, used to size the next one.
    [[nodiscard]] std::size_t process_hint() const noexcept {
        return process_hint_;
    }

private:
    struct Scan {
        std::vector<ProcessRecord> processes;
        std::vector<ProcessFailure> failures;
        std::size_t vanished = 0;
    };

    /// What the last scan read of one process, to skip parsing it again when nothing changed.
    struct Remembered {
        std::string raw;            ///< the bytes of its `stat` file
        core::ProcessSample sample; ///< what they parsed to
        std::uint64_t seen;         ///< the scan that last saw it
    };

    /// A process name found in the procfs directory, with its numeric identifier.
    struct Entry {
        core::Pid pid;
        std::string name;
    };

    /// What reading one process produced.
    struct Slot {
        /// How the read ended.
        enum class Kind : std::uint8_t {
            Vanished,  ///< the process exited before it could be read
            Failed,    ///< something else went wrong (`failure`)
            Fresh,     ///< newly parsed (`sample`, `raw`)
            Unchanged, ///< same bytes as last time, so `sample` is the remembered one
        };

        Kind kind = Kind::Vanished;
        std::optional<core::ProcessSample> sample;
        std::optional<ProcessFailure> failure;
        std::string raw;
    };

    [[nodiscard]] Reading<core::CpuSnapshot> read_cpu();
    [[nodiscard]] Reading<Scan> scan_processes();

    /// Scratch space of one reading thread.
    struct Buffers {
        std::string path;
        std::string bytes;
        std::string scratch;
    };

    [[nodiscard]] Slot read_one(const Entry& entry, Buffers& buffers) const;
    void read_entries(const std::vector<Entry>& entries, std::vector<Slot>& slots) const;

    std::filesystem::path root_;
    std::string buffer_;
    std::unordered_map<core::Pid, Remembered> remembered_;
    std::uint64_t scan_number_ = 0;
    std::size_t process_hint_;
    StaticsResolver statics_;
};

} // namespace borba::sources
