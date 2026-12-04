#include "borba/app/recording.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <format>
#include <fstream>
#include <limits>
#include <sstream>
#include <thread>
#include <unordered_map>

#include "borba/app/private_file.hpp"
#include "borba/core/clock.hpp"
#include "borba/core/text.hpp"
#include "borba/sources/files.hpp"

namespace borba::app {

namespace {

constexpr std::int64_t MILLI_PER_DEGREE = 1'000;
constexpr std::uint32_t EXPORT_NAME_ATTEMPTS = 10;
constexpr std::string_view INTERRUPTED_LINE_NEWLINE = "\n";

using core::Json;

/// A field that is missing or has the wrong type: the field's name.
template <typename Value> using Field = std::expected<Value, std::string_view>;

template <typename Value> std::unexpected<std::string_view> failed(const Field<Value>& field) {
    return std::unexpected(field.error());
}

Field<const Json*> member(const Json& json, std::string_view key) {
    const Json* found = json.get(key);
    if (found == nullptr) {
        return std::unexpected(key);
    }
    return found;
}

Field<std::uint64_t> unsigned_of(const Json& json, std::string_view key) {
    const auto found = member(json, key);
    if (!found.has_value()) {
        return failed(found);
    }
    const auto value = (*found)->as_u64();
    if (!value.has_value()) {
        return std::unexpected(key);
    }
    return *value;
}

template <typename Narrow> Field<Narrow> narrow(const Json& json, std::string_view key) {
    const auto value = unsigned_of(json, key);
    if (!value.has_value()) {
        return failed(value);
    }
    if (*value > static_cast<std::uint64_t>(std::numeric_limits<Narrow>::max())) {
        return std::unexpected(key);
    }
    return static_cast<Narrow>(*value);
}

Field<std::string_view> text_of(const Json& json, std::string_view key) {
    const auto found = member(json, key);
    if (!found.has_value()) {
        return failed(found);
    }
    const auto value = (*found)->as_str();
    if (!value.has_value()) {
        return std::unexpected(key);
    }
    return *value;
}

Field<core::Hundredths> hundredths_of(const Json& json, std::string_view key) {
    const auto found = member(json, key);
    if (!found.has_value()) {
        return failed(found);
    }
    const auto value = (*found)->as_hundredths();
    if (!value.has_value()) {
        return std::unexpected(key);
    }
    return core::Hundredths(*value);
}

Field<const Json::Array*> items_of(const Json& json, std::string_view key) {
    const auto found = member(json, key);
    if (!found.has_value()) {
        return failed(found);
    }
    const Json::Array* array = (*found)->as_array();
    if (array == nullptr) {
        return std::unexpected(key);
    }
    return array;
}

/// A member that may be `null`: the member, or nothing when it is null.
Field<const Json*> nullable(const Json& json, std::string_view key) {
    const auto found = member(json, key);
    if (!found.has_value()) {
        return failed(found);
    }
    return (*found)->is_null() ? nullptr : *found;
}

Field<std::optional<core::BytesPerSecond>> rate_of(const Json& json, std::string_view key) {
    const auto found = nullable(json, key);
    if (!found.has_value()) {
        return failed(found);
    }
    if (*found == nullptr) {
        return std::optional<core::BytesPerSecond>{};
    }
    const auto value = (*found)->as_u64();
    if (!value.has_value()) {
        return std::unexpected(key);
    }
    return std::optional<core::BytesPerSecond>(core::BytesPerSecond(*value));
}

Field<core::PressureLine> pressure_line_of(const Json& json) {
    const auto avg10 = hundredths_of(json, "avg10");
    const auto avg60 = hundredths_of(json, "avg60");
    const auto avg300 = hundredths_of(json, "avg300");
    if (!avg10.has_value()) {
        return failed(avg10);
    }
    if (!avg60.has_value()) {
        return failed(avg60);
    }
    if (!avg300.has_value()) {
        return failed(avg300);
    }
    return core::PressureLine(*avg10, *avg60, *avg300);
}

Field<std::optional<core::Pressure>> pressure_of(const Json& json, std::string_view key) {
    const auto found = nullable(json, key);
    if (!found.has_value()) {
        return failed(found);
    }
    if (*found == nullptr) {
        return std::optional<core::Pressure>{};
    }
    const auto some_json = member(**found, "some");
    if (!some_json.has_value()) {
        return failed(some_json);
    }
    const auto some = pressure_line_of(**some_json);
    if (!some.has_value()) {
        return failed(some);
    }
    std::optional<core::PressureLine> full;
    const auto full_json = nullable(**found, "full");
    if (!full_json.has_value()) {
        return failed(full_json);
    }
    if (*full_json != nullptr) {
        const auto parsed = pressure_line_of(**full_json);
        if (!parsed.has_value()) {
            return failed(parsed);
        }
        full = *parsed;
    }
    return std::optional<core::Pressure>(core::Pressure(*some, full));
}

Field<std::optional<core::MemInfo>> memory_of(const Json& json) {
    const auto found = nullable(json, "memory");
    if (!found.has_value()) {
        return failed(found);
    }
    if (*found == nullptr) {
        return std::optional<core::MemInfo>{};
    }
    const auto swap_total = unsigned_of(**found, "swap_total_bytes");
    const auto swap_used = unsigned_of(**found, "swap_used_bytes");
    const auto total = unsigned_of(**found, "total_bytes");
    const auto available = unsigned_of(**found, "available_bytes");
    if (!swap_total.has_value()) {
        return failed(swap_total);
    }
    if (!swap_used.has_value()) {
        return failed(swap_used);
    }
    if (!total.has_value()) {
        return failed(total);
    }
    if (!available.has_value()) {
        return failed(available);
    }
    const std::uint64_t swap_free = *swap_total > *swap_used ? *swap_total - *swap_used : 0;
    return std::optional<core::MemInfo>(core::MemInfo(
        core::Bytes(*total),
        core::Bytes(*available),
        core::Bytes(*swap_total),
        core::Bytes(swap_free)));
}

Field<tui::ProcessRow> process_of(const Json& json) {
    constexpr std::string_view NAME_KEY = "name";
    const auto name = text_of(json, NAME_KEY);
    const auto nice_json = member(json, "nice");
    const auto state_text = text_of(json, "state");
    const auto pid = narrow<std::uint32_t>(json, "pid");
    const auto start_time = unsigned_of(json, "start_time");
    const auto parent = narrow<std::uint32_t>(json, "parent");
    const auto user = text_of(json, "user");
    const auto cpu = unsigned_of(json, "cpu_permille");
    const auto memory = unsigned_of(json, "memory_bytes");
    const auto threads = narrow<std::uint32_t>(json, "threads");
    const auto unit = text_of(json, "unit");
    const auto package = text_of(json, "package");
    // Recordings made before the APP column have no name; the program name stands in.
    const Json* const app_member = json.get("app");
    const std::optional<std::string_view> app_text =
        app_member == nullptr ? std::nullopt : app_member->as_str();
    if (!name.has_value()) {
        return failed(name);
    }
    if (!nice_json.has_value()) {
        return failed(nice_json);
    }
    if (!state_text.has_value()) {
        return failed(state_text);
    }
    if (!pid.has_value()) {
        return failed(pid);
    }
    if (!start_time.has_value()) {
        return failed(start_time);
    }
    if (!parent.has_value()) {
        return failed(parent);
    }
    if (!user.has_value()) {
        return failed(user);
    }
    if (!cpu.has_value()) {
        return failed(cpu);
    }
    if (!memory.has_value()) {
        return failed(memory);
    }
    if (!threads.has_value()) {
        return failed(threads);
    }
    if (!unit.has_value()) {
        return failed(unit);
    }
    if (!package.has_value()) {
        return failed(package);
    }

    const auto nice_value = (*nice_json)->as_i64();
    if (!nice_value.has_value() || *nice_value < std::numeric_limits<std::int8_t>::min() ||
        *nice_value > std::numeric_limits<std::int8_t>::max()) {
        return std::unexpected(std::string_view("nice"));
    }
    if (state_text->empty()) {
        return std::unexpected(std::string_view("state"));
    }
    const auto state = core::process_state_from_code(state_text->front());
    if (!state.has_value()) {
        return std::unexpected(std::string_view("state"));
    }

    // Without recorded command lines the program name is all there is to show.
    const Json* command = json.get("command");
    const std::optional<std::string_view> recorded =
        command == nullptr ? std::nullopt : command->as_str();
    return tui::ProcessRow{
        .pid = core::Pid(*pid),
        .start_time = core::StartTime(*start_time),
        .parent = core::Pid(*parent),
        .user = std::string(*user),
        .state = *state,
        .cpu = core::Permille(*cpu),
        .memory = core::Bytes(*memory),
        .nice = core::Nice::clamped(static_cast<std::int8_t>(*nice_value)),
        .threads = core::ThreadCount(*threads),
        .unit = std::string(*unit),
        .package = std::string(*package),
        .app = std::string(app_text.value_or(*name)),
        .command = std::string(recorded.value_or(*name)),
    };
}

Field<tui::Shown<core::UnitList>> services_of(const Json& json) {
    constexpr std::string_view NOT_RECORDED = "systemd units were not recorded";
    const auto found = nullable(json, "services");
    if (!found.has_value()) {
        return failed(found);
    }
    if (*found == nullptr) {
        return tui::Shown<core::UnitList>(std::unexpected(std::string(NOT_RECORDED)));
    }
    const Json::Array* array = (*found)->as_array();
    if (array == nullptr) {
        return std::unexpected(std::string_view("services"));
    }
    std::vector<core::UnitRow> units;
    units.reserve(array->size());
    for (const Json& unit : *array) {
        const auto active_name = text_of(unit, "active");
        const auto name = text_of(unit, "name");
        const auto sub = text_of(unit, "sub");
        if (!active_name.has_value()) {
            return failed(active_name);
        }
        const auto active = core::active_state_from_name(*active_name);
        if (!active.has_value()) {
            return std::unexpected(std::string_view("active"));
        }
        if (!name.has_value()) {
            return failed(name);
        }
        if (!sub.has_value()) {
            return failed(sub);
        }
        const Json* description = unit.get("description");
        const std::optional<std::string_view> described =
            description == nullptr ? std::nullopt : description->as_str();
        units.emplace_back(
            std::string(*name), *active, std::string(*sub), std::string(described.value_or("")));
    }
    return tui::Shown<core::UnitList>(core::UnitList(std::move(units), 0));
}

Field<std::optional<core::MilliCelsius>> temperature_of(const Json& json) {
    constexpr std::string_view KEY = "temperature_celsius";
    const auto found = nullable(json, KEY);
    if (!found.has_value()) {
        return failed(found);
    }
    if (*found == nullptr) {
        return std::optional<core::MilliCelsius>{};
    }
    const auto degrees = (*found)->as_i64();
    if (!degrees.has_value()) {
        return std::unexpected(KEY);
    }
    const std::int64_t milli = *degrees * MILLI_PER_DEGREE;
    const bool fits = *degrees >= std::numeric_limits<std::int32_t>::min() / MILLI_PER_DEGREE &&
                      *degrees <= std::numeric_limits<std::int32_t>::max() / MILLI_PER_DEGREE;
    if (!fits) {
        return std::unexpected(KEY);
    }
    return std::optional<core::MilliCelsius>(core::MilliCelsius(static_cast<std::int32_t>(milli)));
}

Field<tui::NetRow> net_row_of(const Json& json, std::size_t history_len) {
    const auto name = text_of(json, "name");
    const auto received = rate_of(json, "received_bytes_per_second");
    const auto sent = rate_of(json, "sent_bytes_per_second");
    if (!name.has_value()) {
        return failed(name);
    }
    if (!received.has_value()) {
        return failed(received);
    }
    if (!sent.has_value()) {
        return failed(sent);
    }
    // The histories are filled in while loading, in recording order.
    return tui::NetRow{
        .name = std::string(*name),
        .received = *received,
        .sent = *sent,
        .received_history = core::History<std::uint64_t>(history_len),
        .sent_history = core::History<std::uint64_t>(history_len),
    };
}

Field<tui::DiskRow> disk_row_of(const Json& json) {
    const auto name = text_of(json, "name");
    const auto read = rate_of(json, "read_bytes_per_second");
    const auto written = rate_of(json, "written_bytes_per_second");
    if (!name.has_value()) {
        return failed(name);
    }
    if (!read.has_value()) {
        return failed(read);
    }
    if (!written.has_value()) {
        return failed(written);
    }
    return tui::DiskRow{.name = std::string(*name), .read = *read, .written = *written};
}

Field<std::optional<std::uint64_t>> optional_unsigned_of(const Json& json, std::string_view key) {
    const auto found = nullable(json, key);
    if (!found.has_value()) {
        return failed(found);
    }
    if (*found == nullptr) {
        return std::optional<std::uint64_t>{};
    }
    const auto value = (*found)->as_u64();
    if (!value.has_value()) {
        return std::unexpected(key);
    }
    return value;
}

Field<tui::CgroupRow> cgroup_row_of(const Json& json) {
    const auto kind_name = text_of(json, "kind");
    const auto name = text_of(json, "name");
    const auto depth = narrow<std::uint8_t>(json, "depth");
    const auto cpu = optional_unsigned_of(json, "cpu_permille");
    const auto memory = optional_unsigned_of(json, "memory_bytes");
    const auto read = rate_of(json, "read_bytes_per_second");
    const auto written = rate_of(json, "written_bytes_per_second");
    const auto processes = optional_unsigned_of(json, "processes");
    if (!kind_name.has_value()) {
        return failed(kind_name);
    }
    const auto kind = core::cgroup_kind_from_name(*kind_name);
    if (!kind.has_value()) {
        return std::unexpected(std::string_view("kind"));
    }
    if (!name.has_value()) {
        return failed(name);
    }
    if (!depth.has_value()) {
        return failed(depth);
    }
    if (!cpu.has_value()) {
        return failed(cpu);
    }
    if (!memory.has_value()) {
        return failed(memory);
    }
    if (!read.has_value()) {
        return failed(read);
    }
    if (!written.has_value()) {
        return failed(written);
    }
    if (!processes.has_value()) {
        return failed(processes);
    }
    tui::CgroupRow row{
        .kind = *kind,
        .name = std::string(*name),
        .depth = *depth,
        .cpu = std::nullopt,
        .memory = std::nullopt,
        .read = *read,
        .written = *written,
        .processes = *processes,
    };
    if (cpu->has_value()) {
        row.cpu = core::Permille(**cpu);
    }
    if (memory->has_value()) {
        row.memory = core::Bytes(**memory);
    }
    return row;
}

Field<tui::MountRow> mount_row_of(const Json& json) {
    const auto mount_point = text_of(json, "mount_point");
    const auto fs_type = text_of(json, "fs_type");
    const auto total = unsigned_of(json, "total_bytes");
    const auto used = unsigned_of(json, "used_bytes");
    if (!mount_point.has_value()) {
        return failed(mount_point);
    }
    if (!fs_type.has_value()) {
        return failed(fs_type);
    }
    if (!total.has_value()) {
        return failed(total);
    }
    if (!used.has_value()) {
        return failed(used);
    }
    return tui::MountRow{
        .mount_point = std::string(*mount_point),
        .fs_type = std::string(*fs_type),
        .total = core::Bytes(*total),
        .used = core::Bytes(*used),
    };
}

/// Rows of a JSON array, each converted by `convert`.
template <typename Row, typename Convert>
Field<std::vector<Row>> rows_of(const Json& json, std::string_view key, Convert convert) {
    const auto array = items_of(json, key);
    if (!array.has_value()) {
        return failed(array);
    }
    std::vector<Row> rows;
    rows.reserve((*array)->size());
    for (const Json& item : **array) {
        auto row = convert(item);
        if (!row.has_value()) {
            return failed(row);
        }
        rows.push_back(std::move(*row));
    }
    return rows;
}

/// The machine-wide readings: kernel, uptime, load, cores, memory, temperature and pressure.
Field<void> machine_fields(const Json& json, tui::Model& model) {
    const auto kernel = text_of(json, "kernel");
    if (!kernel.has_value()) {
        return failed(kernel);
    }
    model.kernel_release = std::string(*kernel);

    const auto uptime = nullable(json, "uptime_seconds");
    if (!uptime.has_value()) {
        return failed(uptime);
    }
    if (*uptime != nullptr) {
        const auto seconds = (*uptime)->as_u64();
        if (!seconds.has_value()) {
            return std::unexpected(std::string_view("uptime_seconds"));
        }
        model.uptime = std::chrono::seconds(static_cast<std::chrono::seconds::rep>(*seconds));
    }

    const auto load = nullable(json, "load");
    if (!load.has_value()) {
        return failed(load);
    }
    if (*load != nullptr) {
        const auto one = hundredths_of(**load, "one");
        const auto five = hundredths_of(**load, "five");
        const auto fifteen = hundredths_of(**load, "fifteen");
        if (!one.has_value()) {
            return failed(one);
        }
        if (!five.has_value()) {
            return failed(five);
        }
        if (!fifteen.has_value()) {
            return failed(fifteen);
        }
        model.load = core::LoadAvg(*one, *five, *fifteen);
    }

    const auto cores = items_of(json, "cores_permille");
    if (!cores.has_value()) {
        return failed(cores);
    }
    model.cores.clear();
    model.cores.reserve((*cores)->size());
    for (const Json& core : **cores) {
        const auto usage = core.as_u64();
        if (!usage.has_value()) {
            return std::unexpected(std::string_view("cores_permille"));
        }
        model.cores.emplace_back(*usage);
    }

    const auto memory = memory_of(json);
    const auto temperature = temperature_of(json);
    const auto pressures = member(json, "pressure");
    if (!memory.has_value()) {
        return failed(memory);
    }
    if (!temperature.has_value()) {
        return failed(temperature);
    }
    if (!pressures.has_value()) {
        return failed(pressures);
    }
    model.memory = *memory;
    model.temperature = *temperature;

    const auto cpu = pressure_of(**pressures, "cpu");
    const auto memory_pressure = pressure_of(**pressures, "memory");
    const auto io = pressure_of(**pressures, "io");
    if (!cpu.has_value()) {
        return failed(cpu);
    }
    if (!memory_pressure.has_value()) {
        return failed(memory_pressure);
    }
    if (!io.has_value()) {
        return failed(io);
    }
    model.pressure = tui::PressureView{.cpu = *cpu, .memory = *memory_pressure, .io = *io};
    return {};
}

/// The tables: processes, units, interfaces, disks and mounts.
Field<void> table_fields(const Json& json, tui::Model& model, std::size_t history_len) {
    auto processes = rows_of<tui::ProcessRow>(json, "processes", process_of);
    if (!processes.has_value()) {
        return failed(processes);
    }
    model.processes = std::move(*processes);

    auto services = services_of(json);
    if (!services.has_value()) {
        return failed(services);
    }
    model.services = std::move(*services);

    auto network = rows_of<tui::NetRow>(
        json, "network", [history_len](const Json& row) { return net_row_of(row, history_len); });
    if (!network.has_value()) {
        return failed(network);
    }
    model.network = std::move(*network);

    auto disks = rows_of<tui::DiskRow>(json, "disks", disk_row_of);
    if (!disks.has_value()) {
        return failed(disks);
    }
    model.disks = std::move(*disks);

    auto mounts = rows_of<tui::MountRow>(json, "mounts", mount_row_of);
    if (!mounts.has_value()) {
        return failed(mounts);
    }
    model.mounts = std::move(*mounts);

    // Recordings made before the Cgroups tab existed have no such table.
    if (json.get("cgroups") != nullptr) {
        auto cgroups = rows_of<tui::CgroupRow>(json, "cgroups", cgroup_row_of);
        if (!cgroups.has_value()) {
            return failed(cgroups);
        }
        model.cgroups = std::move(*cgroups);
    }
    return {};
}

/// Rebuilds a model from one snapshot line; histories are filled in by the caller.
Field<tui::Model> model_from_json(const Json& json, std::size_t history_len) {
    tui::Model model = tui::Model::empty(history_len);
    if (const auto machine = machine_fields(json, model); !machine.has_value()) {
        return failed(machine);
    }
    if (const auto tables = table_fields(json, model, history_len); !tables.has_value()) {
        return failed(tables);
    }
    return model;
}

/// Sparkline histories, rebuilt from the samples as they are loaded in order.
class Histories {
public:
    explicit Histories(std::size_t length)
        : length_(length)
        , cpu_(length) {}

