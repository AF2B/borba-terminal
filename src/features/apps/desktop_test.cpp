#include <catch2/catch_test_macros.hpp>

#include "features/apps/desktop.hpp"

namespace borba::core {
namespace {

constexpr std::string_view BRAVE_FILE = "[Desktop Entry]\n"
                                        "Name=Brave\n"
                                        "Name[pt_BR]=Brave Navegador\n"
                                        "Exec=brave %U\n"
                                        "Type=Application\n"
                                        "StartupWMClass=brave-browser\n"
                                        "\n"
                                        "[Desktop Action new-window]\n"
                                        "Name=New Window\n"
                                        "Exec=brave --new-window\n";

TEST_CASE("apps: a visible application is read from the main group only") {
    const auto entry = parse_desktop_entry("brave-browser", BRAVE_FILE);

    REQUIRE(entry.has_value());
    CHECK(entry->id == "brave-browser");
    CHECK(entry->name == "Brave");
    CHECK(entry->program == "brave");
    CHECK(entry->wm_class == "brave-browser");
}

TEST_CASE("apps: hidden entries and things that are not applications are skipped") {
    CHECK_FALSE(parse_desktop_entry("a", "[Desktop Entry]\nName=A\nNoDisplay=true\n").has_value());
    CHECK_FALSE(parse_desktop_entry("a", "[Desktop Entry]\nName=A\nHidden=true\n").has_value());
    CHECK_FALSE(parse_desktop_entry("a", "[Desktop Entry]\nName=A\nType=Link\n").has_value());
    CHECK_FALSE(parse_desktop_entry("a", "[Desktop Entry]\nExec=a\n").has_value());
    CHECK_FALSE(parse_desktop_entry("a", "Name=A\n").has_value());
}

TEST_CASE("apps: the program is what Exec starts, without wrappers") {
    const auto program = [](std::string_view exec) {
        const auto entry =
            parse_desktop_entry("x", "[Desktop Entry]\nName=X\nExec=" + std::string(exec) + "\n");
        return entry.has_value() ? entry->program : std::string("<none>");
    };
    CHECK(program("code %F") == "code");
    CHECK(program("/usr/bin/firefox --new-tab %u") == "firefox");
    CHECK(program("env GDK_BACKEND=x11 /opt/app/run %U") == "run");
    CHECK(program("\"/opt/My App/app\" %U") == "app");
    CHECK(program("flatpak run --branch=stable org.example.App").empty());
    CHECK(program("sh -c 'something'").empty());
}

TEST_CASE("apps: a shell, an interpreter or a runtime never names an application") {
    const auto program = [](std::string_view exec) {
        const auto entry =
            parse_desktop_entry("x", "[Desktop Entry]\nName=X\nExec=" + std::string(exec) + "\n");
        return entry.has_value() ? entry->program : std::string("<none>");
    };
    CHECK(program("java -jar /opt/app/app.jar").empty());
    CHECK(program("python3 /usr/bin/tool.py").empty());
    CHECK(program("python3.12 -m tool").empty());
    CHECK(program("node /opt/app/index.js").empty());
    CHECK(program("wine start app.exe").empty());
    // Not a runtime, even though the name starts alike.
    CHECK(program("jconsole") == "jconsole");
    CHECK(program("pythonista") != "");
}

TEST_CASE("apps: the unit a launcher makes names the application id") {
    CHECK(
        app_ids_of_unit(R"(app-brave\x2dbrowser@35c2f160.service)") ==
        std::vector<std::string>{"brave-browser"});
    CHECK(
        app_ids_of_unit("app-com.anthropic.Claude-1719.scope") ==
        std::vector<std::string>{"com.anthropic.Claude"});
    CHECK(
        app_ids_of_unit("app-org.kde.konsole@abc.service") ==
        std::vector<std::string>{"org.kde.konsole"});
    CHECK(
        app_ids_of_unit("app-gnome-gedit-4242.scope") ==
        std::vector<std::string>{"gnome-gedit", "gedit"});
}

TEST_CASE("apps: a unit that no launcher made names nothing") {
    CHECK(app_ids_of_unit("docker.service").empty());
    CHECK(app_ids_of_unit("—").empty());
    CHECK(app_ids_of_unit("").empty());
    CHECK(app_ids_of_unit("app-.service").empty());
}

AppCatalog catalog() {
    return AppCatalog({
        DesktopEntry{.id = "brave-browser", .name = "Brave", .program = "brave", .wm_class = {}},
        DesktopEntry{
            .id = "org.kde.konsole", .name = "Konsole", .program = "konsole", .wm_class = {}},
        DesktopEntry{
            .id = "code",
            .name = "Visual Studio Code",
            .program = "code",
            .wm_class = "com.microsoft.VSCode"},
        DesktopEntry{.id = "other", .name = "Second Code", .program = "code", .wm_class = {}},
    });
}

TEST_CASE("apps: the program is tried before the unit") {
    // A program started from a terminal lives in the terminal's unit.
    CHECK(catalog().name_of("brave", "app-org.kde.konsole@abc.service") == "Brave");
}

TEST_CASE("apps: a helper whose program is in no menu takes the name of its unit") {
    CHECK(
        catalog().name_of("chrome_crashpad_handler", R"(app-brave\x2dbrowser@abc.service)") ==
        "Brave");
}

TEST_CASE("apps: the window class names the unit too") {
    CHECK(
        catalog().name_of("electron", "app-com.microsoft.VSCode-9.scope") == "Visual Studio Code");
}

TEST_CASE("apps: nothing matches nothing, and the first entry wins a tie") {
    CHECK_FALSE(catalog().name_of("bash", "—").has_value());
    CHECK_FALSE(catalog().name_of("", "").has_value());
    CHECK(catalog().name_of("code", "") == "Visual Studio Code");
    CHECK(AppCatalog{}.size() == 0);
    CHECK_FALSE(AppCatalog{}.name_of("brave", "").has_value());
}

} // namespace
} // namespace borba::core
