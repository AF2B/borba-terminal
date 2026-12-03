#include "borba/tui/dialog.hpp"

#include <algorithm>
#include <format>
#include <string>

#include "borba/core/text.hpp"
#include "borba/tui/widgets.hpp"

namespace borba::tui {

namespace {

constexpr int NICE_FINE_STEP = 1;
constexpr int NICE_COARSE_STEP = 5;
constexpr std::size_t CPUS_PER_ROW = 6;
constexpr std::size_t TARGET_RESERVED = 12;
constexpr char32_t KEY_ALL = U'a';
constexpr char32_t KEY_TOGGLE = U' ';
constexpr std::size_t PACKAGE_ROWS = 10;
constexpr std::size_t PACKAGE_CONTEXT_ROWS = 5;
constexpr std::size_t UPDATE_LABEL_RESERVED = 2;
constexpr std::size_t PACKAGE_LABEL_RESERVED = 8;
constexpr int SIGNED_BYTE_MIN = -128;
constexpr int SIGNED_BYTE_MAX = 127;
constexpr unsigned char UTF8_CONTINUATION_MASK = 0xC0;
constexpr unsigned char UTF8_CONTINUATION_BITS = 0x80;

bool is_char(Key key, char32_t character) noexcept {
    return key.kind == Key::Kind::Char && key.character == character;
}

std::size_t step(std::size_t selected, Key key, std::size_t last) noexcept {
    if (key.kind == Key::Kind::Up || is_char(key, U'k')) {
        return selected > 0 ? selected - 1 : 0;
    }
    if (key.kind == Key::Kind::Down || is_char(key, U'j')) {
        return std::min(selected + 1, last);
    }
    if (key.kind == Key::Kind::Home) {
        return 0;
    }
    if (key.kind == Key::Kind::End) {
        return last;
    }
    return selected;
}

std::size_t last_of(std::size_t count) noexcept {
    return count > 0 ? count - 1 : 0;
}

DialogLine target_line(std::string_view command, std::string_view detail, std::size_t width) {
    const std::string name = fit(command, width > TARGET_RESERVED ? width - TARGET_RESERVED : 0);
    return DialogLine{{{name, Tone::Plain}, {" " + std::string(detail), Tone::Secondary}}};
}

Tone choice_tone(bool selected, bool dangerous) noexcept {
    if (selected) {
        return dangerous ? Tone::DangerSelected : Tone::Selected;
    }
    return dangerous ? Tone::Danger : Tone::Plain;
}

std::string pad_name(std::string_view name) {
    return std::format("{:<8}", name);
}

DialogOutcome signal_key(SignalDialog& dialog, Key key) {
    dialog.selected = step(dialog.selected, key, last_of(ALL_SIGNAL_CHOICES.size()));
    if (key.kind != Key::Kind::Enter) {
        return DialogOutcome::open();
    }
    if (dialog.selected >= ALL_SIGNAL_CHOICES.size()) {
        return DialogOutcome::closed();
    }
    return DialogOutcome::confirmed(
        command::SendSignal{dialog.id, ALL_SIGNAL_CHOICES[dialog.selected]});
}

DialogOutcome nice_key(NiceDialog& dialog, Key key) {
    int delta = 0;
    switch (key.kind) {
    case Key::Kind::Up:
        delta = -NICE_FINE_STEP;
        break;
    case Key::Kind::Down:
        delta = NICE_FINE_STEP;
        break;
    case Key::Kind::PageUp:
        delta = -NICE_COARSE_STEP;
        break;
    case Key::Kind::PageDown:
        delta = NICE_COARSE_STEP;
        break;
    case Key::Kind::Home:
        delta = SIGNED_BYTE_MIN;
        break;
    case Key::Kind::End:
        delta = SIGNED_BYTE_MAX;
        break;
    case Key::Kind::Enter:
        return DialogOutcome::confirmed(command::SetNice{dialog.id, dialog.chosen});
    case Key::Kind::Char:
        if (is_char(key, U'k')) {
            delta = -NICE_FINE_STEP;
        } else if (is_char(key, U'j')) {
            delta = NICE_FINE_STEP;
        }
        break;
    case Key::Kind::Left:
    case Key::Kind::Right:
    case Key::Kind::Escape:
    case Key::Kind::Backspace:
    case Key::Kind::Tab:
    case Key::Kind::BackTab:
        break;
    }
    const int moved = std::clamp(dialog.chosen.get() + delta, SIGNED_BYTE_MIN, SIGNED_BYTE_MAX);
    dialog.chosen = core::Nice::clamped(static_cast<std::int8_t>(moved));
    return DialogOutcome::open();
}

DialogOutcome affinity_key(AffinityDialog& dialog, Key key) {
    dialog.cursor = step(dialog.cursor, key, last_of(dialog.allowed.size()));
    if (is_char(key, KEY_TOGGLE)) {
        if (dialog.cursor < dialog.allowed.size()) {
            dialog.allowed[dialog.cursor] = !dialog.allowed[dialog.cursor];
        }
    } else if (is_char(key, KEY_ALL)) {
        std::ranges::fill(dialog.allowed, true);
    } else if (key.kind == Key::Kind::Enter) {
        std::vector<std::size_t> cpus;
        for (std::size_t cpu = 0; cpu < dialog.allowed.size(); ++cpu) {
            if (dialog.allowed[cpu]) {
                cpus.push_back(cpu);
            }
        }
        return DialogOutcome::confirmed(command::SetAffinity{dialog.id, std::move(cpus)});
    }
    return DialogOutcome::open();
}

DialogOutcome service_key(ServiceDialog& dialog, Key key) {
    dialog.selected = step(dialog.selected, key, last_of(ALL_SERVICE_ACTIONS.size()));
    if (key.kind != Key::Kind::Enter) {
        return DialogOutcome::open();
    }
    if (dialog.selected >= ALL_SERVICE_ACTIONS.size()) {
        return DialogOutcome::closed();
    }
    return DialogOutcome::confirmed(
        command::ControlUnit{dialog.unit, ALL_SERVICE_ACTIONS[dialog.selected]});
}

DialogOutcome container_key(ContainerDialog& dialog, Key key) {
    dialog.selected = step(dialog.selected, key, last_of(ALL_CONTAINER_CHOICES.size()));
    if (key.kind != Key::Kind::Enter) {
        return DialogOutcome::open();
    }
    if (dialog.selected >= ALL_CONTAINER_CHOICES.size()) {
        return DialogOutcome::closed();
    }
    return DialogOutcome::confirmed(
        command::ControlContainer{
            dialog.runtime, dialog.id, ALL_CONTAINER_CHOICES[dialog.selected]});
}

DialogOutcome update_key(UpdateDialog& dialog, Key key) {
    dialog.selected = step(dialog.selected, key, last_of(dialog.options.size()));
    if (key.kind != Key::Kind::Enter) {
        return DialogOutcome::open();
    }
    if (dialog.selected >= dialog.options.size()) {
        return DialogOutcome::closed();
    }
    const UpdateChoice& choice = dialog.options[dialog.selected].second;
    if (choice.kind == UpdateChoice::Kind::Run && choice.plan.has_value()) {
        return DialogOutcome::confirmed(command::RunUpdate{*choice.plan});
    }
    return DialogOutcome::switch_to(Dialog::packages(choice.helper, choice.packages));
}

DialogOutcome packages_key(PackagesDialog& dialog, Key key) {
    dialog.cursor = step(dialog.cursor, key, last_of(dialog.packages.size()));
    if (is_char(key, KEY_TOGGLE)) {
        if (dialog.cursor < dialog.chosen.size()) {
            dialog.chosen[dialog.cursor] = !dialog.chosen[dialog.cursor];
        }
        dialog.nothing_chosen = false;
    } else if (is_char(key, KEY_ALL)) {
        std::ranges::fill(dialog.chosen, true);
        dialog.nothing_chosen = false;
    } else if (key.kind == Key::Kind::Enter) {
        std::vector<std::string> packages;
        for (std::size_t index = 0; index < dialog.packages.size(); ++index) {
            if (index < dialog.chosen.size() && dialog.chosen[index]) {
                packages.push_back(dialog.packages[index]);
            }
        }
        if (packages.empty()) {
            dialog.nothing_chosen = true;
            return DialogOutcome::open();
        }
        return DialogOutcome::confirmed(
            command::RunUpdate{update_plan::AurPackages{dialog.helper, std::move(packages)}});
    }
    return DialogOutcome::open();
}

DialogView signal_view(const SignalDialog& dialog, std::size_t width) {
    std::vector<DialogLine> lines = {
        target_line(dialog.command, "PID " + std::to_string(dialog.id.pid().get()), width),
        DialogLine::blank(),
    };
    for (std::size_t position = 0; position < ALL_SIGNAL_CHOICES.size(); ++position) {
        const SignalChoice choice = ALL_SIGNAL_CHOICES[position];
        lines.push_back(
            DialogLine::plain(
                " " + pad_name(signal_choice_name(choice)) + " " +
                    std::string(signal_choice_effect(choice)) + " ",
                choice_tone(position == dialog.selected, choice == SignalChoice::Kill)));
    }
    lines.push_back(DialogLine::blank());
    lines.push_back(DialogLine::plain("↑↓ choose · Enter send · Esc cancel", Tone::Secondary));
    return {"SEND SIGNAL", std::move(lines)};
}

DialogView nice_view(const NiceDialog& dialog, std::size_t width) {
    const bool needs_privileges = dialog.chosen < dialog.current;
    const std::string verdict =
        needs_privileges ? "raising priority needs root" : "lowering priority is always allowed";
    return {
        "RENICE",
        {
            target_line(dialog.command, "PID " + std::to_string(dialog.id.pid().get()), width),
            DialogLine::blank(),
            DialogLine::plain(
                std::format(
                    " current {:>3}  →  new {:>3} ", dialog.current.get(), dialog.chosen.get()),
                Tone::Selected),
            DialogLine::plain(" " + verdict, needs_privileges ? Tone::Danger : Tone::Secondary),
            DialogLine::blank(),
            DialogLine::plain("↑↓ ±1 · PgUp/PgDn ±5 · Enter apply · Esc cancel", Tone::Secondary),
        },
    };
}

DialogView affinity_view(const AffinityDialog& dialog, std::size_t width) {
    std::vector<DialogLine> lines = {
        target_line(dialog.command, "PID " + std::to_string(dialog.id.pid().get()), width),
        DialogLine::blank(),
    };
    for (std::size_t row_start = 0; row_start < dialog.allowed.size(); row_start += CPUS_PER_ROW) {
        DialogLine line;
        const std::size_t row_end = std::min(row_start + CPUS_PER_ROW, dialog.allowed.size());
        for (std::size_t cpu = row_start; cpu < row_end; ++cpu) {
            const char mark = dialog.allowed[cpu] ? 'x' : ' ';
            line.runs.emplace_back(
                std::format("[{}]{:<2} ", mark, cpu),
                cpu == dialog.cursor ? Tone::Selected : Tone::Plain);
        }
        lines.push_back(std::move(line));
    }
    lines.push_back(DialogLine::blank());
    lines.push_back(
        DialogLine::plain(
            "↑↓ move · Space toggle · a all · Enter apply · Esc cancel", Tone::Secondary));
    return {"CPU AFFINITY", std::move(lines)};
}

DialogView service_view(const ServiceDialog& dialog, std::size_t width) {
    std::vector<DialogLine> lines = {target_line(dialog.unit, "", width), DialogLine::blank()};
    for (std::size_t position = 0; position < ALL_SERVICE_ACTIONS.size(); ++position) {
        const ServiceAction action = ALL_SERVICE_ACTIONS[position];
        lines.push_back(
            DialogLine::plain(
                " " + pad_name(service_action_name(action)) + " " +
                    std::string(service_action_effect(action)) + " ",
                choice_tone(position == dialog.selected, action == ServiceAction::Stop)));
    }
    lines.push_back(DialogLine::blank());
    lines.push_back(
        DialogLine::plain(
            "↑↓ choose · Enter run · Esc cancel · needs privileges", Tone::Secondary));
    return {"SERVICE", std::move(lines)};
}

DialogView container_view(const ContainerDialog& dialog, std::size_t width) {
    std::vector<DialogLine> lines = {
        target_line(dialog.name, dialog.runtime + " " + dialog.id, width),
        DialogLine::blank(),
    };
    for (std::size_t position = 0; position < ALL_CONTAINER_CHOICES.size(); ++position) {
        const ContainerChoice action = ALL_CONTAINER_CHOICES[position];
        const bool destructive =
            action == ContainerChoice::Stop || action == ContainerChoice::Remove;
        lines.push_back(
            DialogLine::plain(
                " " + pad_name(container_choice_name(action)) + " " +
                    std::string(container_choice_effect(action)) + " ",
                choice_tone(position == dialog.selected, destructive)));
    }
    lines.push_back(DialogLine::blank());
    if (dialog.selected < ALL_CONTAINER_CHOICES.size() &&
        ALL_CONTAINER_CHOICES[dialog.selected] == ContainerChoice::Remove) {
        lines.push_back(
            DialogLine::plain(
                "remove deletes the container: data outside volumes is lost", Tone::Danger));
    }
    lines.push_back(
        DialogLine::plain(
            "↑↓ choose · Enter run · Esc cancel · may need privileges", Tone::Secondary));
    return {"CONTAINER", std::move(lines)};
}

DialogView update_view(const UpdateDialog& dialog, std::size_t width) {
    std::vector<DialogLine> lines = {
        DialogLine::plain(
            "The update runs on the real terminal: you will be asked for your password.",
            Tone::Secondary),
        DialogLine::blank(),
    };
    for (std::size_t position = 0; position < dialog.options.size(); ++position) {
        const std::size_t room = width > UPDATE_LABEL_RESERVED ? width - UPDATE_LABEL_RESERVED : 0;
        lines.push_back(
            DialogLine::plain(
                " " + fit(dialog.options[position].first, room) + " ",
                position == dialog.selected ? Tone::Selected : Tone::Plain));
    }
    lines.push_back(DialogLine::blank());
    lines.push_back(DialogLine::plain("↑↓ choose · Enter continue · Esc cancel", Tone::Secondary));
    return {"UPDATE", std::move(lines)};
}

DialogView packages_view(const PackagesDialog& dialog, std::size_t width) {
    const std::size_t first = std::min(
        dialog.cursor > PACKAGE_CONTEXT_ROWS ? dialog.cursor - PACKAGE_CONTEXT_ROWS : 0,
        dialog.packages.size() > PACKAGE_ROWS ? dialog.packages.size() - PACKAGE_ROWS : 0);
    const auto chosen_count = std::ranges::count(dialog.chosen, true);
    std::vector<DialogLine> lines = {
        DialogLine::plain(
            "AUR · " + dialog.helper + " · " + std::to_string(chosen_count) + " chosen",
            Tone::Secondary),
        DialogLine::blank(),
    };
    const std::size_t end = std::min(first + PACKAGE_ROWS, dialog.packages.size());
    for (std::size_t position = first; position < end; ++position) {
        const bool chosen = position < dialog.chosen.size() && dialog.chosen[position];
        const std::size_t room =
            width > PACKAGE_LABEL_RESERVED ? width - PACKAGE_LABEL_RESERVED : 0;
        lines.push_back(
            DialogLine::plain(
                std::string(" [") + (chosen ? 'x' : ' ') + "] " +
                    fit(dialog.packages[position], room) + " ",
                position == dialog.cursor ? Tone::Selected : Tone::Plain));
    }
    lines.push_back(DialogLine::blank());
    if (dialog.nothing_chosen) {
        lines.push_back(DialogLine::plain("choose at least one package", Tone::Danger));
    }
    lines.push_back(
        DialogLine::plain(
            "↑↓ move · Space toggle · a all · Enter update · Esc cancel", Tone::Secondary));
    return {"AUR PACKAGES", std::move(lines)};
}

constexpr std::size_t SETTINGS_LABEL_WIDTH = 22;
constexpr std::size_t SETTINGS_RESERVED = 26; // label, margins and spacing around the value
constexpr std::size_t FIRST_TEXT_FIELD = 0;
constexpr std::string_view EDIT_CURSOR = "█";

AlertField selected_field(const SettingsDialog& dialog) noexcept {
    return ALL_ALERT_FIELDS[std::min(dialog.selected, ALL_ALERT_FIELDS.size() - 1)];
}

bool is_number_field(AlertField field) noexcept {
    return alert_field_range(field).has_value();
}

/// Moves a numeric field by `direction` steps, or flips the switch.
void adjust_field(SettingsDialog& dialog, int direction) {
    const AlertField field = selected_field(dialog);
    dialog.message.clear();
    if (field == AlertField::Notify) {
        dialog.working.notify = !dialog.working.notify;
        return;
    }
    const auto range = alert_field_range(field);
    const auto current = alert_field_number(dialog.working, field);
    if (!range.has_value() || !current.has_value()) {
        return;
    }
    const std::int64_t offset =
        static_cast<std::int64_t>(direction) * static_cast<std::int64_t>(range->step);
    const std::int64_t moved = static_cast<std::int64_t>(*current) + offset;
    const auto clamped = std::clamp<std::int64_t>(moved, range->min, range->max);
    // The result is in range by construction, so this cannot be refused.
    if (const auto set = set_alert_field(dialog.working, field, std::to_string(clamped));
        !set.has_value()) {
        dialog.message = set.error();
    }
}

DialogOutcome settings_editing_key(SettingsDialog& dialog, Key key) {
    if (!dialog.editing.has_value()) {
        return DialogOutcome::open();
    }
    std::string& text = *dialog.editing;
    const AlertField field = selected_field(dialog);
    switch (key.kind) {
    case Key::Kind::Enter: {
        const auto set = set_alert_field(dialog.working, field, text);
        if (set.has_value()) {
            dialog.editing.reset();
            dialog.message.clear();
        } else {
            dialog.message = set.error();
        }
        break;
    }
    case Key::Kind::Escape:
        dialog.editing.reset();
        dialog.message.clear();
        break;
    case Key::Kind::Backspace:
        while (!text.empty()) {
            const bool continuation = (static_cast<unsigned char>(text.back()) &
                                       UTF8_CONTINUATION_MASK) == UTF8_CONTINUATION_BITS;
            text.pop_back();
            if (!continuation) {
                break;
            }
        }
        break;
    case Key::Kind::Char: {
        const bool digit = key.character >= U'0' && key.character <= U'9';
        if (digit || !is_number_field(field)) {
            core::append_utf8(text, key.character);
        }
        break;
    }
    case Key::Kind::Up:
    case Key::Kind::Down:
    case Key::Kind::Left:
    case Key::Kind::Right:
    case Key::Kind::PageUp:
    case Key::Kind::PageDown:
    case Key::Kind::Home:
    case Key::Kind::End:
    case Key::Kind::Tab:
    case Key::Kind::BackTab:
        break;
    }
    return DialogOutcome::open();
}

DialogOutcome settings_key(SettingsDialog& dialog, Key key) {
    if (dialog.editing.has_value()) {
        return settings_editing_key(dialog, key);
    }
    const std::size_t last = ALL_ALERT_FIELDS.size() - 1;
    switch (key.kind) {
    case Key::Kind::Escape:
        return DialogOutcome::closed();
    case Key::Kind::Enter:
        return DialogOutcome::confirmed(command::SaveAlertSettings{dialog.working});
    case Key::Kind::Up:
    case Key::Kind::BackTab:
        dialog.selected = dialog.selected == 0 ? last : dialog.selected - 1;
        dialog.message.clear();
        break;
    case Key::Kind::Down:
    case Key::Kind::Tab:
        dialog.selected = dialog.selected == last ? FIRST_TEXT_FIELD : dialog.selected + 1;
        dialog.message.clear();
        break;
    case Key::Kind::Left:
        adjust_field(dialog, -1);
        break;
    case Key::Kind::Right:
        adjust_field(dialog, 1);
        break;
    case Key::Kind::Home:
        dialog.selected = FIRST_TEXT_FIELD;
        break;
    case Key::Kind::End:
        dialog.selected = last;
        break;
    case Key::Kind::Char: {
        const AlertField field = selected_field(dialog);
        if (is_char(key, U'q')) {
            return DialogOutcome::closed();
        }
        if (is_char(key, U'k')) {
            dialog.selected = dialog.selected == 0 ? last : dialog.selected - 1;
        } else if (is_char(key, U'j')) {
            dialog.selected = dialog.selected == last ? FIRST_TEXT_FIELD : dialog.selected + 1;
        } else if (is_char(key, U'h') || is_char(key, U'-')) {
            adjust_field(dialog, -1);
        } else if (is_char(key, U'l') || is_char(key, U'+') || is_char(key, KEY_TOGGLE)) {
            adjust_field(dialog, 1);
        } else if (is_char(key, U't')) {
            return DialogOutcome::act(command::TestAlertAction{dialog.working});
        } else if (is_char(key, U'e')) {
            dialog.editing = alert_field_text(dialog.working, field);
        } else if (key.character >= U'0' && key.character <= U'9' && is_number_field(field)) {
            dialog.editing = std::string{};
            core::append_utf8(*dialog.editing, key.character);
        }
        break;
    }
    case Key::Kind::PageUp:
    case Key::Kind::PageDown:
    case Key::Kind::Backspace:
        break;
    }
    return DialogOutcome::open();
}

std::string settings_value(const SettingsDialog& dialog, AlertField field, bool editing) {
    if (editing && dialog.editing.has_value()) {
        return *dialog.editing + std::string(EDIT_CURSOR);
    }
    if (field == AlertField::Notify) {
        return dialog.working.notify ? "[x] on" : "[ ] off";
    }
    if (field == AlertField::Action) {
        const std::string line = alert_field_text(dialog.working, field);
        return line.empty() ? "(none)" : line;
    }
    return alert_field_text(dialog.working, field) + ' ' + std::string(alert_field_unit(field));
}

DialogView settings_view(const SettingsDialog& dialog, std::size_t width) {
    std::vector<DialogLine> lines;
    lines.push_back(DialogLine::plain(" Levels that raise an alert", Tone::Secondary));
    const std::size_t value_width = width > SETTINGS_RESERVED ? width - SETTINGS_RESERVED : 0;
    for (std::size_t index = 0; index < ALL_ALERT_FIELDS.size(); ++index) {
        const AlertField field = ALL_ALERT_FIELDS[index];
        if (field == AlertField::Sustain) {
            lines.push_back(DialogLine::blank());
            lines.push_back(DialogLine::plain(" Then act on it", Tone::Secondary));
        }
        const bool chosen = index == dialog.selected;
        const bool editing = chosen && dialog.editing.has_value();
        const std::string label = std::string(alert_field_label(field));
        const std::string value = fit(settings_value(dialog, field, editing), value_width);
        lines.push_back(
            DialogLine::plain(
                std::format(" {} {} ", fit(label, SETTINGS_LABEL_WIDTH), value),
                chosen ? Tone::Selected : Tone::Plain));
    }
    lines.push_back(DialogLine::blank());
    if (!dialog.message.empty()) {
        lines.push_back(DialogLine::plain(" " + dialog.message, Tone::Danger));
    } else {
        lines.push_back(DialogLine::blank());
    }
    if (dialog.editing.has_value()) {
        lines.push_back(DialogLine::plain(" Enter keep · Esc discard typing", Tone::Secondary));
    } else {
        lines.push_back(
            DialogLine::plain(" ↑↓ move · ←→ adjust · e edit · t test", Tone::Secondary));
        lines.push_back(DialogLine::plain(" Enter save · Esc cancel", Tone::Secondary));
    }
    return {"ALERTS", std::move(lines)};
}

} // namespace

DialogLine DialogLine::plain(std::string text, Tone tone) {
    return DialogLine{{{std::move(text), tone}}};
}

DialogLine DialogLine::blank() {
    return plain("", Tone::Plain);
}

std::string DialogLine::text() const {
    std::string joined;
    for (const auto& [text, tone] : runs) {
        joined += text;
    }
    return joined;
}

DialogOutcome DialogOutcome::switch_to(Dialog next) {
    return {Kind::Switch, std::nullopt, std::make_shared<const Dialog>(std::move(next))};
}

Dialog Dialog::signal(core::ProcessId id, std::string_view command) {
    return Dialog(SignalDialog{id, std::string(command), 0});
}

Dialog Dialog::nice(core::ProcessId id, std::string_view command, core::Nice current) {
    return Dialog(NiceDialog{id, std::string(command), current, current});
}

Dialog Dialog::affinity(core::ProcessId id, std::string_view command, std::size_t cpu_count) {
    return Dialog(AffinityDialog{id, std::string(command), std::vector<bool>(cpu_count, true), 0});
}

Dialog Dialog::service(std::string_view unit) {
    return Dialog(ServiceDialog{std::string(unit), 0});
}

Dialog Dialog::alerts(const AlertSettings& current) {
    return Dialog(SettingsDialog{current, current, 0, std::nullopt, std::string{}});
}

const AlertSettings* Dialog::alert_working() const noexcept {
    const auto* settings = std::get_if<SettingsDialog>(&inner_);
    return settings == nullptr ? nullptr : &settings->working;
}

const AlertSettings* Dialog::alert_original() const noexcept {
    const auto* settings = std::get_if<SettingsDialog>(&inner_);
    return settings == nullptr ? nullptr : &settings->original;
}

Dialog Dialog::container(std::string_view runtime, std::string_view id, std::string_view name) {
    return Dialog(ContainerDialog{std::string(runtime), std::string(id), std::string(name), 0});
}

Dialog Dialog::packages(std::string_view helper, std::vector<std::string> packages) {
    const std::size_t count = packages.size();
    return Dialog(
        PackagesDialog{
            std::string(helper), std::move(packages), std::vector<bool>(count, false), 0, false});
}

std::optional<Dialog> Dialog::update(const PacmanView& view) {
    UpdateDialog dialog;
    if (view.upgrades.has_value() && !view.upgrades->empty()) {
        const std::string pending = std::to_string(view.upgrades->size());
        if (view.snapshot_tool.has_value()) {
            const std::string& tool = *view.snapshot_tool;
            dialog.options.emplace_back(
                "snapshot (" + tool + "), then update repositories (" + pending + " pending)",
                UpdateChoice{
                    UpdateChoice::Kind::Run,
                    UpdatePlan{update_plan::RepositoriesAfterSnapshot{tool}},
                    {},
                    {},
                });
        }
        dialog.options.emplace_back(
            "update repositories (" + pending + " pending): sudo pacman -Syu",
            UpdateChoice{UpdateChoice::Kind::Run, UpdatePlan{update_plan::Repositories{}}, {}, {}});
    }
    for (const AurView& aur : view.aur) {
        if (!aur.upgrades.has_value() || aur.upgrades->empty()) {
            continue;
        }
        dialog.options.emplace_back(
            "AUR · " + aur.helper + " · " + std::to_string(aur.upgrades->size()) +
                " pending · update all (" + aur.helper + " -Sua)",
            UpdateChoice{
                UpdateChoice::Kind::Run, UpdatePlan{update_plan::AurAll{aur.helper}}, {}, {}});
        std::vector<std::string> names;
        names.reserve(aur.upgrades->size());
        for (const core::Upgrade& upgrade : *aur.upgrades) {
            names.push_back(upgrade.name());
        }
        dialog.options.emplace_back(
            "AUR · " + aur.helper + " · choose packages…",
            UpdateChoice{UpdateChoice::Kind::Choose, std::nullopt, aur.helper, std::move(names)});
    }
    if (dialog.options.empty()) {
        return std::nullopt;
    }
    return Dialog(std::move(dialog));
}

DialogOutcome Dialog::handle_key(Key key) {
    // This dialog has text to type, so `q` and Escape do not always mean "close".
    if (auto* settings = std::get_if<SettingsDialog>(&inner_)) {
        return settings_key(*settings, key);
    }
    if (key.kind == Key::Kind::Escape || is_char(key, U'q')) {
        return DialogOutcome::closed();
    }
    struct Apply {
        Key key;
        DialogOutcome operator()(SignalDialog& dialog) const {
            return signal_key(dialog, key);
        }
        DialogOutcome operator()(NiceDialog& dialog) const {
            return nice_key(dialog, key);
        }
        DialogOutcome operator()(AffinityDialog& dialog) const {
            return affinity_key(dialog, key);
        }
        DialogOutcome operator()(ServiceDialog& dialog) const {
            return service_key(dialog, key);
        }
        DialogOutcome operator()(ContainerDialog& dialog) const {
            return container_key(dialog, key);
        }
        DialogOutcome operator()(UpdateDialog& dialog) const {
            return update_key(dialog, key);
        }
        DialogOutcome operator()(PackagesDialog& dialog) const {
            return packages_key(dialog, key);
        }
        DialogOutcome operator()(SettingsDialog& dialog) const {
            return settings_key(dialog, key);
        }
    };
    return std::visit(Apply{key}, inner_);
}

DialogView Dialog::view(std::size_t width) const {
    struct Show {
        std::size_t width;
        DialogView operator()(const SignalDialog& dialog) const {
            return signal_view(dialog, width);
        }
        DialogView operator()(const NiceDialog& dialog) const {
            return nice_view(dialog, width);
        }
        DialogView operator()(const AffinityDialog& dialog) const {
            return affinity_view(dialog, width);
        }
        DialogView operator()(const ServiceDialog& dialog) const {
            return service_view(dialog, width);
        }
        DialogView operator()(const ContainerDialog& dialog) const {
            return container_view(dialog, width);
        }
        DialogView operator()(const UpdateDialog& dialog) const {
            return update_view(dialog, width);
        }
        DialogView operator()(const PackagesDialog& dialog) const {
            return packages_view(dialog, width);
        }
        DialogView operator()(const SettingsDialog& dialog) const {
            return settings_view(dialog, width);
        }
    };
    return std::visit(Show{width}, inner_);
}

} // namespace borba::tui
