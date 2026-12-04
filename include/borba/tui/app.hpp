/// @file
/// Screen state and key handling: no terminal, no drawing, fully testable.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "borba/core/services.hpp"
#include "borba/tui/alerts.hpp"
#include "borba/tui/dialog.hpp"
#include "borba/tui/input.hpp"
#include "borba/tui/model.hpp"
#include "borba/tui/mouse.hpp"
#include "borba/tui/theme.hpp"

#include "features/cgroups/view.hpp"

namespace borba::tui {

/// Samples kept for sparklines unless the configuration says otherwise.
inline constexpr std::size_t DEFAULT_HISTORY_LEN = 60;

/// How the screen starts out.
struct UiConfig {
    ThemeKind theme = ThemeKind::Borba;            ///< palette to draw with
    bool tree = false;                             ///< start with processes shown as a tree
    bool show_package = true;                      ///< show the owning package column
    std::size_t history_len = DEFAULT_HISTORY_LEN; ///< number of samples kept for sparklines
    AlertSettings alerts;                          ///< levels, duration and action of the alerts

    [[nodiscard]] bool operator==(const UiConfig&) const noexcept = default;
};

/// Importance of a status message.
enum class MessageKind : std::uint8_t {
    Info,  ///< informational
    Error, ///< something failed
};

/// Whether new samples are shown or the display is frozen.
enum class Playback : std::uint8_t {
    Live,
    Paused,
};

/// Whether keys edit the filter or drive the screen.
enum class InputMode : std::uint8_t {
    Normal,
    Filtering,
};

/// How the process table is arranged.
enum class ProcessLayout : std::uint8_t {
    Flat,
    Tree,
};

/// Whether an optional column is drawn.
enum class Visibility : std::uint8_t {
    Shown,
    Hidden,
};

/// Progress of something that is loaded on demand.
///
/// @tparam Value what is loaded
template <typename Value> struct Progress {
    /// Where the loading stands.
    enum class Kind : std::uint8_t {
        NotRequested, ///< nobody asked yet
        Loading,      ///< being built
        Loaded,       ///< `value` is ready
    };

    Kind kind = Kind::NotRequested;
    Value value{};

    /// Whether the value has arrived.
    [[nodiscard]] bool is_loaded() const noexcept {
        return kind == Kind::Loaded;
    }
    /// Whether the value was requested and has not arrived yet.
    [[nodiscard]] bool is_loading() const noexcept {
        return kind == Kind::Loading;
    }

    [[nodiscard]] bool operator==(const Progress&) const noexcept = default;
};

/// A message in the status bar.
struct Message {
    std::string text;
    MessageKind kind;
    std::uint8_t ttl; ///< ticks left before it fades

    [[nodiscard]] bool operator==(const Message&) const noexcept = default;
};

/// The overlay with journal or detail text.
struct LogView {
    std::string title;
    std::vector<std::string> lines;
    bool failed;
    std::size_t scroll; ///< lines scrolled up from the newest one; 0 shows the end

    [[nodiscard]] bool operator==(const LogView&) const noexcept = default;
};

/// A process row that survived filtering, in display order.
struct VisibleRow {
    std::size_t index; ///< position in the model's process list
    std::size_t depth; ///< tree depth, 0 in the flat layout

    [[nodiscard]] constexpr bool operator==(const VisibleRow&) const noexcept = default;
};

/// All state of the screen.
class App {
public:
    /// A screen showing an empty model, sorted by CPU.
    ///
    /// @param config initial options
    explicit App(const UiConfig& config);

    /// Replaces the shown data, unless the display is paused.
    ///
    /// @param model the newest sample
    void apply_model(Model next);

    /// Shows `model` even while paused: stepping through a recording is deliberate.
    ///
    /// @param model the sample to show
    void show_model(Model next);

    /// Marks the screen as replaying a recording and says where in it the shown sample sits.
    ///
    /// @param index zero-based position of the shown sample
    /// @param total number of samples in the recording
    void set_replay(std::size_t index, std::size_t total);

    /// The conditions currently above their thresholds.
    [[nodiscard]] const std::vector<Alert>& alerts() const noexcept {
        return alerts_;
    }

    /// Stores a freshly built Pacman report.
    ///
    /// @param view the report
    void set_pacman(PacmanView view);

