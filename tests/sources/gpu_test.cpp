#include <catch2/catch_test_macros.hpp>

#include "borba/sources/gpu.hpp"

#include "fixture.hpp"

namespace borba::sources {
namespace {

using testing::TempTree;

TEST_CASE("gpu: only card devices count, not connectors or render nodes") {
    CHECK(is_card_name("card0"));
    CHECK(is_card_name("card12"));
    for (const std::string_view name : {"card", "card0-DP-1", "renderD128", "version", "cardx"}) {
        INFO(name);
        CHECK_FALSE(is_card_name(name));
    }
}

TEST_CASE("gpu: a fake amd card is read from sysfs files") {
    const TempTree tree;
    tree.write("card0/device/vendor", "0x1002\n");
    tree.write("card0/device/uevent", "DRIVER=amdgpu\nPCI_SLOT_NAME=0000:03:00.0\n");
    tree.write("card0/device/gpu_busy_percent", "37\n");
    tree.write("card0/device/mem_info_vram_used", "1048576\n");
    tree.write("card0/device/mem_info_vram_total", "8589934592\n");
    tree.write("card0/device/hwmon/hwmon3/temp1_input", "61000\n");
    tree.directory("card0-DP-1");

    const auto cards = sysfs_cards(tree.root().string());

    REQUIRE(cards.size() == 1);
    const core::GpuCard& card = cards.at(0);
    CHECK(card.vendor.kind == core::GpuVendor::Kind::Amd);
    CHECK(card.driver == "amdgpu");
    CHECK(card.name == "0000:03:00.0");
    CHECK(card.utilization_percent == 37U);
    CHECK(card.memory_used == core::Bytes(1'048'576));
    CHECK(card.temperature->rounded_degrees() == 61);
}

TEST_CASE("gpu: a machine without drm has no cards") {
    const GpuReport report = collect_gpus_in("/nonexistent-drm");
    // nvidia-smi may exist on the host running the tests; only the sysfs part is fake.
    for (const core::GpuCard& card : report.cards()) {
        CHECK(card.vendor.kind == core::GpuVendor::Kind::Nvidia);
    }
}

} // namespace
} // namespace borba::sources