    void apply(const Json& json, tui::Model& model) {
        const Json* total = json.get("cpu_permille");
        cpu_.push(total == nullptr ? 0 : total->as_u64().value_or(0));
        model.cpu_history = cpu_;

        for (tui::NetRow& row : model.network) {
            auto [found, inserted] = network_.try_emplace(
                row.name,
                core::History<std::uint64_t>(length_),
                core::History<std::uint64_t>(length_));
            found->second.first.push(row.received.has_value() ? row.received->get() : 0);
            found->second.second.push(row.sent.has_value() ? row.sent->get() : 0);
            row.received_history = found->second.first;
            row.sent_history = found->second.second;
        }
    }

private:
    std::size_t length_;
    core::History<std::uint64_t> cpu_;
    std::unordered_map<
        std::string,
        std::pair<core::History<std::uint64_t>, core::History<std::uint64_t>>>
        network_;
};

struct NumberedLine {
    std::size_t number;
    std::string_view text;
};

std::vector<NumberedLine> non_blank_lines(std::string_view text) {
    std::vector<NumberedLine> lines;
    std::size_t number = 0;
    core::Lines iterator(text);
    while (const auto line = iterator.next()) {
        ++number;
        if (!core::trim(*line).empty()) {
            lines.push_back({number, *line});
        }
    }
    return lines;
}

std::unexpected<RecordingError> io_failure(std::string path, const sources::IoFailure& failure) {
    return std::unexpected(RecordingError{recording_error::Io{std::move(path), failure.message()}});
}

} // namespace

std::string describe(const RecordingError& error) {
    struct Describer {
        std::string operator()(const recording_error::Io& io) const {
            return io.path + ": " + io.reason;
        }
        std::string operator()(const recording_error::Syntax& syntax) const {
            return "line " + std::to_string(syntax.line) + ": " + core::describe(syntax.error);
        }
        std::string operator()(const recording_error::Field& field) const {
            return "line " + std::to_string(field.line) + ": missing or invalid field `" +
                   field.field + "`";
        }
        std::string operator()(const recording_error::Empty& empty) const {
            return empty.path + ": no samples";
        }
        std::string operator()(const recording_error::Source& source) const {
            return sources::describe(source.error);
        }
    };
    return std::visit(Describer{}, error);
}

std::expected<void, RecordingError> record(
    const Settings& settings,
    const std::string& path,
    std::uint32_t samples,
    CommandLines commands) {
    auto file = PrivateFile::create_new(path);
    if (!file.has_value()) {
        return io_failure(path, file.error());
    }
    const auto source_failure = [](const sources::SourceError& error) {
        return std::unexpected(RecordingError{recording_error::Source{error}});
    };

    auto machine = LiveSampler::create(settings.history_len);
    if (!machine.has_value()) {
        return source_failure(machine.error());
    }
    if (const auto primed = machine->sample(); !primed.has_value()) {
        return source_failure(primed.error());
    }
    for (std::uint32_t taken = 0; taken < samples; ++taken) {
        std::this_thread::sleep_for(settings.interval);
        const auto model = machine->sample();
        if (!model.has_value()) {
            return source_failure(model.error());
        }
        const std::string line = model_json(*model, commands).render() + '\n';
        if (const auto written = file->write_all(line); !written.has_value()) {
            return io_failure(path, written.error());
        }
    }
    return {};
}

std::expected<std::string, ExportError> export_recording(
    const std::string& directory,
    const std::deque<tui::Recorded>& samples,
    std::chrono::system_clock::time_point now) {
    if (samples.empty()) {
        return std::unexpected(ExportError{directory, "nothing has been recorded yet"});
    }
    const auto since_epoch =
        std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch());
    const auto seconds =
        static_cast<std::uint64_t>(std::max<std::chrono::seconds::rep>(since_epoch.count(), 0));
    const std::string stamp = core::UtcDateTime::from_unix_seconds(seconds).file_stamp();

