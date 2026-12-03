#include "borba/sources/diagnostics.hpp"

#include <utility>

#include "borba/sources/command.hpp"

namespace borba::sources {

std::string_view journal_priority(JournalLevel level) noexcept {
    switch (level) {
    case JournalLevel::Errors:
        return "err";
    case JournalLevel::Warnings:
        return "warning..warning";
    }
    std::unreachable();
}

std::expected<std::string, CommandError> startup_summary() {
    return run("systemd-analyze", {"time", "--no-pager"});
}

std::expected<core::StartupBlame, CommandError> startup_blame() {
    return run("systemd-analyze", {"blame", "--no-pager"}).transform([](const std::string& text) {
        return core::parse_startup_blame(text);
    });
}

std::expected<std::string, CommandError> system_journal(JournalLevel level, std::uint16_t lines) {
    const std::string count = std::to_string(lines);
    return run(
        "journalctl",
        {"--boot",
         "--priority",
         journal_priority(level),
         "--lines",
         count,
         "--no-pager",
         "--output",
         "short"});
}

} // namespace borba::sources
