#include <catch2/benchmark/catch_benchmark.hpp>
#include <catch2/catch_test_macros.hpp>

#include "borba/core/process.hpp"
#include "borba/tui/app.hpp"
#include "borba/tui/draw.hpp"

namespace borba::tui {
namespace {

constexpr std::uint32_t PROCESS_COUNT = 400;
constexpr std::uint16_t SCREEN_WIDTH = 160;
constexpr std::uint16_t SCREEN_HEIGHT = 50;
constexpr std::size_t HISTORY = 60;

Model busy_model() {
    Model model = Model::empty(HISTORY);
    for (std::uint32_t pid = 1; pid <= PROCESS_COUNT; ++pid) {
        const auto sample = core::parse_process_stat(
            std::to_string(pid) + " (task) S " + std::to_string(pid / 4) +
            " 1 1 0 -1 0 0 0 0 0 0 0 0 0 20 0 3 0 1 1 1 0");
        REQUIRE(sample.has_value());
        model.processes.push_back(
            ProcessRow{
                .pid = sample->pid(),
                .start_time = sample->id().start_time(),
                .parent = sample->parent(),
                .user = "borba",
                .state = core::ProcessState::Sleeping,
                .cpu = core::Permille(pid % 1'000),
                .memory = core::Bytes(pid * 4'096),
                .nice = sample->nice(),
                .threads = sample->threads(),
                .unit = "app.scope",
                .package = "pkg",
                .app = {},
                .command = "/usr/bin/task --flag " + std::to_string(pid),
            });
    }
    return model;
}

/// Applies a fresh sample and asks for the ordered rows, as every refresh does. The samples are
/// copied beforehand, so only the work the screen does is timed.
std::size_t rank_after_sample(App& app, std::vector<Model>& samples, int index) {
    app.apply_model(std::move(samples[static_cast<std::size_t>(index)]));
    return app.visible_processes().size();
}

TEST_CASE("screen", "[!benchmark]") {
    App app{UiConfig{}};
    app.apply_model(busy_model());
    Canvas canvas(SCREEN_WIDTH, SCREEN_HEIGHT);
    const Model base = busy_model();

    BENCHMARK_ADVANCED("rank_400_by_cpu")(Catch::Benchmark::Chronometer meter) {
        std::vector<Model> samples(static_cast<std::size_t>(meter.runs()), base);
        meter.measure([&](int index) { return rank_after_sample(app, samples, index); });
    };

    app.filter = "task 1";
    BENCHMARK_ADVANCED("rank_400_filtered")(Catch::Benchmark::Chronometer meter) {
        std::vector<Model> samples(static_cast<std::size_t>(meter.runs()), base);
        meter.measure([&](int index) { return rank_after_sample(app, samples, index); });
    };
    app.filter.clear();

    app.layout = ProcessLayout::Tree;
    BENCHMARK_ADVANCED("rank_400_tree")(Catch::Benchmark::Chronometer meter) {
        std::vector<Model> samples(static_cast<std::size_t>(meter.runs()), base);
        meter.measure([&](int index) { return rank_after_sample(app, samples, index); });
    };
    app.layout = ProcessLayout::Flat;

    BENCHMARK("visible_processes_400_cached") {
        return app.visible_processes().size();
    };
    BENCHMARK("draw_frame_400") {
        draw(canvas, app);
        return canvas.width();
    };
}

} // namespace
} // namespace borba::tui
