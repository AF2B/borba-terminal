#include <catch2/catch_test_macros.hpp>

#include "borba/core/news.hpp"

namespace borba::core {
namespace {

constexpr std::string_view FEED =
    "<?xml version=\"1.0\"?><rss><channel><title>Arch</title>"
    "<item><title>Plasma 7 &amp; Qt update requires manual intervention</title>"
    "<link>https://archlinux.org/news/plasma/</link>"
    "<pubDate>Wed, 21 Oct 2026 19:29:36 +0000</pubDate></item>"
    "<item><title><![CDATA[glibc 2.45 & friends]]></title>"
    "<link>https://archlinux.org/news/glibc/</link>"
    "<pubDate>Mon, 05 Oct 2026 10:00:00 +0000</pubDate></item>"
    "<item><title></title><link>x</link></item>"
    "<item><title>No link</title></item>"
    "<item><title>No date</title><link>https://archlinux.org/news/nodate/</link></item>"
    "</channel></rss>";

constexpr std::uint64_t GIB = 1'024ULL * 1'024 * 1'024;
constexpr std::uint64_t MID_OCTOBER = 1'791'385'198 + 10 * 86'400;

TEST_CASE("news: items come out with a title, a link and a date") {
    const NewsFeed feed = parse_news_feed(FEED);
    REQUIRE(feed.items().size() == 3);
    CHECK(feed.items().at(0).title() == "Plasma 7 & Qt update requires manual intervention");
    CHECK(feed.items().at(1).title() == "glibc 2.45 & friends");
    CHECK(feed.items().at(2).title() == "No date");
    CHECK(feed.items().at(0).link() == "https://archlinux.org/news/plasma/");
    CHECK(feed.items().at(0).published() == 1'792'610'976U);
    CHECK_FALSE(feed.items().at(2).published().has_value());
    CHECK(feed.skipped() == 2);
}

TEST_CASE("news: manual intervention is spotted in the headline") {
    const NewsFeed feed = parse_news_feed(FEED);
    REQUIRE(feed.items().size() == 3);
    CHECK(feed.items().at(0).needs_manual_intervention());
    CHECK_FALSE(feed.items().at(1).needs_manual_intervention());
    CHECK_FALSE(feed.items().at(2).needs_manual_intervention());
}

TEST_CASE("news: only news after the last upgrade are listed and undated ones are kept") {
    const NewsFeed feed = parse_news_feed(FEED);
    const auto recent = feed.published_after(MID_OCTOBER);
    REQUIRE(recent.size() == 2);
    CHECK(recent.at(0)->title() == "Plasma 7 & Qt update requires manual intervention");
    CHECK(recent.at(1)->title() == "No date");
    CHECK(feed.published_after(std::nullopt).size() == 3);
}

TEST_CASE("news: broken feeds give nothing instead of failing") {
    for (const std::string_view text :
         {"", "<rss>", "<item><title>x", "<item></item>", "not xml at all"}) {
        INFO(text);
        CHECK(parse_news_feed(text).items().empty());
    }
}

TEST_CASE("news: the last full upgrade is the newest one in the log") {
    constexpr std::string_view LOG =
        "[2026-10-07T11:59:58-0300] [PACMAN] starting full system upgrade\n"
        "[2026-10-07T12:00:10-0300] [ALPM] upgraded linux\n"
        "[2026-10-27T00:06:21-0300] [PACMAN] starting full system upgrade\n"
        "[2026-10-27T00:09:00-0300] [ALPM] upgraded glibc\n";
    CHECK(last_full_upgrade(LOG) == 1'793'070'381U);
    CHECK_FALSE(last_full_upgrade("[2026-10-07T11:59:58-0300] [ALPM] installed x\n").has_value());
    CHECK_FALSE(last_full_upgrade("").has_value());
    CHECK_FALSE(last_full_upgrade("[garbage] [PACMAN] starting full system upgrade\n").has_value());
}

TEST_CASE("news: low space is under two GiB or under five percent") {
    CHECK(is_low_on_space(Bytes(GIB), Bytes(100 * GIB)));
    CHECK(is_low_on_space(Bytes(3 * GIB), Bytes(100 * GIB)));
    CHECK_FALSE(is_low_on_space(Bytes(10 * GIB), Bytes(100 * GIB)));
    CHECK_FALSE(is_low_on_space(Bytes(3 * GIB), Bytes(20 * GIB)));
}

} // namespace
} // namespace borba::core
