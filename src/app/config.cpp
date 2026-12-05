#include "borba/app/config.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <functional>
#include <sstream>
#include <utility>

#include <toml++/toml.hpp>

#include "borba/app/private_file.hpp"
#include "borba/sources/files.hpp"

namespace borba::app {

namespace {

constexpr std::uint64_t DEFAULT_INTERVAL_MS = 1'000;
constexpr std::uint64_t MIN_INTERVAL_MS = 200;
constexpr std::uint64_t MAX_INTERVAL_MS = 10'000;
constexpr std::uint64_t DEFAULT_HISTORY = 60;
constexpr std::uint64_t MIN_HISTORY = 8;
constexpr std::uint64_t MAX_HISTORY = 600;
constexpr std::uint64_t DEFAULT_ALERT_CPU_PERCENT = 90;
constexpr std::uint64_t DEFAULT_ALERT_MEMORY_PERCENT = 90;
constexpr std::uint64_t DEFAULT_ALERT_SWAP_PERCENT = 90;
constexpr std::uint64_t DEFAULT_ALERT_PRESSURE_PERCENT = 20;
constexpr std::uint64_t DEFAULT_ALERT_TEMPERATURE = 85;
constexpr std::uint64_t MIN_PERCENT = 1;
constexpr std::uint64_t MAX_PERCENT = 100;
constexpr std::string_view CONFIG_DIR = "borba-terminal";
constexpr std::string_view CONFIG_FILE = "config.toml";
constexpr std::string_view USER_CONFIG_DIR = ".config";
constexpr std::string_view USER_STATE_DIR = ".local/state";
constexpr std::string_view SETTINGS_FILE = "settings.toml";
constexpr std::string_view THEME_BORBA = "borba";
constexpr std::string_view THEME_ANSI = "ansi";

using Parsed = std::expected<FileConfig, ConfigError>;

ConfigError parse_failure(std::string_view path, std::string message) {
    return config_error::Parse{std::string(path), std::move(message)};
}

std::string where(const toml::source_region& source) {
    return std::format("line {}, column {}", source.begin.line, source.begin.column);
}

/// Reads typed keys out of one table and rejects keys it was not told about.
class TableReader {
public:
    TableReader(const toml::table& table, std::string_view path, std::string prefix)
        : table_(table)
        , path_(path)
        , prefix_(std::move(prefix)) {}

    [[nodiscard]] std::expected<std::optional<std::uint64_t>, ConfigError>
    unsigned_number(std::string_view key) {
        known_.push_back(key);
        const toml::node* node = table_.get().get(key);
        if (node == nullptr) {
            return std::optional<std::uint64_t>{};
        }
        const toml::value<std::int64_t>* integer = node->as_integer();
        if (integer == nullptr || integer->get() < 0) {
            return std::unexpected(wrong_type(key, *node, "a non-negative integer"));
        }
        return std::optional<std::uint64_t>{static_cast<std::uint64_t>(integer->get())};
    }

    [[nodiscard]] std::expected<std::optional<bool>, ConfigError> boolean(std::string_view key) {
        known_.push_back(key);
        const toml::node* node = table_.get().get(key);
        if (node == nullptr) {
            return std::optional<bool>{};
        }
        const toml::value<bool>* flag = node->as_boolean();
        if (flag == nullptr) {
            return std::unexpected(wrong_type(key, *node, "true or false"));
        }
        return std::optional<bool>{flag->get()};
    }

    [[nodiscard]] std::expected<std::optional<std::string>, ConfigError>
    text(std::string_view key) {
        known_.push_back(key);
        const toml::node* node = table_.get().get(key);
        if (node == nullptr) {
            return std::optional<std::string>{};
        }
        const toml::value<std::string>* value = node->as_string();
        if (value == nullptr) {
            return std::unexpected(wrong_type(key, *node, "text"));
        }
        return std::optional<std::string>{value->get()};
    }

    [[nodiscard]] std::expected<std::optional<ThemeName>, ConfigError> theme(std::string_view key) {
        known_.push_back(key);
        const toml::node* node = table_.get().get(key);
        if (node == nullptr) {
            return std::optional<ThemeName>{};
        }
        const toml::value<std::string>* text = node->as_string();
        const std::string_view value =
            text == nullptr ? std::string_view{} : std::string_view(text->get());
        if (value == THEME_BORBA) {
            return std::optional<ThemeName>{ThemeName::Borba};
        }
        if (value == THEME_ANSI) {
            return std::optional<ThemeName>{ThemeName::Ansi};
        }
        return std::unexpected(wrong_type(key, *node, R"("borba" or "ansi")"));
    }

