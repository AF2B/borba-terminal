#include "borba/tui/draw.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "borba/core/text.hpp"
#include "borba/tui/widgets.hpp"

#ifndef BORBA_TERMINAL_VERSION
#define BORBA_TERMINAL_VERSION "0.0.0"
#endif

namespace borba::tui {

namespace {

constexpr std::string_view WORDMARK_DOT = ".";
constexpr std::string_view PRODUCT_NAME = "borba-terminal";
constexpr std::string_view PRODUCT_VERSION = BORBA_TERMINAL_VERSION;
constexpr std::size_t MAX_CORE_ROWS = 8;
constexpr std::uint16_t MIN_TOP_HEIGHT = 6;
constexpr std::uint16_t BORDER_ROWS = 2;
constexpr std::uint16_t CPU_PANEL_PERCENT = 55;
constexpr std::uint16_t FULL_PERCENT = 100;
constexpr std::uint16_t DIALOG_WIDTH = 62;
constexpr std::size_t NARROW_WIDTH = 100;
constexpr std::size_t WIDE_WIDTH = 120;
constexpr std::string_view NOT_AVAILABLE = "n/a";
constexpr std::uint64_t SECONDS_PER_MINUTE = 60;
constexpr std::uint64_t SECONDS_PER_HOUR = 3'600;
constexpr std::uint64_t SECONDS_PER_DAY = 86'400;
constexpr std::size_t SPARK_RESERVED = 16;
constexpr std::size_t NET_SPARK_WIDTH = 30;
constexpr std::size_t PID_WIDTH = 7;
constexpr std::size_t USER_WIDTH = 10;
constexpr std::size_t STATE_WIDTH = 2;
constexpr std::size_t CPU_WIDTH = 6;
constexpr std::size_t MEMORY_WIDTH = 7;
constexpr std::size_t THREADS_WIDTH = 4;
constexpr std::size_t UNIT_WIDTH = 26;
constexpr std::size_t PACKAGE_WIDTH = 16;
constexpr std::size_t SERVICE_NAME_WIDTH = 40;
constexpr std::size_t ACTIVE_WIDTH = 12;
constexpr std::size_t SUB_WIDTH = 10;
constexpr std::size_t CONTAINER_NAME_WIDTH = 24;
constexpr std::size_t CONTAINER_ID_WIDTH = 12;
constexpr std::size_t RUNTIME_WIDTH = 7;
constexpr std::size_t CONTAINER_STATUS_WIDTH = 26;
constexpr std::size_t MOUNT_WIDTH = 16;
constexpr std::size_t FS_TYPE_WIDTH = 6;
constexpr std::size_t INTERFACE_WIDTH = 12;
constexpr std::size_t RATE_WIDTH = 10;
constexpr std::uint16_t HEADER_INFO_WIDTH = 48;
constexpr std::uint16_t HEADER_LOGO_WIDTH = 34;
constexpr std::size_t COMMAND_TITLE_WIDTH = 8;
constexpr std::size_t SEPARATOR_WIDTH = 1;
constexpr std::size_t HINT_PADDING = 2;
constexpr std::size_t RECORDING_LABEL_WIDTH = 14;
constexpr std::size_t CGROUP_NAME_WIDTH = 46;
constexpr std::size_t CGROUP_PROCESSES_WIDTH = 6;
constexpr std::size_t CGROUP_INDENT = 2;
constexpr std::string_view NO_CGROUPS =
    "no cgroup data: this needs cgroup v2 mounted at /sys/fs/cgroup";
constexpr std::string_view ALERT_MARK = "⚠ ";
constexpr std::string_view ALERT_SEPARATOR = " · ";
constexpr std::uint16_t JOURNAL_MARGIN_X = 4;
constexpr std::uint16_t JOURNAL_MARGIN_Y = 2;
constexpr std::size_t CORE_CELL_EXTRA = 11;
constexpr std::size_t CORE_GAP = 2; // blank columns between the two columns of cores
constexpr std::size_t MIN_BAR = 4;
constexpr std::size_t MAX_BAR = 40;
constexpr std::size_t MEMORY_BAR_RESERVED = 24;
constexpr std::size_t MIN_TOP_ROWS = 2;
constexpr std::size_t NET_SPARK_RESERVED = 40;
constexpr std::size_t MIN_NET_SPARK = 8;
constexpr std::size_t MOUNT_BAR_RESERVED = 48;
constexpr std::size_t MIN_MOUNT_BAR = 8;
constexpr std::size_t REPORT_NAME_WIDTH = 32;
constexpr std::size_t STALE_PID_WIDTH = 7;
constexpr std::size_t STALE_COMM_WIDTH = 16;
constexpr std::size_t PROCESS_ROWS_FOR_HEADER = 1;
constexpr std::size_t CONTAINER_NOTE_MINIMUM_ROWS = 1;
constexpr std::size_t PERCENT_CELL_WIDTH = 5;
constexpr std::uint64_t FULL_PERMILLE = 1'000;
constexpr std::size_t SPANS_PER_TAB = 3;
constexpr std::uint16_t MIN_BODY_HEIGHT = 3;
constexpr std::size_t HEADER_PART = 0;
constexpr std::size_t TOP_PART = 1;
constexpr std::size_t TABS_PART = 2;
constexpr std::size_t BODY_PART = 3;
constexpr std::size_t STATUS_PART = 4;
constexpr std::uint16_t HALF = 2;

/// The colors and weights the screens use.
struct Styles {
    Style base;
    Style secondary;
    Style accent;
    Style border;
    Style danger;
    Style ok;
    Style selected;
    Style strong;

    [[nodiscard]] static Styles of(const Theme& theme) {
        const Style base = Style{}.with_fg(theme.foreground).with_bg(theme.background);
        return {
            .base = base,
            .secondary = base.with_fg(theme.secondary),
            .accent = base.with_fg(theme.accent),
            .border = base.with_fg(theme.border),
            .danger = base.with_fg(theme.danger),
            .ok = base.with_fg(theme.ok),
            .selected =
                Style{}.with_fg(theme.selected_foreground).with_bg(theme.selected_background),
            .strong = base.bold(),
        };
    }

    [[nodiscard]] Style heat(Heat heat) const noexcept {
        switch (heat) {
        case Heat::Normal:
            return base;
        case Heat::Busy:
            return accent;
        case Heat::Hot:
            return danger;
        }
        std::unreachable();
    }

