/// Temporary directories for tests that need a fake procfs, database or config tree.

#pragma once

#include <array>
#include <atomic>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ; // NOLINT(readability-redundant-declaration)

namespace borba::sources::testing {

/// A directory under the system temp dir, removed with everything in it when it goes out of scope.
class TempTree {
public:
    TempTree() {
        static std::atomic<int> next{0};
        root_ = std::filesystem::temp_directory_path() /
                ("borba-test-" + std::to_string(::getpid()) + "-" + std::to_string(next++));
        std::filesystem::remove_all(root_);
        std::filesystem::create_directories(root_);
    }
    TempTree(const TempTree&) = delete;
    TempTree& operator=(const TempTree&) = delete;
    TempTree(TempTree&&) = delete;
    TempTree& operator=(TempTree&&) = delete;
    ~TempTree() {
        std::error_code ignored;
        std::filesystem::remove_all(root_, ignored);
    }

    [[nodiscard]] const std::filesystem::path& root() const noexcept {
        return root_;
    }

    /// Writes `contents` to `relative`, creating the directories above it.
    void write(const std::filesystem::path& relative, std::string_view contents) const {
        const std::filesystem::path target = root_ / relative;
        std::filesystem::create_directories(target.parent_path());
        std::ofstream file(target, std::ios::binary);
        file << contents;
    }

    /// Creates an empty directory.
    void directory(const std::filesystem::path& relative) const {
        std::filesystem::create_directories(root_ / relative);
    }

private:
    std::filesystem::path root_;
};

/// A `sleep 30` child process, killed and reaped when it goes out of scope.
class SleepingChild {
public:
    SleepingChild() {
        std::array<char, 6> program{"sleep"};
        std::array<char, 3> seconds{"30"};
        std::array<char*, 3> argv = {program.data(), seconds.data(), nullptr};
        ::posix_spawnp(&pid_, "sleep", nullptr, nullptr, argv.data(), environ);
    }
    SleepingChild(const SleepingChild&) = delete;
    SleepingChild& operator=(const SleepingChild&) = delete;
    SleepingChild(SleepingChild&&) = delete;
    SleepingChild& operator=(SleepingChild&&) = delete;
    ~SleepingChild() {
        stop();
    }

    [[nodiscard]] pid_t pid() const noexcept {
        return pid_;
    }

    /// Ends the child and waits for it; returns the wait status.
    int stop() {
        if (pid_ <= 0) {
            return status_;
        }
        ::kill(pid_, SIGKILL);
        ::waitpid(pid_, &status_, 0);
        pid_ = -1;
        return status_;
    }

    /// Waits for the child to end by itself, returning the wait status.
    int wait() {
        ::waitpid(pid_, &status_, 0);
        pid_ = -1;
        return status_;
    }

    [[nodiscard]] bool alive() const noexcept {
        return pid_ > 0 && ::kill(pid_, 0) == 0;
    }

private:
    pid_t pid_ = -1;
    int status_ = 0;
};

} // namespace borba::sources::testing
