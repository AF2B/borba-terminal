/// @file
/// Containers: recognizing a container's systemd scope and parsing `podman ps` / `docker ps`.

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace borba::core {

/// The container identifier in a scope unit name such as `libpod-<id>.scope`.
///
/// @param unit systemd unit that runs a process
/// @return the identifier, valid while `unit` lives; `std::nullopt` when the unit is not the
///         scope of a container started by Podman, Docker, containerd or CRI-O under the systemd
///         cgroup driver
[[nodiscard]] std::optional<std::string_view> container_id_of_unit(std::string_view unit) noexcept;

/// Whether a short identifier (as `ps` prints it) names the container with the full one.
///
/// @param full identifier from the scope unit
/// @param short_id identifier from the runtime's listing
[[nodiscard]] bool same_container(std::string_view full, std::string_view short_id) noexcept;

/// One row of `ps -a --format '{{.ID}}\t{{.Names}}\t{{.Image}}\t{{.Status}}\t{{.State}}'`.
struct ContainerInfo {
    std::string id;     ///< identifier, as the runtime prints it (usually 12 hexadecimal digits)
    std::string name;   ///< name given to the container
    std::string image;  ///< image it was created from
    std::string status; ///< status text, for example `Up 3 hours`
    std::string state;  ///< lifecycle state (`running`, `exited`, `created`, ...)

    /// Whether the container is running now.
    [[nodiscard]] bool is_running() const noexcept;

    [[nodiscard]] bool operator==(const ContainerInfo&) const noexcept = default;
};

/// Parses the tab-separated listing of a container runtime; lines with the wrong number of
/// fields are left out.
///
/// @param text standard output of `podman ps` or `docker ps` with the format above
[[nodiscard]] std::vector<ContainerInfo> parse_container_list(std::string_view text);

} // namespace borba::core
