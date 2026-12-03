#include <algorithm>

#include <catch2/catch_test_macros.hpp>

#include "borba/sources/files.hpp"

#include "fixture.hpp"

namespace borba::sources {
namespace {

using testing::TempTree;

TEST_CASE("files: a file is read whole, and a missing one says so") {
    const TempTree tree;
    tree.write("a/b.txt", "hello\n");
    CHECK(read_file(tree.root() / "a/b.txt") == "hello\n");
    const auto missing = read_file(tree.root() / "nope");
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().is_not_found());
    CHECK(missing.error().message() == "No such file or directory (os error 2)");
}

TEST_CASE("files: a file larger than one read chunk comes back whole and in order") {
    constexpr std::size_t BIG_FILE_BYTES = 70'000;
    std::string contents;
    for (std::size_t index = 0; index < BIG_FILE_BYTES; ++index) {
        contents.push_back(static_cast<char>('a' + index % 26));
    }
    const TempTree tree;
    tree.write("big", contents);

    std::string buffer = "stale";
    const auto read = read_file_at((tree.root() / "big").string(), buffer);

    REQUIRE(read.has_value());
    CHECK(buffer == contents);
}

TEST_CASE("files: the limit stops a read early and the buffer is reused") {
    const TempTree tree;
    tree.write("big", std::string(10'000, 'x'));
    std::string buffer = "old contents";
    REQUIRE(read_file_into(tree.root() / "big", buffer, 4'096).has_value());
    CHECK(buffer.size() == 4'096);
    REQUIRE(read_file_into(tree.root() / "big", buffer).has_value());
    CHECK(buffer.size() == 10'000);
}

TEST_CASE("files: text with invalid bytes is made valid") {
    const TempTree tree;
    tree.write("comm", "a\xC3");
    CHECK(read_text(tree.root() / "comm") == "a\xEF\xBF\xBD");
}

TEST_CASE("files: directories list their entries") {
    const TempTree tree;
    tree.write("one", "1");
    tree.directory("two");
    auto names = list_directory(tree.root());
    REQUIRE(names.has_value());
    std::ranges::sort(*names);
    CHECK(*names == std::vector<std::string>{"one", "two"});
    CHECK_FALSE(list_directory(tree.root() / "absent").has_value());
}

TEST_CASE("files: links are read and owners are found") {
    const TempTree tree;
    std::filesystem::create_symlink("/usr/bin/true", tree.root() / "exe");
    CHECK(read_link(tree.root() / "exe") == "/usr/bin/true");
    CHECK(owner_of(tree.root()) == core::Uid(::getuid()));
}

TEST_CASE("files: a private file is created once and never overwritten") {
    const TempTree tree;
    const auto path = tree.root() / "export.json";
    REQUIRE(create_private_file(path, "{}").has_value());
    CHECK(read_file(path) == "{}");
    CHECK(
        (std::filesystem::status(path).permissions() & std::filesystem::perms::others_all) ==
        std::filesystem::perms::none);
    CHECK(
        (std::filesystem::status(path).permissions() & std::filesystem::perms::group_all) ==
        std::filesystem::perms::none);
    CHECK_FALSE(create_private_file(path, "other").has_value());
    CHECK(read_file(path) == "{}");
}

TEST_CASE("files: the root filesystem can be measured") {
    const auto space = filesystem_space("/");
    REQUIRE(space.has_value());
    CHECK(space->total_bytes > 0);
    CHECK(space->available_bytes <= space->total_bytes);
}

} // namespace
} // namespace borba::sources
