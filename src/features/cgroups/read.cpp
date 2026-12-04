#include "features/cgroups/read.hpp"

#include <algorithm>

#include "borba/sources/files.hpp"

namespace borba::sources {

namespace {

constexpr std::string_view CONTROLLERS_FILE = "cgroup.controllers";
constexpr std::string_view CPU_STAT_FILE = "cpu.stat";
constexpr std::string_view MEMORY_FILE = "memory.current";
constexpr std::string_view IO_STAT_FILE = "io.stat";
constexpr std::string_view PIDS_FILE = "pids.current";
/// The deepest nesting that is followed; real hierarchies are far shallower.
constexpr std::uint8_t MAX_DEPTH = 16;

/// Names of the subdirectories of `directory` that stand for a slice, service or scope, sorted.
std::vector<std::string> unit_directories(const std::filesystem::path& directory) {
    std::vector<std::string> names;
    std::error_code failure;
    for (std::filesystem::directory_iterator entry(directory, failure), end;
         !failure && entry != end;
         entry.increment(failure)) {
        const std::string name = entry->path().filename().string();
        std::error_code type_failure;
        const bool is_directory =
            entry->symlink_status(type_failure).type() == std::filesystem::file_type::directory;
        if (is_directory && !type_failure && core::cgroup_kind_of(name).has_value()) {
            names.push_back(name);
        }
    }
    std::ranges::sort(names);
    return names;
}

/// Whether any service or scope is nested under `directory`.
bool holds_units(const std::filesystem::path& directory, std::uint8_t depth) {
    if (depth >= MAX_DEPTH) {
        return false;
    }
    return std::ranges::any_of(unit_directories(directory), [&](const std::string& name) {
        const auto kind = core::cgroup_kind_of(name);
        return kind != core::CgroupKind::Slice || holds_units(directory / name, depth + 1);
    });
}

template <typename Value, typename Parse>
std::optional<Value> read_counter(const std::filesystem::path& file, Parse parse) {
    const auto text = read_text(file);
    if (!text.has_value()) {
        return std::nullopt;
    }
    auto parsed = parse(*text);
    if (!parsed.has_value()) {
        return std::nullopt;
    }
    return std::move(*parsed);
}

CgroupCounters read_counters(
    const std::filesystem::path& directory,
    std::string path,
    std::string_view directory_name,
    core::CgroupKind kind,
    std::uint8_t depth) {
    const auto counter = [](std::string_view text) {
        return core::parse_counter(text);
    };
    CgroupCounters counters;
    counters.path = std::move(path);
    counters.kind = kind;
    counters.name = core::unescape_unit_name(directory_name);
    counters.depth = depth;
    counters.cpu_usec =
        read_counter<std::uint64_t>(directory / CPU_STAT_FILE, [](std::string_view text) {
            return core::parse_cpu_usage(text);
        });
    const auto memory = read_counter<std::uint64_t>(directory / MEMORY_FILE, counter);
    if (memory.has_value()) {
        counters.memory = core::Bytes(*memory);
    }
    counters.io = read_counter<core::CgroupIo>(
        directory / IO_STAT_FILE, [](std::string_view text) { return core::parse_io_stat(text); });
    counters.processes = read_counter<std::uint64_t>(directory / PIDS_FILE, counter);
    return counters;
}

/// Lists what is under `directory`: slices (all), and services and scopes that hold no other unit.
void walk(
    const std::filesystem::path& directory,
    const std::string& relative,
    std::uint8_t depth,
    std::vector<CgroupCounters>& out) {
    if (depth >= MAX_DEPTH) {
        return;
    }
    for (const std::string& name : unit_directories(directory)) {
        const auto kind = core::cgroup_kind_of(name);
        if (!kind.has_value()) {
            continue;
        }
        const std::filesystem::path child = directory / name;
        const std::string path = relative.empty() ? name : relative + '/' + name;
        const bool is_slice = *kind == core::CgroupKind::Slice;
        const bool shown = is_slice || !holds_units(child, depth + 1);
        if (shown) {
            out.push_back(read_counters(child, path, name, *kind, depth));
        }
        if (is_slice || !shown) {
            walk(child, path, shown ? static_cast<std::uint8_t>(depth + 1) : depth, out);
        }
    }
}

} // namespace

Reading<std::vector<CgroupCounters>> read_cgroups(const std::filesystem::path& root) {
    const auto controllers = read_text(root / CONTROLLERS_FILE);
    if (!controllers.has_value()) {
        return std::unexpected(io_error((root / CONTROLLERS_FILE).string(), controllers.error()));
    }
    std::vector<CgroupCounters> cgroups;
    walk(root, std::string{}, 0, cgroups);
    return cgroups;
}

} // namespace borba::sources
