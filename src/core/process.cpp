#include "borba/core/process.hpp"

#include <array>
#include <optional>

#include "borba/core/checked.hpp"
#include "borba/core/text.hpp"

namespace borba::core {

namespace {

constexpr char RUNNING_CODE = 'R';
constexpr char SLEEPING_CODE = 'S';
constexpr char DISK_SLEEP_CODE = 'D';
constexpr char ZOMBIE_CODE = 'Z';
constexpr char STOPPED_CODE = 'T';
constexpr char TRACING_STOP_CODE = 't';
constexpr char DEAD_CODE = 'X';
constexpr char IDLE_CODE = 'I';

// Positions of the fields we read, counted after the `)` that closes `comm`;
// field 3 (`state`) of `proc_pid_stat(5)` is index 0.
constexpr std::size_t STATE_INDEX = 0;
constexpr std::size_t PARENT_PID_INDEX = 1;
constexpr std::size_t USER_TIME_INDEX = 11;
constexpr std::size_t SYSTEM_TIME_INDEX = 12;
constexpr std::size_t NICE_INDEX = 16;
constexpr std::size_t THREADS_INDEX = 17;
constexpr std::size_t START_TIME_INDEX = 19;
constexpr std::size_t RESIDENT_PAGES_INDEX = 21;

constexpr std::string_view REDACTED_COMM = "<redacted>";

using ParseResult = std::expected<ProcessSample, StatParseError>;

StatParseError missing(StatField field) {
    return stat_error::MissingField{field};
}

StatParseError invalid(StatField field) {
    return stat_error::InvalidNumber{field};
}

template <typename Number>
std::expected<Number, StatParseError> read_number(std::string_view token, StatField field) {
    const std::optional<Number> value = parse_number<Number>(token);
    if (!value.has_value()) {
        return std::unexpected(invalid(field));
    }
    return *value;
}

/// Every field the parser reads, filled as the tokens go by.
struct RawFields {
    std::optional<ProcessState> state;
    std::optional<std::uint32_t> parent;
    std::optional<std::uint64_t> user_time;
    std::optional<std::uint64_t> system_time;
    std::optional<std::int8_t> nice;
    std::optional<std::uint32_t> threads;
    std::optional<std::uint64_t> start_time;
    std::optional<std::int64_t> resident_pages;
};

std::expected<void, StatParseError> read_state(std::string_view token, RawFields& fields) {
    if (token.empty()) {
        return std::unexpected(missing(StatField::State));
    }
    const auto state = process_state_from_code(token.front());
    if (!state.has_value()) {
        return std::unexpected(stat_error::UnknownState{state.error()});
    }
    fields.state = *state;
    return {};
}

template <typename Number>
std::expected<void, StatParseError>
read_into(std::string_view token, StatField field, std::optional<Number>& slot) {
    const auto value = read_number<Number>(token, field);
    if (!value.has_value()) {
        return std::unexpected(value.error());
    }
    slot = *value;
    return {};
}

std::expected<void, StatParseError>
read_field(std::size_t index, std::string_view token, RawFields& fields) {
    switch (index) {
    case STATE_INDEX:
        return read_state(token, fields);
    case PARENT_PID_INDEX:
        return read_into(token, StatField::ParentPid, fields.parent);
    case USER_TIME_INDEX:
        return read_into(token, StatField::UserTime, fields.user_time);
    case SYSTEM_TIME_INDEX:
        return read_into(token, StatField::SystemTime, fields.system_time);
    case NICE_INDEX:
        return read_into(token, StatField::Niceness, fields.nice);
    case THREADS_INDEX:
        return read_into(token, StatField::Threads, fields.threads);
    case START_TIME_INDEX:
        return read_into(token, StatField::StartTicks, fields.start_time);
    case RESIDENT_PAGES_INDEX:
        return read_into(token, StatField::ResidentPages, fields.resident_pages);
    default:
        return {};
    }
}

std::expected<void, StatParseError> read_fields(std::string_view rest, RawFields& fields) {
    Tokens tokens(rest);
    for (std::size_t index = 0; index <= RESIDENT_PAGES_INDEX; ++index) {
        const std::optional<std::string_view> token = tokens.next();
        if (!token.has_value()) {
            break;
        }
        if (const auto read = read_field(index, *token, fields); !read.has_value()) {
            return std::unexpected(read.error());
        }
    }
    return {};
}

} // namespace

std::expected<ProcessState, UnknownStateCode> process_state_from_code(char code) noexcept {
    switch (code) {
    case RUNNING_CODE:
        return ProcessState::Running;
    case SLEEPING_CODE:
        return ProcessState::Sleeping;
    case DISK_SLEEP_CODE:
        return ProcessState::DiskSleep;
    case ZOMBIE_CODE:
        return ProcessState::Zombie;
    case STOPPED_CODE:
        return ProcessState::Stopped;
    case TRACING_STOP_CODE:
        return ProcessState::TracingStop;
    case DEAD_CODE:
        return ProcessState::Dead;
    case IDLE_CODE:
        return ProcessState::Idle;
    default:
        return std::unexpected(UnknownStateCode{code});
    }
}

char process_state_code(ProcessState state) noexcept {
    switch (state) {
    case ProcessState::Running:
        return RUNNING_CODE;
    case ProcessState::Sleeping:
        return SLEEPING_CODE;
    case ProcessState::DiskSleep:
        return DISK_SLEEP_CODE;
    case ProcessState::Zombie:
        return ZOMBIE_CODE;
    case ProcessState::Stopped:
        return STOPPED_CODE;
    case ProcessState::TracingStop:
        return TRACING_STOP_CODE;
    case ProcessState::Dead:
        return DEAD_CODE;
    case ProcessState::Idle:
        return IDLE_CODE;
    }
    std::unreachable();
}

std::string_view field_name(StatField field) noexcept {
    switch (field) {
    case StatField::Identifier:
        return "pid";
    case StatField::State:
        return "state";
    case StatField::ParentPid:
        return "ppid";
    case StatField::UserTime:
        return "utime";
    case StatField::SystemTime:
        return "stime";
    case StatField::Niceness:
        return "nice";
    case StatField::Threads:
        return "num_threads";
    case StatField::StartTicks:
        return "starttime";
    case StatField::ResidentPages:
        return "rss";
    }
    std::unreachable();
}

std::string describe(const StatParseError& error) {
    struct Describe {
        std::string operator()(const stat_error::MissingComm& /*unused*/) const {
            return "stat line has no (comm)";
        }
        std::string operator()(const stat_error::MissingField& missing_field) const {
            return "stat line is missing " + std::string(field_name(missing_field.field));
        }
        std::string operator()(const stat_error::InvalidNumber& bad_number) const {
            return "stat field " + std::string(field_name(bad_number.field)) + " is not a number";
        }
        std::string operator()(const stat_error::UnknownState& unknown) const {
            return std::string("unknown process state code: '") + unknown.state.code + "'";
        }
        std::string operator()(const stat_error::CpuTimeOverflow& /*unused*/) const {
            return "utime + stime overflowed";
        }
    };
    return std::visit(Describe{}, error);
}

std::string ProcessSample::redacted() const {
    return "ProcessSample { pid: " + std::to_string(id_.pid().get()) +
           ", start_time: " + std::to_string(id_.start_time().get()) +
           ", parent: " + std::to_string(parent_.get()) + ", comm: " + std::string(REDACTED_COMM) +
           ", state: " + process_state_code(state_) +
           ", cpu_ticks: " + std::to_string(cpu_ticks_.get()) +
           ", nice: " + std::to_string(nice_.get()) +
           ", threads: " + std::to_string(threads_.get()) +
           ", resident_pages: " + std::to_string(resident_pages_.get()) + " }";
}

ParseResult parse_process_stat(std::string_view line) {
    const auto head_and_tail = split_once(line, '(');
    if (!head_and_tail.has_value()) {
        return std::unexpected(stat_error::MissingComm{});
    }
    const auto comm_and_rest = rsplit_once(head_and_tail->second, ')');
    if (!comm_and_rest.has_value()) {
        return std::unexpected(stat_error::MissingComm{});
    }
    const std::optional<std::uint32_t> pid =
        parse_number<std::uint32_t>(trim(head_and_tail->first));
    if (!pid.has_value()) {
        return std::unexpected(invalid(StatField::Identifier));
    }

    RawFields fields;
    if (const auto read = read_fields(comm_and_rest->second, fields); !read.has_value()) {
        return std::unexpected(read.error());
    }

    if (!fields.user_time.has_value()) {
        return std::unexpected(missing(StatField::UserTime));
    }
    if (!fields.system_time.has_value()) {
        return std::unexpected(missing(StatField::SystemTime));
    }
    const std::optional<std::uint64_t> cpu_ticks =
        checked_add(*fields.user_time, *fields.system_time);
    if (!cpu_ticks.has_value()) {
        return std::unexpected(stat_error::CpuTimeOverflow{});
    }
    if (!fields.start_time.has_value()) {
        return std::unexpected(missing(StatField::StartTicks));
    }
    if (!fields.resident_pages.has_value()) {
        return std::unexpected(missing(StatField::ResidentPages));
    }
    if (!fields.parent.has_value()) {
        return std::unexpected(missing(StatField::ParentPid));
    }
    if (!fields.state.has_value()) {
        return std::unexpected(missing(StatField::State));
    }
    if (!fields.nice.has_value()) {
        return std::unexpected(missing(StatField::Niceness));
    }
    if (!fields.threads.has_value()) {
        return std::unexpected(missing(StatField::Threads));
    }

    const std::int64_t resident = *fields.resident_pages;
    return ProcessSample(
        ProcessId(Pid(*pid), StartTime(*fields.start_time)),
        Pid(*fields.parent),
        std::string(comm_and_rest->first),
        *fields.state,
        CpuTicks(*cpu_ticks),
        Nice::clamped(*fields.nice),
        ThreadCount(*fields.threads),
        Pages(resident > 0 ? static_cast<std::uint64_t>(resident) : 0));
}

} // namespace borba::core
