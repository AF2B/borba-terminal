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

} // namespace
} // namespace borba::app
