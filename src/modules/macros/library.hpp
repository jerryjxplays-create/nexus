#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/result.hpp"

namespace nexus::macros {

struct Entry {
    std::filesystem::path file;
    std::string name;      // the file name without .txt or .ahk
    std::string category;  // the subfolder it's in, like "Silentheart"; "" when it's in the game's folder itself
    bool ahk = false, v2 = false;
    bool enabled = true;
    bool broken = false;
    bool takes_key = false;  // has a key Nexus sets: a .txt macro's toggle line, an AutoHotkey script's Bind := "" line
    std::string key;         // that key ("z", "F6"), "" until it's set. A macro that takes a key doesn't run without one.
    std::string about;       // what it does, or what's wrong with it
};

// Macro files: <root>/<place id>/ for one game, <root>/all/ for every game, and one level of subfolders in each
// that sorts them into kinds (<root>/<place id>/Silentheart/). Drop a .txt (Nexus macro) or .ahk (AutoHotkey) file
// into a folder and it shows up. New files start switched on; <root>/disabled.txt lists the ones switched off.
class Library {
public:
    explicit Library(std::filesystem::path root) : root_(std::move(root)) {}

    std::filesystem::path folder(std::int64_t place_id) const;  // 0: every game
    std::vector<Entry> list(std::int64_t place_id) const;       // the folder and its subfolders
    std::vector<std::int64_t> places() const;                   // games that have a folder of their own
    core::Result<void> set_enabled(const std::filesystem::path& file, bool on);
    core::Result<void> set_key(const Entry& e, const std::string& key);  // as AutoHotkey names it: "z", "F6", "XButton1"
    // category: the subfolder to put it in, "" for the game's folder itself.
    core::Result<std::filesystem::path> add_copy(std::int64_t place_id, const std::filesystem::path& from, const std::string& category = {});
    core::Result<std::filesystem::path> add_new(std::int64_t place_id, const std::string& category = {});

private:
    std::set<std::string> disabled() const;
    std::string key(const std::filesystem::path& file) const;  // "all/Clicker.txt"
    std::optional<std::filesystem::path> kind_folder(std::int64_t place_id, const std::string& category) const;

    std::filesystem::path root_;
};

}  // namespace nexus::macros
