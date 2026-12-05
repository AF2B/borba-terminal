#include "borba/app/commands.hpp"

#include <format>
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

/// One line per alert setting: its name on the command line, then its value.
std::string alert_settings_text(const tui::AlertSettings& alerts) {
    std::string text;
    for (const tui::AlertField field : tui::ALL_ALERT_FIELDS) {
        std::string value = tui::alert_field_text(alerts, field);
        if (value.empty()) {
            value = "(none)";
        } else if (!tui::alert_field_unit(field).empty()) {
            value += ' ';
            value += tui::alert_field_unit(field);
        }
        text += std::format("{:<12} {}\n", tui::alert_field_key(field), value);
    }
    return text;
}

/// Changes one alert setting, checks it like the screen does, and keeps it for the next run.
int change_alert(
    const Settings& settings,
    const subcommand::AlertsSet& request,
    std::ostream& out,
    std::ostream& err) {
    const std::optional<tui::AlertField> field = tui::alert_field_from_key(request.key);
    if (!field.has_value()) {
        std::string keys;
        for (const tui::AlertField known : tui::ALL_ALERT_FIELDS) {
            keys += keys.empty() ? "" : ", ";
            keys += tui::alert_field_key(known);
        }
        return fail(err, "unknown setting `" + request.key + "`; use one of: " + keys);
    }
    tui::AlertSettings changed = settings.alerts;
    if (const auto set = tui::set_alert_field(changed, *field, request.value); !set.has_value()) {
        return fail(err, set.error());
    }
    if (!settings.state_file.has_value()) {
        return fail(err, "nowhere to keep the setting: HOME is not set");
    }
    if (const auto saved = save_alert_field(*settings.state_file, *field, changed);
        !saved.has_value()) {
        return fail(err, describe(saved.error()));
    }
    out << tui::alert_field_key(*field) << " set to " << tui::alert_field_text(changed, *field)
        << " (kept in " << *settings.state_file << ")\n";
    return EXIT_OK;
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
        // A file named on the command line must exist; the default one may be missing.
        auto loaded = cli.config.has_value() ? load_required_config(*path) : load_config(*path);
        if (!loaded.has_value()) {
            return std::unexpected(loaded.error());
        }
        file = *loaded;
    }

    // What was adjusted on screen lies over the hand-written file, key by key.
    const std::optional<std::string> state_path =
        default_state_path(view_of(environment.xdg_state_home), view_of(environment.home));
    if (state_path.has_value()) {
        auto adjusted = load_config(*state_path);
        if (!adjusted.has_value()) {
            return std::unexpected(adjusted.error());
        }
        file = merge_config(file, *adjusted);
    }
    auto settings = resolve_settings(file, cli.overrides);
    if (settings.has_value()) {
        settings->state_file = state_path;
    }
    return settings;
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
            [&](const subcommand::AlertsShow& /*show*/) {
                out << alert_settings_text(settings->alerts);
                if (settings->state_file.has_value()) {
                    out << "\nadjustments are kept in " << *settings->state_file << '\n';
                }
                return EXIT_OK;
            },
            [&](const subcommand::AlertsSet& set) {
                return change_alert(*settings, set, out, err);
            },
            // Printed above, before the settings were read.
            [](const subcommand::Completions& /*completions*/) { return EXIT_OK; },
            [](const subcommand::Man& /*man*/) { return EXIT_OK; },
        },
        cli.command);
}

} // namespace borba::app
