#include "borba/sources/statics.hpp"

#include <algorithm>

#include "borba/core/text.hpp"
#include "borba/sources/files.hpp"

namespace borba::sources {

namespace {

constexpr std::string_view CMDLINE_FILE = "cmdline";
constexpr std::string_view CGROUP_FILE = "cgroup";
constexpr std::string_view EXE_LINK = "exe";
constexpr std::size_t MAX_CMDLINE_BYTES = 4'096;
constexpr std::string_view REDACTED = "<redacted>";
constexpr std::string_view DELETED_SUFFIX = " (deleted)";
constexpr char ARGUMENT_SEPARATOR = '\0';

std::string
read_command(const std::filesystem::path& directory, const core::ProcessSample& sample) {
    std::string bytes;
    const auto read = read_file_into(directory / CMDLINE_FILE, bytes, MAX_CMDLINE_BYTES);
    if (!read.has_value() || bytes.empty()) {
        return "[" + sample.comm() + "]";
    }

    std::string command;
    std::string_view rest = bytes;
    while (!rest.empty()) {
        const std::size_t end = rest.find(ARGUMENT_SEPARATOR);
        const std::string_view argument = rest.substr(0, end);
        if (!argument.empty()) {
            if (!command.empty()) {
                command += ' ';
            }
            command += core::lossy_utf8(argument);
        }
        rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
    }
    return command;
}

} // namespace

std::string ProcessStatics::redacted() const {
    return "ProcessStatics { user: " + user_ + ", unit: " + unit_ + ", package: " + package_ +
           ", app: " + app_ + ", command: " + std::string(REDACTED) + " }";
}

void StaticsResolver::end_scan() {
    std::erase_if(cache_, [this](const auto& entry) { return entry.second.seen != generation_; });
}

std::shared_ptr<const ProcessStatics> StaticsResolver::find(const core::ProcessId& id) {
    const auto cached = cache_.find(id);
    if (cached == cache_.end()) {
        return nullptr;
    }
    cached->second.seen = generation_;
    return cached->second.statics;
}

std::shared_ptr<const ProcessStatics> StaticsResolver::resolve(
    const std::filesystem::path& directory, const core::ProcessSample& sample) {
    if (const auto cached = cache_.find(sample.id()); cached != cache_.end()) {
        cached->second.seen = generation_;
        return cached->second.statics;
    }
    auto statics = std::make_shared<const ProcessStatics>(read(directory, sample));
    cache_.insert_or_assign(sample.id(), Cached{statics, generation_});
    return statics;
}

ProcessStatics StaticsResolver::read(
    const std::filesystem::path& directory, const core::ProcessSample& sample) const {
    std::string user(NOT_AVAILABLE);
    if (const auto uid = owner_of(directory)) {
        const auto name = users_.name_of(*uid);
        user = name.has_value() ? std::string(*name) : std::to_string(uid->get());
    }

    std::string unit(NOT_AVAILABLE);
    if (const auto cgroup = read_text(directory / CGROUP_FILE)) {
        if (const auto found = core::parse_cgroup_unit(*cgroup)) {
            unit = std::string(*found);
        }
    }

    std::string package(NOT_AVAILABLE);
    std::string program = sample.comm();
    if (const auto target = read_link(directory / EXE_LINK)) {
        const std::string_view path = core::strip_suffix(*target, DELETED_SUFFIX).value_or(*target);
        if (const auto owner = owners_.package_of(path)) {
            package = std::string(*owner);
        }
        const std::size_t slash = path.rfind('/');
        const std::string_view file =
            slash == std::string_view::npos ? path : path.substr(slash + 1);
        if (!file.empty()) {
            program = core::lossy_utf8(file);
        }
    }
    const std::string_view unit_name = unit == NOT_AVAILABLE ? std::string_view{} : unit;
    std::string app = apps_.name_of(program, unit_name).value_or(program);

    return {
        std::move(user),
        std::move(unit),
        std::move(package),
        std::move(app),
        read_command(directory, sample)};
}

} // namespace borba::sources
