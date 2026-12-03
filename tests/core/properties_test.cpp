/// Property tests: the parsers never crash and keep their promises on any input.
///
/// Inputs come from a generator with a fixed seed, so a failure reproduces exactly.

#include <algorithm>
#include <cstdint>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "borba/core/bytes.hpp"
#include "borba/core/containers.hpp"
#include "borba/core/cpu.hpp"
#include "borba/core/decimal.hpp"
#include "borba/core/identity.hpp"
#include "borba/core/io_stats.hpp"
#include "borba/core/json.hpp"
#include "borba/core/memory.hpp"
#include "borba/core/news.hpp"
#include "borba/core/process.hpp"
#include "borba/core/services.hpp"
#include "borba/core/sockets.hpp"
#include "borba/core/startup.hpp"
#include "borba/core/tree.hpp"

namespace borba::core {
namespace {

constexpr std::uint64_t SEED = 0x426F726261ULL;
constexpr int CASES = 1'500;
constexpr std::size_t MAX_TEXT_LENGTH = 400;
constexpr std::size_t MAX_COMM_LENGTH = 15;
constexpr std::uint32_t MAX_PID = 4'000'000;
constexpr std::uint32_t MAX_THREADS = 100'000;
constexpr std::uint32_t MAX_WHOLE = 1'000'000;
constexpr std::uint32_t MAX_FRACTION = 99;
constexpr std::uint64_t MAX_TICKS = 1'000'000'000;
constexpr std::uint64_t MAX_ELAPSED = 1'000'000;
constexpr std::uint64_t MAX_DROP = 1'000;
constexpr std::uint64_t PERMILLE_SCALE = 1'000;
constexpr std::size_t MAX_PROCESSES = 60;
constexpr std::uint32_t MAX_PARENT = 60;
constexpr std::size_t MAX_NAME_WORDS = 3;
constexpr std::size_t MAX_WORD_LENGTH = 8;

// Characters that make the parsers' lives hard: digits, separators, brackets and a few
// multi-byte sequences.
constexpr std::string_view ALPHABET =
    "0123456789 \t\n\r()[]{}:;,.=-+/\\\"'%<>abcdefXYZ_\xC3\xA9\xE2\x82\xAC\x01\x1B";

struct Random {
    std::mt19937_64 engine{SEED};

    std::uint64_t between(std::uint64_t low, std::uint64_t high) {
        return std::uniform_int_distribution<std::uint64_t>(low, high)(engine);
    }

    std::string text(std::size_t max_length, std::string_view alphabet) {
        std::string result;
        const std::size_t length = between(0, max_length);
        for (std::size_t index = 0; index < length; ++index) {
            result += alphabet[between(0, alphabet.size() - 1)];
        }
        return result;
    }

