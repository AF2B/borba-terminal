#include <algorithm>

#include <catch2/catch_test_macros.hpp>

#include "features/apps/read.hpp"
#include "sources/fixture.hpp"

namespace borba::sources {
namespace {

using testing::TempTree;

std::string desktop(std::string_view name, std::string_view exec) {
    return "[Desktop Entry]\nType=Application\nName=" + std::string(name) +
           "\nExec=" + std::string(exec) + "\n";
}

TEST_CASE("apps: every visible application in a directory is found") {
    const TempTree tree;
    tree.write("applications/brave-browser.desktop", desktop("Brave", "brave %U"));
    tree.write("applications/konsole.desktop", desktop("Konsole", "konsole"));
    tree.write("applications/hidden.desktop", "[Desktop Entry]\nName=H\nNoDisplay=true\n");
    tree.write("applications/mimeinfo.cache", "not a desktop file");

    const auto catalog = load_app_catalog({tree.root() / "applications"});

    CHECK(catalog.size() == 2);
    CHECK(catalog.name_of("brave", "") == "Brave");
    CHECK(catalog.name_of("konsole", "") == "Konsole");
}

TEST_CASE("apps: the first directory wins when a file is in two of them") {
    const TempTree tree;
    tree.write("user/brave-browser.desktop", desktop("My Brave", "brave"));
    tree.write("system/brave-browser.desktop", desktop("Brave", "brave"));

    const auto catalog = load_app_catalog({tree.root() / "user", tree.root() / "system"});

    CHECK(catalog.size() == 1);
    CHECK(catalog.name_of("brave", "") == "My Brave");
}

TEST_CASE("apps: a directory that does not exist is skipped") {
    const TempTree tree;
    tree.write("system/a.desktop", desktop("A", "a"));

    const auto catalog = load_app_catalog({tree.root() / "missing", tree.root() / "system"});

    CHECK(catalog.name_of("a", "") == "A");
}

TEST_CASE("apps: the user's directory comes first, then the system's") {
    const auto directories = application_directories();

    REQUIRE(directories.size() >= 3);
    CHECK(directories.front().filename() == "applications");
    CHECK(std::ranges::any_of(directories, [](const std::filesystem::path& directory) {
        return directory == "/usr/share/applications";
    }));
}

} // namespace
} // namespace borba::sources
