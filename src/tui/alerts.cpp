#include "borba/tui/alerts.hpp"

#include <algorithm>
#include <utility>

#include "borba/core/checked.hpp"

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

} // namespace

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
