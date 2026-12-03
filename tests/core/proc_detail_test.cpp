#include <catch2/catch_test_macros.hpp>

#include "borba/core/proc_detail.hpp"

namespace borba::core {
namespace {

constexpr std::uint64_t ONE_MIB = 1'048'576;

TEST_CASE("proc detail: every kind of fd target is told apart") {
    CHECK(classify_fd_target("socket:[7]") == FdKind{fd_kind::Socket{7}});
    CHECK(classify_fd_target("pipe:[8]") == FdKind{fd_kind::Pipe{}});
    CHECK(classify_fd_target("anon_inode:[eventpoll]") == FdKind{fd_kind::Anonymous{"eventpoll"}});
    CHECK(classify_fd_target("anon_inode:inotify") == FdKind{fd_kind::Anonymous{"inotify"}});
    CHECK(classify_fd_target("/dev/null") == FdKind{fd_kind::Path{"/dev/null"}});
    CHECK(
        classify_fd_target("/tmp/gone (deleted)") == FdKind{fd_kind::Path{"/tmp/gone (deleted)"}});
    CHECK(classify_fd_target("net:[4026531840]") == FdKind{fd_kind::Other{"net:[4026531840]"}});
}

TEST_CASE("proc detail: limits split name, soft, hard and unit") {
    const std::vector<Limit> limits = parse_limits(
        "Limit                     Soft Limit           Hard Limit           Units     \n"
        "Max cpu time              unlimited            unlimited            seconds   \n"
        "Max open files            1024                 524288               files     \n"
        "Max processes             62318                62318                processes \n"
        "Max nice priority         0                    0                    \n");
    REQUIRE(limits.size() == 4);
    CHECK(limits.at(1).name == "Max open files");
    CHECK(limits.at(1).soft == "1024");
    CHECK(limits.at(1).hard == "524288");
    CHECK(limits.at(1).unit == "files");
    CHECK(limits.at(0).soft == "unlimited");
    CHECK(limits.at(3).unit.empty());
}

TEST_CASE("proc detail: short or empty limit text is ignored") {
    CHECK(parse_limits("").empty());
    CHECK(parse_limits("header\nshort\n").empty());
}

TEST_CASE("proc detail: status sizes are converted from kibibytes") {
    constexpr std::string_view TEXT =
        "Name:\tfoo\nVmPeak:\t  2048 kB\nVmRSS:\t  1024 kB\nVmSwap:\t     0 kB\n";
    CHECK(status_size(TEXT, "VmRSS") == Bytes(ONE_MIB));
    CHECK(status_size(TEXT, "VmSwap") == Bytes(0));
    CHECK_FALSE(status_size(TEXT, "VmData").has_value());
    CHECK_FALSE(status_size("VmRSS: lots kB", "VmRSS").has_value());
}

} // namespace
} // namespace borba::core
