/// @file
/// Modal dialogs: what they hold, how keys change them, and what they ask for on confirmation.
///
/// A dialog knows nothing about colors: it describes its lines with a `Tone` and the drawing
/// code maps tones to styles.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "borba/core/process.hpp"
#include "borba/tui/input.hpp"
#include "borba/tui/model.hpp"

namespace borba::tui {

/// How a line of a dialog should look.
enum class Tone : std::uint8_t {
    Plain,
    Secondary,
    Selected,
    Danger,
    DangerSelected,
};

/// One line of a dialog, split into runs so a cursor can stand out inside a row.
struct DialogLine {
    std::vector<std::pair<std::string, Tone>> runs;

    /// A line of one run.
    ///
    /// @param text the text
    /// @param tone how it looks
    [[nodiscard]] static DialogLine plain(std::string text, Tone tone);

    /// An empty line.
    [[nodiscard]] static DialogLine blank();

    /// The line as one string, without styling.
    [[nodiscard]] std::string text() const;

    [[nodiscard]] bool operator==(const DialogLine&) const noexcept = default;
};

/// What a dialog shows.
struct DialogView {
    std::string_view title;
    std::vector<DialogLine> lines;

    [[nodiscard]] bool operator==(const DialogView&) const noexcept = default;
};

class Dialog;

/// What a key press did to a dialog.
struct DialogOutcome {
    /// What happened.
    enum class Kind : std::uint8_t {
        Open,      ///< the dialog stays open
        Closed,    ///< the dialog was cancelled
        Confirmed, ///< the dialog was confirmed and asks the program to act (`command`)
        Switch,    ///< the dialog hands over to another one (`next`)
        Act,       ///< the dialog asks the program to act (`command`) and stays open
    };

    Kind kind;
    std::optional<Command> command;
    std::shared_ptr<const Dialog> next;

    /// The dialog stays open and unchanged.
    [[nodiscard]] static DialogOutcome open() {
        return {Kind::Open, std::nullopt, nullptr};
    }
    /// The dialog closes and nothing is done.
    [[nodiscard]] static DialogOutcome closed() {
        return {Kind::Closed, std::nullopt, nullptr};
    }
    /// The dialog closes and the person's choice is carried out.
    ///
    /// @param command what the person confirmed
    [[nodiscard]] static DialogOutcome confirmed(Command command) {
        return {Kind::Confirmed, std::move(command), nullptr};
    }
    /// The dialog is replaced by another one.
    ///
    /// @param next the dialog to show instead
    [[nodiscard]] static DialogOutcome switch_to(Dialog next);

    /// The dialog stays open and asks the program to act.
    ///
    /// @param command what to do
    [[nodiscard]] static DialogOutcome act(Command command) {
        return {Kind::Act, std::move(command), nullptr};
    }
};

/// A signal picker for one process.
struct SignalDialog {
    core::ProcessId id;
    std::string command;
    std::size_t selected = 0;

    [[nodiscard]] bool operator==(const SignalDialog&) const noexcept = default;
};

/// A niceness editor.
struct NiceDialog {
    core::ProcessId id;
    std::string command;
    core::Nice current;
    core::Nice chosen;

    [[nodiscard]] bool operator==(const NiceDialog&) const noexcept = default;
};

/// A CPU picker.
struct AffinityDialog {
    core::ProcessId id;
    std::string command;
    std::vector<bool> allowed;
    std::size_t cursor = 0;

    [[nodiscard]] bool operator==(const AffinityDialog&) const noexcept = default;
};

/// An action picker for one unit.
struct ServiceDialog {
    std::string unit;
    std::size_t selected = 0;

    [[nodiscard]] bool operator==(const ServiceDialog&) const noexcept = default;
};

/// An action picker for one container.
struct ContainerDialog {
    std::string runtime;
    std::string id;
    std::string name;
    std::size_t selected = 0;

    [[nodiscard]] bool operator==(const ContainerDialog&) const noexcept = default;
};

/// What one line of the update dialog does when chosen.
struct UpdateChoice {
    /// What choosing does.
    enum class Kind : std::uint8_t {
        Run,    ///< run this update (`plan`)
        Choose, ///< pick packages of one helper first (`helper`, `packages`)
    };

    Kind kind;
    std::optional<UpdatePlan> plan;
    std::string helper;
    std::vector<std::string> packages;

