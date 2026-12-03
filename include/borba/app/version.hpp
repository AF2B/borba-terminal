/// @file
/// The program's version.

#pragma once

#include <string_view>

namespace borba::app {

/// The version of the program, as in `project(... VERSION ...)` of the build.
[[nodiscard]] std::string_view version() noexcept;

} // namespace borba::app