    /// Opens the journal overlay for `unit`.
    ///
    /// @param unit unit the text belongs to
    /// @param result journal text, or why it could not be read
    void set_logs(std::string_view unit, const Shown<std::string>& result);

    /// Opens the text overlay with a title and a body, or the reason there is none.
    ///
    /// @param title what the text is about
    /// @param result the text, or why it could not be produced
    void set_overlay(std::string title, const Shown<std::string>& result);

    /// Stores a freshly built report of an on-demand tab; a failure becomes one red line.
    ///
    /// @param tab the tab the report belongs to
    /// @param result the report, or why it could not be built
    void set_report(Tab target, Shown<Report> result);

    /// Stores the freshly listed containers, or why they could not be listed.
    ///
    /// @param result the containers, or the failure message
    void set_containers(Shown<ContainersView> result);

    /// Whether the container list is being built.
    [[nodiscard]] bool is_containers_loading() const noexcept {
        return containers.is_loading();
    }

    /// Shows a message in the status bar for a few ticks.
    ///
    /// @param text message to show
    /// @param kind how important it is
    void notify(std::string text, MessageKind kind);

    /// Advances time: messages fade after a few ticks. Call once per refresh interval.
    void tick();

    /// The sample currently shown.
    [[nodiscard]] const Model& current_model() const noexcept {
        return model;
    }

    /// Whether the display is frozen.
    [[nodiscard]] bool is_paused() const noexcept {
        return playback == Playback::Paused;
    }

    /// Whether the report of `tab` is being built.
    [[nodiscard]] bool is_report_loading(Tab target) const;

    /// Whether the Pacman report is being rebuilt.
    [[nodiscard]] bool is_pacman_loading() const noexcept {
        return pacman.is_loading();
    }

    /// The tab being shown.
    [[nodiscard]] Tab current_tab() const noexcept {
        return tab;
    }

    /// Applies a key press and says what, if anything, the program must do.
    ///
    /// @param key the key that was pressed
    [[nodiscard]] std::optional<Command> handle_key(Key key);

    /// Applies a mouse action and says what, if anything, the program must do.
    ///
    /// Clicks are resolved against what the last frame drew: a tab, a column title or a row.
    /// Dialogs and the filter prompt take no mouse input.
    ///
    /// @param mouse the mouse action
    [[nodiscard]] std::optional<Command> handle_mouse(Mouse mouse);

    /// Processes that pass the filter, in display order (tree order or sorted).
    [[nodiscard]] std::vector<VisibleRow> visible_processes() const;

    /// Units that pass the filter, failed ones first; valid until the model is replaced.
    [[nodiscard]] std::vector<const core::UnitRow*> visible_units() const;

    /// The containers that are listed, in display order.
    [[nodiscard]] const std::vector<ContainerView>& listed_containers() const noexcept;

    /// Position of the selected process within `rows`.
    ///
    /// @param rows the visible rows
    [[nodiscard]] std::optional<std::size_t>
    selected_row_position(const std::vector<VisibleRow>& rows) const;

    Model model;
    UiConfig config;
    Tab tab = Tab::Processes;
    SortKey sort = SortKey::Cpu;
    bool descending = true;
    ProcessLayout layout = ProcessLayout::Flat;
    Visibility package_column = Visibility::Shown;
    std::optional<core::Pid> selected_pid;
    std::optional<std::string> selected_unit;
    std::string filter;
    InputMode input = InputMode::Normal;
    Playback playback = Playback::Live;
    std::optional<Dialog> dialog;
    std::optional<LogView> logs;
    std::optional<Message> message;
    std::optional<std::pair<std::size_t, std::size_t>>
        replay; ///< `(index, total)`, counted from zero
    Progress<PacmanView> pacman;
    std::unordered_map<Tab, Progress<Report>> reports;
    Progress<ContainersView> containers;
    RecordingView recording;                    ///< what the Recording tab shows
    CgroupView cgroup_view = CgroupView::Units; ///< what the Cgroups tab lists
    CgroupSort cgroup_sort = CgroupSort::Cpu;   ///< how the Cgroups tab orders its units
    std::optional<std::string> history_label;   ///< set while the recorded past is shown
    std::optional<std::pair<std::string, std::string>> selected_container; ///< `(runtime, id)`
    std::size_t scroll = 0;
    mutable std::size_t max_scroll = 0; ///< largest useful scroll offset, learned while drawing
    mutable HitMap hits; ///< what the last frame drew where, so clicks can be resolved
    mutable std::size_t list_computations =
        0; ///< how many times the lists were rebuilt (for tests)

private:
    enum class Nav : std::uint8_t { Up, Down, PageUp, PageDown, Top, Bottom };

