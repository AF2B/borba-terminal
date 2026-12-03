#include <algorithm>

#include <catch2/catch_test_macros.hpp>

#include "borba/tui/dialog.hpp"

namespace borba::tui {
namespace {

core::ProcessId id() {
    return core::ProcessId(core::Pid(42), core::StartTime(7));
}

Key press(char32_t character) {
    return Key::of(character);
}

Key press(Key::Kind kind) {
    return Key::named(kind);
}

bool contains(const DialogView& view, std::string_view text) {
    return std::ranges::any_of(view.lines, [text](const DialogLine& line) {
        return line.text().find(text) != std::string::npos;
    });
}

TEST_CASE("dialog: escape and q close every dialog") {
    std::vector<Dialog> dialogs;
    dialogs.push_back(Dialog::signal(id(), "tool"));
    dialogs.push_back(Dialog::nice(id(), "tool", core::Nice::clamped(0)));
    dialogs.push_back(Dialog::affinity(id(), "tool", 4));
    dialogs.push_back(Dialog::service("sshd.service"));
    dialogs.push_back(Dialog::container("docker", "abc", "web"));
    for (Dialog dialog : dialogs) {
        Dialog copy = dialog;
        CHECK(copy.handle_key(press(Key::Kind::Escape)).kind == DialogOutcome::Kind::Closed);
        CHECK(dialog.handle_key(press(U'q')).kind == DialogOutcome::Kind::Closed);
    }
}

TEST_CASE("dialog: the signal dialog confirms the selected signal") {
    Dialog dialog = Dialog::signal(id(), "tool");
    CHECK(dialog.handle_key(press(Key::Kind::Down)).kind == DialogOutcome::Kind::Open);
    const DialogOutcome outcome = dialog.handle_key(press(Key::Kind::Enter));
    REQUIRE(outcome.command.has_value());
    CHECK(*outcome.command == Command{command::SendSignal{id(), SignalChoice::Hangup}});
}

TEST_CASE("dialog: nice starts at the current value and clamps") {
    Dialog dialog = Dialog::nice(id(), "tool", core::Nice::clamped(0));
    for (int step = 0; step < 3; ++step) {
        (void)dialog.handle_key(press(Key::Kind::Down));
    }
    (void)dialog.handle_key(press(Key::Kind::PageDown));
    CHECK(
        *dialog.handle_key(press(Key::Kind::Enter)).command ==
        Command{command::SetNice{id(), core::Nice::clamped(8)}});

    (void)dialog.handle_key(press(Key::Kind::End));
    (void)dialog.handle_key(press(Key::Kind::Down));
    CHECK(
        *dialog.handle_key(press(Key::Kind::Enter)).command ==
        Command{command::SetNice{id(), core::Nice::clamped(core::Nice::MAX)}});
    (void)dialog.handle_key(press(Key::Kind::Home));
    CHECK(
        *dialog.handle_key(press(Key::Kind::Enter)).command ==
        Command{command::SetNice{id(), core::Nice::clamped(core::Nice::MIN)}});
}

TEST_CASE("dialog: nice warns when raising priority") {
    Dialog dialog = Dialog::nice(id(), "tool", core::Nice::clamped(5));
    CHECK(contains(dialog.view(46), "always allowed"));
    (void)dialog.handle_key(press(Key::Kind::Up));
    CHECK(contains(dialog.view(46), "needs root"));
}

TEST_CASE("dialog: affinity starts with every cpu and toggles one") {
    Dialog dialog = Dialog::affinity(id(), "tool", 4);
    (void)dialog.handle_key(press(U' ')); // cursor on CPU 0: remove it
    (void)dialog.handle_key(press(Key::Kind::Down));
    (void)dialog.handle_key(press(U' ')); // CPU 1: remove it
    CHECK(
        *dialog.handle_key(press(Key::Kind::Enter)).command ==
        Command{command::SetAffinity{id(), {2, 3}}});

    (void)dialog.handle_key(press(U'a'));
    CHECK(
        *dialog.handle_key(press(Key::Kind::Enter)).command ==
        Command{command::SetAffinity{id(), {0, 1, 2, 3}}});
}

TEST_CASE("dialog: affinity wraps cpus into rows") {
    const DialogView view = Dialog::affinity(id(), "tool", 8).view(46);
    CHECK(std::ranges::any_of(view.lines, [](const DialogLine& line) {
        return line.text().starts_with("[x]0");
    }));
    CHECK(std::ranges::any_of(view.lines, [](const DialogLine& line) {
        return line.text().starts_with("[x]6");
    }));
}

TEST_CASE("dialog: the service dialog offers restart first") {
    Dialog dialog = Dialog::service("sshd.service");
    CHECK(
        *dialog.handle_key(press(Key::Kind::Enter)).command ==
        Command{command::ControlUnit{"sshd.service", ServiceAction::Restart}});
    (void)dialog.handle_key(press(Key::Kind::Down));
    CHECK(
        *dialog.handle_key(press(Key::Kind::Enter)).command ==
        Command{command::ControlUnit{"sshd.service", ServiceAction::Stop}});
}

TEST_CASE("dialog: the container dialog offers restart first and warns before remove") {
    Dialog dialog = Dialog::container("podman", "0a1b2c3d4e5f", "web");
    CHECK_FALSE(contains(dialog.view(60), "data outside volumes"));
    for (int step = 0; step < 3; ++step) {
        (void)dialog.handle_key(press(Key::Kind::Down));
    }
    CHECK(contains(dialog.view(60), "data outside volumes"));
    CHECK(
        *dialog.handle_key(press(Key::Kind::Enter)).command ==
        Command{command::ControlContainer{"podman", "0a1b2c3d4e5f", ContainerChoice::Remove}});
}

TEST_CASE("dialog: hostile names cannot inject escapes") {
    const DialogView view = Dialog::signal(id(), "evil\x1b[2J").view(46);
    for (const DialogLine& line : view.lines) {
        CHECK(std::ranges::none_of(line.text(), [](char byte) {
            return static_cast<unsigned char>(byte) < 0x20;
        }));
    }
}

TEST_CASE("dialog: the update dialog lists snapshots first, then the repositories") {
    PacmanView view;
    view.upgrades = std::vector<core::Upgrade>{{"linux", "1", "2"}};
    CHECK_FALSE(Dialog::update(PacmanView{}).has_value());

    auto plain = Dialog::update(view);
    REQUIRE(plain.has_value());
    CHECK(
        *plain->handle_key(press(Key::Kind::Enter)).command ==
        Command{command::RunUpdate{update_plan::Repositories{}}});

    view.snapshot_tool = "timeshift";
    auto safer = Dialog::update(view);
    REQUIRE(safer.has_value());
    CHECK(
        *safer->handle_key(press(Key::Kind::Enter)).command ==
        Command{command::RunUpdate{update_plan::RepositoriesAfterSnapshot{"timeshift"}}});
}

TEST_CASE("dialog: aur packages are chosen one by one") {
    PacmanView view;
    view.aur.push_back(
        AurView{"yay", std::vector<core::Upgrade>{{"a", "1", "2"}, {"b", "1", "2"}}});
    auto dialog = Dialog::update(view);
    REQUIRE(dialog.has_value());

    (void)dialog->handle_key(press(Key::Kind::Down)); // "choose packages…"
    DialogOutcome opened = dialog->handle_key(press(Key::Kind::Enter));
    REQUIRE(opened.kind == DialogOutcome::Kind::Switch);
    REQUIRE(opened.next != nullptr);
    Dialog picker = *opened.next;

    const DialogOutcome nothing = picker.handle_key(press(Key::Kind::Enter));
    CHECK(nothing.kind == DialogOutcome::Kind::Open);
    CHECK(contains(picker.view(60), "choose at least one package"));

    (void)picker.handle_key(press(Key::Kind::Down));
    (void)picker.handle_key(press(U' '));
    CHECK(
        *picker.handle_key(press(Key::Kind::Enter)).command ==
        Command{command::RunUpdate{update_plan::AurPackages{"yay", {"b"}}}});
}

} // namespace
} // namespace borba::tui
