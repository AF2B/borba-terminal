#include <algorithm>

#include <catch2/catch_test_macros.hpp>

#include "borba/core/process.hpp"
#include "borba/tui/app.hpp"

namespace borba::tui {
namespace {

using Reply = std::optional<Command>;

ProcessRow row(std::uint32_t pid, std::uint32_t parent, std::uint64_t cpu, std::string_view text) {
    const std::string stat = std::to_string(pid) + " (x) S " + std::to_string(parent) +
                             " 1 1 0 -1 0 0 0 0 0 0 0 0 0 20 0 3 0 1 1 1 0";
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

App app_with(std::vector<ProcessRow> rows) {
    App app{UiConfig{}};
    Model model = Model::empty(4);
    model.processes = std::move(rows);
    app.apply_model(std::move(model));
    return app;
}

std::vector<std::uint32_t> pids(const App& app) {
    std::vector<std::uint32_t> shown;
    for (const VisibleRow& visible : app.visible_processes()) {
        shown.push_back(app.model.processes.at(visible.index).pid.get());
    }
    return shown;
}

Key key(char32_t character) {
    return Key::of(character);
}

Key key(Key::Kind kind) {
    return Key::named(kind);
}

void type(App& app, std::string_view text) {
    for (const char character : text) {
        (void)app.handle_key(key(static_cast<char32_t>(character)));
    }
}

ExportRequest exported(App& app) {
    const Reply reply = app.handle_key(key(U'e'));
    REQUIRE(reply.has_value());
    const auto* request = std::get_if<command::Export>(&*reply);
    REQUIRE(request != nullptr);
    return request->request;
}

core::ProcessId id_of(std::uint32_t pid) {
    return core::ProcessId(core::Pid(pid), core::StartTime(1));
}

TEST_CASE("app: rows are sorted by cpu, then the sort key cycles") {
    App app = app_with({row(1, 0, 10, "a"), row(2, 0, 900, "b"), row(3, 0, 50, "c")});
    CHECK(pids(app) == std::vector<std::uint32_t>{2, 3, 1});

    (void)app.handle_key(key(U'r'));
    CHECK(pids(app) == std::vector<std::uint32_t>{1, 3, 2});

    (void)app.handle_key(key(U's')); // memory, descending
    CHECK(pids(app) == std::vector<std::uint32_t>{2, 3, 1});
    (void)app.handle_key(key(U's')); // pid, ascending
    CHECK(pids(app) == std::vector<std::uint32_t>{1, 2, 3});
    (void)app.handle_key(key(U's')); // command, ascending
    CHECK(pids(app) == std::vector<std::uint32_t>{1, 2, 3});
}

TEST_CASE("app: export carries what the person sees, filter, order and rows") {
    App app = app_with({row(1, 0, 10, "alpha"), row(2, 0, 900, "zeta"), row(3, 0, 50, "zebra")});
    (void)app.handle_key(key(U'/'));
    type(app, "ze");
    (void)app.handle_key(key(Key::Kind::Enter));

    const ExportRequest request = exported(app);

    CHECK(request.tab == Tab::Processes);
    CHECK(request.filter == "ze");
    CHECK(request.order == ExportOrder{SortKey::Cpu, true, false});
    CHECK(
        request.content == ExportContent{export_content::Processes{{core::Pid(2), core::Pid(3)}}});
}

TEST_CASE("app: typing e in the filter prompt is just a letter") {
    App app = app_with({row(1, 0, 10, "alpha")});
    (void)app.handle_key(key(U'/'));
    CHECK_FALSE(app.handle_key(key(U'e')).has_value());
    CHECK(app.filter == "e");
}

TEST_CASE("app: tabs that are not ready refuse to export and say why") {
    App app = app_with({});
    (void)app.handle_key(key(U'3')); // pacman, still loading
    CHECK_FALSE(app.handle_key(key(U'e')).has_value());
    CHECK(app.message->text.contains("wait"));

    (void)app.handle_key(key(U'5')); // connections, still loading
    app.message.reset();
    CHECK_FALSE(app.handle_key(key(U'e')).has_value());
    CHECK(app.message->kind == MessageKind::Error);
}

TEST_CASE("app: a loaded report and the io tab export") {
    App app = app_with({});
    (void)app.handle_key(key(U'7'));
    app.set_report(Tab::Logs, Report{{ReportLine{"kernel: bad", ReportTone::Bad}}});
    const ExportRequest logs = exported(app);
    CHECK(logs.tab == Tab::Logs);
    CHECK_FALSE(logs.order.has_value());
    const auto* content = std::get_if<export_content::ReportContent>(&logs.content);
    REQUIRE(content != nullptr);
    CHECK(content->report.lines.size() == 1);

    (void)app.handle_key(key(U'4'));
    CHECK(exported(app).content == ExportContent{export_content::Io{}});
}

TEST_CASE("app: services export the filtered names and refuse when systemd failed") {
    App app = app_with({});
    (void)app.handle_key(key(U'2'));
    CHECK_FALSE(app.handle_key(key(U'e')).has_value()); // no systemd data yet

    Model model = Model::empty(4);
    model.services = core::parse_systemctl_units(
        "b.service loaded active running B\nz.service loaded failed failed Z\n");
    app.apply_model(std::move(model));
    CHECK(
        exported(app).content ==
        ExportContent{export_content::Services{{"z.service", "b.service"}}});
}

ContainerView
container(std::string_view runtime, std::string_view id, std::string_view name, bool running) {
    return ContainerView{
        std::string(runtime),
        std::string(id),
        std::string(name),
        "nginx",
        running ? "Up 3 hours" : "Exited (0)",
        running,
        "3 processes · cpu 0.4% · mem 54.0M",
    };
}

App loaded_containers() {
    App app = app_with({});
    CHECK(app.handle_key(key(U'9')) == Reply{command::LoadContainers{}});
    ContainersView view;
    view.containers = {
        container("podman", "aaa111", "web", true), container("docker", "bbb222", "db", false)};
    view.has_runtime = true;
    app.set_containers(std::move(view));
    return app;
}

using Selected = std::optional<std::pair<std::string, std::string>>;

TEST_CASE("app: the containers tab loads once, selects and acts on the chosen container") {
    App app = loaded_containers();
    CHECK_FALSE(app.is_containers_loading());
    CHECK_FALSE(app.handle_key(key(U'1')).has_value());
    CHECK_FALSE(app.handle_key(key(U'9')).has_value()); // a loaded list is kept
    CHECK(app.selected_container == Selected{{"podman", "aaa111"}});

    (void)app.handle_key(key(Key::Kind::Down));
    CHECK(app.selected_container == Selected{{"docker", "bbb222"}});

    CHECK(app.handle_key(key(U'l')) == Reply{command::LoadContainerLogs{"docker", "bbb222", "db"}});

    CHECK_FALSE(app.handle_key(key(U'a')).has_value());
    CHECK(app.dialog.has_value());
    (void)app.handle_key(key(Key::Kind::Down)); // stop
    (void)app.handle_key(key(Key::Kind::Down)); // start
    CHECK(
        app.handle_key(key(Key::Kind::Enter)) ==
        Reply{command::ControlContainer{"docker", "bbb222", ContainerChoice::Start}});
}

TEST_CASE("app: container selection survives a refresh and falls back when it disappears") {
    App app = loaded_containers();
    (void)app.handle_key(key(Key::Kind::Down));
    ContainersView both;
    both.containers = {
        container("podman", "aaa111", "web", true), container("docker", "bbb222", "db", true)};
    both.has_runtime = true;
    app.set_containers(both);
    CHECK(app.selected_container == Selected{{"docker", "bbb222"}});

    ContainersView only_web;
    only_web.containers = {container("podman", "aaa111", "web", true)};
    only_web.has_runtime = true;
    app.set_containers(only_web);
    CHECK(app.selected_container == Selected{{"podman", "aaa111"}});

    CHECK(app.handle_key(key(U'R')) == Reply{command::LoadContainers{}});
    CHECK_FALSE(app.handle_key(key(U'R')).has_value()); // already loading
}

TEST_CASE("app: a runtime that failed is shown as a problem and nothing is selectable") {
    App app = app_with({});
    (void)app.handle_key(key(U'9'));
    app.set_containers(std::unexpected(std::string("docker: permission denied")));
    CHECK_FALSE(app.selected_container.has_value());
    CHECK_FALSE(app.handle_key(key(U'a')).has_value());
    CHECK_FALSE(app.dialog.has_value());
    CHECK_FALSE(app.handle_key(key(U'l')).has_value());
}

TEST_CASE("app: export of the containers tab waits for the list") {
    App app = app_with({});
    (void)app.handle_key(key(U'9'));
    CHECK_FALSE(app.handle_key(key(U'e')).has_value()); // still loading

    App loaded = loaded_containers();
    const ExportRequest request = exported(loaded);
    CHECK(request.tab == Tab::Containers);
    const auto* content = std::get_if<export_content::Containers>(&request.content);
    REQUIRE(content != nullptr);
    CHECK(content->view.containers.size() == 2);
}

std::vector<core::Upgrade> upgrades(std::string_view text) {
    auto parsed = core::parse_upgrades(text);
    REQUIRE(parsed.has_value());
    return *parsed;
}

PacmanView pacman_view(std::vector<core::Upgrade> repo, std::vector<AurView> aur) {
    PacmanView view;
    view.upgrades = std::move(repo);
    view.repo_source = RepoSource::Checkupdates;
    view.aur = std::move(aur);
    view.orphans = std::vector<std::string>{};
    view.kernel = std::unexpected(std::string("n/a"));
    view.pending_config = std::vector<std::string>{};
    view.cache = std::unexpected(std::string("n/a"));
    return view;
}

App app_on_pacman(PacmanView view) {
    App app = app_with({});
    CHECK(app.handle_key(key(U'3')) == Reply{command::RefreshPacman{}});
    app.set_pacman(std::move(view));
    return app;
}

TEST_CASE("app: updating waits for the report and says when there is nothing to do") {
    App app = app_with({});
    (void)app.handle_key(key(U'3'));
    CHECK_FALSE(app.handle_key(key(U'u')).has_value());
    CHECK_FALSE(app.dialog.has_value());
    CHECK(app.message->text.contains("wait"));

    app.set_pacman(pacman_view({}, {}));
    app.message.reset();
    (void)app.handle_key(key(U'u'));
    CHECK_FALSE(app.dialog.has_value());
    CHECK(app.message->text == "nothing to update");

    (void)app.handle_key(key(U'1'));
    (void)app.handle_key(key(U'u'));
    CHECK_FALSE(app.dialog.has_value()); // only the Pacman tab updates
}

TEST_CASE("app: repositories update as a whole and helpers offer all or a choice") {
    const PacmanView view = pacman_view(
        upgrades("linux 1 -> 2\nglibc 1 -> 2\n"),
        {AurView{"yay", upgrades("tool-a 1 -> 2\ntool-b 3 -> 4\n")},
         AurView{"paru", std::unexpected(std::string("no network"))}});
    App first = app_on_pacman(view);
    (void)first.handle_key(key(U'u'));
    CHECK(first.dialog.has_value());
    CHECK(
        first.handle_key(key(Key::Kind::Enter)) ==
        Reply{command::RunUpdate{update_plan::Repositories{}}});

    App second = app_on_pacman(view);
    (void)second.handle_key(key(U'u'));
    (void)second.handle_key(key(Key::Kind::Down));
    CHECK(
        second.handle_key(key(Key::Kind::Enter)) ==
        Reply{command::RunUpdate{update_plan::AurAll{"yay"}}});
}

TEST_CASE("app: choosing aur packages needs at least one and returns exactly the chosen") {
    App app = app_on_pacman(pacman_view(
        {}, {AurView{"yay", upgrades("tool-a 1 -> 2\ntool-b 3 -> 4\ntool-c 5 -> 6\n")}}));
    (void)app.handle_key(key(U'u'));
    (void)app.handle_key(key(Key::Kind::Down));                     // "choose packages…"
    CHECK_FALSE(app.handle_key(key(Key::Kind::Enter)).has_value()); // opens the picker
    CHECK(app.dialog.has_value());

    CHECK_FALSE(app.handle_key(key(Key::Kind::Enter)).has_value()); // nothing chosen: stays open
    CHECK(app.dialog.has_value());

    (void)app.handle_key(key(U' ')); // tool-a
    (void)app.handle_key(key(Key::Kind::Down));
    (void)app.handle_key(key(Key::Kind::Down));
    (void)app.handle_key(key(U' ')); // tool-c
    CHECK(
        app.handle_key(key(Key::Kind::Enter)) ==
        Reply{command::RunUpdate{update_plan::AurPackages{"yay", {"tool-a", "tool-c"}}}});
    CHECK_FALSE(app.dialog.has_value());
}

ProcessRow service_row(std::uint32_t pid, std::string_view unit) {
    ProcessRow process = row(pid, 0, 1, "svc");
    process.unit = std::string(unit);
    return process;
}

StaleView stale(std::uint32_t pid) {
    return StaleView{core::Pid(pid), "svc", "libssl.so.3"};
}

App doctor_app(PacmanView view, std::vector<ProcessRow> rows) {
    App app = app_with(std::move(rows));
    (void)app.handle_key(key(U'3'));
    app.set_pacman(std::move(view));
    return app;
}

TEST_CASE("app: the doctor needs the report and carries the services to restart") {
    App waiting = app_with({});
    (void)waiting.handle_key(key(U'3'));
    CHECK_FALSE(waiting.handle_key(key(U'D')).has_value());
    CHECK(waiting.message->text.contains("wait"));

    PacmanView view = pacman_view({}, {});
    view.stale = {stale(10), stale(11), stale(12), stale(99)};
    App app = doctor_app(
        view,
        {service_row(10, "sshd.service"),
         service_row(11, "sshd.service"),
         service_row(12, "app-firefox-3.scope")});
    CHECK(
        app.handle_key(key(U'D')) ==
        Reply{command::LoadDoctor{
            DoctorRequest{view, {"sshd.service"}}}}); // scopes and unknown pids are left out
}

TEST_CASE("app: services of the user manager are not offered for restart") {
    PacmanView view = pacman_view({}, {});
    view.stale = {stale(10), stale(11)};
    App app =
        doctor_app(view, {service_row(10, "sshd.service"), service_row(11, "pipewire.service")});
    app.model.services =
        core::parse_systemctl_units("sshd.service loaded active running OpenSSH\n");

    CHECK(
        app.handle_key(key(U'x')) ==
        Reply{command::RunUpdate{update_plan::RestartUnits{{"sshd.service"}}}});
}

TEST_CASE("app: snapshot needs an installed tool") {
    App without = doctor_app(pacman_view({}, {}), {});
    CHECK_FALSE(without.handle_key(key(U's')).has_value());
    CHECK(without.message->text.contains("snapper or timeshift"));

    PacmanView view = pacman_view({}, {});
    view.snapshot_tool = "snapper";
    App with = doctor_app(view, {});
    CHECK(
        with.handle_key(key(U's')) == Reply{command::RunUpdate{update_plan::Snapshot{"snapper"}}});
}

TEST_CASE("app: config merge and diffs need pacnew files") {
    App none = doctor_app(pacman_view({}, {}), {});
    CHECK_FALSE(none.handle_key(key(U'p')).has_value());
    CHECK_FALSE(none.handle_key(key(U'd')).has_value());
    CHECK(none.message->text.contains("no .pacnew"));

    PacmanView view = pacman_view({}, {});
    view.pending_config =
        std::vector<std::string>{"/etc/pacman.conf.pacnew", "/etc/old.conf.pacsave"};
    App app = doctor_app(view, {});
    CHECK(app.handle_key(key(U'p')) == Reply{command::RunUpdate{update_plan::MergeConfigs{}}});
    CHECK(
        app.handle_key(key(U'd')) ==
        Reply{command::LoadPacnewDiffs{
            {"/etc/pacman.conf.pacnew"}}}); // .pacsave files have nothing to compare
}

TEST_CASE("app: restarting services needs at least one stale service") {
    App none = doctor_app(pacman_view({}, {}), {});
    CHECK_FALSE(none.handle_key(key(U'x')).has_value());
    CHECK(none.message->text.contains("no service"));

    PacmanView view = pacman_view({}, {});
    view.stale = {stale(10)};
    App app = doctor_app(view, {service_row(10, "cups.service")});
    CHECK(
        app.handle_key(key(U'x')) ==
        Reply{command::RunUpdate{update_plan::RestartUnits{{"cups.service"}}}});
}

TEST_CASE("app: the doctor keys are only special on the pacman tab") {
    App app = app_with({row(1, 0, 10, "a"), row(2, 0, 900, "b")});
    CHECK_FALSE(app.handle_key(key(U'x')).has_value());
    CHECK_FALSE(app.handle_key(key(U'D')).has_value());
    (void)app.handle_key(key(U's'));
    CHECK(app.sort == SortKey::Memory); // s still sorts on the Processes tab
}

TEST_CASE("app: the update dialog offers a snapshot first when a tool exists") {
    PacmanView view = pacman_view(upgrades("linux 1 -> 2\n"), {});
    view.snapshot_tool = "timeshift";
    App safer = app_on_pacman(view);
    (void)safer.handle_key(key(U'u'));
    CHECK(
        safer.handle_key(key(Key::Kind::Enter)) ==
        Reply{command::RunUpdate{update_plan::RepositoriesAfterSnapshot{"timeshift"}}});

    App plain = app_on_pacman(pacman_view(upgrades("linux 1 -> 2\n"), {}));
    (void)plain.handle_key(key(U'u'));
    CHECK(
        plain.handle_key(key(Key::Kind::Enter)) ==
        Reply{command::RunUpdate{update_plan::Repositories{}}});
}

TEST_CASE("app: unreadable upgrade lists are not reported as nothing to update") {
    PacmanView view = pacman_view({}, {});
    view.upgrades = std::unexpected(std::string("no network"));
    App app = app_on_pacman(view);
    (void)app.handle_key(key(U'u'));
    CHECK_FALSE(app.dialog.has_value());
    REQUIRE(app.message.has_value());
    CHECK(app.message->kind == MessageKind::Error);
    CHECK(app.message->text.contains("cannot tell"));
}

TEST_CASE("app: sort keys on other tabs leave the process cursor alone") {
    App app = app_with({row(1, 0, 10, "a"), row(2, 0, 900, "b"), row(3, 0, 50, "c")});
    (void)app.handle_key(key(Key::Kind::Down));
    const auto before = app.selected_pid;
    (void)app.handle_key(key(U'2'));
    (void)app.handle_key(key(U'r'));
    (void)app.handle_key(key(U's'));
    (void)app.handle_key(key(U'1'));
    CHECK(app.selected_pid == before);
}

TEST_CASE("app: changing the order jumps to the first row so the effect is visible") {
    std::vector<ProcessRow> rows;
    for (std::uint32_t number = 1; number <= 30; ++number) {
        rows.push_back(row(number, 0, number, "p"));
    }
    App app = app_with(std::move(rows));
    for (int step = 0; step < 15; ++step) {
        (void)app.handle_key(key(Key::Kind::Down));
    }
    CHECK(app.selected_pid == core::Pid(15)); // cursor in the middle

    (void)app.handle_key(key(U'r'));
    CHECK(app.selected_pid == core::Pid(1)); // reverse: first of the new order

    (void)app.handle_key(key(U'G'));
    (void)app.handle_key(key(U's'));
    const auto top = app.visible_processes().front().index;
    CHECK(
        app.selected_pid == app.model.processes.at(top).pid); // next column: first of the new order
}

TEST_CASE("app: the selection follows the process, not the row") {
    App app = app_with({row(1, 0, 10, "a"), row(2, 0, 900, "b"), row(3, 0, 50, "c")});
    (void)app.handle_key(key(Key::Kind::Down));
    CHECK(app.selected_pid == core::Pid(3));

    Model model = app.model;
    model.processes = {row(1, 0, 999, "a"), row(2, 0, 900, "b"), row(3, 0, 50, "c")};
    app.apply_model(std::move(model));

    const auto rows = app.visible_processes();
    CHECK(app.selected_row_position(rows) == 2U);
    (void)app.handle_key(key(U'G'));
    CHECK(app.selected_pid == core::Pid(3));
    (void)app.handle_key(key(U'g'));
    CHECK(app.selected_pid == core::Pid(1));
    (void)app.handle_key(key(Key::Kind::PageDown));
    CHECK(app.selected_pid == core::Pid(3));
}

App busy_cpu_app() {
    App app{UiConfig{}};
    Model model = Model::empty(4);
    model.cpu_history.push(800);
    app.apply_model(std::move(model));
    return app;
}

TEST_CASE("app: the comma opens the alert settings, which take effect live and revert on cancel") {
    App app = busy_cpu_app();
    REQUIRE(app.alerts().empty());

    (void)app.handle_key(key(U','));
    REQUIRE(app.dialog.has_value());
    (void)app.handle_key(key(Key::Kind::Left));
    (void)app.handle_key(key(Key::Kind::Left));
    CHECK(app.config.alerts.thresholds.cpu.get() == 800);
    REQUIRE(app.alerts().size() == 1);
    CHECK(app.alerts().front().kind() == AlertKind::Cpu);

    (void)app.handle_key(key(Key::Kind::Escape));
    CHECK_FALSE(app.dialog.has_value());
    CHECK(app.config.alerts.thresholds.cpu.get() == 900);
    CHECK(app.alerts().empty());
}

TEST_CASE("app: saving the alert settings keeps them and hands them to the program") {
    App app = busy_cpu_app();
    (void)app.handle_key(key(U','));
    (void)app.handle_key(key(Key::Kind::Left));

    const Reply reply = app.handle_key(key(Key::Kind::Enter));

    REQUIRE(reply.has_value());
    const auto* save = std::get_if<command::SaveAlertSettings>(&*reply);
    REQUIRE(save != nullptr);
    CHECK(save->settings.thresholds.cpu.get() == 850);
    CHECK_FALSE(app.dialog.has_value());
    CHECK(app.config.alerts.thresholds.cpu.get() == 850);
}

TEST_CASE("app: testing the alert action keeps the dialog open") {
    App app = busy_cpu_app();
    (void)app.handle_key(key(U','));

    const Reply reply = app.handle_key(key(U't'));

    REQUIRE(reply.has_value());
    CHECK(std::holds_alternative<command::TestAlertAction>(*reply));
    CHECK(app.dialog.has_value());
}

TEST_CASE("app: the filter matches any column and can be cleared") {
    App app = app_with({row(10, 0, 5, "firefox"), row(11, 0, 5, "compiler")});
    (void)app.handle_key(key(U'/'));
    type(app, "COMPILER");
    CHECK(pids(app) == std::vector<std::uint32_t>{11});
    (void)app.handle_key(key(Key::Kind::Enter));
    CHECK(app.input == InputMode::Normal);
    CHECK(pids(app) == std::vector<std::uint32_t>{11});

    (void)app.handle_key(key(Key::Kind::Escape));
    CHECK(pids(app) == std::vector<std::uint32_t>{10, 11});

    (void)app.handle_key(key(U'/'));
    type(app, "11");
    CHECK(pids(app) == std::vector<std::uint32_t>{11});
    (void)app.handle_key(key(Key::Kind::Backspace));
    CHECK(pids(app) == std::vector<std::uint32_t>{10, 11});
    (void)app.handle_key(key(Key::Kind::Escape));
    CHECK(app.input == InputMode::Normal);
}

TEST_CASE("app: tree mode keeps children under parents") {
    App app = app_with({row(5, 1, 1, "child"), row(1, 0, 1, "init"), row(9, 5, 1, "grandchild")});
    (void)app.handle_key(key(U't'));
    std::vector<std::pair<std::uint32_t, std::size_t>> shape;
    for (const VisibleRow& visible : app.visible_processes()) {
        shape.emplace_back(app.model.processes.at(visible.index).pid.get(), visible.depth);
    }
    CHECK(shape == std::vector<std::pair<std::uint32_t, std::size_t>>{{1, 0}, {5, 1}, {9, 2}});
}

TEST_CASE("app: the signal dialog confirms the chosen signal") {
    App app = app_with({row(7, 0, 5, "victim")});
    (void)app.handle_key(key(U'j')); // selects the only row
    CHECK_FALSE(app.handle_key(key(U'K')).has_value());
    CHECK(app.dialog.has_value());

    (void)app.handle_key(key(Key::Kind::Down));
    (void)app.handle_key(key(Key::Kind::Down));
    (void)app.handle_key(key(Key::Kind::Down)); // clamps at SIGKILL

    CHECK(
        app.handle_key(key(Key::Kind::Enter)) ==
        Reply{command::SendSignal{id_of(7), SignalChoice::Kill}});
    CHECK_FALSE(app.dialog.has_value());
}

TEST_CASE("app: the signal dialog can be cancelled") {
    App app = app_with({row(7, 0, 5, "victim")});
    (void)app.handle_key(key(Key::Kind::Down));
    (void)app.handle_key(key(U'K'));
    CHECK_FALSE(app.handle_key(key(Key::Kind::Escape)).has_value());
    CHECK_FALSE(app.dialog.has_value());
    CHECK(app.handle_key(key(U'q')) == Reply{command::Quit{}});
}

TEST_CASE("app: a dialog needs a process and the process tab") {
    App empty = app_with({});
    (void)empty.handle_key(key(U'K'));
    CHECK_FALSE(empty.dialog.has_value());

    App app = app_with({row(7, 0, 5, "victim")});
    (void)app.handle_key(key(U'2'));
    (void)app.handle_key(key(U'K'));
    CHECK_FALSE(app.dialog.has_value());
}

TEST_CASE("app: arrow keys ask to step through a recording") {
    App app = app_with({row(1, 0, 5, "a")});
    CHECK(app.handle_key(key(Key::Kind::Left)) == Reply{command::SeekTo{Seek::Backward}});
    CHECK(app.handle_key(key(Key::Kind::Right)) == Reply{command::SeekTo{Seek::Forward}});

    (void)app.handle_key(key(U'K'));
    CHECK_FALSE(app.handle_key(key(Key::Kind::Left)).has_value()); // a dialog keeps the arrows
}

TEST_CASE("app: show_model ignores the pause that apply_model respects") {
    App app = app_with({row(1, 0, 5, "a")});
    (void)app.handle_key(key(U' '));
    CHECK(app.is_paused());

    Model next = Model::empty(4);
    next.processes = {row(2, 0, 5, "b")};
    app.apply_model(next);
    CHECK(app.model.processes.front().pid.get() == 1);

    app.show_model(next);
    CHECK(app.model.processes.front().pid.get() == 2);
    CHECK(app.selected_pid == core::Pid(2)); // the selection follows the new sample
}

TEST_CASE("app: report tabs request once and reload on demand") {
    App app = app_with({});
    CHECK(app.handle_key(key(U'5')) == Reply{command::LoadReport{Tab::Connections}});
    CHECK(app.is_report_loading(Tab::Connections));
    CHECK_FALSE(app.handle_key(key(U'R')).has_value()); // already loading

    app.set_report(Tab::Connections, Report{});
    CHECK_FALSE(app.is_report_loading(Tab::Connections));
    (void)app.handle_key(key(U'1'));
    CHECK_FALSE(app.handle_key(key(U'5')).has_value()); // a loaded report is kept
    CHECK(app.handle_key(key(U'R')) == Reply{command::LoadReport{Tab::Connections}});
}

TEST_CASE("app: a failed report becomes one red line") {
    App app = app_with({});
    app.set_report(Tab::Gpu, std::unexpected(std::string("no card")));
    const Progress<Report>& shown = app.reports.at(Tab::Gpu);
    CHECK(shown.is_loaded());
    CHECK(shown.value == Report{{ReportLine{"no card", ReportTone::Bad}}});
}

TEST_CASE("app: enter asks for the details of the selected process") {
    App app = app_with({row(7, 0, 5, "/usr/bin/victim --flag")});
    CHECK(
        app.handle_key(key(Key::Kind::Enter)) ==
        Reply{command::LoadDetail{id_of(7), "PID 7 · victim"}});

    (void)app.handle_key(key(U'2'));
    CHECK_FALSE(
        app.handle_key(key(Key::Kind::Enter)).has_value()); // only the process tab has details
}

TEST_CASE("app: lists are recomputed only when their inputs change") {
    App app = app_with({row(1, 0, 10, "alpha"), row(2, 0, 900, "zeta")});
    const std::size_t baseline = app.list_computations;

    for (int round = 0; round < 5; ++round) {
        CHECK(pids(app) == std::vector<std::uint32_t>{2, 1});
        (void)app.handle_key(key(Key::Kind::Down));
        (void)app.handle_key(key(Key::Kind::Up));
    }
    CHECK(app.list_computations == baseline); // moving is free

    (void)app.handle_key(key(U'r'));
    CHECK(app.list_computations == baseline + 1); // sorting recomputes
    CHECK(pids(app) == std::vector<std::uint32_t>{1, 2});

    (void)app.handle_key(key(U'/'));
    type(app, "zeta");
    CHECK(pids(app) == std::vector<std::uint32_t>{2}); // the filter recomputes

    const Model model = app.model;
    const std::size_t before = app.list_computations;
    app.apply_model(model);
    CHECK(pids(app) == std::vector<std::uint32_t>{2});
    CHECK(app.list_computations == before + 1); // a new sample recomputes
}

TEST_CASE("app: a new alert is listed and announced only once") {
    App app = app_with({});
    Model model = Model::empty(4);
    model.cpu_history.push(990);

    app.apply_model(model);
    CHECK(app.alerts().size() == 1);
    REQUIRE(app.message.has_value());
    const Message announced = *app.message;
    app.message.reset();
    CHECK(announced.text.starts_with("alert: cpu"));
    CHECK(announced.kind == MessageKind::Error);

    app.apply_model(model);
    CHECK_FALSE(app.message.has_value()); // an alert that is already known is silent

    app.apply_model(Model::empty(4));
    CHECK(app.alerts().empty());
}

TEST_CASE("app: a paused display keeps its alerts") {
    App app = app_with({});
    (void)app.handle_key(key(U' '));
    Model model = Model::empty(4);
    model.cpu_history.push(990);
    app.apply_model(model);
    CHECK(app.alerts().empty());
}

TEST_CASE("app: the nice dialog opens at the current value and confirms") {
    App app = app_with({row(7, 0, 5, "victim")});
    (void)app.handle_key(key(Key::Kind::Down));
    CHECK_FALSE(app.handle_key(key(U'n')).has_value());
    CHECK(app.dialog.has_value());

    (void)app.handle_key(key(Key::Kind::PageDown));
    CHECK(
        app.handle_key(key(Key::Kind::Enter)) ==
        Reply{command::SetNice{id_of(7), core::Nice::clamped(5)}});
    CHECK_FALSE(app.dialog.has_value());
}

TEST_CASE("app: the affinity dialog needs cores and returns the selection") {
    App app = app_with({row(7, 0, 5, "victim")});
    (void)app.handle_key(key(U'c'));
    CHECK_FALSE(app.dialog.has_value()); // no cores known yet

    Model model = app.model;
    model.cores = std::vector<core::Permille>(4, core::Permille(0));
    app.apply_model(std::move(model));
    (void)app.handle_key(key(U'c'));
    CHECK(app.dialog.has_value());

    (void)app.handle_key(key(U' ')); // drop CPU 0
    CHECK(
        app.handle_key(key(Key::Kind::Enter)) == Reply{command::SetAffinity{id_of(7), {1, 2, 3}}});
}

TEST_CASE("app: the service dialog opens only on the services tab") {
    App app = app_with({row(7, 0, 5, "victim")});
    Model model = Model::empty(4);
    model.services = core::parse_systemctl_units("a.service loaded active running A\n");
    app.apply_model(std::move(model));

    (void)app.handle_key(key(U'a'));
    CHECK_FALSE(app.dialog.has_value()); // processes tab ignores 'a'

    (void)app.handle_key(key(U'2'));
    (void)app.handle_key(key(U'a'));
    CHECK(app.dialog.has_value());
    CHECK(
        app.handle_key(key(Key::Kind::Enter)) ==
        Reply{command::ControlUnit{"a.service", ServiceAction::Restart}});
}

TEST_CASE("app: pause freezes the model and resume accepts it again") {
    App app = app_with({row(1, 0, 5, "a")});
    (void)app.handle_key(key(U' '));
    Model newer = Model::empty(4);
    newer.processes = {row(2, 0, 5, "b")};
    app.apply_model(newer);
    CHECK(pids(app) == std::vector<std::uint32_t>{1});
    (void)app.handle_key(key(U' '));
    app.apply_model(newer);
    CHECK(pids(app) == std::vector<std::uint32_t>{2});
}

TEST_CASE("app: opening the pacman tab requests the report once") {
    App app = app_with({});
    CHECK(app.handle_key(key(U'3')) == Reply{command::RefreshPacman{}});
    CHECK(app.is_pacman_loading());
    CHECK_FALSE(app.handle_key(key(U'R')).has_value());
    (void)app.handle_key(key(U'1'));
    CHECK_FALSE(app.handle_key(key(U'3')).has_value());
    CHECK(app.current_tab() == Tab::Pacman);
}

TEST_CASE("app: tab keys cycle and digits jump") {
    App app = app_with({});
    (void)app.handle_key(key(Key::Kind::BackTab));
    CHECK(app.current_tab() == Tab::Cgroups);
    (void)app.handle_key(key(Key::Kind::Tab));
    CHECK(app.current_tab() == Tab::Processes);
    (void)app.handle_key(key(U'2'));
    CHECK(app.current_tab() == Tab::Services);
    (void)app.handle_key(key(U'9'));
    CHECK(app.current_tab() == Tab::Containers);
    (void)app.handle_key(key(U'0')); // the tenth tab
    CHECK(app.current_tab() == Tab::Recording);
}

TEST_CASE("app: services list failed units first and offer logs") {
    App app = app_with({});
    Model model = Model::empty(4);
    model.services = core::parse_systemctl_units(
        "b.service loaded active running B\nz.service loaded failed failed Z\n"
        "a.service loaded inactive dead A\n");
    app.apply_model(std::move(model));
    (void)app.handle_key(key(U'2'));

    std::vector<std::string> names;
    for (const core::UnitRow* unit : app.visible_units()) {
        names.push_back(unit->name());
    }
    CHECK(names == std::vector<std::string>{"z.service", "a.service", "b.service"});

    CHECK(app.handle_key(key(U'l')) == Reply{command::LoadLogs{"z.service"}});
    (void)app.handle_key(key(Key::Kind::Down));
    CHECK(app.selected_unit == "a.service");
    app.set_logs("z.service", std::string("line 1\nline 2"));
    CHECK(app.logs->lines.size() == 2);
    (void)app.handle_key(key(Key::Kind::Escape));
    CHECK_FALSE(app.logs.has_value());
}

TEST_CASE("app: messages fade after a few ticks") {
    App app = app_with({});
    app.notify("done", MessageKind::Info);
    for (int tick = 0; tick < 3; ++tick) {
        app.tick();
    }
    CHECK(app.message.has_value());
    app.tick();
    CHECK_FALSE(app.message.has_value());
}

TEST_CASE("app: the printable form of a row hides the command line") {
    const std::string printed = row(7, 0, 5, "tool --token=s3cr3t").redacted();
    CHECK(printed.find("s3cr3t") == std::string::npos);
    CHECK(printed.find("<redacted>") != std::string::npos);
}

TEST_CASE("app: unrelated keys do nothing") {
    App app = app_with({});
    CHECK_FALSE(app.handle_key(key(Key::Kind::Enter)).has_value());
    CHECK_FALSE(app.handle_key(key(Key::Kind::Backspace)).has_value());
    CHECK_FALSE(app.handle_key(key(U'%')).has_value());
}

TEST_CASE("app: clicks resolve against what the last frame drew") {
    App app = app_with({row(1, 0, 10, "a"), row(2, 0, 900, "b"), row(3, 0, 50, "c")});
    app.hits = HitMap{
        .tab_row = 4,
        .tabs = {{0, 5, Tab::Processes}, {6, 12, Tab::Services}},
        .header_row = 6,
        .sortable = {{10, 14, SortKey::Pid}},
        .list = ListRows{7, 0, 3},
    };

    (void)app.handle_mouse(mouse_action::Click{8, 8}); // second visible row
    CHECK(app.selected_pid == core::Pid(3));

    (void)app.handle_mouse(mouse_action::Click{11, 6}); // the PID title
    CHECK(app.sort == SortKey::Pid);
    CHECK(app.selected_pid == core::Pid(1));
    (void)app.handle_mouse(mouse_action::Click{11, 6}); // again: reversed
    CHECK(app.descending != sorts_descending_by_default(SortKey::Pid));

    (void)app.handle_mouse(mouse_action::Click{7, 4});
    CHECK(app.current_tab() == Tab::Services);
}

TEST_CASE("app: the wheel moves the selection and scrolls the journal") {
    std::vector<ProcessRow> rows;
    for (std::uint32_t number = 1; number <= 10; ++number) {
        rows.push_back(row(number, 0, number, "p"));
    }
    App app = app_with(std::move(rows));
    (void)app.handle_mouse(mouse_action::WheelDown{});
    CHECK(app.selected_pid == core::Pid(7)); // three rows below pid 10

    app.set_logs("unit", std::string("1\n2\n3\n4\n5\n6\n7\n8\n9\n10"));
    (void)app.handle_mouse(mouse_action::WheelUp{});
    CHECK(app.logs->scroll == 3);
    CHECK(app.selected_pid == core::Pid(7)); // the journal took the wheel
    CHECK_FALSE(app.handle_mouse(mouse_action::Click{0, 0}).has_value()); // overlays swallow clicks
}

TEST_CASE("app: the Recording tab turns the recorder on and off and moves its window") {
    App app = app_with({});
    (void)app.handle_key(key(U'0'));
    REQUIRE(app.current_tab() == Tab::Recording);

    const Reply toggled = app.handle_key(key(U'g'));
    REQUIRE(toggled.has_value());
    const auto* turned_on = std::get_if<command::SetRecorder>(&*toggled);
    REQUIRE(turned_on != nullptr);
    CHECK(turned_on->settings.enabled);

    const Reply mode = app.handle_key(key(U'm'));
    REQUIRE(mode.has_value());
    CHECK(std::get<command::SetRecorder>(*mode).settings.mode == RecorderMode::Permanent);

    const Reply longer = app.handle_key(key(U'+'));
    REQUIRE(longer.has_value());
    CHECK(
        std::get<command::SetRecorder>(*longer).settings.window_seconds ==
        DEFAULT_WINDOW_SECONDS + WINDOW_STEP_SECONDS);
}

TEST_CASE("app: the window stays between its shortest and its longest") {
    App app = app_with({});
    (void)app.handle_key(key(U'0'));
    app.recording.settings.window_seconds = MIN_WINDOW_SECONDS;
    const Reply shorter = app.handle_key(key(U'-'));
    REQUIRE(shorter.has_value());
    CHECK(std::get<command::SetRecorder>(*shorter).settings.window_seconds == MIN_WINDOW_SECONDS);

    app.recording.settings.window_seconds = MAX_WINDOW_SECONDS;
    const Reply longer = app.handle_key(key(U'+'));
    REQUIRE(longer.has_value());
    CHECK(std::get<command::SetRecorder>(*longer).settings.window_seconds == MAX_WINDOW_SECONDS);
}

TEST_CASE("app: e exports, Enter opens the history and Escape closes it") {
    App app = app_with({});
    (void)app.handle_key(key(U'0'));

    const Reply exported = app.handle_key(key(U'e'));
    REQUIRE(exported.has_value());
    CHECK(std::holds_alternative<command::ExportRecording>(*exported));

    const Reply opened = app.handle_key(key(Key::Kind::Enter));
    REQUIRE(opened.has_value());
    CHECK(std::holds_alternative<command::OpenHistory>(*opened));

    app.history_label = "14:32:10 (-12 s)";
    const Reply closed = app.handle_key(key(Key::Kind::Escape));
    REQUIRE(closed.has_value());
    CHECK(std::holds_alternative<command::CloseHistory>(*closed));
}

TEST_CASE("app: the recorder keys do nothing on other tabs") {
    App app = app_with({});
    CHECK_FALSE(app.handle_key(key(U'm')).has_value());
    CHECK_FALSE(app.handle_key(key(U'+')).has_value());
}

TEST_CASE("app: on the Cgroups tab v switches the view and s cycles the ordering") {
    App app = app_with({});
    (void)app.handle_key(key(Key::Kind::BackTab));
    REQUIRE(app.current_tab() == Tab::Cgroups);
    CHECK(app.cgroup_view == CgroupView::Units);
    CHECK(app.cgroup_sort == CgroupSort::Cpu);

    CHECK_FALSE(app.handle_key(key(U'v')).has_value());
    CHECK(app.cgroup_view == CgroupView::Slices);
    CHECK_FALSE(app.handle_key(key(U's')).has_value());
    CHECK(app.cgroup_sort == CgroupSort::Memory);
    CHECK(app.sort == SortKey::Cpu); // the process ordering is left alone
}

TEST_CASE("app: exporting the Cgroups tab writes the rows in the order they are shown") {
    App app = app_with({});
    Model model = Model::empty(4);
    model.cgroups = {
        CgroupRow{
            .kind = core::CgroupKind::Service, .name = "low.service", .cpu = core::Permille(1)},
        CgroupRow{
            .kind = core::CgroupKind::Service, .name = "high.service", .cpu = core::Permille(9)},
    };
    app.apply_model(std::move(model));
    (void)app.handle_key(key(Key::Kind::BackTab));

    const Reply reply = app.handle_key(key(U'e'));

    REQUIRE(reply.has_value());
    const auto* exported = std::get_if<command::Export>(&*reply);
    REQUIRE(exported != nullptr);
    const auto* content = std::get_if<export_content::Cgroups>(&exported->request.content);
    REQUIRE(content != nullptr);
    REQUIRE(content->rows.size() == 2);
    CHECK(content->rows.front().name == "high.service");
}

TEST_CASE("app: the filter finds a process by the name of its application") {
    ProcessRow browser = row(10, 0, 5, "/opt/brave-bin/chrome_crashpad_handler --monitor-self");
    browser.app = "Brave";
    App app = app_with({browser, row(11, 0, 5, "compiler")});

    (void)app.handle_key(key(U'/'));
    type(app, "brave");

    CHECK(pids(app) == std::vector<std::uint32_t>{10});
}

} // namespace
} // namespace borba::tui
