#include "borba/app/model_builder.hpp"

#include <algorithm>

#include "borba/core/io_stats.hpp"

namespace borba::app {

namespace {

constexpr std::string_view LOOPBACK = "lo";
constexpr std::string_view SERVICES_NOT_LOADED = "systemd units not loaded yet";

template <typename Value> std::optional<Value> ok_or_none(const sources::Reading<Value>& reading) {
    if (!reading.has_value()) {
        return std::nullopt;
    }
    return *reading;
}

std::optional<core::BytesPerSecond> rate(
    const std::optional<core::Bytes>& before,
    core::Bytes now,
    const std::optional<std::chrono::milliseconds>& elapsed) {
    if (!before.has_value() || !elapsed.has_value()) {
        return std::nullopt;
    }
    return core::bytes_per_second(*before, now, *elapsed);
}

std::uint64_t rate_value(const std::optional<core::BytesPerSecond>& value) noexcept {
    return value.has_value() ? value->get() : 0;
}

std::vector<tui::MountRow> mount_rows(const sources::SystemSnapshot& snapshot) {
    std::vector<tui::MountRow> rows;
    if (!snapshot.mounts.has_value()) {
        return rows;
    }
    rows.reserve(snapshot.mounts->usages().size());
    for (const sources::MountUsage& usage : snapshot.mounts->usages()) {
        rows.push_back(
            tui::MountRow{
                .mount_point = usage.mount().mount_point(),
                .fs_type = usage.mount().fs_type(),
                .total = usage.total(),
                .used = usage.used(),
            });
    }
    return rows;
}

} // namespace

ModelBuilder::ModelBuilder(
    std::size_t history_len, core::PageSize page_size, std::string kernel_release)
    : history_len_(history_len)
    , page_size_(page_size)
    , kernel_release_(std::move(kernel_release))
    , cpu_history_(history_len)
    , services_(std::unexpected(std::string(SERVICES_NOT_LOADED))) {}

void ModelBuilder::set_services(tui::Shown<core::UnitList> services) {
    services_ = std::move(services);
}

tui::Model ModelBuilder::build(const sources::SystemSnapshot& snapshot) {
    const sources::Snapshot& processes = snapshot.processes;
    const core::CpuSnapshot& cpu = processes.cpu();
    Elapsed elapsed_wall;
    if (previous_.has_value() && snapshot.taken_at >= previous_->taken_at) {
        elapsed_wall = std::chrono::duration_cast<std::chrono::milliseconds>(
            snapshot.taken_at - previous_->taken_at);
    }

    std::vector<core::Permille> cores = core_usage(cpu);
    cpu_history_.push(total_usage(cpu).get());
    std::vector<tui::ProcessRow> rows = process_rows(processes.processes(), cpu);
    std::vector<tui::NetRow> network = network_rows(snapshot, elapsed_wall);
    std::vector<tui::DiskRow> disks = disk_rows(snapshot, elapsed_wall);
    std::vector<tui::CgroupRow> cgroups = cgroup_rows(snapshot, elapsed_wall);
    remember(snapshot);

    return tui::Model{
        .processes = std::move(rows),
        .vanished = processes.vanished(),
        .failed = processes.failures().size(),
        .cores = std::move(cores),
        .cpu_history = cpu_history_,
        .memory = ok_or_none(snapshot.memory),
        .load = ok_or_none(snapshot.load),
        .uptime = ok_or_none(snapshot.uptime),
        .temperature = ok_or_none(snapshot.temperature),
        .pressure =
            tui::PressureView{
                .cpu = ok_or_none(snapshot.cpu_pressure),
                .memory = ok_or_none(snapshot.memory_pressure),
                .io = ok_or_none(snapshot.io_pressure),
            },
        .kernel_release = kernel_release_,
        .services = services_,
        .network = std::move(network),
        .disks = std::move(disks),
        .mounts = mount_rows(snapshot),
        .cgroups = std::move(cgroups),
    };
}

std::vector<core::Permille> ModelBuilder::core_usage(const core::CpuSnapshot& cpu) const {
    std::vector<core::Permille> usage(cpu.cores().size(), core::Permille(0));
    if (!previous_.has_value()) {
        return usage;
    }
    const std::vector<core::CpuTimes>& before = previous_->cpu.cores();
    for (std::size_t index = 0; index < usage.size() && index < before.size(); ++index) {
        const auto busy = core::busy_permille(core::SamplePair(before[index], cpu.cores()[index]));
        usage[index] = busy.value_or(core::Permille(0));
    }
    return usage;
}

core::Permille ModelBuilder::total_usage(const core::CpuSnapshot& cpu) const {
    if (!previous_.has_value()) {
        return core::Permille(0);
    }
    return core::busy_permille(core::SamplePair(previous_->cpu.total(), cpu.total()))
        .value_or(core::Permille(0));
}

std::vector<tui::ProcessRow> ModelBuilder::process_rows(
    const std::vector<sources::ProcessRecord>& records, const core::CpuSnapshot& cpu) const {
    std::optional<core::ElapsedTicks> elapsed;
    if (previous_.has_value()) {
        const auto window = core::SamplePair(previous_->cpu.total(), cpu.total());
        if (const auto ticks = core::elapsed_per_core(window, cpu.cores().size())) {
            elapsed = *ticks;
        }
    }

    std::vector<tui::ProcessRow> rows;
    rows.reserve(records.size());
    for (const sources::ProcessRecord& record : records) {
        const core::ProcessSample& sample = record.sample();
        const sources::ProcessStatics& statics = record.statics();
        rows.push_back(
            tui::ProcessRow{
                .pid = sample.pid(),
                .start_time = sample.id().start_time(),
                .parent = sample.parent(),
                .user = statics.user(),
                .state = sample.state(),
                .cpu = process_usage(sample.id(), sample.cpu_ticks(), elapsed),
                .memory = page_size_.bytes_in(sample.resident_pages()).value_or(core::Bytes(0)),
                .nice = sample.nice(),
                .threads = sample.threads(),
                .unit = statics.unit(),
                .package = statics.package(),
                .app = statics.app(),
                .command = statics.command(),
            });
    }
    return rows;
}

core::Permille ModelBuilder::process_usage(
    const core::ProcessId& id,
    core::CpuTicks ticks,
    const std::optional<core::ElapsedTicks>& elapsed) const {
    // Keyed by PID plus start time: a reused PID is a new process, never a CPU spike.
    if (!previous_.has_value() || !elapsed.has_value()) {
        return core::Permille(0);
    }
    const auto before = previous_->ticks.find(id);
    if (before == previous_->ticks.end()) {
        return core::Permille(0);
    }
    return core::cpu_permille(core::SamplePair(before->second, ticks), *elapsed)
        .value_or(core::Permille(0));
}

std::vector<tui::NetRow>
ModelBuilder::network_rows(const sources::SystemSnapshot& snapshot, const Elapsed& elapsed) {
    std::vector<tui::NetRow> rows;
    if (!snapshot.network.has_value()) {
        return rows;
    }
    rows.reserve(snapshot.network->size());
    for (const core::NetCounters& interface : *snapshot.network) {
        if (interface.interface() == LOOPBACK) {
            continue;
        }
        std::optional<std::pair<core::Bytes, core::Bytes>> before;
        if (previous_.has_value()) {
            if (const auto found = previous_->network.find(interface.interface());
                found != previous_->network.end()) {
                before = found->second;
            }
        }
        const auto received = rate(
            before.has_value() ? std::optional<core::Bytes>(before->first) : std::nullopt,
            interface.received(),
            elapsed);
        const auto sent = rate(
            before.has_value() ? std::optional<core::Bytes>(before->second) : std::nullopt,
            interface.sent(),
            elapsed);

        auto [history, inserted] = network_history_.try_emplace(
            interface.interface(),
            core::History<std::uint64_t>(history_len_),
            core::History<std::uint64_t>(history_len_));
        history->second.first.push(rate_value(received));
        history->second.second.push(rate_value(sent));

        rows.push_back(
            tui::NetRow{
                .name = interface.interface(),
                .received = received,
                .sent = sent,
                .received_history = history->second.first,
                .sent_history = history->second.second,
            });
    }
    return rows;
}

std::vector<tui::DiskRow>
ModelBuilder::disk_rows(const sources::SystemSnapshot& snapshot, const Elapsed& elapsed) const {
    std::vector<tui::DiskRow> rows;
    if (!snapshot.disks.has_value()) {
        return rows;
    }
    rows.reserve(snapshot.disks->size());
    for (const core::DiskCounters& disk : *snapshot.disks) {
        std::optional<core::Bytes> read_before;
        std::optional<core::Bytes> written_before;
        if (previous_.has_value()) {
            if (const auto found = previous_->disks.find(disk.device());
                found != previous_->disks.end()) {
                read_before = found->second.first;
                written_before = found->second.second;
            }
        }
        rows.push_back(
            tui::DiskRow{
                .name = disk.device(),
                .read = rate(read_before, disk.read(), elapsed),
                .written = rate(written_before, disk.written(), elapsed),
            });
    }
    return rows;
}

std::vector<tui::CgroupRow>
ModelBuilder::cgroup_rows(const sources::SystemSnapshot& snapshot, const Elapsed& elapsed) const {
    std::vector<tui::CgroupRow> rows;
    if (!snapshot.cgroups.has_value()) {
        return rows;
    }
    rows.reserve(snapshot.cgroups->size());
    for (const sources::CgroupCounters& now : *snapshot.cgroups) {
        const sources::CgroupCounters* before = nullptr;
        if (previous_.has_value()) {
            if (const auto found = previous_->cgroups.find(now.path);
                found != previous_->cgroups.end()) {
                before = &found->second;
            }
        }
        tui::CgroupRow row{
            .kind = now.kind,
            .name = now.name,
            .depth = now.depth,
            .cpu = std::nullopt,
            .memory = now.memory,
            .read = std::nullopt,
            .written = std::nullopt,
            .processes = now.processes,
        };
        if (before != nullptr && elapsed.has_value()) {
            if (before->cpu_usec.has_value() && now.cpu_usec.has_value()) {
                row.cpu = core::cgroup_permille(*before->cpu_usec, *now.cpu_usec, *elapsed);
            }
            if (before->io.has_value() && now.io.has_value()) {
                row.read = core::bytes_per_second(before->io->read, now.io->read, *elapsed);
                row.written =
                    core::bytes_per_second(before->io->written, now.io->written, *elapsed);
            }
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

void ModelBuilder::remember(const sources::SystemSnapshot& snapshot) {
    const sources::Snapshot& processes = snapshot.processes;
    Previous next{
        .taken_at = snapshot.taken_at,
        .cpu = processes.cpu(),
        .ticks = {},
        .network = {},
        .disks = {},
        .cgroups = {},
    };
    next.ticks.reserve(processes.processes().size());
    for (const sources::ProcessRecord& record : processes.processes()) {
        next.ticks.emplace(record.sample().id(), record.sample().cpu_ticks());
    }
    if (snapshot.network.has_value()) {
        for (const core::NetCounters& net : *snapshot.network) {
            next.network.emplace(net.interface(), std::pair(net.received(), net.sent()));
        }
    }
    if (snapshot.disks.has_value()) {
        for (const core::DiskCounters& disk : *snapshot.disks) {
            next.disks.emplace(disk.device(), std::pair(disk.read(), disk.written()));
        }
    }
    if (snapshot.cgroups.has_value()) {
        next.cgroups.reserve(snapshot.cgroups->size());
        for (const sources::CgroupCounters& cgroup : *snapshot.cgroups) {
            next.cgroups.emplace(cgroup.path, cgroup);
        }
    }
    previous_ = std::move(next);
}

} // namespace borba::app
