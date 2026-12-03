#include "borba/sources/command.hpp"

#include <array>
#include <cerrno>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include "borba/core/text.hpp"

extern char** environ; // NOLINT(readability-redundant-declaration)

namespace borba::sources {

namespace {

constexpr std::size_t STDERR_CONTEXT_CHARS = 200;
constexpr std::size_t STDERR_LIMIT_BYTES = 64 * 1'024;
constexpr std::size_t READ_CHUNK = 16 * 1'024;
constexpr int POLL_FOREVER = -1;
constexpr std::string_view NULL_DEVICE = "/dev/null";
constexpr std::size_t PIPE_ENDS = 2;
constexpr std::size_t READ_END = 0;
constexpr std::size_t WRITE_END = 1;
constexpr int STDIN_FD = 0;
constexpr int STDOUT_FD = 1;
constexpr int STDERR_FD = 2;

/// Closes a file descriptor when it goes out of scope.
class Pipe {
public:
    Pipe() = default;
    Pipe(const Pipe&) = delete;
    Pipe& operator=(const Pipe&) = delete;
    Pipe(Pipe&&) = delete;
    Pipe& operator=(Pipe&&) = delete;
    ~Pipe() {
        close_end(READ_END);
        close_end(WRITE_END);
    }

    [[nodiscard]] bool open() {
        return ::pipe2(ends_.data(), O_CLOEXEC) == 0;
    }
    [[nodiscard]] int read_end() const noexcept {
        return ends_[READ_END];
    }
    [[nodiscard]] int write_end() const noexcept {
        return ends_[WRITE_END];
    }

    void close_write_end() noexcept {
        close_end(WRITE_END);
    }
    void close_read_end() noexcept {
        close_end(READ_END);
    }

private:
    void close_end(std::size_t end) noexcept {
        if (ends_[end] >= 0) {
            ::close(ends_[end]);
            ends_[end] = -1;
        }
    }

    std::array<int, PIPE_ENDS> ends_{-1, -1};
};

/// File actions of the child: null stdin, and both output streams redirected to the pipes.
class FileActions {
public:
    FileActions() {
        ::posix_spawn_file_actions_init(&actions_);
    }
    FileActions(const FileActions&) = delete;
    FileActions& operator=(const FileActions&) = delete;
    FileActions(FileActions&&) = delete;
    FileActions& operator=(FileActions&&) = delete;
    ~FileActions() {
        ::posix_spawn_file_actions_destroy(&actions_);
    }

    [[nodiscard]] bool redirect(const Pipe& output, const Pipe& error) {
        const std::string null_device(NULL_DEVICE);
        return ::posix_spawn_file_actions_addopen(
                   &actions_, STDIN_FD, null_device.c_str(), O_RDONLY, 0) == 0 &&
               ::posix_spawn_file_actions_adddup2(&actions_, output.write_end(), STDOUT_FD) == 0 &&
               ::posix_spawn_file_actions_adddup2(&actions_, error.write_end(), STDERR_FD) == 0;
    }

