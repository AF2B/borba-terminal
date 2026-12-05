#include <chrono>

#include <catch2/catch_test_macros.hpp>

#include "borba/core/process.hpp"
#include "borba/tui/recorder.hpp"

namespace borba::tui {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::system_clock;

constexpr std::uint32_t PROCESS_COUNT = 50;
constexpr std::size_t KEPT_BY_EACH = 3;

ProcessRow row(std::uint32_t pid, std::uint64_t cpu, std::uint64_t memory) {
    const auto sample = core::parse_process_stat(
        std::to_string(pid) + " (x) S 1 1 1 0 -1 0 0 0 0 0 0 0 0 0 20 0 3 0 1 1 1 0");
    REQUIRE(sample.has_value());
    return ProcessRow{
        .pid = sample->pid(),
        .start_time = sample->id().start_time(),
        .parent = sample->parent(),
        .user = "u",
        .state = core::ProcessState::Sleeping,
        .cpu = core::Permille(cpu),
        .memory = core::Bytes(memory),
        .nice = sample->nice(),
        .threads = sample->threads(),
        .unit = "u",
        .package = "p",
        .app = {},
        .command = "c",
    };
}

Model model_with_kernel(std::string_view kernel) {
    Model model = Model::empty(4);
    model.kernel_release = std::string(kernel);
    return model;
}

TEST_CASE("recorder: the modes have stable names that read back") {
    CHECK(
        recorder_mode_from_name(recorder_mode_name(RecorderMode::Rolling)) ==
        RecorderMode::Rolling);
    CHECK(
        recorder_mode_from_name(recorder_mode_name(RecorderMode::Permanent)) ==
        RecorderMode::Permanent);
    CHECK_FALSE(recorder_mode_from_name("forever").has_value());
}

TEST_CASE("recorder: a sample older than the window is forgotten as a new one arrives") {
    Recorder recorder;
    recorder.set_window(60s);
    const auto start = Clock::now();

    recorder.push(start, model_with_kernel("a"));
    recorder.push(start + 30s, model_with_kernel("b"));
    recorder.push(start + 60s, model_with_kernel("c"));
    CHECK(recorder.samples().size() == 3); // exactly on the edge still counts

    recorder.push(start + 61s, model_with_kernel("d"));
    REQUIRE(recorder.samples().size() == 3);
    CHECK(recorder.samples().front().model.kernel_release == "b");
    CHECK(recorder.samples().back().model.kernel_release == "d");
    CHECK(recorder.span() == 31s);
}

TEST_CASE("recorder: a clock set back forgets the old timeline instead of keeping it") {
    Recorder recorder;
    recorder.set_window(60s);
    const auto start = Clock::now();
    for (int second = 0; second < 40; ++second) {
        recorder.push(start + std::chrono::seconds(second), model_with_kernel("old"));
    }
    REQUIRE(recorder.samples().size() == 40);

    // The clock is set back an hour: nothing held is "older than the window" by the new time.
    const auto stepped = start - 1h;
    recorder.push(stepped, model_with_kernel("new"));
    recorder.push(stepped + 1s, model_with_kernel("new"));

    REQUIRE(recorder.samples().size() == 2);
    CHECK(recorder.samples().front().model.kernel_release == "new");
    CHECK(recorder.span() == 1s);
}

TEST_CASE("recorder: a sample with the same time as the newest is kept") {
    Recorder recorder;
    recorder.set_window(60s);
    const auto at = Clock::now();

    recorder.push(at, model_with_kernel("a"));
    recorder.push(at, model_with_kernel("b"));

    CHECK(recorder.samples().size() == 2);
}

TEST_CASE("recorder: shrinking the window drops old samples at the next push") {
    Recorder recorder;
    recorder.set_window(300s);
    const auto start = Clock::now();
    for (int second = 0; second < 5; ++second) {
        recorder.push(start + std::chrono::seconds(second * 10), model_with_kernel("x"));
    }
    CHECK(recorder.samples().size() == 5);

    recorder.set_window(20s);
    recorder.push(start + 50s, model_with_kernel("y"));
    CHECK(recorder.samples().size() == 3);
}

TEST_CASE("recorder: clearing forgets everything and an empty queue has no span") {
    Recorder recorder;
    recorder.push(Clock::now(), model_with_kernel("x"));
    CHECK(recorder.span() == 0s);
    recorder.clear();
    CHECK(recorder.samples().empty());
    CHECK(recorder.approximate_bytes() == 0);
}

TEST_CASE("recorder: only the heaviest processes by CPU and by memory are kept") {
    Model model = model_with_kernel("k");
    for (std::uint32_t pid = 1; pid <= PROCESS_COUNT; ++pid) {
        // CPU grows with the pid, memory shrinks: the two heaviest groups are the two ends.
        model.processes.push_back(row(pid, pid, PROCESS_COUNT - pid));
    }

    const Model reduced = reduced_for_recording(model, KEPT_BY_EACH);

    std::vector<std::uint32_t> pids;
    for (const ProcessRow& process : reduced.processes) {
        pids.push_back(process.pid.get());
    }
    CHECK(pids == std::vector<std::uint32_t>{1, 2, 3, 48, 49, 50});
    CHECK(reduced.kernel_release == "k");
}

TEST_CASE("recorder: a process heavy in both ways is kept once, and a short list is kept whole") {
    Model model = model_with_kernel("k");
    model.processes = {row(1, 900, 900), row(2, 1, 1)};
    CHECK(reduced_for_recording(model, KEPT_BY_EACH).processes.size() == 2);
    CHECK(reduced_for_recording(model, 1).processes.size() == 1);
    CHECK(reduced_for_recording(Model::empty(4), KEPT_BY_EACH).processes.empty());
}

TEST_CASE("recorder: the size estimate grows with samples and processes") {
    Recorder small;
    small.push(Clock::now(), model_with_kernel("x"));
    Recorder big;
    Model heavy = model_with_kernel("x");
    heavy.processes = {row(1, 1, 1), row(2, 2, 2)};
    big.push(Clock::now(), heavy);
    big.push(Clock::now(), heavy);
    CHECK(big.approximate_bytes() > small.approximate_bytes());
}

} // namespace
} // namespace borba::tui