    [[nodiscard]] Style bar(Heat heat) const noexcept {
        return heat == Heat::Hot ? danger : accent;
    }
};

Span span(std::string text, const Style& style) {
    return Span::styled(std::move(text), style);
}

std::uint16_t to_u16(std::size_t value) noexcept {
    return static_cast<std::uint16_t>(std::min<std::size_t>(value, UINT16_MAX));
}

std::size_t width_of(Rect area) noexcept {
    return area.width;
}

/// Paints `area` with `base`, then draws `lines` from `first_line` down.
void paragraph(
    Canvas& canvas,
    Rect area,
    const std::vector<Line>& lines,
    const Style& base,
    std::size_t first_line = 0) {
    canvas.paint(area, base);
    canvas.draw_lines(area, lines, first_line);
}

Block panel(std::string_view title, const Styles& styles) {
    return Block{
        .title = " " + core::to_upper_ascii(title) + " ",
        .border = styles.border,
        .title_style = styles.accent,
        .fill = styles.base,
    };
}

std::size_t top_height(const Model& model) {
    const std::size_t rows = std::clamp((model.cores.size() + 1) / 2, MIN_TOP_ROWS, MAX_CORE_ROWS);
    return std::max<std::size_t>(rows + BORDER_ROWS + 1, MIN_TOP_HEIGHT);
}

/// The alerts as one line for the header, or nothing when everything is calm.
std::optional<Line> alert_banner(const App& app, const Styles& styles) {
    if (app.alerts().empty()) {
        return std::nullopt;
    }
    std::string text;
    for (const Alert& alert : app.alerts()) {
        if (!text.empty()) {
            text += ALERT_SEPARATOR;
        }
        text += alert.to_string();
    }
    return Line{
        {span(std::string(ALERT_MARK), styles.danger.bold()),
         span(std::move(text), styles.danger)}};
}

void draw_header(Canvas& canvas, Rect area, const App& app, const Styles& styles) {
    const auto parts = split(
        Direction::Horizontal,
        {Constraint::length(HEADER_LOGO_WIDTH),
         Constraint::min(0),
         Constraint::length(HEADER_INFO_WIDTH)},
        area);
    const Line logo{{
        span(std::string(WORDMARK), styles.strong),
        span(std::string(WORDMARK_DOT), styles.accent.bold()),
        span("  " + std::string(PRODUCT_NAME) + " " + std::string(PRODUCT_VERSION), styles.accent),
    }};
    paragraph(canvas, parts[HEADER_PART], {logo}, styles.base);

    std::vector<Line> banner;
    if (auto alerts = alert_banner(app, styles)) {
        banner.push_back(std::move(*alerts));
    }
    paragraph(canvas, parts[TOP_PART], banner, styles.base);

    const std::string kernel = app.model.kernel_release.empty()
                                   ? std::string("linux")
                                   : "linux " + app.model.kernel_release;
    Span state = span("  ● live", styles.ok);
    if (app.replay.has_value()) {
        const std::string position =
            std::to_string(app.replay->first + 1) + "/" + std::to_string(app.replay->second);
        if (app.history_label.has_value()) {
            state = span("  ⏪ HISTORY " + *app.history_label + " " + position, styles.danger);
        } else {
            state = app.is_paused() ? span("  ⏸ replay " + position, styles.danger)
                                    : span("  ▶ replay " + position, styles.accent);
        }
    } else if (app.is_paused()) {
        state = span("  ⏸ PAUSED", styles.danger);
    }
    canvas.paint(parts[TABS_PART], styles.base);
    canvas.draw_line(
        parts[TABS_PART],
        Line{{span(kernel, styles.secondary), std::move(state)}},
        Alignment::Right);
}

std::vector<Span>
core_cell(const Model& model, std::size_t index, std::size_t bar_width, const Styles& styles) {
    if (index >= model.cores.size()) {
        return {Span::raw(std::string(bar_width + CORE_CELL_EXTRA, ' '))};
    }
    const core::Permille usage = model.cores[index];
    const auto [filled, empty] = bar_text(usage.get(), bar_width);
    const Heat heat = heat_of(usage);
    return {
        span(std::format("C{:<2} ", index), styles.secondary),
        span(filled, styles.bar(heat)),
        span(empty, styles.border),
        span(
            " " + core::pad_left(core::format_permille(usage), PERCENT_CELL_WIDTH) + "%",
            styles.heat(heat)),
    };
}

std::string percent_text(const std::optional<core::Pressure>& pressure) {
    return pressure.has_value() ? core::format_hundredths(pressure->some().avg10())
                                : std::string(NOT_AVAILABLE);
}

std::string duration_text(std::uint64_t seconds) {
    const std::uint64_t days = seconds / SECONDS_PER_DAY;
    const std::uint64_t hours = seconds % SECONDS_PER_DAY / SECONDS_PER_HOUR;
    const std::uint64_t minutes = seconds % SECONDS_PER_HOUR / SECONDS_PER_MINUTE;
    if (days > 0) {
        return std::format("{}d {:02}h {:02}m", days, hours, minutes);
    }
    return std::format("{}h {:02}m", hours, minutes);
}

void draw_cpu(Canvas& canvas, Rect area, const Model& model, const Styles& styles) {
    const Block block = panel("CPU · " + std::to_string(model.cores.size()) + " cores", styles);
    block.draw(canvas, area);
    const Rect inner = Block::inner(area);

    const std::size_t rows = std::min((model.cores.size() + 1) / 2, MAX_CORE_ROWS);
    const std::size_t usable = width_of(inner) > CORE_GAP ? width_of(inner) - CORE_GAP : 0;
    const std::size_t half = usable / 2;
    const std::size_t bar_width =
        std::clamp(half > CORE_CELL_EXTRA ? half - CORE_CELL_EXTRA : 0, MIN_BAR, MAX_BAR);
    std::vector<Line> lines;
    lines.reserve(rows + 1);

    for (std::size_t row = 0; row < rows; ++row) {
        std::vector<Span> spans = core_cell(model, row, bar_width, styles);
        spans.push_back(Span::raw(std::string(CORE_GAP, ' ')));
        std::vector<Span> second = core_cell(model, row + rows, bar_width, styles);
        spans.insert(spans.end(), second.begin(), second.end());
        lines.push_back(Line{std::move(spans)});
    }

    const std::uint64_t total = model.cpu_history.latest().value_or(0);
    const std::size_t spark_width =
        width_of(inner) > SPARK_RESERVED ? width_of(inner) - SPARK_RESERVED : 0;
    const std::vector<std::uint64_t> history(
        model.cpu_history.values().begin(), model.cpu_history.values().end());
    lines.push_back(
        Line{{
            span("TOTAL ", styles.secondary),
            span(sparkline(history, FULL_PERMILLE, spark_width), styles.accent),
            span(" " + core::format_permille(core::Permille(total)) + "%", styles.base),
        }});
    paragraph(canvas, inner, lines, styles.base);
}

Line usage_line(
    std::string_view label,
    core::Bytes used,
    core::Bytes total,
    std::size_t bar_width,
    const Styles& styles) {
    const std::uint64_t share = used.permille_of(total);
    const Heat heat = heat_of(core::Permille(share));
    const auto [filled, empty] = bar_text(share, bar_width);
    return Line{{
        span(std::string(label) + " ", styles.secondary),
        span(filled, styles.bar(heat)),
        span(empty, styles.border),
        span(" " + core::format_bytes(used) + "/" + core::format_bytes(total), styles.base),
    }};
}

void draw_memory(Canvas& canvas, Rect area, const Model& model, const Styles& styles) {
    panel("Memory · Pressure", styles).draw(canvas, area);
    const Rect inner = Block::inner(area);

    const std::size_t bar_width = std::clamp(
        width_of(inner) > MEMORY_BAR_RESERVED ? width_of(inner) - MEMORY_BAR_RESERVED : 0,
        MIN_BAR,
        MAX_BAR);
    std::vector<Line> lines;
    if (model.memory.has_value()) {
        const core::MemInfo& memory = *model.memory;
        lines.push_back(usage_line("MEM ", memory.used(), memory.total(), bar_width, styles));
        lines.push_back(
            usage_line("SWAP", memory.swap_used(), memory.swap_total(), bar_width, styles));
    } else {
        lines.push_back(Line::styled("MEM  n/a", styles.secondary));
    }

    lines.push_back(
        Line{{
            span("PSI avg10  ", styles.secondary),
            span(
                "cpu " + percent_text(model.pressure.cpu) + "  mem " +
                    percent_text(model.pressure.memory) + "  io " + percent_text(model.pressure.io),
                styles.accent),
        }});

    const std::string load = model.load.has_value()
                                 ? core::format_hundredths(model.load->one()) + " " +
                                       core::format_hundredths(model.load->five()) + " " +
                                       core::format_hundredths(model.load->fifteen())
                                 : std::string(NOT_AVAILABLE);
    const std::string uptime =
        model.uptime.has_value() ? duration_text(static_cast<std::uint64_t>(model.uptime->count()))
                                 : std::string(NOT_AVAILABLE);
    const std::string temperature = model.temperature.has_value()
                                        ? core::format_millicelsius(*model.temperature)
                                        : std::string(NOT_AVAILABLE);
    lines.push_back(
        Line{{
            span("LOAD ", styles.secondary),
            span(load, styles.base),
            span("  UP ", styles.secondary),
            span(uptime, styles.base),
            span("  TEMP ", styles.secondary),
            span(temperature, styles.base),
        }});
    paragraph(canvas, inner, lines, styles.base);
}

void draw_top(Canvas& canvas, Rect area, const Model& model, const Styles& styles) {
    const auto parts = split(
        Direction::Horizontal,
        {Constraint::percentage(CPU_PANEL_PERCENT),
         Constraint::percentage(FULL_PERCENT - CPU_PANEL_PERCENT)},
        area);
    draw_cpu(canvas, parts[HEADER_PART], model, styles);
    draw_memory(canvas, parts[TOP_PART], model, styles);
}

/// The number and the label of a tab in the tab bar; the compact form drops the padding.
std::pair<std::string, std::string> tab_texts(Tab tab, bool compact) {
    const std::string number = std::to_string(tab_index(tab) + 1);
    const std::string label(tab_label(tab));
    if (compact) {
        return {number, " " + label};
    }
    return {" " + number, " " + label + " "};
}

/// Columns the whole tab bar needs with the padding in place.
std::size_t full_tab_bar_width() {
    std::size_t width = 0;
    for (const Tab tab : ALL_TABS) {
        const auto [number, label] = tab_texts(tab, false);
        width += core::display_width(number) + core::display_width(label) + SEPARATOR_WIDTH;
    }
    return width;
}

void draw_tabs(Canvas& canvas, Rect area, const App& app, const Styles& styles) {
    const bool compact = full_tab_bar_width() > area.width;
    std::vector<Span> spans;
    spans.reserve(ALL_TABS.size() * SPANS_PER_TAB);
    app.hits.tab_row = area.y;
    std::uint16_t column = area.x;
    for (const Tab tab : ALL_TABS) {
        const auto [number, label] = tab_texts(tab, compact);
        const auto end = static_cast<std::uint16_t>(
            column + to_u16(core::display_width(number) + core::display_width(label)));
        app.hits.tabs.push_back({column, end, tab});
        column = static_cast<std::uint16_t>(end + SEPARATOR_WIDTH);

        const Style label_style = tab == app.tab ? styles.strong.underlined() : styles.secondary;
        spans.push_back(span(number, styles.accent));
        spans.push_back(span(label, label_style));
        spans.push_back(span("│", styles.border));
    }
    paragraph(canvas, area, {Line{std::move(spans)}}, styles.base);
}

struct Columns {
    bool unit;
    bool package;
};

Columns columns_for(std::size_t width, bool show_package) noexcept {
    return {width >= WIDE_WIDTH, show_package && width >= NARROW_WIDTH};
}

/// Where each sortable column title sits on the header row, in screen columns.
std::vector<Run<SortKey>> sortable_runs(const Columns& columns, std::uint16_t left) {
    std::vector<std::pair<std::size_t, std::optional<SortKey>>> layout = {
        {PID_WIDTH, SortKey::Pid},
        {SEPARATOR_WIDTH, std::nullopt},
        {USER_WIDTH, std::nullopt},
        {SEPARATOR_WIDTH, std::nullopt},
        {STATE_WIDTH, std::nullopt},
        {CPU_WIDTH, SortKey::Cpu},
        {SEPARATOR_WIDTH, std::nullopt},
        {MEMORY_WIDTH, SortKey::Memory},
        {SEPARATOR_WIDTH, std::nullopt},
        {THREADS_WIDTH, std::nullopt},
        {SEPARATOR_WIDTH, std::nullopt},
    };
    if (columns.unit) {
        layout.emplace_back(UNIT_WIDTH + SEPARATOR_WIDTH, std::nullopt);
    }
    if (columns.package) {
        layout.emplace_back(PACKAGE_WIDTH + SEPARATOR_WIDTH, std::nullopt);
    }
    layout.emplace_back(COMMAND_TITLE_WIDTH, SortKey::Command);

    std::uint16_t column = left;
    std::vector<Run<SortKey>> runs;
    runs.reserve(SORT_KEY_COUNT);
    for (const auto& [width, key] : layout) {
        const auto end = static_cast<std::uint16_t>(column + to_u16(width));
        if (key.has_value()) {
            runs.push_back({column, end, *key});
        }
        column = end;
    }
    return runs;
}

/// A column title; the sort arrow of the active column takes a padding cell, never a new one, so
/// the titles stay aligned with the rows below.
Span sort_title(const App& app, SortKey key, std::size_t width, const Styles& styles) {
    const bool sorted = app.sort == key;
    const std::string_view arrow = app.descending ? "▼" : "▲";
    const std::string text =
        sorted ? std::string(sort_label(key)) + std::string(arrow) : std::string(sort_label(key));
    // Text columns hug the left edge, numeric columns the right edge.
    const std::string cell = key == SortKey::Command ? fit(text, width) : fit_right(text, width);
    return sorted ? span(cell, styles.strong.underlined()) : span(cell, styles.accent);
}

Line process_header(const App& app, const Columns& columns, const Styles& styles) {
    const auto label = [&styles](std::string_view text, std::size_t width) {
        return span(fit(text, width), styles.accent);
    };
    std::vector<Span> spans = {
        sort_title(app, SortKey::Pid, PID_WIDTH, styles),
        Span::raw(" "),
        label("USER", USER_WIDTH),
        Span::raw(" "),
        label("S", STATE_WIDTH),
        sort_title(app, SortKey::Cpu, CPU_WIDTH, styles),
        Span::raw(" "),
        sort_title(app, SortKey::Memory, MEMORY_WIDTH, styles),
        Span::raw(" "),
        span(fit_right("THR", THREADS_WIDTH), styles.accent),
        Span::raw(" "),
    };
    if (columns.unit) {
        spans.push_back(label("UNIT", UNIT_WIDTH));
        spans.push_back(Span::raw(" "));
    }
    if (columns.package) {
        spans.push_back(label("PKG", PACKAGE_WIDTH));
        spans.push_back(Span::raw(" "));
    }
    spans.push_back(sort_title(app, SortKey::Command, COMMAND_TITLE_WIDTH, styles));
    return Line{std::move(spans)};
}

Line process_line(
    const ProcessRow& process,
    std::size_t depth,
    const Columns& columns,
    bool selected,
    const Styles& styles,
    std::size_t width) {
    const char state = core::process_state_code(process.state);
    Style state_style = styles.secondary;
    if (state == 'Z') {
        state_style = styles.danger;
    } else if (state == 'R') {
        state_style = styles.accent;
    } else if (state == 'D') {
        state_style = styles.base;
    }
    std::string indent;
    if (depth != 0) {
        for (std::size_t level = 1; level < depth; ++level) {
            indent += "  ";
        }
        indent += "└ ";
    }

    std::vector<std::pair<std::string, Style>> cells = {
        {fit_right(std::to_string(process.pid.get()), PID_WIDTH), styles.base},
        {" " + fit(process.user, USER_WIDTH) + " ", styles.base},
        {fit(std::string(1, state), STATE_WIDTH), state_style},
        {fit_right(core::format_permille(process.cpu), CPU_WIDTH),
         styles.heat(heat_of(process.cpu))},
        {" " + fit_right(core::format_bytes(process.memory), MEMORY_WIDTH), styles.base},
        {" " + fit_right(std::to_string(process.threads.get()), THREADS_WIDTH) + " ",
         styles.secondary},
    };
    if (columns.unit) {
        cells.emplace_back(fit(process.unit, UNIT_WIDTH) + " ", styles.secondary);
    }
    if (columns.package) {
        cells.emplace_back(fit(process.package, PACKAGE_WIDTH) + " ", styles.accent);
    }
    std::size_t used = 0;
    for (const auto& [text, style] : cells) {
        used += core::display_width(text);
    }
    cells.emplace_back(fit(indent + process.command, width > used ? width - used : 0), styles.base);

    Line line;
    for (auto& [text, style] : cells) {
        line.spans.push_back(span(std::move(text), selected ? styles.selected : style));
    }
    return line;
}

std::size_t
window_start(std::optional<std::size_t> selected, std::size_t total, std::size_t rows) noexcept {
    const std::size_t half = rows / 2;
    const std::size_t centered = selected.value_or(0) > half ? selected.value_or(0) - half : 0;
    return std::min(centered, total > rows ? total - rows : 0);
}

void draw_processes(Canvas& canvas, Rect area, const App& app, const Styles& styles) {
    const std::vector<VisibleRow> visible = app.visible_processes();
    const std::string title = std::to_string(visible.size()) + " processes" +
                              (app.layout == ProcessLayout::Tree ? " · tree" : "") + " · " +
                              std::to_string(app.model.vanished) + " vanished · " +
                              std::to_string(app.model.failed) + " unreadable";
    panel(title, styles).draw(canvas, area);
    const Rect inner = Block::inner(area);

    const std::size_t width = width_of(inner);
    const Columns columns = columns_for(width, app.package_column == Visibility::Shown);
    const std::size_t rows =
        inner.height > PROCESS_ROWS_FOR_HEADER ? inner.height - PROCESS_ROWS_FOR_HEADER : 0;
    const std::optional<std::size_t> selected = app.selected_row_position(visible);
    const std::size_t start = window_start(selected, visible.size(), rows);

    std::vector<Line> lines;
    lines.reserve(rows + 1);
    lines.push_back(process_header(app, columns, styles));
    const std::size_t end = std::min(visible.size(), start + rows);
    for (std::size_t position = start; position < end; ++position) {
        const VisibleRow& row = visible[position];
        if (row.index < app.model.processes.size()) {
            lines.push_back(process_line(
                app.model.processes[row.index],
                row.depth,
                columns,
                selected == position,
                styles,
                width));
        }
    }
    app.hits.header_row = inner.y;
    app.hits.sortable = sortable_runs(columns, inner.x);
    app.hits.list = ListRows{
        static_cast<std::uint16_t>(inner.y + 1),
        start,
        std::min(visible.size() > start ? visible.size() - start : 0, rows),
    };
    if (visible.empty()) {
        lines.push_back(Line::styled("no process matches the filter", styles.secondary));
    }
    paragraph(canvas, inner, lines, styles.base);
}

Line unit_line(const core::UnitRow& unit, bool selected, const Styles& styles, std::size_t width) {
    std::string icon = "○";
    Style style = styles.secondary;
    switch (unit.active()) {
    case core::ActiveState::Failed:
        icon = "✗";
        style = styles.danger;
        break;
    case core::ActiveState::Active:
        icon = "●";
        style = styles.ok;
        break;
    case core::ActiveState::Reloading:
    case core::ActiveState::Activating:
    case core::ActiveState::Deactivating:
    case core::ActiveState::Refreshing:
        icon = "◐";
        style = styles.accent;
        break;
    case core::ActiveState::Inactive:
    case core::ActiveState::Maintenance:
        break;
    }
    const std::vector<std::pair<std::string, Style>> cells = {
        {icon + " ", style},
        {fit(unit.name(), SERVICE_NAME_WIDTH) + " ", styles.base},
        {fit(core::active_state_name(unit.active()), ACTIVE_WIDTH) + " ", style},
        {fit(unit.sub(), SUB_WIDTH) + " ", style},
    };
    std::size_t used = 0;
    for (const auto& [text, cell_style] : cells) {
        used += core::display_width(text);
    }
    Line line;
    for (const auto& [text, cell_style] : cells) {
        line.spans.push_back(span(text, selected ? styles.selected : cell_style));
    }
    line.spans.push_back(span(
        fit(unit.description(), width > used ? width - used : 0),
        selected ? styles.selected : styles.secondary));
    return line;
}

void draw_services(Canvas& canvas, Rect area, const App& app, const Styles& styles) {
    const std::vector<const core::UnitRow*> units = app.visible_units();
    const auto failed = std::ranges::count_if(units, [](const core::UnitRow* unit) {
        return unit->active() == core::ActiveState::Failed;
    });
    panel(std::to_string(units.size()) + " units · " + std::to_string(failed) + " failed", styles)
        .draw(canvas, area);
    const Rect inner = Block::inner(area);

    std::vector<Line> lines;
    if (!app.model.services.has_value()) {
        lines.push_back(Line::styled("systemctl: " + app.model.services.error(), styles.danger));
    } else {
        const std::size_t rows = inner.height > 1 ? inner.height - 1U : 0U;
        std::optional<std::size_t> selected;
        for (std::size_t position = 0; position < units.size(); ++position) {
            if (app.selected_unit.has_value() && units[position]->name() == *app.selected_unit) {
                selected = position;
                break;
            }
        }
        const std::size_t start = window_start(selected, units.size(), rows);
        app.hits.list = ListRows{
            static_cast<std::uint16_t>(inner.y + 1),
            start,
            std::min(units.size() > start ? units.size() - start : 0, rows),
        };
        lines.push_back(
            Line::styled(
                "  " + fit("UNIT", SERVICE_NAME_WIDTH) + " " + fit("ACTIVE", ACTIVE_WIDTH) + " " +
                    fit("SUB", SUB_WIDTH) + " DESCRIPTION",
                styles.accent));
        const std::size_t end = std::min(units.size(), start + rows);
        for (std::size_t position = start; position < end; ++position) {
            lines.push_back(
                unit_line(*units[position], selected == position, styles, width_of(inner)));
        }
    }
    paragraph(canvas, inner, lines, styles.base);
}

Line section(std::string_view title, const Styles& styles) {
    return Line::styled(core::to_upper_ascii(title), styles.accent);
}

Line error_line(std::string_view label, std::string_view reason, const Styles& styles) {
    return Line::styled("  " + std::string(label) + ": " + std::string(reason), styles.danger);
}

std::vector<Line> upgrade_rows(const std::vector<core::Upgrade>& upgrades, const Styles& styles) {
    if (upgrades.empty()) {
        return {Line::styled("  none", styles.ok)};
    }
    std::vector<Line> rows;
    rows.reserve(upgrades.size());
    for (const core::Upgrade& upgrade : upgrades) {
        rows.push_back(
            Line::styled(
                "  " + core::pad_right(safe(upgrade.name()), REPORT_NAME_WIDTH) + " " +
                    safe(upgrade.from()) + " → " + safe(upgrade.to()),
                styles.base));
    }
    return rows;
}

std::vector<Line> upgrade_lines(const PacmanView& view, const Styles& styles) {
    const std::string_view title =
        view.repo_source == RepoSource::Checkupdates
            ? "Pending upgrades (checkupdates: fresh list)"
            : "Pending upgrades (local database: may be stale, run checkupdates or pacman -Sy)";
    std::vector<Line> lines = {section(title, styles)};
    const auto append = [&lines](std::vector<Line> more) {
        lines.insert(
            lines.end(),
            std::make_move_iterator(more.begin()),
            std::make_move_iterator(more.end()));
    };
    if (view.upgrades.has_value()) {
        append(upgrade_rows(*view.upgrades, styles));
    } else {
        lines.push_back(error_line("pacman -Qu", view.upgrades.error(), styles));
    }
    for (const AurView& aur : view.aur) {
        lines.push_back(section("Pending AUR upgrades (" + safe(aur.helper) + ")", styles));
        if (aur.upgrades.has_value()) {
            append(upgrade_rows(*aur.upgrades, styles));
        } else {
            lines.push_back(error_line(aur.helper, aur.upgrades.error(), styles));
        }
    }
    return lines;
}

std::vector<Line> kernel_lines(const PacmanView& view, const Styles& styles) {
    std::vector<Line> lines = {section("Kernel", styles)};
    if (!view.kernel.has_value()) {
        lines.push_back(error_line("kernel", view.kernel.error(), styles));
        return lines;
    }
    lines.push_back(Line::styled("  running " + safe(view.kernel->running), styles.base));
    lines.push_back(
        view.kernel->reboot_recommended
            ? Line::styled("  reboot recommended: modules of this kernel are gone", styles.danger)
            : Line::styled("  up to date", styles.ok));
    return lines;
}

std::string joined(const std::vector<std::string>& names) {
    std::string text;
    for (const std::string& name : names) {
        if (!text.empty()) {
            text += ", ";
        }
        text += name;
    }
    return text;
}

std::vector<Line> cleanup_lines(const PacmanView& view, const Styles& styles) {
    std::vector<Line> lines = {section("Cleanup", styles)};
    if (!view.orphans.has_value()) {
        lines.push_back(error_line("pacman -Qdtq", view.orphans.error(), styles));
    } else if (view.orphans->empty()) {
        lines.push_back(Line::styled("  no orphans", styles.ok));
    } else {
        lines.push_back(
            Line::styled(
                "  " + std::to_string(view.orphans->size()) +
                    " orphans: " + safe(joined(*view.orphans)),
                styles.base));
    }
    if (!view.pending_config.has_value()) {
        lines.push_back(error_line("/etc", view.pending_config.error(), styles));
    } else if (view.pending_config->empty()) {
        lines.push_back(Line::styled("  no .pacnew / .pacsave", styles.ok));
    } else {
        for (const std::string& file : *view.pending_config) {
            lines.push_back(Line::styled("  " + safe(file), styles.danger));
        }
    }
    if (view.cache.has_value()) {
        lines.push_back(
            Line::styled("  package cache " + core::format_bytes(*view.cache), styles.base));
    } else {
        lines.push_back(error_line("cache", view.cache.error(), styles));
    }
    return lines;
}

std::vector<Line> stale_lines(const PacmanView& view, const Styles& styles) {
    std::vector<Line> lines = {section("Processes using replaced libraries", styles)};
    if (view.stale.empty()) {
        lines.push_back(Line::styled("  none found", styles.ok));
    }
    for (const StaleView& stale : view.stale) {
        lines.push_back(
            Line::styled(
                "  " + core::pad_left(std::to_string(stale.pid.get()), STALE_PID_WIDTH) + " " +
                    core::pad_right(safe(stale.comm), STALE_COMM_WIDTH) + " " + safe(stale.library),
                styles.base));
    }
    if (view.stale_unreadable > 0) {
        lines.push_back(
            Line::styled(
                "  " + std::to_string(view.stale_unreadable) +
                    " processes could not be inspected (permissions)",
                styles.secondary));
    }
    return lines;
}

std::vector<Line> pacman_lines(const PacmanView& view, const Styles& styles) {
    std::vector<Line> lines = upgrade_lines(view, styles);
    for (auto part :
         {kernel_lines(view, styles), cleanup_lines(view, styles), stale_lines(view, styles)}) {
        lines.insert(
            lines.end(),
            std::make_move_iterator(part.begin()),
            std::make_move_iterator(part.end()));
    }
    return lines;
}

void draw_scrolling(
    Canvas& canvas,
    Rect area,
    const std::vector<Line>& lines,
    const App& app,
    const Styles& styles) {
    const std::size_t height = area.height;
    const std::size_t max_scroll = lines.size() > height ? lines.size() - height : 0;
    app.max_scroll = max_scroll;
    paragraph(canvas, area, lines, styles.base, std::min(app.scroll, max_scroll));
}

void draw_pacman(Canvas& canvas, Rect area, const App& app, const Styles& styles) {
    panel(app.is_pacman_loading() ? "Pacman · loading…" : "Pacman", styles).draw(canvas, area);
    const Rect inner = Block::inner(area);

    std::vector<Line> lines;
    switch (app.pacman.kind) {
    case Progress<PacmanView>::Kind::Loaded:
        lines = pacman_lines(app.pacman.value, styles);
        break;
    case Progress<PacmanView>::Kind::Loading:
        lines = {Line::styled("reading pacman…", styles.secondary)};
        break;
    case Progress<PacmanView>::Kind::NotRequested:
        lines = {Line::styled("press R to build the report", styles.secondary)};
        break;
    }
    draw_scrolling(canvas, inner, lines, app, styles);
}

Style report_style(ReportTone tone, const Styles& styles) noexcept {
    switch (tone) {
    case ReportTone::Heading:
        return styles.accent;
    case ReportTone::Normal:
        return styles.base;
    case ReportTone::Dim:
        return styles.secondary;
    case ReportTone::Good:
        return styles.ok;
    case ReportTone::Bad:
        return styles.danger;
    }
    std::unreachable();
}

std::vector<Line> report_lines(const Report& report, const Styles& styles) {
    std::vector<Line> lines;
    lines.reserve(report.lines.size());
    for (const ReportLine& line : report.lines) {
        const std::string text =
            line.tone == ReportTone::Heading ? core::to_upper_ascii(line.text) : line.text;
        lines.push_back(Line::styled(safe(text), report_style(line.tone, styles)));
    }
    return lines;
}

void draw_report(Canvas& canvas, Rect area, const App& app, const Styles& styles) {
    const auto found = app.reports.find(app.tab);
    const bool known = found != app.reports.end();
    const bool loading = known && found->second.is_loading();
    const std::string label(tab_label(app.tab));
    panel(loading ? label + " · loading…" : label, styles).draw(canvas, area);
    const Rect inner = Block::inner(area);

    std::vector<Line> lines;
    if (known && found->second.is_loaded()) {
        lines = report_lines(found->second.value, styles);
    } else if (loading) {
        lines = {Line::styled("reading…", styles.secondary)};
    } else {
        lines = {Line::styled("press R to build the report", styles.secondary)};
    }
    draw_scrolling(canvas, inner, lines, app, styles);
}

std::vector<std::pair<std::string, Style>>
container_cells(const ContainerView& container, const Styles& styles) {
    const std::string icon = container.running ? "●" : "○";
    const Style style = container.running ? styles.ok : styles.secondary;
    return {
        {icon + " ", style},
        {fit(container.name, CONTAINER_NAME_WIDTH) + " ", styles.base},
        {fit(container.id, CONTAINER_ID_WIDTH) + " ", styles.secondary},
        {fit(container.runtime, RUNTIME_WIDTH) + " ", styles.accent},
        {fit(container.status, CONTAINER_STATUS_WIDTH) + " ", style},
    };
}

Line container_line(
    const ContainerView& container, bool selected, const Styles& styles, std::size_t width) {
    const auto cells = container_cells(container, styles);
    std::size_t used = 0;
    for (const auto& [text, style] : cells) {
        used += core::display_width(text);
    }
    const std::string detail = container.image + " · " + container.usage;
    Line line;
    for (const auto& [text, style] : cells) {
        line.spans.push_back(span(text, selected ? styles.selected : style));
    }
    line.spans.push_back(span(
        fit(detail, width > used ? width - used : 0),
        selected ? styles.selected : styles.secondary));
    return line;
}

std::vector<Line> container_notes(const ContainersView& view, const Styles& styles) {
    std::vector<Line> notes;
    notes.reserve(view.problems.size() + view.unlisted.size() + 2);
    for (const std::string& problem : view.problems) {
        notes.push_back(Line::styled("  " + safe(problem), styles.danger));
    }
    if (!view.has_runtime && view.problems.empty()) {
        notes.push_back(
            Line::styled(
                "no container runtime found (looked for podman and docker)", styles.secondary));
    }
    if (!view.unlisted.empty()) {
        notes.push_back(section("Container scopes seen in the process list", styles));
        for (const std::string& text : view.unlisted) {
            notes.push_back(Line::styled("  " + safe(text), styles.secondary));
        }
    }
    return notes;
}

Line container_header(const Styles& styles) {
    return Line::styled(
        "  " + fit("NAME", CONTAINER_NAME_WIDTH) + " " + fit("ID", CONTAINER_ID_WIDTH) + " " +
            fit("RUNTIME", RUNTIME_WIDTH) + " " + fit("STATUS", CONTAINER_STATUS_WIDTH) +
            " IMAGE · USAGE",
        styles.accent);
}

/// Header, the window of rows around the selection, and the notes under them. Also records where
/// the rows were drawn, so clicks can be resolved.
std::vector<Line>
container_lines(const App& app, const ContainersView& view, Rect inner, const Styles& styles) {
    std::vector<Line> notes = container_notes(view, styles);
    const std::size_t reserved = 1 + notes.size();
    const std::size_t rows = std::max(
        inner.height > reserved ? inner.height - reserved : 0, CONTAINER_NOTE_MINIMUM_ROWS);
    const std::vector<ContainerView>& containers = view.containers;
    std::optional<std::size_t> selected;
    for (std::size_t position = 0; position < containers.size(); ++position) {
        if (app.selected_container.has_value() &&
            std::pair(containers[position].runtime, containers[position].id) ==
                *app.selected_container) {
            selected = position;
            break;
        }
    }
    const std::size_t start = window_start(selected, containers.size(), rows);
    app.hits.list = ListRows{
        static_cast<std::uint16_t>(inner.y + 1),
        start,
        std::min(containers.size() > start ? containers.size() - start : 0, rows),
    };

    std::vector<Line> lines = {container_header(styles)};
    if (containers.empty() && view.has_runtime) {
        lines.push_back(Line::styled("no containers", styles.secondary));
    }
    const std::size_t end = std::min(containers.size(), start + rows);
    for (std::size_t position = start; position < end; ++position) {
        lines.push_back(
            container_line(containers[position], selected == position, styles, width_of(inner)));
    }
    lines.insert(
        lines.end(), std::make_move_iterator(notes.begin()), std::make_move_iterator(notes.end()));
    return lines;
}

void draw_containers(Canvas& canvas, Rect area, const App& app, const Styles& styles) {
    panel(app.is_containers_loading() ? "Containers · loading…" : "Containers", styles)
        .draw(canvas, area);
    const Rect inner = Block::inner(area);

    std::vector<Line> lines;
    switch (app.containers.kind) {
    case Progress<ContainersView>::Kind::Loaded:
        lines = container_lines(app, app.containers.value, inner, styles);
        break;
    case Progress<ContainersView>::Kind::Loading:
        lines = {Line::styled("reading…", styles.secondary)};
        break;
    case Progress<ContainersView>::Kind::NotRequested:
        lines = {Line::styled("press R to list the containers", styles.secondary)};
        break;
    }
    paragraph(canvas, inner, lines, styles.base);
}

std::string rate_text(const std::optional<core::BytesPerSecond>& rate) {
    return rate.has_value() ? core::format_rate(*rate) : std::string(NOT_AVAILABLE);
}

std::vector<std::uint64_t> history_of(const core::History<std::uint64_t>& history) {
    return {history.values().begin(), history.values().end()};
}

std::vector<Line> network_lines(const Model& model, std::size_t width, const Styles& styles) {
    std::vector<Line> lines = {section("Network", styles)};
    const std::size_t spark_width = std::clamp(
        width > NET_SPARK_RESERVED ? width - NET_SPARK_RESERVED : 0,
        MIN_NET_SPARK,
        NET_SPARK_WIDTH);
    for (const NetRow& net : model.network) {
        const std::array<
            std::tuple<
                std::string_view,
                std::optional<core::BytesPerSecond>,
                const core::History<std::uint64_t>*>,
            2>
            directions = {{
                {"RX", net.received, &net.received_history},
                {"TX", net.sent, &net.sent_history},
            }};
        for (const auto& [label, rate, history] : directions) {
            const std::vector<std::uint64_t> values = history_of(*history);
            lines.push_back(
                Line{{
                    span(
                        "  " + fit(net.name, INTERFACE_WIDTH) + " " + std::string(label) + " ",
                        styles.secondary),
                    span(sparkline(values, scale_of(values), spark_width), styles.accent),
                    span(" " + fit_right(rate_text(rate), RATE_WIDTH), styles.base),
                }});
        }
    }
    if (model.network.empty()) {
        lines.push_back(Line::styled("  no interface", styles.secondary));
    }
    return lines;
}

std::vector<Line> disk_lines(const Model& model, const Styles& styles) {
    std::vector<Line> lines = {section("Disk I/O", styles)};
    for (const DiskRow& disk : model.disks) {
        lines.push_back(
            Line{{
                span("  " + fit(disk.name, INTERFACE_WIDTH) + " ", styles.secondary),
                span(
                    "read " + fit_right(rate_text(disk.read), RATE_WIDTH) + "  write " +
                        fit_right(rate_text(disk.written), RATE_WIDTH),
                    styles.base),
            }});
    }
    return lines;
}

std::vector<Line> mount_lines(const Model& model, std::size_t width, const Styles& styles) {
    std::vector<Line> lines = {section("Filesystems", styles)};
    const std::size_t bar_width = std::clamp(
        width > MOUNT_BAR_RESERVED ? width - MOUNT_BAR_RESERVED : 0, MIN_MOUNT_BAR, MAX_BAR);
    for (const MountRow& mount : model.mounts) {
        const std::uint64_t share = mount.used.permille_of(mount.total);
        const Heat heat = heat_of(core::Permille(share));
        const auto [filled, empty] = bar_text(share, bar_width);
        lines.push_back(
            Line{{
                span("  " + fit(mount.mount_point, MOUNT_WIDTH) + " ", styles.base),
                span(fit(mount.fs_type, FS_TYPE_WIDTH) + " ", styles.secondary),
                span(filled, styles.bar(heat)),
                span(empty, styles.border),
                span(
                    " " + core::format_permille(core::Permille(share)) + "% " +
                        core::format_bytes(mount.used) + "/" + core::format_bytes(mount.total),
                    styles.base),
            }});
    }
    return lines;
}

void draw_io(Canvas& canvas, Rect area, const App& app, const Styles& styles) {
    panel("Network · Disk", styles).draw(canvas, area);
    const Rect inner = Block::inner(area);
    std::vector<Line> lines = network_lines(app.model, width_of(inner), styles);
    for (auto part :
         {disk_lines(app.model, styles), mount_lines(app.model, width_of(inner), styles)}) {
        lines.insert(
            lines.end(),
            std::make_move_iterator(part.begin()),
            std::make_move_iterator(part.end()));
    }
    draw_scrolling(canvas, inner, lines, app, styles);
}

std::string cgroup_cell(const std::optional<core::Bytes>& amount) {
    return amount.has_value() ? core::format_bytes(*amount) : std::string(NOT_AVAILABLE);
}

Line cgroup_line(const CgroupRow& row, CgroupView view, const Styles& styles) {
    const std::string indent =
        view == CgroupView::Slices ? std::string(row.depth * CGROUP_INDENT, ' ') : std::string{};
    const std::string cpu =
        row.cpu.has_value() ? core::format_permille(*row.cpu) + "%" : std::string(NOT_AVAILABLE);
    const std::string processes =
        row.processes.has_value() ? std::to_string(*row.processes) : std::string(NOT_AVAILABLE);
    const Style& name_style = row.kind == core::CgroupKind::Slice ? styles.accent : styles.base;
    return Line{{
        span("  " + fit(indent + safe(row.name), CGROUP_NAME_WIDTH), name_style),
        span(
            " " + core::pad_left(cpu, CPU_WIDTH + 1) + " " +
                core::pad_left(cgroup_cell(row.memory), MEMORY_WIDTH + 1) + " " +
                core::pad_left(rate_text(row.read), RATE_WIDTH) + " " +
                core::pad_left(rate_text(row.written), RATE_WIDTH) + " " +
                core::pad_left(processes, CGROUP_PROCESSES_WIDTH),
            styles.base),
    }};
}

void draw_cgroups(Canvas& canvas, Rect area, const App& app, const Styles& styles) {
    const std::vector<const CgroupRow*> rows =
        visible_cgroups(app.model, app.cgroup_view, app.cgroup_sort);
    const std::string order = app.cgroup_view == CgroupView::Units
                                  ? " · by " + std::string(cgroup_sort_name(app.cgroup_sort))
                                  : std::string{" · tree"};
    panel(
        "Cgroups · " + std::string(cgroup_view_name(app.cgroup_view)) + order +
            " · v switches view",
        styles)
        .draw(canvas, area);
    const Rect inner = Block::inner(area);

    std::vector<Line> lines;
    if (app.model.cgroups.empty()) {
        lines.push_back(Line::styled(std::string(NO_CGROUPS), styles.secondary));
    } else {
        lines.push_back(
            Line::styled(
                "  " +
                    fit(app.cgroup_view == CgroupView::Units ? "UNIT" : "SLICE",
                        CGROUP_NAME_WIDTH) +
                    " " + core::pad_left("CPU", CPU_WIDTH + 1) + " " +
                    core::pad_left("MEMORY", MEMORY_WIDTH + 1) + " " +
                    core::pad_left("READ/s", RATE_WIDTH) + " " +
                    core::pad_left("WRITE/s", RATE_WIDTH) + " " +
                    core::pad_left("PROCS", CGROUP_PROCESSES_WIDTH),
                styles.accent));
        for (const CgroupRow* row : rows) {
            lines.push_back(cgroup_line(*row, app.cgroup_view, styles));
        }
    }
    draw_scrolling(canvas, inner, lines, app, styles);
}

std::string short_duration(std::chrono::seconds length) {
    const auto total =
        static_cast<std::uint64_t>(std::max<std::chrono::seconds::rep>(length.count(), 0));
    if (total < SECONDS_PER_MINUTE) {
        return std::format("{}s", total);
    }
    return std::format("{}m {:02}s", total / SECONDS_PER_MINUTE, total % SECONDS_PER_MINUTE);
}

Line recording_row(
    std::string_view label, std::string value, const Style& style, const Styles& styles) {
    return Line{{
        span(core::pad_right(label, RECORDING_LABEL_WIDTH), styles.secondary),
        span(std::move(value), style),
    }};
}

void draw_recording(Canvas& canvas, Rect area, const App& app, const Styles& styles) {
    panel(app.history_label.has_value() ? "Recording · history" : "Recording", styles)
        .draw(canvas, area);
    const Rect inner = Block::inner(area);
    const RecordingView& view = app.recording;
    const RecorderSettings& settings = view.settings;

    std::vector<Line> lines;
    lines.push_back(recording_row(
        "Recorder",
        settings.enabled ? "● recording" : "○ off",
        settings.enabled ? styles.ok : styles.secondary,
        styles));
    lines.push_back(recording_row(
        "Mode",
        settings.mode == RecorderMode::Rolling
            ? "rolling: the last " + short_duration(std::chrono::seconds(settings.window_seconds))
            : "permanent: every sample is also written to a file",
        styles.base,
        styles));
    lines.push_back(recording_row(
        "Held",
        std::format(
            "{} samples · {} back · about {}",
            view.samples,
            short_duration(view.span),
            core::format_bytes(core::Bytes(view.bytes))),
        styles.base,
        styles));
    if (view.file.has_value()) {
        lines.push_back(recording_row(
            "Writing to",
            std::format(
                "{} ({} of {} MB)",
                safe(*view.file),
                core::format_bytes(core::Bytes(view.file_bytes)),
                settings.max_megabytes),
            styles.base,
            styles));
    }
    if (view.last_export.has_value()) {
        lines.push_back(recording_row("Last export", safe(*view.last_export), styles.base, styles));
    }
    lines.push_back(Line::plain(""));
    lines.push_back(
        Line::styled(
            "g on/off · m mode · +/- window · e export · Enter back in time", styles.secondary));
    if (app.history_label.has_value()) {
        lines.push_back(Line::styled("←/→ step · Esc back to the live screen", styles.accent));
    }
    paragraph(canvas, inner, lines, styles.base);
}

using Hint = std::pair<std::string_view, std::string_view>;

std::vector<Hint> hints_for(Tab tab) {
    switch (tab) {
    case Tab::Processes:
        return {
            {"↑↓", "move"},
            {"⏎", "details"},
            {"s", "sort"},
            {"r", "reverse"},
            {"/", "filter"},
            {"t", "tree"},
            {"K", "signal"},
            {"n", "nice"},
            {"c", "cpus"},
            {"e", "export"},
            {"p", "pkg"},
            {"␣", "pause"},
            {",", "alerts"},
            {"q", "quit"}};
    case Tab::Services:
        return {
            {"↑↓", "move"},
            {"/", "filter"},
            {"l", "logs"},
            {"a", "action"},
            {"e", "export"},
            {"␣", "pause"},
            {",", "alerts"},
            {"q", "quit"}};
    case Tab::Io:
        return {{"↑↓", "scroll"}, {"e", "export"}, {"␣", "pause"}, {",", "alerts"}, {"q", "quit"}};
    case Tab::Containers:
        return {
            {"↑↓", "move"},
            {"a", "action"},
            {"l", "logs"},
            {"R", "refresh"},
            {"e", "export"},
            {",", "alerts"},
            {"q", "quit"}};
    case Tab::Cgroups:
        return {
            {"↑↓", "scroll"},
            {"v", "units/slices"},
            {"s", "sort"},
            {"e", "export"},
            {"␣", "pause"},
            {",", "alerts"},
            {"q", "quit"}};
    case Tab::Recording:
        return {
            {"g", "record"},
            {"m", "mode"},
            {"+-", "window"},
            {"e", "export"},
            {"⏎", "back in time"},
            {",", "alerts"},
            {"q", "quit"}};
    case Tab::Pacman:
        return {
            {"↑↓", "scroll"},
            {"D", "doctor"},
            {"u", "update"},
            {"s", "snapshot"},
            {"d", "diff"},
            {"p", "merge"},
            {"x", "restart"},
            {"R", "refresh"},
            {"e", "export"},
            {",", "alerts"},
            {"q", "quit"}};
    case Tab::Connections:
    case Tab::Boot:
    case Tab::Logs:
    case Tab::Gpu:
        return {
            {"↑↓", "scroll"}, {"R", "refresh"}, {"e", "export"}, {",", "alerts"}, {"q", "quit"}};
    }
    std::unreachable();
}

/// The width a hint takes on the status bar: ` key ` plus its text.
std::size_t hint_width(std::string_view key, std::string_view text) {
    return core::display_width(key) + core::display_width(text) + HINT_PADDING;
}

/// The hints that fit in `width`, most important first; the last one (quit) is always kept.
std::vector<Hint> fitting_hints(const std::vector<Hint>& hints, std::size_t width) {
    if (hints.empty()) {
        return {};
    }
    const Hint& last = hints.back();
    std::size_t room = width > hint_width(last.first, last.second)
                           ? width - hint_width(last.first, last.second)
                           : 0;
    std::vector<Hint> kept;
    kept.reserve(hints.size());
    for (std::size_t index = 0; index + 1 < hints.size(); ++index) {
        const std::size_t needed = hint_width(hints[index].first, hints[index].second);
        if (needed > room) {
            break;
        }
        room -= needed;
        kept.push_back(hints[index]);
    }
    kept.push_back(last);
    return kept;
}

Line status_line(const App& app, std::size_t width, const Styles& styles) {
    if (app.input == InputMode::Filtering) {
        return Line{{
            span("/ " + safe(app.filter), styles.accent),
            span("█", styles.accent),
            span("   Enter apply · Esc clear", styles.secondary),
        }};
    }
    if (app.message.has_value()) {
        return Line::styled(
            safe(app.message->text),
            app.message->kind == MessageKind::Error ? styles.danger : styles.base);
    }

    Line line;
    for (const auto& [key, text] : fitting_hints(hints_for(app.tab), width)) {
        line.spans.push_back(span(" " + std::string(key) + " ", styles.strong));
        line.spans.push_back(span(std::string(text), styles.secondary));
    }
    if (!app.filter.empty()) {
        line.spans.push_back(span("  filter: " + safe(app.filter), styles.accent));
    }
    return line;
}

void draw_status(Canvas& canvas, Rect area, const App& app, const Styles& styles) {
    paragraph(canvas, area, {status_line(app, width_of(area), styles)}, styles.base);
}

Rect centered(Rect area, std::uint16_t width, std::uint16_t height) noexcept {
    const std::uint16_t fitted_width = std::min(width, area.width);
    const std::uint16_t fitted_height = std::min(height, area.height);
    return {
        static_cast<std::uint16_t>(area.x + ((area.width - fitted_width) / HALF)),
        static_cast<std::uint16_t>(area.y + ((area.height - fitted_height) / HALF)),
        fitted_width,
        fitted_height,
    };
}

Style tone_style(Tone tone, const Styles& styles) noexcept {
    switch (tone) {
    case Tone::Plain:
        return styles.base;
    case Tone::Secondary:
        return styles.secondary;
    case Tone::Selected:
        return styles.selected;
    case Tone::Danger:
        return styles.danger;
    case Tone::DangerSelected:
        return styles.danger.reversed();
    }
    std::unreachable();
}

void draw_dialog(Canvas& canvas, const Dialog& dialog, const Styles& styles) {
    const std::uint16_t body_width = DIALOG_WIDTH - BORDER_ROWS;
    const DialogView view = dialog.view(body_width);
    const auto height = static_cast<std::uint16_t>(to_u16(view.lines.size()) + BORDER_ROWS);
    const Rect area = centered(canvas.area(), DIALOG_WIDTH, height);
    canvas.clear(area);
    const Block block{
        .title = " " + std::string(view.title) + " ",
        .border = styles.strong,
        .title_style = styles.accent,
        .fill = styles.base,
    };
    block.draw(canvas, area);
    const Rect inner = Block::inner(area);

    std::vector<Line> lines;
    for (const DialogLine& line : view.lines) {
        Line drawn;
        for (const auto& [text, tone] : line.runs) {
            drawn.spans.push_back(span(text, tone_style(tone, styles)));
        }
        lines.push_back(std::move(drawn));
    }
    paragraph(canvas, inner, lines, styles.base);
}

void draw_logs(Canvas& canvas, const LogView& logs, const Styles& styles) {
    const Rect screen = canvas.area();
    const Rect area = centered(
        screen,
        screen.width > JOURNAL_MARGIN_X
            ? static_cast<std::uint16_t>(screen.width - JOURNAL_MARGIN_X)
            : 0,
        screen.height > JOURNAL_MARGIN_Y
            ? static_cast<std::uint16_t>(screen.height - JOURNAL_MARGIN_Y)
            : 0);
    canvas.clear(area);
    const Block block{
        .title = " " + logs.title + " · Esc to close ",
        .border = styles.strong,
        .title_style = styles.accent,
        .fill = styles.base,
    };
    block.draw(canvas, area);
    const Rect inner = Block::inner(area);

    const std::size_t height = inner.height;
    const std::size_t last_top = logs.lines.size() > height ? logs.lines.size() - height : 0;
    const std::size_t top = last_top - std::min(logs.scroll, last_top);
    const Style style = logs.failed ? styles.danger : styles.base;
    std::vector<Line> lines;
    const std::size_t end = std::min(logs.lines.size(), top + height);
    for (std::size_t index = top; index < end; ++index) {
        lines.push_back(Line::styled(logs.lines[index], style));
    }
    paragraph(canvas, inner, lines, styles.base);
}

} // namespace

void draw(Canvas& canvas, const App& app) {
    const Styles styles = Styles::of(Theme::of(app.config.theme));
    canvas.paint(canvas.area(), styles.base);
    app.hits = HitMap{};

    const auto parts = split(
        Direction::Vertical,
        {Constraint::length(1),
         Constraint::length(to_u16(top_height(app.model))),
         Constraint::length(1),
         Constraint::min(MIN_BODY_HEIGHT),
         Constraint::length(1)},
        canvas.area());
    draw_header(canvas, parts[HEADER_PART], app, styles);
    draw_top(canvas, parts[TOP_PART], app.model, styles);
    draw_tabs(canvas, parts[TABS_PART], app, styles);
    switch (app.tab) {
    case Tab::Processes:
        draw_processes(canvas, parts[BODY_PART], app, styles);
        break;
    case Tab::Services:
        draw_services(canvas, parts[BODY_PART], app, styles);
        break;
    case Tab::Pacman:
        draw_pacman(canvas, parts[BODY_PART], app, styles);
        break;
    case Tab::Io:
        draw_io(canvas, parts[BODY_PART], app, styles);
        break;
    case Tab::Containers:
        draw_containers(canvas, parts[BODY_PART], app, styles);
        break;
    case Tab::Recording:
        draw_recording(canvas, parts[BODY_PART], app, styles);
        break;
    case Tab::Cgroups:
        draw_cgroups(canvas, parts[BODY_PART], app, styles);
        break;
    case Tab::Connections:
    case Tab::Boot:
    case Tab::Logs:
    case Tab::Gpu:
        draw_report(canvas, parts[BODY_PART], app, styles);
        break;
    }
    draw_status(canvas, parts[STATUS_PART], app, styles);

    if (app.dialog.has_value()) {
        draw_dialog(canvas, *app.dialog, styles);
    }
    if (app.logs.has_value()) {
        draw_logs(canvas, *app.logs, styles);
    }
}

} // namespace borba::tui
