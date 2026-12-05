/// @file
/// The recorder: a short memory of recent samples, so the screen can go back in time.
///
/// By default it is a queue that keeps the last few minutes and forgets the oldest sample as a
/// new one arrives. Only the heaviest processes of each sample are kept, so a few minutes cost a
/// few megabytes.

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>

#include "borba/tui/model.hpp"

namespace borba::tui {

/// What happens to samples that fall out of the window.
enum class RecorderMode : std::uint8_t {
    Rolling,   ///< they are forgotten: only the last `window_seconds` are kept
    Permanent, ///< they are also written to a file that is never trimmed
};

/// The name of a mode in files and on screen.
///
/// @param mode the mode
[[nodiscard]] std::string_view recorder_mode_name(RecorderMode mode) noexcept;

/// The mode with a name.
///
/// @param name `rolling` or `permanent`
[[nodiscard]] std::optional<RecorderMode> recorder_mode_from_name(std::string_view name) noexcept;

/// Shortest and longest window that can be asked for, in seconds.
inline constexpr std::uint32_t MIN_WINDOW_SECONDS = 30;
inline constexpr std::uint32_t MAX_WINDOW_SECONDS = 3'600;
/// The window used unless configured: three minutes.
inline constexpr std::uint32_t DEFAULT_WINDOW_SECONDS = 180;
/// Smallest and largest cap on the permanent file, in megabytes.
inline constexpr std::uint32_t MIN_RECORDING_MEGABYTES = 1;
inline constexpr std::uint32_t MAX_RECORDING_MEGABYTES = 4'096;
/// The cap used unless configured.
inline constexpr std::uint32_t DEFAULT_RECORDING_MEGABYTES = 256;
/// Fewest and most processes kept per sample (by CPU and, separately, by memory).
inline constexpr std::uint32_t MIN_KEPT_PROCESSES = 5;
inline constexpr std::uint32_t MAX_KEPT_PROCESSES = 200;
/// How many are kept unless configured.
inline constexpr std::uint32_t DEFAULT_KEPT_PROCESSES = 40;
/// How much a window may change per step on screen, in seconds.
inline constexpr std::uint32_t WINDOW_STEP_SECONDS = 30;

/// What the person can choose about recording.
struct RecorderSettings {
    bool enabled = false;                                  ///< whether samples are being recorded
    RecorderMode mode = RecorderMode::Rolling;             ///< what happens to old samples
    std::uint32_t window_seconds = DEFAULT_WINDOW_SECONDS; ///< how far back the queue reaches
    std::uint32_t max_megabytes = DEFAULT_RECORDING_MEGABYTES; ///< cap of the permanent file
    std::uint32_t kept_processes = DEFAULT_KEPT_PROCESSES;     ///< processes kept per sample

    [[nodiscard]] bool operator==(const RecorderSettings&) const noexcept = default;
};

/// A sample with the moment it was taken.
struct Recorded {
    std::chrono::system_clock::time_point at; ///< when it was taken
    Model model;                              ///< what it showed, reduced to the heaviest processes

    [[nodiscard]] bool operator==(const Recorded&) const noexcept = default;
};

/// `model` with only the heaviest processes: the `count` that use most CPU and the `count` that
/// use most memory (a process in both is kept once). Order and everything else are unchanged.
///
/// @param model the sample
/// @param count how many to keep by each measure
[[nodiscard]] Model reduced_for_recording(const Model& model, std::size_t count);

/// What the Recording tab shows about the recorder.
struct RecordingView {
    RecorderSettings settings;              ///< the current choices
    std::size_t samples = 0;                ///< samples held in the queue
    std::chrono::seconds span{0};           ///< how far back the queue reaches
    std::size_t bytes = 0;                  ///< rough size of the queue in memory
    std::optional<std::string> file;        ///< the permanent file being written, if any
    std::uint64_t file_bytes = 0;           ///< how much of it has been written
    std::optional<std::string> last_export; ///< where the last export went

    [[nodiscard]] bool operator==(const RecordingView&) const noexcept = default;
};

/// The queue of recent samples.
class Recorder {
public:
    /// Applies a new window; samples that fall outside it go at the next `push`.
    ///
    /// @param window how far back the queue reaches
    void set_window(std::chrono::seconds window) noexcept {
        window_ = window;
    }

    /// Adds a sample and forgets those older than the window.
    ///
    /// When the clock was set back (`at` is earlier than the newest held sample), the held
    /// samples belong to a timeline that no longer exists and are forgotten, because measuring
    /// their age against the new time would keep them for as long as the clock was set back.
    ///
    /// @param at when the sample was taken
    /// @param model the sample, already reduced
    void push(std::chrono::system_clock::time_point at, Model model);

    /// Forgets everything.
    void clear() noexcept {
        samples_.clear();
    }

    /// The samples, oldest first.
    [[nodiscard]] const std::deque<Recorded>& samples() const noexcept {
        return samples_;
    }

    /// How far back the oldest sample is from the newest.
    [[nodiscard]] std::chrono::seconds span() const noexcept;

    /// A rough size in memory, for showing on screen.
    [[nodiscard]] std::size_t approximate_bytes() const noexcept;

private:
    std::chrono::seconds window_{DEFAULT_WINDOW_SECONDS};
    std::deque<Recorded> samples_;
};

} // namespace borba::tui
