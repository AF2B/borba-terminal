#include "borba/sources/updater.hpp"

#include <algorithm>
#include <array>

#include "borba/core/text.hpp"
#include "borba/sources/doctor.hpp"
#include "borba/sources/units.hpp"

// GCC 16 at -O3 reports the destruction of a moved-from `std::string` inside the error variant as
// maybe-uninitialized: a known false positive of its inliner, not reproducible with sanitizers.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif

namespace borba::sources {

namespace {

constexpr std::string_view SUDO = "sudo";
constexpr std::string_view PACMAN = "pacman";
constexpr std::string_view PACDIFF = "pacdiff";
constexpr std::string_view SNAPSHOT_NOTE = "borbaterminal: before update";
constexpr std::array<std::string_view, 2> AUR_HELPERS = {"yay", "paru"};
constexpr std::size_t MAX_PACKAGE_CHARS = 256;
constexpr std::string_view PACKAGE_PUNCTUATION = "@._+-";

using Commands = std::expected<std::vector<UpdateCommand>, UpdateError>;

std::expected<std::string_view, UpdateError> known_helper(std::string_view name) {
    const auto* const found = std::ranges::find(AUR_HELPERS, name);
    if (found == AUR_HELPERS.end()) {
        return std::unexpected(update_error::UnknownHelper{std::string(name)});
    }
    return *found;
}

bool is_alphanumeric(char character) noexcept {
    return (character >= '0' && character <= '9') || (character >= 'a' && character <= 'z') ||
           (character >= 'A' && character <= 'Z');
}

std::expected<UpdateCommand, UpdateError> snapshot_command(std::string_view tool_name) {
    const auto tool = snapshot_tool_from_program(tool_name);
    if (!tool.has_value()) {
        return std::unexpected(update_error::UnknownSnapshotTool{std::string(tool_name)});
    }
    switch (*tool) {
    case SnapshotTool::Snapper:
        return UpdateCommand(
            SUDO, {"snapper", "create", "--description", std::string(SNAPSHOT_NOTE)});
    case SnapshotTool::Timeshift:
        return UpdateCommand(
            SUDO,
            {"timeshift", "--create", "--comments", std::string(SNAPSHOT_NOTE), "--tags", "D"});
    }
    std::unreachable();
}

UpdateCommand repositories_command() {
    return UpdateCommand(SUDO, {std::string(PACMAN), "-Syu"});
}

std::expected<UpdateCommand, UpdateError> aur_all_command(std::string_view helper) {
    const auto program = known_helper(helper);
    if (!program.has_value()) {
        return std::unexpected(program.error());
    }
    return UpdateCommand(*program, {"-Sua"});
}

std::expected<UpdateCommand, UpdateError>
aur_packages_command(std::string_view helper, const std::vector<std::string>& packages) {
    const auto program = known_helper(helper);
    if (!program.has_value()) {
        return std::unexpected(program.error());
    }
    if (packages.empty()) {
        return std::unexpected(update_error::NoPackages{});
    }
    if (const auto bad = std::ranges::find_if_not(packages, is_valid_package);
        bad != packages.end()) {
        return std::unexpected(update_error::InvalidPackage{*bad});
    }
    std::vector<std::string> arguments;
    arguments.reserve(packages.size() + 1);
    arguments.emplace_back("-S");
    arguments.insert(arguments.end(), packages.begin(), packages.end());
    return UpdateCommand(*program, std::move(arguments));
}

std::expected<UpdateCommand, UpdateError> restart_command(const std::vector<std::string>& units) {
    if (units.empty()) {
        return std::unexpected(update_error::NoUnits{});
    }
    if (const auto bad = std::ranges::find_if_not(units, is_valid_unit_name); bad != units.end()) {
        return std::unexpected(update_error::InvalidUnit{*bad});
    }
    std::vector<std::string> arguments;
    arguments.reserve(units.size() + 2);
    arguments.emplace_back("systemctl");
    arguments.emplace_back("restart");
    arguments.insert(arguments.end(), units.begin(), units.end());
    return UpdateCommand(SUDO, std::move(arguments));
}

Commands single(std::expected<UpdateCommand, UpdateError> command) {
    if (!command.has_value()) {
        return std::unexpected(command.error());
    }
    std::vector<UpdateCommand> commands;
    commands.push_back(std::move(*command));
    return commands;
}

/// Picks the commands of each kind of request.
struct Planner {
    Commands operator()(const update_request::Repositories& /*unused*/) const {
        return single(repositories_command());
    }
    Commands operator()(const update_request::AurAll& request) const {
        return single(aur_all_command(request.helper));
    }
    Commands operator()(const update_request::AurPackages& request) const {
        return single(aur_packages_command(request.helper, request.packages));
    }
    Commands operator()(const update_request::Snapshot& request) const {
        return single(snapshot_command(request.tool));
    }
    Commands operator()(const update_request::RepositoriesAfterSnapshot& request) const {
        auto snapshot = snapshot_command(request.tool);
        if (!snapshot.has_value()) {
            return std::unexpected(snapshot.error());
        }
        std::vector<UpdateCommand> commands;
        commands.push_back(std::move(*snapshot));
        commands.push_back(repositories_command());
        return commands;
    }
    Commands operator()(const update_request::MergeConfigs& /*unused*/) const {
        return single(UpdateCommand(SUDO, {std::string(PACDIFF)}));
    }
    Commands operator()(const update_request::RestartUnits& request) const {
        return single(restart_command(request.units));
    }
};

} // namespace

std::string describe(const UpdateError& error) {
    struct Describe {
        std::string operator()(const update_error::UnknownHelper& unknown) const {
            return "unknown AUR helper: \"" + unknown.name + "\"";
        }
        std::string operator()(const update_error::NoPackages& /*unused*/) const {
            return "choose at least one package";
        }
        std::string operator()(const update_error::InvalidPackage& invalid) const {
            return "invalid package name: \"" + invalid.name + "\"";
        }
        std::string operator()(const update_error::UnknownSnapshotTool& unknown) const {
            return "unknown snapshot tool: \"" + unknown.name + "\"";
        }
        std::string operator()(const update_error::InvalidUnit& invalid) const {
            return "invalid unit name: \"" + invalid.name + "\"";
        }
        std::string operator()(const update_error::NoUnits& /*unused*/) const {
            return "choose at least one unit";
        }
    };
    return std::visit(Describe{}, error);
}

std::string UpdateCommand::to_string() const {
    std::string text(program_);
    for (const std::string& argument : arguments_) {
        text += ' ';
        text += argument;
    }
    return text;
}

bool is_valid_package(std::string_view name) noexcept {
    return !name.empty() && core::display_width(name) <= MAX_PACKAGE_CHARS &&
           is_alphanumeric(name.front()) && std::ranges::all_of(name, [](char character) {
               return (character >= 'a' && character <= 'z') ||
                      (character >= '0' && character <= '9') ||
                      PACKAGE_PUNCTUATION.contains(character);
           });
}

std::expected<std::vector<UpdateCommand>, UpdateError>
update_commands(const UpdateRequest& request) {
    return std::visit(Planner{}, request);
}

} // namespace borba::sources
