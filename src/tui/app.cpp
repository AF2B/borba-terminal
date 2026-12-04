#include "borba/tui/app.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <compare>
#include <cstdlib>
#include <unordered_set>

#include "borba/core/checked.hpp"
#include "borba/core/text.hpp"
#include "borba/core/tree.hpp"
#include "borba/tui/widgets.hpp"

namespace borba::tui {

namespace {

constexpr std::size_t PID_DIGITS = 10; // a 32-bit identifier has at most ten decimal digits
constexpr unsigned char UTF8_CONTINUATION_MASK = 0xC0;
constexpr unsigned char UTF8_CONTINUATION_BITS = 0x80;

/// -1, 0 or 1 as `left` is before, equal to or after `right`.
template <typename Value> int three_way(const Value& left, const Value& right) {
    const auto order = left <=> right;
    if (std::is_lt(order)) {
        return -1;
    }
    return std::is_gt(order) ? 1 : 0;
}

/// One row waiting to be placed in order: the number it sorts by, copied out of the row.
struct RankedRow {
    std::uint64_t key;
    std::uint32_t pid;
    std::size_t index;
};

/// The number a row sorts by; the command column sorts by text, so it has no number.
std::uint64_t sort_key_of(const ProcessRow& process, SortKey sort) noexcept {
    switch (sort) {
    case SortKey::Cpu:
        return process.cpu.get();
    case SortKey::Memory:
        return process.memory.get();
    case SortKey::Pid:
        return process.pid.get();
    case SortKey::Command:
        return 0;
    }
    std::unreachable();
}

/// Whether `left` goes before `right`, given how their keys compared; ties go by PID, always
/// ascending.
bool goes_before(int ordering, bool descending, const RankedRow& left, const RankedRow& right) {
    if (descending) {
        ordering = -ordering;
    }
    if (ordering != 0) {
        return ordering < 0;
    }
    return left.pid < right.pid;
}

/// Whether `byte` is the second or later byte of a UTF-8 character.
bool is_continuation_byte(char byte) noexcept {
    return (static_cast<unsigned char>(byte) & UTF8_CONTINUATION_MASK) == UTF8_CONTINUATION_BITS;
}

constexpr std::uint8_t MESSAGE_TTL_TICKS = 4;
constexpr std::ptrdiff_t PAGE_ROWS = 10;
constexpr std::size_t PAGE_STEP = 10;
constexpr std::uint32_t FIRST_TAB_DIGIT = 1;
constexpr std::uint32_t TENTH_TAB_DIGIT = 0;
constexpr std::size_t TENTH_TAB_POSITION = 9;
constexpr std::size_t WHEEL_ROWS = 3;
constexpr std::string_view SERVICE_SUFFIX = ".service";
constexpr std::string_view PACNEW_SUFFIX = ".pacnew";
constexpr std::string_view WAIT_FOR_PACMAN = "wait for the Pacman report to finish loading";

bool is_char(Key key, char32_t character) noexcept {
    return key.kind == Key::Kind::Char && key.character == character;
}

std::size_t move_by(std::size_t current, std::ptrdiff_t delta, std::size_t last) noexcept {
    if (delta < 0) {
        const auto back = static_cast<std::size_t>(-(delta + 1)) + 1;
        return current > back ? current - back : 0;
    }
    const auto forward = static_cast<std::size_t>(delta);
    return forward > last - std::min(current, last) ? last : current + forward;
}

bool matches_filter(const ProcessRow& process, std::string_view needle) {
    std::array<char, PID_DIGITS> digits{};
    const auto written =
        std::to_chars(digits.data(), std::to_address(digits.end()), process.pid.get());
    const std::string_view pid_text(
        digits.data(), static_cast<std::size_t>(written.ptr - digits.data()));
    return core::contains_ignoring_ascii_case(process.command, needle) ||
           core::contains_ignoring_ascii_case(process.user, needle) ||
           core::contains_ignoring_ascii_case(process.unit, needle) ||
           core::contains_ignoring_ascii_case(process.package, needle) ||
           core::contains_ignoring_ascii_case(process.app, needle) || pid_text.contains(needle);
}

std::optional<std::ptrdiff_t> nav_step(Key key) noexcept {
    // Used by the journal overlay: positive scrolls toward older lines.
    if (key.kind == Key::Kind::Up || is_char(key, U'k')) {
        return 1;
    }
    if (key.kind == Key::Kind::Down || is_char(key, U'j')) {
        return -1;
    }
    if (key.kind == Key::Kind::PageUp) {
        return static_cast<std::ptrdiff_t>(PAGE_STEP);
    }
    if (key.kind == Key::Kind::PageDown) {
        return -static_cast<std::ptrdiff_t>(PAGE_STEP);
    }
    return std::nullopt;
}

std::string program_of(std::string_view command) {
    const std::string_view first = core::Tokens(command).next().value_or(std::string_view{});
    const std::size_t slash = first.rfind('/');
    return std::string(slash == std::string_view::npos ? first : first.substr(slash + 1));
}

std::pair<std::string, std::string> container_key(const ContainerView& container) {
    return {container.runtime, container.id};
}

} // namespace

App::App(const UiConfig& config_)
    : model(Model::empty(config_.history_len))
    , config(config_)
    , descending(sorts_descending_by_default(SortKey::Cpu))
    , layout(config_.tree ? ProcessLayout::Tree : ProcessLayout::Flat)
    , package_column(config_.show_package ? Visibility::Shown : Visibility::Hidden) {}

void App::apply_model(Model next) {
    if (playback == Playback::Live) {
        model = std::move(next);
        ++model_version_;
        refresh_alerts();
    }
    ensure_selection();
}

void App::show_model(Model next) {
    model = std::move(next);
    ++model_version_;
    refresh_alerts();
    ensure_selection();
}

void App::set_replay(std::size_t index, std::size_t total) {
    replay = std::make_pair(index, total);
}

void App::refresh_alerts() {
    std::vector<Alert> current = evaluate(model, config.alerts.thresholds);
    std::optional<std::string> announced;
    for (const Alert& alert : current) {
        const bool known = std::ranges::any_of(
            alerts_, [&alert](const Alert& earlier) { return earlier.kind() == alert.kind(); });
        if (!known) {
            announced = alert.to_string();
            break;
        }
    }
    alerts_ = std::move(current);
    if (announced.has_value()) {
        notify("alert: " + *announced, MessageKind::Error);
    }
}

void App::reevaluate_alerts() {
    alerts_ = evaluate(model, config.alerts.thresholds);
}

std::optional<Command> App::open_alert_settings_dialog() {
    dialog = Dialog::alerts(config.alerts);
    return std::nullopt;
}

void App::set_pacman(PacmanView view) {
    pacman = {Progress<PacmanView>::Kind::Loaded, std::move(view)};
}

void App::set_logs(std::string_view unit, const Shown<std::string>& result) {
    set_overlay("JOURNAL · " + std::string(unit), result);
}

void App::set_overlay(std::string title, const Shown<std::string>& result) {
    std::vector<std::string> lines;
    if (result.has_value()) {
        core::Lines reader(*result);
        while (const auto line = reader.next()) {
            lines.push_back(safe(*line));
        }
    } else {
        lines.push_back(safe(result.error()));
    }
    logs = LogView{std::move(title), std::move(lines), !result.has_value(), 0};
}

void App::set_report(Tab target, Shown<Report> result) {
    Report report;
    if (result.has_value()) {
        report = std::move(*result);
    } else {
        report.lines.push_back(ReportLine{result.error(), ReportTone::Bad});
    }
    reports.insert_or_assign(
        target, Progress<Report>{Progress<Report>::Kind::Loaded, std::move(report)});
}

void App::set_containers(Shown<ContainersView> result) {
    ContainersView view;
    if (result.has_value()) {
        view = std::move(*result);
    } else {
        view.problems.push_back(result.error());
    }
    containers = {Progress<ContainersView>::Kind::Loaded, std::move(view)};
    ensure_container_selection();
}

void App::notify(std::string text, MessageKind kind) {
    message = Message{std::move(text), kind, MESSAGE_TTL_TICKS};
}

void App::tick() {
    if (!message.has_value()) {
        return;
    }
    message->ttl = message->ttl > 0 ? static_cast<std::uint8_t>(message->ttl - 1) : 0;
    if (message->ttl == 0) {
        message.reset();
    }
}

bool App::is_report_loading(Tab target) const {
    const auto found = reports.find(target);
    return found != reports.end() && found->second.is_loading();
}

std::optional<Command> App::handle_key(Key key) {
    std::optional<Command> command = dispatch_key(key);
    ensure_selection();
    return command;
}

void App::ensure_selection() {
    const std::vector<VisibleRow> rows = visible_processes();
    if (!selected_row_position(rows).has_value()) {
        selected_pid.reset();
        if (!rows.empty() && rows.front().index < model.processes.size()) {
            selected_pid = model.processes[rows.front().index].pid;
        }
    }
    const std::vector<const core::UnitRow*> units = visible_units();
    const bool still_listed =
        selected_unit.has_value() && std::ranges::any_of(units, [this](const core::UnitRow* unit) {
            return unit->name() == *selected_unit;
        });
    if (!still_listed) {
        selected_unit.reset();
        if (!units.empty()) {
            selected_unit = units.front()->name();
        }
    }
    ensure_container_selection();
}

const std::vector<ContainerView>& App::listed_containers() const noexcept {
    return containers.value.containers;
}

void App::ensure_container_selection() {
    const std::vector<ContainerView>& listed = listed_containers();
    const bool still_listed = selected_container.has_value() &&
                              std::ranges::any_of(listed, [this](const ContainerView& container) {
                                  return container_key(container) == *selected_container;
                              });
    if (!still_listed) {
        selected_container.reset();
        if (!listed.empty()) {
            selected_container = container_key(listed.front());
        }
    }
}

const ContainerView* App::selected_container_view() const {
    if (tab != Tab::Containers || !selected_container.has_value()) {
        return nullptr;
    }
    for (const ContainerView& container : listed_containers()) {
        if (container_key(container) == *selected_container) {
            return &container;
        }
    }
    return nullptr;
}

void App::move_container_selection(std::ptrdiff_t delta) {
    const std::vector<ContainerView>& listed = listed_containers();
    if (listed.empty()) {
        return;
    }
    std::size_t current = 0;
    for (std::size_t position = 0; position < listed.size(); ++position) {
        if (selected_container.has_value() &&
            container_key(listed[position]) == *selected_container) {
            current = position;
            break;
        }
    }
    selected_container = container_key(listed[move_by(current, delta, listed.size() - 1)]);
}

std::optional<Command> App::dispatch_key(Key key) {
    if (dialog.has_value()) {
        return handle_dialog_key(key);
    }
    if (logs.has_value()) {
        handle_logs_key(key);
        return std::nullopt;
    }
    if (input == InputMode::Filtering) {
        handle_filter_key(key);
        return std::nullopt;
    }
    switch (key.kind) {
    case Key::Kind::Char:
        return handle_char(key.character);
    case Key::Kind::Up:
        return navigate(Nav::Up);
    case Key::Kind::Down:
        return navigate(Nav::Down);
    case Key::Kind::PageUp:
        return navigate(Nav::PageUp);
    case Key::Kind::PageDown:
        return navigate(Nav::PageDown);
    case Key::Kind::Home:
        return navigate(Nav::Top);
    case Key::Kind::End:
        return navigate(Nav::Bottom);
    case Key::Kind::Tab:
        return select_tab(tab_wrapping(static_cast<std::ptrdiff_t>(tab_index(tab)) + 1));
    case Key::Kind::BackTab:
        return select_tab(tab_wrapping(static_cast<std::ptrdiff_t>(tab_index(tab)) - 1));
    case Key::Kind::Escape:
        if (history_label.has_value()) {
            return Command{command::CloseHistory{}};
        }
        filter.clear();
        return std::nullopt;
    case Key::Kind::Left:
        return Command{command::SeekTo{Seek::Backward}};
    case Key::Kind::Right:
        return Command{command::SeekTo{Seek::Forward}};
    case Key::Kind::Enter:
        if (tab == Tab::Recording) {
            return Command{command::OpenHistory{}};
        }
        return request_detail();
    case Key::Kind::Backspace:
        return std::nullopt;
    }
    return std::nullopt;
}

std::optional<Command> App::handle_mouse(Mouse mouse) {
    std::optional<Command> command = dispatch_mouse(mouse);
    ensure_selection();
    return command;
}

std::optional<Command> App::dispatch_mouse(Mouse mouse) {
    if (dialog.has_value() || input == InputMode::Filtering) {
        return std::nullopt;
    }
    if (std::holds_alternative<mouse_action::WheelUp>(mouse)) {
        wheel(Nav::Up, Key::named(Key::Kind::Up));
        return std::nullopt;
    }
    if (std::holds_alternative<mouse_action::WheelDown>(mouse)) {
        wheel(Nav::Down, Key::named(Key::Kind::Down));
        return std::nullopt;
    }
    const auto& pressed = std::get<mouse_action::Click>(mouse);
    return click(pressed.column, pressed.row);
}

void App::wheel(Nav nav, Key key) {
    for (std::size_t row = 0; row < WHEEL_ROWS; ++row) {
        if (logs.has_value()) {
            handle_logs_key(key);
        } else {
            (void)navigate(nav);
        }
    }
}

std::optional<Command> App::click(std::uint16_t column, std::uint16_t row) {
    if (logs.has_value()) {
        return std::nullopt;
    }
    const HitMap snapshot = hits;
    if (const auto clicked_tab = snapshot.tab_at(column, row)) {
        return select_tab(*clicked_tab);
    }
    if (const auto key = snapshot.sort_at(column, row)) {
        sort_by(*key);
    } else if (const auto position = snapshot.list_position_at(row)) {
        select_position(*position);
    }
    return std::nullopt;
}

void App::sort_by(SortKey key) {
    if (sort == key) {
        descending = !descending;
    } else {
        sort = key;
        descending = sorts_descending_by_default(key);
    }
    jump_to_top();
}

void App::jump_to_top() {
    if (tab != Tab::Processes) {
        return;
    }
    const std::vector<VisibleRow> rows = visible_processes();
    if (!rows.empty() && rows.front().index < model.processes.size()) {
        selected_pid = model.processes[rows.front().index].pid;
    }
}

void App::select_position(std::size_t position) {
    switch (tab) {
    case Tab::Processes: {
        const std::vector<VisibleRow> rows = visible_processes();
        selected_pid.reset();
        if (position < rows.size() && rows[position].index < model.processes.size()) {
            selected_pid = model.processes[rows[position].index].pid;
        }
        break;
    }
    case Tab::Services: {
        const std::vector<const core::UnitRow*> units = visible_units();
        if (position < units.size()) {
            selected_unit = units[position]->name();
        }
        break;
    }
    case Tab::Containers: {
        const std::vector<ContainerView>& listed = listed_containers();
        if (position < listed.size()) {
            selected_container = container_key(listed[position]);
        }
        break;
    }
    case Tab::Pacman:
    case Tab::Io:
    case Tab::Connections:
    case Tab::Boot:
    case Tab::Logs:
    case Tab::Gpu:
    case Tab::Recording:
    case Tab::Cgroups:
        break;
    }
}

std::optional<Command> App::handle_recording_char(char32_t character) const {
    RecorderSettings settings = recording.settings;
    switch (character) {
    case U'g':
        settings.enabled = !settings.enabled;
        break;
    case U'm':
        settings.mode = settings.mode == RecorderMode::Rolling ? RecorderMode::Permanent
                                                               : RecorderMode::Rolling;
        break;
    case U'+':
    case U'=':
        settings.window_seconds =
            std::min(settings.window_seconds + WINDOW_STEP_SECONDS, MAX_WINDOW_SECONDS);
        break;
    case U'-':
        settings.window_seconds = std::max(
            settings.window_seconds > WINDOW_STEP_SECONDS
                ? settings.window_seconds - WINDOW_STEP_SECONDS
                : MIN_WINDOW_SECONDS,
            MIN_WINDOW_SECONDS);
        break;
    default:
        return std::nullopt;
    }
    return Command{command::SetRecorder{settings}};
}

bool App::handle_cgroup_char(char32_t character) {
    switch (character) {
    case U'v':
        cgroup_view = other_view(cgroup_view);
        break;
    case U's':
        cgroup_sort = next_cgroup_sort(cgroup_sort);
        break;
    default:
        return false;
    }
    scroll = 0;
    return true;
}

std::optional<Command> App::handle_char(char32_t character) {
    if (tab == Tab::Cgroups && handle_cgroup_char(character)) {
        return std::nullopt;
    }
    if (tab == Tab::Recording) {
        if (character == U'e') {
            return Command{command::ExportRecording{}};
        }
        if (auto changed = handle_recording_char(character)) {
            return changed;
        }
    }
    const bool on_pacman = tab == Tab::Pacman;
    if (on_pacman) {
        switch (character) {
        case U'D':
            return request_doctor();
        case U's':
            return request_snapshot();
        case U'p':
            return request_config_merge();
        case U'd':
            return request_pacnew_diffs();
        case U'x':
            return request_service_restart();
        default:
            break;
        }
    }
    switch (character) {
    case U'q':
        return Command{command::Quit{}};
    case U'j':
        return navigate(Nav::Down);
    case U'k':
        return navigate(Nav::Up);
    case U'g':
        return navigate(Nav::Top);
    case U'G':
        return navigate(Nav::Bottom);
    case U's':
        sort = next_sort_key(sort);
        descending = sorts_descending_by_default(sort);
        jump_to_top();
        return std::nullopt;
    case U'r':
        descending = !descending;
        jump_to_top();
        return std::nullopt;
    case U't':
        layout = layout == ProcessLayout::Flat ? ProcessLayout::Tree : ProcessLayout::Flat;
        return std::nullopt;
    case U'p':
        package_column =
            package_column == Visibility::Shown ? Visibility::Hidden : Visibility::Shown;
        return std::nullopt;
    case U' ':
        playback = playback == Playback::Live ? Playback::Paused : Playback::Live;
        return std::nullopt;
    case U'/':
        if (tab == Tab::Processes || tab == Tab::Services) {
            input = InputMode::Filtering;
        }
        return std::nullopt;
    case U'K':
        return open_signal_dialog();
    case U'n':
        return open_nice_dialog();
    case U'c':
        return open_affinity_dialog();
    case U'a':
        return open_service_dialog();
    case U'R':
        return request_reload();
    case U'l':
        return request_logs();
    case U'e':
        return request_export();
    case U'u':
        return open_update_dialog();
    case U',':
        return open_alert_settings_dialog();
    default:
        break;
    }
    if (character >= U'0' && character <= U'9') {
        const std::uint32_t digit = character - U'0';
        if (digit >= FIRST_TAB_DIGIT && digit - FIRST_TAB_DIGIT < ALL_TABS.size()) {
            return select_tab(ALL_TABS[digit - FIRST_TAB_DIGIT]);
        }
        // The tenth tab has no digit of its own: 0 comes after 9 on the keyboard.
        if (digit == TENTH_TAB_DIGIT && ALL_TABS.size() > TENTH_TAB_POSITION) {
            return select_tab(ALL_TABS[TENTH_TAB_POSITION]);
        }
    }
    return std::nullopt;
}

std::optional<Command> App::select_tab(Tab target) {
    if (target != tab) {
        scroll = 0;
    }
    tab = target;
    if (target == Tab::Pacman && pacman.kind == Progress<PacmanView>::Kind::NotRequested) {
        return request_pacman();
    }
    if (tab_is_report(target) && !reports.contains(target)) {
        return request_report(target);
    }
    if (target == Tab::Containers &&
        containers.kind == Progress<ContainersView>::Kind::NotRequested) {
        return request_containers();
    }
    return std::nullopt;
}

std::optional<Command> App::request_reload() {
    if (tab_is_report(tab)) {
        return request_report(tab);
    }
    if (tab == Tab::Containers) {
        return request_containers();
    }
    return request_pacman();
}

std::optional<Command> App::request_containers() {
    if (is_containers_loading()) {
        return std::nullopt;
    }
    containers.kind = Progress<ContainersView>::Kind::Loading;
    return Command{command::LoadContainers{}};
}

std::optional<Command> App::request_report(Tab target) {
    if (is_report_loading(target)) {
        return std::nullopt;
    }
    reports.insert_or_assign(target, Progress<Report>{Progress<Report>::Kind::Loading, {}});
    return Command{command::LoadReport{target}};
}

std::optional<Command> App::request_pacman() {
    if (tab != Tab::Pacman || is_pacman_loading()) {
        return std::nullopt;
    }
    pacman.kind = Progress<PacmanView>::Kind::Loading;
    return Command{command::RefreshPacman{}};
}

std::optional<Command> App::not_ready_to_export() {
    notify("nothing to export yet: wait for this tab to finish loading", MessageKind::Error);
    return std::nullopt;
}

std::optional<Command> App::request_export() {
    ExportContent content = export_content::Io{};
    switch (tab) {
    case Tab::Processes: {
        export_content::Processes processes;
        for (const VisibleRow& row : visible_processes()) {
            if (row.index < model.processes.size()) {
                processes.pids.push_back(model.processes[row.index].pid);
            }
        }
        content = std::move(processes);
        break;
    }
    case Tab::Services: {
        if (!model.services.has_value()) {
            notify("nothing to export: " + model.services.error(), MessageKind::Error);
            return std::nullopt;
        }
        export_content::Services services;
        for (const core::UnitRow* unit : visible_units()) {
            services.units.push_back(unit->name());
        }
        content = std::move(services);
        break;
    }
    case Tab::Io:
        break;
    case Tab::Pacman:
        if (!pacman.is_loaded()) {
            return not_ready_to_export();
        }
        content = export_content::Pacman{pacman.value};
        break;
    case Tab::Containers:
        if (!containers.is_loaded()) {
            return not_ready_to_export();
        }
        content = export_content::Containers{containers.value};
        break;
    case Tab::Recording:
        return Command{command::ExportRecording{}};
    case Tab::Cgroups: {
        export_content::Cgroups cgroups;
        for (const CgroupRow* row : visible_cgroups(model, cgroup_view, cgroup_sort)) {
            cgroups.rows.push_back(*row);
        }
        content = std::move(cgroups);
        break;
    }
    case Tab::Connections:
    case Tab::Boot:
    case Tab::Logs:
    case Tab::Gpu: {
        const auto found = reports.find(tab);
        if (found == reports.end() || !found->second.is_loaded()) {
            return not_ready_to_export();
        }
        content = export_content::ReportContent{found->second.value};
        break;
    }
    }
    std::optional<ExportOrder> order;
    if (tab == Tab::Processes) {
        order = ExportOrder{sort, descending, layout == ProcessLayout::Tree};
    }
    return Command{command::Export{ExportRequest{
        tab,
        std::string(core::trim(filter)),
        order,
        std::move(content),
    }}};
}

std::optional<Command> App::request_detail() const {
    const ProcessRow* process = selected_process();
    if (process == nullptr) {
        return std::nullopt;
    }
    return Command{command::LoadDetail{
        core::ProcessId(process->pid, process->start_time),
        "PID " + std::to_string(process->pid.get()) + " · " + program_of(process->command),
    }};
}

std::optional<Command> App::request_logs() {
    if (tab == Tab::Services) {
        if (!selected_unit.has_value()) {
            return std::nullopt;
        }
        return Command{command::LoadLogs{*selected_unit}};
    }
    if (tab == Tab::Containers) {
        const ContainerView* container = selected_container_view();
        if (container == nullptr) {
            return std::nullopt;
        }
        return Command{
            command::LoadContainerLogs{container->runtime, container->id, container->name}};
    }
    return std::nullopt;
}

const ProcessRow* App::selected_process() const {
    if (tab != Tab::Processes || !selected_pid.has_value()) {
        return nullptr;
    }
    for (const ProcessRow& process : model.processes) {
        if (process.pid == *selected_pid) {
            return &process;
        }
    }
    return nullptr;
}

std::optional<Command> App::open_signal_dialog() {
    const ProcessRow* process = selected_process();
    if (process != nullptr) {
        dialog =
            Dialog::signal(core::ProcessId(process->pid, process->start_time), process->command);
    }
    return std::nullopt;
}

std::optional<Command> App::open_nice_dialog() {
    const ProcessRow* process = selected_process();
    if (process != nullptr) {
        dialog = Dialog::nice(
            core::ProcessId(process->pid, process->start_time), process->command, process->nice);
    }
    return std::nullopt;
}

std::optional<Command> App::open_affinity_dialog() {
    const std::size_t cpu_count = model.cores.size();
    const ProcessRow* process = selected_process();
    if (process != nullptr && cpu_count != 0) {
        dialog = Dialog::affinity(
            core::ProcessId(process->pid, process->start_time), process->command, cpu_count);
    }
    return std::nullopt;
}

const PacmanView* App::ready_pacman() {
    if (pacman.is_loaded()) {
        return &pacman.value;
    }
    notify(std::string(WAIT_FOR_PACMAN), MessageKind::Error);
    return nullptr;
}

bool App::is_system_service(std::string_view unit) const {
    if (!unit.ends_with(SERVICE_SUFFIX)) {
        return false;
    }
    if (!model.services.has_value()) {
        return true;
    }
    return std::ranges::any_of(model.services->units(), [unit](const core::UnitRow& known) {
        return known.name() == unit;
    });
}

std::vector<std::string> App::stale_service_units() const {
    if (!pacman.is_loaded()) {
        return {};
    }
    std::vector<std::string> units;
    for (const StaleView& stale : pacman.value.stale) {
        for (const ProcessRow& process : model.processes) {
            if (process.pid == stale.pid && is_system_service(process.unit)) {
                units.push_back(process.unit);
                break;
            }
        }
    }
    std::ranges::sort(units);
    units.erase(std::ranges::unique(units).begin(), units.end());
    return units;
}

std::optional<Command> App::request_doctor() {
    const PacmanView* view = ready_pacman();
    if (view == nullptr) {
        return std::nullopt;
    }
    return Command{command::LoadDoctor{DoctorRequest{*view, stale_service_units()}}};
}

std::optional<Command> App::request_snapshot() {
    const PacmanView* view = ready_pacman();
    if (view == nullptr) {
        return std::nullopt;
    }
    if (view->snapshot_tool.has_value()) {
        return Command{command::RunUpdate{update_plan::Snapshot{*view->snapshot_tool}}};
    }
    notify("no snapshot tool found: install snapper or timeshift", MessageKind::Error);
    return std::nullopt;
}

std::optional<std::vector<std::string>> App::pending_config_files() {
    const PacmanView* view = ready_pacman();
    if (view == nullptr) {
        return std::nullopt;
    }
    if (!view->pending_config.has_value()) {
        notify("cannot list .pacnew files: " + view->pending_config.error(), MessageKind::Error);
        return std::nullopt;
    }
    if (view->pending_config->empty()) {
        notify("no .pacnew files to review", MessageKind::Info);
        return std::nullopt;
    }
    return *view->pending_config;
}

std::optional<Command> App::request_config_merge() {
    if (!pending_config_files().has_value()) {
        return std::nullopt;
    }
    return Command{command::RunUpdate{update_plan::MergeConfigs{}}};
}

std::optional<Command> App::request_pacnew_diffs() {
    const auto files = pending_config_files();
    if (!files.has_value()) {
        return std::nullopt;
    }
    std::vector<std::string> pacnew;
    for (const std::string& file : *files) {
        if (file.ends_with(PACNEW_SUFFIX)) {
            pacnew.push_back(file);
        }
    }
    if (pacnew.empty()) {
        notify("only .pacsave files are left: nothing to compare", MessageKind::Info);
        return std::nullopt;
    }
    return Command{command::LoadPacnewDiffs{std::move(pacnew)}};
}

std::optional<Command> App::request_service_restart() {
    if (ready_pacman() == nullptr) {
        return std::nullopt;
    }
    std::vector<std::string> units = stale_service_units();
    if (units.empty()) {
        notify("no service is running with a replaced library", MessageKind::Info);
        return std::nullopt;
    }
    return Command{command::RunUpdate{update_plan::RestartUnits{std::move(units)}}};
}

std::optional<Command> App::open_update_dialog() {
    if (tab != Tab::Pacman) {
        return std::nullopt;
    }
    if (!pacman.is_loaded()) {
        notify(std::string(WAIT_FOR_PACMAN), MessageKind::Error);
        return std::nullopt;
    }
    const PacmanView& view = pacman.value;
    if (auto picker = Dialog::update(view)) {
        dialog = std::move(*picker);
        return std::nullopt;
    }
    const bool unknown =
        !view.upgrades.has_value() ||
        std::ranges::any_of(view.aur, [](const AurView& aur) { return !aur.upgrades.has_value(); });
    if (unknown) {
        notify(
            "cannot tell what is pending: some upgrade lists could not be read",
            MessageKind::Error);
    } else {
        notify("nothing to update", MessageKind::Info);
    }
    return std::nullopt;
}

std::optional<Command> App::open_service_dialog() {
    if (tab == Tab::Containers) {
        const ContainerView* container = selected_container_view();
        if (container != nullptr) {
            dialog = Dialog::container(container->runtime, container->id, container->name);
        }
        return std::nullopt;
    }
    if (tab == Tab::Services && selected_unit.has_value()) {
        dialog = Dialog::service(*selected_unit);
    }
    return std::nullopt;
}

std::optional<Command> App::handle_dialog_key(Key key) {
    if (!dialog.has_value()) {
        return std::nullopt;
    }
    DialogOutcome outcome = dialog->handle_key(key);
    // Adjusting the alert settings shows its effect at once; cancelling puts the old ones back.
    if (const AlertSettings* working = dialog->alert_working()) {
        if (outcome.kind == DialogOutcome::Kind::Closed) {
            config.alerts = *dialog->alert_original();
        } else {
            config.alerts = *working;
        }
        reevaluate_alerts();
    }
    switch (outcome.kind) {
    case DialogOutcome::Kind::Open:
        return std::nullopt;
    case DialogOutcome::Kind::Act:
        return std::move(outcome.command);
    case DialogOutcome::Kind::Closed:
        dialog.reset();
        return std::nullopt;
    case DialogOutcome::Kind::Confirmed:
        dialog.reset();
        return std::move(outcome.command);
    case DialogOutcome::Kind::Switch:
        if (outcome.next != nullptr) {
            dialog = *outcome.next;
        }
        return std::nullopt;
    }
    return std::nullopt;
}

void App::handle_logs_key(Key key) {
    if (key.kind == Key::Kind::Escape || is_char(key, U'q')) {
        logs.reset();
        return;
    }
    if (!logs.has_value()) {
        return;
    }
    const std::size_t last = logs->lines.empty() ? 0 : logs->lines.size() - 1;
    if (key.kind == Key::Kind::Home || is_char(key, U'g')) {
        logs->scroll = last;
    } else if (key.kind == Key::Kind::End || is_char(key, U'G')) {
        logs->scroll = 0;
    } else if (const auto step = nav_step(key)) {
        const auto distance = static_cast<std::size_t>(std::abs(*step));
        logs->scroll = *step > 0 ? std::min(logs->scroll + distance, last)
                                 : core::saturating_sub(logs->scroll, distance);
    }
}

void App::handle_filter_key(Key key) {
    if (key.kind == Key::Kind::Char) {
        core::append_utf8(filter, key.character);
    } else if (key.kind == Key::Kind::Backspace) {
        while (!filter.empty() && is_continuation_byte(filter.back())) {
            filter.pop_back();
        }
        if (!filter.empty()) {
            filter.pop_back();
        }
    } else if (key.kind == Key::Kind::Enter) {
        input = InputMode::Normal;
    } else if (key.kind == Key::Kind::Escape) {
        filter.clear();
        input = InputMode::Normal;
    }
}

std::optional<Command> App::navigate(Nav nav) {
    std::ptrdiff_t delta = 0;
    switch (nav) {
    case Nav::Up:
        delta = -1;
        break;
    case Nav::Down:
        delta = 1;
        break;
    case Nav::PageUp:
        delta = -PAGE_ROWS;
        break;
    case Nav::PageDown:
        delta = PAGE_ROWS;
        break;
    case Nav::Top:
        delta = std::numeric_limits<std::ptrdiff_t>::min();
        break;
    case Nav::Bottom:
        delta = std::numeric_limits<std::ptrdiff_t>::max();
        break;
    }
    switch (tab) {
    case Tab::Processes:
        move_process_selection(delta);
        break;
    case Tab::Services:
        move_service_selection(delta);
        break;
    case Tab::Containers:
        move_container_selection(delta);
        break;
    case Tab::Pacman:
    case Tab::Io:
    case Tab::Connections:
    case Tab::Boot:
    case Tab::Logs:
    case Tab::Gpu:
    case Tab::Recording:
    case Tab::Cgroups:
        scroll = std::min(
            move_by(scroll, delta, std::numeric_limits<std::size_t>::max() / 2), max_scroll);
        break;
    }
    return std::nullopt;
}

void App::move_process_selection(std::ptrdiff_t delta) {
    const std::vector<VisibleRow> rows = visible_processes();
    if (rows.empty()) {
        return;
    }
    const std::size_t current = selected_row_position(rows).value_or(0);
    const std::size_t target = move_by(current, delta, rows.size() - 1);
    selected_pid.reset();
    if (rows[target].index < model.processes.size()) {
        selected_pid = model.processes[rows[target].index].pid;
    }
}

void App::move_service_selection(std::ptrdiff_t delta) {
    const std::vector<const core::UnitRow*> units = visible_units();
    if (units.empty()) {
        return;
    }
    std::size_t current = 0;
    for (std::size_t position = 0; position < units.size(); ++position) {
        if (selected_unit.has_value() && units[position]->name() == *selected_unit) {
            current = position;
            break;
        }
    }
    selected_unit = units[move_by(current, delta, units.size() - 1)]->name();
}

std::optional<std::size_t> App::selected_row_position(const std::vector<VisibleRow>& rows) const {
    if (!selected_pid.has_value()) {
        return std::nullopt;
    }
    for (std::size_t position = 0; position < rows.size(); ++position) {
        if (rows[position].index < model.processes.size() &&
            model.processes[rows[position].index].pid == *selected_pid) {
            return position;
        }
    }
    return std::nullopt;
}

void App::ensure_lists() const {
    const ListKey key{model_version_, filter, sort, descending, layout};
    if (list_key_.has_value() && *list_key_ == key) {
        return;
    }
    ++list_computations;
    cached_processes_ = compute_visible_processes();
    cached_units_ = compute_visible_units();
    list_key_ = key;
}

std::vector<VisibleRow> App::visible_processes() const {
    ensure_lists();
    return cached_processes_;
}

std::vector<VisibleRow> App::compute_visible_processes() const {
    const std::string needle = core::to_lower_ascii(core::trim(filter));
    std::vector<bool> matching(model.processes.size(), false);
    for (std::size_t index = 0; index < model.processes.size(); ++index) {
        matching[index] = needle.empty() || matches_filter(model.processes[index], needle);
    }

    std::vector<VisibleRow> rows;
    if (layout == ProcessLayout::Tree) {
        std::vector<core::PidLink> links;
        links.reserve(model.processes.size());
        for (const ProcessRow& process : model.processes) {
            links.push_back({process.pid, process.parent});
        }
        for (const core::TreeRow& row : core::order_as_tree(links)) {
            if (matching[row.index()]) {
                rows.push_back({row.index(), row.depth()});
            }
        }
        return rows;
    }

    // The keys are read once into a compact array, so sorting does not chase the rows around.
    std::vector<RankedRow> ranked;
    ranked.reserve(matching.size());
    for (std::size_t index = 0; index < matching.size(); ++index) {
        if (matching[index]) {
            ranked.push_back(
                {sort_key_of(model.processes[index], sort),
                 model.processes[index].pid.get(),
                 index});
        }
    }
    if (sort == SortKey::Command) {
        std::ranges::sort(ranked, [this](const RankedRow& left, const RankedRow& right) {
            const int ordering = three_way(
                std::string_view(model.processes[left.index].command),
                std::string_view(model.processes[right.index].command));
            return goes_before(ordering, descending, left, right);
        });
    } else {
        std::ranges::sort(ranked, [this](const RankedRow& left, const RankedRow& right) {
            return goes_before(three_way(left.key, right.key), descending, left, right);
        });
    }
    rows.reserve(ranked.size());
    for (const RankedRow& row : ranked) {
        rows.push_back({row.index, 0});
    }
    return rows;
}

std::vector<const core::UnitRow*> App::visible_units() const {
    ensure_lists();
    std::vector<const core::UnitRow*> units;
    if (!model.services.has_value()) {
        return units;
    }
    for (const std::size_t position : cached_units_) {
        if (position < model.services->units().size()) {
            units.push_back(&model.services->units()[position]);
        }
    }
    return units;
}

std::vector<std::size_t> App::compute_visible_units() const {
    if (!model.services.has_value()) {
        return {};
    }
    const std::string needle = core::to_lower_ascii(core::trim(filter));
    const std::vector<core::UnitRow>& all = model.services->units();
    std::vector<std::size_t> positions;
    for (std::size_t position = 0; position < all.size(); ++position) {
        const core::UnitRow& unit = all[position];
        if (needle.empty() || core::to_lower_ascii(unit.name()).contains(needle) ||
            core::to_lower_ascii(unit.description()).contains(needle)) {
            positions.push_back(position);
        }
    }
    std::ranges::sort(positions, [&all](std::size_t left, std::size_t right) {
        const bool left_ok = all[left].active() != core::ActiveState::Failed;
        const bool right_ok = all[right].active() != core::ActiveState::Failed;
        if (left_ok != right_ok) {
            return !left_ok;
        }
        return all[left].name() < all[right].name();
    });
    return positions;
}

} // namespace borba::tui
