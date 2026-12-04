#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "borba/app/cli.hpp"
#include "borba/app/version.hpp"

namespace borba::app {
namespace {

constexpr std::uint64_t INTERVAL_FLAG_VALUE = 500;
constexpr std::uint32_t CUSTOM_SAMPLES = 10;

std::expected<Cli, CliExit> parse(std::vector<std::string_view> arguments) {
    return parse_cli(arguments);
}

Cli parsed(std::vector<std::string_view> arguments) {
    auto cli = parse(std::move(arguments));
    REQUIRE(cli.has_value());
    return *cli;
}

TEST_CASE("cli: flags become overrides") {
    const Cli cli =
        parsed({"-i", "500", "--theme", "ansi", "--tree", "--no-package", "--no-mouse"});
    CHECK(cli.overrides.interval_ms == INTERVAL_FLAG_VALUE);
    CHECK(cli.overrides.theme == ThemeName::Ansi);
    CHECK(cli.overrides.tree);
    CHECK(cli.overrides.hide_package);
    CHECK(cli.overrides.no_mouse);
    CHECK(std::holds_alternative<subcommand::Top>(cli.command));
}

TEST_CASE("cli: no arguments override nothing and open the screen") {
    const Cli cli = parsed({});
    CHECK(cli.overrides == Overrides{});
    CHECK_FALSE(cli.config.has_value());
    CHECK(cli.command == Subcommand{subcommand::Top{}});
}

TEST_CASE("cli: the config flag names the file") {
    CHECK(parsed({"--config", "/x/y.toml"}).config == "/x/y.toml");
}

TEST_CASE("cli: snapshot omits command lines unless asked") {
    CHECK(parsed({"snapshot"}).command == Subcommand{subcommand::Snapshot{false}});
    CHECK(
        parsed({"snapshot", "--with-commands"}).command == Subcommand{subcommand::Snapshot{true}});
    CHECK_FALSE(parse({"--with-commands"}).has_value());
}

TEST_CASE("cli: record takes a file and a bounded number of samples") {
    CHECK(
        parsed({"record", "out.jsonl"}).command ==
        Subcommand{subcommand::Record{"out.jsonl", DEFAULT_RECORDED_SAMPLES, false}});
    CHECK(
        parsed({"record", "out.jsonl", "-n", "10", "--with-commands"}).command ==
        Subcommand{subcommand::Record{"out.jsonl", CUSTOM_SAMPLES, true}});
    CHECK_FALSE(parse({"record"}).has_value());
    CHECK_FALSE(parse({"record", "out", "-n", "0"}).has_value());
    CHECK_FALSE(parse({"record", "out", "-n", "3601"}).has_value());
}

TEST_CASE("cli: replay, completions and man") {
    CHECK(parsed({"replay", "rec.jsonl"}).command == Subcommand{subcommand::Replay{"rec.jsonl"}});
    CHECK(
        parsed({"completions", "fish"}).command ==
        Subcommand{subcommand::Completions{Shell::Fish}});
    CHECK(parsed({"man"}).command == Subcommand{subcommand::Man{}});
    CHECK(parsed({"top"}).command == Subcommand{subcommand::Top{}});
}

TEST_CASE("cli: alerts can be shown and one setting changed") {
    CHECK(parsed({"alerts", "show"}).command == Subcommand{subcommand::AlertsShow{}});
    CHECK(
        parsed({"alerts", "set", "cpu", "85"}).command ==
        Subcommand{subcommand::AlertsSet{"cpu", "85"}});
    CHECK(
        parsed({"alerts", "set", "command", "logger -t x"}).command ==
        Subcommand{subcommand::AlertsSet{"command", "logger -t x"}});
    CHECK_FALSE(parse({"alerts"}).has_value());
    CHECK_FALSE(parse({"alerts", "set", "cpu"}).has_value());
    CHECK_FALSE(parse({"alerts", "nope"}).has_value());
}

TEST_CASE("cli: bad input is rejected with a message and a failing exit code") {
    for (const std::vector<std::string_view>& arguments :
         std::vector<std::vector<std::string_view>>{
             {"--theme", "neon"},
             {"--interval-ms", "fast"},
             {"--interval-ms", "-5"},
             {"--unknown"},
             {"completions", "klingon"},
             {"completions"},
             {"snapshot", "man"},
         }) {
        const auto cli = parse(arguments);
        REQUIRE_FALSE(cli.has_value());
        CHECK(cli.error().code != 0);
        CHECK_FALSE(cli.error().error.empty());
    }
}

TEST_CASE("cli: help and version exit successfully with their text on standard output") {
    const auto help = parse({"--help"});
    REQUIRE_FALSE(help.has_value());
    CHECK(help.error().code == 0);
    CHECK(help.error().output.contains("--interval-ms"));
    CHECK(help.error().output.contains("snapshot"));

    const auto version = parse({"--version"});
    REQUIRE_FALSE(version.has_value());
    CHECK(version.error().code == 0);
    CHECK(version.error().output.contains("borbaterminal " + std::string(borba::app::version())));
}

TEST_CASE("cli: every documented option is accepted by the parser") {
    for (const OptionSpec& option : global_options()) {
        if (!option.value_name.empty()) {
            continue;
        }
        CHECK(parse({std::string_view(std::string("--") + std::string(option.long_name))})
                  .has_value());
    }
}

TEST_CASE("cli: completion scripts name the program and its options") {
    for (const Shell shell : {Shell::Bash, Shell::Zsh, Shell::Fish}) {
        const std::string script = completion_script(shell);
        CHECK(script.contains("borbaterminal"));
        CHECK(script.contains("interval-ms"));
        CHECK(script.contains("completions"));
        CHECK(script.contains("snapshot"));
    }
    CHECK(completion_script(Shell::Bash).contains("complete -F _borbaterminal borbaterminal"));
    CHECK(completion_script(Shell::Zsh).starts_with("#compdef borbaterminal"));
}

TEST_CASE("cli: the manual page is roff with the options and commands") {
    const std::string page = man_page("4.0.0");
    CHECK(page.contains(".TH borbaterminal 1"));
    CHECK(page.contains("interval"));
    CHECK(page.contains("completions"));
    CHECK(page.contains("4.0.0"));
}

} // namespace
} // namespace borba::app
