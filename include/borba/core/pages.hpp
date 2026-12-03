/// @file
/// A count of memory pages.

#pragma once

#include <cstdint>

#include "borba/core/strong.hpp"

namespace borba::core {

struct PagesTag;

/// A number of memory pages; the page size is a property of the machine, not of the type.
using Pages = Strong<PagesTag, std::uint64_t>;

} // namespace borba::core
