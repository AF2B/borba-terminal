/// @file
/// Friendly application names, taken from the `.desktop` files that menus and launchers use.

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace borba::core {

/// What a `.desktop` file says about an application.
struct DesktopEntry {
    std::string id;       ///< file name without `.desktop` (`brave-browser`)
    std::string name;     ///< the name a menu shows (`Brave`)
    std::string program;  ///< the program `Exec=` starts (`brave`), empty when it is a wrapper
    std::string wm_class; ///< `StartupWMClass=`, empty when absent

    [[nodiscard]] bool operator==(const DesktopEntry&) const noexcept = default;
};

/// Reads one `.desktop` file.
///
/// Only the `[Desktop Entry]` group counts. Entries that are hidden (`NoDisplay=true`,
/// `Hidden=true`), that are not applications or that have no `Name=` are skipped, because they
/// are not what a person calls the program. The name is the unlocalized `Name=`.
///
/// @param id the file name without `.desktop`
/// @param text the contents of the file
/// @return the entry, or `std::nullopt` when the file does not describe a visible application
[[nodiscard]] std::optional<DesktopEntry>
parse_desktop_entry(std::string_view id, std::string_view text);

/// The application id a systemd unit stands for, when a launcher started it.
///
/// Desktops start applications in units named `app-<id>@<hash>.service` or
/// `app-<id>-<number>.scope`. The id is what is left of `<id>` once the systemd escapes are
/// decoded.
///
/// @param unit the unit as it appears in the process's cgroup (`app-brave\x2dbrowser@35c….service`)
/// @return the ids to try, most specific first (`brave-browser`), or nothing when the unit was
///         not started by a launcher
[[nodiscard]] std::vector<std::string> app_ids_of_unit(std::string_view unit);

/// Looks up the friendly name of a running program.
class AppCatalog {
public:
    /// An empty catalog: every lookup fails.
    AppCatalog() = default;

    /// A catalog of entries; when two entries share an id, a program or a window class, the first
    /// one wins, so the caller lists the entries in order of precedence.
    ///
    /// @param entries the applications, most important first
    explicit AppCatalog(std::vector<DesktopEntry> entries);

    /// The friendly name of a process.
    ///
    /// The program the process runs is tried first, because a program started from a terminal
    /// lives in the terminal's unit. The unit that a launcher made for it is tried next, which
    /// also names helper processes whose program is not in any menu (a browser's crash handler).
    ///
    /// @param program the executable's file name (`brave`), empty when unknown
    /// @param unit the process's systemd unit, or empty
    /// @return the name, or `std::nullopt` when nothing matches
    [[nodiscard]] std::optional<std::string>
    name_of(std::string_view program, std::string_view unit) const;

    /// How many applications are known.
    [[nodiscard]] std::size_t size() const noexcept {
        return entries_.size();
    }

private:
    std::vector<DesktopEntry> entries_;
    std::unordered_map<std::string, std::size_t> by_id_;
    std::unordered_map<std::string, std::size_t> by_program_;
    std::unordered_map<std::string, std::size_t> by_wm_class_;
};

} // namespace borba::core
