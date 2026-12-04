#include "borba/app/snapshot.hpp"

#include <thread>

#include "borba/core/text.hpp"
#include "borba/sources/files.hpp"
#include "borba/sources/units.hpp"

namespace borba::app {

namespace {

constexpr std::string_view OSRELEASE = "/proc/sys/kernel/osrelease";
constexpr char PATH_SEPARATOR = '/';

using core::Json;

template <typename Value, typename Convert>
Json optional_json(const std::optional<Value>& value, Convert convert) {
    if (!value.has_value()) {
        return Json::null();
    }
    return convert(*value);
}

Json rate_json(const std::optional<core::BytesPerSecond>& rate) {
    return optional_json(
        rate, [](core::BytesPerSecond value) { return Json::unsigned_number(value.get()); });
}

Json uptime_json(const tui::Model& model) {
    return optional_json(model.uptime, [](std::chrono::seconds uptime) {
        return Json::unsigned_number(static_cast<std::uint64_t>(uptime.count()));
    });
}

Json load_json(const tui::Model& model) {
    return optional_json(model.load, [](const core::LoadAvg& load) {
        return Json::object({
            {"one", Json::hundredths(load.one().get())},
            {"five", Json::hundredths(load.five().get())},
            {"fifteen", Json::hundredths(load.fifteen().get())},
        });
    });
}

Json cores_json(const tui::Model& model) {
    Json::Array items;
    items.reserve(model.cores.size());
    for (const core::Permille usage : model.cores) {
        items.push_back(Json::unsigned_number(usage.get()));
    }
    return Json::array(std::move(items));
}

Json memory_json(const tui::Model& model) {
    return optional_json(model.memory, [](const core::MemInfo& memory) {
        return Json::object({
            {"total_bytes", Json::unsigned_number(memory.total().get())},
            {"used_bytes", Json::unsigned_number(memory.used().get())},
            {"available_bytes", Json::unsigned_number(memory.available().get())},
            {"swap_total_bytes", Json::unsigned_number(memory.swap_total().get())},
            {"swap_used_bytes", Json::unsigned_number(memory.swap_used().get())},
        });
    });
}

Json temperature_json(const tui::Model& model) {
    return optional_json(model.temperature, [](core::MilliCelsius degrees) {
        return Json::signed_number(degrees.rounded_degrees());
    });
}

Json pressure_line_json(const core::PressureLine& line) {
    return Json::object({
        {"avg10", Json::hundredths(line.avg10().get())},
        {"avg60", Json::hundredths(line.avg60().get())},
        {"avg300", Json::hundredths(line.avg300().get())},
    });
}

Json resource_pressure_json(const std::optional<core::Pressure>& pressure) {
    return optional_json(pressure, [](const core::Pressure& value) {
        return Json::object({
            {"some", pressure_line_json(value.some())},
            {"full", optional_json(value.full(), pressure_line_json)},
        });
    });
}

Json pressure_json(const tui::Model& model) {
    return Json::object({
        {"cpu", resource_pressure_json(model.pressure.cpu)},
        {"memory", resource_pressure_json(model.pressure.memory)},
        {"io", resource_pressure_json(model.pressure.io)},
    });
}

Json services_json(const tui::Model& model) {
    if (!model.services.has_value()) {
        return Json::null();
    }
    Json::Array items;
    items.reserve(model.services->units().size());
    for (const core::UnitRow& unit : model.services->units()) {
        items.push_back(unit_json(unit));
    }
    return Json::array(std::move(items));
}

} // namespace

std::string process_name(std::string_view command) {
    const std::string_view program = core::Tokens(command).next().value_or(command);
    const std::size_t slash = program.rfind(PATH_SEPARATOR);
    return std::string(slash == std::string_view::npos ? program : program.substr(slash + 1));
}

LiveSampler::LiveSampler(sources::SystemCollector collector, ModelBuilder builder)
    : collector_(std::move(collector))
    , builder_(std::move(builder)) {}

sources::Reading<LiveSampler> LiveSampler::create(std::size_t history_len) {
    auto collector = sources::SystemCollector::system();
    if (!collector.has_value()) {
        return std::unexpected(collector.error());
    }
    const auto page_size = sources::SystemCollector::page_size();
    if (!page_size.has_value()) {
        return std::unexpected(page_size.error());
    }
    const auto text = sources::read_text(OSRELEASE);
    ModelBuilder builder(
        history_len, *page_size, text.has_value() ? std::string(core::trim(*text)) : std::string{});

    const auto units = sources::list_units();
    if (units.has_value()) {
        builder.set_services(*units);
    } else {
        builder.set_services(std::unexpected(sources::describe(units.error())));
    }
    return LiveSampler(std::move(*collector), std::move(builder));
}

sources::Reading<tui::Model> LiveSampler::sample() {
    const auto snapshot = collector_.collect();
    if (!snapshot.has_value()) {
        return std::unexpected(snapshot.error());
    }
    return builder_.build(*snapshot);
}

void LiveSampler::set_services(tui::Shown<core::UnitList> services) {
    builder_.set_services(std::move(services));
}

sources::Reading<Json> capture(const Settings& settings, CommandLines commands) {
    auto sampler = LiveSampler::create(settings.history_len);
    if (!sampler.has_value()) {
        return std::unexpected(sampler.error());
    }
    if (const auto first = sampler->sample(); !first.has_value()) {
        return std::unexpected(first.error());
    }
    std::this_thread::sleep_for(settings.interval);
    const auto model = sampler->sample();
    if (!model.has_value()) {
        return std::unexpected(model.error());
    }
    return model_json(*model, commands);
}

Json model_json(const tui::Model& model, CommandLines commands) {
    Json::Array processes;
    processes.reserve(model.processes.size());
    for (const tui::ProcessRow& process : model.processes) {
        processes.push_back(process_json(process, commands));
    }
    return Json::object({
        {"kernel", Json::text(model.kernel_release)},
        {"cpu_permille", Json::unsigned_number(model.cpu_history.latest().value_or(0))},
        {"uptime_seconds", uptime_json(model)},
        {"load", load_json(model)},
        {"cores_permille", cores_json(model)},
        {"memory", memory_json(model)},
        {"temperature_celsius", temperature_json(model)},
        {"pressure", pressure_json(model)},
        {"processes", Json::array(std::move(processes))},
        {"services", services_json(model)},
        {"network", network_json(model)},
        {"disks", disks_json(model)},
        {"mounts", mounts_json(model)},
        {"cgroups", cgroups_json(model.cgroups)},
    });
}

Json process_json(const tui::ProcessRow& process, CommandLines commands) {
    Json::Members fields = {
        {"pid", Json::unsigned_number(process.pid.get())},
        {"start_time", Json::unsigned_number(process.start_time.get())},
        {"parent", Json::unsigned_number(process.parent.get())},
        {"user", Json::text(process.user)},
        {"state", Json::text(std::string(1, core::process_state_code(process.state)))},
        {"cpu_permille", Json::unsigned_number(process.cpu.get())},
        {"memory_bytes", Json::unsigned_number(process.memory.get())},
        {"nice", Json::signed_number(process.nice.get())},
        {"threads", Json::unsigned_number(process.threads.get())},
        {"unit", Json::text(process.unit)},
        {"package", Json::text(process.package)},
        {"app", Json::text(process.app)},
        {"name", Json::text(process_name(process.command))},
    };
    switch (commands) {
    case CommandLines::Omit:
        break;
    case CommandLines::Include:
        fields.emplace_back("command", Json::text(process.command));
        break;
    }
    return Json::object_from(std::move(fields));
}

Json unit_json(const core::UnitRow& unit) {
    return Json::object({
        {"name", Json::text(unit.name())},
        {"active", Json::text(core::active_state_name(unit.active()))},
        {"sub", Json::text(unit.sub())},
        {"description", Json::text(unit.description())},
    });
}

Json network_json(const tui::Model& model) {
    Json::Array items;
    items.reserve(model.network.size());
    for (const tui::NetRow& interface : model.network) {
        items.push_back(
            Json::object({
                {"name", Json::text(interface.name)},
                {"received_bytes_per_second", rate_json(interface.received)},
                {"sent_bytes_per_second", rate_json(interface.sent)},
            }));
    }
    return Json::array(std::move(items));
}

Json disks_json(const tui::Model& model) {
    Json::Array items;
    items.reserve(model.disks.size());
    for (const tui::DiskRow& disk : model.disks) {
        items.push_back(
            Json::object({
                {"name", Json::text(disk.name)},
                {"read_bytes_per_second", rate_json(disk.read)},
                {"written_bytes_per_second", rate_json(disk.written)},
            }));
    }
    return Json::array(std::move(items));
}

Json cgroups_json(const std::vector<tui::CgroupRow>& rows) {
    Json::Array items;
    items.reserve(rows.size());
    for (const tui::CgroupRow& row : rows) {
        items.push_back(
            Json::object({
                {"kind", Json::text(core::cgroup_kind_name(row.kind))},
                {"name", Json::text(row.name)},
                {"depth", Json::unsigned_number(row.depth)},
                {"cpu_permille",
                 optional_json(
                     row.cpu,
                     [](core::Permille usage) { return Json::unsigned_number(usage.get()); })},
                {"memory_bytes",
                 optional_json(
                     row.memory,
                     [](core::Bytes amount) { return Json::unsigned_number(amount.get()); })},
                {"read_bytes_per_second", rate_json(row.read)},
                {"written_bytes_per_second", rate_json(row.written)},
                {"processes",
                 optional_json(
                     row.processes,
                     [](std::uint64_t count) { return Json::unsigned_number(count); })},
            }));
    }
    return Json::array(std::move(items));
}

Json mounts_json(const tui::Model& model) {
    Json::Array items;
    items.reserve(model.mounts.size());
    for (const tui::MountRow& mount : model.mounts) {
        items.push_back(
            Json::object({
                {"mount_point", Json::text(mount.mount_point)},
                {"fs_type", Json::text(mount.fs_type)},
                {"total_bytes", Json::unsigned_number(mount.total.get())},
                {"used_bytes", Json::unsigned_number(mount.used.get())},
            }));
    }
    return Json::array(std::move(items));
}

} // namespace borba::app
