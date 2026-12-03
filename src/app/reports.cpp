#include "borba/app/reports.hpp"

#include <algorithm>
#include <format>
#include <functional>
#include <map>
#include <utility>

#include "borba/core/clock.hpp"
#include "borba/core/containers.hpp"
#include "borba/core/gpu.hpp"
#include "borba/core/text.hpp"

namespace borba::app {

namespace {

constexpr std::size_t ADDRESS_WIDTH = 28;
constexpr std::size_t STATE_WIDTH = 12;
constexpr std::size_t PROTOCOL_WIDTH = 6;
constexpr std::size_t FIELD_LABEL_WIDTH = 12;
constexpr std::size_t FD_NUMBER_WIDTH = 4;
constexpr std::size_t LIMIT_NAME_WIDTH = 20;
constexpr std::size_t DURATION_WIDTH = 10;
constexpr std::size_t DISK_PATH_WIDTH = 24;
constexpr std::size_t MAX_STARTUP_ROWS = 40;
constexpr std::size_t MAX_FILE_ROWS = 60;
constexpr std::chrono::milliseconds SLOW_UNIT{5'000};
constexpr std::chrono::milliseconds NOTICEABLE_UNIT{1'000};
constexpr std::int64_t MILLIS_PER_SECOND = 1'000;
constexpr std::int64_t SECONDS_PER_MINUTE = 60;
constexpr std::int64_t MILLIS_PER_TENTH = 100;
constexpr std::size_t LATEST_NEWS_WITHOUT_HISTORY = 5;
constexpr std::size_t MAX_DIFF_LINES_PER_FILE = 120;
constexpr std::size_t SHORT_ID_LENGTH = 12;
constexpr std::size_t EXTRA_LINES = 4; // two header lines and up to two notes
constexpr unsigned char CONTINUATION_MASK = 0xC0;
constexpr unsigned char CONTINUATION_BITS = 0x80;
constexpr std::string_view NO_OWNER = "—";
constexpr std::string_view NOT_AVAILABLE = "n/a";
constexpr std::array<std::string_view, 3> LIMIT_NAMES = {
    "Max open files", "Max processes", "Max locked memory"};

using tui::Report;
using tui::ReportLine;
using tui::ReportTone;

ReportLine line(std::string text, ReportTone tone) {
    return ReportLine{std::move(text), tone};
}

void append(std::vector<ReportLine>& target, std::vector<ReportLine> more) {
    target.insert(
        target.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
}

/// A duration the way systemd prints it: `889ms`, `5.2s`, `1min 3.2s`.
std::string format_duration(std::chrono::nanoseconds duration) {
    const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();
    if (millis < MILLIS_PER_SECOND) {
        return std::format("{}ms", millis);
    }
    const std::int64_t seconds = millis / MILLIS_PER_SECOND;
    const std::int64_t tenth = (millis % MILLIS_PER_SECOND) / MILLIS_PER_TENTH;
    const std::int64_t minutes = seconds / SECONDS_PER_MINUTE;
    const std::int64_t rest = seconds % SECONDS_PER_MINUTE;
    if (minutes == 0) {
        return std::format("{}.{}s", rest, tenth);
    }
    return std::format("{}min {}.{}s", minutes, rest, tenth);
}

// ---------------------------------------------------------------- connections

ReportTone state_tone(core::SocketState state) noexcept {
    switch (state) {
    case core::SocketState::Listen:
        return ReportTone::Good;
    case core::SocketState::Established:
    case core::SocketState::SynSent:
    case core::SocketState::SynReceived:
    case core::SocketState::NewSynReceived:
        return ReportTone::Normal;
    case core::SocketState::TimeWait:
    case core::SocketState::Close:
    case core::SocketState::CloseWait:
    case core::SocketState::FinWait1:
    case core::SocketState::FinWait2:
    case core::SocketState::LastAck:
    case core::SocketState::Closing:
        return ReportTone::Dim;
    }
    std::unreachable();
}

/// Listeners first, then by local port.
std::vector<const sources::Connection*>
sorted_connections(const sources::ConnectionReport& report) {
    std::vector<const sources::Connection*> connections;
    connections.reserve(report.connections().size());
    for (const sources::Connection& connection : report.connections()) {
        connections.push_back(&connection);
    }
    const auto key = [](const sources::Connection* connection) {
        const core::SocketEntry& entry = connection->entry();
        return std::tuple(
            entry.state() != core::SocketState::Listen,
            entry.local().port,
            core::socket_protocol_label(entry.protocol()));
    };
    std::ranges::stable_sort(connections, [&key](const auto* left, const auto* right) {
        return key(left) < key(right);
    });
    return connections;
}

std::string owner_text(const sources::Connection& connection) {
    if (connection.owners().empty()) {
        return std::string(NO_OWNER);
    }
    const sources::SocketOwner& first = connection.owners().front();
    const std::size_t extra = connection.owners().size() - 1;
    if (extra == 0) {
        return std::format("{} {}", first.pid().get(), first.comm());
    }
    return std::format("{} {} +{}", first.pid().get(), first.comm(), extra);
}

ReportLine connection_row(const sources::Connection& connection) {
    const core::SocketEntry& entry = connection.entry();
    return line(
        std::format(
            "{} {} {} {} {}",
            core::pad_right(core::socket_protocol_label(entry.protocol()), PROTOCOL_WIDTH),
            core::pad_right(core::socket_state_name(entry.state()), STATE_WIDTH),
            core::pad_right(core::format_socket_address(entry.local()), ADDRESS_WIDTH),
            core::pad_right(core::format_socket_address(entry.remote()), ADDRESS_WIDTH),
            owner_text(connection)),
        state_tone(entry.state()));
}

std::vector<ReportLine> connection_notes(const sources::ConnectionReport& report) {
    std::vector<ReportLine> notes;
    if (report.unreadable_processes() > 0) {
        notes.push_back(line(
            std::format(
                "{} processes cannot be inspected by this user: their sockets show no owner",
                report.unreadable_processes()),
            ReportTone::Dim));
    }
    if (report.missing_tables() > 0) {
        notes.push_back(line(
            std::format("{} socket tables could not be read", report.missing_tables()),
            ReportTone::Dim));
    }
    return notes;
}

// --------------------------------------------------------------------- detail

void push_field(
    std::string& text, std::string_view label, const sources::Reading<std::string>& value) {
    const std::string shown =
        value.has_value() ? *value
                          : std::format("unavailable ({})", sources::describe(value.error()));
    text += std::format("{} {}\n", core::pad_right(label, FIELD_LABEL_WIDTH), shown);
}

std::string size_or_na(const std::optional<core::Bytes>& bytes) {
    return bytes.has_value() ? core::format_bytes(*bytes) : std::string(NOT_AVAILABLE);
}

void push_memory(std::string& text, const sources::ProcessDetail& detail) {
    text += std::format(
        "{} resident {} · peak {} · swapped {}\n",
        core::pad_right("Memory", FIELD_LABEL_WIDTH),
        size_or_na(detail.resident),
        size_or_na(detail.peak_resident),
        size_or_na(detail.swapped));
}

struct DescriptorCounts {
    std::size_t files = 0;
    std::size_t sockets = 0;
    std::size_t pipes = 0;
    std::size_t other = 0;
};

DescriptorCounts count_descriptors(const std::vector<sources::OpenDescriptor>& descriptors) {
    struct Counter {
        std::reference_wrapper<DescriptorCounts> counts;

        void operator()(const core::fd_kind::Path& /*path*/) const {
            ++counts.get().files;
        }
        void operator()(const core::fd_kind::Socket& /*socket*/) const {
            ++counts.get().sockets;
        }
        void operator()(const core::fd_kind::Pipe& /*pipe*/) const {
            ++counts.get().pipes;
        }
        void operator()(const core::fd_kind::Anonymous& /*anonymous*/) const {
            ++counts.get().other;
        }
        void operator()(const core::fd_kind::Other& /*other*/) const {
            ++counts.get().other;
        }
    };
    DescriptorCounts counts;
    for (const sources::OpenDescriptor& descriptor : descriptors) {
        std::visit(Counter{counts}, descriptor.kind());
    }
    return counts;
}

void push_descriptors(std::string& text, const sources::ProcessDetail& detail) {
    if (!detail.descriptors.has_value()) {
        text += std::format(
            "{} unavailable ({})\n",
            core::pad_right("Descriptors", FIELD_LABEL_WIDTH),
            sources::describe(detail.descriptors.error()));
        return;
    }
    const std::vector<sources::OpenDescriptor>& descriptors = *detail.descriptors;
    const DescriptorCounts counts = count_descriptors(descriptors);
    text += std::format(
        "{} {} open: {} files · {} sockets · {} pipes · {} other\n",
        core::pad_right("Descriptors", FIELD_LABEL_WIDTH),
        descriptors.size(),
        counts.files,
        counts.sockets,
        counts.pipes,
        counts.other);

    text += "\nOpen files\n";
    std::size_t shown = 0;
    for (const sources::OpenDescriptor& descriptor : descriptors) {
        const auto* path = std::get_if<core::fd_kind::Path>(&descriptor.kind());
        if (path == nullptr) {
            continue;
        }
        if (shown == MAX_FILE_ROWS) {
            break;
        }
        text += std::format(
            "  {}  {}\n",
            core::pad_left(std::to_string(descriptor.fd()), FD_NUMBER_WIDTH),
            path->path);
        ++shown;
    }
    if (shown < counts.files) {
        text += std::format("  … {} more\n", counts.files - shown);
    }
}

void push_sockets(std::string& text, const sources::ProcessDetail& detail) {
    if (detail.sockets.empty()) {
        return;
    }
    text += "\nSockets\n";
    for (const core::SocketEntry& entry : detail.sockets) {
        text += std::format(
            "  {} {} {} → {}\n",
            core::pad_right(core::socket_protocol_label(entry.protocol()), PROTOCOL_WIDTH),
            core::pad_right(core::socket_state_name(entry.state()), STATE_WIDTH),
            core::format_socket_address(entry.local()),
            core::format_socket_address(entry.remote()));
    }
}

void push_limits(std::string& text, const sources::ProcessDetail& detail) {
    if (!detail.limits.has_value()) {
        return;
    }
    text += "\nLimits (soft / hard)\n";
    for (const std::string_view name : LIMIT_NAMES) {
        const auto found = std::ranges::find_if(
            *detail.limits, [name](const core::Limit& limit) { return limit.name == name; });
        if (found != detail.limits->end()) {
            text += std::format(
                "  {} {} / {} {}\n",
                core::pad_right(found->name, LIMIT_NAME_WIDTH),
                found->soft,
                found->hard,
                found->unit);
        }
    }
}

// ----------------------------------------------------------------------- boot

ReportTone startup_tone(std::chrono::nanoseconds duration) noexcept {
    if (duration >= SLOW_UNIT) {
        return ReportTone::Bad;
    }
    if (duration >= NOTICEABLE_UNIT) {
        return ReportTone::Normal;
    }
    return ReportTone::Dim;
}

std::vector<ReportLine> slowest_unit_lines(const core::StartupBlame& blame) {
    std::vector<ReportLine> lines;
    const std::size_t shown = std::min(blame.units().size(), MAX_STARTUP_ROWS);
    lines.reserve(shown + 1);
    for (std::size_t index = 0; index < shown; ++index) {
        const core::UnitStartup& startup = blame.units()[index];
        lines.push_back(line(
            std::format(
                "  {}  {}",
                core::pad_left(format_duration(startup.duration()), DURATION_WIDTH),
                startup.unit()),
            startup_tone(startup.duration())));
    }
    if (blame.units().size() > MAX_STARTUP_ROWS) {
        lines.push_back(line(
            std::format("  … {} more units", blame.units().size() - MAX_STARTUP_ROWS),
            ReportTone::Dim));
    }
    return lines;
}

// ----------------------------------------------------------------------- logs

void journal_lines(
    std::string_view title,
    const CommandText& text,
    ReportTone tone,
    std::vector<ReportLine>& lines) {
    lines.push_back(line(std::string(title), ReportTone::Heading));
    if (!text.has_value()) {
        lines.push_back(line(std::format("  journalctl: {}", text.error()), ReportTone::Bad));
        return;
    }
    if (core::trim(*text).empty()) {
        lines.push_back(line("  none", ReportTone::Good));
        return;
    }
    core::Lines entries(*text);
    while (const auto entry = entries.next()) {
        const ReportTone shown = entry->starts_with("-- ") ? ReportTone::Dim : tone;
        lines.push_back(line(std::format("  {}", *entry), shown));
    }
}

// ------------------------------------------------------------------------ gpu

std::string vendor_name(const core::GpuVendor& vendor) {
    switch (vendor.kind) {
    case core::GpuVendor::Kind::Nvidia:
        return "NVIDIA";
    case core::GpuVendor::Kind::Amd:
        return "AMD";
    case core::GpuVendor::Kind::Intel:
        return "Intel";
    case core::GpuVendor::Kind::Other:
        return std::format("PCI vendor {:#06x}", vendor.pci_id);
    }
    std::unreachable();
}

std::string video_memory_text(const core::GpuCard& card) {
    if (card.memory_used.has_value() && card.memory_total.has_value()) {
        return std::format(
            "{} / {} ({}%)",
            core::format_bytes(*card.memory_used),
            core::format_bytes(*card.memory_total),
            core::format_permille(
                core::Permille(card.memory_used->permille_of(*card.memory_total))));
    }
    if (card.memory_used.has_value()) {
        return core::format_bytes(*card.memory_used);
    }
    if (card.memory_total.has_value()) {
        return std::format("{} installed", core::format_bytes(*card.memory_total));
    }
    return std::string(NOT_AVAILABLE);
}

void gpu_card_lines(const core::GpuCard& card, std::vector<ReportLine>& lines) {
    lines.push_back(line(
        std::format(
            "{} · {} · {}",
            vendor_name(card.vendor),
            card.name,
            card.driver.has_value() ? std::string_view(*card.driver)
                                    : std::string_view("no driver")),
        ReportTone::Heading));
    const std::string busy = card.utilization_percent.has_value()
                                 ? std::format("{}%", *card.utilization_percent)
                                 : std::string(NOT_AVAILABLE);
    lines.push_back(line(std::format("  busy         {}", busy), ReportTone::Normal));
    lines.push_back(
        line(std::format("  video memory {}", video_memory_text(card)), ReportTone::Normal));
    const std::string temperature = card.temperature.has_value()
                                        ? std::format("{}°C", card.temperature->rounded_degrees())
                                        : std::string(NOT_AVAILABLE);
    lines.push_back(line(std::format("  temperature  {}", temperature), ReportTone::Normal));
}

// --------------------------------------------------------------------- doctor

std::string when(std::uint64_t seconds) {
    return core::UtcDateTime::from_unix_seconds(seconds).to_string();
}

std::string count_or_reason(const tui::Shown<std::vector<core::Upgrade>>& upgrades) {
    return upgrades.has_value() ? std::to_string(upgrades->size())
                                : std::format("unknown ({})", upgrades.error());
}

void news_lines(const DoctorFacts& facts, std::vector<std::string>& lines) {
    const std::optional<std::uint64_t> since =
        facts.last_upgrade.has_value() ? *facts.last_upgrade : std::nullopt;
    if (since.has_value()) {
        lines.push_back(std::format("News since your last full upgrade ({}):", when(*since)));
    } else {
        lines.emplace_back("News (the last full upgrade was not found in pacman.log):");
    }
    if (!facts.last_upgrade.has_value()) {
        lines.push_back(std::format("  could not read pacman.log: {}", facts.last_upgrade.error()));
    }
    if (!facts.news.has_value()) {
        lines.push_back(std::format("  could not fetch the news: {}", facts.news.error()));
        return;
    }
    std::vector<const core::NewsItem*> recent = facts.news->published_after(since);
    if (!since.has_value() && recent.size() > LATEST_NEWS_WITHOUT_HISTORY) {
        recent.resize(LATEST_NEWS_WITHOUT_HISTORY);
    }
    if (recent.empty()) {
        lines.emplace_back("  nothing new: no announcement since then");
    }
    for (const core::NewsItem* item : recent) {
        const std::string_view mark = item->needs_manual_intervention() ? "!" : "·";
        lines.push_back(std::format("  {} {}", mark, item->title()));
        lines.push_back(std::format("    {}", item->link()));
    }
}

void disk_lines(
    const std::vector<std::expected<sources::Headroom, std::string>>& disks,
    std::vector<std::string>& lines) {
    lines.emplace_back("Disk space:");
    for (const auto& disk : disks) {
        if (!disk.has_value()) {
            lines.push_back(std::format("  cannot measure: {}", disk.error()));
            continue;
        }
        const std::string_view verdict = core::is_low_on_space(disk->free(), disk->total())
                                             ? "LOW: free some space before updating"
                                             : "ok";
        lines.push_back(
            std::format(
                "  {} {} free of {}  {}",
                core::pad_right(disk->path(), DISK_PATH_WIDTH),
                core::format_bytes(disk->free()),
                core::format_bytes(disk->total()),
                verdict));
    }
}

void before_lines(const DoctorFacts& facts, std::vector<std::string>& lines) {
    const tui::PacmanView& pacman = facts.request.pacman;
    lines.emplace_back("BEFORE YOU UPDATE");
    news_lines(facts, lines);
    disk_lines(facts.disks, lines);
    if (pacman.snapshot_tool.has_value()) {
        lines.push_back(
            std::format(
                "Snapshot: {} found. `s` takes one now; `u` offers \"snapshot first\".",
                *pacman.snapshot_tool));
    } else {
        lines.emplace_back(
            "Snapshot: no tool found. Install snapper or timeshift to take one before updating.");
    }
    const std::string_view source = pacman.repo_source == tui::RepoSource::Checkupdates
                                        ? "fresh, via checkupdates"
                                        : "from the local database: may be stale";
    lines.push_back(
        std::format(
            "Pending: {} repository upgrades ({}).", count_or_reason(pacman.upgrades), source));
    for (const tui::AurView& aur : pacman.aur) {
        lines.push_back(
            std::format(
                "         {} AUR upgrades ({})", count_or_reason(aur.upgrades), aur.helper));
    }
}

std::string joined(const std::vector<std::string>& names, std::string_view separator) {
    std::string text;
    for (const std::string& name : names) {
        if (!text.empty()) {
            text += separator;
        }
        text += name;
    }
    return text;
}

void after_lines(const DoctorFacts& facts, std::vector<std::string>& lines) {
    const tui::PacmanView& pacman = facts.request.pacman;
    lines.emplace_back();
    lines.emplace_back("AFTER YOU UPDATE");
    if (!pacman.kernel.has_value()) {
        lines.push_back(std::format("Kernel: unknown ({})", pacman.kernel.error()));
    } else if (pacman.kernel->reboot_recommended) {
        lines.push_back(
            std::format(
                "Kernel: running {}: a newer one is installed, reboot to use it.",
                pacman.kernel->running));
    } else {
        lines.push_back(std::format("Kernel: running {}: up to date.", pacman.kernel->running));
    }
    if (facts.request.stale_units.empty()) {
        lines.emplace_back("Services: none runs with a replaced library.");
    } else {
        lines.push_back(
            std::format(
                "Services using a replaced library (`x` restarts them): {}",
                joined(facts.request.stale_units, ", ")));
    }
    lines.push_back(
        std::format(
            "Programs using a replaced library: {} process(es); restart them to load the new one.",
            pacman.stale.size()));
    if (!pacman.pending_config.has_value()) {
        lines.push_back(std::format("Config files: unknown ({})", pacman.pending_config.error()));
    } else if (pacman.pending_config->empty()) {
        lines.emplace_back("Config files: no .pacnew or .pacsave left.");
    } else {
        lines.push_back(
            std::format(
                "Config files: {} to review (`d` shows what changed, `p` merges with pacdiff).",
                pacman.pending_config->size()));
    }
    lines.emplace_back();
    lines.emplace_back(
        "Rollback is never automatic: with a snapshot, restore it with `snapper rollback` or "
        "`timeshift --restore`.");
}

// ----------------------------------------------------------------- containers

struct Totals {
    std::size_t processes = 0;
    std::uint64_t cpu = 0;
    std::uint64_t memory = 0;
};

std::map<std::string_view, Totals> totals_by_container(const std::vector<ProcessUsage>& usage) {
    std::map<std::string_view, Totals> totals;
    for (const ProcessUsage& process : usage) {
        if (const auto id = core::container_id_of_unit(process.unit)) {
            Totals& entry = totals[*id];
            ++entry.processes;
            entry.cpu += process.cpu.get();
            entry.memory += process.memory.get();
        }
    }
    return totals;
}

std::string usage_text(const Totals* totals) {
    if (totals == nullptr) {
        return "no process visible";
    }
    return std::format(
        "{} processes · cpu {}% · mem {}",
        totals->processes,
        core::format_permille(core::Permille(totals->cpu)),
        core::format_bytes(core::Bytes(totals->memory)));
}

std::string_view short_id(std::string_view id) noexcept {
    if (id.size() <= SHORT_ID_LENGTH) {
        return id;
    }
    // Cutting in the middle of a multi-byte character would break it: keep the whole id then.
    const auto next = static_cast<unsigned char>(id[SHORT_ID_LENGTH]);
    if ((next & CONTINUATION_MASK) == CONTINUATION_BITS) {
        return id;
    }
    return id.substr(0, SHORT_ID_LENGTH);
}

/// Container scopes that run processes but that no installed runtime listed (the runtime may be
/// missing, stopped, or refuse this user), biggest memory first.
std::vector<std::string> unlisted_scopes(
    const std::map<std::string_view, Totals>& totals,
    const std::vector<std::string_view>& listed_ids) {
    std::vector<std::pair<std::string_view, const Totals*>> unlisted;
    for (const auto& [full, total] : totals) {
        const bool listed = std::ranges::any_of(listed_ids, [full](std::string_view short_form) {
            return core::same_container(full, short_form);
        });
        if (!listed) {
            unlisted.emplace_back(full, &total);
        }
    }
    std::ranges::stable_sort(unlisted, [](const auto& left, const auto& right) {
        return left.second->memory > right.second->memory;
    });

    std::vector<std::string> scopes;
    scopes.reserve(unlisted.size());
    for (const auto& [id, total] : unlisted) {
        scopes.push_back(std::format("{} · {}", short_id(id), usage_text(total)));
    }
    return scopes;
}

/// One listed container, with the CPU and memory of the processes found in its scope.
tui::ContainerView container_view(
    std::string_view runtime,
    const core::ContainerInfo& container,
    const std::map<std::string_view, Totals>& totals) {
    const auto found = std::ranges::find_if(totals, [&container](const auto& entry) {
        return core::same_container(entry.first, container.id);
    });
    return tui::ContainerView{
        .runtime = std::string(runtime),
        .id = container.id,
        .name = container.name,
        .image = container.image,
        .status = container.status,
        .running = container.is_running(),
        .usage = usage_text(found == totals.end() ? nullptr : &found->second),
    };
}

} // namespace

tui::Report connections_report(const sources::ConnectionReport& report) {
    const std::vector<const sources::Connection*> connections = sorted_connections(report);
    const auto listening =
        std::ranges::count_if(connections, [](const sources::Connection* connection) {
            return connection->entry().state() == core::SocketState::Listen;
        });

    std::vector<ReportLine> lines;
    lines.reserve(connections.size() + EXTRA_LINES);
    lines.push_back(line(
        std::format("{} sockets · {} listening", connections.size(), listening),
        ReportTone::Heading));
    lines.push_back(line(
        std::format(
            "{} {} {} {} OWNER",
            core::pad_right("PROTO", PROTOCOL_WIDTH),
            core::pad_right("STATE", STATE_WIDTH),
            core::pad_right("LOCAL", ADDRESS_WIDTH),
            core::pad_right("REMOTE", ADDRESS_WIDTH)),
        ReportTone::Dim));
    for (const sources::Connection* connection : connections) {
        lines.push_back(connection_row(*connection));
    }
    append(lines, connection_notes(report));
    return Report{std::move(lines)};
}

std::string detail_text(const sources::ProcessDetail& detail) {
    std::string text;
    push_field(text, "Executable", detail.exe);
    push_field(text, "Directory", detail.cwd);
    push_memory(text, detail);
    push_descriptors(text, detail);
    push_sockets(text, detail);
    push_limits(text, detail);
    return text;
}

tui::Report boot_report(
    const CommandText& summary, const std::expected<core::StartupBlame, std::string>& blame) {
    std::vector<ReportLine> lines = {line("Startup", ReportTone::Heading)};
    if (summary.has_value()) {
        core::Lines rows(*summary);
        while (const auto row = rows.next()) {
            if (!core::trim(*row).empty()) {
                lines.push_back(line(std::format("  {}", *row), ReportTone::Normal));
            }
        }
    } else {
        lines.push_back(
            line(std::format("  systemd-analyze: {}", summary.error()), ReportTone::Bad));
    }

    lines.push_back(line("Slowest units", ReportTone::Heading));
    if (blame.has_value()) {
        append(lines, slowest_unit_lines(*blame));
    } else {
        lines.push_back(
            line(std::format("  systemd-analyze blame: {}", blame.error()), ReportTone::Bad));
    }
    return Report{std::move(lines)};
}

tui::Report logs_report(const CommandText& errors, const CommandText& warnings) {
    std::vector<ReportLine> lines;
    journal_lines("Errors since boot", errors, ReportTone::Bad, lines);
    journal_lines("Warnings since boot", warnings, ReportTone::Normal, lines);
    return Report{std::move(lines)};
}

tui::Report gpu_report(const sources::GpuReport& report) {
    std::vector<ReportLine> lines;
    for (const core::GpuCard& card : report.cards()) {
        gpu_card_lines(card, lines);
    }
    if (report.cards().empty()) {
        lines.push_back(line("no graphics card found under /sys/class/drm", ReportTone::Dim));
    }
    if (report.nvidia_error().has_value()) {
        lines.push_back(line(
            std::format("nvidia-smi: {}", sources::describe(*report.nvidia_error())),
            ReportTone::Bad));
    }
    return Report{std::move(lines)};
}

std::string doctor_text(const DoctorFacts& facts) {
    std::vector<std::string> lines;
    before_lines(facts, lines);
    after_lines(facts, lines);
    std::string text;
    for (const std::string& entry : lines) {
        text += entry;
        text += '\n';
    }
    return text;
}

std::string pacnew_text(
    const std::vector<std::pair<std::string, std::expected<std::string, std::string>>>& diffs) {
    std::string text;
    for (const auto& [file, diff] : diffs) {
        text += std::format("=== {}\n", file);
        if (!diff.has_value()) {
            text += std::format("  cannot compare: {}\n", diff.error());
        } else if (core::trim(*diff).empty()) {
            text += "  identical to the current file\n";
        } else {
            std::size_t shown = 0;
            std::size_t total = 0;
            core::Lines rows(*diff);
            while (const auto row = rows.next()) {
                if (shown < MAX_DIFF_LINES_PER_FILE) {
                    text += std::format("{}\n", *row);
                    ++shown;
                }
                ++total;
            }
            if (total > MAX_DIFF_LINES_PER_FILE) {
                text += std::format("  … {} more lines\n", total - MAX_DIFF_LINES_PER_FILE);
            }
        }
        text += '\n';
    }
    return text;
}

tui::ContainersView containers_view(
    const std::vector<sources::RuntimeListing>& listings, const std::vector<ProcessUsage>& usage) {
    const std::map<std::string_view, Totals> totals = totals_by_container(usage);
    tui::ContainersView view;
    view.has_runtime = !listings.empty();
    std::vector<std::string_view> listed_ids;

    for (const sources::RuntimeListing& listing : listings) {
        if (!listing.containers().has_value()) {
            view.problems.push_back(
                std::format(
                    "{}: {}", listing.runtime(), sources::describe(listing.containers().error())));
            continue;
        }
        for (const core::ContainerInfo& container : *listing.containers()) {
            listed_ids.push_back(container.id);
            view.containers.push_back(container_view(listing.runtime(), container, totals));
        }
    }
    view.unlisted = unlisted_scopes(totals, listed_ids);
    return view;
}

} // namespace borba::app
