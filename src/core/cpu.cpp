#include "borba/core/cpu.hpp"

#include <array>
#include <optional>
#include <span>
#include <utility>

#include "borba/core/checked.hpp"
#include "borba/core/text.hpp"

namespace borba::core {

namespace {

constexpr std::uint64_t PERMILLE_SCALE = 1'000;
constexpr std::uint64_t PERMILLE_PER_PERCENT = 10;
constexpr std::string_view AGGREGATE_LABEL = "cpu";
constexpr std::size_t MIN_CPU_FIELDS = 4;
constexpr std::size_t CPU_FIELD_COUNT = 8;

/// Scaled share `delta / window`, in permille; `Overflow` when the scaling does not fit.
std::expected<Permille, SampleError> share_of(std::uint64_t delta, std::uint64_t window) noexcept {
    const std::optional<std::uint64_t> scaled = checked_mul(delta, PERMILLE_SCALE);
    if (!scaled.has_value()) {
        return std::unexpected(SampleError::Overflow);
    }
    return Permille(*scaled / window);
}

std::expected<std::uint64_t, CpuStatError> checked_sum(std::span<const std::uint64_t> values) {
    std::uint64_t sum = 0;
    for (const std::uint64_t value : values) {
        const std::optional<std::uint64_t> next = checked_add(sum, value);
        if (!next.has_value()) {
            return std::unexpected(CpuStatError::Overflow);
        }
        sum = *next;
    }
    return sum;
}

std::expected<CpuTimes, CpuStatError> parse_cpu_fields(std::string_view fields) {
    std::array<std::uint64_t, CPU_FIELD_COUNT> counters{};
    std::size_t seen = 0;

    Tokens tokens(fields);
    for (std::uint64_t& slot : counters) {
        const std::optional<std::string_view> token = tokens.next();
        if (!token.has_value()) {
            break;
        }
        const std::optional<std::uint64_t> value = parse_number<std::uint64_t>(*token);
        if (!value.has_value()) {
            return std::unexpected(CpuStatError::InvalidNumber);
        }
        slot = *value;
        ++seen;
    }
    if (seen < MIN_CPU_FIELDS) {
        return std::unexpected(CpuStatError::MissingField);
    }

    const auto [user, nice, system, idle, iowait, irq, softirq, steal] = counters;
    const std::array<std::uint64_t, 6> busy_parts = {user, nice, system, irq, softirq, steal};
    const std::array<std::uint64_t, 2> idle_parts = {idle, iowait};

    const auto busy = checked_sum(busy_parts);
    if (!busy.has_value()) {
        return std::unexpected(busy.error());
    }
    const auto idle_total = checked_sum(idle_parts);
    if (!idle_total.has_value()) {
        return std::unexpected(idle_total.error());
    }
    return CpuTimes(*busy, *idle_total);
}

bool is_core_line_index(std::string_view index) noexcept {
    return all_ascii_digits(index);
}

} // namespace

std::string format_permille(Permille usage) {
    const std::uint64_t whole = usage.get() / PERMILLE_PER_PERCENT;
    const std::uint64_t tenth = usage.get() % PERMILLE_PER_PERCENT;
    return std::to_string(whole) + '.' + std::to_string(tenth);
}

std::string_view describe(SampleError error) noexcept {
    switch (error) {
    case SampleError::NoTimeElapsed:
        return "no time elapsed between samples";
    case SampleError::CounterWentBackwards:
        return "cpu counter went backwards";
    case SampleError::Overflow:
        return "cpu usage overflowed";
    case SampleError::NoCores:
        return "machine reports zero cores";
    }
    std::unreachable();
}

std::expected<Permille, SampleError>
cpu_permille(SamplePair<CpuTicks> window, ElapsedTicks elapsed) noexcept {
    if (elapsed.get() == 0) {
        return std::unexpected(SampleError::NoTimeElapsed);
    }
    if (window.current().get() < window.previous().get()) {
        return std::unexpected(SampleError::CounterWentBackwards);
    }
    return share_of(window.current().get() - window.previous().get(), elapsed.get());
}

std::expected<std::uint64_t, SampleError> CpuTimes::all_ticks() const noexcept {
    const std::optional<std::uint64_t> sum = checked_add(busy_, idle_);
    if (!sum.has_value()) {
        return std::unexpected(SampleError::Overflow);
    }
    return *sum;
}

std::expected<Permille, SampleError> busy_permille(SamplePair<CpuTimes> window) noexcept {
    const CpuTimes previous = window.previous();
    const CpuTimes current = window.current();
    if (current.busy() < previous.busy() || current.idle() < previous.idle()) {
        return std::unexpected(SampleError::CounterWentBackwards);
    }

    const std::uint64_t busy_delta = current.busy() - previous.busy();
    const std::uint64_t idle_delta = current.idle() - previous.idle();
    const std::optional<std::uint64_t> elapsed = checked_add(busy_delta, idle_delta);
    if (!elapsed.has_value()) {
        return std::unexpected(SampleError::Overflow);
    }
    if (*elapsed == 0) {
        return std::unexpected(SampleError::NoTimeElapsed);
    }
    return share_of(busy_delta, *elapsed);
}

std::expected<ElapsedTicks, SampleError>
elapsed_per_core(SamplePair<CpuTimes> window, std::size_t cores) noexcept {
    if (cores == 0) {
        return std::unexpected(SampleError::NoCores);
    }

    const auto current = window.current().all_ticks();
    if (!current.has_value()) {
        return std::unexpected(current.error());
    }
    const auto previous = window.previous().all_ticks();
    if (!previous.has_value()) {
        return std::unexpected(previous.error());
    }
    if (*current < *previous) {
        return std::unexpected(SampleError::CounterWentBackwards);
    }
    return ElapsedTicks((*current - *previous) / static_cast<std::uint64_t>(cores));
}

std::string_view describe(CpuStatError error) noexcept {
    switch (error) {
    case CpuStatError::MissingAggregate:
        return "/proc/stat has no aggregate cpu line";
    case CpuStatError::MissingField:
        return "cpu line has too few counters";
    case CpuStatError::InvalidNumber:
        return "cpu counter is not a number";
    case CpuStatError::Overflow:
        return "cpu counters overflowed";
    }
    std::unreachable();
}

std::expected<CpuSnapshot, CpuStatError> parse_cpu_stat(std::string_view text) {
    Lines lines(text);
    const std::optional<std::string_view> first = lines.next();
    const std::optional<std::string_view> aggregate =
        first.and_then([](std::string_view line) { return strip_prefix(line, AGGREGATE_LABEL); });
    if (!aggregate.has_value() || aggregate->empty() || !is_ascii_whitespace(aggregate->front())) {
        return std::unexpected(CpuStatError::MissingAggregate);
    }
    const auto total = parse_cpu_fields(*aggregate);
    if (!total.has_value()) {
        return std::unexpected(total.error());
    }

    std::size_t cpu_lines = 0;
    Lines counter(text);
    while (const std::optional<std::string_view> line = counter.next()) {
        if (line->starts_with(AGGREGATE_LABEL)) {
            ++cpu_lines;
        }
    }
    std::vector<CpuTimes> cores;
    cores.reserve(cpu_lines > 0 ? cpu_lines - 1 : 0);

    while (const std::optional<std::string_view> line = lines.next()) {
        const auto rest = strip_prefix(*line, AGGREGATE_LABEL);
        if (!rest.has_value()) {
            break;
        }
        const auto split = rest->find_first_of(" \t");
        if (split == std::string_view::npos) {
            break;
        }
        if (!is_core_line_index(rest->substr(0, split))) {
            break;
        }
        const auto times = parse_cpu_fields(rest->substr(split + 1));
        if (!times.has_value()) {
            return std::unexpected(times.error());
        }
        cores.push_back(*times);
    }

    return CpuSnapshot(*total, std::move(cores));
}

} // namespace borba::core
