/// @file
/// Graphics cards: PCI vendor identifiers, sysfs text and `nvidia-smi` output.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "borba/core/bytes.hpp"
#include "borba/core/memory.hpp"

namespace borba::core {

/// Who makes a graphics card, from its PCI vendor identifier.
struct GpuVendor {
    /// The makers the program knows by name.
    enum class Kind : std::uint8_t {
        Nvidia, ///< PCI vendor `0x10de`
        Amd,    ///< AMD / ATI, PCI vendor `0x1002`
        Intel,  ///< PCI vendor `0x8086`
        Other,  ///< any other vendor; `pci_id` says which
    };

    Kind kind;
    std::uint16_t pci_id; ///< the PCI vendor identifier

    /// The vendor for a PCI vendor identifier.
    ///
    /// @param id the 16-bit PCI vendor identifier
    [[nodiscard]] static GpuVendor from_pci_id(std::uint16_t id) noexcept;

    [[nodiscard]] constexpr bool operator==(const GpuVendor&) const noexcept = default;
};

/// What is known about one graphics card; every reading may be missing.
struct GpuCard {
    std::string name;                  ///< marketing name when known, else the PCI address
    GpuVendor vendor;                  ///< who makes it
    std::optional<std::string> driver; ///< kernel driver bound to it
    std::optional<std::uint32_t> utilization_percent; ///< share of time the card was busy
    std::optional<Bytes> memory_used;                 ///< video memory in use
    std::optional<Bytes> memory_total;                ///< video memory installed
    std::optional<MilliCelsius> temperature;          ///< core temperature

    [[nodiscard]] bool operator==(const GpuCard&) const noexcept = default;
};

/// Parses a PCI identifier file such as `/sys/class/drm/card0/device/vendor` (`0x10de`).
///
/// @param text contents of the file
/// @return the identifier, or `std::nullopt` when the text is not `0x` plus up to four hex digits
[[nodiscard]] std::optional<std::uint16_t> parse_pci_id(std::string_view text) noexcept;

/// The value of `key` in `uevent` text (`DRIVER=amdgpu`).
///
/// @param text contents of a `uevent` file
/// @param key variable name, without the `=`
/// @return the value, valid while `text` lives; `std::nullopt` when the key is absent
[[nodiscard]] std::optional<std::string_view>
uevent_value(std::string_view text, std::string_view key) noexcept;

/// Parses `nvidia-smi --query-gpu=name,utilization.gpu,memory.used,memory.total,temperature.gpu
/// --format=csv,noheader,nounits`; rows that do not have five fields are left out and a field the
/// card cannot report (`[N/A]`) becomes empty.
///
/// @param csv standard output of the command
[[nodiscard]] std::vector<GpuCard> parse_nvidia_smi(std::string_view csv);

} // namespace borba::core
