/// @file
/// What happens when an alert fires: a desktop notification and a command, both optional.
///
/// Neither goes through a shell. The command is a list of words run directly, so nothing a
/// process is called can turn into another command.

#pragma once

#include <chrono>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "borba/app/alert_watcher.hpp"
#include "borba/tui/alerts.hpp"
#include "borba/tui/model.hpp"

namespace borba::app {

/// How many of the heaviest processes `{top}` lists.
inline constexpr std::size_t TOP_PROCESSES = 3;

/// The longest an action may run before it is ended.
inline constexpr std::chrono::milliseconds ACTION_TIMEOUT{10'000};

/// Replaces `{kind}`, `{value}`, `{threshold}` and `{top}` in `text`.
///
/// @param text one word of the command
/// @param firing the alert that fired
/// @param top the heaviest processes, already worded
[[nodiscard]] std::string
expand_placeholders(std::string_view text, const Firing& firing, std::string_view top);

/// The command with every word expanded.
///
/// @param words the configured command
/// @param firing the alert that fired
/// @param top the heaviest processes, already worded
[[nodiscard]] std::vector<std::string>
expand_command(const std::vector<std::string>& words, const Firing& firing, std::string_view top);

/// The processes that weigh most on what the alert is about, as `name 45.0%, other 12.0%`.
///
/// Alerts about memory list resident memory; the others list CPU. Names have control characters
/// replaced, so they are safe to put in a notification.
///
/// @param model the sample
/// @param kind what the alert is about
/// @param count how many processes to list
[[nodiscard]] std::string
top_processes(const tui::Model& model, tui::AlertKind kind, std::size_t count);

/// Runs a program with no input and no output, waiting for it up to `timeout`.
///
/// @param words program and arguments; no shell is involved
/// @param timeout how long to wait before ending it
/// @return nothing when it exits with status zero, or a sentence saying what happened
[[nodiscard]] std::expected<void, std::string>
run_quietly(const std::vector<std::string>& words, std::chrono::milliseconds timeout);

/// Carries out what the settings ask for, on the calling thread: the notification first, then
/// the command. A failure of one does not stop the other.
///
/// @param settings what to do
/// @param firing the alert that fired
/// @param top the heaviest processes, already worded
/// @return nothing when everything asked for worked, or the failures joined in one sentence
[[nodiscard]] std::expected<void, std::string>
run_alert_action(const tui::AlertSettings& settings, const Firing& firing, std::string_view top);

} // namespace borba::app
