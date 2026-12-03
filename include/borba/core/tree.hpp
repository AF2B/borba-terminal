/// @file
/// Process tree ordering and a bounded history ring for sparklines.

#pragma once

#include <cstddef>
#include <deque>
#include <optional>
#include <span>
#include <vector>

#include "borba/core/process.hpp"

namespace borba::core {

/// A process and the process that started it.
struct PidLink {
    Pid pid;
    Pid parent;

    [[nodiscard]] constexpr bool operator==(const PidLink&) const noexcept = default;
};

/// A process placed in tree order.
class TreeRow {
public:
    /// A row for the process at `index`, `depth` levels below its root.
    ///
    /// @param index position of the process in the span given to `order_as_tree`
    /// @param depth distance from the nearest root
    constexpr TreeRow(std::size_t index, std::size_t depth) noexcept
        : index_(index)
        , depth_(depth) {}

    /// Position of the process in the span given to `order_as_tree`.
    [[nodiscard]] constexpr std::size_t index() const noexcept {
        return index_;
    }

    /// Distance from the nearest root: 0 for a root, 1 for its children, and so on.
    [[nodiscard]] constexpr std::size_t depth() const noexcept {
        return depth_;
    }

    [[nodiscard]] constexpr bool operator==(const TreeRow&) const noexcept = default;

private:
    std::size_t index_;
    std::size_t depth_;
};

/// Orders processes so that every child follows its parent, siblings sorted by PID.
///
/// A process whose parent is not in `links` (kernel threads, init, a parent that already
/// exited) becomes a root. Cycles cannot occur in a real snapshot, but any process left
/// unreachable is appended as a root so none is ever dropped.
///
/// @param links `(pid, parent pid)` of each process, in the caller's own order
/// @return one row per input entry, each exactly once
[[nodiscard]] std::vector<TreeRow> order_as_tree(std::span<const PidLink> links);

/// The most recent values of a series, oldest first, bounded in size.
///
/// @tparam Value type of one value
template <typename Value> class History {
public:
    /// Creates an empty history that keeps at most `capacity` values.
    ///
    /// @param capacity number of values kept
    explicit History(std::size_t capacity)
        : capacity_(capacity) {}

    /// Appends a value, dropping the oldest one when full.
    ///
    /// @param value the newest value
    void push(Value value) {
        if (capacity_ == 0) {
            return;
        }
        if (values_.size() >= capacity_) {
            values_.pop_front();
        }
        values_.push_back(std::move(value));
    }

    /// Values from oldest to newest.
    [[nodiscard]] const std::deque<Value>& values() const noexcept {
        return values_;
    }

    /// The newest value, if any.
    [[nodiscard]] std::optional<Value> latest() const {
        if (values_.empty()) {
            return std::nullopt;
        }
        return values_.back();
    }

    /// Number of values currently kept.
    [[nodiscard]] std::size_t size() const noexcept {
        return values_.size();
    }

    /// Whether no value has been pushed yet.
    [[nodiscard]] bool empty() const noexcept {
        return values_.empty();
    }

    [[nodiscard]] bool operator==(const History&) const noexcept = default;

private:
    std::deque<Value> values_;
    std::size_t capacity_;
};

} // namespace borba::core
