/// @file
/// Containers, as the installed runtimes list them.

#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "borba/core/containers.hpp"
#include "borba/sources/error.hpp"

namespace borba::sources {

/// What one container runtime lists.
class RuntimeListing {
public:
    /// A listing from a runtime's answer.
    ///
    /// @param runtime the program that answered
    /// @param containers what it listed, or why it could not
    RuntimeListing(std::string_view runtime, Reading<std::vector<core::ContainerInfo>> containers)
        : runtime_(runtime)
        , containers_(std::move(containers)) {}

    /// The program that answered (`podman` or `docker`).
    [[nodiscard]] std::string_view runtime() const noexcept {
        return runtime_;
    }

    /// Containers, or why the runtime could not list them (daemon stopped, no permission).
    [[nodiscard]] const Reading<std::vector<core::ContainerInfo>>& containers() const noexcept {
        return containers_;
    }

private:
    std::string_view runtime_;
    Reading<std::vector<core::ContainerInfo>> containers_;
};

/// Asks every installed container runtime for its containers, running or not.
///
/// A runtime that is not installed is left out; one that is installed but fails is listed with
/// its error.
[[nodiscard]] std::vector<RuntimeListing> list_containers();

/// What can be done to a container.
enum class ContainerAction : std::uint8_t {
    Start,   ///< `start`: run a stopped container
    Stop,    ///< `stop`: ask the container to finish, then end it after the grace period
    Restart, ///< `restart`: stop, then start again
    Remove,  ///< `rm`: delete a stopped container; a running one is refused by the runtime
};

/// The runtime sub-command of an action.
[[nodiscard]] std::string_view container_action_verb(ContainerAction action) noexcept;

/// Whether `container` can be a container identifier or name.
///
/// Identifiers are hexadecimal; names may also have `_`, `.` and `-`, but none starts with a
/// dash, so an identifier can never be taken for an option.
///
/// @param container the text to check
[[nodiscard]] bool is_valid_container(std::string_view container) noexcept;

/// Starts, stops, restarts or removes one container.
///
/// @param runtime `podman` or `docker`
/// @param container identifier or name, as the runtime listed it
/// @param action what to do with it
/// @return nothing on success, `UnknownRuntime` or `InvalidContainer` for arguments no runtime
///         would accept (nothing is run), or the failure of the runtime (for example no
///         permission on the Docker socket, or removing a running container)
[[nodiscard]] std::expected<void, CommandError>
control_container(std::string_view runtime, std::string_view container, ContainerAction action);

/// The newest log lines of one container, standard output and standard error together.
///
/// Logs can hold personal data: show them to the person at the keyboard, never log them.
///
/// @param runtime `podman` or `docker`
/// @param container identifier or name, as the runtime listed it
/// @param lines how many of the latest lines to return
/// @return the text, or the same failures as `control_container`
[[nodiscard]] std::expected<std::string, CommandError>
container_logs(std::string_view runtime, std::string_view container, std::uint16_t lines);

} // namespace borba::sources
