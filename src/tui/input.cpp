#include "borba/tui/input.hpp"

#include <utility>

namespace borba::tui {

std::string_view tab_label(Tab tab) noexcept {
    switch (tab) {
    case Tab::Processes:
        return "Processes";
    case Tab::Services:
        return "Services";
    case Tab::Pacman:
        return "Pacman";
    case Tab::Io:
        return "Network · Disk";
    case Tab::Connections:
        return "Connections";
    case Tab::Boot:
        return "Boot";
    case Tab::Logs:
        return "Logs";
    case Tab::Gpu:
        return "GPU";
    case Tab::Containers:
        return "Containers";
    case Tab::Recording:
        return "Recording";
    case Tab::Cgroups:
        return "Cgroups";
    }
    std::unreachable();
}

bool tab_is_report(Tab tab) noexcept {
    switch (tab) {
    case Tab::Connections:
    case Tab::Boot:
    case Tab::Logs:
    case Tab::Gpu:
        return true;
    case Tab::Processes:
    case Tab::Services:
    case Tab::Pacman:
    case Tab::Io:
    case Tab::Containers:
    case Tab::Recording:
    case Tab::Cgroups:
        return false;
    }
    std::unreachable();
}

std::string_view tab_slug(Tab tab) noexcept {
    switch (tab) {
    case Tab::Processes:
        return "processes";
    case Tab::Services:
        return "services";
    case Tab::Pacman:
        return "pacman";
    case Tab::Io:
        return "network-disk";
    case Tab::Connections:
        return "connections";
    case Tab::Boot:
        return "boot";
    case Tab::Logs:
        return "logs";
    case Tab::Gpu:
        return "gpu";
    case Tab::Containers:
        return "containers";
    case Tab::Recording:
        return "recording";
    case Tab::Cgroups:
        return "cgroups";
    }
    std::unreachable();
}

std::size_t tab_index(Tab tab) noexcept {
    return static_cast<std::size_t>(tab);
}

Tab tab_wrapping(std::ptrdiff_t index) noexcept {
    const auto count = static_cast<std::ptrdiff_t>(ALL_TABS.size());
    const std::ptrdiff_t position = ((index % count) + count) % count;
    return ALL_TABS[static_cast<std::size_t>(position)];
}

SortKey next_sort_key(SortKey key) noexcept {
    switch (key) {
    case SortKey::Cpu:
        return SortKey::Memory;
    case SortKey::Memory:
        return SortKey::Pid;
    case SortKey::Pid:
        return SortKey::Command;
    case SortKey::Command:
        return SortKey::Cpu;
    }
    std::unreachable();
}

bool sorts_descending_by_default(SortKey key) noexcept {
    switch (key) {
    case SortKey::Cpu:
    case SortKey::Memory:
        return true;
    case SortKey::Pid:
    case SortKey::Command:
        return false;
    }
    std::unreachable();
}

std::string_view sort_label(SortKey key) noexcept {
    switch (key) {
    case SortKey::Cpu:
        return "CPU%";
    case SortKey::Memory:
        return "MEM";
    case SortKey::Pid:
        return "PID";
    case SortKey::Command:
        return "COMMAND";
    }
    std::unreachable();
}

std::string_view signal_choice_name(SignalChoice choice) noexcept {
    switch (choice) {
    case SignalChoice::Terminate:
        return "SIGTERM";
    case SignalChoice::Hangup:
        return "SIGHUP";
    case SignalChoice::Kill:
        return "SIGKILL";
    }
    std::unreachable();
}

std::string_view signal_choice_effect(SignalChoice choice) noexcept {
    switch (choice) {
    case SignalChoice::Terminate:
        return "finish cleanly";
    case SignalChoice::Hangup:
        return "reload configuration";
    case SignalChoice::Kill:
        return "end now, no cleanup";
    }
    std::unreachable();
}

std::string_view service_action_name(ServiceAction action) noexcept {
    switch (action) {
    case ServiceAction::Restart:
        return "restart";
    case ServiceAction::Stop:
        return "stop";
    case ServiceAction::Start:
        return "start";
    }
    std::unreachable();
}

std::string_view service_action_effect(ServiceAction action) noexcept {
    switch (action) {
    case ServiceAction::Restart:
        return "stop, then start again";
    case ServiceAction::Stop:
        return "stop it now";
    case ServiceAction::Start:
        return "start it now";
    }
    std::unreachable();
}

std::string_view container_choice_name(ContainerChoice choice) noexcept {
    switch (choice) {
    case ContainerChoice::Restart:
        return "restart";
    case ContainerChoice::Stop:
        return "stop";
    case ContainerChoice::Start:
        return "start";
    case ContainerChoice::Remove:
        return "remove";
    }
    std::unreachable();
}

std::string_view container_choice_effect(ContainerChoice choice) noexcept {
    switch (choice) {
    case ContainerChoice::Restart:
        return "stop, then start again";
    case ContainerChoice::Stop:
        return "stop it now";
    case ContainerChoice::Start:
        return "start it now";
    case ContainerChoice::Remove:
        return "delete it (must be stopped)";
    }
    std::unreachable();
}

} // namespace borba::tui