    /// Everything the filtered, ordered lists depend on; equal keys give equal lists.
    struct ListKey {
        std::uint64_t model_version;
        std::string filter;
        SortKey sort;
        bool descending;
        ProcessLayout layout;

        [[nodiscard]] bool operator==(const ListKey&) const noexcept = default;
    };

    void refresh_alerts();
    void reevaluate_alerts();
    void ensure_selection();
    void ensure_container_selection();
    [[nodiscard]] const ContainerView* selected_container_view() const;
    void move_container_selection(std::ptrdiff_t delta);
    [[nodiscard]] std::optional<Command> dispatch_key(Key key);
    [[nodiscard]] std::optional<Command> dispatch_mouse(Mouse mouse);
    void wheel(Nav nav, Key key);
    [[nodiscard]] std::optional<Command> click(std::uint16_t column, std::uint16_t row);
    void sort_by(SortKey key);
    void jump_to_top();
    void select_position(std::size_t position);
    [[nodiscard]] std::optional<Command> handle_char(char32_t character);
    [[nodiscard]] std::optional<Command> handle_recording_char(char32_t character) const;
    [[nodiscard]] bool handle_cgroup_char(char32_t character);
    [[nodiscard]] std::optional<Command> select_tab(Tab target);
    [[nodiscard]] std::optional<Command> request_reload();
    [[nodiscard]] std::optional<Command> request_containers();
    [[nodiscard]] std::optional<Command> request_report(Tab target);
    [[nodiscard]] std::optional<Command> request_pacman();
    [[nodiscard]] std::optional<Command> request_export();
    [[nodiscard]] std::optional<Command> not_ready_to_export();
    [[nodiscard]] std::optional<Command> request_detail() const;
    [[nodiscard]] std::optional<Command> request_logs();
    [[nodiscard]] const ProcessRow* selected_process() const;
    [[nodiscard]] std::optional<Command> open_signal_dialog();
    [[nodiscard]] std::optional<Command> open_nice_dialog();
    [[nodiscard]] std::optional<Command> open_affinity_dialog();
    [[nodiscard]] const PacmanView* ready_pacman();
    [[nodiscard]] std::vector<std::string> stale_service_units() const;
    [[nodiscard]] bool is_system_service(std::string_view unit) const;
    [[nodiscard]] std::optional<Command> request_doctor();
    [[nodiscard]] std::optional<Command> request_snapshot();
    [[nodiscard]] std::optional<std::vector<std::string>> pending_config_files();
    [[nodiscard]] std::optional<Command> request_config_merge();
    [[nodiscard]] std::optional<Command> request_pacnew_diffs();
    [[nodiscard]] std::optional<Command> request_service_restart();
    [[nodiscard]] std::optional<Command> open_update_dialog();
    [[nodiscard]] std::optional<Command> open_alert_settings_dialog();
    [[nodiscard]] std::optional<Command> open_service_dialog();
    [[nodiscard]] std::optional<Command> handle_dialog_key(Key key);
    void handle_logs_key(Key key);
    void handle_filter_key(Key key);
    [[nodiscard]] std::optional<Command> navigate(Nav nav);
    void move_process_selection(std::ptrdiff_t delta);
    void move_service_selection(std::ptrdiff_t delta);
    void ensure_lists() const;
    [[nodiscard]] std::vector<VisibleRow> compute_visible_processes() const;
    [[nodiscard]] std::vector<std::size_t> compute_visible_units() const;

    std::vector<Alert> alerts_;
    std::uint64_t model_version_ = 0;
    mutable std::optional<ListKey> list_key_;
    mutable std::vector<VisibleRow> cached_processes_;
    mutable std::vector<std::size_t> cached_units_;
};

} // namespace borba::tui
