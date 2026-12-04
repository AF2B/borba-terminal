#include "borba/sources/system.hpp"

#include <algorithm>
#include <array>
#include <unordered_set>

#include <unistd.h>

#include "borba/core/text.hpp"
#include "borba/sources/files.hpp"

#include "features/cgroups/read.hpp"

namespace borba::sources {

namespace {

constexpr std::string_view MEMINFO = "/proc/meminfo";
constexpr std::string_view LOADAVG = "/proc/loadavg";
constexpr std::string_view UPTIME = "/proc/uptime";
constexpr std::string_view PRESSURE_CPU = "/proc/pressure/cpu";
constexpr std::string_view PRESSURE_MEMORY = "/proc/pressure/memory";
constexpr std::string_view PRESSURE_IO = "/proc/pressure/io";
constexpr std::string_view NET_DEV = "/proc/net/dev";
constexpr std::string_view DISKSTATS = "/proc/diskstats";
constexpr std::string_view MOUNTS = "/proc/mounts";
constexpr std::string_view SYS_BLOCK = "/sys/block";
constexpr std::string_view CGROUP_ROOT = "/sys/fs/cgroup";
constexpr std::string_view HWMON = "/sys/class/hwmon";
constexpr std::string_view HWMON_NAME = "name";
constexpr std::string_view HWMON_TEMPERATURE = "temp1_input";
/// Sensor drivers that report the CPU package temperature, best first.
constexpr std::array<std::string_view, 4> PREFERRED_SENSORS = {
    "coretemp", "k10temp", "zenpower", "acpitz"};
/// Block device name prefixes that are not physical disks.
constexpr std::array<std::string_view, 3> VIRTUAL_DISK_PREFIXES = {"loop", "ram", "zram"};
constexpr int NO_SENSOR = 19; // ENODEV

/// Reads `path` and hands the text to `parse`, keeping the cause of either failure.
template <typename Parse>
auto read_parsed(std::string_view path, Parse parse)
    -> Reading<typename decltype(parse(std::string_view{}))::value_type> {
    const std::string file(path);
    const auto text = read_text(file);
    if (!text.has_value()) {
        return std::unexpected(io_error(file, text.error()));
    }
    auto parsed = parse(*text);
    if (!parsed.has_value()) {
        return std::unexpected(parse_error(file, std::string(core::describe(parsed.error()))));
    }
    return std::move(*parsed);
}

Reading<std::unordered_set<std::string>> physical_disks(const std::string& sys_block) {
    const auto names = list_directory(sys_block);
    if (!names.has_value()) {
        return std::unexpected(io_error(sys_block, names.error()));
    }
    std::unordered_set<std::string> physical;
    for (const std::string& name : *names) {
        const bool is_virtual =
            std::ranges::any_of(VIRTUAL_DISK_PREFIXES, [&name](std::string_view prefix) {
                return name.starts_with(prefix);
            });
        if (!is_virtual) {
            physical.insert(name);
        }
    }
    return physical;
}

Reading<std::vector<core::DiskCounters>> read_disks() {
    const auto physical = physical_disks(std::string(SYS_BLOCK));
    if (!physical.has_value()) {
        return std::unexpected(physical.error());
    }
    auto all =
        read_parsed(DISKSTATS, [](std::string_view text) { return core::parse_diskstats(text); });
    if (!all.has_value()) {
        return std::unexpected(all.error());
    }
    std::vector<core::DiskCounters> disks;
    for (core::DiskCounters& disk : *all) {
        if (physical->contains(disk.device())) {
            disks.push_back(std::move(disk));
        }
    }
    return disks;
}

std::optional<MountUsage> usage_of(core::Mount mount) {
    const auto space = filesystem_space(mount.mount_point());
    if (!space.has_value()) {
        return std::nullopt;
    }
    const std::uint64_t used =
        space->total_bytes > space->free_bytes ? space->total_bytes - space->free_bytes : 0;
    return MountUsage(std::move(mount), core::Bytes(space->total_bytes), core::Bytes(used));
}

Reading<MountReport> read_mounts() {
    const std::string path(MOUNTS);
    const auto text = read_text(path);
    if (!text.has_value()) {
        return std::unexpected(io_error(path, text.error()));
    }

    std::unordered_set<std::string> seen_devices;
    std::vector<MountUsage> usages;
    std::size_t unreadable = 0;
    for (core::Mount& mount : core::parse_mounts(*text)) {
        if (!seen_devices.insert(mount.device()).second) {
            continue;
        }
        if (auto usage = usage_of(std::move(mount))) {
            usages.push_back(std::move(*usage));
        } else {
            ++unreadable;
        }
    }
    return MountReport(std::move(usages), unreadable);
}

} // namespace

Reading<core::MilliCelsius> read_temperature(const std::string& hwmon) {
    const auto directories = list_directory(hwmon);
    if (!directories.has_value()) {
        return std::unexpected(io_error(hwmon, directories.error()));
    }

    std::optional<std::pair<std::size_t, std::string>> best;
    for (const std::string& name : *directories) {
        const std::string directory = hwmon + '/' + name;
        const auto sensor = read_text(directory + '/' + std::string(HWMON_NAME));
        if (!sensor.has_value()) {
            continue;
        }
        const std::string_view sensor_name = core::trim(*sensor);
        const auto* rank = std::ranges::find(PREFERRED_SENSORS, sensor_name);
        if (rank == PREFERRED_SENSORS.end()) {
            continue;
        }
        const auto position = static_cast<std::size_t>(rank - PREFERRED_SENSORS.begin());
        if (!best.has_value() || position < best->first) {
            best = std::make_pair(position, directory);
        }
    }

    if (!best.has_value()) {
        return std::unexpected(io_error(hwmon, IoFailure{NO_SENSOR}));
    }
    const std::string file = best->second + '/' + std::string(HWMON_TEMPERATURE);
    const auto text = read_text(file);
    if (!text.has_value()) {
        return std::unexpected(io_error(file, text.error()));
    }
    const auto temperature = core::parse_millicelsius(*text);
    if (!temperature.has_value()) {
        return std::unexpected(parse_error(file, std::string(core::describe(temperature.error()))));
    }
    return *temperature;
}

Reading<SystemCollector> SystemCollector::system() {
    auto processes = ProcCollector::system();
    if (!processes.has_value()) {
        return std::unexpected(processes.error());
    }
    return SystemCollector(std::move(*processes));
}

Reading<core::PageSize> SystemCollector::page_size() {
    const long raw = ::sysconf(_SC_PAGESIZE);
    const auto size = core::PageSize::create(raw > 0 ? static_cast<std::uint64_t>(raw) : 0);
    if (!size.has_value()) {
        return std::unexpected(SourceError{source_error::PageSize{}});
    }
    return *size;
}

Reading<SystemSnapshot> SystemCollector::collect() {
    auto processes = processes_.collect();
    if (!processes.has_value()) {
        return std::unexpected(processes.error());
    }

    return SystemSnapshot{
        .taken_at = std::chrono::steady_clock::now(),
        .processes = std::move(*processes),
        .memory =
            read_parsed(MEMINFO, [](std::string_view text) { return core::parse_meminfo(text); }),
        .load =
            read_parsed(LOADAVG, [](std::string_view text) { return core::parse_loadavg(text); }),
        .uptime =
            read_parsed(UPTIME, [](std::string_view text) { return core::parse_uptime(text); }),
        .cpu_pressure = read_parsed(
            PRESSURE_CPU, [](std::string_view text) { return core::parse_pressure(text); }),
        .memory_pressure = read_parsed(
            PRESSURE_MEMORY, [](std::string_view text) { return core::parse_pressure(text); }),
        .io_pressure = read_parsed(
            PRESSURE_IO, [](std::string_view text) { return core::parse_pressure(text); }),
        .temperature = read_temperature(std::string(HWMON)),
        .network =
            read_parsed(NET_DEV, [](std::string_view text) { return core::parse_net_dev(text); }),
        .disks = read_disks(),
        .mounts = read_mounts(),
        .cgroups = read_cgroups(CGROUP_ROOT),
    };
}

} // namespace borba::sources