    [[nodiscard]] std::expected<std::optional<std::vector<std::string>>, ConfigError>
    string_list(std::string_view key) {
        known_.push_back(key);
        const toml::node* node = table_.get().get(key);
        if (node == nullptr) {
            return std::optional<std::vector<std::string>>{};
        }
        const toml::array* array = node->as_array();
        if (array == nullptr) {
            return std::unexpected(wrong_type(key, *node, "a list of strings"));
        }
        std::vector<std::string> words;
        words.reserve(array->size());
        for (const toml::node& item : *array) {
            const toml::value<std::string>* text = item.as_string();
            if (text == nullptr) {
                return std::unexpected(wrong_type(key, item, "a list of strings"));
            }
            words.push_back(text->get());
        }
        return std::optional<std::vector<std::string>>{std::move(words)};
    }

    [[nodiscard]] const toml::table* subtable(std::string_view key) {
        known_.push_back(key);
        const toml::node* node = table_.get().get(key);
        return node == nullptr ? nullptr : node->as_table();
    }

    [[nodiscard]] bool has(std::string_view key) const {
        return table_.get().contains(key);
    }

    /// Fails on the first key that no accessor asked about.
    [[nodiscard]] std::optional<ConfigError> unknown_key() const {
        for (const auto& [key, node] : table_.get()) {
            const std::string_view name = key.str();
            if (std::ranges::find(known_, name) == known_.end()) {
                return parse_failure(
                    path_,
                    std::format("unknown key `{}{}` at {}", prefix_, name, where(node.source())));
            }
        }
        return std::nullopt;
    }

private:
    [[nodiscard]] ConfigError
    wrong_type(std::string_view key, const toml::node& node, std::string_view expected) const {
        return parse_failure(
            path_,
            std::format("`{}{}` must be {} at {}", prefix_, key, expected, where(node.source())));
    }

