#include "modules/update/update.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>

#include "core/json.hpp"

namespace nexus::update {

namespace fs = std::filesystem;

std::optional<Release> parse_release(const std::string& json) {
    const auto j = core::Json::parse(json);
    if (!j) return std::nullopt;
    Release r{(*j)["target_commitish"].string()};
    // A commit, not a branch name: a branch never matches the build's commit, so it would update on every start.
    if (r.commit.size() != 40 || !std::all_of(r.commit.begin(), r.commit.end(), [](unsigned char c) { return std::isxdigit(c); }))
        return std::nullopt;
    for (const auto& asset : (*j)["assets"].items)
        if (asset["name"].string() == "nexus.exe") r.exe_size = asset["size"].integer().value_or(0);
    if (r.exe_size <= 0) return std::nullopt;
    return r;
}

core::Result<void> replace_program(const fs::path& exe, const std::string& program) {
    auto fresh = exe, old = exe;
    fresh += ".new";
    old += ".old";
    {
        std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
        out.write(program.data(), std::streamsize(program.size()));
        if (!out.flush()) return core::Error{"update_failed", "Couldn't save the new Nexus"};
    }
    std::error_code ec;
    fs::remove(old, ec);       // what the last update replaced
    fs::rename(exe, old, ec);  // a running program can be renamed, though not overwritten
    if (ec) return core::Error{"update_failed", "Couldn't move the old Nexus aside: " + ec.message()};
    fs::rename(fresh, exe, ec);
    if (ec) {
        std::error_code undo;
        fs::rename(old, exe, undo);
        return core::Error{"update_failed", "Couldn't put the new Nexus in place: " + ec.message()};
    }
    return {};
}

}  // namespace nexus::update
