/// @file
/// The Arch Linux news feed, the pacman upgrade history, and free-space judgement.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "borba/core/bytes.hpp"

namespace borba::core {

/// One announcement of the Arch Linux news feed.
class NewsItem {
public:
    /// An item from known values.
    ///
    /// @param title headline
    /// @param link address of the full text
    /// @param published when it was published, in seconds since the Unix epoch, when known
    NewsItem(std::string title, std::string link, std::optional<std::uint64_t> published)
        : title_(std::move(title))
        , link_(std::move(link))
        , published_(published) {}

    /// The headline.
    [[nodiscard]] const std::string& title() const noexcept {
        return title_;
    }

    /// Address of the full text.
    [[nodiscard]] const std::string& link() const noexcept {
        return link_;
    }

    /// When it was published, in seconds since the Unix epoch, when the feed says so.
    [[nodiscard]] std::optional<std::uint64_t> published() const noexcept {
        return published_;
    }

    /// Whether the headline says the update needs a manual step.
    [[nodiscard]] bool needs_manual_intervention() const;

    [[nodiscard]] bool operator==(const NewsItem&) const noexcept = default;

private:
    std::string title_;
    std::string link_;
    std::optional<std::uint64_t> published_;
};

/// The announcements of a feed, plus how many items could not be read.
class NewsFeed {
public:
    /// A feed from known items.
    ///
    /// @param items the announcements, in feed order
    /// @param skipped items that could not be read
    NewsFeed(std::vector<NewsItem> items, std::size_t skipped)
        : items_(std::move(items))
        , skipped_(skipped) {}

    /// The announcements, newest first as the feed lists them.
    [[nodiscard]] const std::vector<NewsItem>& items() const noexcept {
        return items_;
    }

    /// Items that could not be read, counted instead of dropped silently.
    [[nodiscard]] std::size_t skipped() const noexcept {
        return skipped_;
    }

    /// The announcements published after `since`; items without a date are always kept.
    ///
    /// @param since moment of the last full upgrade; empty keeps every item
    /// @return pointers into this feed, valid while it lives
    [[nodiscard]] std::vector<const NewsItem*>
    published_after(std::optional<std::uint64_t> since) const;

    [[nodiscard]] bool operator==(const NewsFeed&) const noexcept = default;

private:
    std::vector<NewsItem> items_;
    std::size_t skipped_;
};

/// Reads the `<item>` elements of an RSS feed; an item without a title or link is counted as
/// skipped.
///
/// @param xml the feed text
[[nodiscard]] NewsFeed parse_news_feed(std::string_view xml);

/// When the last full system upgrade started, according to `pacman.log`.
///
/// @param log contents of `/var/log/pacman.log`
/// @return seconds since the Unix epoch, or `std::nullopt` when the log has no full upgrade
[[nodiscard]] std::optional<std::uint64_t> last_full_upgrade(std::string_view log) noexcept;

/// Whether the free space is low enough to put an update at risk: under 2 GiB or under 5%.
///
/// @param free space available to programs
/// @param total size of the filesystem
[[nodiscard]] bool is_low_on_space(Bytes free, Bytes total) noexcept;

} // namespace borba::core
