#include "borba/sources/containers.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "borba/core/text.hpp"
#include "borba/sources/command.hpp"

namespace borba::sources {

namespace {

constexpr std::array<std::string_view, 2> RUNTIMES = {"podman", "docker"};
constexpr std::string_view LIST_FORMAT = "{{.ID}}\t{{.Names}}\t{{.Image}}\t{{.Status}}\t{{.State}}";
constexpr std::size_t MAX_CONTAINER_CHARS = 128;
constexpr std::string_view CONTAINER_PUNCTUATION = "_.-";

bool is_alphanumeric(char character) noexcept {
    return (character >= '0' && character <= '9') || (character >= 'a' && character <= 'z') ||
           (character >= 'A' && character <= 'Z');
}

/// The runtime this program knows by `name`.
std::expected<std::string_view, CommandError> known_runtime(std::string_view name) {
    const auto* const found = std::ranges::find(RUNTIMES, name);
    if (found == RUNTIMES.end()) {
        return std::unexpected(command_error::UnknownRuntime{std::string(name)});
    }
    return *found;
}

std::expected<std::string_view, CommandError>
checked(std::string_view runtime, std::string_view container) {
    const auto known = known_runtime(runtime);
    if (!known.has_value()) {
        return known;
    }
    if (!is_valid_container(container)) {
        return std::unexpected(command_error::InvalidContainer{std::string(container)});
    }
    return known;
}

} // namespace

bool is_valid_container(std::string_view container) noexcept {
    return !container.empty() && core::display_width(container) <= MAX_CONTAINER_CHARS &&
           is_alphanumeric(container.front()) && std::ranges::all_of(container, [](char character) {
               return is_alphanumeric(character) || CONTAINER_PUNCTUATION.contains(character);
           });
}

std::string_view container_action_verb(ContainerAction action) noexcept {
    switch (action) {
    case ContainerAction::Start:
        return "start";
    case ContainerAction::Stop:
        return "stop";
    case ContainerAction::Restart:
        return "restart";
    case ContainerAction::Remove:
        return "rm";
    }
    std::unreachable();
}

std::vector<RuntimeListing> list_containers() {
    std::vector<RuntimeListing> listings;
    for (const std::string_view runtime : RUNTIMES) {
        auto text = run(runtime, {"ps", "--all", "--format", LIST_FORMAT});
        if (text.has_value()) {
            listings.emplace_back(runtime, core::parse_container_list(*text));
            continue;
        }
        const auto* spawn = std::get_if<command_error::Spawn>(&text.error());
        if (spawn != nullptr && spawn->failure.is_not_found()) {
            continue; // not installed
        }
        listings.emplace_back(runtime, std::unexpected(command_failure(text.error())));
    }
    return listings;
}

std::expected<void, CommandError>
control_container(std::string_view runtime, std::string_view container, ContainerAction action) {
    const auto program = checked(runtime, container);
    if (!program.has_value()) {
        return std::unexpected(program.error());
    }
    return run(*program, {container_action_verb(action), container})
        .transform([](const std::string&) {});
}

std::expected<std::string, CommandError>
container_logs(std::string_view runtime, std::string_view container, std::uint16_t lines) {
    const auto program = checked(runtime, container);
    if (!program.has_value()) {
        return std::unexpected(program.error());
    }
    const std::string count = std::to_string(lines);
    // Containers write errors to standard error: one stream for both keeps their order.
    const std::array<std::string_view, 4> arguments = {"logs", "--tail", count, container};
    return run_merged(*program, arguments);
}

} // namespace borba::sources
