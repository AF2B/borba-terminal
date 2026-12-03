#include "borba/app/config.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <functional>
#include <utility>

#include <toml++/toml.hpp>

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
constexpr std::uint64_t MIN_ALERT_TEMPERATURE = 30;
constexpr std::uint64_t MAX_ALERT_TEMPERATURE = 120;
constexpr std::string_view CONFIG_DIR = "borba-terminal";
constexpr std::string_view CONFIG_FILE = "config.toml";
constexpr std::string_view USER_CONFIG_DIR = ".config";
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
         }) {
        if (failure.has_value()) {
            return std::unexpected(*failure);
        }
    }
    if (const auto unknown = reader.unknown_key()) {
        return std::unexpected(*unknown);
    }
    return alerts;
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

std::expected<tui::AlertThresholds, ConfigError>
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
        MIN_ALERT_TEMPERATURE,
        MAX_ALERT_TEMPERATURE);
    if (!cpu.has_value()) {
        return std::unexpected(cpu.error());
    }
    if (!memory.has_value()) {
        return std::unexpected(memory.error());
    }
    if (!swap.has_value()) {
        return std::unexpected(swap.error());
    }
    if (!pressure.has_value()) {
        return std::unexpected(pressure.error());
    }
    if (!temperature.has_value()) {
        return std::unexpected(temperature.error());
    }
    return tui::AlertThresholds::from_percent(
        *cpu, *memory, *swap, *pressure, static_cast<std::int32_t>(*temperature));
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
    };
}

} // namespace borba::app
