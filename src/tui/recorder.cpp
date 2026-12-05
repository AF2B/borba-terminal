#include "borba/tui/recorder.hpp"

#include <algorithm>
#include <unordered_set>
#include <utility>
#include <vector>

namespace borba::tui {

namespace {

constexpr std::size_t BYTES_PER_SAMPLE = 2'048; // totals, histories, interfaces and mounts
constexpr std::size_t BYTES_PER_PROCESS = 256;  // one process row with its short texts

/// The positions of the `count` largest rows by `key`.
template <typename Key>
std::vector<std::size_t> heaviest(const std::vector<ProcessRow>& rows, std::size_t count, Key key) {
    std::vector<std::size_t> positions(rows.size());
    for (std::size_t index = 0; index < positions.size(); ++index) {
        positions[index] = index;
    }
    const std::size_t shown = std::min(count, positions.size());
    std::ranges::partial_sort(
        positions,
        positions.begin() + static_cast<std::ptrdiff_t>(shown),
        [&rows, &key](std::size_t left, std::size_t right) {
            return key(rows[left]) > key(rows[right]);
        });
    positions.resize(shown);
    return positions;
}

} // namespace

std::string_view recorder_mode_name(RecorderMode mode) noexcept {
    switch (mode) {
    case RecorderMode::Rolling:
        return "rolling";
    case RecorderMode::Permanent:
        return "permanent";
    }
    std::unreachable();
}

std::optional<RecorderMode> recorder_mode_from_name(std::string_view name) noexcept {
    if (name == recorder_mode_name(RecorderMode::Rolling)) {
        return RecorderMode::Rolling;
    }
    if (name == recorder_mode_name(RecorderMode::Permanent)) {
        return RecorderMode::Permanent;
    }
    return std::nullopt;
}

Model reduced_for_recording(const Model& model, std::size_t count) {
    std::unordered_set<std::size_t> kept;
    for (const std::size_t position :
         heaviest(model.processes, count, [](const ProcessRow& row) { return row.cpu.get(); })) {
        kept.insert(position);
    }
    for (const std::size_t position :
         heaviest(model.processes, count, [](const ProcessRow& row) { return row.memory.get(); })) {
        kept.insert(position);
    }

    Model reduced = model;
    reduced.processes.clear();
    reduced.processes.reserve(kept.size());
    for (std::size_t index = 0; index < model.processes.size(); ++index) {
        if (kept.contains(index)) {
            reduced.processes.push_back(model.processes[index]);
        }
    }
    return reduced;
}

void Recorder::push(std::chrono::system_clock::time_point at, Model model) {
    if (!samples_.empty() && at < samples_.back().at) {
        samples_.clear();
    }
    samples_.push_back(Recorded{at, std::move(model)});
    while (!samples_.empty() && at - samples_.front().at > window_) {
        samples_.pop_front();
    }
}

std::chrono::seconds Recorder::span() const noexcept {
    if (samples_.size() < 2) {
        return std::chrono::seconds{0};
    }
    return std::chrono::duration_cast<std::chrono::seconds>(
        samples_.back().at - samples_.front().at);
}

std::size_t Recorder::approximate_bytes() const noexcept {
    std::size_t bytes = 0;
    for (const Recorded& sample : samples_) {
        bytes += BYTES_PER_SAMPLE + (sample.model.processes.size() * BYTES_PER_PROCESS);
    }
    return bytes;
}

} // namespace borba::tui
