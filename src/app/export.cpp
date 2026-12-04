#include "borba/app/export.hpp"

#include <cerrno>
#include <format>
#include <functional>
#include <unordered_map>
#include <utility>

#include "borba/app/private_file.hpp"
#include "borba/app/snapshot.hpp"

namespace borba::app {

namespace {

constexpr std::uint32_t NAME_ATTEMPTS = 10;
constexpr std::string_view FILE_PREFIX = "borba-terminal";
constexpr std::string_view TOO_MANY_EXPORTS = "too many exports in one second";

using core::Json;

template <typename Value, typename Convert>
Json part(const tui::Shown<Value>& shown, Convert convert) {
    if (!shown.has_value()) {
        return Json::object({{"error", Json::text(shown.error())}});
    }
    return convert(*shown);
}

template <typename Items, typename Convert> Json array_of(const Items& items, Convert convert) {
    Json::Array converted;
    converted.reserve(items.size());
    for (const auto& item : items) {
        converted.push_back(convert(item));
    }
    return Json::array(std::move(converted));
}

Json text_array(const std::vector<std::string>& texts) {
    return array_of(texts, [](const std::string& text) { return Json::text(text); });
}

Json upgrades_json(const std::vector<core::Upgrade>& upgrades) {
    return array_of(upgrades, [](const core::Upgrade& upgrade) {
        return Json::object({
            {"name", Json::text(upgrade.name())},
            {"from", Json::text(upgrade.from())},
            {"to", Json::text(upgrade.to())},
        });
    });
}

Json aur_json(const std::vector<tui::AurView>& aur) {
    return array_of(aur, [](const tui::AurView& found) {
        return Json::object({
            {"helper", Json::text(found.helper)},
            {"upgrades", part(found.upgrades, upgrades_json)},
        });
    });
}

Json kernel_json(const tui::KernelView& kernel) {
    return Json::object({
        {"running", Json::text(kernel.running)},
        {"reboot_recommended", Json::boolean(kernel.reboot_recommended)},
    });
}

Json stale_json(const std::vector<tui::StaleView>& stale) {
    return array_of(stale, [](const tui::StaleView& process) {
        return Json::object({
            {"pid", Json::unsigned_number(process.pid.get())},
            {"comm", Json::text(process.comm)},
            {"library", Json::text(process.library)},
        });
    });
}

std::string_view repo_source_name(tui::RepoSource source) noexcept {
    switch (source) {
    case tui::RepoSource::Checkupdates:
        return "checkupdates";
    case tui::RepoSource::LocalDatabase:
        return "local database";
    }
    std::unreachable();
}

Json pacman_json(const tui::PacmanView& view) {
    return Json::object({
        {"upgrades", part(view.upgrades, upgrades_json)},
        {"snapshot_tool",
         view.snapshot_tool.has_value() ? Json::text(*view.snapshot_tool) : Json::null()},
        {"upgrades_source", Json::text(repo_source_name(view.repo_source))},
        {"aur", aur_json(view.aur)},
        {"orphans", part(view.orphans, text_array)},
        {"kernel", part(view.kernel, kernel_json)},
        {"pending_config", part(view.pending_config, text_array)},
        {"cache_bytes",
         part(view.cache, [](core::Bytes size) { return Json::unsigned_number(size.get()); })},
        {"stale_libraries", stale_json(view.stale)},
        {"stale_unreadable_processes", Json::unsigned_number(view.stale_unreadable)},
    });
}

Json containers_json(const tui::ContainersView& view) {
    return Json::object({
        {"containers",
         array_of(
             view.containers,
             [](const tui::ContainerView& container) {
                 return Json::object({
                     {"runtime", Json::text(container.runtime)},
                     {"id", Json::text(container.id)},
                     {"name", Json::text(container.name)},
                     {"image", Json::text(container.image)},
                     {"status", Json::text(container.status)},
                     {"running", Json::boolean(container.running)},
                     {"usage", Json::text(container.usage)},
                 });
             })},
        {"problems", text_array(view.problems)},
        {"unlisted_scopes", text_array(view.unlisted)},
    });
}

std::string_view tone_name(tui::ReportTone tone) noexcept {
    switch (tone) {
    case tui::ReportTone::Heading:
        return "heading";
    case tui::ReportTone::Normal:
        return "normal";
    case tui::ReportTone::Dim:
        return "dim";
    case tui::ReportTone::Good:
        return "good";
    case tui::ReportTone::Bad:
        return "bad";
    }
    std::unreachable();
}

Json report_json(const tui::Report& report) {
    return array_of(report.lines, [](const tui::ReportLine& line) {
        return Json::object({
            {"tone", Json::text(tone_name(line.tone))},
            {"text", Json::text(line.text)},
        });
    });
}

Json processes_json(const std::vector<core::Pid>& pids, const tui::Model& model) {
    std::unordered_map<core::Pid, const tui::ProcessRow*> rows;
    rows.reserve(model.processes.size());
    for (const tui::ProcessRow& process : model.processes) {
        rows.emplace(process.pid, &process);
    }
    Json::Array shown;
    shown.reserve(pids.size());
    for (const core::Pid pid : pids) {
        if (const auto found = rows.find(pid); found != rows.end()) {
            shown.push_back(process_json(*found->second, CommandLines::Omit));
        }
    }
    return Json::array(std::move(shown));
}

Json services_json_of(const std::vector<std::string>& names, const tui::Model& model) {
    if (!model.services.has_value()) {
        return Json::array({});
    }
    std::unordered_map<std::string_view, const core::UnitRow*> units;
    units.reserve(model.services->units().size());
    for (const core::UnitRow& unit : model.services->units()) {
        units.emplace(unit.name(), &unit);
    }
    Json::Array shown;
    shown.reserve(names.size());
    for (const std::string& name : names) {
        if (const auto found = units.find(name); found != units.end()) {
            shown.push_back(unit_json(*found->second));
        }
    }
    return Json::array(std::move(shown));
}

Json content_json(const tui::ExportContent& content, const tui::Model& model) {
    namespace shown = tui::export_content;
    struct Visitor {
        std::reference_wrapper<const tui::Model> model;

        Json operator()(const shown::Processes& processes) const {
            return processes_json(processes.pids, model.get());
        }
        Json operator()(const shown::Services& services) const {
            return services_json_of(services.units, model.get());
        }
        Json operator()(const shown::Pacman& pacman) const {
            return pacman_json(pacman.view);
        }
        Json operator()(const shown::Io& /*io*/) const {
            return Json::object({
                {"network", network_json(model.get())},
                {"disks", disks_json(model.get())},
                {"mounts", mounts_json(model.get())},
            });
        }
        Json operator()(const shown::Cgroups& cgroups) const {
            return Json::object({{"cgroups", cgroups_json(cgroups.rows)}});
        }
        Json operator()(const shown::Containers& containers) const {
            return containers_json(containers.view);
        }
        Json operator()(const shown::ReportContent& report) const {
            return report_json(report.report);
        }
    };
    return std::visit(Visitor{model}, content);
}

Json order_json(const std::optional<tui::ExportOrder>& order) {
    if (!order.has_value()) {
        return Json::null();
    }
    return Json::object({
        {"column", Json::text(tui::sort_label(order->column))},
        {"descending", Json::boolean(order->descending)},
        {"tree", Json::boolean(order->tree)},
    });
}

/// `<directory>/borba-terminal-<tab>-<stamp>.json`, with `-<attempt>` added after the first try.
std::string export_path(
    const std::string& directory,
    const tui::ExportRequest& request,
    const core::UtcDateTime& moment,
    std::uint32_t attempt) {
    const std::string suffix = attempt == 0 ? std::string{} : std::format("-{}", attempt);
    return std::format(
        "{}/{}-{}-{}{}.json",
        directory,
        FILE_PREFIX,
        tui::tab_slug(request.tab),
        moment.file_stamp(),
        suffix);
}

} // namespace

std::string describe(const ExportError& error) {
    return std::format("{}: {}", error.path, error.reason);
}

Json export_json(
    const tui::ExportRequest& request, const tui::Model& model, const core::UtcDateTime& moment) {
    return Json::object({
        {"tab", Json::text(tui::tab_slug(request.tab))},
        {"exported_at", Json::text(moment.to_string())},
        {"filter", Json::text(request.filter)},
        {"order", order_json(request.order)},
        {"data", content_json(request.content, model)},
    });
}

std::expected<std::string, ExportError> write_export(
    const std::string& directory,
    const tui::ExportRequest& request,
    const tui::Model& model,
    std::chrono::system_clock::time_point now) {
    const auto since_epoch =
        std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch());
    const auto seconds =
        static_cast<std::uint64_t>(std::max<std::chrono::seconds::rep>(since_epoch.count(), 0));
    const core::UtcDateTime moment = core::UtcDateTime::from_unix_seconds(seconds);
    const std::string text = export_json(request, model, moment).render() + '\n';

    for (std::uint32_t attempt = 0; attempt < NAME_ATTEMPTS; ++attempt) {
        std::string path = export_path(directory, request, moment, attempt);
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
    return std::unexpected(ExportError{directory, std::string(TOO_MANY_EXPORTS)});
}

} // namespace borba::app
