#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

#include "core/result.hpp"

// Nexus keeping itself up to date from the repo's download page: GitHub's release tagged "latest".
namespace nexus::update {

struct Release {
    std::string commit;         // the commit its apps were built from
    std::int64_t exe_size = 0;  // bytes in its nexus.exe
};

// GitHub's answer about the release; nothing unless it names a commit and has a nexus.exe.
std::optional<Release> parse_release(const std::string& json);

// Puts `program` in place of the one at `exe`, which may be running (it keeps going): it opens next time. The one it
// replaces stays beside it as <exe>.old until the next update.
core::Result<void> replace_program(const std::filesystem::path& exe, const std::string& program);

}  // namespace nexus::update
