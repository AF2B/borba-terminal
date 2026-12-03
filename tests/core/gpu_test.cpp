#include <array>

#include <catch2/catch_test_macros.hpp>

#include "borba/core/gpu.hpp"

namespace borba::core {
namespace {

constexpr std::uint64_t BYTES_PER_MIB = 1'048'576;

TEST_CASE("gpu: pci vendors map to names") {
    CHECK(GpuVendor::from_pci_id(0x10de).kind == GpuVendor::Kind::Nvidia);
    CHECK(GpuVendor::from_pci_id(0x1002).kind == GpuVendor::Kind::Amd);
    CHECK(GpuVendor::from_pci_id(0x8086).kind == GpuVendor::Kind::Intel);
    CHECK(GpuVendor::from_pci_id(0x1234) == GpuVendor{GpuVendor::Kind::Other, 0x1234});
}

TEST_CASE("gpu: pci ids parse with or without a newline and reject junk") {
    CHECK(parse_pci_id("0x10de\n") == 0x10de);
    CHECK(parse_pci_id("0x0001") == 1);
    const std::array<std::string_view, 5> junk = {"", "10de", "0x", "0xzzzz", "0x12345"};
    for (const std::string_view text : junk) {
        INFO(text);
        CHECK_FALSE(parse_pci_id(text).has_value());
    }
}

TEST_CASE("gpu: uevent values are found by their exact key") {
    constexpr std::string_view TEXT =
        "DRIVER=amdgpu\nPCI_CLASS=30000\nPCI_SLOT_NAME=0000:03:00.0\nMODALIAS=pci:x\n";
    CHECK(uevent_value(TEXT, "DRIVER") == "amdgpu");
    CHECK(uevent_value(TEXT, "PCI_SLOT_NAME") == "0000:03:00.0");
    CHECK_FALSE(uevent_value(TEXT, "DRIV").has_value());
    CHECK_FALSE(uevent_value("", "DRIVER").has_value());
}

TEST_CASE("gpu: nvidia-smi rows become cards") {
    const std::vector<GpuCard> cards = parse_nvidia_smi(
        "NVIDIA GeForce RTX 3060, 12, 1024, 12288, 45\n"
        "NVIDIA T400, [N/A], [N/A], 4096, [N/A]\nbroken, row\n");
    REQUIRE(cards.size() == 2);
    const GpuCard& first = cards.at(0);
    const GpuCard& second = cards.at(1);
    CHECK(first.name == "NVIDIA GeForce RTX 3060");
    CHECK(first.utilization_percent == 12U);
    CHECK(first.memory_used == Bytes(1'024 * BYTES_PER_MIB));
    CHECK(first.memory_total == Bytes(12'288 * BYTES_PER_MIB));
    CHECK(first.temperature->rounded_degrees() == 45);
    CHECK_FALSE(second.utilization_percent.has_value());
    CHECK_FALSE(second.memory_used.has_value());
    CHECK_FALSE(second.temperature.has_value());
    CHECK(second.vendor.kind == GpuVendor::Kind::Nvidia);
}

} // namespace
} // namespace borba::core
