#include <algorithm>

#include <catch2/catch_test_macros.hpp>

#include "borba/tui/input.hpp"

namespace borba::tui {
namespace {

TEST_CASE("input: tabs wrap in both directions") {
    CHECK(tab_wrapping(0) == Tab::Processes);
    CHECK(tab_wrapping(-1) == Tab::Containers);
    CHECK(tab_wrapping(9) == Tab::Processes);
    CHECK(tab_wrapping(11) == Tab::Pacman);
    CHECK(std::ranges::count_if(ALL_TABS, tab_is_report) == 4);
    for (const Tab tab : ALL_TABS) {
        CHECK(ALL_TABS.at(tab_index(tab)) == tab);
    }
}

TEST_CASE("input: sorting cycles through every column") {
    SortKey key = SortKey::Cpu;
    std::vector<SortKey> seen;
    for (std::size_t step = 0; step < SORT_KEY_COUNT; ++step) {
        seen.push_back(key);
        key = next_sort_key(key);
    }
    CHECK(
        seen ==
        std::vector<SortKey>{SortKey::Cpu, SortKey::Memory, SortKey::Pid, SortKey::Command});
    CHECK(key == SortKey::Cpu);
}

TEST_CASE("input: names and effects are spelled out") {
    CHECK(tab_slug(Tab::Io) == "network-disk");
    CHECK(tab_label(Tab::Io) == "Network · Disk");
    CHECK(sort_label(SortKey::Cpu) == "CPU%");
    CHECK(signal_choice_name(SignalChoice::Kill) == "SIGKILL");
    CHECK(signal_choice_effect(SignalChoice::Terminate) == "finish cleanly");
    CHECK(service_action_name(ServiceAction::Restart) == "restart");
    CHECK(container_choice_effect(ContainerChoice::Remove) == "delete it (must be stopped)");
    CHECK(sorts_descending_by_default(SortKey::Memory));
    CHECK_FALSE(sorts_descending_by_default(SortKey::Command));
}

} // namespace
} // namespace borba::tui