    [[nodiscard]] const posix_spawn_file_actions_t* get() const noexcept {
        return &actions_;
    }

private:
    posix_spawn_file_actions_t actions_{};
};

/// Reads both pipes until each reaches end of file, keeping at most `error_limit` stderr bytes.
void drain(Pipe& output, Pipe& error, std::string& standard_output, std::string& standard_error) {
    std::array<pollfd, PIPE_ENDS> watched = {
        {{output.read_end(), POLLIN, 0}, {error.read_end(), POLLIN, 0}}};
    std::array<char, READ_CHUNK> chunk{};
    std::size_t open_streams = PIPE_ENDS;

    while (open_streams > 0) {
        if (::poll(watched.data(), watched.size(), POLL_FOREVER) < 0) {
            if (errno == EINTR) {
                continue;
            }
            return;
        }
        for (std::size_t index = 0; index < watched.size(); ++index) {
            pollfd& stream = watched[index];
            if (stream.fd < 0 || (stream.revents & (POLLIN | POLLHUP | POLLERR)) == 0) {
                continue;
            }
            const ssize_t received = ::read(stream.fd, chunk.data(), chunk.size());
            if (received < 0 && errno == EINTR) {
                continue;
            }
            if (received <= 0) {
                stream.fd = -1;
                --open_streams;
                continue;
            }
            const auto size = static_cast<std::size_t>(received);
            if (index == 0) {
                standard_output.append(chunk.data(), size);
            } else if (standard_error.size() < STDERR_LIMIT_BYTES) {
                standard_error.append(chunk.data(), size);
            }
        }
    }
}

std::string first_line_of(std::string_view bytes) {
    const std::string text = core::lossy_utf8(bytes);
    const std::string_view line = core::Lines(text).next().value_or(std::string_view{});

    std::string shown;
    std::size_t position = 0;
    for (std::size_t chars = 0; chars < STDERR_CONTEXT_CHARS && position < line.size(); ++chars) {
        const core::DecodedChar next = core::decode_utf8(line, position);
        shown.append(line.substr(position, next.length));
        position += next.length;
    }
    return shown;
}

bool is_accepted(int status, std::span<const int> accepted_empty_codes) {
    if (!WIFEXITED(status)) {
        return false;
    }
    const int code = WEXITSTATUS(status);
    return std::ranges::find(accepted_empty_codes, code) != accepted_empty_codes.end();
}

} // namespace

std::expected<std::string, CommandError>
run(std::string_view program,
    std::span<const std::string_view> arguments,
    std::span<const int> accepted_empty_codes) {
    const std::string name(program);
    const auto spawn_failure = [&name](int code) {
        return std::unexpected(CommandError{command_error::Spawn{name, IoFailure{code}}});
    };

    Pipe output;
    Pipe error;
    FileActions actions;
    if (!output.open() || !error.open()) {
        return spawn_failure(errno);
    }
    if (!actions.redirect(output, error)) {
        return spawn_failure(ENOMEM);
    }

    std::vector<std::string> storage;
    storage.reserve(arguments.size() + 1);
    storage.push_back(name);
    for (const std::string_view argument : arguments) {
        storage.emplace_back(argument);
    }
    std::vector<char*> argv;
    argv.reserve(storage.size() + 1);
    for (std::string& item : storage) {
        argv.push_back(item.data());
    }
    argv.push_back(nullptr);

    pid_t child = 0;
    const int spawned =
        ::posix_spawnp(&child, name.c_str(), actions.get(), nullptr, argv.data(), environ);
    if (spawned != 0) {
        return spawn_failure(spawned);
    }
    output.close_write_end();
    error.close_write_end();

    std::string standard_output;
    std::string standard_error;
    drain(output, error, standard_output, standard_error);
    output.close_read_end();
    error.close_read_end();

    int status = 0;
    while (::waitpid(child, &status, 0) < 0) {
        if (errno != EINTR) {
            return spawn_failure(errno);
        }
    }

    const bool empty_result =
        core::trim(standard_output).empty() && is_accepted(status, accepted_empty_codes);
    if ((WIFEXITED(status) && WEXITSTATUS(status) == 0) || empty_result) {
        return core::lossy_utf8(standard_output);
    }
    return std::unexpected(
        CommandError{command_error::Failed{
            .program = name,
            .code = WIFEXITED(status) ? std::optional<int>(WEXITSTATUS(status)) : std::nullopt,
            .stderr_line = first_line_of(standard_error),
        }});
}

std::expected<std::string, CommandError>
run(std::string_view program,
    std::initializer_list<std::string_view> arguments,
    std::initializer_list<int> accepted_empty_codes) {
    const std::vector<std::string_view> argument_list(arguments);
    const std::vector<int> codes(accepted_empty_codes);
    return run(
        program, std::span<const std::string_view>(argument_list), std::span<const int>(codes));
}

} // namespace borba::sources
