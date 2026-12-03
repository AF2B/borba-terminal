#include <algorithm>
#include <array>

#include <catch2/catch_test_macros.hpp>

#include "borba/core/tree.hpp"

namespace borba::core {
namespace {

PidLink link(std::uint32_t pid, std::uint32_t parent) {
    return {Pid(pid), Pid(parent)};
}

TEST_CASE("tree: children follow their parent with depth") {
    const std::array<PidLink, 4> links = {link(1, 0), link(5, 1), link(3, 1), link(9, 5)};
    std::vector<std::pair<std::uint32_t, std::size_t>> order;
    for (const TreeRow& row : order_as_tree(links)) {
        order.emplace_back(links.at(row.index()).pid.get(), row.depth());
    }
    const std::vector<std::pair<std::uint32_t, std::size_t>> expected = {
        {1, 0}, {3, 1}, {5, 1}, {9, 2}};
    CHECK(order == expected);
}

TEST_CASE("tree: the documented example puts siblings in pid order") {
    const std::array<PidLink, 3> links = {link(30, 10), link(10, 1), link(20, 10)};
    const std::vector<TreeRow> expected = {TreeRow(1, 0), TreeRow(2, 1), TreeRow(0, 1)};
    CHECK(order_as_tree(links) == expected);
}

TEST_CASE("tree: a missing parent makes a root and a self parent is not a loop") {
    const std::array<PidLink, 2> links = {link(7, 999), link(8, 8)};
    const std::vector<TreeRow> rows = order_as_tree(links);
    REQUIRE(rows.size() == 2);
    for (const TreeRow& row : rows) {
        CHECK(row.depth() == 0);
    }
}

TEST_CASE("tree: a parent cycle still lists every process once") {
    const std::array<PidLink, 2> links = {link(1, 2), link(2, 1)};
    std::vector<std::size_t> seen;
    for (const TreeRow& row : order_as_tree(links)) {
        seen.push_back(row.index());
    }
    std::ranges::sort(seen);
    CHECK(seen == std::vector<std::size_t>{0, 1});
}

TEST_CASE("tree: empty input gives an empty tree") {
    CHECK(order_as_tree(std::span<const PidLink>{}).empty());
}

TEST_CASE("history: it is bounded and ordered") {
    History<int> history(3);
    CHECK(history.empty());
    for (int value = 1; value <= 5; ++value) {
        history.push(value);
    }
    CHECK(history.size() == 3);
    CHECK(history.latest() == 5);
    CHECK(history.values() == std::deque<int>{3, 4, 5});
}

TEST_CASE("history: zero capacity stays empty") {
    History<int> history(0);
    history.push(1);
    CHECK(history.empty());
    CHECK_FALSE(history.latest().has_value());
}

} // namespace
} // namespace borba::core
