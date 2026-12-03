#include "borba/tui/alerts.hpp"

#include <algorithm>
#include <utility>

#include "borba/core/checked.hpp"
#include "borba/core/command_line.hpp"
#include "borba/core/text.hpp"

namespace borba::tui {

namespace {

constexpr std::uint64_t PERMILLE_PER_PERCENT = 10;
constexpr std::uint32_t HUNDREDTHS_PER_UNIT = 100;

std::string_view label_of(AlertKind kind) noexcept {
    switch (kind) {
    case AlertKind::Cpu:
        return "cpu";
    case AlertKind::Memory:
        return "memory";
    case AlertKind::Swap:
        return "swap";
    case AlertKind::CpuPressure:
        return "cpu pressure";
    case AlertKind::MemoryPressure:
        return "memory pressure";
    case AlertKind::IoPressure:
        return "io pressure";
    case AlertKind::Temperature:
        return "temperature";
    case AlertKind::FailedUnits:
        return "failed units";
    }
    std::unreachable();
}

std::string percent_of(std::uint64_t permille) {
    return core::format_permille(core::Permille(permille)) + '%';
}

void cpu_alert(std::vector<Alert>& alerts, const Model& model, const AlertThresholds& thresholds) {
    const std::uint64_t cpu = model.cpu_history.latest().value_or(0);
    if (cpu >= thresholds.cpu.get()) {
        alerts.emplace_back(AlertKind::Cpu, percent_of(cpu));
    }
}

void memory_alerts(
    std::vector<Alert>& alerts, const Model& model, const AlertThresholds& thresholds) {
    if (!model.memory.has_value()) {
        return;
    }
    const core::MemInfo& memory = *model.memory;
    const std::uint64_t used = memory.used().permille_of(memory.total());
    if (used >= thresholds.memory.get()) {
        alerts.emplace_back(AlertKind::Memory, percent_of(used));
    }
    const std::uint64_t swapped = memory.swap_used().permille_of(memory.swap_total());
    if (memory.swap_total().get() > 0 && swapped >= thresholds.swap.get()) {
        alerts.emplace_back(AlertKind::Swap, percent_of(swapped));
    }
}

void temperature_alert(
    std::vector<Alert>& alerts, const Model& model, const AlertThresholds& thresholds) {
    if (!model.temperature.has_value()) {
        return;
    }
    const std::int32_t degrees = model.temperature->rounded_degrees();
    if (degrees >= thresholds.temperature_degrees) {
        alerts.emplace_back(AlertKind::Temperature, std::to_string(degrees) + "°C");
    }
}

void pressure_alert(
    std::vector<Alert>& alerts,
    AlertKind kind,
    const std::optional<core::Pressure>& pressure,
    const AlertThresholds& thresholds) {
    if (!pressure.has_value()) {
        return;
    }
    const core::Hundredths level = pressure->some().avg10();
    if (level >= thresholds.pressure) {
        alerts.emplace_back(kind, core::format_hundredths(level) + '%');
    }
}

std::size_t failed_units(const Model& model) {
    if (!model.services.has_value()) {
        return 0;
    }
    return static_cast<std::size_t>(
        std::ranges::count_if(model.services->units(), [](const core::UnitRow& unit) {
            return unit.active() == core::ActiveState::Failed;
        }));
}

constexpr std::uint32_t PERCENT_STEP = 5;
constexpr std::uint32_t TEMPERATURE_STEP = 5;
constexpr std::uint32_t SUSTAIN_STEP = 5;
constexpr std::uint32_t COOLDOWN_STEP = 30;
constexpr std::string_view ON_TEXT = "on";
constexpr std::string_view OFF_TEXT = "off";

std::string sentence_for_range(std::string_view label, const AlertFieldRange& range) {
    return std::string(label) + " must be a whole number from " + std::to_string(range.min) +
           " to " + std::to_string(range.max);
}

std::optional<bool> switch_of(std::string_view text) {
    const std::string lowered = core::to_lower_ascii(core::trim(text));
    if (lowered == ON_TEXT || lowered == "true" || lowered == "yes" || lowered == "1") {
        return true;
    }
    if (lowered == OFF_TEXT || lowered == "false" || lowered == "no" || lowered == "0") {
        return false;
    }
    return std::nullopt;
}

void store_number(AlertSettings& settings, AlertField field, std::uint32_t number) {
    switch (field) {
    case AlertField::Cpu:
        settings.thresholds.cpu = core::Permille(number * PERMILLE_PER_PERCENT);
        break;
    case AlertField::Memory:
        settings.thresholds.memory = core::Permille(number * PERMILLE_PER_PERCENT);
        break;
    case AlertField::Swap:
        settings.thresholds.swap = core::Permille(number * PERMILLE_PER_PERCENT);
        break;
    case AlertField::Pressure:
        settings.thresholds.pressure = core::Hundredths(number * HUNDREDTHS_PER_UNIT);
        break;
    case AlertField::Temperature:
        settings.thresholds.temperature_degrees = static_cast<std::int32_t>(number);
        break;
    case AlertField::Sustain:
        settings.sustain_seconds = number;
        break;
    case AlertField::Cooldown:
        settings.cooldown_seconds = number;
        break;
    case AlertField::Notify:
    case AlertField::Action:
        break;
    }
}

} // namespace

std::string_view alert_field_label(AlertField field) noexcept {
    switch (field) {
    case AlertField::Cpu:
        return "CPU usage";
    case AlertField::Memory:
        return "Memory in use";
    case AlertField::Swap:
        return "Swap in use";
    case AlertField::Pressure:
        return "Pressure stall";
    case AlertField::Temperature:
        return "Temperature";
    case AlertField::Sustain:
        return "Must hold for";
    case AlertField::Cooldown:
        return "Pause between alerts";
    case AlertField::Notify:
        return "Desktop notification";
    case AlertField::Action:
        return "Command to run";
    }
    std::unreachable();
}

std::string_view alert_field_key(AlertField field) noexcept {
    switch (field) {
    case AlertField::Cpu:
        return "cpu";
    case AlertField::Memory:
        return "memory";
    case AlertField::Swap:
        return "swap";
    case AlertField::Pressure:
        return "pressure";
    case AlertField::Temperature:
        return "temperature";
    case AlertField::Sustain:
        return "sustain";
    case AlertField::Cooldown:
        return "cooldown";
    case AlertField::Notify:
        return "notify";
    case AlertField::Action:
        return "command";
    }
    std::unreachable();
}

std::optional<AlertField> alert_field_from_key(std::string_view key) noexcept {
    for (const AlertField field : ALL_ALERT_FIELDS) {
        if (alert_field_key(field) == key) {
            return field;
        }
    }
    return std::nullopt;
}

std::string_view alert_field_unit(AlertField field) noexcept {
    switch (field) {
    case AlertField::Cpu:
    case AlertField::Memory:
    case AlertField::Swap:
    case AlertField::Pressure:
        return "%";
    case AlertField::Temperature:
        return "°C";
    case AlertField::Sustain:
    case AlertField::Cooldown:
        return "s";
    case AlertField::Notify:
    case AlertField::Action:
        return "";
    }
    std::unreachable();
}

std::optional<AlertFieldRange> alert_field_range(AlertField field) noexcept {
    switch (field) {
    case AlertField::Cpu:
    case AlertField::Memory:
    case AlertField::Swap:
    case AlertField::Pressure:
        return AlertFieldRange{MIN_ALERT_PERCENT, MAX_ALERT_PERCENT, PERCENT_STEP};
    case AlertField::Temperature:
        return AlertFieldRange{
            static_cast<std::uint32_t>(MIN_ALERT_TEMPERATURE),
            static_cast<std::uint32_t>(MAX_ALERT_TEMPERATURE),
            TEMPERATURE_STEP};
    case AlertField::Sustain:
        return AlertFieldRange{0, MAX_SUSTAIN_SECONDS, SUSTAIN_STEP};
    case AlertField::Cooldown:
        return AlertFieldRange{0, MAX_COOLDOWN_SECONDS, COOLDOWN_STEP};
    case AlertField::Notify:
    case AlertField::Action:
        return std::nullopt;
    }
    std::unreachable();
}

std::optional<std::uint32_t> alert_field_number(const AlertSettings& settings, AlertField field) {
    switch (field) {
    case AlertField::Cpu:
        return static_cast<std::uint32_t>(settings.thresholds.cpu.get() / PERMILLE_PER_PERCENT);
    case AlertField::Memory:
        return static_cast<std::uint32_t>(settings.thresholds.memory.get() / PERMILLE_PER_PERCENT);
    case AlertField::Swap:
        return static_cast<std::uint32_t>(settings.thresholds.swap.get() / PERMILLE_PER_PERCENT);
    case AlertField::Pressure:
        return settings.thresholds.pressure.get() / HUNDREDTHS_PER_UNIT;
    case AlertField::Temperature:
        return static_cast<std::uint32_t>(std::max(settings.thresholds.temperature_degrees, 0));
    case AlertField::Sustain:
        return settings.sustain_seconds;
    case AlertField::Cooldown:
        return settings.cooldown_seconds;
    case AlertField::Notify:
    case AlertField::Action:
        return std::nullopt;
    }
    std::unreachable();
}

std::string alert_field_text(const AlertSettings& settings, AlertField field) {
    if (const auto number = alert_field_number(settings, field)) {
        return std::to_string(*number);
    }
    if (field == AlertField::Notify) {
        return std::string(settings.notify ? ON_TEXT : OFF_TEXT);
    }
    return core::join_command_line(settings.command);
}

std::expected<void, std::string>
set_alert_field(AlertSettings& settings, AlertField field, std::string_view text) {
    if (const auto range = alert_field_range(field)) {
        const auto number = core::parse_number<std::uint32_t>(core::trim(text));
        if (!number.has_value() || *number < range->min || *number > range->max) {
            return std::unexpected(sentence_for_range(alert_field_label(field), *range));
        }
        store_number(settings, field, *number);
        return {};
    }
    if (field == AlertField::Notify) {
        const auto enabled = switch_of(text);
        if (!enabled.has_value()) {
            return std::unexpected(std::string("notification must be on or off"));
        }
        settings.notify = *enabled;
        return {};
    }
    auto words = core::split_command_line(text);
    if (!words.has_value()) {
        return std::unexpected(std::string(core::describe(words.error())));
    }
    settings.command = std::move(*words);
    return {};
}

std::string threshold_text(AlertKind kind, const AlertThresholds& thresholds) {
    switch (kind) {
    case AlertKind::Cpu:
        return percent_of(thresholds.cpu.get());
    case AlertKind::Memory:
        return percent_of(thresholds.memory.get());
    case AlertKind::Swap:
        return percent_of(thresholds.swap.get());
    case AlertKind::CpuPressure:
    case AlertKind::MemoryPressure:
    case AlertKind::IoPressure:
        return core::format_hundredths(thresholds.pressure) + '%';
    case AlertKind::Temperature:
        return std::to_string(thresholds.temperature_degrees) + "°C";
    case AlertKind::FailedUnits:
        return "1";
    }
    std::unreachable();
}

AlertThresholds AlertThresholds::from_percent(
    std::uint32_t cpu_percent,
    std::uint32_t memory_percent,
    std::uint32_t swap_percent,
    std::uint32_t pressure_percent,
    std::int32_t temperature_degrees) {
    const auto permille = [](std::uint32_t percent) {
        return core::Permille(core::saturating_mul(percent, PERMILLE_PER_PERCENT));
    };
    return {
        .cpu = permille(cpu_percent),
        .memory = permille(memory_percent),
        .swap = permille(swap_percent),
        .pressure = core::Hundredths(
            static_cast<std::uint32_t>(std::min<std::uint64_t>(
                core::saturating_mul(pressure_percent, HUNDREDTHS_PER_UNIT), UINT32_MAX))),
        .temperature_degrees = temperature_degrees,
    };
}

std::string_view Alert::label() const noexcept {
    return label_of(kind_);
}

std::string Alert::to_string() const {
    return std::string(label_of(kind_)) + ' ' + detail_;
}

std::vector<Alert> evaluate(const Model& model, const AlertThresholds& thresholds) {
    std::vector<Alert> alerts;
    cpu_alert(alerts, model, thresholds);
    memory_alerts(alerts, model, thresholds);
    pressure_alert(alerts, AlertKind::CpuPressure, model.pressure.cpu, thresholds);
    pressure_alert(alerts, AlertKind::MemoryPressure, model.pressure.memory, thresholds);
    pressure_alert(alerts, AlertKind::IoPressure, model.pressure.io, thresholds);
    temperature_alert(alerts, model, thresholds);

    if (const std::size_t failed = failed_units(model); failed > 0) {
        alerts.emplace_back(AlertKind::FailedUnits, std::to_string(failed));
    }
    return alerts;
}

} // namespace borba::tui