    std::string word(std::size_t max_length) {
        std::string result;
        const std::size_t length = between(1, max_length);
        for (std::size_t index = 0; index < length; ++index) {
            result += static_cast<char>('a' + between(0, 'z' - 'a'));
        }
        return result;
    }
};

TEST_CASE("properties: no parser crashes on arbitrary text") {
    Random random;
    for (int attempt = 0; attempt < CASES; ++attempt) {
        const std::string text = random.text(MAX_TEXT_LENGTH, ALPHABET);
        const std::string_view view = text;
        CHECK_NOTHROW((void)parse_process_stat(view));
        CHECK_NOTHROW((void)parse_cpu_stat(view));
        CHECK_NOTHROW((void)parse_meminfo(view));
        CHECK_NOTHROW((void)parse_loadavg(view));
        CHECK_NOTHROW((void)parse_uptime(view));
        CHECK_NOTHROW((void)parse_pressure(view));
        CHECK_NOTHROW((void)parse_net_dev(view));
        CHECK_NOTHROW((void)parse_diskstats(view));
        CHECK_NOTHROW((void)parse_upgrades(view));
        CHECK_NOTHROW((void)parse_cgroup_unit(view));
        CHECK_NOTHROW((void)package_name_from_dir(view));
        CHECK_NOTHROW((void)parse_mounts(view));
        CHECK_NOTHROW((void)parse_systemctl_units(view));
        CHECK_NOTHROW((void)UserTable::parse(view));
        CHECK_NOTHROW((void)Json::parse(view));
        CHECK_NOTHROW((void)parse_socket_table(view, SocketProtocol::Tcp6));
        CHECK_NOTHROW((void)parse_startup_blame(view));
        CHECK_NOTHROW((void)parse_news_feed(view));
        CHECK_NOTHROW((void)parse_container_list(view));
    }
}

TEST_CASE("properties: a well-formed stat line round-trips every field") {
    Random random;
    for (int attempt = 0; attempt < CASES; ++attempt) {
        const auto pid = static_cast<std::uint32_t>(random.between(1, MAX_PID));
        const auto parent = static_cast<std::uint32_t>(random.between(0, MAX_PID));
        const std::string comm = random.text(MAX_COMM_LENGTH, " abcXYZ019_-()");
        const std::uint64_t user = random.between(0, UINT64_MAX / 2);
        const std::uint64_t system = random.between(0, UINT64_MAX / 2);
        const auto threads = static_cast<std::uint32_t>(random.between(1, MAX_THREADS));
        const std::uint64_t start = random.between(0, UINT64_MAX);
        const auto rss = static_cast<std::int64_t>(random.between(0, INT64_MAX));

        const std::string line = std::to_string(pid) + " (" + comm + ") S " +
                                 std::to_string(parent) + " 1 1 0 -1 0 0 0 0 0 " +
                                 std::to_string(user) + " " + std::to_string(system) +
                                 " 0 0 20 0 " + std::to_string(threads) + " 0 " +
                                 std::to_string(start) + " 1 " + std::to_string(rss) + " 0";
        const auto sample = parse_process_stat(line);
        REQUIRE(sample.has_value());
        CHECK(sample->pid() == Pid(pid));
        CHECK(sample->parent() == Pid(parent));
        CHECK(sample->comm() == comm);
        CHECK(sample->cpu_ticks() == CpuTicks(user + system));
        CHECK(sample->threads().get() == threads);
        CHECK(sample->id().start_time().get() == start);
        CHECK(static_cast<std::int64_t>(sample->resident_pages().get()) == rss);
    }
}

TEST_CASE("properties: hundredths round-trip through text") {
    Random random;
    for (int attempt = 0; attempt < CASES; ++attempt) {
        const auto whole = static_cast<std::uint32_t>(random.between(0, MAX_WHOLE));
        const auto fraction = static_cast<std::uint32_t>(random.between(0, MAX_FRACTION));
        const std::string text =
            std::to_string(whole) + (fraction < 10 ? ".0" : ".") + std::to_string(fraction);
        const auto parsed = parse_hundredths(text);
        REQUIRE(parsed.has_value());
        CHECK(parsed->get() == whole * 100 + fraction);
        CHECK(format_hundredths(*parsed) == text);
    }
}

TEST_CASE("properties: byte formatting is total and the share is bounded") {
    Random random;
    for (int attempt = 0; attempt < CASES; ++attempt) {
        const Bytes value(random.between(0, UINT64_MAX));
        const Bytes total(random.between(0, UINT64_MAX));
        CHECK_FALSE(format_bytes(value).empty());
        CHECK(value.permille_of(total) <= PERMILLE_SCALE);
    }
}

TEST_CASE("properties: cpu usage equals the scaled delta whenever it fits") {
    Random random;
    for (int attempt = 0; attempt < CASES; ++attempt) {
        const std::uint64_t previous = random.between(0, MAX_TICKS);
        const std::uint64_t delta = random.between(0, MAX_TICKS);
        const std::uint64_t elapsed = random.between(1, MAX_ELAPSED);
        const SamplePair<CpuTicks> window{CpuTicks(previous), CpuTicks(previous + delta)};
        const auto usage = cpu_permille(window, ElapsedTicks(elapsed));
        REQUIRE(usage.has_value());
        CHECK(usage->get() == delta * PERMILLE_SCALE / elapsed);
    }
}

TEST_CASE("properties: counters that go backwards are always rejected") {
    Random random;
    for (int attempt = 0; attempt < CASES; ++attempt) {
        const std::uint64_t previous = random.between(1, UINT64_MAX);
        const std::uint64_t drop_by = std::min(random.between(1, MAX_DROP), previous);
        const std::uint64_t current = previous - drop_by;
        if (current >= previous) {
            continue;
        }
        const SamplePair<CpuTicks> window{CpuTicks(previous), CpuTicks(current)};
        CHECK_FALSE(cpu_permille(window, ElapsedTicks(random.between(1, MAX_DROP))).has_value());
    }
}

TEST_CASE("properties: the tree lists every process once and parents first") {
    Random random;
    for (int attempt = 0; attempt < CASES; ++attempt) {
        std::vector<PidLink> links;
        const std::size_t count = random.between(0, MAX_PROCESSES);
        for (std::size_t index = 0; index < count; ++index) {
            links.push_back(
                PidLink{
                    Pid(static_cast<std::uint32_t>(index + 1)),
                    Pid(static_cast<std::uint32_t>(random.between(0, MAX_PARENT))),
                });
        }

        const std::vector<TreeRow> rows = order_as_tree(links);

        std::vector<std::size_t> indices;
        for (const TreeRow& row : rows) {
            indices.push_back(row.index());
        }
        std::ranges::sort(indices);
        std::vector<std::size_t> expected(links.size());
        for (std::size_t index = 0; index < expected.size(); ++index) {
            expected[index] = index;
        }
        REQUIRE(indices == expected);

        std::unordered_map<std::size_t, std::size_t> position_of;
        for (std::size_t position = 0; position < rows.size(); ++position) {
            position_of[rows[position].index()] = position;
        }
        for (const TreeRow& row : rows) {
            const PidLink& link = links[row.index()];
            if (link.parent == link.pid) {
                continue;
            }
            for (std::size_t candidate = 0; candidate < links.size(); ++candidate) {
                if (links[candidate].pid != link.parent) {
                    continue;
                }
                const TreeRow& parent_row = rows[position_of[candidate]];
                if (parent_row.depth() < row.depth()) {
                    CHECK(position_of[candidate] < position_of[row.index()]);
                }
            }
        }
    }
}

TEST_CASE("properties: mount points with escaped spaces decode") {
    Random random;
    for (int attempt = 0; attempt < CASES; ++attempt) {
        std::string name = random.word(MAX_WORD_LENGTH);
        const std::size_t extra_words = random.between(0, MAX_NAME_WORDS - 1);
        for (std::size_t word = 0; word < extra_words; ++word) {
            name += ' ' + random.word(MAX_WORD_LENGTH);
        }
        std::string escaped;
        for (const char character : name) {
            escaped += character == ' ' ? std::string("\\040") : std::string(1, character);
        }
        const std::vector<Mount> mounts =
            parse_mounts("/dev/sda1 /mnt/" + escaped + " ext4 rw 0 0\n");
        REQUIRE(mounts.size() == 1);
        CHECK(mounts.at(0).mount_point() == "/mnt/" + name);
    }
}

} // namespace
} // namespace borba::core
