#include "borba/tui/model.hpp"

namespace borba::tui {

namespace {

constexpr std::string_view WAITING = "waiting for the first sample";
constexpr std::string_view REDACTED = "<redacted>";

} // namespace

std::string ProcessRow::redacted() const {
    return "ProcessRow { pid: " + std::to_string(pid.get()) + ", user: " + user +
           ", unit: " + unit + ", package: " + package + ", app: " + app +
           ", command: " + std::string(REDACTED) + " }";
}

Model Model::empty(std::size_t history_len) {
    Model model{
        .processes = {},
        .vanished = 0,
        .failed = 0,
        .cores = {},
        .cpu_history = core::History<std::uint64_t>(history_len),
        .memory = std::nullopt,
        .load = std::nullopt,
        .uptime = std::nullopt,
        .temperature = std::nullopt,
        .pressure = {},
        .kernel_release = {},
        .services = std::unexpected(std::string(WAITING)),
        .network = {},
        .disks = {},
        .mounts = {},
        .cgroups = {},
    };
    return model;
}

} // namespace borba::tui
