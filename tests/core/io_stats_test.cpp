#include <catch2/catch_test_macros.hpp>

#include "borba/core/io_stats.hpp"

namespace borba::core {
namespace {

constexpr std::string_view NET =
    "Inter-|   Receive                 |  Transmit\n"
    " face |bytes    packets errs drop fifo frame compressed multicast|bytes packets\n"
    "    lo: 1860215392 7927970 0 0 0 0 0 0 1860215393 7927970 0 0 0 0 0 0\n"
    "  eno1: 5 0 0 0 0 0 0 0 7 0 0 0 0 0 0 0\n";

TEST_CASE("io: parses the received and transmitted bytes") {
    const auto interfaces = parse_net_dev(NET);
    REQUIRE(interfaces.has_value());
    REQUIRE(interfaces->size() == 2);
    CHECK(interfaces->at(0).interface() == "lo");
    CHECK(interfaces->at(0).received() == Bytes(1'860'215'392));
    CHECK(interfaces->at(0).sent() == Bytes(1'860'215'393));
    CHECK(interfaces->at(1).sent() == Bytes(7));
}

TEST_CASE("io: net dev rejects short and garbled lines") {
    CHECK(parse_net_dev("h1\nh2\n eno1: 1 2 3\n") == std::unexpected(IoStatsError::MissingField));
    CHECK(
        parse_net_dev("h1\nh2\n eno1: x 0 0 0 0 0 0 0 7 0\n") ==
        std::unexpected(IoStatsError::InvalidNumber));
}

TEST_CASE("io: diskstats converts sectors to bytes") {
    const auto disks = parse_diskstats(
        " 259 0 nvme0n1 857457 68919 183638962 322221 1556943 2650 86322028 2329621 0 1 2\n");
    REQUIRE(disks.has_value());
    REQUIRE(disks->size() == 1);
    CHECK(disks->at(0).device() == "nvme0n1");
    CHECK(disks->at(0).read() == Bytes(183'638'962ULL * 512));
    CHECK(disks->at(0).written() == Bytes(86'322'028ULL * 512));
    CHECK(parse_diskstats(" 1 2 sda 1 2 3\n") == std::unexpected(IoStatsError::MissingField));
    CHECK(
        parse_diskstats(" 1 2 sda 1 2 x 4 5 6 7\n") ==
        std::unexpected(IoStatsError::InvalidNumber));
}

TEST_CASE("io: a rate needs forward time and a forward counter") {
    using std::chrono::milliseconds;
    CHECK(bytes_per_second(Bytes(0), Bytes(500), milliseconds(500)) == BytesPerSecond(1'000));
    CHECK_FALSE(bytes_per_second(Bytes(5), Bytes(1), milliseconds(1'000)).has_value());
    CHECK_FALSE(bytes_per_second(Bytes(0), Bytes(1), milliseconds(0)).has_value());
    CHECK(format_rate(BytesPerSecond(2'048)) == "2.0K/s");
}

TEST_CASE("io: mounts keep block devices and decode escapes") {
    const auto mounts = parse_mounts(
        "proc /proc proc rw 0 0\n/dev/loop3 /snap/x squashfs ro 0 0\n"
        "/dev/sda1 /mnt/my\\040disk ext4 rw 0 0\n/dev/sdb1 /odd\\04 ext4 rw 0 0\n"
        "tmpfs /run tmpfs rw 0 0\nshort\n");
    REQUIRE(mounts.size() == 2);
    CHECK(mounts.at(0).mount_point() == "/mnt/my disk");
    CHECK(mounts.at(0).fs_type() == "ext4");
    CHECK(mounts.at(1).mount_point() == "/odd\\04");
}

} // namespace
} // namespace borba::core
