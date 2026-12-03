#include "borba/core/containers.hpp"

#include <array>

#include "borba/core/text.hpp"

namespace borba::core {

namespace {

constexpr std::string_view SCOPE_SUFFIX = ".scope";
constexpr std::array<std::string_view, 4> SCOPE_PREFIXES = {
    "libpod-", "docker-", "cri-containerd-", "crio-"};
constexpr char FIELD_SEPARATOR = '\t';
constexpr std::string_view RUNNING_STATE = "running";
constexpr std::size_t FIELD_COUNT = 5;
constexpr std::size_t STATUS_FIELD = 3;
constexpr std::size_t STATE_FIELD = 4;

} // namespace

std::optional<std::string_view> container_id_of_unit(std::string_view unit) noexcept {
    const auto body = strip_suffix(unit, SCOPE_SUFFIX);
    if (!body.has_value()) {
        return std::nullopt;
    }
    for (const std::string_view prefix : SCOPE_PREFIXES) {
        if (const auto id = strip_prefix(*body, prefix)) {
            return id->empty() ? std::nullopt : id;
        }
    }
    return std::nullopt;
}

bool same_container(std::string_view full, std::string_view short_id) noexcept {
    return !short_id.empty() && full.starts_with(short_id);
}

bool ContainerInfo::is_running() const noexcept {
    return state == RUNNING_STATE;
}

std::vector<ContainerInfo> parse_container_list(std::string_view text) {
    std::vector<ContainerInfo> containers;

    Lines lines(text);
    while (const auto line = lines.next()) {
        std::array<std::string_view, FIELD_COUNT> fields{};
        std::string_view rest = *line;
        bool complete = true;
        for (std::size_t index = 0; index < FIELD_COUNT; ++index) {
            const std::size_t split = rest.find(FIELD_SEPARATOR);
            const bool last = index + 1 == FIELD_COUNT;
            if (split == std::string_view::npos && !last) {
                complete = false;
                break;
            }
            fields[index] = rest.substr(0, split);
            rest = split == std::string_view::npos ? std::string_view{} : rest.substr(split + 1);
            if (last && split != std::string_view::npos) {
                complete = false; // a sixth field
            }
        }
        if (!complete || fields[0].empty()) {
            continue;
        }
        containers.push_back(
            ContainerInfo{
                .id = std::string(fields[0]),
                .name = std::string(fields[1]),
                .image = std::string(fields[2]),
                .status = std::string(fields[STATUS_FIELD]),
                .state = std::string(fields[STATE_FIELD]),
            });
    }
    return containers;
}

} // namespace borba::core
