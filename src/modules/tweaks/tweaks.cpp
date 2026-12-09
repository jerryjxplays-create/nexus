#include "modules/tweaks/tweaks.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>

#include "core/json.hpp"

namespace nexus::tweaks {

namespace {

fs::path utf8_path(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

std::string path_utf8(const fs::path& p) {
    const auto u = p.u8string();
    return std::string(u.begin(), u.end());
}

bool write_all(const fs::path& p, const std::string& text) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << text;
    return bool(out.flush());
}

// A relative path that stays inside the folder it's relative to.
bool contained(const fs::path& rel) {
    if (rel.empty() || rel.is_absolute() || rel.has_root_name()) return false;
    return std::ranges::none_of(rel, [](const fs::path& part) { return part == ".."; });
}

}  // namespace

// ---------- mods ----------

bool mods_applied(const fs::path& backup) {
    std::error_code ec;
    return fs::exists(backup / "applied.txt", ec);
}

core::Result<int> apply_mods(const fs::path& mods, const fs::path& client, const fs::path& backup) {
    if (auto r = revert_mods(backup); !r) return r.error();
    std::error_code ec;
    if (client.empty() || !fs::is_directory(client, ec)) return core::Error{"no_client", "Roblox isn't installed, so there's nowhere to put mods."};
    std::vector<fs::path> files;
    for (auto it = fs::recursive_directory_iterator(mods, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const auto rel = fs::relative(it->path(), mods, ec);
        if (!ec && contained(rel)) files.push_back(rel);
        if (files.size() > 5000) return core::Error{"too_many", "The mods folder has more than 5000 files."};
    }
    if (files.empty()) return 0;

    // Keep the originals and write the list first, then copy: a crash at any point can still be undone.
    std::string list = "client=" + path_utf8(client) + "\n";
    for (const auto& rel : files) {
        const auto target = client / rel;
        if (fs::exists(target, ec)) {
            fs::create_directories((backup / "files" / rel).parent_path(), ec);
            if (!fs::copy_file(target, backup / "files" / rel, fs::copy_options::overwrite_existing, ec))
                return core::Error{"backup_failed", "Couldn't keep a copy of Roblox's " + path_utf8(rel.filename()) + "."};
            list += "R " + rel.generic_string() + "\n";
        } else {
            list += "A " + rel.generic_string() + "\n";
        }
    }
    fs::create_directories(backup, ec);
    if (!write_all(backup / "applied.txt", list)) return core::Error{"backup_failed", "Couldn't save the list of mods put in."};
    for (const auto& rel : files) {
        fs::create_directories((client / rel).parent_path(), ec);
        if (!fs::copy_file(mods / rel, client / rel, fs::copy_options::overwrite_existing, ec)) {
            (void)revert_mods(backup);
            return core::Error{"copy_failed", "Couldn't put " + path_utf8(rel.filename()) + " into Roblox's folder."};
        }
    }
    return int(files.size());
}

core::Result<void> revert_mods(const fs::path& backup) {
    std::ifstream in(backup / "applied.txt", std::ios::binary);
    if (!in) return {};
    std::string line;
    std::getline(in, line);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const fs::path client = line.starts_with("client=") ? utf8_path(line.substr(7)) : fs::path{};
    std::error_code ec;
    bool ok = true;
    if (!client.empty() && fs::is_directory(client, ec)) {  // gone when Roblox has updated since: nothing to undo
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.size() < 3 || line[1] != ' ') continue;
            const auto rel = utf8_path(line.substr(2));
            if (!contained(rel)) continue;
            if (line[0] == 'R') ok &= fs::copy_file(backup / "files" / rel, client / rel, fs::copy_options::overwrite_existing, ec);
            else if (line[0] == 'A') fs::remove(client / rel, ec);
        }
    }
    in.close();
    if (!ok) return core::Error{"revert_failed", "Couldn't put all of Roblox's own files back. Nexus will try again next time."};
    fs::remove_all(backup, ec);
    return {};
}

// ---------- profiles ----------

bool valid_profile_name(const std::string& s) {
    return !s.empty() && s.size() <= 40 && s.front() != ' ' && s.back() != ' ' &&
           std::ranges::all_of(s, [](unsigned char c) { return std::isalnum(c) || c == ' ' || c == '-' || c == '_'; });
}

