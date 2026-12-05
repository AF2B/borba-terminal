#include "features/apps/desktop.hpp"

#include <algorithm>
#include <array>

#include "borba/core/text.hpp"

#include "features/cgroups/cgroup.hpp"

namespace borba::core {

namespace {

constexpr std::string_view MAIN_GROUP = "[Desktop Entry]";
constexpr char KEY_VALUE_SEPARATOR = '=';
constexpr std::string_view TYPE_KEY = "Type";
constexpr std::string_view APPLICATION_TYPE = "Application";
constexpr std::string_view NAME_KEY = "Name";
constexpr std::string_view EXEC_KEY = "Exec";
constexpr std::string_view WM_CLASS_KEY = "StartupWMClass";
constexpr std::string_view NO_DISPLAY_KEY = "NoDisplay";
constexpr std::string_view HIDDEN_KEY = "Hidden";
constexpr std::string_view TRUE_VALUE = "true";
constexpr std::string_view UNIT_PREFIX = "app-";
constexpr std::string_view SERVICE_SUFFIX = ".service";
constexpr std::string_view SCOPE_SUFFIX = ".scope";
constexpr char INSTANCE_SEPARATOR = '@';
constexpr char NUMBER_SEPARATOR = '-';
constexpr std::string_view DESKTOP_ENVIRONMENT_PREFIX = "gnome-";
constexpr std::string_view ENV_COMMAND = "env";
constexpr std::string_view PYTHON_PREFIX = "python";
/// Programs that run other programs: a menu entry that starts one of them says nothing about
/// what any process of that program is, so they never name an application.
constexpr std::array<std::string_view, 21> GENERIC_PROGRAMS = {
    "sh",   "bash",   "zsh",    "fish", "dash",     "flatpak",  "snap",
    "java", "node",   "nodejs", "deno", "electron", "wine",     "wine64",
    "mono", "dotnet", "ruby",   "perl", "php",      "xdg-open", "gtk-launch"};

/// The file name of a path, without any directory.
std::string_view file_name_of(std::string_view path) {
    const std::size_t slash = path.rfind('/');
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

/// Whether a word of `Exec=` sets an environment variable (`GDK_BACKEND=x11`).
bool is_assignment(std::string_view word) {
    const std::size_t equals = word.find('=');
    return equals != std::string_view::npos && equals > 0 && word.find('/') > equals;
}

/// The next word of an `Exec=` line; a word in double quotes may hold spaces.
std::optional<std::string_view> next_word(std::string_view& rest) {
    rest = trim_start(rest);
    if (rest.empty()) {
        return std::nullopt;
    }
    constexpr char QUOTE = '"';
    if (rest.front() == QUOTE) {
        const std::size_t close = rest.find(QUOTE, 1);
        const std::size_t end = close == std::string_view::npos ? rest.size() : close;
        const std::string_view word = rest.substr(1, end - 1);
        rest.remove_prefix(std::min(end + 1, rest.size()));
        return word;
    }
    const std::size_t end = rest.find_first_of(" \t");
    const std::string_view word = rest.substr(0, end);
    rest.remove_prefix(end == std::string_view::npos ? rest.size() : end);
    return word;
}

/// Whether a program is a shell, an interpreter or a runtime, which runs many unrelated things.
bool is_generic_program(std::string_view program) noexcept {
    if (program.starts_with(PYTHON_PREFIX)) {
        // `python`, `python3`, `python3.12`; not an application whose name merely begins so.
        return std::ranges::all_of(program.substr(PYTHON_PREFIX.size()), [](char character) {
            return (character >= '0' && character <= '9') || character == '.';
        });
    }
    return std::ranges::find(GENERIC_PROGRAMS, program) != GENERIC_PROGRAMS.end();
}

/// The program `Exec=` starts, or nothing when it starts a wrapper that hides the real one.
std::string program_of_exec(std::string_view exec) {
    std::string_view rest = exec;
    while (const auto token = next_word(rest)) {
        const std::string_view program = file_name_of(*token);
        if (program == ENV_COMMAND || is_assignment(*token)) {
            continue;
        }
        return is_generic_program(program) ? std::string{} : std::string(program);
    }
    return {};
}

} // namespace

std::optional<DesktopEntry> parse_desktop_entry(std::string_view id, std::string_view text) {
    DesktopEntry entry;
    entry.id = std::string(id);
    bool in_group = false;
    bool visible = true;
    bool is_application = true;
    Lines lines(text);
    while (const auto raw = lines.next()) {
        const std::string_view line = trim(*raw);
        if (line.empty() || line.front() == '#') {
            continue;
        }
        if (line.front() == '[') {
            if (in_group) {
                break;
            }
            in_group = line == MAIN_GROUP;
            continue;
        }
        const auto pair = split_once(line, KEY_VALUE_SEPARATOR);
        if (!in_group || !pair.has_value()) {
            continue;
        }
        const std::string_view key = trim(pair->first);
        const std::string_view value = trim(pair->second);
        if (key == NAME_KEY) {
            entry.name = std::string(value);
        } else if (key == EXEC_KEY) {
            entry.program = program_of_exec(value);
        } else if (key == WM_CLASS_KEY) {
            entry.wm_class = std::string(value);
        } else if (key == TYPE_KEY) {
            is_application = value == APPLICATION_TYPE;
        } else if (key == NO_DISPLAY_KEY || key == HIDDEN_KEY) {
            visible = visible && value != TRUE_VALUE;
        }
    }
    if (!visible || !is_application || entry.name.empty()) {
        return std::nullopt;
    }
    return entry;
}

std::vector<std::string> app_ids_of_unit(std::string_view unit) {
    const std::string decoded = unescape_unit_name(unit);
    std::string_view name = decoded;
    if (!name.starts_with(UNIT_PREFIX)) {
        return {};
    }
    name.remove_prefix(UNIT_PREFIX.size());
    for (const std::string_view suffix : {SERVICE_SUFFIX, SCOPE_SUFFIX}) {
        if (name.ends_with(suffix)) {
            name.remove_suffix(suffix.size());
            break;
        }
    }
    if (const std::size_t instance = name.find(INSTANCE_SEPARATOR);
        instance != std::string_view::npos) {
        name = name.substr(0, instance);
    } else if (
        const std::size_t number = name.rfind(NUMBER_SEPARATOR);
        number != std::string_view::npos && number + 1 < name.size() &&
        std::ranges::all_of(
            name.substr(number + 1), [](char digit) { return digit >= '0' && digit <= '9'; })) {
        name = name.substr(0, number);
    }
    if (name.empty()) {
        return {};
    }
    std::vector<std::string> ids{std::string(name)};
    if (name.starts_with(DESKTOP_ENVIRONMENT_PREFIX) &&
        name.size() > DESKTOP_ENVIRONMENT_PREFIX.size()) {
        ids.emplace_back(name.substr(DESKTOP_ENVIRONMENT_PREFIX.size()));
    }
    return ids;
}

AppCatalog::AppCatalog(std::vector<DesktopEntry> entries)
    : entries_(std::move(entries)) {
    by_id_.reserve(entries_.size());
    by_program_.reserve(entries_.size());
    by_wm_class_.reserve(entries_.size());
    for (std::size_t index = 0; index < entries_.size(); ++index) {
        const DesktopEntry& entry = entries_[index];
        by_id_.try_emplace(entry.id, index);
        if (!entry.program.empty()) {
            by_program_.try_emplace(entry.program, index);
        }
        if (!entry.wm_class.empty()) {
            by_wm_class_.try_emplace(entry.wm_class, index);
        }
    }
}

std::optional<std::string>
AppCatalog::name_of(std::string_view program, std::string_view unit) const {
    if (!program.empty()) {
        if (const auto found = by_program_.find(std::string(program)); found != by_program_.end()) {
            return entries_[found->second].name;
        }
    }
    for (const std::string& id : app_ids_of_unit(unit)) {
        if (const auto found = by_id_.find(id); found != by_id_.end()) {
            return entries_[found->second].name;
        }
        if (const auto found = by_wm_class_.find(id); found != by_wm_class_.end()) {
            return entries_[found->second].name;
        }
    }
    return std::nullopt;
}

} // namespace borba::core
