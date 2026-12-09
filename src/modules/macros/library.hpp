#pragma once

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "core/result.hpp"

namespace nexus::macros {

struct Entry {
    std::filesystem::path file;
    std::string name;  // the file name without .txt or .ahk
    bool ahk = false, v2 = false;
    bool enabled = true;
    bool broken = false;
    std::string about;  // what it does, or what's wrong with it
};

// Macro files: <root>/<place id>/ for one game, <root>/all/ for every game. Drop a .txt (Nexus macro) or
// .ahk (AutoHotkey) file into a folder and it shows up. New files start switched on; <root>/disabled.txt
// lists the ones switched off.
class Library {
public:
    explicit Library(std::filesystem::path root) : root_(std::move(root)) {}

    std::filesystem::path folder(std::int64_t place_id) const;  // 0: every game
    std::vector<Entry> list(std::int64_t place_id) const;
    std::vector<std::int64_t> places() const;  // games that have a folder of their own
    core::Result<void> set_enabled(const std::filesystem::path& file, bool on);
    core::Result<std::filesystem::path> add_copy(std::int64_t place_id, const std::filesystem::path& from);
    core::Result<std::filesystem::path> add_new(std::int64_t place_id);

private:
    std::set<std::string> disabled() const;
    std::string key(const std::filesystem::path& file) const;  // "all/Clicker.txt"
    std::filesystem::path free_name(std::int64_t place_id, const std::string& stem, const std::string& ext) const;

    std::filesystem::path root_;
};

}  // namespace nexus::macros
