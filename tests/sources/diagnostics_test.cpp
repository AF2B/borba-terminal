#include <filesystem>

#include <catch2/catch_test_macros.hpp>

#include "borba/sources/diagnostics.hpp"

namespace borba::sources {
namespace {

TEST_CASE("diagnostics: priorities match journalctl syntax") {
    CHECK(journal_priority(JournalLevel::Errors) == "err");
    CHECK(journal_priority(JournalLevel::Warnings) == "warning..warning");
}

TEST_CASE("diagnostics: this boot has a startup summary and a blame list") {
    if (!std::filesystem::exists("/run/systemd/system")) {
        SUCCEED("not booted with systemd");
        return;
    }
    const auto summary = startup_summary();
    if (!summary.has_value()) {
        SUCCEED("systemd-analyze may be absent or refuse in minimal setups");
        return;
    }
    CHECK(summary->find("Startup") != std::string::npos);
    const auto blame = startup_blame();
    REQUIRE(blame.has_value());
    CHECK_FALSE(blame->units().empty());
    CHECK(blame->skipped() == 0);
}

} // namespace
} // namespace borba::sources
