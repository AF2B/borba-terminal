/// @file
/// One-shot mode: take a sample, print it as JSON, exit. Meant for scripts and cron jobs.
///
/// Also the JSON form of every part of a sample, shared by exports and recordings.

#pragma once

#include <expected>
#include <string>
#include <string_view>

#include "borba/app/config.hpp"
#include "borba/app/model_builder.hpp"
#include "borba/core/json.hpp"
#include "borba/sources/error.hpp"
#include "borba/sources/system.hpp"
#include "borba/tui/model.hpp"

namespace borba::app {

/// Whether command lines are part of the output.
///
/// Command lines often hold passwords and tokens, so they are left out unless asked for.
enum class CommandLines : std::uint8_t {
    Omit,    ///< print only the program name of each process
    Include, ///< print the full command line as well
};

/// The program name in a command line: its first word, without directories.
///
/// @param command the full command line
[[nodiscard]] std::string process_name(std::string_view command);

/// Reads the machine and turns each reading into a `Model`, remembering what the next one needs.
class LiveSampler {
public:
    /// Prepares the collectors and loads the unit list.
    ///
    /// @param history_len samples kept for sparklines
    /// @return the sampler, or the error of the first source that cannot be set up
    [[nodiscard]] static sources::Reading<LiveSampler> create(std::size_t history_len);

    /// Reads the machine once and builds the model; usage reads zero on the first call.
    ///
    /// @return the model, or the error of the reading that fails
    [[nodiscard]] sources::Reading<tui::Model> sample();

    /// Replaces the unit list shown in the Services tab.
    ///
    /// @param services the units, or why they could not be listed
    void set_services(tui::Shown<core::UnitList> services);

private:
    LiveSampler(sources::SystemCollector collector, ModelBuilder builder);

    sources::SystemCollector collector_;
    ModelBuilder builder_;
};

/// Takes two samples one interval apart (usage needs a delta) and returns the second as JSON.
///
/// @param settings sampling interval and history length
/// @param commands whether full command lines are included
/// @return the JSON document, or the error of the first reading that fails
[[nodiscard]] sources::Reading<core::Json> capture(const Settings& settings, CommandLines commands);

/// The JSON form of one sample.
///
/// @param model the sample
/// @param commands whether full command lines are included
[[nodiscard]] core::Json model_json(const tui::Model& model, CommandLines commands);

/// The JSON form of one process.
///
/// @param process the process row
/// @param commands whether the full command line is included
[[nodiscard]] core::Json process_json(const tui::ProcessRow& process, CommandLines commands);

/// The JSON form of one systemd unit.
///
/// @param unit the unit row
[[nodiscard]] core::Json unit_json(const core::UnitRow& unit);

/// The JSON form of the network interfaces of a sample.
///
/// @param model the sample
[[nodiscard]] core::Json network_json(const tui::Model& model);

/// The JSON form of the disks of a sample.
///
/// @param model the sample
[[nodiscard]] core::Json disks_json(const tui::Model& model);

/// The JSON form of slices, services and scopes.
///
/// @param rows the cgroup rows, in the order to write them
[[nodiscard]] core::Json cgroups_json(const std::vector<tui::CgroupRow>& rows);

/// The JSON form of the mounted filesystems of a sample.
///
/// @param model the sample
[[nodiscard]] core::Json mounts_json(const tui::Model& model);

} // namespace borba::app
