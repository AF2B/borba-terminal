#include <catch2/catch_test_macros.hpp>

#include "borba/core/process.hpp"
#include "borba/sources/statics.hpp"

#include "fixture.hpp"

namespace borba::sources {
namespace {

using testing::TempTree;

constexpr std::string_view STAT = "10 (init) S 0 1 1 0 -1 0 0 0 0 0 7 3 0 0 20 0 2 0 1 100 50 0";

core::ProcessSample sample() {
    auto parsed = core::parse_process_stat(STAT);
    REQUIRE(parsed.has_value());
    return *parsed;
}

TEST_CASE("statics: unit and command are read once and cached") {
    const TempTree tree;
    tree.write("cgroup", "0::/system.slice/sshd.service\n");
    tree.write("cmdline", std::string("/usr/bin/sshd\0-D\0-e\0", 20));
    StaticsResolver resolver(core::UserTable{}, FileOwners{}, core::AppCatalog{});
    const core::ProcessSample process = sample();

    resolver.begin_scan();
    const auto first = resolver.resolve(tree.root(), process);
    std::filesystem::remove(tree.root() / "cmdline");
    const auto second = resolver.resolve(tree.root(), process);

    CHECK(first->unit() == "sshd.service");
    CHECK(first->command() == "/usr/bin/sshd -D -e");
    CHECK(first->package() == NOT_AVAILABLE);
    CHECK(first == second);
}

TEST_CASE("statics: the printable form hides the command line") {
    const TempTree tree;
    tree.write("cmdline", std::string("/usr/bin/tool\0--password=hunter2\0", 33));
    StaticsResolver resolver(core::UserTable{}, FileOwners{}, core::AppCatalog{});

    resolver.begin_scan();
    const auto statics = resolver.resolve(tree.root(), sample());

    CHECK(statics->redacted().find("hunter2") == std::string::npos);
    CHECK(statics->redacted().find("<redacted>") != std::string::npos);
    CHECK(statics->command() == "/usr/bin/tool --password=hunter2");
}

TEST_CASE("statics: a kernel thread falls back to the command name") {
    const TempTree tree;
    tree.write("cmdline", "");
    StaticsResolver resolver(core::UserTable{}, FileOwners{}, core::AppCatalog{});

    resolver.begin_scan();
    const auto statics = resolver.resolve(tree.root(), sample());

    CHECK(statics->command() == "[init]");
    CHECK(statics->unit() == NOT_AVAILABLE);
}

TEST_CASE("statics: processes that were not seen are forgotten after a scan") {
    const TempTree tree;
    StaticsResolver resolver(core::UserTable{}, FileOwners{}, core::AppCatalog{});
    const core::ProcessSample process = sample();

    resolver.begin_scan();
    const auto first = resolver.resolve(tree.root(), process);
    resolver.end_scan();
    resolver.begin_scan();
    resolver.end_scan();
    resolver.begin_scan();
    const auto second = resolver.resolve(tree.root(), process);

    CHECK(first != second);
}

TEST_CASE("statics: the owner is named when the table knows the user") {
    const TempTree tree;
    const std::string passwd = "me:x:" + std::to_string(::getuid()) + ":1000::/home/me:/bin/sh\n";
    StaticsResolver resolver(core::UserTable::parse(passwd), FileOwners{}, core::AppCatalog{});

    resolver.begin_scan();
    const auto statics = resolver.resolve(tree.root(), sample());

    CHECK(statics->user() == "me");
}

core::AppCatalog browser_catalog() {
    return core::AppCatalog({core::DesktopEntry{
        .id = "brave-browser", .name = "Brave", .program = "brave", .wm_class = {}}});
}

TEST_CASE("statics: a program in a menu is named as the menu names it") {
    const TempTree tree;
    std::filesystem::create_symlink("/opt/brave-bin/brave", tree.root() / "exe");
    StaticsResolver resolver(core::UserTable{}, FileOwners{}, browser_catalog());

    resolver.begin_scan();
    const auto statics = resolver.resolve(tree.root(), sample());

    CHECK(statics->app() == "Brave");
}

TEST_CASE("statics: a helper of an application is named after the unit the launcher made") {
    const TempTree tree;
    tree.write("cgroup", "0::/user.slice/app.slice/app-brave\\x2dbrowser@abc123.service\n");
    std::filesystem::create_symlink("/opt/brave-bin/chrome_crashpad_handler", tree.root() / "exe");
    StaticsResolver resolver(core::UserTable{}, FileOwners{}, browser_catalog());

    resolver.begin_scan();
    const auto statics = resolver.resolve(tree.root(), sample());

    CHECK(statics->app() == "Brave");
}

TEST_CASE("statics: a program that no menu knows keeps its own name") {
    const TempTree tree;
    std::filesystem::create_symlink("/usr/bin/sshd", tree.root() / "exe");
    StaticsResolver resolver(core::UserTable{}, FileOwners{}, browser_catalog());

    resolver.begin_scan();
    const auto statics = resolver.resolve(tree.root(), sample());

    CHECK(statics->app() == "sshd");
}

TEST_CASE("statics: with no executable the name the kernel gives is used") {
    const TempTree tree;
    StaticsResolver resolver(core::UserTable{}, FileOwners{}, browser_catalog());

    resolver.begin_scan();
    const auto statics = resolver.resolve(tree.root(), sample());

    CHECK(statics->app() == "init");
}

} // namespace
} // namespace borba::sources
