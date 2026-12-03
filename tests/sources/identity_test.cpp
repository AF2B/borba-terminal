#include <catch2/catch_test_macros.hpp>
#include <unistd.h>

#include "borba/sources/identity.hpp"

namespace borba::sources {
namespace {

TEST_CASE("identity: this process has a stable identity") {
    const core::Pid own(static_cast<std::uint32_t>(::getpid()));
    const auto first = current_identity(own);
    const auto second = current_identity(own);
    REQUIRE(first.has_value());
    CHECK(first == second);
    CHECK(first->pid() == own);
}

TEST_CASE("identity: a pid nobody holds is gone") {
    const auto missing = current_identity(core::Pid(4'000'000'000U));
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().kind == IdentityFailure::Kind::Gone);
}

} // namespace
} // namespace borba::sources
