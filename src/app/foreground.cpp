#include "borba/app/foreground.hpp"

#include <cerrno>
#include <format>
#include <string_view>
#include <vector>

#include <spawn.h>
#include <sys/wait.h>

// NOLINTNEXTLINE(readability-redundant-declaration,cppcoreguidelines-avoid-non-const-global-variables)
extern char** environ;

namespace borba::app {

namespace {

std::string describe_status(int status) {
    if (WIFEXITED(status)) {
        return std::format("exit status {}", WEXITSTATUS(status));
    }
    if (WIFSIGNALED(status)) {
        return std::format("signal {}", WTERMSIG(status));
    }
    return std::format("status {}", status);
}

} // namespace

std::expected<ForegroundResult, sources::IoFailure>
run_foreground(const sources::UpdateCommand& command) {
    const std::string program(command.program());
    std::vector<std::string> storage;
    storage.reserve(command.arguments().size() + 1);
    storage.push_back(program);
    storage.insert(storage.end(), command.arguments().begin(), command.arguments().end());
    std::vector<char*> argv;
    argv.reserve(storage.size() + 1);
    for (std::string& item : storage) {
        argv.push_back(item.data());
    }
    argv.push_back(nullptr);

    pid_t child = 0;
    const int spawned =
        ::posix_spawnp(&child, program.c_str(), nullptr, nullptr, argv.data(), environ);
    if (spawned != 0) {
        return std::unexpected(sources::IoFailure{spawned});
    }
    int status = 0;
    while (::waitpid(child, &status, 0) < 0) {
        if (errno != EINTR) {
            return std::unexpected(sources::IoFailure{errno});
        }
    }
    return ForegroundResult{WIFEXITED(status) && WEXITSTATUS(status) == 0, describe_status(status)};
}

} // namespace borba::app