    std::reference_wrapper<const toml::table> table_;
    std::string_view path_;
    std::string prefix_;
    std::vector<std::string_view> known_;
};

std::expected<AlertsFile, ConfigError>
read_alerts(const toml::table& table, std::string_view path) {
    TableReader reader(table, path, "alerts.");
    AlertsFile alerts;
    const auto read = [&reader](
                          std::optional<std::uint64_t>& target,
                          std::string_view key) -> std::optional<ConfigError> {
        auto value = reader.unsigned_number(key);
        if (!value.has_value()) {
            return value.error();
        }
        target = *value;
        return std::nullopt;
    };
    for (const auto& failure : {
             read(alerts.cpu_percent, "cpu_percent"),
             read(alerts.memory_percent, "memory_percent"),
             read(alerts.swap_percent, "swap_percent"),
             read(alerts.pressure_percent, "pressure_percent"),
             read(alerts.temperature_celsius, "temperature_celsius"),
             read(alerts.sustain_seconds, "sustain_seconds"),
             read(alerts.cooldown_seconds, "cooldown_seconds"),
         }) {
        if (failure.has_value()) {
            return std::unexpected(*failure);
        }
    }
    const auto notify = reader.boolean("notify");
    if (!notify.has_value()) {
        return std::unexpected(notify.error());
    }
    alerts.notify = *notify;
    const auto command = reader.string_list("on_alert");
    if (!command.has_value()) {
        return std::unexpected(command.error());
    }
    alerts.on_alert = *command;
    if (const auto unknown = reader.unknown_key()) {
        return std::unexpected(*unknown);
    }
    return alerts;
}

std::expected<RecorderFile, ConfigError>
read_recorder(const toml::table& table, std::string_view path) {
    TableReader reader(table, path, "recorder.");
    RecorderFile recorder;
    const auto enabled = reader.boolean("enabled");
    const auto window = reader.unsigned_number("window_seconds");
    const auto megabytes = reader.unsigned_number("max_megabytes");
    const auto top = reader.unsigned_number("top_processes");
    const auto mode_text = reader.text("mode");
    if (!enabled.has_value()) {
        return std::unexpected(enabled.error());
    }
    if (!window.has_value()) {
        return std::unexpected(window.error());
    }
    if (!megabytes.has_value()) {
        return std::unexpected(megabytes.error());
    }
    if (!top.has_value()) {
        return std::unexpected(top.error());
    }
    if (!mode_text.has_value()) {
        return std::unexpected(mode_text.error());
    }
    if (const auto unknown = reader.unknown_key()) {
        return std::unexpected(*unknown);
    }
    recorder.enabled = *enabled;
    recorder.window_seconds = *window;
    recorder.max_megabytes = *megabytes;
    recorder.top_processes = *top;
    if (mode_text->has_value()) {
        recorder.mode = tui::recorder_mode_from_name(**mode_text);
        if (!recorder.mode.has_value()) {
            return std::unexpected(
                parse_failure(path, R"(`recorder.mode` must be "rolling" or "permanent")"));
        }
    }
    return recorder;
}

std::expected<std::uint64_t, ConfigError>
within(std::string_view field, std::uint64_t value, std::uint64_t min, std::uint64_t max) {
    if (value >= min && value <= max) {
        return value;
    }
    return std::unexpected(
        ConfigError{config_error::OutOfRange{std::string(field), value, min, max}});
}

std::expected<std::uint32_t, ConfigError>
percent(std::string_view field, const std::optional<std::uint64_t>& value, std::uint64_t fallback) {
    const auto checked = within(field, value.value_or(fallback), MIN_PERCENT, MAX_PERCENT);
    if (!checked.has_value()) {
        return std::unexpected(checked.error());
    }
    return static_cast<std::uint32_t>(*checked);
}

std::expected<tui::AlertSettings, ConfigError>
resolve_alerts(const std::optional<AlertsFile>& file) {
    const AlertsFile none;
    const AlertsFile& alerts = file.has_value() ? *file : none;

    const auto cpu = percent("alerts.cpu_percent", alerts.cpu_percent, DEFAULT_ALERT_CPU_PERCENT);
    const auto memory =
        percent("alerts.memory_percent", alerts.memory_percent, DEFAULT_ALERT_MEMORY_PERCENT);
    const auto swap =
        percent("alerts.swap_percent", alerts.swap_percent, DEFAULT_ALERT_SWAP_PERCENT);
    const auto pressure =
        percent("alerts.pressure_percent", alerts.pressure_percent, DEFAULT_ALERT_PRESSURE_PERCENT);
    const auto temperature = within(
        "alerts.temperature_celsius",
        alerts.temperature_celsius.value_or(DEFAULT_ALERT_TEMPERATURE),
        static_cast<std::uint64_t>(tui::MIN_ALERT_TEMPERATURE),
        static_cast<std::uint64_t>(tui::MAX_ALERT_TEMPERATURE));
    const auto sustain = within(
        "alerts.sustain_seconds",
        alerts.sustain_seconds.value_or(tui::DEFAULT_SUSTAIN_SECONDS),
        0,
        tui::MAX_SUSTAIN_SECONDS);
    const auto cooldown = within(
        "alerts.cooldown_seconds",
        alerts.cooldown_seconds.value_or(tui::DEFAULT_COOLDOWN_SECONDS),
        0,
        tui::MAX_COOLDOWN_SECONDS);
    for (const auto* checked : {&cpu, &memory, &swap, &pressure}) {
        if (!checked->has_value()) {
            return std::unexpected(checked->error());
        }
    }
    for (const auto* checked : {&temperature, &sustain, &cooldown}) {
        if (!checked->has_value()) {
            return std::unexpected(checked->error());
        }
    }
    return tui::AlertSettings{
        .thresholds = tui::AlertThresholds::from_percent(
            *cpu, *memory, *swap, *pressure, static_cast<std::int32_t>(*temperature)),
        .sustain_seconds = static_cast<std::uint32_t>(*sustain),
        .cooldown_seconds = static_cast<std::uint32_t>(*cooldown),
        .notify = alerts.notify.value_or(false),
        .command = alerts.on_alert.value_or(std::vector<std::string>{}),
    };
}

std::expected<tui::RecorderSettings, ConfigError>
resolve_recorder(const std::optional<RecorderFile>& file) {
    const RecorderFile none;
    const RecorderFile& recorder = file.has_value() ? *file : none;
    const auto window = within(
        "recorder.window_seconds",
        recorder.window_seconds.value_or(tui::DEFAULT_WINDOW_SECONDS),
        tui::MIN_WINDOW_SECONDS,
        tui::MAX_WINDOW_SECONDS);
    const auto megabytes = within(
        "recorder.max_megabytes",
        recorder.max_megabytes.value_or(tui::DEFAULT_RECORDING_MEGABYTES),
        tui::MIN_RECORDING_MEGABYTES,
        tui::MAX_RECORDING_MEGABYTES);
    const auto top = within(
        "recorder.top_processes",
        recorder.top_processes.value_or(tui::DEFAULT_KEPT_PROCESSES),
        tui::MIN_KEPT_PROCESSES,
        tui::MAX_KEPT_PROCESSES);
    for (const auto* checked : {&window, &megabytes, &top}) {
        if (!checked->has_value()) {
            return std::unexpected(checked->error());
        }
    }
    return tui::RecorderSettings{
        .enabled = recorder.enabled.value_or(false),
        .mode = recorder.mode.value_or(tui::RecorderMode::Rolling),
        .window_seconds = static_cast<std::uint32_t>(*window),
        .max_megabytes = static_cast<std::uint32_t>(*megabytes),
        .kept_processes = static_cast<std::uint32_t>(*top),
    };
}

tui::ThemeKind kind_of(ThemeName name) noexcept {
    switch (name) {
    case ThemeName::Borba:
        return tui::ThemeKind::Borba;
    case ThemeName::Ansi:
        return tui::ThemeKind::Ansi;
    }
    std::unreachable();
}

} // namespace

tui::UiConfig Settings::ui() const {
    return tui::UiConfig{
        .theme = theme,
        .tree = tree,
        .show_package = show_package,
        .history_len = history_len,
        .alerts = alerts,
    };
}

std::string describe(const ConfigError& error) {
    struct Describer {
        std::string operator()(const config_error::Read& read) const {
            return std::format("cannot read {}: {}", read.path, read.failure.message());
        }
        std::string operator()(const config_error::Parse& parse) const {
            return std::format("invalid {}: {}", parse.path, parse.message);
        }
        std::string operator()(const config_error::OutOfRange& range) const {
            return std::format(
                "{} = {} is outside {}..={}", range.field, range.value, range.min, range.max);
        }
    };
    return std::visit(Describer{}, error);
}

std::optional<std::string> default_path(
    std::optional<std::string_view> xdg_config_home, std::optional<std::string_view> home) {
    const auto usable = [](const std::optional<std::string_view>& value) {
        return value.has_value() && !value->empty();
    };
    const std::optional<std::filesystem::path> base = [&] -> std::optional<std::filesystem::path> {
        if (xdg_config_home.has_value() && usable(xdg_config_home)) {
            return std::filesystem::path(std::string(*xdg_config_home));
        }
        if (home.has_value() && usable(home)) {
            return std::filesystem::path(std::string(*home)) / USER_CONFIG_DIR;
        }
        return std::nullopt;
    }();
    if (!base.has_value()) {
        return std::nullopt;
    }
    return (*base / CONFIG_DIR / CONFIG_FILE).string();
}

std::optional<std::string> default_state_path(
    std::optional<std::string_view> xdg_state_home, std::optional<std::string_view> home) {
    const auto usable = [](const std::optional<std::string_view>& value) {
        return value.has_value() && !value->empty();
    };
    const std::optional<std::filesystem::path> base = [&] -> std::optional<std::filesystem::path> {
        if (xdg_state_home.has_value() && usable(xdg_state_home)) {
            return std::filesystem::path(std::string(*xdg_state_home));
        }
        if (home.has_value() && usable(home)) {
            return std::filesystem::path(std::string(*home)) / USER_STATE_DIR;
        }
        return std::nullopt;
    }();
    if (!base.has_value()) {
        return std::nullopt;
    }
    return (*base / CONFIG_DIR / SETTINGS_FILE).string();
}

FileConfig merge_config(const FileConfig& base, const FileConfig& overlay) {
    const auto pick = [](const auto& lower, const auto& upper) {
        return upper.has_value() ? upper : lower;
    };
    FileConfig merged;
    merged.interval_ms = pick(base.interval_ms, overlay.interval_ms);
    merged.theme = pick(base.theme, overlay.theme);
    merged.tree = pick(base.tree, overlay.tree);
    merged.show_package = pick(base.show_package, overlay.show_package);
    merged.mouse = pick(base.mouse, overlay.mouse);
    merged.history = pick(base.history, overlay.history);
    if (base.recorder.has_value() || overlay.recorder.has_value()) {
        const RecorderFile none_recorder;
        const RecorderFile& lower = base.recorder.has_value() ? *base.recorder : none_recorder;
        const RecorderFile& upper =
            overlay.recorder.has_value() ? *overlay.recorder : none_recorder;
        RecorderFile recorder;
        recorder.enabled = pick(lower.enabled, upper.enabled);
        recorder.mode = pick(lower.mode, upper.mode);
        recorder.window_seconds = pick(lower.window_seconds, upper.window_seconds);
        recorder.max_megabytes = pick(lower.max_megabytes, upper.max_megabytes);
        recorder.top_processes = pick(lower.top_processes, upper.top_processes);
        merged.recorder = recorder;
    }
    if (!base.alerts.has_value() && !overlay.alerts.has_value()) {
        return merged;
    }
    const AlertsFile none;
    const AlertsFile& lower = base.alerts.has_value() ? *base.alerts : none;
    const AlertsFile& upper = overlay.alerts.has_value() ? *overlay.alerts : none;
    AlertsFile alerts;
    alerts.cpu_percent = pick(lower.cpu_percent, upper.cpu_percent);
    alerts.memory_percent = pick(lower.memory_percent, upper.memory_percent);
    alerts.swap_percent = pick(lower.swap_percent, upper.swap_percent);
    alerts.pressure_percent = pick(lower.pressure_percent, upper.pressure_percent);
    alerts.temperature_celsius = pick(lower.temperature_celsius, upper.temperature_celsius);
    alerts.sustain_seconds = pick(lower.sustain_seconds, upper.sustain_seconds);
    alerts.cooldown_seconds = pick(lower.cooldown_seconds, upper.cooldown_seconds);
    alerts.notify = pick(lower.notify, upper.notify);
    alerts.on_alert = pick(lower.on_alert, upper.on_alert);
    merged.alerts = alerts;
    return merged;
}

namespace {

/// Every value of `settings`, as the keys of the file.
AlertsFile alerts_file_of(const tui::AlertSettings& settings) {
    AlertsFile file;
    for (const tui::AlertField field : tui::ALL_ALERT_FIELDS) {
        put_alert_field(file, field, settings);
    }
    return file;
}

/// The `[alerts]` table of the state file.
toml::table alerts_table_of(const AlertsFile& file) {
    toml::table alerts;
    const auto put = [&alerts](std::string_view key, const std::optional<std::uint64_t>& value) {
        if (value.has_value()) {
            alerts.insert_or_assign(std::string(key), static_cast<std::int64_t>(*value));
        }
    };
    put("cpu_percent", file.cpu_percent);
    put("memory_percent", file.memory_percent);
    put("swap_percent", file.swap_percent);
    put("pressure_percent", file.pressure_percent);
    put("temperature_celsius", file.temperature_celsius);
    put("sustain_seconds", file.sustain_seconds);
    put("cooldown_seconds", file.cooldown_seconds);
    if (file.notify.has_value()) {
        alerts.insert_or_assign("notify", *file.notify);
    }
    if (file.on_alert.has_value()) {
        toml::array command;
        for (const std::string& word : *file.on_alert) {
            command.push_back(word);
        }
        alerts.insert_or_assign("on_alert", std::move(command));
    }
    return alerts;
}

/// The `[recorder]` table of the state file.
toml::table recorder_table_of(const RecorderFile& file) {
    toml::table recorder;
    const auto put = [&recorder](std::string_view key, const std::optional<std::uint64_t>& value) {
        if (value.has_value()) {
            recorder.insert_or_assign(std::string(key), static_cast<std::int64_t>(*value));
        }
    };
    if (file.enabled.has_value()) {
        recorder.insert_or_assign("enabled", *file.enabled);
    }
    if (file.mode.has_value()) {
        recorder.insert_or_assign("mode", std::string(tui::recorder_mode_name(*file.mode)));
    }
    put("window_seconds", file.window_seconds);
    put("max_megabytes", file.max_megabytes);
    put("top_processes", file.top_processes);
    return recorder;
}

/// Writes the `[alerts]` and `[recorder]` tables of `state` to `path`, replacing the file.
std::expected<void, ConfigError>
write_state_file(const std::string& path, const FileConfig& state) {
    const auto failed = [&path](int code) {
        return std::unexpected(ConfigError{config_error::Read{path, sources::IoFailure{code}}});
    };
    toml::table root;
    if (state.alerts.has_value()) {
        root.insert_or_assign("alerts", alerts_table_of(*state.alerts));
    }
    if (state.recorder.has_value()) {
        root.insert_or_assign("recorder", recorder_table_of(*state.recorder));
    }
    std::ostringstream text;
    text << "# Written by borbaterminal when settings are adjusted; it overrides config.toml.\n"
         << root << '\n';

    const std::filesystem::path target(path);
    std::error_code error;
    std::filesystem::create_directories(target.parent_path(), error);
    if (error) {
        return failed(error.value());
    }
    const std::string temporary = path + ".tmp";
    std::filesystem::remove(temporary, error);
    auto file_handle = PrivateFile::create_new(temporary);
    if (!file_handle.has_value()) {
        return failed(file_handle.error().code);
    }
    if (const auto written = file_handle->write_all(text.str()); !written.has_value()) {
        return failed(written.error().code);
    }
    std::filesystem::rename(temporary, target, error);
    if (error) {
        return failed(error.value());
    }
    return {};
}

} // namespace

void put_alert_field(AlertsFile& file, tui::AlertField field, const tui::AlertSettings& settings) {
    const auto number = tui::alert_field_number(settings, field);
    const auto widened = number.has_value() ? std::optional<std::uint64_t>(*number) : std::nullopt;
    switch (field) {
    case tui::AlertField::Cpu:
        file.cpu_percent = widened;
        break;
    case tui::AlertField::Memory:
        file.memory_percent = widened;
        break;
    case tui::AlertField::Swap:
        file.swap_percent = widened;
        break;
    case tui::AlertField::Pressure:
        file.pressure_percent = widened;
        break;
    case tui::AlertField::Temperature:
        file.temperature_celsius = widened;
        break;
    case tui::AlertField::Sustain:
        file.sustain_seconds = widened;
        break;
    case tui::AlertField::Cooldown:
        file.cooldown_seconds = widened;
        break;
    case tui::AlertField::Notify:
        file.notify = settings.notify;
        break;
    case tui::AlertField::Action:
        file.on_alert = settings.command;
        break;
    }
}

std::expected<void, ConfigError>
save_alert_settings(const std::string& path, const tui::AlertSettings& settings) {
    auto kept = load_config(path);
    if (!kept.has_value()) {
        return std::unexpected(kept.error());
    }
    kept->alerts = alerts_file_of(settings);
    return write_state_file(path, *kept);
}

std::expected<void, ConfigError>
save_recorder_settings(const std::string& path, const tui::RecorderSettings& settings) {
    auto kept = load_config(path);
    if (!kept.has_value()) {
        return std::unexpected(kept.error());
    }
    RecorderFile recorder;
    recorder.enabled = settings.enabled;
    recorder.mode = settings.mode;
    recorder.window_seconds = settings.window_seconds;
    recorder.max_megabytes = settings.max_megabytes;
    recorder.top_processes = settings.kept_processes;
    kept->recorder = recorder;
    return write_state_file(path, *kept);
}

std::expected<void, ConfigError> save_alert_field(
    const std::string& path, tui::AlertField field, const tui::AlertSettings& settings) {
    auto kept = load_config(path);
    if (!kept.has_value()) {
        return std::unexpected(kept.error());
    }
    AlertsFile alerts = kept->alerts.value_or(AlertsFile{});
    put_alert_field(alerts, field, settings);
    kept->alerts = alerts;
    return write_state_file(path, *kept);
}

std::expected<FileConfig, ConfigError> parse_config(std::string_view text, std::string_view path) {
    const toml::parse_result parsed = toml::parse(text, path);
    if (!parsed) {
        const toml::parse_error& failure = parsed.error();
        return std::unexpected(parse_failure(
            path,
            std::format(
                "{} at line {}, column {}",
                failure.description(),
                failure.source().begin.line,
                failure.source().begin.column)));
    }

    TableReader reader(parsed.table(), path, "");
    FileConfig config;
    const auto number = reader.unsigned_number("interval_ms");
    const auto theme = reader.theme("theme");
    const auto tree = reader.boolean("tree");
    const auto package = reader.boolean("show_package");
    const auto mouse = reader.boolean("mouse");
    const auto history = reader.unsigned_number("history");
    const toml::table* alerts_table = reader.subtable("alerts");
    const toml::table* recorder_table = reader.subtable("recorder");

    if (!number.has_value()) {
        return std::unexpected(number.error());
    }
    if (!theme.has_value()) {
        return std::unexpected(theme.error());
    }
    if (!tree.has_value()) {
        return std::unexpected(tree.error());
    }
    if (!package.has_value()) {
        return std::unexpected(package.error());
    }
    if (!mouse.has_value()) {
        return std::unexpected(mouse.error());
    }
    if (!history.has_value()) {
        return std::unexpected(history.error());
    }
    if (reader.has("alerts") && alerts_table == nullptr) {
        return std::unexpected(parse_failure(path, "`alerts` must be a table"));
    }
    if (reader.has("recorder") && recorder_table == nullptr) {
        return std::unexpected(parse_failure(path, "`recorder` must be a table"));
    }
    if (const auto unknown = reader.unknown_key()) {
        return std::unexpected(*unknown);
    }
    config.interval_ms = *number;
    config.theme = *theme;
    config.tree = *tree;
    config.show_package = *package;
    config.mouse = *mouse;
    config.history = *history;
    if (alerts_table != nullptr) {
        auto alerts = read_alerts(*alerts_table, path);
        if (!alerts.has_value()) {
            return std::unexpected(alerts.error());
        }
        config.alerts = *alerts;
    }
    if (recorder_table != nullptr) {
        auto recorder = read_recorder(*recorder_table, path);
        if (!recorder.has_value()) {
            return std::unexpected(recorder.error());
        }
        config.recorder = *recorder;
    }
    return config;
}

std::expected<FileConfig, ConfigError> load_config(const std::string& path) {
    const auto text = sources::read_text(path);
    if (!text.has_value()) {
        if (text.error().is_not_found()) {
            return FileConfig{};
        }
        return std::unexpected(ConfigError{config_error::Read{path, text.error()}});
    }
    return parse_config(*text, path);
}

std::expected<FileConfig, ConfigError> load_required_config(const std::string& path) {
    const auto text = sources::read_text(path);
    if (!text.has_value()) {
        return std::unexpected(ConfigError{config_error::Read{path, text.error()}});
    }
    return parse_config(*text, path);
}

std::expected<Settings, ConfigError>
resolve_settings(const FileConfig& file, const Overrides& overrides) {
    const auto interval_ms = within(
        "interval_ms",
        overrides.interval_ms.or_else([&file] { return file.interval_ms; })
            .value_or(DEFAULT_INTERVAL_MS),
        MIN_INTERVAL_MS,
        MAX_INTERVAL_MS);
    if (!interval_ms.has_value()) {
        return std::unexpected(interval_ms.error());
    }
    const auto history =
        within("history", file.history.value_or(DEFAULT_HISTORY), MIN_HISTORY, MAX_HISTORY);
    if (!history.has_value()) {
        return std::unexpected(history.error());
    }
    const auto alerts = resolve_alerts(file.alerts);
    if (!alerts.has_value()) {
        return std::unexpected(alerts.error());
    }
    const auto recorder = resolve_recorder(file.recorder);
    if (!recorder.has_value()) {
        return std::unexpected(recorder.error());
    }

    const std::optional<ThemeName> theme = overrides.theme.or_else([&file] { return file.theme; });
    return Settings{
        .interval =
            std::chrono::milliseconds(static_cast<std::chrono::milliseconds::rep>(*interval_ms)),
        .theme = theme.has_value() ? kind_of(*theme) : tui::ThemeKind::Borba,
        .tree = overrides.tree || file.tree.value_or(false),
        .show_package = !overrides.hide_package && file.show_package.value_or(true),
        .mouse = !overrides.no_mouse && file.mouse.value_or(true),
        .history_len = static_cast<std::size_t>(*history),
        .alerts = *alerts,
        .recorder = *recorder,
        .state_file = std::nullopt,
    };
}

} // namespace borba::app
