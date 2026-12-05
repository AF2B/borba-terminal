#include <filesystem>
#include <sstream>

#include <catch2/catch_test_macros.hpp>

#include "borba/app/commands.hpp"
#include "borba/app/version.hpp"

#include "../sources/fixture.hpp"

namespace borba::app {
namespace {

using sources::testing::TempTree;

constexpr std::uint32_t FEW_SAMPLES = 1;
constexpr std::uint64_t FAST_INTERVAL_MS = 200;

struct Calls {
    int live = 0;
    int replay = 0;
    std::size_t replayed_models = 0;
};

InteractiveRunner runner(Calls& calls, bool terminal) {
    return InteractiveRunner{
        .stdout_is_terminal = terminal,
        .live = [&calls](const Settings&) -> std::expected<void, RunError> {
            ++calls.live;
            return {};
        },
        .replay = [&calls](const Settings&, std::vector<tui::Model> models)
            -> std::expected<void, RunError> {
            ++calls.replay;
            calls.replayed_models = models.size();
            return {};
        },
    };
}

Cli cli_for(Subcommand command, std::optional<std::string> config = std::nullopt) {
    Overrides overrides;
    overrides.interval_ms = FAST_INTERVAL_MS;
    return Cli{.config = std::move(config), .overrides = overrides, .command = std::move(command)};
}

struct Result {
    int code;
    std::string out;
    std::string err;
};

Result run(const Cli& cli, Calls& calls, bool terminal = true) {
    std::ostringstream out;
    std::ostringstream err;
    const int code = run_command(cli, Environment{}, out, err, runner(calls, terminal));
    return {code, out.str(), err.str()};
}

TEST_CASE("commands: completions and the manual page need nothing else") {
    Calls calls;
    const Result completions = run(cli_for(subcommand::Completions{Shell::Bash}), calls);
    CHECK(completions.code == 0);
    CHECK(completions.out.contains("complete -F _borbaterminal borbaterminal"));

    const Result man = run(cli_for(subcommand::Man{}), calls);
    CHECK(man.code == 0);
    CHECK(man.out.contains(".TH borbaterminal 1"));
    CHECK(man.out.contains(version()));
    CHECK(calls.live == 0);
}

TEST_CASE("commands: the live screen needs a terminal") {
    Calls calls;
    const Result piped = run(cli_for(subcommand::Top{}), calls, false);
    CHECK(piped.code == 1);
    CHECK(piped.err.contains("needs an interactive terminal"));
    CHECK(calls.live == 0);

    const Result shown = run(cli_for(subcommand::Top{}), calls, true);
    CHECK(shown.code == 0);
    CHECK(calls.live == 1);
}

TEST_CASE("commands: a bad configuration file stops everything with its message") {
    const TempTree tree;
    tree.write("bad.toml", "colour = 1\n");
    Calls calls;

    const Result result =
        run(cli_for(subcommand::Top{}, (tree.root() / "bad.toml").string()), calls);

    CHECK(result.code == 1);
    CHECK(result.err.starts_with("borbaterminal: invalid"));
    CHECK(result.err.contains("colour"));
    CHECK(calls.live == 0);
}

TEST_CASE("commands: the configuration file is read from the default place") {
    const TempTree tree;
    tree.write("borba-terminal/config.toml", "interval_ms = 2500\n");
    Environment environment;
    environment.xdg_config_home = tree.root().string();
    Cli cli;
    cli.command = subcommand::Top{};

    const auto settings = load_settings(cli, environment);

    REQUIRE(settings.has_value());
    CHECK(settings->interval == std::chrono::milliseconds(2'500));
}

Environment state_in(const TempTree& tree) {
    Environment environment;
    environment.xdg_state_home = tree.root().string();
    return environment;
}

Result run_with(const Cli& cli, const Environment& environment) {
    Calls calls;
    std::ostringstream out;
    std::ostringstream err;
    const int code = run_command(cli, environment, out, err, runner(calls, true));
    return {code, out.str(), err.str()};
}

TEST_CASE("commands: alerts show lists every setting by its command-line name") {
    const TempTree tree;
    const Result shown = run_with(cli_for(subcommand::AlertsShow{}), state_in(tree));
    CHECK(shown.code == 0);
    CHECK(shown.out.contains("cpu          90 %"));
    CHECK(shown.out.contains("temperature  85 °C"));
    CHECK(shown.out.contains("cooldown     300 s"));
    CHECK(shown.out.contains("notify       off"));
    CHECK(shown.out.contains("command      (none)"));
}

TEST_CASE("commands: alerts set keeps one value in the state file and shows it afterwards") {
    const TempTree tree;
    const Environment environment = state_in(tree);

    const Result changed = run_with(cli_for(subcommand::AlertsSet{"cpu", "85"}), environment);
    CHECK(changed.code == 0);
    CHECK(changed.out.contains("cpu set to 85"));

    const std::filesystem::path file = tree.root() / "borba-terminal" / "settings.toml";
    REQUIRE(std::filesystem::exists(file));
    const auto stored = load_config(file.string());
    REQUIRE(stored.has_value());
    REQUIRE(stored->alerts.has_value());
    CHECK(stored->alerts->cpu_percent == 85);
    CHECK_FALSE(stored->alerts->memory_percent.has_value()); // only the changed value is written

    CHECK(
        run_with(cli_for(subcommand::AlertsShow{}), environment).out.contains("cpu          85 %"));

    (void)run_with(cli_for(subcommand::AlertsSet{"notify", "on"}), environment);
    const Result both = run_with(cli_for(subcommand::AlertsShow{}), environment);
    CHECK(both.out.contains("cpu          85 %"));
    CHECK(both.out.contains("notify       on"));
}

TEST_CASE("commands: alerts set refuses a bad key or value and writes nothing") {
    const TempTree tree;
    const Environment environment = state_in(tree);

    const Result unknown = run_with(cli_for(subcommand::AlertsSet{"colour", "red"}), environment);
    CHECK(unknown.code == 1);
    CHECK(unknown.err.contains("unknown setting `colour`"));
    CHECK(unknown.err.contains("cpu, memory"));

    const Result bad = run_with(cli_for(subcommand::AlertsSet{"cpu", "500"}), environment);
    CHECK(bad.code == 1);
    CHECK(bad.err.contains("from 1 to 100"));

    CHECK_FALSE(std::filesystem::exists(tree.root() / "borba-terminal"));
}

TEST_CASE("commands: alerts set needs somewhere to keep the value") {
    const Result result = run_with(cli_for(subcommand::AlertsSet{"cpu", "85"}), Environment{});
    CHECK(result.code == 1);
    CHECK(result.err.contains("HOME is not set"));
}

TEST_CASE("commands: snapshot prints one JSON document") {
    Calls calls;
    const Result result = run(cli_for(subcommand::Snapshot{false}), calls);
    CHECK(result.code == 0);
    CHECK(result.out.starts_with("{\"kernel\":"));
    CHECK(result.out.ends_with("}\n"));
}

TEST_CASE("commands: record then replay hands the samples to the screen") {
    const TempTree tree;
    const std::string file = (tree.root() / "rec.jsonl").string();
    Calls calls;

    const Result recorded = run(cli_for(subcommand::Record{file, FEW_SAMPLES, false}), calls);
    CHECK(recorded.code == 0);
    CHECK(recorded.err.contains("recorded 1 samples to"));

    const Result replayed = run(cli_for(subcommand::Replay{file}), calls);
    CHECK(replayed.code == 0);
    CHECK(calls.replay == 1);
    CHECK(calls.replayed_models == FEW_SAMPLES);

    const Result missing = run(cli_for(subcommand::Replay{"/nonexistent/rec.jsonl"}), calls);
    CHECK(missing.code == 1);
    CHECK(missing.err.starts_with("borbaterminal: "));
}

TEST_CASE("commands: a configuration file named on the command line must exist") {
    const TempTree tree;
    Calls calls;

    const Result result =
        run(cli_for(subcommand::Top{}, (tree.root() / "typo.toml").string()), calls);

    CHECK(result.code == 1);
    CHECK(result.err.contains("typo.toml"));
    CHECK(result.err.contains("No such file"));
    CHECK(calls.live == 0);
}

TEST_CASE("commands: the default configuration file may be missing") {
    const TempTree tree;
    Environment environment;
    environment.xdg_config_home = tree.root().string();
    Cli cli;
    cli.command = subcommand::Top{};

    CHECK(load_settings(cli, environment).has_value());
}

} // namespace
} // namespace borba::app
