#include <algorithm>
#include <array>

#include <catch2/catch_test_macros.hpp>

#include "borba/core/text.hpp"
#include "borba/tui/widgets.hpp"

namespace borba::tui {
namespace {

constexpr std::array<std::uint64_t, 3> RISING = {0, 50, 100};

TEST_CASE("widgets: a bar rounds to the nearest cell and clamps") {
    using Cells = std::pair<std::size_t, std::size_t>;
    CHECK(bar_cells(0, 10) == Cells{0, 10});
    CHECK(bar_cells(500, 10) == Cells{5, 5});
    CHECK(bar_cells(1'000, 10) == Cells{10, 0});
    CHECK(bar_cells(5'000, 10) == Cells{10, 0});
    CHECK(bar_cells(449, 10) == Cells{4, 6});
    CHECK(bar_cells(450, 10) == Cells{5, 5});
    CHECK(bar_cells(300, 0) == Cells{0, 0});
    CHECK(bar_text(250, 4) == std::pair<std::string, std::string>{"█", "░░░"});
}

TEST_CASE("widgets: a sparkline scales to the maximum and pads on the left") {
    CHECK(sparkline(RISING, 100, 3) == "▁▄█");
    CHECK(sparkline(RISING, 100, 5) == "  ▁▄█");
    CHECK(sparkline(RISING, 100, 2) == "▄█");
    CHECK(sparkline(RISING, 0, 3) == "▁▁▁");
    CHECK(sparkline({}, 1, 2) == "  ");
}

TEST_CASE("widgets: the scale is never zero") {
    const std::array<std::uint64_t, 2> zeros = {0, 0};
    const std::array<std::uint64_t, 3> mixed = {3, 9, 4};
    CHECK(scale_of(zeros) == 1);
    CHECK(scale_of(mixed) == 9);
    CHECK(scale_of({}) == 1);
}

TEST_CASE("widgets: fit truncates with an ellipsis and pads") {
    CHECK(fit("abc", 5) == "abc  ");
    CHECK(fit("abcdef", 4) == "abc…");
    CHECK(fit("ação longa", 5) == "ação…");
    CHECK(fit("abc", 0).empty());
    CHECK(fit_right("42", 5) == "   42");
    CHECK(fit_right("123456", 4) == "1234");
}

TEST_CASE("widgets: control characters are replaced wherever text is fitted") {
    CHECK(
        safe(
            "a\x1b[31mb\x07"
            "c\n") == "a\xEF\xBF\xBD[31mb\xEF\xBF\xBD"
                      "c\xEF\xBF\xBD");
    const auto has_control = [](const std::string& text) {
        return std::ranges::any_of(text, [](char byte) {
            return static_cast<unsigned char>(byte) < 0x20 || byte == 0x7F;
        });
    };
    CHECK_FALSE(has_control(fit("\x1b]0;title\x07", 20)));
    CHECK_FALSE(has_control(fit_right("\x1b[2J", 20)));
    CHECK(safe("ação") == "ação");
}

TEST_CASE("widgets: heat thresholds") {
    CHECK(heat_of(core::Permille(299)) == Heat::Normal);
    CHECK(heat_of(core::Permille(300)) == Heat::Busy);
    CHECK(heat_of(core::Permille(800)) == Heat::Hot);
}

TEST_CASE("widgets: fit counts columns, so wide text fills exactly the width asked for") {
    CHECK(core::display_width(fit("日本語", 10)) == 10);
    CHECK(fit("日本語", 10) == "日本語    ");
    CHECK(fit("日本語日本語", 5) == "日本…");
    // Six columns leave five before the ellipsis: two wide characters and one blank.
    CHECK(fit("日本語日本語", 6) == "日本 …");
    CHECK(core::display_width(fit("日本語日本語", 5)) == 5);
    CHECK(core::display_width(fit("日本語日本語", 6)) == 6);
}

TEST_CASE("widgets: fit_right counts columns too") {
    CHECK(fit_right("日本", 6) == "  日本");
    CHECK(core::display_width(fit_right("日本語日本語", 5)) == 5);
}

} // namespace
} // namespace borba::tui
