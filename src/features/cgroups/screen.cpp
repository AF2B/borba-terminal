#include "features/cgroups/screen.hpp"

#include "borba/core/bytes.hpp"
#include "borba/core/cpu.hpp"
#include "borba/core/text.hpp"

#include "features/cgroups/view.hpp"

namespace borba::tui {

namespace {

constexpr std::size_t CGROUP_NAME_WIDTH = 46;
constexpr std::size_t CGROUP_PROCESSES_WIDTH = 6;
constexpr std::size_t CGROUP_INDENT = 2;
constexpr std::string_view NO_CGROUPS =
    "no cgroup data: this needs cgroup v2 mounted at /sys/fs/cgroup";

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

} // namespace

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

} // namespace borba::tui
