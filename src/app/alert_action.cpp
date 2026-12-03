#include "borba/app/alert_action.hpp"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <format>
#include <thread>

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>

#include "borba/core/text.hpp"
#include "borba/sources/error.hpp"
#include "borba/tui/widgets.hpp"

// NOLINTNEXTLINE(readability-redundant-declaration,cppcoreguidelines-avoid-non-const-global-variables)
extern char** environ;

namespace borba::app {

namespace {

constexpr std::string_view NOTIFIER = "notify-send";
constexpr std::string_view APP_NAME = "--app-name=borba-terminal";
constexpr std::string_view TITLE_PREFIX = "borba-terminal: ";
constexpr std::chrono::milliseconds POLL_EVERY{20};
constexpr const char* NULL_DEVICE = "/dev/null";
constexpr int STDIN_FD = 0;
constexpr int STDOUT_FD = 1;
constexpr int STDERR_FD = 2;

bool weighs_on_memory(tui::AlertKind kind) noexcept {
    switch (kind) {
    case tui::AlertKind::Memory:
    case tui::AlertKind::Swap:
    case tui::AlertKind::MemoryPressure:
        return true;
    case tui::AlertKind::Cpu:
    case tui::AlertKind::CpuPressure:
    case tui::AlertKind::IoPressure:
    case tui::AlertKind::Temperature:
    case tui::AlertKind::FailedUnits:
        return false;
    }
    std::unreachable();
}

std::string program_name(std::string_view command) {
    const std::string_view word = core::Tokens(command).next().value_or(command);
    const std::size_t slash = word.rfind('/');
    return std::string(slash == std::string_view::npos ? word : word.substr(slash + 1));
}

/// File actions that point the child's three standard streams at the null device.
class QuietActions {
public:
    QuietActions() {
        ::posix_spawn_file_actions_init(&actions_);
        ::posix_spawn_file_actions_addopen(&actions_, STDIN_FD, NULL_DEVICE, O_RDONLY, 0);
        ::posix_spawn_file_actions_addopen(&actions_, STDOUT_FD, NULL_DEVICE, O_WRONLY, 0);
        ::posix_spawn_file_actions_addopen(&actions_, STDERR_FD, NULL_DEVICE, O_WRONLY, 0);
    }
    QuietActions(const QuietActions&) = delete;
    QuietActions& operator=(const QuietActions&) = delete;
    QuietActions(QuietActions&&) = delete;
    QuietActions& operator=(QuietActions&&) = delete;
    ~QuietActions() {
        ::posix_spawn_file_actions_destroy(&actions_);
    }

    [[nodiscard]] const posix_spawn_file_actions_t* get() const noexcept {
        return &actions_;
    }

private:
    posix_spawn_file_actions_t actions_{};
};

std::string join_failures(const std::vector<std::string>& failures) {
    std::string text;
    for (const std::string& failure : failures) {
        if (!text.empty()) {
            text += "; ";
        }
        text += failure;
    }
    return text;
}

} // namespace

std::string expand_placeholders(std::string_view text, const Firing& firing, std::string_view top) {
    std::string expanded = core::replace_all(text, "{kind}", firing.label);
    expanded = core::replace_all(expanded, "{value}", firing.detail);
    expanded = core::replace_all(expanded, "{threshold}", firing.threshold);
    return core::replace_all(expanded, "{top}", top);
}

std::vector<std::string>
expand_command(const std::vector<std::string>& words, const Firing& firing, std::string_view top) {
    std::vector<std::string> expanded;
    expanded.reserve(words.size());
    for (const std::string& word : words) {
        expanded.push_back(expand_placeholders(word, firing, top));
    }
    return expanded;
}

std::string top_processes(const tui::Model& model, tui::AlertKind kind, std::size_t count) {
    const bool by_memory = weighs_on_memory(kind);
    std::vector<const tui::ProcessRow*> ranked;
    ranked.reserve(model.processes.size());
    for (const tui::ProcessRow& process : model.processes) {
        ranked.push_back(&process);
    }
    const std::size_t shown = std::min(count, ranked.size());
    std::ranges::partial_sort(
        ranked,
        ranked.begin() + static_cast<std::ptrdiff_t>(shown),
        [by_memory](const tui::ProcessRow* left, const tui::ProcessRow* right) {
            return by_memory ? left->memory.get() > right->memory.get()
                             : left->cpu.get() > right->cpu.get();
        });

    std::string text;
    for (std::size_t index = 0; index < shown; ++index) {
        const tui::ProcessRow& process = *ranked[index];
        if (!text.empty()) {
            text += ", ";
        }
        text += tui::safe(program_name(process.command));
        text += ' ';
        text += by_memory ? core::format_bytes(process.memory)
                          : core::format_permille(process.cpu) + '%';
    }
    return text.empty() ? std::string("no process visible") : text;
}

std::expected<void, std::string>
run_quietly(const std::vector<std::string>& words, std::chrono::milliseconds timeout) {
    if (words.empty()) {
        return std::unexpected(std::string("no command to run"));
    }
    std::vector<std::string> storage = words;
    std::vector<char*> argv;
    argv.reserve(storage.size() + 1);
    for (std::string& word : storage) {
        argv.push_back(word.data());
    }
    argv.push_back(nullptr);

    const QuietActions actions;
    pid_t child = 0;
    const int spawned =
        ::posix_spawnp(&child, argv.front(), actions.get(), nullptr, argv.data(), environ);
    if (spawned != 0) {
        return std::unexpected(
            std::format("cannot run {}: {}", words.front(), sources::IoFailure{spawned}.message()));
    }

    const auto deadline = std::chrono::steady_clock::now() + timeout;
    int status = 0;
    while (true) {
        const pid_t finished = ::waitpid(child, &status, WNOHANG);
        if (finished == child) {
            break;
        }
        if (finished < 0 && errno != EINTR) {
            return std::unexpected(std::format("{}: lost track of the process", words.front()));
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            ::kill(child, SIGKILL);
            ::waitpid(child, &status, 0);
            return std::unexpected(
                std::format(
                    "{} did not finish in {} s and was ended",
                    words.front(),
                    std::chrono::duration_cast<std::chrono::seconds>(timeout).count()));
        }
        std::this_thread::sleep_for(POLL_EVERY);
    }
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        return {};
    }
    return std::unexpected(
        WIFEXITED(status)
            ? std::format("{} exited with status {}", words.front(), WEXITSTATUS(status))
            : std::format("{} was ended by signal {}", words.front(), WTERMSIG(status)));
}

std::expected<void, std::string>
run_alert_action(const tui::AlertSettings& settings, const Firing& firing, std::string_view top) {
    std::vector<std::string> failures;
    if (settings.notify) {
        const std::vector<std::string> notification = {
            std::string(NOTIFIER),
            std::string(APP_NAME),
            std::string(TITLE_PREFIX) + firing.label + ' ' + firing.detail,
            std::format("limit {} · top: {}", firing.threshold, top),
        };
        if (const auto sent = run_quietly(notification, ACTION_TIMEOUT); !sent.has_value()) {
            failures.push_back(sent.error());
        }
    }
    if (!settings.command.empty()) {
        if (const auto ran =
                run_quietly(expand_command(settings.command, firing, top), ACTION_TIMEOUT);
            !ran.has_value()) {
            failures.push_back(ran.error());
        }
    }
    if (failures.empty()) {
        return {};
    }
    return std::unexpected(join_failures(failures));
}

} // namespace borba::app
