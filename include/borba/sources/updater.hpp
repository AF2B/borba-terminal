/// @file
/// Turning "update this" into the exact commands to run, after validating every argument.
///
/// Nothing is executed here: the caller runs the commands on the real terminal, where `sudo` and
/// the AUR helpers can ask for a password and for confirmation.

#pragma once

#include <expected>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace borba::sources {

/// What the person chose to update.
namespace update_request {

/// Every pending repository upgrade, as one full system upgrade (`pacman -Syu`).
///
/// Never one package at a time: upgrading a single package leaves the system partially upgraded,
/// which Arch does not support.
struct Repositories {
    [[nodiscard]] bool operator==(const Repositories&) const noexcept = default;
};

/// Every pending AUR upgrade of one helper.
struct AurAll {
    std::string helper; ///< `yay` or `paru`

    [[nodiscard]] bool operator==(const AurAll&) const noexcept = default;
};

/// Chosen AUR packages of one helper.
struct AurPackages {
    std::string helper;                ///< `yay` or `paru`
    std::vector<std::string> packages; ///< package names to upgrade; must not be empty

    [[nodiscard]] bool operator==(const AurPackages&) const noexcept = default;
};

/// A snapshot of the system, taken by `snapper` or `timeshift`.
struct Snapshot {
    std::string tool; ///< program name of the tool

    [[nodiscard]] bool operator==(const Snapshot&) const noexcept = default;
};

/// A snapshot, then the full repository upgrade; the upgrade runs only if the snapshot worked.
struct RepositoriesAfterSnapshot {
    std::string tool; ///< program name of the tool

    [[nodiscard]] bool operator==(const RepositoriesAfterSnapshot&) const noexcept = default;
};

/// Merge the `.pacnew` files with `pacdiff`.
struct MergeConfigs {
    [[nodiscard]] bool operator==(const MergeConfigs&) const noexcept = default;
};

/// Restart systemd units, for example the services that still use a replaced library.
struct RestartUnits {
    std::vector<std::string> units; ///< unit names; must not be empty

    [[nodiscard]] bool operator==(const RestartUnits&) const noexcept = default;
};

} // namespace update_request

/// What the person chose to update.
using UpdateRequest = std::variant<
    update_request::Repositories,
    update_request::AurAll,
    update_request::AurPackages,
    update_request::Snapshot,
    update_request::RepositoriesAfterSnapshot,
    update_request::MergeConfigs,
    update_request::RestartUnits>;

/// Why an update request cannot become a command.
namespace update_error {

/// The helper is not one this program knows how to drive.
struct UnknownHelper {
    std::string name;

    [[nodiscard]] bool operator==(const UnknownHelper&) const noexcept = default;
};

/// No package was chosen.
struct NoPackages {
    [[nodiscard]] bool operator==(const NoPackages&) const noexcept = default;
};

/// A package name that no package can have (or that could be taken for an option).
struct InvalidPackage {
    std::string name;

    [[nodiscard]] bool operator==(const InvalidPackage&) const noexcept = default;
};

/// The snapshot tool is neither `snapper` nor `timeshift`.
struct UnknownSnapshotTool {
    std::string name;

    [[nodiscard]] bool operator==(const UnknownSnapshotTool&) const noexcept = default;
};

/// A unit name that no systemd unit can have.
struct InvalidUnit {
    std::string name;

    [[nodiscard]] bool operator==(const InvalidUnit&) const noexcept = default;
};

/// No unit was chosen.
struct NoUnits {
    [[nodiscard]] bool operator==(const NoUnits&) const noexcept = default;
};

} // namespace update_error

/// Why an update request cannot become a command.
using UpdateError = std::variant<
    update_error::UnknownHelper,
    update_error::NoPackages,
    update_error::InvalidPackage,
    update_error::UnknownSnapshotTool,
    update_error::InvalidUnit,
    update_error::NoUnits>;

/// Human-readable reason for an update error.
[[nodiscard]] std::string describe(const UpdateError& error);

/// A program and its arguments, ready to run without a shell.
class UpdateCommand {
public:
    /// A command from known values.
    ///
    /// @param program the program to run (`sudo`, `yay` or `paru`)
    /// @param arguments its arguments, in order
    UpdateCommand(std::string_view program, std::vector<std::string> arguments)
        : program_(program)
        , arguments_(std::move(arguments)) {}

    /// The program to run (`sudo`, `yay` or `paru`).
    [[nodiscard]] std::string_view program() const noexcept {
        return program_;
    }

    /// Its arguments, in order.
    [[nodiscard]] const std::vector<std::string>& arguments() const noexcept {
        return arguments_;
    }

    /// The command as the person would type it, for the screen.
    [[nodiscard]] std::string to_string() const;

    [[nodiscard]] bool operator==(const UpdateCommand&) const noexcept = default;

private:
    std::string_view program_;
    std::vector<std::string> arguments_;
};

/// Whether `name` can be an Arch package name: lower-case letters, digits and `@ . _ + -`, never
/// starting with a dash or a dot.
///
/// @param name the text to check
[[nodiscard]] bool is_valid_package(std::string_view name) noexcept;

/// The commands that carry out `request`, in the order they must run. The caller stops at the
/// first one that fails.
///
/// @param request what the person chose to do
/// @return the commands, or `UnknownHelper` (neither `yay` nor `paru`), `UnknownSnapshotTool`
///         (neither `snapper` nor `timeshift`), `NoPackages` / `NoUnits` for an empty choice, or
///         `InvalidPackage` / `InvalidUnit` for a name that is not valid
[[nodiscard]] std::expected<std::vector<UpdateCommand>, UpdateError>
update_commands(const UpdateRequest& request);

} // namespace borba::sources
