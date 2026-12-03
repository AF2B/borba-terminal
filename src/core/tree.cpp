#include "borba/core/tree.hpp"

#include <algorithm>
#include <ranges>
#include <unordered_map>
#include <utility>

namespace borba::core {

namespace {

using Children = std::vector<std::vector<std::size_t>>;

void walk(
    std::size_t root,
    const Children& children,
    std::vector<bool>& visited,
    std::vector<TreeRow>& rows) {
    std::vector<std::pair<std::size_t, std::size_t>> stack{{root, 0}};

    while (!stack.empty()) {
        const auto [index, depth] = stack.back();
        stack.pop_back();
        if (index >= visited.size() || visited[index]) {
            continue;
        }
        visited[index] = true;
        rows.emplace_back(index, depth);
        for (const std::size_t child : std::views::reverse(children[index])) {
            stack.emplace_back(child, depth + 1);
        }
    }
}

} // namespace

std::vector<TreeRow> order_as_tree(std::span<const PidLink> links) {
    std::unordered_map<Pid, std::size_t> by_pid;
    by_pid.reserve(links.size());
    for (std::size_t index = 0; index < links.size(); ++index) {
        by_pid.insert_or_assign(links[index].pid, index);
    }

    Children children(links.size());
    std::vector<std::size_t> roots;
    roots.reserve(links.size());
    for (std::size_t index = 0; index < links.size(); ++index) {
        const PidLink& link = links[index];
        const auto parent = by_pid.find(link.parent);
        if (parent != by_pid.end() && link.parent != link.pid) {
            children[parent->second].push_back(index);
        } else {
            roots.push_back(index);
        }
    }

    const auto by_process = [links](std::size_t left, std::size_t right) {
        const Pid left_pid = links[left].pid;
        const Pid right_pid = links[right].pid;
        return left_pid != right_pid ? left_pid < right_pid : left < right;
    };
    std::ranges::sort(roots, by_process);
    for (std::vector<std::size_t>& siblings : children) {
        std::ranges::sort(siblings, by_process);
    }

    std::vector<bool> visited(links.size(), false);
    std::vector<TreeRow> rows;
    rows.reserve(links.size());
    for (const std::size_t root : roots) {
        walk(root, children, visited, rows);
    }
    for (std::size_t orphan = 0; orphan < links.size(); ++orphan) {
        if (!visited[orphan]) {
            walk(orphan, children, visited, rows);
        }
    }
    return rows;
}

} // namespace borba::core
