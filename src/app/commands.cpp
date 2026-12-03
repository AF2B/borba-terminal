#include "borba/app/commands.hpp"

#include <ostream>
#include <utility>

#include "borba/app/overloaded.hpp"
#include "borba/app/recording.hpp"
#include "borba/app/snapshot.hpp"
#include "borba/app/version.hpp"

namespace borba::app {

namespace {

constexpr int EXIT_OK = 0;
constexpr int EXIT_FAILED = 1;
constexpr std::string_view NEEDS_TERMINAL =
    "needs an interactive terminal: standard output is not a terminal";

CommandLines command_lines_for(bool with_commands) noexcept {
    return with_commands ? CommandLines::Include : CommandLines::Omit;
}

int fail(std::ostream& err, std::string_view message) {
    err << BINARY_NAME << ": " << message << '\n';
    return EXIT_FAILED;
}

int finish(std::ostream& err, const std::expected<void, RunError>& result) {
    return result.has_value() ? EXIT_OK : fail(err, result.error().message);
}

} // namespace

std::expected<Settings, ConfigError> load_settings(const Cli& cli, const Environment& environment) {
    const auto view_of = [](const std::optional<std::string>& value) {
        return value.has_value() ? std::optional<std::string_view>(*value) : std::nullopt;
    };
    const std::optional<std::string> path =
        cli.config.has_value()
            ? cli.config
            : default_path(view_of(environment.xdg_config_home), view_of(environment.home));

    FileConfig file;
    if (path.has_value()) {
        auto loaded = load_config(*path);
        if (!loaded.has_value()) {
            return std::unexpected(loaded.error());
        }
        file = *loaded;
    }
    return resolve_settings(file, cli.overrides);
}

int run_command(
    const Cli& cli,
    const Environment& environment,
    std::ostream& out,
    std::ostream& err,
    const InteractiveRunner& interactive) {
    // These two need neither the configuration file nor the machine.
    if (const auto* completions = std::get_if<subcommand::Completions>(&cli.command)) {
        out << completion_script(completions->shell);
        return EXIT_OK;
    }
    if (std::holds_alternative<subcommand::Man>(cli.command)) {
        out << man_page(version());
        return EXIT_OK;
    }

    const auto settings = load_settings(cli, environment);
    if (!settings.has_value()) {
        return fail(err, describe(settings.error()));
    }

    return std::visit(
        Overloaded{
            [&](const subcommand::Snapshot& snapshot) {
                const auto json = capture(*settings, command_lines_for(snapshot.with_commands));
                if (!json.has_value()) {
                    return fail(err, sources::describe(json.error()));
                }
                out << json->render() << '\n';
                return EXIT_OK;
            },
            [&](const subcommand::Record& record_command) {
                const auto done = record(
                    *settings,
                    record_command.file,
                    record_command.samples,
                    command_lines_for(record_command.with_commands));
                if (!done.has_value()) {
                    return fail(err, describe(done.error()));
                }
                err << "recorded " << record_command.samples << " samples to "
                    << record_command.file << '\n';
                return EXIT_OK;
            },
            [&](const subcommand::Replay& replay) {
                auto models = load_recording(replay.file, settings->history_len);
                if (!models.has_value()) {
                    return fail(err, describe(models.error()));
                }
                return finish(err, interactive.replay(*settings, std::move(*models)));
            },
            [&](const subcommand::Top& /*top*/) {
                if (!interactive.stdout_is_terminal) {
                    return fail(err, NEEDS_TERMINAL);
                }
                return finish(err, interactive.live(*settings));
            },
            // Printed above, before the settings were read.
            [](const subcommand::Completions& /*completions*/) { return EXIT_OK; },
            [](const subcommand::Man& /*man*/) { return EXIT_OK; },
        },
        cli.command);
}

} // namespace borba::app