    std::string text;
    for (const tui::Recorded& sample : samples) {
        text += model_json(sample.model, CommandLines::Omit).render();
        text += '\n';
    }
    for (std::uint32_t attempt = 0; attempt < EXPORT_NAME_ATTEMPTS; ++attempt) {
        const std::string suffix = attempt == 0 ? std::string{} : std::format("-{}", attempt);
        std::string path =
            std::format("{}/borba-terminal-recording-{}{}.jsonl", directory, stamp, suffix);
        auto file = PrivateFile::create_new(path);
        if (!file.has_value()) {
            if (file.error().code == EEXIST) {
                continue;
            }
            return std::unexpected(ExportError{path, file.error().message()});
        }
        if (const auto written = file->write_all(text); !written.has_value()) {
            return std::unexpected(ExportError{path, written.error().message()});
        }
        return path;
    }
    return std::unexpected(ExportError{directory, "too many exports in one second"});
}

std::expected<std::vector<tui::Model>, RecordingError>
load_recording(const std::string& path, std::size_t history_len) {
    const auto text = sources::read_file(path);
    if (!text.has_value()) {
        return io_failure(path, text.error());
    }
    const std::vector<NumberedLine> lines = non_blank_lines(*text);

    std::vector<tui::Model> models;
    models.reserve(lines.size());
    Histories histories(history_len);
    for (std::size_t position = 0; position < lines.size(); ++position) {
        const NumberedLine& line = lines[position];
        const auto json = Json::parse(line.text);
        if (!json.has_value()) {
            const bool cut_off_last_line = position + 1 == lines.size() && !models.empty();
            if (cut_off_last_line) {
                break;
            }
            return std::unexpected(
                RecordingError{recording_error::Syntax{line.number, json.error()}});
        }
        auto model = model_from_json(*json, history_len);
        if (!model.has_value()) {
            return std::unexpected(
                RecordingError{recording_error::Field{line.number, std::string(model.error())}});
        }
        histories.apply(*json, *model);
        models.push_back(std::move(*model));
    }
    if (models.empty()) {
        return std::unexpected(RecordingError{recording_error::Empty{path}});
    }
    return models;
}

} // namespace borba::app
