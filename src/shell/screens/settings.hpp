#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "shell/ui/kit.hpp"

namespace nexus::shell {

// The pages down the left of Settings, top to bottom. Account isn't in the list: the account button above it opens it.
enum class Page {
    Profiles, Nvidia, Performance, Macros, Party, Integrations, Bootstrapper, Games,
    Deployment, PresetMods, Appearance, FastFlags, GlobalSettings, Shortcuts, About, Account,
};

struct ExperienceItem {
    std::int64_t place_id = 0;
    std::string name;
};

// A FastFlag switch or a driver setting. Two options (off, on) draw as an on/off switch, more as a dropdown.
struct SwitchItem {
    const char* title = "";
    const char* body = "";
    std::vector<const char*> options;
    int selected = -1;  // the option in use; -1 when none matches
};

// A line in a list on a page: a profile, an app that starts with Roblox, a mod.
struct RowItem {
    std::string title, body;
    bool error = false;   // body says what's wrong
    int toggle = -1;      // -1: no switch; 0 off; 1 on
    bool active = false;  // has something set (a mod file)
};

// Someone in your party.
struct PartyRow {
    std::string name, detail;
    std::string health;  // "72%", or "?" while their Nexus can't see it
    ui::Tone tone = ui::Tone::Neutral;
};

// A macro in the list. Its key button reads "Set key" until it has one.
struct MacroItem {
    std::string title, body;
    std::string category;  // its kind: the dropdown shows one kind at a time
    std::string key;       // "Z", "Mouse 4"; "" until it has one
    bool takes_key = false, mouse_ok = false;  // AutoHotkey scripts take mouse buttons, Nexus macros keys only
    bool error = false;                        // body says what's wrong
    int toggle = 0;                            // 0 off, 1 on
};

struct MacroGroup {
    std::string title, detail;            // the game's name, and its place id or "Every game"
    std::vector<std::string> categories;  // its kinds of macro, for the dropdown; empty when its macros aren't sorted
    std::vector<MacroItem> items;
};

// One of Roblox's own settings (Global Settings).
struct BasicRow {
    enum class Kind { Toggle, Choice, Slider } kind = Kind::Toggle;
    const char* section = "";
    const char* title = "";
    const char* body = "";
    std::vector<const char*> options;
    int selected = -1;  // Toggle: 0 off, 1 on. Choice: the option, -1 for a value not in the list
    float value = 0, min = 0, max = 1;
    bool percent = false;
};

// Everything Settings shows. The screen renders this and reports clicks; it decides nothing.
struct SettingsView {
    Page page = Page::Bootstrapper;
    std::string notice;
    bool notice_is_error = false;

    // account
    bool account_connected = false, account_busy = false;
    std::string account_name, account_display, account_error;
    std::uint64_t avatar = 0;  // 0 until the picture arrives
    const std::vector<ExperienceItem>* favorites = nullptr;
    const std::unordered_map<std::int64_t, std::uint64_t>* game_icons = nullptr;  // place id -> picture, as they arrive

    // Bootstrapper, Games, Deployment
    bool nexus_has_links = false;
    std::string link_owner;  // what Play buttons open now, e.g. "JellyStrap-v1.0.0"
    const std::vector<ExperienceItem>* experiences = nullptr;
    int selected = -1;
    ui::Tone client_tone = ui::Tone::Neutral;
    std::string client_word, client_detail, client_folder;

    // FastFlags, Performance
    std::string* fastflags = nullptr;  // edited in place
    std::string fastflags_status;
    bool fastflags_ok = true;          // false while the list has a mistake: the switches wait for it
    std::vector<SwitchItem> switches;  // the page's FastFlag switches
    bool ask_fastflags = true, high_priority = false;

    // Profiles
    std::vector<RowItem> profiles;

    // NVIDIA
    std::vector<SwitchItem> nvidia;  // option 0 is "Driver default"
    std::string nvidia_status;
    bool nvidia_status_error = false, nvidia_ready = false, nvidia_changed = false, nvidia_busy = false;

    // Macros
    std::vector<MacroGroup> macro_groups;
    std::string macro_note;
    bool macro_note_error = false;

    // Party
    std::string party_note;  // a Mac permission parties need
    std::string party_code;  // empty when not in a party
    std::string party_status;
    bool party_status_error = false;
    std::vector<PartyRow> party_members;  // you first

    // Integrations
    bool activity = true, discord = false, close_apps = true;
    std::string discord_app_id;
    std::vector<RowItem> launch_apps;

    // Preset Mods
    bool mods_supported = true, mods_on = false;
    std::vector<RowItem> mod_presets;

    // Appearance
    int theme = 0, launch_style = 0;

    // Global Settings
    std::vector<BasicRow> basic;
    std::string basic_status;
    bool basic_editable = false, basic_status_error = false;

    // Shortcuts
    bool shortcuts_supported = true, desktop_shortcut = false, start_shortcut = false;
};

struct SettingsState {
    char pin_text[512] = {};
    char username[32] = {};
    char profile_name[48] = {};
    char discord_id[24] = {};
    char party_code[16] = {};
    std::unordered_map<std::string, std::string> macro_kind;  // game -> the kind of macro its dropdown shows
    int key_group = -1, key_item = -1;                          // the macro waiting for you to press its key
};

struct MacroClick {
    enum class What { Toggle, Edit, Remove, Add, New, Folder, Key } what = What::Toggle;
    int group = 0, item = -1;
    std::string key;   // Key: the key pressed, as AutoHotkey names it
    std::string kind;  // Add, New: the kind of macro on show, "" when the game's macros aren't sorted
};

struct SettingsActions {
    std::optional<Page> page;
    bool close = false;

    std::optional<std::string> connect;  // a username
    bool disconnect = false;
    int play_favorite = -1;

    bool toggle_links = false;
    std::optional<std::string> pin;
    int select = -1, remove = -1, play = -1;

    bool fastflags_edited = false;
    std::optional<std::pair<int, int>> pick;  // a FastFlag switch, and the option picked
    bool toggle_ask = false, toggle_priority = false;

    std::optional<std::string> save_profile;
    int load_profile = -1, remove_profile = -1;

    std::optional<std::pair<int, int>> nvidia_pick;
    bool nvidia_apply = false, nvidia_discard = false, nvidia_defaults = false;

    std::optional<MacroClick> macro;

    bool party_start = false, party_leave = false;
    std::optional<std::string> party_join;  // the code as typed

    bool toggle_activity = false, toggle_discord = false, toggle_close_apps = false, add_app = false;
    std::optional<std::string> discord_app_id;
    int remove_app = -1;

    bool toggle_mods = false, open_mods = false;
    int mod_choose = -1, mod_clear = -1;

    int theme = -1, launch_style = -1;
    bool preview = false;

    std::optional<std::pair<int, int>> basic_pick;
    std::optional<std::pair<int, float>> basic_slide;
    bool open_roblox_folder = false;

    bool add_desktop_shortcut = false, add_start_shortcut = false;
};

SettingsActions draw_settings(const SettingsView& view, SettingsState& state);

}  // namespace nexus::shell
