#include "borba/app/convert.hpp"

#include <utility>

namespace borba::app {

namespace {

// NOLINTNEXTLINE(misc-multiple-inheritance): the usual way to build a visitor from lambdas.
template <typename... Handlers> struct Overloaded : Handlers... {
    using Handlers::operator()...;
};

/// A successful reading converted, or a failed one turned into its message.
template <typename Value, typename Convert>
auto converted(const sources::Reading<Value>& reading, Convert convert)
    -> tui::Shown<decltype(convert(*reading))> {
    if (!reading.has_value()) {
        return std::unexpected(sources::describe(reading.error()));
    }
    return convert(*reading);
}

template <typename Value> tui::Shown<Value> copied(const sources::Reading<Value>& reading) {
    return converted(reading, [](const Value& value) { return value; });
}

tui::KernelView kernel_view(const sources::KernelStatus& status) {
    return tui::KernelView{status.running, status.reboot_recommended};
}

tui::RepoSource repo_source_of(sources::UpgradeSource source) noexcept {
    switch (source) {
    case sources::UpgradeSource::Checkupdates:
        return tui::RepoSource::Checkupdates;
    case sources::UpgradeSource::LocalDatabase:
        return tui::RepoSource::LocalDatabase;
    }
    std::unreachable();
}

} // namespace

tui::PacmanView pacman_view(const sources::PacmanReport& report) {
    tui::PacmanView view;
    view.upgrades = copied(report.upgrades);
    view.repo_source = repo_source_of(report.upgrade_source);
    if (report.snapshot_tool.has_value()) {
        view.snapshot_tool = std::string(sources::snapshot_tool_program(*report.snapshot_tool));
    }
    view.aur.reserve(report.aur.size());
    for (const sources::AurUpgrades& found : report.aur) {
        view.aur.push_back(tui::AurView{found.helper, copied(found.upgrades)});
    }
    view.orphans = copied(report.orphans);
    view.kernel = converted(report.kernel, kernel_view);
    view.pending_config = converted(
        report.pending_config, [](const sources::PendingConfig& config) { return config.files; });
    view.cache = copied(report.cache_size);
    view.stale.reserve(report.stale.findings.size());
    for (const sources::StaleProcess& finding : report.stale.findings) {
        view.stale.push_back(tui::StaleView{finding.pid, finding.comm, finding.library});
    }
    view.stale_unreadable = report.stale.unreadable;
    return view;
}

sources::Signal signal_of(tui::SignalChoice choice) noexcept {
    switch (choice) {
    case tui::SignalChoice::Terminate:
        return sources::Signal::Terminate;
    case tui::SignalChoice::Hangup:
        return sources::Signal::Hangup;
    case tui::SignalChoice::Kill:
        return sources::Signal::Kill;
    }
    std::unreachable();
}

sources::UnitAction unit_action_of(tui::ServiceAction action) noexcept {
    switch (action) {
    case tui::ServiceAction::Restart:
        return sources::UnitAction::Restart;
    case tui::ServiceAction::Stop:
        return sources::UnitAction::Stop;
    case tui::ServiceAction::Start:
        return sources::UnitAction::Start;
    }
    std::unreachable();
}

sources::UpdateRequest update_request_of(const tui::UpdatePlan& plan) {
    namespace plans = tui::update_plan;
    namespace requests = sources::update_request;
    return std::visit(
        Overloaded{
            [](const plans::Repositories&) -> sources::UpdateRequest {
                return requests::Repositories{};
            },
            [](const plans::AurAll& all) -> sources::UpdateRequest {
                return requests::AurAll{all.helper};
            },
            [](const plans::AurPackages& chosen) -> sources::UpdateRequest {
                return requests::AurPackages{chosen.helper, chosen.packages};
            },
            [](const plans::Snapshot& snapshot) -> sources::UpdateRequest {
                return requests::Snapshot{snapshot.tool};
            },
            [](const plans::RepositoriesAfterSnapshot& after) -> sources::UpdateRequest {
                return requests::RepositoriesAfterSnapshot{after.tool};
            },
            [](const plans::MergeConfigs&) -> sources::UpdateRequest {
                return requests::MergeConfigs{};
            },
            [](const plans::RestartUnits& restart) -> sources::UpdateRequest {
                return requests::RestartUnits{restart.units};
            },
        },
        plan);
}

sources::ContainerAction container_action_of(tui::ContainerChoice choice) noexcept {
    switch (choice) {
    case tui::ContainerChoice::Restart:
        return sources::ContainerAction::Restart;
    case tui::ContainerChoice::Stop:
        return sources::ContainerAction::Stop;
    case tui::ContainerChoice::Start:
        return sources::ContainerAction::Start;
    case tui::ContainerChoice::Remove:
        return sources::ContainerAction::Remove;
    }
    std::unreachable();
}

} // namespace borba::app
