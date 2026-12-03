#include "borba/sources/error.hpp"

#include <cerrno>
#include <cstring>
#include <utility>

namespace borba::sources {

namespace {

constexpr int ESRCH_CODE = ESRCH;

std::string quoted(const std::string& text) {
    return '"' + text + '"';
}

struct CommandDescriber {
    std::string operator()(const command_error::Spawn& error) const {
        return "cannot run " + error.program + ": " + error.failure.message();
    }
    std::string operator()(const command_error::Failed& error) const {
        if (error.code.has_value()) {
            return error.program + " exited with " + std::to_string(*error.code) + ": " +
                   error.stderr_line;
        }
        return error.program + " was killed: " + error.stderr_line;
    }
    std::string operator()(const command_error::InvalidUnitName& error) const {
        return "invalid unit name: " + quoted(error.name);
    }
    std::string operator()(const command_error::InvalidContainer& error) const {
        return "invalid container: " + quoted(error.name);
    }
    std::string operator()(const command_error::UnknownRuntime& error) const {
        return "unknown container runtime: " + quoted(error.name);
    }
    std::string operator()(const command_error::InvalidConfigFile& error) const {
        return "not a .pacnew file under /etc: " + quoted(error.path);
    }
};

struct SourceDescriber {
    std::string operator()(const source_error::Io& error) const {
        return "cannot read " + error.path + ": " + error.failure.message();
    }
    std::string operator()(const source_error::CpuStat& error) const {
        return "invalid /proc/stat: " + std::string(core::describe(error.error));
    }
    std::string operator()(const source_error::Parse& error) const {
        return "invalid " + error.path + ": " + error.reason;
    }
    std::string operator()(const source_error::PageSize& /*unused*/) const {
        return "page size cannot be zero";
    }
    std::string operator()(const source_error::Command& error) const {
        return describe(error.error);
    }
    std::string operator()(const source_error::ProcessGone& error) const {
        return "process " + std::to_string(error.pid.get()) + " is gone";
    }
};

} // namespace

bool IoFailure::is_not_found() const noexcept {
    return code == ENOENT;
}

bool IoFailure::is_vanished() const noexcept {
    return code == ENOENT || code == ESRCH_CODE;
}

std::string IoFailure::message() const {
    // strerror's buffer is shared; copy it out right away.
    return std::string(std::strerror(code)) + " (os error " + std::to_string(code) +
           ")"; // NOLINT(concurrency-mt-unsafe)
}

std::string describe(const CommandError& error) {
    return std::visit(CommandDescriber{}, error);
}

std::string describe(const SourceError& error) {
    return std::visit(SourceDescriber{}, error);
}

SourceError io_error(std::string path, IoFailure failure) {
    return source_error::Io{std::move(path), failure};
}

SourceError parse_error(std::string path, std::string reason) {
    return source_error::Parse{std::move(path), std::move(reason)};
}

SourceError command_failure(CommandError error) {
    return source_error::Command{std::move(error)};
}

} // namespace borba::sources