std::vector<std::string> list_profiles(const fs::path& root) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(root, ec)) {
        const auto name = path_utf8(e.path().filename());
        if (e.is_directory(ec) && valid_profile_name(name)) out.push_back(name);
    }
    std::ranges::sort(out);
    return out;
}

core::Result<void> save_profile(const fs::path& root, const std::string& name, const fs::path& data, const std::vector<std::string>& files) {
    if (!valid_profile_name(name)) return core::Error{"bad_name", "Profile names can use letters, numbers, spaces, - and _ (up to 40)."};
    std::error_code ec;
    const auto dir = root / utf8_path(name);
    fs::create_directories(dir, ec);
    for (const auto& f : files) {
        const bool copied = fs::exists(data / f, ec) ? fs::copy_file(data / f, dir / f, fs::copy_options::overwrite_existing, ec)
                                                     : write_all(dir / f, "");  // nothing set yet: the profile says so
        if (!copied) return core::Error{"save_failed", "Couldn't save the profile."};
    }
    return {};
}

core::Result<void> load_profile(const fs::path& root, const std::string& name, const fs::path& data, const std::vector<std::string>& files) {
    std::error_code ec;
    const auto dir = root / utf8_path(name);
    if (!valid_profile_name(name) || !fs::is_directory(dir, ec)) return core::Error{"missing", "That profile isn't there any more."};
    for (const auto& f : files)
        if (fs::exists(dir / f, ec) && !fs::copy_file(dir / f, data / f, fs::copy_options::overwrite_existing, ec))
            return core::Error{"load_failed", "Couldn't load the profile."};
    return {};
}

// ---------- Discord ----------

bool valid_discord_app_id(const std::string& s) {
    return s.size() >= 17 && s.size() <= 20 && std::ranges::all_of(s, [](unsigned char c) { return std::isdigit(c); });
}

std::string discord_hello(const std::string& app_id) { return "{\"v\":1,\"client_id\":" + core::json_quote(app_id) + "}"; }

std::string discord_activity(int pid, const std::string& game, std::int64_t place_id, std::int64_t started_unix, int nonce) {
    std::string details = "Playing " + game;
    if (details.size() > 128) {
        std::size_t cut = 125;
        while (cut > 0 && (static_cast<unsigned char>(details[cut]) & 0xC0) == 0x80) --cut;
        details = details.substr(0, cut) + "...";
    }
    const std::string page = "https://www.roblox.com/games/" + std::to_string(place_id);
    return "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" + std::to_string(pid) + ",\"activity\":{\"details\":" + core::json_quote(details) +
           ",\"state\":\"on Roblox\",\"timestamps\":{\"start\":" + std::to_string(started_unix) +
           "},\"buttons\":[{\"label\":\"View game\",\"url\":" + core::json_quote(page) + "}]}},\"nonce\":\"" + std::to_string(nonce) + "\"}";
}

// ---------- NVIDIA ----------

const std::vector<NvidiaSettingInfo>& nvidia_settings() {
    static const std::vector<NvidiaSettingInfo> all = {
        {0x10835002, "Frame rate limit", "The driver caps Roblox at this many frames a second.",
         {{"Off", 0}, {"60", 60}, {"120", 120}, {"144", 144}, {"165", 165}, {"240", 240}, {"360", 360}}},
        {0x00A879CF, "Vertical sync", "Matches frames to your screen. Off is lowest delay; Fast avoids tearing with less delay than On.",
         {{"Use Roblox's setting", 0x60925292}, {"Off", 0x08416747}, {"On", 0x47814940}, {"Fast", 0x18888888}}},
        {0x007BA09E, "Low latency mode", "On keeps fewer frames waiting, so input feels quicker.", {{"Off", 0}, {"On", 1}}},
        {0x1057EB71, "Power management", "Prefer maximum performance keeps the card at full speed while Roblox runs.",
         {{"Normal", 5}, {"Adaptive", 0}, {"Prefer maximum performance", 1}}},
        {0x00CE2691, "Texture filtering quality", "Performance trades a little sharpness for frame rate.",
         {{"High quality", 0xFFFFFFF6}, {"Quality", 0}, {"Performance", 10}, {"High performance", 20}}},
        {0x1074C972, "FXAA", "Smooths jagged edges for almost no cost; text can look a little soft.", {{"Off", 0}, {"On", 1}}},
        {0x0098C1AC, "MFAA", "Makes Roblox's own anti-aliasing cheaper on newer cards.", {{"Off", 0}, {"On", 1}}},
    };
    return all;
}

}  // namespace nexus::tweaks
