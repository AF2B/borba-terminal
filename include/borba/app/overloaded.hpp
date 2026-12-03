/// @file
/// Building a visitor for `std::visit` out of lambdas.

#pragma once

namespace borba::app {

/// A visitor made of the call operators of its bases, one lambda per alternative.
///
/// @tparam Handlers the lambdas, one per alternative to handle
// NOLINTNEXTLINE(misc-multiple-inheritance): the usual way to build a visitor from lambdas.
template <typename... Handlers> struct Overloaded : Handlers... {
    using Handlers::operator()...;
};

template <typename... Handlers> Overloaded(Handlers...) -> Overloaded<Handlers...>;

} // namespace borba::app
