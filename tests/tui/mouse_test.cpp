#include <catch2/catch_test_macros.hpp>

#include "borba/tui/mouse.hpp"

namespace borba::tui {
namespace {

HitMap map() {
    return HitMap{
        .tab_row = 7,
        .tabs = {{0, 12, Tab::Processes}, {13, 24, Tab::Services}},
        .header_row = 9,
        .sortable = {{21, 27, SortKey::Cpu}},
        .list = ListRows{10, 5, 3},
    };
}

TEST_CASE("mouse: tabs are found by column on their row only") {
    const HitMap hits = map();
    CHECK(hits.tab_at(0, 7) == Tab::Processes);
    CHECK(hits.tab_at(11, 7) == Tab::Processes);
    CHECK_FALSE(hits.tab_at(12, 7).has_value()); // the separator belongs to no tab
    CHECK(hits.tab_at(13, 7) == Tab::Services);
    CHECK_FALSE(hits.tab_at(5, 8).has_value());
}

TEST_CASE("mouse: sort columns are found on the header row only") {
    const HitMap hits = map();
    CHECK(hits.sort_at(21, 9) == SortKey::Cpu);
    CHECK(hits.sort_at(26, 9) == SortKey::Cpu);
    CHECK_FALSE(hits.sort_at(27, 9).has_value());
    CHECK_FALSE(hits.sort_at(21, 10).has_value());
}

TEST_CASE("mouse: list rows map to positions in the whole list") {
    const HitMap hits = map();
    CHECK(hits.list_position_at(10) == 5U);
    CHECK(hits.list_position_at(12) == 7U);
    CHECK_FALSE(hits.list_position_at(13).has_value()); // below the last shown row
    CHECK_FALSE(hits.list_position_at(9).has_value());  // above the first row
    CHECK_FALSE(HitMap{}.list_position_at(0).has_value());
}

} // namespace
} // namespace borba::tui
