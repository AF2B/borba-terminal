#include "borba/sources/units.hpp"

#include <algorithm>
#include <utility>

#include "borba/core/text.hpp"
#include "borba/sources/command.hpp"

namespace borba::sources {

namespace {

constexpr std::size_t MAX_UNIT_NAME_CHARS = 256;
constexpr std::string_view UNIT_NAME_PUNCTUATION = "-_.@:";

bool is_unit_character(char character) noexcept {
    const bool alphanumeric = (character >= '0' && character <= '9') ||
                              (character >= 'a' && character <= 'z') ||
                              (character >= 'A' && character <= 'Z');
    return alphanumeric || UNIT_NAME_PUNCTUATION.contains(character);
}

} // namespace

bool is_valid_unit_name(std::string_view unit) noexcept {
    return !unit.empty() && core::display_width(unit) <= MAX_UNIT_NAME_CHARS &&
           !unit.starts_with('-') && std::ranges::all_of(unit, is_unit_character);
}

std::string_view unit_action_verb(UnitAction action) noexcept {
    switch (action) {
    case UnitAction::Restart:
        return "restart";
    case UnitAction::Stop:
        return "stop";
    case UnitAction::Start:
        return "start";
    }
    std::unreachable();
}

std::expected<core::UnitList, CommandError> list_units() {
    return run("systemctl",
               {"list-units",
                "--all",
                "--plain",
                "--no-legend",
                "--no-pager",
                "--type=service,timer"})
        .transform([](const std::string& output) { return core::parse_systemctl_units(output); });
}

std::expected<std::string, CommandError> unit_logs(std::string_view unit, std::uint16_t lines) {
    if (!is_valid_unit_name(unit)) {
        return std::unexpected(command_error::InvalidUnitName{std::string(unit)});
    }
    const std::string count = std::to_string(lines);
    return run("journalctl", {"--unit", unit, "--lines", count, "--no-pager", "--output", "short"});
}

std::expected<void, CommandError> control_unit(std::string_view unit, UnitAction action) {
    if (!is_valid_unit_name(unit)) {
        return std::unexpected(command_error::InvalidUnitName{std::string(unit)});
    }
    return run("systemctl", {"--no-ask-password", "--no-pager", unit_action_verb(action), unit})
        .transform([](const std::string& /*output*/) {});
}

} // namespace borba::sources
