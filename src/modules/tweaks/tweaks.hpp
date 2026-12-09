#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "core/result.hpp"

// Smaller features that change files: mods, profiles, the Discord status text and the NVIDIA settings list.
namespace nexus::tweaks {

namespace fs = std::filesystem;

// ---- mods: your own files (cursors, sounds, fonts) put into Roblox's folder while you play.
// Every file under `mods` goes to the same place under `client`. What it replaces is kept in `backup` with a
// list, so revert_mods puts the folder back exactly, even after a crash.
core::Result<int> apply_mods(const fs::path& mods, const fs::path& client, const fs::path& backup);  // files put in
core::Result<void> revert_mods(const fs::path& backup);
bool mods_applied(const fs::path& backup);

// ---- profiles: named copies of Nexus's settings files.
bool valid_profile_name(const std::string& s);  // 1 to 40 letters, digits, spaces, - or _
std::vector<std::string> list_profiles(const fs::path& root);
core::Result<void> save_profile(const fs::path& root, const std::string& name, const fs::path& data, const std::vector<std::string>& files);
core::Result<void> load_profile(const fs::path& root, const std::string& name, const fs::path& data, const std::vector<std::string>& files);

// ---- Discord: the "Playing ..." line on your profile, through a Discord application you make.
bool valid_discord_app_id(const std::string& s);
std::string discord_hello(const std::string& app_id);
std::string discord_activity(int pid, const std::string& game, std::int64_t place_id, std::int64_t started_unix, int nonce);

// ---- NVIDIA driver settings for Roblox's profile. Each also has "Driver default", which removes it.
struct NvidiaOption {
    const char* label;
    std::uint32_t value;
};
struct NvidiaSettingInfo {
    std::uint32_t id;  // from NVIDIA's NvApiDriverSettings.h
    const char* title;
    const char* body;
    std::vector<NvidiaOption> options;
};
const std::vector<NvidiaSettingInfo>& nvidia_settings();

}  // namespace nexus::tweaks
