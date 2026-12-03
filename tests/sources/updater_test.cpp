#include <catch2/catch_test_macros.hpp>

#include "borba/sources/updater.hpp"

namespace borba::sources {
namespace {

std::vector<std::string> packages(std::initializer_list<std::string_view> names) {
    return {names.begin(), names.end()};
}

std::vector<std::string> texts(const UpdateRequest& request) {
    const auto commands = update_commands(request);
    REQUIRE(commands.has_value());
    std::vector<std::string> shown;
    for (const UpdateCommand& command : *commands) {
        shown.push_back(command.to_string());
    }
    return shown;
}

UpdateError error_of(const UpdateRequest& request) {
    const auto commands = update_commands(request);
    REQUIRE_FALSE(commands.has_value());
    return commands.error();
}

TEST_CASE("updater: repositories are always a full system upgrade") {
    CHECK(texts(update_request::Repositories{}) == std::vector<std::string>{"sudo pacman -Syu"});
    const auto commands = update_commands(update_request::Repositories{});
    REQUIRE(commands.has_value());
    CHECK(commands->at(0).program() == "sudo");
    CHECK(commands->at(0).arguments() == std::vector<std::string>{"pacman", "-Syu"});
}

TEST_CASE("updater: aur helpers upgrade everything or the chosen packages") {
    CHECK(texts(update_request::AurAll{"paru"}) == std::vector<std::string>{"paru -Sua"});
    CHECK(
        texts(
            update_request::AurPackages{
                "yay", packages({"clojure-lsp-bin", "yay", "gcc13-libs"})}) ==
        std::vector<std::string>{"yay -S clojure-lsp-bin yay gcc13-libs"});
}

TEST_CASE("updater: a snapshot comes before the upgrade and each tool has its own command") {
    CHECK(
        texts(update_request::RepositoriesAfterSnapshot{"snapper"}) ==
        std::vector<std::string>{
            "sudo snapper create --description borbaterminal: before update", "sudo pacman -Syu"});
    CHECK(
        texts(update_request::Snapshot{"timeshift"}) ==
        std::vector<std::string>{
            "sudo timeshift --create --comments borbaterminal: before update --tags D"});
}

TEST_CASE("updater: only known snapshot tools are run") {
    for (const std::string_view tool : {"btrfs", "sh", "", "snapper ", "/usr/bin/snapper"}) {
        INFO(tool);
        CHECK(
            error_of(update_request::Snapshot{std::string(tool)}) ==
            UpdateError{update_error::UnknownSnapshotTool{std::string(tool)}});
    }
}

TEST_CASE("updater: config merging and service restarts are plain commands") {
    CHECK(texts(update_request::MergeConfigs{}) == std::vector<std::string>{"sudo pacdiff"});
    CHECK(
        texts(update_request::RestartUnits{packages({"sshd.service", "user@1000.service"})}) ==
        std::vector<std::string>{"sudo systemctl restart sshd.service user@1000.service"});
}

TEST_CASE("updater: unit names are validated and an empty choice is refused") {
    for (const std::string_view bad : {"--now", "a b", "x;rm", "", "-f"}) {
        INFO(bad);
        CHECK(
            error_of(update_request::RestartUnits{packages({"ok.service", bad})}) ==
            UpdateError{update_error::InvalidUnit{std::string(bad)}});
    }
    CHECK(error_of(update_request::RestartUnits{{}}) == UpdateError{update_error::NoUnits{}});
}

TEST_CASE("updater: only known helpers are run") {
    for (const std::string_view helper : {"pikaur", "sh", "rm", "", "yay ", "/usr/bin/yay"}) {
        INFO(helper);
        CHECK(
            error_of(update_request::AurAll{std::string(helper)}) ==
            UpdateError{update_error::UnknownHelper{std::string(helper)}});
    }
}

TEST_CASE("updater: package names cannot become an option or a shell word") {
    for (const std::string_view good :
         {"firefox", "lib32-glibc", "python-pip3", "gtk+", "a.b_c@d", "x11"}) {
        INFO(good);
        CHECK(is_valid_package(good));
    }
    const std::string too_long(300, 'a');
    const std::vector<std::string_view> bad_names = {
        "", "-S", "--noconfirm", ".hidden", "Upper", "a b", "x;rm", "$(id)", "a/b", too_long};
    for (const std::string_view bad : bad_names) {
        INFO(bad);
        CHECK_FALSE(is_valid_package(bad));
        CHECK(
            error_of(update_request::AurPackages{"yay", packages({"fine", bad})}) ==
            UpdateError{update_error::InvalidPackage{std::string(bad)}});
    }
}

TEST_CASE("updater: an empty package choice is refused") {
    CHECK(
        error_of(update_request::AurPackages{"yay", {}}) ==
        UpdateError{update_error::NoPackages{}});
}

TEST_CASE("updater: errors read as sentences") {
    CHECK(describe(UpdateError{update_error::NoUnits{}}) == "choose at least one unit");
    CHECK(describe(UpdateError{update_error::UnknownHelper{"x"}}) == "unknown AUR helper: \"x\"");
}

} // namespace
} // namespace borba::sources
