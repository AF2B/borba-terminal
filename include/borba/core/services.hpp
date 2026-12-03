/// @file
/// Parsers for `systemctl list-units` and for the Arch package manager's text output.

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace borba::core {

/// Activation state of a systemd unit (the ACTIVE column).
enum class ActiveState : std::uint8_t {
    Active,       ///< started and running or waiting
    Reloading,    ///< reloading its configuration
    Inactive,     ///< stopped
    Failed,       ///< exited with an error or was killed
    Activating,   ///< starting up
    Deactivating, ///< shutting down
    Maintenance,  ///< under maintenance
    Refreshing,   ///< refreshing its state
};

/// The state named by `text` (`active`, `failed`, ...), as `systemctl` prints it.
///
/// @param text lower-case state name
/// @return the state, or `std::nullopt` for an unknown name
[[nodiscard]] std::optional<ActiveState> active_state_from_name(std::string_view text) noexcept;

/// Lower-case name of a state, as `systemctl` prints it.
///
/// @param state the state to name
[[nodiscard]] std::string_view active_state_name(ActiveState state) noexcept;

/// One line of `systemctl list-units`.
class UnitRow {
public:
    /// A unit from known values.
    ///
    /// @param name unit name
    /// @param active activation state
    /// @param sub low-level state
    /// @param description human description
    UnitRow(std::string name, ActiveState active, std::string sub, std::string description)
        : name_(std::move(name))
        , active_(active)
        , sub_(std::move(sub))
        , description_(std::move(description)) {}

    /// Unit name (`sshd.service`).
    [[nodiscard]] const std::string& name() const noexcept {
        return name_;
    }

    /// Activation state.
    [[nodiscard]] ActiveState active() const noexcept {
        return active_;
    }

    /// Low-level state (`running`, `waiting`, `dead`, `failed`, ...).
    [[nodiscard]] const std::string& sub() const noexcept {
        return sub_;
    }

    /// Human description.
    [[nodiscard]] const std::string& description() const noexcept {
        return description_;
    }

    [[nodiscard]] bool operator==(const UnitRow&) const noexcept = default;

private:
    std::string name_;
    ActiveState active_;
    std::string sub_;
    std::string description_;
};

/// Units parsed from `systemctl list-units`, plus the lines that could not be read.
class UnitList {
public:
    /// A list from known units.
    ///
    /// @param units the units
    /// @param skipped lines that could not be read when the list was parsed
    UnitList(std::vector<UnitRow> units, std::size_t skipped)
        : units_(std::move(units))
        , skipped_(skipped) {}

    /// Units in the order `systemctl` printed them.
    [[nodiscard]] const std::vector<UnitRow>& units() const noexcept {
        return units_;
    }

    /// Lines with fewer than four columns or an unknown ACTIVE state.
    [[nodiscard]] std::size_t skipped() const noexcept {
        return skipped_;
    }

    [[nodiscard]] bool operator==(const UnitList&) const noexcept = default;

private:
    std::vector<UnitRow> units_;
    std::size_t skipped_;
};

/// Parses the output of `systemctl list-units --all --plain --no-legend --no-pager`.
///
/// @param text standard output of the command
[[nodiscard]] UnitList parse_systemctl_units(std::string_view text);

/// A line of package manager output that does not match `name old -> new`.
struct PackageLineError {
    std::string line;

    [[nodiscard]] bool operator==(const PackageLineError&) const noexcept = default;
};

/// Human-readable reason for a package line error.
[[nodiscard]] std::string describe(const PackageLineError& error);

/// A package with a newer version in the sync database.
class Upgrade {
public:
    /// An upgrade from known values.
    ///
    /// @param name package name
    /// @param from installed version
    /// @param to available version
    Upgrade(std::string name, std::string from, std::string to)
        : name_(std::move(name))
        , from_(std::move(from))
        , to_(std::move(to)) {}

    /// Package name.
    [[nodiscard]] const std::string& name() const noexcept {
        return name_;
    }

    /// Installed version.
    [[nodiscard]] const std::string& from() const noexcept {
        return from_;
    }

    /// Available version.
    [[nodiscard]] const std::string& to() const noexcept {
        return to_;
    }

    [[nodiscard]] bool operator==(const Upgrade&) const noexcept = default;

private:
    std::string name_;
    std::string from_;
    std::string to_;
};

/// Parses the output of `pacman -Qu` (`name old -> new`, one per line).
///
/// @param text standard output of `pacman -Qu`
/// @return the upgrades, or the first line that does not match `name old -> new`
[[nodiscard]] std::expected<std::vector<Upgrade>, PackageLineError>
parse_upgrades(std::string_view text);

/// Parses a plain list of names, one per line (`pacman -Qdtq`).
///
/// @param text standard output of the command
[[nodiscard]] std::vector<std::string> parse_name_list(std::string_view text);

/// Package name from a local database directory such as `aardvark-dns-2.1.0-3`.
///
/// @param directory directory name under `/var/lib/pacman/local`
/// @return the name, or `std::nullopt` when the directory is not `name-version-release`
[[nodiscard]] std::optional<std::string_view>
package_name_from_dir(std::string_view directory) noexcept;

/// File entries (not directories) of a package's `files` list, without the leading slash.
///
/// @param text contents of `/var/lib/pacman/local/<package>/files`
/// @return the entries, valid while `text` lives
[[nodiscard]] std::vector<std::string_view> package_files(std::string_view text);

/// Whether a file name is a configuration file the package manager left for review.
///
/// @param file_name name of the file, without directory
[[nodiscard]] bool is_pending_config(std::string_view file_name) noexcept;

/// Whether the running kernel's modules are no longer on disk.
///
/// After a kernel upgrade the old `/usr/lib/modules/<release>` directory disappears; that is
/// the classic sign that a reboot is due.
///
/// @param running_release contents of `/proc/sys/kernel/osrelease`
/// @param installed_releases directory names under `/usr/lib/modules`
[[nodiscard]] bool reboot_recommended(
    std::string_view running_release,
    std::span<const std::string_view> installed_releases) noexcept;

/// Shared libraries a process still maps although their file was replaced or removed.
///
/// @param maps contents of `/proc/[pid]/maps`
/// @return each distinct path once, in order of first appearance, valid while `maps` lives
[[nodiscard]] std::vector<std::string_view> deleted_libraries(std::string_view maps);

} // namespace borba::core
