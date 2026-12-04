#include <string>

#include <catch2/catch_test_macros.hpp>

#include "borba/core/process.hpp"
#include "borba/tui/app.hpp"
#include "borba/tui/draw.hpp"

namespace borba::tui {
namespace {

constexpr std::uint16_t WIDE = 130;
constexpr std::uint16_t NARROW = 80;
constexpr std::uint16_t TALL = 30;
constexpr std::uint16_t TINY_WIDTH = 8;
constexpr std::uint16_t TINY_HEIGHT = 3;
constexpr std::uint16_t SPAN_OF_DOT = 5;

ProcessRow row(std::uint32_t pid, std::uint64_t cpu, std::string_view text) {
    const std::string stat =
        std::to_string(pid) + " (x) S 0 1 1 0 -1 0 0 0 0 0 0 0 0 0 20 0 3 0 1 1 1 0";
    const auto sample = core::parse_process_stat(stat);
    REQUIRE(sample.has_value());
    return ProcessRow{
        .pid = sample->pid(),
        .start_time = sample->id().start_time(),
        .parent = sample->parent(),
        .user = "borba",
        .state = core::ProcessState::Sleeping,
        .cpu = core::Permille(cpu),
        .memory = core::Bytes(cpu * 10),
        .nice = sample->nice(),
        .threads = sample->threads(),
        .unit = "app.scope",
        .package = "pkg",
        .app = {},
        .command = std::string(text),
    };
}

App busy_app() {
    App app{UiConfig{}};
    Model model = Model::empty(4);
    model.processes = {
        row(1, 10, "idle-thing"), row(2, 900, "busy-thing"), row(3, 50, "mid-thing")};
    app.apply_model(std::move(model));
    return app;
}

std::string render(const App& app, std::uint16_t width = WIDE, std::uint16_t height = TALL) {
    Canvas canvas(width, height);
    draw(canvas, app);
    return canvas.to_text();
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

TEST_CASE("draw: the logo sits top-left on every tab") {
    App app = busy_app();
    for (const Tab tab : ALL_TABS) {
        app.tab = tab;
        Canvas canvas(WIDE, TALL);
        draw(canvas, app);
        CHECK(canvas.row_text(0).starts_with("BORBA."));
    }
}

TEST_CASE("draw: only the dot of the logo is Electric Blue") {
    const App app = busy_app();
    Canvas canvas(WIDE, TALL);
    draw(canvas, app);
    const Color accent = Theme::of(ThemeKind::Borba).accent;
    CHECK(canvas.cell(SPAN_OF_DOT, 0).style.fg() == accent);
    CHECK(canvas.cell(0, 0).style.fg() != accent);
}

TEST_CASE("draw: the busiest process is listed first") {
    const App app = busy_app();
    const std::string text = render(app);
    const auto busy = text.find("busy-thing");
    REQUIRE(busy != std::string::npos);
    CHECK(busy < text.find("mid-thing"));
    CHECK(busy < text.find("idle-thing"));
    CHECK(contains(text, "3 PROCESSES"));
}

TEST_CASE("draw: narrow terminals drop the unit column") {
    const App app = busy_app();
    CHECK(contains(render(app, WIDE), "UNIT"));
    CHECK_FALSE(contains(render(app, NARROW), "UNIT"));
}

TEST_CASE("draw: tiny terminals do not crash") {
    const App app = busy_app();
    CHECK_NOTHROW(render(app, TINY_WIDTH, TINY_HEIGHT));
    CHECK_NOTHROW(render(app, 1, 1));
}

TEST_CASE("draw: tabs are recorded for clicks") {
    const App app = busy_app();
    (void)render(app);
    CHECK(app.hits.tab_row == 7);
    CHECK(app.hits.tabs.size() == ALL_TABS.size());
}

TEST_CASE("draw: the hints shrink but always keep quit") {
    const App app = busy_app();
    CHECK(contains(render(app, 30), "q quit"));
    CHECK(contains(render(app, WIDE), "q quit"));
}

TEST_CASE("draw: a paused app says so") {
    App app = busy_app();
    (void)app.handle_key(Key::of(U' '));
    CHECK(contains(render(app), "PAUSED"));
}

TEST_CASE("draw: the replay header shows the position") {
    App app = busy_app();
    app.set_replay(1, 5);
    CHECK(contains(render(app), "replay 2/5"));
}

TEST_CASE("draw: unrequested reports ask for a refresh") {
    App app = busy_app();
    app.tab = Tab::Pacman;
    CHECK(contains(render(app), "press R to build the report"));
    app.tab = Tab::Containers;
    CHECK(contains(render(app), "press R to list the containers"));
}

TEST_CASE("draw: filtering shows the prompt") {
    App app = busy_app();
    (void)app.handle_key(Key::of(U'/'));
    (void)app.handle_key(Key::of(U'b'));
    CHECK(contains(render(app), "/ b"));
    CHECK(contains(render(app), "Enter apply"));
}

TEST_CASE("draw: the ansi theme renders the same text") {
    App borba = busy_app();
    App ansi = busy_app();
    ansi.config.theme = ThemeKind::Ansi;
    CHECK(render(borba) == render(ansi));
}

TEST_CASE("draw: the Recording tab shows the recorder, what it holds and where it writes") {
    App app = busy_app();
    app.tab = Tab::Recording;
    app.recording.settings.enabled = true;
    app.recording.settings.mode = RecorderMode::Permanent;
    app.recording.samples = 42;
    app.recording.span = std::chrono::seconds(125);
    app.recording.file = "/state/recording-20260101-000000.jsonl";
    app.recording.last_export = "/work/borba-terminal-recording-x.jsonl";

    const std::string screen = render(app);

    CHECK(contains(screen, "Recording"));
    CHECK(contains(screen, "● recording"));
    CHECK(contains(screen, "permanent"));
    CHECK(contains(screen, "42 samples"));
    CHECK(contains(screen, "Writing to"));
    CHECK(contains(screen, "Last export"));
}

TEST_CASE("draw: the Recording tab says the recorder is off and the header names the history") {
    App app = busy_app();
    app.tab = Tab::Recording;
    CHECK(contains(render(app), "○ off"));

    app.history_label = "14:32:10 (-12 s)";
    app.replay = std::pair<std::size_t, std::size_t>{1, 3};
    CHECK(contains(render(app), "HISTORY"));
    CHECK(contains(render(app), "14:32:10 (-12 s)"));
}

TEST_CASE("draw: the Cgroups tab lists units with their totals, heaviest first") {
    App app = busy_app();
    app.tab = Tab::Cgroups;
    Model model = Model::empty(4);
    model.cgroups = {
        CgroupRow{
            .kind = core::CgroupKind::Service,
            .name = "quiet.service",
            .cpu = core::Permille(10),
            .memory = core::Bytes(1'048'576),
            .processes = 2},
        CgroupRow{
            .kind = core::CgroupKind::Scope,
            .name = "busy.scope",
            .cpu = core::Permille(750),
            .memory = core::Bytes(2'097'152),
            .read = core::BytesPerSecond(2'048),
            .processes = 40},
    };
    app.apply_model(std::move(model));

    const std::string screen = render(app);

    CHECK(contains(screen, "CGROUPS"));
    CHECK(contains(screen, "UNIT"));
    CHECK(contains(screen, "75.0%"));
    CHECK(contains(screen, "2.0K/s"));
    CHECK(screen.find("busy.scope") < screen.find("quiet.service"));
}

TEST_CASE("draw: the Cgroups slices view indents children and an empty model says why") {
    App app = busy_app();
    app.tab = Tab::Cgroups;
    app.apply_model(Model::empty(4));
    CHECK(contains(render(app), "no cgroup data"));

    Model model = Model::empty(4);
    model.cgroups = {
        CgroupRow{.kind = core::CgroupKind::Slice, .name = "user.slice", .depth = 0},
        CgroupRow{.kind = core::CgroupKind::Slice, .name = "app.slice", .depth = 1},
    };
    app.apply_model(std::move(model));
    app.cgroup_view = CgroupView::Slices;

    const std::string screen = render(app);

    CHECK(contains(screen, "SLICE"));
    CHECK(contains(screen, "  user.slice"));
    CHECK(contains(screen, "    app.slice"));
}

TEST_CASE("draw: every tab stays in the tab bar and clickable when the padding does not fit") {
    App app = busy_app();
    Canvas canvas(WIDE, TALL);
    draw(canvas, app);
    const std::string screen = canvas.to_text();

    CHECK(contains(screen, "11 Cgroups"));
    REQUIRE(app.hits.tabs.size() == ALL_TABS.size());
    CHECK(app.hits.tabs.back().value == Tab::Cgroups);
    CHECK(app.hits.tabs.back().end <= WIDE);
}

TEST_CASE("draw: the process table has an APP column with the friendly name") {
    App app{UiConfig{}};
    Model model = Model::empty(4);
    ProcessRow browser =
        row(7, 100, "/opt/brave-bin/brave --type=renderer --enable-crash-reporter");
    browser.app = "Brave";
    model.processes = {browser};
    app.apply_model(std::move(model));

    const std::string wide = render(app, WIDE);
    CHECK(contains(wide, "APP"));
    CHECK(contains(wide, "Brave"));
    CHECK(wide.find("APP") < wide.find("UNIT"));
    CHECK(wide.find("UNIT") < wide.find("COMMAND"));

    CHECK_FALSE(contains(render(app, NARROW - 10), "APP"));
}

} // namespace
} // namespace borba::tui
