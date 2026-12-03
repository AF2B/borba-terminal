#include "borba/sources/proc.hpp"

#include "borba/core/text.hpp"
#include "borba/sources/files.hpp"

namespace borba::sources {

namespace {

constexpr std::string_view SYSTEM_PROC_ROOT = "/proc";
constexpr std::string_view PASSWD_FILE = "/etc/passwd";
constexpr std::string_view STAT_FILE = "stat";
constexpr std::size_t INITIAL_PROCESS_CAPACITY = 512;
constexpr std::size_t INITIAL_BUFFER_CAPACITY = 8 * 1'024;

std::optional<core::Pid> pid_of(const std::string& name) {
    const auto raw = core::parse_number<std::uint32_t>(name);
    return raw.has_value() ? std::optional<core::Pid>(core::Pid(*raw)) : std::nullopt;
}

} // namespace

ProcCollector::ProcCollector(std::filesystem::path root)
    : ProcCollector(std::move(root), core::UserTable{}, FileOwners{}) {}

ProcCollector::ProcCollector(std::filesystem::path root, core::UserTable users, FileOwners owners)
    : root_(std::move(root))
    , process_hint_(INITIAL_PROCESS_CAPACITY)
    , statics_(std::move(users), std::move(owners)) {
    buffer_.reserve(INITIAL_BUFFER_CAPACITY);
}

Reading<ProcCollector> ProcCollector::system() {
    const auto passwd = read_text(std::string(PASSWD_FILE));
    if (!passwd.has_value()) {
        return std::unexpected(io_error(std::string(PASSWD_FILE), passwd.error()));
    }
    auto owners = FileOwners::load(std::string(PACMAN_LOCAL_DB));
    if (!owners.has_value()) {
        return std::unexpected(owners.error());
    }
    return ProcCollector(
        std::string(SYSTEM_PROC_ROOT), core::UserTable::parse(*passwd), std::move(*owners));
}

Reading<core::CpuSnapshot> ProcCollector::read_cpu() {
    const std::filesystem::path stat_path = root_ / STAT_FILE;
    if (const auto read = read_file_into(stat_path, buffer_); !read.has_value()) {
        return std::unexpected(io_error(stat_path.string(), read.error()));
    }
    auto cpu = core::parse_cpu_stat(core::lossy_utf8(buffer_));
    if (!cpu.has_value()) {
        return std::unexpected(SourceError{source_error::CpuStat{cpu.error()}});
    }
    return std::move(*cpu);
}

Reading<ProcCollector::Scan> ProcCollector::scan_processes() {
    const auto names = list_directory(root_);
    if (!names.has_value()) {
        return std::unexpected(io_error(root_.string(), names.error()));
    }

    statics_.begin_scan();
    Scan scan;
    scan.processes.reserve(process_hint_);

    for (const std::string& name : *names) {
        const auto pid = pid_of(name);
        if (!pid.has_value()) {
            continue;
        }
        const std::filesystem::path directory = root_ / name;
        const auto read = read_file_into(directory / STAT_FILE, buffer_);
        if (!read.has_value()) {
            if (read.error().is_vanished()) {
                ++scan.vanished;
            } else {
                scan.failures.emplace_back(*pid, process_failure::Io{read.error()});
            }
            continue;
        }
        auto sample = core::parse_process_stat(core::lossy_utf8(buffer_));
        if (!sample.has_value()) {
            scan.failures.emplace_back(*pid, process_failure::Parse{sample.error()});
            continue;
        }
        auto statics = statics_.resolve(directory, *sample);
        scan.processes.emplace_back(std::move(*sample), std::move(statics));
    }

    statics_.end_scan();
    return scan;
}

Reading<Snapshot> ProcCollector::collect() {
    auto cpu = read_cpu();
    if (!cpu.has_value()) {
        return std::unexpected(cpu.error());
    }
    auto scan = scan_processes();
    if (!scan.has_value()) {
        return std::unexpected(scan.error());
    }
    process_hint_ = scan->processes.size();
    return Snapshot(
        std::move(scan->processes), std::move(scan->failures), scan->vanished, std::move(*cpu));
}

} // namespace borba::sources
