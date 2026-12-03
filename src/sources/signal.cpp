#include "borba/sources/signal.hpp"

#include <cerrno>
#include <csignal>
#include <limits>
#include <utility>

#include <sys/syscall.h>
#include <unistd.h>

#include "borba/sources/identity.hpp"

namespace borba::sources {

namespace {

/// Closes the pidfd when it goes out of scope.
class PidFd {
public:
    explicit PidFd(int value) noexcept
        : value_(value) {}
    PidFd(const PidFd&) = delete;
    PidFd& operator=(const PidFd&) = delete;
    PidFd(PidFd&&) = delete;
    PidFd& operator=(PidFd&&) = delete;
    ~PidFd() {
        if (value_ >= 0) {
            ::close(value_);
        }
    }

    [[nodiscard]] int get() const noexcept {
        return value_;
    }

private:
    int value_;
};

int raw_signal(Signal signal) noexcept {
    switch (signal) {
    case Signal::Terminate:
        return SIGTERM;
    case Signal::Hangup:
        return SIGHUP;
    case Signal::Kill:
        return SIGKILL;
    }
    std::unreachable();
}

SignalError from_errno(int code) {
    if (code == EPERM) {
        return signal_error::NotPermitted{};
    }
    if (code == ESRCH) {
        return signal_error::NoSuchProcess{};
    }
    return signal_error::Os{IoFailure{code}};
}

} // namespace

std::string_view signal_name(Signal signal) noexcept {
    switch (signal) {
    case Signal::Terminate:
        return "SIGTERM";
    case Signal::Hangup:
        return "SIGHUP";
    case Signal::Kill:
        return "SIGKILL";
    }
    std::unreachable();
}

std::string describe(const SignalError& error) {
    struct Describe {
        std::string operator()(const signal_error::NotPermitted& /*unused*/) const {
            return "operation not permitted (EPERM)";
        }
        std::string operator()(const signal_error::NoSuchProcess& /*unused*/) const {
            return "process already gone (ESRCH)";
        }
        std::string operator()(const signal_error::InvalidPid& invalid) const {
            return "invalid PID " + std::to_string(invalid.pid.get());
        }
        std::string operator()(const signal_error::Os& os) const {
            return os.failure.message();
        }
    };
    return std::visit(Describe{}, error);
}

std::expected<void, SignalError> send_signal(core::ProcessId id, Signal signal) {
    const core::Pid pid = id.pid();
    if (pid.get() == 0 ||
        pid.get() > static_cast<std::uint32_t>(std::numeric_limits<pid_t>::max())) {
        return std::unexpected(signal_error::InvalidPid{pid});
    }

    // NOLINTBEGIN(cppcoreguidelines-pro-type-vararg): `syscall` is the only entry to pidfds here.
    const long opened = ::syscall(
        SYS_pidfd_open,
        static_cast<pid_t>(pid.get()),
        0); // NOLINT(cppcoreguidelines-pro-type-vararg)
    if (opened < 0) {
        return std::unexpected(from_errno(errno));
    }
    const PidFd pidfd(static_cast<int>(opened));

    const auto holder = current_identity(pid);
    if (!holder.has_value()) {
        return std::unexpected(
            holder.error().kind == IdentityFailure::Kind::Gone
                ? SignalError{signal_error::NoSuchProcess{}}
                : SignalError{signal_error::Os{holder.error().failure}});
    }
    if (*holder != id) {
        return std::unexpected(signal_error::NoSuchProcess{});
    }

    const long sent =
        ::syscall(SYS_pidfd_send_signal, pidfd.get(), raw_signal(signal), nullptr, 0U);
    // NOLINTEND(cppcoreguidelines-pro-type-vararg) // NOLINT(cppcoreguidelines-pro-type-vararg)
    if (sent < 0) {
        return std::unexpected(from_errno(errno));
    }
    return {};
}

} // namespace borba::sources
