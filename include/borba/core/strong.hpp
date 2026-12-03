/// @file
/// Distinct integer types: a `Pid` can never be passed where a `Uid` is expected.

#pragma once

#include <cstddef>
#include <functional>

namespace borba::core {

/// A value of type `Repr` that only compares and converts through its own `Tag`.
///
/// @tparam Tag empty type that makes each alias a distinct type
/// @tparam Repr the underlying integer type
template <typename Tag, typename Repr> class Strong {
public:
    /// The underlying integer type.
    using Value = Repr;

    /// Wraps a raw value.
    ///
    /// @param raw the value to wrap
    constexpr explicit Strong(Repr raw = Repr{}) noexcept
        : raw_(raw) {}

    /// The raw value.
    [[nodiscard]] constexpr Repr get() const noexcept {
        return raw_;
    }

    [[nodiscard]] constexpr auto operator<=>(const Strong&) const noexcept = default;
    [[nodiscard]] constexpr bool operator==(const Strong&) const noexcept = default;

private:
    Repr raw_;
};

} // namespace borba::core

template <typename Tag, typename Repr> struct std::hash<borba::core::Strong<Tag, Repr>> {
    [[nodiscard]] std::size_t
    operator()(const borba::core::Strong<Tag, Repr>& value) const noexcept {
        return std::hash<Repr>{}(value.get());
    }
};
