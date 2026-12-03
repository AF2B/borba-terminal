/// @file
/// Errors of every data source, and the result type of optional readings.

#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <variant>

#include "borba/core/cpu.hpp"
#include "borba/core/process.hpp"

namespace borba::sources {

/// An operating system call that failed, with the `errno` it left.
struct IoFailure {
    int code; ///< the `errno` value

    /// Whether the file or directory does not exist.
    [[nodiscard]] bool is_not_found() const noexcept;

    /// Whether the process behind a `/proc/[pid]` file exited while it was being read.
    [[nodiscard]] bool is_vanished() const noexcept;

    /// The system's description of the error.
    [[nodiscard]] std::string message() const;

    [[nodiscard]] bool operator==(const IoFailure&) const noexcept = default;
};

/// An external command (`systemctl`, `journalctl`, `pacman`) that did not complete.
namespace command_error {

/// The program could not be started (not installed, not executable).
struct Spawn {
    std::string program;
    IoFailure failure;

    [[nodiscard]] bool operator==(const Spawn&) const noexcept = default;
};

/// The program ran and exited with an unexpected status.
struct Failed {
    std::string program;
    std::optional<int> code; ///< exit code; empty when a signal ended it
    std::string stderr_line; ///< first line of its standard error, for context

    [[nodiscard]] bool operator==(const Failed&) const noexcept = default;
};

/// A unit name contains characters that no systemd unit can have.
struct InvalidUnitName {
    std::string name;

    [[nodiscard]] bool operator==(const InvalidUnitName&) const noexcept = default;
};

/// A container identifier or name contains characters no container can have.
struct InvalidContainer {
    std::string name;

    [[nodiscard]] bool operator==(const InvalidContainer&) const noexcept = default;
};

/// The container runtime is not one this program knows how to drive.
struct UnknownRuntime {
    std::string name;

    [[nodiscard]] bool operator==(const UnknownRuntime&) const noexcept = default;
};

/// A path is not a `.pacnew` file under `/etc`.
struct InvalidConfigFile {
    std::string path;

    [[nodiscard]] bool operator==(const InvalidConfigFile&) const noexcept = default;
};

} // namespace command_error

/// Why an external command did not complete.
using CommandError = std::variant<
    command_error::Spawn,
    command_error::Failed,
    command_error::InvalidUnitName,
    command_error::InvalidContainer,
    command_error::UnknownRuntime,
    command_error::InvalidConfigFile>;

/// Human-readable reason for a command error.
[[nodiscard]] std::string describe(const CommandError& error);

/// Failure of one data source.
namespace source_error {

/// A file or directory could not be read.
struct Io {
    std::string path;
    IoFailure failure;

    [[nodiscard]] bool operator==(const Io&) const noexcept = default;
};

/// `/proc/stat` could not be parsed.
struct CpuStat {
    core::CpuStatError error;

    [[nodiscard]] bool operator==(const CpuStat&) const noexcept = default;
};

/// A file was read but its contents are malformed.
struct Parse {
    std::string path;
    std::string reason; ///< why the parser rejected it, already worded

    [[nodiscard]] bool operator==(const Parse&) const noexcept = default;
};

/// The kernel reported a page size of zero.
struct PageSize {
    [[nodiscard]] bool operator==(const PageSize&) const noexcept = default;
};

/// An external command could not be run or failed.
struct Command {
    CommandError error;

    [[nodiscard]] bool operator==(const Command&) const noexcept = default;
};

/// The process exited, or its PID now belongs to a different process.
struct ProcessGone {
    core::Pid pid;

    [[nodiscard]] bool operator==(const ProcessGone&) const noexcept = default;
};

} // namespace source_error

/// Why a data source could not be read.
using SourceError = std::variant<
    source_error::Io,
    source_error::CpuStat,
    source_error::Parse,
    source_error::PageSize,
    source_error::Command,
    source_error::ProcessGone>;

/// Human-readable reason for a source error.
[[nodiscard]] std::string describe(const SourceError& error);

/// A reading that may be unavailable (no PSI in the kernel, no hwmon sensor, not Arch).
template <typename Value> using Reading = std::expected<Value, SourceError>;

/// An unavailable reading because `path` could not be read.
///
/// @param path path that failed
/// @param failure the system call that failed
[[nodiscard]] SourceError io_error(std::string path, IoFailure failure);

/// An unavailable reading because the contents of `path` are malformed.
///
/// @param path path whose contents were malformed
/// @param reason why the parser rejected it
[[nodiscard]] SourceError parse_error(std::string path, std::string reason);

/// An unavailable reading because a command did not complete.
///
/// @param error why the command failed
[[nodiscard]] SourceError command_failure(CommandError error);

} // namespace borba::sources
