#include "borba/sources/proc.hpp"

#include <algorithm>
#include <system_error>
#include <thread>

#include "borba/core/text.hpp"
#include "borba/sources/files.hpp"

#include "features/apps/read.hpp"

namespace borba::sources {

namespace {

constexpr std::string_view SYSTEM_PROC_ROOT = "/proc";
constexpr std::string_view PASSWD_FILE = "/etc/passwd";
constexpr std::string_view STAT_FILE = "stat";
constexpr std::size_t INITIAL_PROCESS_CAPACITY = 512;
constexpr std::size_t INITIAL_BUFFER_CAPACITY = 8'192;
// Below this many processes, starting threads costs more than it saves.
constexpr std::size_t PARALLEL_MIN_PROCESSES = 256;
constexpr std::size_t MAX_READERS = 4;

std::optional<core::Pid> pid_of(const std::string& name) {
    const auto raw = core::parse_number<std::uint32_t>(name);
    return raw.has_value() ? std::optional<core::Pid>(core::Pid(*raw)) : std::nullopt;
}

} // namespace

ProcCollector::ProcCollector(std::filesystem::path root)
    : ProcCollector(std::move(root), core::UserTable{}, FileOwners{}, core::AppCatalog{}) {}

ProcCollector::ProcCollector(
    std::filesystem::path root, core::UserTable users, FileOwners owners, core::AppCatalog apps)
    : root_(std::move(root))
    , process_hint_(INITIAL_PROCESS_CAPACITY)
    , statics_(std::move(users), std::move(owners), std::move(apps)) {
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
        std::string(SYSTEM_PROC_ROOT),
        core::UserTable::parse(*passwd),
        std::move(*owners),
        load_app_catalog(application_directories()));
}

Reading<core::CpuSnapshot> ProcCollector::read_cpu() {
    const std::filesystem::path stat_path = root_ / STAT_FILE;
    if (const auto read = read_file_into(stat_path, buffer_); !read.has_value()) {
        return std::unexpected(io_error(stat_path.string(), read.error()));
    }
    std::string repaired;
    auto cpu = core::parse_cpu_stat(core::valid_utf8(buffer_, repaired));
    if (!cpu.has_value()) {
        return std::unexpected(SourceError{source_error::CpuStat{cpu.error()}});
    }
    return std::move(*cpu);
}

ProcCollector::Slot ProcCollector::read_one(const Entry& entry, Buffers& buffers) const {
    // The path is built in a reused string: no `path` objects, no allocation per process.
    buffers.path.assign(root_.native());
    buffers.path += '/';
    buffers.path += entry.name;
    buffers.path += '/';
    buffers.path += STAT_FILE;

    Slot slot;
    const auto read = read_file_at(buffers.path, buffers.bytes);
    if (!read.has_value()) {
        if (read.error().is_vanished()) {
            return slot;
        }
        slot.kind = Slot::Kind::Failed;
        slot.failure.emplace(entry.pid, process_failure::Io{read.error()});
        return slot;
    }

    // Same bytes as last time: the same process in the same state, so nothing to parse.
    if (const auto known = remembered_.find(entry.pid);
        known != remembered_.end() && known->second.raw == buffers.bytes) {
        slot.kind = Slot::Kind::Unchanged;
        slot.sample = known->second.sample;
        return slot;
    }

    auto sample = core::parse_process_stat(core::valid_utf8(buffers.bytes, buffers.scratch));
    if (!sample.has_value()) {
        slot.kind = Slot::Kind::Failed;
        slot.failure.emplace(entry.pid, process_failure::Parse{sample.error()});
        return slot;
    }
    slot.kind = Slot::Kind::Fresh;
    slot.sample = std::move(*sample);
    slot.raw = buffers.bytes;
    return slot;
}

void ProcCollector::read_entries(
    const std::vector<Entry>& entries, std::vector<Slot>& slots) const {
    const auto read_range = [this, &entries, &slots](std::size_t first, std::size_t last) {
        Buffers buffers;
        buffers.bytes.reserve(INITIAL_BUFFER_CAPACITY);
        for (std::size_t index = first; index < last; ++index) {
            slots[index] = read_one(entries[index], buffers);
        }
    };

    const std::size_t hardware = std::max<std::size_t>(std::thread::hardware_concurrency(), 1);
    const std::size_t readers =
        entries.size() < PARALLEL_MIN_PROCESSES
            ? 1
            : std::min<std::size_t>({hardware, MAX_READERS, entries.size()});
    if (readers == 1) {
        read_range(0, entries.size());
        return;
    }

    // Every reader fills its own range of `slots`; `remembered_` is only read meanwhile.
    const std::size_t share = (entries.size() + readers - 1) / readers;
    std::vector<std::jthread> helpers;
    helpers.reserve(readers - 1);
    for (std::size_t reader = 1; reader < readers; ++reader) {
        const std::size_t first = std::min(reader * share, entries.size());
        const std::size_t last = std::min(first + share, entries.size());
        try {
            helpers.emplace_back(read_range, first, last);
        } catch (const std::system_error&) {
            read_range(first, last); // no thread available: do this share here
        }
    }
    read_range(0, std::min(share, entries.size()));
}

Reading<ProcCollector::Scan> ProcCollector::scan_processes() {
    const auto names = list_directory(root_);
    if (!names.has_value()) {
        return std::unexpected(io_error(root_.string(), names.error()));
    }

    std::vector<Entry> entries;
    entries.reserve(process_hint_);
    for (const std::string& name : *names) {
        if (const auto pid = pid_of(name)) {
            entries.push_back({*pid, name});
        }
    }
    std::vector<Slot> slots(entries.size());
    read_entries(entries, slots);

    statics_.begin_scan();
    ++scan_number_;
    Scan scan;
    scan.processes.reserve(entries.size());
    for (std::size_t index = 0; index < entries.size(); ++index) {
        Slot& slot = slots[index];
        const Entry& entry = entries[index];
        if (slot.kind == Slot::Kind::Vanished) {
            ++scan.vanished;
            continue;
        }
        if (slot.kind == Slot::Kind::Failed) {
            if (slot.failure.has_value()) {
                scan.failures.push_back(*slot.failure);
            }
            continue;
        }
        if (!slot.sample.has_value()) {
            continue;
        }
        if (slot.kind == Slot::Kind::Fresh) {
            remembered_.insert_or_assign(
                entry.pid, Remembered{std::move(slot.raw), *slot.sample, scan_number_});
        } else {
            remembered_.at(entry.pid).seen = scan_number_;
        }
        auto statics = statics_.find(slot.sample->id());
        if (statics == nullptr) {
            statics = statics_.resolve(root_ / entry.name, *slot.sample);
        }
        scan.processes.emplace_back(std::move(*slot.sample), std::move(statics));
    }

    std::erase_if(
        remembered_, [this](const auto& item) { return item.second.seen != scan_number_; });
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
