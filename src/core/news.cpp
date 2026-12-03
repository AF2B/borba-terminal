#include "borba/core/news.hpp"

#include <algorithm>
#include <array>

#include "borba/core/text.hpp"
#include "borba/core/timestamps.hpp"

namespace borba::core {

namespace {

constexpr std::string_view ITEM_OPEN = "<item>";
constexpr std::string_view ITEM_CLOSE = "</item>";
constexpr std::string_view CDATA_OPEN = "<![CDATA[";
constexpr std::string_view CDATA_CLOSE = "]]>";
constexpr std::string_view UPGRADE_MARK = "[PACMAN] starting full system upgrade";
constexpr std::array<std::string_view, 2> MANUAL_MARKS = {"manual intervention", "requires manual"};
constexpr std::uint64_t KIB = 1'024;
constexpr Bytes LOW_FREE_SPACE{2 * KIB * KIB * KIB};
constexpr std::uint64_t LOW_FREE_PERMILLE = 50;

std::string unescape(std::string_view text) {
    std::string result(text);
    result = replace_all(result, "&lt;", "<");
    result = replace_all(result, "&gt;", ">");
    result = replace_all(result, "&quot;", "\"");
    result = replace_all(result, "&#39;", "'");
    result = replace_all(result, "&#x27;", "'");
    result = replace_all(result, "&apos;", "'");
    return replace_all(result, "&amp;", "&");
}

std::optional<std::string> tag_text(std::string_view block, std::string_view name) {
    const std::string open = "<" + std::string(name) + ">";
    const std::string close = "</" + std::string(name) + ">";
    const std::size_t open_at = block.find(open);
    if (open_at == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view inner = block.substr(open_at + open.size());
    const std::size_t close_at = inner.find(close);
    if (close_at == std::string_view::npos) {
        return std::nullopt;
    }
    std::string_view raw = trim(inner.substr(0, close_at));
    if (const auto opened = strip_prefix(raw, CDATA_OPEN)) {
        if (const auto content = strip_suffix(*opened, CDATA_CLOSE)) {
            raw = *content;
        }
    }
    return std::string(trim(unescape(raw)));
}

} // namespace

bool NewsItem::needs_manual_intervention() const {
    const std::string lowered = to_lower_ascii(title_);
    return std::ranges::any_of(
        MANUAL_MARKS, [&lowered](std::string_view mark) { return lowered.contains(mark); });
}

std::vector<const NewsItem*> NewsFeed::published_after(std::optional<std::uint64_t> since) const {
    std::vector<const NewsItem*> selected;
    selected.reserve(items_.size());
    for (const NewsItem& item : items_) {
        const bool newer =
            !since.has_value() || !item.published().has_value() || *item.published() > *since;
        if (newer) {
            selected.push_back(&item);
        }
    }
    return selected;
}

NewsFeed parse_news_feed(std::string_view xml) {
    std::vector<NewsItem> items;
    std::size_t skipped = 0;

    std::string_view rest = xml;
    while (true) {
        const std::size_t start = rest.find(ITEM_OPEN);
        if (start == std::string_view::npos) {
            break;
        }
        const std::string_view after = rest.substr(start + ITEM_OPEN.size());
        const std::size_t end = after.find(ITEM_CLOSE);
        if (end == std::string_view::npos) {
            break;
        }
        const std::string_view block = after.substr(0, end);

        auto title = tag_text(block, "title");
        auto link = tag_text(block, "link");
        if (title.has_value() && link.has_value() && !title->empty()) {
            const auto date = tag_text(block, "pubDate");
            items.emplace_back(
                std::move(*title),
                std::move(*link),
                date.has_value() ? parse_rfc822(*date) : std::nullopt);
        } else {
            ++skipped;
        }
        rest = after.substr(end + ITEM_CLOSE.size());
    }
    return {std::move(items), skipped};
}

std::optional<std::uint64_t> last_full_upgrade(std::string_view log) noexcept {
    const std::size_t mark = log.rfind(UPGRADE_MARK);
    if (mark == std::string_view::npos) {
        return std::nullopt;
    }
    const std::size_t line_break = log.rfind('\n', mark);
    const std::size_t line_start = line_break == std::string_view::npos ? 0 : line_break + 1;
    const std::string_view line = log.substr(line_start, mark - line_start);

    const auto after_bracket = strip_prefix(line, "[");
    if (!after_bracket.has_value()) {
        return std::nullopt;
    }
    const auto stamp = split_once(*after_bracket, ']');
    if (!stamp.has_value()) {
        return std::nullopt;
    }
    return parse_log_timestamp(stamp->first);
}

bool is_low_on_space(Bytes free, Bytes total) noexcept {
    return free < LOW_FREE_SPACE || free.permille_of(total) < LOW_FREE_PERMILLE;
}

} // namespace borba::core
