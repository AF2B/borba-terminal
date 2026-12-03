/// Borba terminal: a native Linux task manager for the terminal, made for Arch.

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <unistd.h>

#include "borba/app/cli.hpp"
#include "borba/app/commands.hpp"
#include "borba/app/run.hpp"

namespace {

std::optional<std::string> variable(const char* name) {
    // NOLINTNEXTLINE(concurrency-mt-unsafe): read once, before any thread exists.
    const char* value = std::getenv(name);
    return value == nullptr ? std::nullopt : std::optional<std::string>(value);
}

/// Leaves without running static destructors: background threads may still be finishing a read,
/// and the person is waiting for the prompt to come back.
[[noreturn]] void leave(int code) {
    std::cout.flush();
    std::cerr.flush();
    std::quick_exit(code);
}

} // namespace

int main(int argc, char** argv) {
    const std::span<char*> raw(argv, static_cast<std::size_t>(std::max(argc, 0)));
    std::vector<std::string_view> arguments;
    arguments.reserve(raw.size());
    for (const char* argument : raw.subspan(std::min<std::size_t>(1, raw.size()))) {
        arguments.emplace_back(argument);
    }
    const auto cli = borba::app::parse_cli(arguments);
    if (!cli.has_value()) {
        std::cout << cli.error().output;
        std::cerr << cli.error().error;
        return cli.error().code;
    }

    const borba::app::Environment environment{
        variable("XDG_CONFIG_HOME"), variable("XDG_STATE_HOME"), variable("HOME")};
    const borba::app::InteractiveRunner interactive{
        .stdout_is_terminal = ::isatty(STDOUT_FILENO) != 0,
        .live = borba::app::run_live,
        .replay = borba::app::run_replay,
    };
    const int code = borba::app::run_command(*cli, environment, std::cout, std::cerr, interactive);
    leave(code);
}
