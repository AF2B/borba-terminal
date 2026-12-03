#include <algorithm>
#include <format>

#include <catch2/catch_test_macros.hpp>

#include "borba/app/reports.hpp"
#include "borba/core/text.hpp"

namespace borba::app {
namespace {

using tui::Report;
using tui::ReportTone;

constexpr std::uint64_t GIB = 1'073'741'824;
constexpr std::uint64_t LAST_UPGRADE_SECONDS = 1'791'385'198;
constexpr std::size_t NEWS_ITEMS = 8;
constexpr std::size_t DIFF_LINES = 300;
constexpr std::uint16_t EXAMPLE_PID = 42;
constexpr std::uint16_t OTHER_PID = 43;
constexpr std::size_t UNREADABLE = 3;
constexpr std::size_t MISSING = 1;
constexpr std::string_view PROC_NET_TCP =
    "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout "
    "inode\n"
    "   0: 0A00A8C0:C350 0101A8C0:01BB 01 0:0 0:0 0 1000 0 5151 2\n"
    "   1: 0100007F:1F90 00000000:0000 0A 0:0 0:0 0 1000 0 4242 1\n";

std::vector<std::string> texts(const Report& report) {
    std::vector<std::string> lines;
    for (const tui::ReportLine& line : report.lines) {
        lines.push_back(line.text);
    }
    return lines;
}

ReportTone tone_of(const Report& report, std::string_view needle) {
    const auto found = std::ranges::find_if(
        report.lines, [needle](const tui::ReportLine& line) { return line.text.contains(needle); });
    REQUIRE(found != report.lines.end());
    return found->tone;
}

tui::DoctorRequest
doctor_request(std::optional<std::string> snapshot_tool, std::vector<std::string> stale_units) {
    tui::DoctorRequest request;
    request.pacman.upgrades =
        core::parse_upgrades("linux 1 -> 2\nglibc 1 -> 2\n").value_or(std::vector<core::Upgrade>{});
    request.pacman.repo_source = tui::RepoSource::LocalDatabase;
    request.pacman.snapshot_tool = std::move(snapshot_tool);
    request.pacman.orphans = std::vector<std::string>{};
    request.pacman.kernel = tui::KernelView{"7.2.1", true};
    request.pacman.pending_config = std::vector<std::string>{"/etc/pacman.conf.pacnew"};
    request.pacman.cache = std::unexpected(std::string("n/a"));
    request.stale_units = std::move(stale_units);
    return request;
}

TEST_CASE("reports: the doctor lists news since the last upgrade and flags manual steps") {
    DoctorFacts facts{
        .request = doctor_request("snapper", {"sshd.service"}),
        .news = core::parse_news_feed(
            "<item><title>Plasma needs manual intervention</title><link>https://a/1</link>"
            "<pubDate>Wed, 21 Oct 2026 19:29:36 +0000</pubDate></item>"
            "<item><title>Old news</title><link>https://a/2</link>"
            "<pubDate>Mon, 05 Oct 2026 10:00:00 +0000</pubDate></item>"),
        .last_upgrade = std::optional<std::uint64_t>(LAST_UPGRADE_SECONDS),
        .disks = {},
    };
    facts.disks.emplace_back(sources::Headroom("/", core::Bytes(50 * GIB), core::Bytes(400 * GIB)));

    const std::string text = doctor_text(facts);

    CHECK(text.contains("News since your last full upgrade (2026-10-07"));
    CHECK(text.contains("! Plasma needs manual intervention"));
    CHECK(text.contains("https://a/1"));
    CHECK_FALSE(text.contains("Old news"));
    CHECK(text.contains("ok"));
    CHECK(text.contains("Snapshot: snapper found"));
    CHECK(text.contains("2 repository upgrades (from the local database: may be stale)"));
    CHECK(text.contains("reboot to use it"));
    CHECK(text.contains("`x` restarts them): sshd.service"));
    CHECK(text.contains("1 to review"));
    CHECK(text.contains("Rollback is never automatic"));
}

TEST_CASE("reports: the doctor says what it could not find out") {
    DoctorFacts facts{
        .request = doctor_request(std::nullopt, {}),
        .news = std::unexpected(std::string("curl: timed out")),
        .last_upgrade = std::optional<std::uint64_t>{},
        .disks = {},
    };
    facts.disks.emplace_back(sources::Headroom("/", core::Bytes(GIB), core::Bytes(400 * GIB)));
    facts.disks.emplace_back(std::unexpected(std::string("no such directory")));

    const std::string text = doctor_text(facts);

    CHECK(text.contains("the last full upgrade was not found"));
    CHECK(text.contains("could not fetch the news: curl: timed out"));
    CHECK(text.contains("LOW: free some space"));
    CHECK(text.contains("cannot measure: no such directory"));
    CHECK(text.contains("Snapshot: no tool found"));
    CHECK(text.contains("none runs with a replaced library"));
}

TEST_CASE("reports: without history only the latest news are shown") {
    std::string items;
    for (std::size_t number = 1; number <= NEWS_ITEMS; ++number) {
        items +=
            std::format("<item><title>News {0}</title><link>https://a/{0}</link></item>", number);
    }
    const DoctorFacts facts{
        .request = doctor_request(std::nullopt, {}),
        .news = core::parse_news_feed(items),
        .last_upgrade = std::unexpected(std::string("permission denied")),
        .disks = {},
    };

    const std::string text = doctor_text(facts);

    CHECK(text.contains("could not read pacman.log: permission denied"));
    CHECK(text.contains("News 5"));
    CHECK_FALSE(text.contains("News 6"));
}

TEST_CASE("reports: pacnew diffs show each file and say when nothing differs") {
    std::string long_diff;
    for (std::size_t number = 0; number < DIFF_LINES; ++number) {
        long_diff += std::format("+line {}\n", number);
    }
    const std::string text = pacnew_text({
        {"/etc/a.pacnew", std::string("--- a\n+++ b\n+new\n")},
        {"/etc/b.pacnew", std::string()},
        {"/etc/c.pacnew", std::unexpected(std::string("diff: gone"))},
        {"/etc/d.pacnew", long_diff},
    });
    CHECK(text.contains("=== /etc/a.pacnew\n--- a"));
    CHECK(text.contains("identical to the current file"));
    CHECK(text.contains("cannot compare: diff: gone"));
    CHECK(text.contains("… 180 more lines"));
}

TEST_CASE("reports: boot lists slow units loudly and keeps the summary") {
    const auto blame = core::parse_startup_blame(
        "6.253s wait-online.service\n 1.2s mid.service\n 45ms tiny.service\n 63.3s long.service\n");
    const Report report = boot_report(std::string("Startup finished in 24.2s\n"), blame);

    CHECK(texts(report)[0] == "Startup");
    CHECK(std::ranges::contains(texts(report), "  Startup finished in 24.2s"));
    CHECK(tone_of(report, "wait-online") == ReportTone::Bad);
    CHECK(tone_of(report, "mid.service") == ReportTone::Normal);
    CHECK(tone_of(report, "tiny.service") == ReportTone::Dim);
}

TEST_CASE("reports: durations read like systemd prints them") {
    const auto blame = core::parse_startup_blame(
        "63.3s long.service\n 5.24s five.service\n 889ms short.service\n 120s two.service\n");
    const Report report = boot_report(std::string(""), blame);
    const std::vector<std::string> shown = texts(report);
    CHECK(std::ranges::any_of(shown, [](const std::string& line) {
        return line.contains("1min 3.3s  long");
    }));
    CHECK(std::ranges::any_of(shown, [](const std::string& line) {
        return line.contains("5.2s  five");
    }));
    CHECK(std::ranges::any_of(shown, [](const std::string& line) {
        return line.contains("889ms  short");
    }));
    CHECK(std::ranges::any_of(shown, [](const std::string& line) {
        return line.contains("2min 0.0s  two");
    }));
}

TEST_CASE("reports: boot failures are red lines, not missing sections") {
    const Report report = boot_report(
        std::unexpected(std::string("not found")), std::unexpected(std::string("not found")));
    CHECK(tone_of(report, "systemd-analyze: not found") == ReportTone::Bad);
    CHECK(tone_of(report, "blame: not found") == ReportTone::Bad);
}

TEST_CASE("reports: logs show both levels and empty ones as good news") {
    const Report report = logs_report(
        std::string(""),
        std::string("Nov 21 10:00:00 host kernel: something odd\n-- Boot abc --\n"));
    CHECK(texts(report)[0] == "Errors since boot");
    CHECK(tone_of(report, "none") == ReportTone::Good);
    CHECK(tone_of(report, "something odd") == ReportTone::Normal);
    CHECK(tone_of(report, "-- Boot") == ReportTone::Dim);

    const Report failed = logs_report(std::unexpected(std::string("no access")), std::string(""));
    CHECK(tone_of(failed, "journalctl: no access") == ReportTone::Bad);
}

TEST_CASE("reports: gpu cards show readings and n/a for what is missing") {
    const core::GpuCard card{
        .name = "GeForce",
        .vendor = core::GpuVendor::from_pci_id(0x10de),
        .driver = "nvidia",
        .utilization_percent = 28,
        .memory_used = core::Bytes(GIB),
        .memory_total = core::Bytes(8 * GIB),
        .temperature = std::nullopt,
    };
    const sources::GpuReport gpus({card}, std::nullopt);

    const std::vector<std::string> shown = texts(gpu_report(gpus));

    CHECK(shown[0] == "NVIDIA · GeForce · nvidia");
    CHECK(std::ranges::any_of(shown, [](const std::string& line) { return line.contains("28%"); }));
    CHECK(std::ranges::any_of(shown, [](const std::string& line) {
        return line.contains("1.0G / 8.0G (12.5%)");
    }));
    CHECK(std::ranges::any_of(shown, [](const std::string& line) {
        return line.contains("temperature  n/a");
    }));
}

TEST_CASE("reports: connections list listeners first with their owners") {
    const core::SocketTable table =
        core::parse_socket_table(PROC_NET_TCP, core::SocketProtocol::Tcp4);
    REQUIRE(table.entries().size() == 2);
    const sources::ConnectionReport report(
        {
            sources::Connection(table.entries()[0], {}),
            sources::Connection(
                table.entries()[1],
                {sources::SocketOwner(core::Pid(EXAMPLE_PID), "server"),
                 sources::SocketOwner(core::Pid(OTHER_PID), "worker")}),
        },
        UNREADABLE,
        MISSING);

    const Report shown = connections_report(report);

    const std::vector<std::string> rows = texts(shown);
    CHECK(rows[0] == "2 sockets · 1 listening");
    CHECK(rows[2].contains("LISTEN"));
    CHECK(rows[2].contains("127.0.0.1:8080"));
    CHECK(rows[2].ends_with("42 server +1"));
    CHECK(rows[3].contains("ESTAB"));
    CHECK(rows[3].ends_with("—"));
    CHECK(shown.lines[2].tone == ReportTone::Good);
    CHECK(std::ranges::any_of(rows, [](const std::string& row) {
        return row.contains("3 processes cannot be inspected");
    }));
    CHECK(std::ranges::any_of(rows, [](const std::string& row) {
        return row.contains("1 socket tables could not be read");
    }));
}

core::ContainerInfo container(std::string_view id, std::string_view name) {
    return core::ContainerInfo{
        .id = std::string(id),
        .name = std::string(name),
        .image = "docker.io/library/nginx",
        .status = "Up 3 hours",
        .state = "running",
    };
}

ProcessUsage usage(std::string_view unit, std::uint64_t cpu, std::uint64_t memory) {
    return ProcessUsage{std::string(unit), core::Permille(cpu), core::Bytes(memory)};
}

TEST_CASE("reports: containers total the processes of each scope") {
    const std::vector<sources::RuntimeListing> listings = {
        sources::RuntimeListing(
            "podman", std::vector<core::ContainerInfo>{container("0a1b2c3d4e5f", "web")}),
    };
    const std::vector<ProcessUsage> processes = {
        usage("libpod-0a1b2c3d4e5f67890123.scope", 100, 1'048'576),
        usage("libpod-0a1b2c3d4e5f67890123.scope", 50, 1'048'576),
        usage("sshd.service", 10, 1),
        usage("docker-ffffffffffff00000000.scope", 5, 2'097'152),
    };

    const tui::ContainersView view = containers_view(listings, processes);

    REQUIRE(view.containers.size() == 1);
    const tui::ContainerView& web = view.containers.front();
    CHECK(web.runtime == "podman");
    CHECK(web.name == "web");
    CHECK(web.running);
    CHECK(web.usage.contains("2 processes"));
    CHECK(web.usage.contains("cpu 15.0%"));
    CHECK(web.usage.contains("mem 2.0M"));
    REQUIRE(view.unlisted.size() == 1);
    CHECK(view.unlisted.front().starts_with("ffffffffffff"));
    CHECK(view.unlisted.front().contains("1 processes"));
    CHECK(view.has_runtime);
}

TEST_CASE("reports: a stopped container has no processes and says so") {
    core::ContainerInfo stopped = container("9e8d7c6b5a49", "old");
    stopped.state = "exited";
    const tui::ContainersView view = containers_view(
        {sources::RuntimeListing("docker", std::vector<core::ContainerInfo>{stopped})}, {});
    REQUIRE(view.containers.size() == 1);
    CHECK_FALSE(view.containers[0].running);
    CHECK(view.containers[0].usage == "no process visible");
}

TEST_CASE("reports: no runtime and a failing runtime are told apart") {
    const tui::ContainersView none = containers_view({}, {});
    CHECK_FALSE(none.has_runtime);
    CHECK(none.containers.empty());

    const tui::ContainersView failing = containers_view(
        {sources::RuntimeListing(
            "docker", std::unexpected(sources::parse_error("docker", "denied")))},
        {});
    CHECK(failing.has_runtime);
    REQUIRE(failing.problems.size() == 1);
    CHECK(failing.problems[0].starts_with("docker: "));
}

TEST_CASE("reports: the process detail says what was unavailable") {
    const sources::ProcessDetail detail{
        .exe = std::string("/usr/bin/tool"),
        .cwd = std::unexpected(sources::parse_error("/proc/1/cwd", "denied")),
        .descriptors =
            std::vector<sources::OpenDescriptor>{
                {3, core::fd_kind::Path{"/tmp/a"}},
                {4, core::fd_kind::Socket{7}},
                {5, core::fd_kind::Pipe{}},
            },
        .sockets = {},
        .limits = std::vector<core::Limit>{{"Max open files", "1024", "4096", ""}},
        .resident = core::Bytes(GIB),
        .peak_resident = std::nullopt,
        .swapped = std::nullopt,
    };

    const std::string text = detail_text(detail);

    CHECK(text.contains("Executable   /usr/bin/tool"));
    CHECK(text.contains("Directory    unavailable ("));
    CHECK(text.contains("resident 1.0G · peak n/a · swapped n/a"));
    CHECK(text.contains("3 open: 1 files · 1 sockets · 1 pipes · 0 other"));
    CHECK(text.contains("     3  /tmp/a"));
    CHECK(text.contains("Max open files"));
}

} // namespace
} // namespace borba::app
