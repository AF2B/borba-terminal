#include "borba/core/gpu.hpp"

#include <array>

#include "borba/core/checked.hpp"
#include "borba/core/text.hpp"

namespace borba::core {

namespace {

constexpr std::string_view PCI_ID_PREFIX = "0x";
constexpr int HEX_RADIX = 16;
constexpr std::uint16_t VENDOR_NVIDIA = 0x10de;
constexpr std::uint16_t VENDOR_AMD = 0x1002;
constexpr std::uint16_t VENDOR_INTEL = 0x8086;
constexpr char CSV_SEPARATOR = ',';
constexpr std::size_t NVIDIA_FIELDS = 5;
constexpr std::uint64_t KIB_PER_MIB = 1'024;
constexpr std::int32_t MILLI_PER_DEGREE = 1'000;
constexpr char NOT_AVAILABLE_MARK = '[';
constexpr char UEVENT_SEPARATOR = '=';
constexpr std::string_view NVIDIA_DRIVER = "nvidia";

std::optional<std::uint32_t> number(std::string_view field) {
    if (field.starts_with(NOT_AVAILABLE_MARK)) {
        return std::nullopt;
    }
    return parse_number<std::uint32_t>(field);
}

std::optional<Bytes> mebibytes(std::string_view field) {
    const auto mib = number(field);
    if (!mib.has_value()) {
        return std::nullopt;
    }
    const auto kib = checked_mul(*mib, KIB_PER_MIB);
    return kib.has_value() ? Bytes::from_kib(*kib) : std::nullopt;
}

std::optional<MilliCelsius> degrees(std::string_view field) {
    const auto value = number(field);
    if (!value.has_value() || *value > static_cast<std::uint32_t>(INT32_MAX / MILLI_PER_DEGREE)) {
        return std::nullopt;
    }
    return MilliCelsius(static_cast<std::int32_t>(*value) * MILLI_PER_DEGREE);
}

std::optional<GpuCard> parse_nvidia_row(std::string_view line) {
    std::array<std::string_view, NVIDIA_FIELDS> fields{};
    std::string_view rest = line;
    for (std::size_t index = 0; index < NVIDIA_FIELDS; ++index) {
        const std::size_t split = rest.find(CSV_SEPARATOR);
        const bool last = index + 1 == NVIDIA_FIELDS;
        if ((split == std::string_view::npos) != last) {
            return std::nullopt;
        }
        fields[index] = trim(rest.substr(0, split));
        rest = split == std::string_view::npos ? std::string_view{} : rest.substr(split + 1);
    }
    const auto [name, utilization, used, total, temperature] = fields;
    return GpuCard{
        .name = std::string(name),
        .vendor = GpuVendor::from_pci_id(VENDOR_NVIDIA),
        .driver = std::string(NVIDIA_DRIVER),
        .utilization_percent = number(utilization),
        .memory_used = mebibytes(used),
        .memory_total = mebibytes(total),
        .temperature = degrees(temperature),
    };
}

} // namespace

GpuVendor GpuVendor::from_pci_id(std::uint16_t id) noexcept {
    switch (id) {
    case VENDOR_NVIDIA:
        return {Kind::Nvidia, id};
    case VENDOR_AMD:
        return {Kind::Amd, id};
    case VENDOR_INTEL:
        return {Kind::Intel, id};
    default:
        return {Kind::Other, id};
    }
}

std::optional<std::uint16_t> parse_pci_id(std::string_view text) noexcept {
    const auto digits = strip_prefix(trim(text), PCI_ID_PREFIX);
    if (!digits.has_value()) {
        return std::nullopt;
    }
    return parse_number<std::uint16_t>(*digits, HEX_RADIX);
}

std::optional<std::string_view> uevent_value(std::string_view text, std::string_view key) noexcept {
    Lines lines(text);
    while (const auto line = lines.next()) {
        const auto pair = split_once(*line, UEVENT_SEPARATOR);
        if (pair.has_value() && pair->first == key) {
            return pair->second;
        }
    }
    return std::nullopt;
}

std::vector<GpuCard> parse_nvidia_smi(std::string_view csv) {
    std::vector<GpuCard> cards;
    Lines lines(csv);
    while (const auto line = lines.next()) {
        if (auto card = parse_nvidia_row(*line)) {
            cards.push_back(std::move(*card));
        }
    }
    return cards;
}

} // namespace borba::core
