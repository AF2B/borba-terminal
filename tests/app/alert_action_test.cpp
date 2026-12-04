#include <chrono>

#include <catch2/catch_test_macros.hpp>

#include "borba/app/alert_action.hpp"
#include "borba/core/process.hpp"

#include "../sources/fixture.hpp"

namespace borba::app {
namespace {

using namespace std::chrono_literals;
using sources::testing::TempTree;
using Words = std::vector<std::string>;

const Firing CPU_FIRING{tui::AlertKind::Cpu, "cpu", "95.0%", "90.0%"};

tui::ProcessRow
process(std::uint32_t pid, std::uint64_t cpu, std::uint64_t memory, std::string_view command) {
    const auto sample = core::parse_process_stat(
        std::to_string(pid) + " (x) S 1 1 1 0 -1 0 0 0 0 0 0 0 0 0 20 0 3 0 1 1 1 0");
    REQUIRE(sample.has_value());
    return tui::ProcessRow{
        .pid = sample->pid(),
        .start_time = sample->id().start_time(),
        .parent = sample->parent(),
        .user = "borba",
        .state = core::ProcessState::Sleeping,
        .cpu = core::Permille(cpu),
        .memory = core::Bytes(memory),
        .nice = sample->nice(),
        .threads = sample->threads(),
        .unit = "u",
        .package = "p",
        .app = {},
        .command = std::string(command),
    };
}

tui::Model model() {
    tui::Model model = tui::Model::empty(4);
    model.processes = {
        process(1, 100, 9'000'000, "/usr/bin/small --flag"),
        process(2, 900, 1'000, "/usr/bin/busy"),
        process(3, 500, 50'000'000, "heavy"),
        process(4, 10, 10, "idle"),
    };
    return model;
}

TEST_CASE("alert action: placeholders are replaced wherever they appear") {
    CHECK(
        expand_placeholders(
            "{kind} at {value} (limit {threshold}): {top}", CPU_FIRING, "busy 90.0%") ==
        "cpu at 95.0% (limit 90.0%): busy 90.0%");
    CHECK(expand_placeholders("no placeholders", CPU_FIRING, "x") == "no placeholders");
    CHECK(
        expand_command({"logger", "{kind}", "{value}"}, CPU_FIRING, "") ==
        Words{"logger", "cpu", "95.0%"});
}

TEST_CASE("alert action: the heaviest processes are named by CPU, or by memory for memory alerts") {
    CHECK(top_processes(model(), tui::AlertKind::Cpu, 2) == "busy 90.0%, heavy 50.0%");
    CHECK(top_processes(model(), tui::AlertKind::Memory, 2) == "heavy 47.6M, small 8.5M");
    CHECK(top_processes(tui::Model::empty(4), tui::AlertKind::Cpu, 3) == "no process visible");
}

TEST_CASE("alert action: control characters in a process name never reach the notification") {
    tui::Model weird = tui::Model::empty(4);
    weird.processes = {process(1, 500, 1, "bad\x1b[31mname")};
    const std::string text = top_processes(weird, tui::AlertKind::Cpu, 1);
    CHECK_FALSE(text.contains('\x1b'));
}

TEST_CASE("alert action: a program that succeeds, fails or is missing is told apart") {
    CHECK(run_quietly({"true"}, 5s).has_value());

    const auto failed = run_quietly({"false"}, 5s);
    REQUIRE_FALSE(failed.has_value());
    CHECK(failed.error() == "false exited with status 1");

    const auto missing = run_quietly({"definitely-not-a-program"}, 5s);
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().starts_with("cannot run definitely-not-a-program"));

    CHECK_FALSE(run_quietly({}, 5s).has_value());
}

TEST_CASE("alert action: a program that does not finish is ended after the timeout") {
    const auto started = std::chrono::steady_clock::now();
    const auto result = run_quietly({"sleep", "30"}, 200ms);
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().contains("did not finish"));
    CHECK(std::chrono::steady_clock::now() - started < 10s);
}

TEST_CASE("alert action: the command gets the expanded words and nothing is run through a shell") {
    const TempTree tree;
    const std::string marker = (tree.root() / "injected").string();
    tui::AlertSettings settings;
    // `sh -c` only reads `$0` here: the process name is data, never code.
    settings.command = {
        "sh",
        "-c",
        R"(test "$0" = "cpu 95.0% busy; touch )" + marker + R"(")",
        "{kind} {value} {top}"};
    const auto result = run_alert_action(settings, CPU_FIRING, "busy; touch " + marker);
    CHECK(result.has_value());
    CHECK_FALSE(std::filesystem::exists(marker));
}

TEST_CASE("alert action: nothing configured means nothing to do, and failures are joined") {
    CHECK(run_alert_action(tui::AlertSettings{}, CPU_FIRING, "x").has_value());

    tui::AlertSettings settings;
    settings.command = {"false"};
    const auto result = run_alert_action(settings, CPU_FIRING, "x");
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error() == "false exited with status 1");
}

} // namespace
} // namespace borba::app
