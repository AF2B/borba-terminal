#include "borba/sources/gpu.hpp"

#include <algorithm>

#include "borba/core/text.hpp"
#include "borba/sources/command.hpp"
#include "borba/sources/files.hpp"

namespace borba::sources {

namespace {

constexpr std::string_view DRM_ROOT = "/sys/class/drm";
constexpr std::string_view CARD_PREFIX = "card";
constexpr std::string_view DEVICE_DIR = "device";
constexpr std::string_view HWMON_DIR = "hwmon";
constexpr std::string_view TEMPERATURE_FILE = "temp1_input";
constexpr std::string_view NVIDIA_QUERY =
    "--query-gpu=name,utilization.gpu,memory.used,memory.total,temperature.gpu";
constexpr std::string_view NVIDIA_FORMAT = "--format=csv,noheader,nounits";

std::optional<std::string> text_of(const std::string& path) {
    auto text = read_text(path);
    return text.has_value() ? std::optional<std::string>(std::move(*text)) : std::nullopt;
}

std::optional<std::uint64_t> number_of(const std::string& path) {
    const auto text = text_of(path);
    return text.has_value() ? core::parse_number<std::uint64_t>(core::trim(*text)) : std::nullopt;
}

std::optional<core::MilliCelsius> temperature_of(const std::string& device) {
    const auto monitors = list_directory(device + '/' + std::string(HWMON_DIR));
    if (!monitors.has_value()) {
        return std::nullopt;
    }
    for (const std::string& monitor : *monitors) {
        const auto text = text_of(
            device + '/' + std::string(HWMON_DIR) + '/' + monitor + '/' +
            std::string(TEMPERATURE_FILE));
        if (!text.has_value()) {
            continue;
        }
        if (const auto parsed = core::parse_millicelsius(*text)) {
            return *parsed;
        }
    }
    return std::nullopt;
}

std::optional<core::GpuCard> read_card(const std::string& device, const std::string& card_name) {
    const auto vendor_text = text_of(device + "/vendor");
    const auto vendor_id =
        vendor_text.has_value() ? core::parse_pci_id(*vendor_text) : std::nullopt;
    if (!vendor_id.has_value()) {
        return std::nullopt;
    }
    const std::string uevent = text_of(device + "/uevent").value_or(std::string{});

    const auto utilization = number_of(device + "/gpu_busy_percent");
    const auto used = number_of(device + "/mem_info_vram_used");
    const auto total = number_of(device + "/mem_info_vram_total");
    const auto driver = core::uevent_value(uevent, "DRIVER");
    return core::GpuCard{
        .name = std::string(core::uevent_value(uevent, "PCI_SLOT_NAME").value_or(card_name)),
        .vendor = core::GpuVendor::from_pci_id(*vendor_id),
        .driver =
            driver.has_value() ? std::optional<std::string>(std::string(*driver)) : std::nullopt,
        .utilization_percent =
            utilization.has_value() && *utilization <= UINT32_MAX
                ? std::optional<std::uint32_t>(static_cast<std::uint32_t>(*utilization))
                : std::nullopt,
        .memory_used =
            used.has_value() ? std::optional<core::Bytes>(core::Bytes(*used)) : std::nullopt,
        .memory_total =
            total.has_value() ? std::optional<core::Bytes>(core::Bytes(*total)) : std::nullopt,
        .temperature = temperature_of(device),
    };
}

} // namespace

bool is_card_name(std::string_view name) noexcept {
    const auto rest = core::strip_prefix(name, CARD_PREFIX);
    return rest.has_value() && core::all_ascii_digits(*rest);
}

std::vector<core::GpuCard> sysfs_cards(const std::string& drm_root) {
    const auto listing = list_directory(drm_root);
    if (!listing.has_value()) {
        return {};
    }
    std::vector<std::string> names;
    for (const std::string& name : *listing) {
        if (is_card_name(name)) {
            names.push_back(name);
        }
    }
    std::ranges::sort(names);

    std::vector<core::GpuCard> cards;
    for (const std::string& name : names) {
        if (auto card = read_card(drm_root + '/' + name + '/' + std::string(DEVICE_DIR), name)) {
            cards.push_back(std::move(*card));
        }
    }
    return cards;
}

GpuReport collect_gpus() {
    return collect_gpus_in(std::string(DRM_ROOT));
}

GpuReport collect_gpus_in(const std::string& drm_root) {
    std::vector<core::GpuCard> smi_cards;
    std::optional<CommandError> nvidia_error;
    const auto smi = run("nvidia-smi", {NVIDIA_QUERY, NVIDIA_FORMAT});
    if (smi.has_value()) {
        smi_cards = core::parse_nvidia_smi(*smi);
    } else {
        const auto* spawn = std::get_if<command_error::Spawn>(&smi.error());
        if (spawn == nullptr || !spawn->failure.is_not_found()) {
            nvidia_error = smi.error();
        }
    }

    std::vector<core::GpuCard> cards;
    for (core::GpuCard& card : sysfs_cards(drm_root)) {
        // nvidia-smi knows more than sysfs about NVIDIA cards: prefer it when it answered.
        const bool is_nvidia = card.vendor.kind == core::GpuVendor::Kind::Nvidia;
        if (smi_cards.empty() || !is_nvidia) {
            cards.push_back(std::move(card));
        }
    }
    cards.insert(cards.end(), smi_cards.begin(), smi_cards.end());
    return GpuReport(std::move(cards), std::move(nvidia_error));
}

} // namespace borba::sources
