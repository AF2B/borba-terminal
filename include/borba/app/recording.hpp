/// @file
/// Recording samples to a file and loading them back for replay.
///
/// A recording is JSON Lines: one snapshot (see `snapshot.hpp`) per line. It is meant to be read
/// by people (`jq`) as well as by `borbaterminal replay`.
///
/// A recording lists every process and user on the machine, and command lines when asked for, so
/// the file is created readable by its owner only and an existing file is never overwritten.

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <string>
#include <variant>
#include <vector>

#include "borba/app/config.hpp"
#include "borba/app/export.hpp"
#include "borba/app/snapshot.hpp"
#include "borba/core/json.hpp"
#include "borba/sources/error.hpp"
#include "borba/tui/model.hpp"
#include "borba/tui/recorder.hpp"

namespace borba::app {

/// Why a recording could not be written or read.
namespace recording_error {

/// The file could not be created, written or read.
struct Io {
    std::string path;   ///< file that failed
    std::string reason; ///< the system's description of the error

    [[nodiscard]] bool operator==(const Io&) const noexcept = default;
};

/// A line is not valid JSON.
struct Syntax {
    std::size_t line;      ///< one-based line number
    core::JsonError error; ///< why it was rejected

    [[nodiscard]] bool operator==(const Syntax&) const noexcept = default;
};

/// A line is valid JSON but lacks a field, or the field has the wrong type.
struct Field {
    std::size_t line;  ///< one-based line number
    std::string field; ///< name of the field

    [[nodiscard]] bool operator==(const Field&) const noexcept = default;
};

/// The file holds no sample at all.
struct Empty {
    std::string path; ///< file that was read

    [[nodiscard]] bool operator==(const Empty&) const noexcept = default;
};

/// A reading of the machine failed while recording.
struct Source {
    sources::SourceError error; ///< what failed
};

} // namespace recording_error

/// Why a recording could not be written or read.
using RecordingError = std::variant<
    recording_error::Io,
    recording_error::Syntax,
    recording_error::Field,
    recording_error::Empty,
    recording_error::Source>;

/// A one-line description of a recording error.
///
/// @param error what went wrong
[[nodiscard]] std::string describe(const RecordingError& error);

/// Records `samples` samples, one per interval, to a new file.
///
/// The first reading only primes the usage counters and is not written, so every recorded sample
/// has real CPU and throughput figures.
///
/// @param settings sampling interval and history length
/// @param path file to create; it must not exist
/// @param samples how many samples to write
/// @param commands whether full command lines are written (they may contain secrets)
/// @return nothing on success, `Io` when the file exists or cannot be written, or `Source` when a
///         reading fails
[[nodiscard]] std::expected<void, RecordingError> record(
    const Settings& settings,
    const std::string& path,
    std::uint32_t samples,
    CommandLines commands);

/// Saves the samples the recorder holds to a new file, as JSON Lines that `replay` can open.
///
/// The name is `borba-terminal-recording-<YYYYMMDD-HHMMSS>.jsonl` (UTC), with a numeric suffix
/// when taken. The file is readable by its owner only and an existing file is never replaced.
/// Command lines are never written.
///
/// @param directory where to create the file
/// @param samples what to write, oldest first
/// @param now the time to stamp the file with
/// @return the path of the new file, or why it could not be written
[[nodiscard]] std::expected<std::string, ExportError> export_recording(
    const std::string& directory,
    const std::deque<tui::Recorded>& samples,
    std::chrono::system_clock::time_point now);

/// Loads a recording as one model per sample, with sparkline histories rebuilt along the way.
///
/// A last line that is cut off (the recording was interrupted) is ignored.
///
/// @param path recording to read
/// @param history_len samples kept for sparklines
/// @return the models in recording order, or the first problem with its file, line and field
[[nodiscard]] std::expected<std::vector<tui::Model>, RecordingError>
load_recording(const std::string& path, std::size_t history_len);

} // namespace borba::app