    [[nodiscard]] bool operator==(const UpdateChoice&) const noexcept = default;
};

/// The update picker.
struct UpdateDialog {
    std::vector<std::pair<std::string, UpdateChoice>> options;
    std::size_t selected = 0;

    [[nodiscard]] bool operator==(const UpdateDialog&) const noexcept = default;
};

/// The package picker of one AUR helper.
struct PackagesDialog {
    std::string helper;
    std::vector<std::string> packages;
    std::vector<bool> chosen;
    std::size_t cursor = 0;
    bool nothing_chosen = false; ///< show the message under the list

    [[nodiscard]] bool operator==(const PackagesDialog&) const noexcept = default;
};

/// The open modal dialog.
/// The alert settings being adjusted: a working copy that the screen shows live, and the values
/// to go back to when the person cancels.
struct SettingsDialog {
    AlertSettings original;             ///< what was in force when the dialog opened
    AlertSettings working;              ///< what the person has set so far
    std::size_t selected = 0;           ///< position in `ALL_ALERT_FIELDS`
    std::optional<std::string> editing; ///< the text being typed for the selected field
    std::string message;                ///< why the last typed value was refused; empty when fine

    [[nodiscard]] bool operator==(const SettingsDialog&) const noexcept = default;
};

class Dialog {
public:
    /// A signal picker for one process.
    ///
    /// @param id the process
    /// @param command its command line
    [[nodiscard]] static Dialog signal(core::ProcessId id, std::string_view command);

    /// A niceness editor that starts at the process's current value.
    ///
    /// @param id the process
    /// @param command its command line
    /// @param current its niceness now
    [[nodiscard]] static Dialog
    nice(core::ProcessId id, std::string_view command, core::Nice current);

    /// A CPU picker with every one of `cpu_count` CPUs allowed.
    ///
    /// @param id the process
    /// @param command its command line
    /// @param cpu_count how many CPUs the machine has
    [[nodiscard]] static Dialog
    affinity(core::ProcessId id, std::string_view command, std::size_t cpu_count);

    /// An action picker for one unit.
    ///
    /// @param unit the unit name
    [[nodiscard]] static Dialog service(std::string_view unit);

    /// The dialog that adjusts the alert settings.
    ///
    /// @param current the settings in force now
    [[nodiscard]] static Dialog alerts(const AlertSettings& current);

    /// The settings as adjusted so far, when this is the alert settings dialog.
    [[nodiscard]] const AlertSettings* alert_working() const noexcept;

    /// The settings to go back to on cancel, when this is the alert settings dialog.
    [[nodiscard]] const AlertSettings* alert_original() const noexcept;

    /// An action picker for one container.
    ///
    /// @param runtime `podman` or `docker`
    /// @param id the container identifier
    /// @param name the container name
    [[nodiscard]] static Dialog
    container(std::string_view runtime, std::string_view id, std::string_view name);

    /// The package picker of one AUR helper, with nothing chosen yet.
    ///
    /// @param helper the helper, for example `yay`
    /// @param packages the packages it can upgrade
    [[nodiscard]] static Dialog
    packages(std::string_view helper, std::vector<std::string> packages);

    /// The update picker for what the Pacman report found, or nothing when nothing is pending.
    ///
    /// Repositories are offered as one full upgrade only (upgrading a single package leaves Arch
    /// half-upgraded); AUR helpers offer "update all" and "choose packages".
    ///
    /// @param view the Pacman report as shown
    [[nodiscard]] static std::optional<Dialog> update(const PacmanView& view);

    /// Applies a key press.
    ///
    /// @param key the key
    [[nodiscard]] DialogOutcome handle_key(Key key);

    /// The text of the dialog, for a body `width` cells wide.
    ///
    /// @param width cells available
    [[nodiscard]] DialogView view(std::size_t width) const;

    [[nodiscard]] bool operator==(const Dialog&) const noexcept = default;

private:
    using Variant = std::variant<
        SignalDialog,
        NiceDialog,
        AffinityDialog,
        ServiceDialog,
        ContainerDialog,
        UpdateDialog,
        PackagesDialog,
        SettingsDialog>;

    explicit Dialog(Variant inner)
        : inner_(std::move(inner)) {}

    Variant inner_;
};

} // namespace borba::tui
