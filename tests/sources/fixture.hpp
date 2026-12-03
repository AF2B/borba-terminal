/// Temporary directories for tests that need a fake procfs, database or config tree.

#pragma once

#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#include <unistd.h>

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

} // namespace borba::sources::testing
