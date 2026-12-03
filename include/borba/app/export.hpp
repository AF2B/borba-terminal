/// @file
/// Writing the tab being shown to a JSON file, exactly as the person was seeing it.
///
/// The file lands in the directory where the program was started, readable by its owner only,
/// and an existing file is never overwritten. Command lines are never written: they may carry
/// secrets.

#pragma once

#include <chrono>
#include <expected>
#include <string>

#include "borba/core/clock.hpp"
#include "borba/core/json.hpp"
#include "borba/tui/input.hpp"
#include "borba/tui/model.hpp"

namespace borba::app {

/// Why an export could not be written.
struct ExportError {
    std::string path;   ///< file or directory that failed
    std::string reason; ///< what went wrong, already worded

    [[nodiscard]] bool operator==(const ExportError&) const noexcept = default;
};

/// A one-line description of an export error, naming the path.
///
/// @param error what went wrong
[[nodiscard]] std::string describe(const ExportError& error);

/// Writes the export into `directory` and returns the path of the new file.
///
/// The name is `borba-terminal-<tab>-<YYYYMMDD-HHMMSS>.json` (UTC); when that name is taken, a
/// numeric suffix is added, so two exports in the same second never overwrite each other.
///
/// @param directory where to create the file
/// @param request what the person was looking at
/// @param model the sample the request refers to
/// @param now the time to stamp the file with
/// @return the path of the new file, or an `ExportError` naming the file that could not be
///         created or written
[[nodiscard]] std::expected<std::string, ExportError> write_export(
    const std::string& directory,
    const tui::ExportRequest& request,
    const tui::Model& model,
    std::chrono::system_clock::time_point now);

/// The JSON document of one export.
///
/// @param request what the person was looking at
/// @param model the sample the request refers to
/// @param moment when the export was made
[[nodiscard]] core::Json export_json(
    const tui::ExportRequest& request, const tui::Model& model, const core::UtcDateTime& moment);

} // namespace borba::app
