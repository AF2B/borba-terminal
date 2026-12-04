#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <catch2/catch_test_macros.hpp>
#include <sys/stat.h>

#include "borba/app/export.hpp"
#include "borba/core/process.hpp"
#include "borba/core/text.hpp"

#include "../sources/fixture.hpp"

namespace borba::app {
namespace {

using core::Json;
using sources::testing::TempTree;

constexpr std::uint64_t MOMENT_SECONDS = 1'000'000'000;
constexpr std::uint64_t CACHE_BYTES = 4'096;
constexpr std::size_t UNREADABLE_PROCESSES = 2;
constexpr mode_t PERMISSION_BITS = 0777;
constexpr mode_t OWNER_ONLY = 0600;

tui::ProcessRow process(std::uint32_t pid, std::string_view command) {
    const std::string stat =
        std::to_string(pid) + " (x) S 1 1 1 0 -1 0 0 0 0 0 0 0 0 0 20 0 3 0 9 1 1 0";
    const auto parsed = core::parse_process_stat(stat);
    REQUIRE(parsed.has_value());
    return tui::ProcessRow{
        .pid = parsed->pid(),
        .start_time = parsed->id().start_time(),
        .parent = parsed->parent(),
        .user = "borba",
        .state = core::ProcessState::Sleeping,
        .cpu = core::Permille(10),
        .memory = core::Bytes(2'048),
        .nice = parsed->nice(),
        .threads = parsed->threads(),
        .unit = "app.scope",
        .package = "pkg",
        .app = {},
        .command = std::string(command),
    };
}

tui::Model model() {
    tui::Model model = tui::Model::empty(4);
    model.processes = {
        process(1, "/usr/bin/one --token=secret"), process(2, "two"), process(3, "three")};
    model.services = core::parse_systemctl_units(
        "a.service loaded active running A\nb.service loaded failed failed B\nc.timer loaded "
        "active "
        "waiting C\n");
    return model;
}

tui::ExportRequest request(tui::ExportContent content) {
    return tui::ExportRequest{
        .tab = tui::Tab::Processes,
        .filter = "tw",
        .order = tui::ExportOrder{tui::SortKey::Memory, true, false},
        .content = std::move(content),
    };
}

core::UtcDateTime moment() {
    return core::UtcDateTime::from_unix_seconds(MOMENT_SECONDS);
}

std::vector<std::uint64_t> pids_of(const Json& json) {
    std::vector<std::uint64_t> pids;
    const Json* data = json.get("data");
    REQUIRE(data != nullptr);
    REQUIRE(data->as_array() != nullptr);
    for (const Json& row : *data->as_array()) {
        pids.push_back(row.get("pid")->as_u64().value_or(0));
    }
    return pids;
}

TEST_CASE("export: processes come out in the order and selection the person saw") {
    const auto shown =
        request(tui::export_content::Processes{{core::Pid(3), core::Pid(1), core::Pid(99)}});
    const Json json = export_json(shown, model(), moment());

    CHECK(pids_of(json) == std::vector<std::uint64_t>{3, 1}); // pid 99 vanished and is skipped
    CHECK(json.get("filter")->as_str() == "tw");
    const Json* order = json.get("order");
    REQUIRE(order != nullptr);
    CHECK(order->get("column")->as_str() == "MEM");
    CHECK(json.get("exported_at")->as_str() == "2001-09-09 01:46:40 UTC");
}

TEST_CASE("export: command lines never reach the file") {
    const auto shown = request(tui::export_content::Processes{{core::Pid(1)}});
    const std::string text = export_json(shown, model(), moment()).render();
    CHECK_FALSE(text.contains("secret"));
    CHECK(text.contains(R"("name":"one")"));
}

TEST_CASE("export: services keep the filtered order") {
    auto shown = request(tui::export_content::Services{{"c.timer", "a.service"}});
    shown.tab = tui::Tab::Services;
    shown.order = std::nullopt;

    const Json json = export_json(shown, model(), moment());

    std::vector<std::string> names;
    for (const Json& unit : *json.get("data")->as_array()) {
        names.emplace_back(unit.get("name")->as_str().value_or(""));
    }
    CHECK(names == std::vector<std::string>{"c.timer", "a.service"});
    CHECK(json.get("order")->is_null());
}

TEST_CASE("export: reports keep their lines and tones") {
    auto shown = request(
        tui::export_content::ReportContent{tui::Report{{
            {"Errors since boot", tui::ReportTone::Heading},
            {"kernel: bad", tui::ReportTone::Bad},
        }}});
    shown.tab = tui::Tab::Logs;

    const std::string text = export_json(shown, model(), moment()).render();

    CHECK(text.contains(R"("tone":"heading","text":"Errors since boot")"));
    CHECK(text.contains(R"("tone":"bad","text":"kernel: bad")"));
}

TEST_CASE("export: containers keep their state and problems") {
    tui::ContainersView view;
    view.containers = {
        {"podman", "0a1b2c3d4e5f", "web", "nginx", "Up 3 hours", true, "3 processes"}};
    view.problems = {"docker: permission denied"};
    view.has_runtime = true;
    view.unlisted = {"ffffffffffff · 1 processes"};
    auto shown = request(tui::export_content::Containers{view});
    shown.tab = tui::Tab::Containers;

    const std::string text = export_json(shown, model(), moment()).render();

    CHECK(text.contains(R"("runtime":"podman","id":"0a1b2c3d4e5f","name":"web")"));
    CHECK(text.contains(R"("running":true)"));
    CHECK(text.contains(R"("problems":["docker: permission denied"])"));
    CHECK(text.contains(R"("unlisted_scopes":["ffffffffffff · 1 processes"])"));
}

TEST_CASE("export: a pacman part that failed becomes an error object") {
    tui::PacmanView view;
    view.upgrades = std::vector<core::Upgrade>{};
    view.repo_source = tui::RepoSource::LocalDatabase;
    view.snapshot_tool = "snapper";
    view.orphans = std::unexpected(std::string("pacman -Qdtq: not found"));
    view.kernel = tui::KernelView{"7.2.1", false};
    view.pending_config = std::vector<std::string>{};
    view.cache = core::Bytes(CACHE_BYTES);
    view.stale_unreadable = UNREADABLE_PROCESSES;
    auto shown = request(tui::export_content::Pacman{view});
    shown.tab = tui::Tab::Pacman;

    const std::string text = export_json(shown, model(), moment()).render();

    CHECK(text.contains(R"("orphans":{"error":"pacman -Qdtq: not found"})"));
    CHECK(text.contains(R"("aur":[])"));
    CHECK(text.contains(R"("upgrades_source":"local database")"));
    CHECK(text.contains(R"("snapshot_tool":"snapper")"));
    CHECK(text.contains(R"("cache_bytes":4096)"));
    CHECK(text.contains(R"("stale_unreadable_processes":2)"));
}

TEST_CASE("export: the file is private, stamped and valid json") {
    const TempTree tree;
    const auto at = std::chrono::system_clock::time_point(std::chrono::seconds(MOMENT_SECONDS));
    const auto shown = request(tui::export_content::Processes{{core::Pid(2)}});

    const auto path = write_export(tree.root().string(), shown, model(), at);

    REQUIRE(path.has_value());
    CHECK(
        std::filesystem::path(*path).filename() == "borba-terminal-processes-20010909-014640.json");
    struct stat info{};
    REQUIRE(::stat(path->c_str(), &info) == 0);
    CHECK((info.st_mode & PERMISSION_BITS) == OWNER_ONLY);
    std::ifstream input(*path);
    std::stringstream contents;
    contents << input.rdbuf();
    const std::string text = contents.str();
    const auto parsed = Json::parse(core::trim(text));
    REQUIRE(parsed.has_value());
    CHECK(pids_of(*parsed) == std::vector<std::uint64_t>{2});
}

TEST_CASE("export: exporting twice in one second never overwrites") {
    const TempTree tree;
    const auto at = std::chrono::system_clock::time_point(std::chrono::seconds(MOMENT_SECONDS));
    const auto shown = request(tui::export_content::Processes{{core::Pid(2)}});

    const auto first = write_export(tree.root().string(), shown, model(), at);
    const auto second = write_export(tree.root().string(), shown, model(), at);

    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(*first != *second);
    CHECK(second->ends_with("-1.json"));
    CHECK(
        std::distance(
            std::filesystem::directory_iterator(tree.root()),
            std::filesystem::directory_iterator{}) == 2);
}

TEST_CASE("export: an unwritable directory is reported with its path") {
    const auto shown = request(tui::export_content::Io{});
    const auto path = write_export(
        "/nonexistent-directory", shown, model(), std::chrono::system_clock::time_point{});
    REQUIRE_FALSE(path.has_value());
    CHECK(describe(path.error()).contains("/nonexistent-directory"));
}

} // namespace
} // namespace borba::app
