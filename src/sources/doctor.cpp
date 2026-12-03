#include "borba/sources/doctor.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <utility>

#include "borba/core/text.hpp"
#include "borba/sources/command.hpp"
#include "borba/sources/files.hpp"

namespace borba::sources {

namespace {

constexpr std::string_view NEWS_URL = "https://archlinux.org/feeds/news/";
constexpr std::string_view NEWS_TIMEOUT_SECONDS = "10";
constexpr std::string_view PACMAN_LOG = "/var/log/pacman.log";
constexpr std::string_view PACKAGE_CACHE = "/var/cache/pacman/pkg";
constexpr std::string_view ROOT = "/";
constexpr std::string_view PACNEW_SUFFIX = ".pacnew";
constexpr std::string_view CONFIG_ROOT = "/etc/";
/// `diff` exits with 1 when the files differ, which is the interesting case.
constexpr int DIFF_DIFFERENT_EXIT_CODE = 1;

bool is_executable_file(const std::filesystem::path& path) {
    std::error_code error;
    const std::filesystem::file_status status = std::filesystem::status(path, error);
    if (error || !std::filesystem::is_regular_file(status)) {
        return false;
    }
    using std::filesystem::perms;
    return (status.permissions() & (perms::owner_exec | perms::group_exec | perms::others_exec)) !=
           perms::none;
}

bool is_in_path(std::string_view program, std::string_view path_variable) {
    while (!path_variable.empty()) {
        const std::size_t end = path_variable.find(':');
        const std::string_view directory = path_variable.substr(0, end);
        path_variable =
            end == std::string_view::npos ? std::string_view{} : path_variable.substr(end + 1);
        if (directory.empty()) {
            continue;
        }
        if (is_executable_file(std::filesystem::path(directory) / program)) {
            return true;
        }
    }
    return false;
}

Reading<Headroom> measure(std::string_view path) {
    const auto space = filesystem_space(path);
    if (!space.has_value()) {
        return std::unexpected(io_error(std::string(path), space.error()));
    }
    return Headroom(path, core::Bytes(space->available_bytes), core::Bytes(space->total_bytes));
}

} // namespace

std::string_view snapshot_tool_program(SnapshotTool tool) noexcept {
    switch (tool) {
    case SnapshotTool::Snapper:
        return "snapper";
    case SnapshotTool::Timeshift:
        return "timeshift";
    }
    std::unreachable();
}

std::optional<SnapshotTool> snapshot_tool_from_program(std::string_view name) noexcept {
    for (const SnapshotTool tool : ALL_SNAPSHOT_TOOLS) {
        if (snapshot_tool_program(tool) == name) {
            return tool;
        }
    }
    return std::nullopt;
}

std::optional<SnapshotTool> find_snapshot_tool(std::string_view path_variable) {
    for (const SnapshotTool tool : ALL_SNAPSHOT_TOOLS) {
        if (is_in_path(snapshot_tool_program(tool), path_variable)) {
            return tool;
        }
    }
    return std::nullopt;
}

std::optional<SnapshotTool> installed_snapshot_tool() {
    const char* const path = std::getenv("PATH"); // NOLINT(concurrency-mt-unsafe)
    return find_snapshot_tool(path == nullptr ? std::string_view{} : std::string_view(path));
}

std::expected<core::NewsFeed, CommandError> fetch_news() {
    return run("curl",
               {"--fail", "--silent", "--show-error", "--max-time", NEWS_TIMEOUT_SECONDS, NEWS_URL})
        .transform([](const std::string& text) { return core::parse_news_feed(text); });
}

Reading<std::optional<std::uint64_t>> last_upgrade_time() {
    const std::string path(PACMAN_LOG);
    const auto log = read_text(path);
    if (!log.has_value()) {
        return std::unexpected(io_error(path, log.error()));
    }
    return core::last_full_upgrade(*log);
}

std::vector<Reading<Headroom>> disk_headroom() {
    std::vector<Reading<Headroom>> measurements;
    measurements.push_back(measure(ROOT));
    measurements.push_back(measure(PACKAGE_CACHE));
    return measurements;
}

std::optional<std::string_view> pacnew_original(std::string_view pacnew) noexcept {
    const auto original = core::strip_suffix(pacnew, PACNEW_SUFFIX);
    if (!original.has_value()) {
        return std::nullopt;
    }
    const bool has_parent_step = [&pacnew] {
        std::string_view rest = pacnew;
        while (!rest.empty()) {
            const std::size_t slash = rest.find('/');
            if (rest.substr(0, slash) == "..") {
                return true;
            }
            rest = slash == std::string_view::npos ? std::string_view{} : rest.substr(slash + 1);
        }
        return false;
    }();
    const bool is_safe = pacnew.starts_with(CONFIG_ROOT) && !original->empty() &&
                         !has_parent_step && !pacnew.contains('\0');
    return is_safe ? original : std::nullopt;
}

std::expected<std::string, CommandError> pacnew_diff(std::string_view pacnew) {
    const auto original = pacnew_original(pacnew);
    if (!original.has_value()) {
        return std::unexpected(command_error::InvalidConfigFile{std::string(pacnew)});
    }
    return run("diff", {"--unified", "--", *original, pacnew}, {DIFF_DIFFERENT_EXIT_CODE});
}

} // namespace borba::sources
