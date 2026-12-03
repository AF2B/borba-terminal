#include "borba/sources/schedule.hpp"

#include <cerrno>
#include <functional>
#include <limits>
#include <optional>
#include <vector>

#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>

#include "borba/core/text.hpp"
#include "borba/sources/files.hpp"
#include "borba/sources/identity.hpp"

namespace borba::sources {

namespace {

constexpr std::string_view PROC_ROOT = "/proc";
constexpr std::string_view TASK_DIR = "task";

ScheduleError from_errno(int code) {
    if (code == EPERM || code == EACCES) {
        return schedule_error::NotPermitted{};
    }
    if (code == ESRCH) {
        return schedule_error::NoSuchProcess{};
    }
    return schedule_error::Os{IoFailure{code}};
}

std::optional<pid_t> raw_pid(std::uint32_t raw) {
    if (raw == 0 || raw > static_cast<std::uint32_t>(std::numeric_limits<pid_t>::max())) {
        return std::nullopt;
    }
    return static_cast<pid_t>(raw);
}

std::expected<std::vector<std::uint32_t>, ScheduleError> thread_ids(core::Pid pid) {
    const std::string directory =
        std::string(PROC_ROOT) + '/' + std::to_string(pid.get()) + '/' + std::string(TASK_DIR);
    const auto names = list_directory(directory);
    if (!names.has_value()) {
        return std::unexpected(
            names.error().is_not_found() ? ScheduleError{schedule_error::NoSuchProcess{}}
                                         : ScheduleError{schedule_error::Os{names.error()}});
    }
    std::vector<std::uint32_t> threads;
    threads.reserve(names->size());
    for (const std::string& name : *names) {
        if (const auto thread = core::parse_number<std::uint32_t>(name)) {
            threads.push_back(*thread);
        }
    }
    return threads;
}

/// Checks the identity of `id`, then runs `apply` on each of its threads.
///
/// A thread that exits while the loop runs is skipped; any other failure stops the walk.
std::expected<void, ScheduleError> for_each_thread(
    core::ProcessId id, const std::function<std::expected<void, ScheduleError>(pid_t)>& apply) {
    const core::Pid pid = id.pid();
    const auto process = raw_pid(pid.get());
    if (!process.has_value()) {
        return std::unexpected(schedule_error::InvalidPid{pid});
    }

    const auto holder = current_identity(pid);
    if (!holder.has_value()) {
        return std::unexpected(
            holder.error().kind == IdentityFailure::Kind::Gone
                ? ScheduleError{schedule_error::NoSuchProcess{}}
                : ScheduleError{schedule_error::Os{holder.error().failure}});
    }
    if (*holder != id) {
        return std::unexpected(schedule_error::NoSuchProcess{});
    }

    const auto threads = thread_ids(pid);
    if (!threads.has_value()) {
        return std::unexpected(threads.error());
    }
    bool applied = false;
    for (const std::uint32_t thread : *threads) {
        const pid_t target = raw_pid(thread).value_or(*process);
        const auto result = apply(target);
        if (result.has_value()) {
            applied = true;
        } else if (!std::holds_alternative<schedule_error::NoSuchProcess>(result.error())) {
            return std::unexpected(result.error());
        }
    }
    if (!applied) {
        return std::unexpected(schedule_error::NoSuchProcess{});
    }
    return {};
}

} // namespace

std::string describe(const ScheduleError& error) {
    struct Describe {
        std::string operator()(const schedule_error::NotPermitted& /*unused*/) const {
            return "operation not permitted";
        }
        std::string operator()(const schedule_error::NoSuchProcess& /*unused*/) const {
            return "process already gone (ESRCH)";
        }
        std::string operator()(const schedule_error::InvalidPid& invalid) const {
            return "invalid PID " + std::to_string(invalid.pid.get());
        }
        std::string operator()(const schedule_error::NoCpuSelected& /*unused*/) const {
            return "select at least one CPU";
        }
        std::string operator()(const schedule_error::CpuOutOfRange& range) const {
            return "CPU " + std::to_string(range.cpu) + " is out of range";
        }
        std::string operator()(const schedule_error::Os& os) const {
            return os.failure.message();
        }
    };
    return std::visit(Describe{}, error);
}

std::expected<void, ScheduleError> set_nice(core::ProcessId id, core::Nice nice) {
    // Niceness is a number, not a character.
    // NOLINTNEXTLINE(bugprone-signed-char-misuse,cert-str34-c)
    const int value = nice.get();
    return for_each_thread(id, [value](pid_t thread) -> std::expected<void, ScheduleError> {
        if (::setpriority(PRIO_PROCESS, static_cast<id_t>(thread), value) != 0) {
            return std::unexpected(from_errno(errno));
        }
        return {};
    });
}

std::expected<void, ScheduleError>
set_affinity(core::ProcessId id, std::span<const std::size_t> cpus) {
    if (cpus.empty()) {
        return std::unexpected(schedule_error::NoCpuSelected{});
    }
    cpu_set_t mask;
    CPU_ZERO(&mask);
    for (const std::size_t cpu : cpus) {
        if (cpu >= MAX_CPU) {
            return std::unexpected(schedule_error::CpuOutOfRange{cpu});
        }
        CPU_SET(cpu, &mask);
    }
    return for_each_thread(id, [&mask](pid_t thread) -> std::expected<void, ScheduleError> {
        if (::sched_setaffinity(thread, sizeof(mask), &mask) != 0) {
            return std::unexpected(from_errno(errno));
        }
        return {};
    });
}

} // namespace borba::sources
