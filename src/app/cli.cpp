#include "borba/app/cli.hpp"

#include <sstream>
#include <utility>

#include <CLI/CLI.hpp>

#include "borba/app/version.hpp"

namespace borba::app {

namespace {

constexpr std::string_view DESCRIPTION =
    "Native Linux task manager for the terminal, made for Arch and Arch-based distributions.";
constexpr std::string_view SUBCOMMAND_REQUIRED_FILE = "FILE";
constexpr std::size_t MAX_SUBCOMMANDS = 1;
constexpr std::uint32_t MIN_RECORDED_SAMPLES = 1;
constexpr std::string_view THEME_BORBA = "borba";
constexpr std::string_view THEME_ANSI = "ansi";
constexpr std::string_view SHELL_BASH = "bash";
constexpr std::string_view SHELL_ZSH = "zsh";
constexpr std::string_view SHELL_FISH = "fish";

std::optional<ThemeName> theme_of(std::string_view name) {
    if (name == THEME_BORBA) {
        return ThemeName::Borba;
    }
    if (name == THEME_ANSI) {
        return ThemeName::Ansi;
    }
    return std::nullopt;
}

std::optional<Shell> shell_of(std::string_view name) {
    if (name == SHELL_BASH) {
        return Shell::Bash;
    }
    if (name == SHELL_ZSH) {
        return Shell::Zsh;
    }
    if (name == SHELL_FISH) {
        return Shell::Fish;
    }
    return std::nullopt;
}

} // namespace

std::expected<Cli, CliExit> parse_cli(std::span<const std::string_view> arguments) {
    CLI::App app{std::string(DESCRIPTION), std::string(BINARY_NAME)};
    app.set_version_flag("-V,--version", std::string(BINARY_NAME) + " " + std::string(version()));
    app.require_subcommand(0, MAX_SUBCOMMANDS);

    std::string config;
    std::optional<std::uint64_t> interval_ms;
    std::string theme;
    bool tree = false;
    bool no_package = false;
    bool no_mouse = false;
    app.add_option("--config", config, "Configuration file")->type_name("PATH");
    app.add_option("-i,--interval-ms", interval_ms, "Time between samples, in milliseconds")
        ->type_name("MS");
    app.add_option("--theme", theme, "Palette: the Borba truecolor palette or the 16 colors")
        ->check(CLI::IsMember({std::string(THEME_BORBA), std::string(THEME_ANSI)}));
    app.add_flag("-t,--tree", tree, "Start with processes arranged as a tree");
    app.add_flag("--no-package", no_package, "Hide the column that names the owning package");
    app.add_flag("--no-mouse", no_mouse, "Leave the mouse to the terminal");

    const CLI::App* top = app.add_subcommand("top", "Open the live screen (the default)");
    CLI::App* snapshot = app.add_subcommand("snapshot", "Take one sample, print it as JSON");
    bool snapshot_commands = false;
    snapshot->add_flag("--with-commands", snapshot_commands, "Include full command lines");

    CLI::App* record = app.add_subcommand("record", "Record samples to a new file (JSON Lines)");
    std::string record_file;
    std::uint32_t samples = DEFAULT_RECORDED_SAMPLES;
    bool record_commands = false;
    record->add_option("file", record_file, "File to create; it must not exist")
        ->required()
        ->type_name(std::string(SUBCOMMAND_REQUIRED_FILE));
    record->add_option("-n,--samples", samples, "How many samples to record")
        ->check(CLI::Range(MIN_RECORDED_SAMPLES, MAX_RECORDED_SAMPLES));
    record->add_flag("--with-commands", record_commands, "Include full command lines");

    CLI::App* replay = app.add_subcommand("replay", "Open the screen over a recording");
    std::string replay_file;
    replay->add_option("file", replay_file, "Recording made by `record`")
        ->required()
        ->type_name(std::string(SUBCOMMAND_REQUIRED_FILE));

    CLI::App* alerts = app.add_subcommand("alerts", "Show or change the alert settings");
    alerts->require_subcommand(1, 1);
    const CLI::App* alerts_show =
        alerts->add_subcommand("show", "Print the alert settings in force");
    CLI::App* alerts_set = alerts->add_subcommand("set", "Change one alert setting and keep it");
    std::string alert_key;
    std::string alert_value;
    alerts_set
        ->add_option(
            "key",
            alert_key,
            "cpu, memory, swap, pressure, temperature, sustain, cooldown, notify or command")
        ->required();
    alerts_set->add_option("value", alert_value, "The new value; quote it when it has spaces")
        ->required();

    CLI::App* completions = app.add_subcommand("completions", "Print a shell completion script");
    std::string shell_name;
    completions->add_option("shell", shell_name, "Shell to generate the script for")
        ->required()
        ->check(
            CLI::IsMember(
                {std::string(SHELL_BASH), std::string(SHELL_ZSH), std::string(SHELL_FISH)}));

    const CLI::App* man = app.add_subcommand("man", "Print the manual page (roff)");

    std::vector<std::string> storage;
    storage.reserve(arguments.size() + 1);
    storage.emplace_back(BINARY_NAME);
    for (const std::string_view argument : arguments) {
        storage.emplace_back(argument);
    }
    std::vector<const char*> pointers;
    pointers.reserve(storage.size());
    for (const std::string& item : storage) {
        pointers.push_back(item.c_str());
    }

    try {
        app.parse(static_cast<int>(pointers.size()), pointers.data());
    } catch (const CLI::ParseError& failure) {
        std::ostringstream out;
        std::ostringstream err;
        const int code = app.exit(failure, out, err);
        return std::unexpected(CliExit{code, out.str(), err.str()});
    }

    Subcommand command = subcommand::Top{};
    if (top->parsed()) {
        command = subcommand::Top{};
    } else if (snapshot->parsed()) {
        command = subcommand::Snapshot{snapshot_commands};
    } else if (record->parsed()) {
        command = subcommand::Record{record_file, samples, record_commands};
    } else if (replay->parsed()) {
        command = subcommand::Replay{replay_file};
    } else if (alerts->parsed()) {
        if (alerts_show->parsed()) {
            command = subcommand::AlertsShow{};
        } else if (alerts_set->parsed()) {
            command = subcommand::AlertsSet{alert_key, alert_value};
        }
    } else if (completions->parsed()) {
        const std::optional<Shell> shell = shell_of(shell_name);
        if (!shell.has_value()) {
            return std::unexpected(CliExit{1, "", "unknown shell: " + shell_name + "\n"});
        }
        command = subcommand::Completions{*shell};
    } else if (man->parsed()) {
        command = subcommand::Man{};
    }

    Overrides overrides;
    overrides.interval_ms = interval_ms;
    overrides.theme = theme_of(theme);
    overrides.tree = tree;
    overrides.hide_package = no_package;
    overrides.no_mouse = no_mouse;
    return Cli{
        .config = config.empty() ? std::nullopt : std::optional<std::string>(config),
        .overrides = overrides,
        .command = std::move(command),
    };
}

} // namespace borba::app
