#include <catch2/catch_test_macros.hpp>

#include "borba/app/snapshot.hpp"
#include "borba/core/process.hpp"

namespace borba::app {
namespace {

constexpr std::uint64_t SAMPLE_CPU = 250;
constexpr std::uint64_t SAMPLE_MEMORY = 4'096;
constexpr std::chrono::seconds SAMPLE_UPTIME{90};
constexpr std::uint64_t LIVE_INTERVAL_MS = 200;

tui::ProcessRow process(std::string_view command) {
    const auto sample =
        core::parse_process_stat("42 (x) S 1 1 1 0 -1 0 0 0 0 0 0 0 0 0 20 0 3 0 9 1 1 0");
    REQUIRE(sample.has_value());
    return tui::ProcessRow{
        .pid = sample->pid(),
        .start_time = sample->id().start_time(),
        .parent = sample->parent(),
        .user = "borba",
        .state = core::ProcessState::Sleeping,
        .cpu = core::Permille(SAMPLE_CPU),
        .memory = core::Bytes(SAMPLE_MEMORY),
        .nice = sample->nice(),
        .threads = sample->threads(),
        .unit = "app.scope",
        .package = "pkg",
        .app = "Tool App",
        .command = std::string(command),
    };
}

tui::Model model_with(std::vector<tui::ProcessRow> rows) {
    tui::Model model = tui::Model::empty(4);
    model.kernel_release = "7.2.1-arch1";
    model.uptime = SAMPLE_UPTIME;
    model.processes = std::move(rows);
    return model;
}

TEST_CASE("snapshot: command lines are omitted unless requested") {
    const tui::Model model = model_with({process("/usr/bin/tool --token=secret")});

    const std::string omitted = model_json(model, CommandLines::Omit).render();
    CHECK_FALSE(omitted.contains("secret"));
    CHECK(omitted.contains(R"("name":"tool")"));

    CHECK(model_json(model, CommandLines::Include).render().contains("--token=secret"));
}

TEST_CASE("snapshot: top level fields and nulls for missing readings") {
    const std::string text = model_json(model_with({}), CommandLines::Omit).render();
    CHECK(text.starts_with(
        R"({"kernel":"7.2.1-arch1","cpu_permille":0,"uptime_seconds":90,"load":null,)"));
    CHECK(text.contains(R"("memory":null)"));
    CHECK(text.contains(R"("services":null)"));
    CHECK(text.contains(R"("processes":[])"));
}

TEST_CASE("snapshot: process fields use plain units") {
    const std::string text = model_json(model_with({process("tool")}), CommandLines::Omit).render();
    CHECK(text.contains(R"("pid":42)"));
    CHECK(text.contains(R"("cpu_permille":250)"));
    CHECK(text.contains(R"("memory_bytes":4096)"));
    CHECK(text.contains(R"("state":"S")"));
    CHECK(text.contains(R"("app":"Tool App")"));
}

TEST_CASE("snapshot: hostile text is escaped") {
    tui::ProcessRow row = process("tool");
    row.user = "a\"b\x1b";
    const std::string text = model_json(model_with({row}), CommandLines::Omit).render();
    CHECK(text.contains(R"("user":"a\"b\u001b")"));
    CHECK_FALSE(text.contains('\x1b'));
}

TEST_CASE("snapshot: the process name drops arguments and directories") {
    CHECK(process_name("/usr/bin/python /usr/bin/zapzap") == "python");
    CHECK(process_name("kitty") == "kitty");
    CHECK(process_name("[kworker/u32:2]") == "u32:2]");
    CHECK(process_name("").empty());
}

TEST_CASE("snapshot: a live capture has the machine's own fields") {
    Overrides overrides;
    overrides.interval_ms = LIVE_INTERVAL_MS;
    const auto settings = resolve_settings(FileConfig{}, overrides);
    REQUIRE(settings.has_value());

    const auto json = capture(*settings, CommandLines::Omit);
    REQUIRE(json.has_value());
    const core::Json* processes = json->get("processes");
    REQUIRE(processes != nullptr);
    REQUIRE(processes->as_array() != nullptr);
    CHECK_FALSE(processes->as_array()->empty());
    CHECK_FALSE(json->render().contains("\"command\""));
}

} // namespace
} // namespace borba::app
