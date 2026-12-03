#include "borba/sources/pacman.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <utility>

#include "borba/core/checked.hpp"
#include "borba/core/text.hpp"
#include "borba/sources/command.hpp"
#include "borba/sources/files.hpp"

namespace borba::sources {

namespace {

constexpr std::string_view OSRELEASE = "/proc/sys/kernel/osrelease";
constexpr std::string_view KERNEL_MODULES = "/usr/lib/modules";
constexpr std::string_view CONFIG_ROOT = "/etc";
constexpr std::string_view PACKAGE_CACHE = "/var/cache/pacman/pkg";
constexpr std::string_view PROC_ROOT = "/proc";
constexpr std::string_view MAPS_FILE = "maps";
/// `pacman -Qu` and `-Qdtq` exit with 1 when the list is empty.
constexpr int EMPTY_LIST_EXIT_CODE = 1;
/// `checkupdates` exits with 2 when there is nothing to upgrade.
constexpr int CHECKUPDATES_NONE_EXIT_CODE = 2;
constexpr std::size_t MAX_CONFIG_DEPTH = 8;
/// AUR helpers that answer `-Qua` with the AUR packages that have a newer version.
constexpr std::array<std::string_view, 2> AUR_HELPERS = {"yay", "paru"};

Reading<std::vector<core::Upgrade>> parse_listing(std::string_view output, std::string source) {
    auto upgrades = core::parse_upgrades(output);
    if (!upgrades.has_value()) {
        return std::unexpected(parse_error(std::move(source), core::describe(upgrades.error())));
    }
    return std::move(*upgrades);
}

Reading<std::vector<core::Upgrade>> read_local_upgrades() {
    const auto output = run("pacman", {"-Qu"}, {EMPTY_LIST_EXIT_CODE});
    if (!output.has_value()) {
        return std::unexpected(command_failure(output.error()));
    }
    return parse_listing(*output, "pacman -Qu");
}

/// Pending repository upgrades: `checkupdates` when installed, otherwise the local database.
std::pair<Reading<std::vector<core::Upgrade>>, UpgradeSource> read_upgrades() {
    const auto output = run("checkupdates", {}, {CHECKUPDATES_NONE_EXIT_CODE});
    if (output.has_value()) {
        return {parse_listing(*output, "checkupdates"), UpgradeSource::Checkupdates};
    }
    // Not installed, or it failed (no network): the local database still answers.
    return {read_local_upgrades(), UpgradeSource::LocalDatabase};
}

/// Asks every installed AUR helper for upgrades; a helper that is not installed is left out.
std::vector<AurUpgrades> read_aur() {
    std::vector<AurUpgrades> helpers;
    for (const std::string_view helper : AUR_HELPERS) {
        const auto output = run(helper, {"-Qua"}, {EMPTY_LIST_EXIT_CODE});
        if (output.has_value()) {
            helpers.push_back(
                AurUpgrades{std::string(helper), parse_listing(*output, "AUR helper -Qua")});
            continue;
        }
        const auto* spawn = std::get_if<command_error::Spawn>(&output.error());
        if (spawn != nullptr && spawn->failure.is_not_found()) {
            continue;
        }
        helpers.push_back(
            AurUpgrades{std::string(helper), std::unexpected(command_failure(output.error()))});
    }
    return helpers;
}

Reading<std::vector<std::string>> read_orphans() {
    const auto output = run("pacman", {"-Qdtq"}, {EMPTY_LIST_EXIT_CODE});
    if (!output.has_value()) {
        return std::unexpected(command_failure(output.error()));
    }
    return core::parse_name_list(*output);
}

} // namespace

Reading<KernelStatus> kernel_status(const std::string& osrelease, const std::string& modules) {
    const auto text = read_text(osrelease);
    if (!text.has_value()) {
        return std::unexpected(io_error(osrelease, text.error()));
    }
    const std::string running(core::trim(*text));

    const auto directories = list_directory(modules);
    if (!directories.has_value()) {
        return std::unexpected(io_error(modules, directories.error()));
    }
    const std::vector<std::string_view> installed(directories->begin(), directories->end());
    return KernelStatus{running, core::reboot_recommended(running, installed)};
}

Reading<PendingConfig> scan_pending_config(const std::string& root) {
    PendingConfig found{{}, 0};
    std::vector<std::pair<std::filesystem::path, std::size_t>> stack{{root, 0}};
    bool root_checked = false;

    while (!stack.empty()) {
        const auto [directory, depth] = stack.back();
        stack.pop_back();

        std::error_code error;
        std::filesystem::directory_iterator entries(directory, error);
        if (error) {
            if (!root_checked) {
                return std::unexpected(io_error(directory.string(), IoFailure{error.value()}));
            }
            ++found.unreadable_directories;
            continue;
        }
        root_checked = true;

        for (const std::filesystem::directory_iterator end; entries != end;
             entries.increment(error)) {
            if (error) {
                ++found.unreadable_directories;
                break;
            }
            const std::filesystem::directory_entry& entry = *entries;
            std::error_code type_error;
            const bool is_directory = entry.is_directory(type_error);
            const bool is_file = !type_error && entry.is_regular_file(type_error);
            if (type_error) {
                ++found.unreadable_directories;
                continue;
            }
            if (is_directory && !entry.is_symlink() && depth < MAX_CONFIG_DEPTH) {
                stack.emplace_back(entry.path(), depth + 1);
            } else if (is_file && core::is_pending_config(entry.path().filename().string())) {
                found.files.push_back(entry.path().string());
            }
        }
    }

    std::ranges::sort(found.files);
    return found;
}

Reading<core::Bytes> cache_size(const std::string& cache) {
    std::error_code error;
    std::filesystem::directory_iterator entries(cache, error);
    if (error) {
        if (error == std::errc::no_such_file_or_directory) {
            return core::Bytes(0);
        }
        return std::unexpected(io_error(cache, IoFailure{error.value()}));
    }

    std::uint64_t total = 0;
    for (const std::filesystem::directory_iterator end; entries != end; entries.increment(error)) {
        if (error) {
            break;
        }
        std::error_code entry_error;
        if (entries->is_regular_file(entry_error) && !entry_error) {
            const std::uintmax_t size = entries->file_size(entry_error);
            if (!entry_error) {
                total = core::saturating_add(total, size);
            }
        }
    }
    return core::Bytes(total);
}

StaleScan scan_stale(const std::string& proc_root, std::span<const ProcessName> processes) {
    StaleScan scan{{}, 0};
    for (const ProcessName& process : processes) {
        const auto maps = read_text(
            proc_root + '/' + std::to_string(process.pid.get()) + '/' + std::string(MAPS_FILE));
        if (!maps.has_value()) {
            ++scan.unreadable;
            continue;
        }
        for (const std::string_view library : core::deleted_libraries(*maps)) {
            scan.findings.push_back(StaleProcess{process.pid, process.comm, std::string(library)});
        }
    }
    return scan;
}

PacmanReport collect_pacman_report(std::span<const ProcessName> processes) {
    auto [upgrades, source] = read_upgrades();
    return PacmanReport{
        .upgrades = std::move(upgrades),
        .upgrade_source = source,
        .snapshot_tool = installed_snapshot_tool(),
        .aur = read_aur(),
        .orphans = read_orphans(),
        .kernel = kernel_status(std::string(OSRELEASE), std::string(KERNEL_MODULES)),
        .pending_config = scan_pending_config(std::string(CONFIG_ROOT)),
        .cache_size = cache_size(std::string(PACKAGE_CACHE)),
        .stale = scan_stale(std::string(PROC_ROOT), processes),
    };
}

} // namespace borba::sources
