#include <algorithm>
#include <array>
#include <format>
#include <string>
#include <utility>

#include "borba/app/cli.hpp"
#include "borba/core/text.hpp"

namespace borba::app {

namespace {

constexpr char NO_SHORT_NAME = '\0';
constexpr std::string_view PATH_VALUE = "PATH";
constexpr std::string_view FILE_VALUE = "FILE";

constexpr std::array<std::string_view, 2> THEME_CHOICES = {"borba", "ansi"};
constexpr std::array<std::string_view, 3> SHELL_CHOICES = {"bash", "zsh", "fish"};
constexpr std::array<std::string_view, 0> NO_CHOICES = {};

constexpr std::array<OptionSpec, 6> GLOBAL_OPTIONS = {{
    {"config", NO_SHORT_NAME, PATH_VALUE, "Configuration file", NO_CHOICES},
    {"interval-ms", 'i', "MS", "Time between samples, in milliseconds (200 to 10000)", NO_CHOICES},
    {"theme",
     NO_SHORT_NAME,
     "THEME",
     "Palette: the Borba truecolor palette or the 16 colors",
     THEME_CHOICES},
    {"tree", 't', "", "Start with processes arranged as a tree", NO_CHOICES},
    {"no-package", NO_SHORT_NAME, "", "Hide the column that names the owning package", NO_CHOICES},
    {"no-mouse", NO_SHORT_NAME, "", "Leave the mouse to the terminal", NO_CHOICES},
}};

constexpr std::array<OptionSpec, 1> COMMAND_LINES_OPTIONS = {{
    {"with-commands",
     NO_SHORT_NAME,
     "",
     "Include full command lines (they may contain secrets)",
     NO_CHOICES},
}};

constexpr std::array<OptionSpec, 2> RECORD_OPTIONS = {{
    {"samples", 'n', "N", "How many samples to record, one per interval (1 to 3600)", NO_CHOICES},
    {"with-commands",
     NO_SHORT_NAME,
     "",
     "Include full command lines (they may contain secrets)",
     NO_CHOICES},
}};

constexpr std::array<OptionSpec, 0> NO_OPTIONS = {};

constexpr std::array<std::string_view, 2> ALERTS_CHOICES = {"show", "set"};

constexpr std::array<SubcommandSpec, 7> SUBCOMMANDS = {{
    {"top", "Open the live screen (the default)", NO_OPTIONS, "", NO_CHOICES, false},
    {"snapshot",
     "Take one sample, print it as JSON and exit",
     COMMAND_LINES_OPTIONS,
     "",
     NO_CHOICES,
     false},
    {"record",
     "Record samples to a new file (JSON Lines)",
     RECORD_OPTIONS,
     FILE_VALUE,
     NO_CHOICES,
     true},
    {"replay",
     "Open the screen over a recording instead of the live machine",
     NO_OPTIONS,
     FILE_VALUE,
     NO_CHOICES,
     true},
    {"alerts", "Show or change the alert settings", NO_OPTIONS, "ACTION", ALERTS_CHOICES, false},
    {"completions", "Print a shell completion script", NO_OPTIONS, "SHELL", SHELL_CHOICES, false},
    {"man", "Print the manual page (roff)", NO_OPTIONS, "", NO_CHOICES, false},
}};

constexpr std::string_view HELP_TEXT = "Print help";
constexpr std::string_view VERSION_TEXT = "Print version";

/// Every global option, including the ones the generated scripts list apart from `GLOBAL_OPTIONS`.
std::vector<OptionSpec> all_global_options() {
    std::vector<OptionSpec> options(GLOBAL_OPTIONS.begin(), GLOBAL_OPTIONS.end());
    options.push_back({"help", 'h', "", HELP_TEXT, NO_CHOICES});
    options.push_back({"version", 'V', "", VERSION_TEXT, NO_CHOICES});
    return options;
}

std::string joined(std::span<const std::string_view> values, std::string_view separator = " ") {
    std::string text;
    for (const std::string_view value : values) {
        if (!text.empty()) {
            text += separator;
        }
        text += value;
    }
    return text;
}

/// The spellings of an option, long first: `--interval-ms -i`.
std::vector<std::string> spellings(const OptionSpec& option) {
    std::vector<std::string> names = {"--" + std::string(option.long_name)};
    if (option.short_name != NO_SHORT_NAME) {
        names.push_back(std::string("-") + option.short_name);
    }
    return names;
}

std::string option_words(std::span<const OptionSpec> options) {
    std::string text;
    for (const OptionSpec& option : options) {
        for (const std::string& name : spellings(option)) {
            if (!text.empty()) {
                text += ' ';
            }
            text += name;
        }
    }
    return text;
}

std::string subcommand_names() {
    std::string text;
    for (const SubcommandSpec& command : SUBCOMMANDS) {
        if (!text.empty()) {
            text += ' ';
        }
        text += command.name;
    }
    return text;
}

std::string bash_script() {
    const std::vector<OptionSpec> globals = all_global_options();
    std::string script = std::format(
        "_{0}() {{\n"
        "    local current previous subcommand word\n"
        "    COMPREPLY=()\n"
        "    current=\"${{COMP_WORDS[COMP_CWORD]}}\"\n"
        "    previous=\"${{COMP_WORDS[COMP_CWORD-1]}}\"\n"
        "\n"
        "    case \"$previous\" in\n",
        BINARY_NAME);

    for (const OptionSpec& option : globals) {
        if (option.value_name.empty()) {
            continue;
        }
        const std::string names = [&option] {
            std::string text;
            for (const std::string& name : spellings(option)) {
                text += (text.empty() ? "" : "|") + name;
            }
            return text;
        }();
        if (!option.choices.empty()) {
            script += std::format(
                "        {})\n            COMPREPLY=($(compgen -W \"{}\" -- \"$current\"))\n       "
                "     return 0\n            ;;\n",
                names,
                joined(option.choices));
        } else if (option.value_name == PATH_VALUE) {
            script += std::format(
                "        {})\n            COMPREPLY=($(compgen -f -- \"$current\"))\n            "
                "return 0\n            ;;\n",
                names);
        } else {
            script += std::format("        {})\n            return 0\n            ;;\n", names);
        }
    }
    script += "    esac\n"
              "\n"
              "    subcommand=\"\"\n"
              "    for word in \"${COMP_WORDS[@]:1:COMP_CWORD-1}\"; do\n"
              "        case \"$word\" in\n";
    script += std::format(
        "            {})\n                subcommand=\"$word\"\n                ;;\n", [] {
            std::string text;
            for (const SubcommandSpec& command : SUBCOMMANDS) {
                text += (text.empty() ? "" : "|") + std::string(command.name);
            }
            return text;
        }());
    script += "        esac\n"
              "    done\n"
              "\n"
              "    case \"$subcommand\" in\n";
    script += std::format(
        "        \"\")\n            COMPREPLY=($(compgen -W \"{} {}\" -- \"$current\"))\n          "
        "  ;;\n",
        subcommand_names(),
        option_words(globals));
    for (const SubcommandSpec& command : SUBCOMMANDS) {
        std::string words = option_words(command.options);
        if (!command.argument_choices.empty()) {
            words += (words.empty() ? "" : " ") + joined(command.argument_choices);
        }
        script += std::format("        {})\n", command.name);
        script +=
            std::format("            COMPREPLY=($(compgen -W \"{}\" -- \"$current\"))\n", words);
        if (command.argument_is_file) {
            script += "            if [[ \"$current\" != -* ]]; then\n"
                      "                COMPREPLY+=($(compgen -f -- \"$current\"))\n"
                      "            fi\n";
        }
        script += "            ;;\n";
    }
    script += std::format("    esac\n}}\ncomplete -F _{0} {0}\n", BINARY_NAME);
    return script;
}

/// What zsh completes after an option's value placeholder.
std::string zsh_action(const OptionSpec& option) {
    if (!option.choices.empty()) {
        return "(" + joined(option.choices) + ")";
    }
    return option.value_name == PATH_VALUE ? "_files" : "";
}

std::string zsh_option(const OptionSpec& option) {
    const std::string value = option.value_name.empty()
                                  ? std::string{}
                                  : std::format(":{}:{}", option.value_name, zsh_action(option));
    const std::string equals = option.value_name.empty() ? "" : "=";
    if (option.short_name == NO_SHORT_NAME) {
        return std::format("'--{}{}[{}]{}'", option.long_name, equals, option.help, value);
    }
    return std::format(
        "'(-{1} --{0})'{{-{1},--{0}}}'{2}[{3}]{4}'",
        option.long_name,
        option.short_name,
        equals,
        option.help,
        value);
}

std::string zsh_script() {
    std::string script = std::format(
        "#compdef {}\n\n_{}() {{\n    local -a commands\n    commands=(\n",
        BINARY_NAME,
        BINARY_NAME);
    for (const SubcommandSpec& command : SUBCOMMANDS) {
        script += std::format("        '{}:{}'\n", command.name, command.help);
    }
    script += "    )\n\n    _arguments -C \\\n";
    for (const OptionSpec& option : all_global_options()) {
        script += "        " + zsh_option(option) + " \\\n";
    }
    script += "        '1: :->command' \\\n"
              "        '*::argument:->arguments'\n\n"
              "    case $state in\n"
              "        command)\n"
              "            _describe 'command' commands\n"
              "            ;;\n"
              "        arguments)\n"
              "            case $words[1] in\n";
    for (const SubcommandSpec& command : SUBCOMMANDS) {
        if (command.options.empty() && command.argument.empty()) {
            continue;
        }
        script +=
            std::format("                {})\n                    _arguments \\\n", command.name);
        for (const OptionSpec& option : command.options) {
            script += "                        " + zsh_option(option) + " \\\n";
        }
        if (command.argument_is_file) {
            script += std::format("                        ':{}:_files'\n", command.argument);
        } else if (!command.argument_choices.empty()) {
            script += std::format(
                "                        ':{}:({})'\n",
                command.argument,
                joined(command.argument_choices));
        } else {
            script += "                        '*:::'\n";
        }
        script += "                    ;;\n";
    }
    script += "            esac\n"
              "            ;;\n"
              "    esac\n"
              "}\n\n";
    script += std::format("_{}\n", BINARY_NAME);
    return script;
}

std::string fish_option(const OptionSpec& option, std::string_view condition) {
    std::string line = std::format("complete -c {}", BINARY_NAME);
    if (!condition.empty()) {
        line += std::format(" -n '{}'", condition);
    }
    line += std::format(" -l {}", option.long_name);
    if (option.short_name != NO_SHORT_NAME) {
        line += std::format(" -s {}", option.short_name);
    }
    if (!option.value_name.empty()) {
        if (!option.choices.empty()) {
            line += std::format(" -x -a '{}'", joined(option.choices));
        } else if (option.value_name == PATH_VALUE) {
            line += " -r -F";
        } else {
            line += " -x";
        }
    }
    line += std::format(" -d '{}'\n", option.help);
    return line;
}

std::string fish_script() {
    std::string script = std::format("complete -c {} -f\n", BINARY_NAME);
    for (const OptionSpec& option : all_global_options()) {
        script += fish_option(option, "");
    }
    for (const SubcommandSpec& command : SUBCOMMANDS) {
        script += std::format(
            "complete -c {} -n '__fish_use_subcommand' -a '{}' -d '{}'\n",
            BINARY_NAME,
            command.name,
            command.help);
        const std::string condition = std::format("__fish_seen_subcommand_from {}", command.name);
        for (const OptionSpec& option : command.options) {
            script += fish_option(option, condition);
        }
        if (command.argument_is_file) {
            script += std::format("complete -c {} -n '{}' -F\n", BINARY_NAME, condition);
        } else if (!command.argument_choices.empty()) {
            script += std::format(
                "complete -c {} -n '{}' -x -a '{}'\n",
                BINARY_NAME,
                condition,
                joined(command.argument_choices));
        }
    }
    return script;
}

/// Roff text with every hyphen written as a minus sign, so options can be copied from the page.
std::string roff(std::string_view text) {
    return core::replace_all(text, "-", "\\-");
}

std::string option_title(const OptionSpec& option) {
    std::string title;
    if (option.short_name != NO_SHORT_NAME) {
        title += std::format(R"(\fB\-{}\fR, )", option.short_name);
    }
    title += std::format(R"(\fB\-\-{}\fR)", roff(option.long_name));
    if (!option.value_name.empty()) {
        title += std::format(" \\fI{}\\fR", option.value_name);
    }
    return title;
}

} // namespace

std::span<const OptionSpec> global_options() noexcept {
    return GLOBAL_OPTIONS;
}

std::span<const SubcommandSpec> subcommands() noexcept {
    return SUBCOMMANDS;
}

std::string completion_script(Shell shell) {
    switch (shell) {
    case Shell::Bash:
        return bash_script();
    case Shell::Zsh:
        return zsh_script();
    case Shell::Fish:
        return fish_script();
    }
    std::unreachable();
}

std::string man_page(std::string_view version) {
    std::string page = std::format(
        ".TH {0} 1 \"\" \"{0} {1}\" \"User Commands\"\n"
        ".SH NAME\n"
        "{0} \\- native Linux task manager for the terminal\n"
        ".SH SYNOPSIS\n"
        ".B {0}\n"
        "[\\fIOPTIONS\\fR] [\\fICOMMAND\\fR]\n"
        ".SH DESCRIPTION\n"
        "Native Linux task manager for the terminal, made for Arch and Arch\\-based distributions. "
        "Without a command it opens the live screen.\n"
        ".SH OPTIONS\n",
        BINARY_NAME,
        version);
    for (const OptionSpec& option : all_global_options()) {
        page += std::format(".TP\n{}\n{}\n", option_title(option), roff(option.help));
    }
    page += ".SH COMMANDS\n";
    for (const SubcommandSpec& command : SUBCOMMANDS) {
        std::string title = std::format("\\fB{}\\fR", command.name);
        for (const OptionSpec& option : command.options) {
            title += " [" + option_title(option) + "]";
        }
        if (!command.argument.empty()) {
            title += std::format(" \\fI{}\\fR", command.argument);
        }
        page += std::format(".TP\n{}\n{}\n", title, roff(command.help));
    }
    page += std::format(
        ".SH FILES\n"
        ".TP\n"
        "\\fI$XDG_CONFIG_HOME/borba\\-terminal/config.toml\\fR\n"
        "Optional configuration; see the shipped example. Command\\-line flags win over it.\n");
    return page;
}

} // namespace borba::app
