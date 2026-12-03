/// @file
/// Graphics cards: DRM devices under sysfs, plus `nvidia-smi` for NVIDIA readings.

#pragma once

#include <optional>
#include <string>
#include <vector>

#include "borba/core/gpu.hpp"
#include "borba/sources/error.hpp"

namespace borba::sources {

/// The graphics cards found, and why `nvidia-smi` gave no readings when it did not.
class GpuReport {
public:
    /// A report from known parts.
    ///
    /// @param cards one entry per card
    /// @param nvidia_error why NVIDIA readings are missing, when `nvidia-smi` is installed but
    /// failed
    GpuReport(std::vector<core::GpuCard> cards, std::optional<CommandError> nvidia_error)
        : cards_(std::move(cards))
        , nvidia_error_(std::move(nvidia_error)) {}

    /// One entry per card.
    [[nodiscard]] const std::vector<core::GpuCard>& cards() const noexcept {
        return cards_;
    }

    /// Why NVIDIA readings are missing: `nvidia-smi` is installed but failed. Empty when the tool
    /// is simply not installed.
    [[nodiscard]] const std::optional<CommandError>& nvidia_error() const noexcept {
        return nvidia_error_;
    }

private:
    std::vector<core::GpuCard> cards_;
    std::optional<CommandError> nvidia_error_;
};

/// Finds the graphics cards and reads what each one reports.
///
/// Missing hardware or tools are not errors: the report is simply shorter.
[[nodiscard]] GpuReport collect_gpus();

/// Same as `collect_gpus`, over another DRM directory.
///
/// @param drm_root the sysfs DRM directory (`/sys/class/drm`)
[[nodiscard]] GpuReport collect_gpus_in(const std::string& drm_root);

/// Whether a directory entry is a card (`card0`), not a connector (`card0-DP-1`) or render node.
///
/// @param name the entry name
[[nodiscard]] bool is_card_name(std::string_view name) noexcept;

/// The cards found under a DRM directory, without `nvidia-smi`.
///
/// @param drm_root the sysfs DRM directory
[[nodiscard]] std::vector<core::GpuCard> sysfs_cards(const std::string& drm_root);

} // namespace borba::sources
