#include "shell/screens/settings.hpp"

#include <algorithm>
#include <string_view>

namespace nexus::shell {

namespace {

struct PageInfo {
    const char* label;
    ui::Icon icon;
    const char* about;
};

// Same order as Page.
constexpr PageInfo pages[] = {
    {"Profiles", ui::Icon::Layers, "Save your FastFlags and settings under a name, and switch back to them later."},
    {"NVIDIA", ui::Icon::Monitor, "Driver settings for Roblox, for PCs with an NVIDIA graphics card."},
    {"Performance", ui::Icon::Speed,
     "Ways to get more frame rate. The graphics switches change your FastFlags, so answering No when Nexus asks skips them."},
    {"Macros", ui::Icon::Keyboard, "Keys and clicks that play for you, per game. Like AutoHotkey, and AutoHotkey scripts work too."},
    {"Party", ui::Icon::People, "Friends with Nexus join your party with a code, and you all see each other's health over the game."},
    {"Integrations", ui::Icon::Add, "Discord status, game tracking, and apps that start with Roblox."},
    {"Bootstrapper", ui::Icon::Play, "How Nexus starts Roblox."},
    {"Games", ui::Icon::Game, "Pin games to start them straight from Nexus. Games you join show up here too."},
    {"Deployment", ui::Icon::Package, "The copy of Roblox that Nexus starts."},
    {"Preset Mods", ui::Icon::Book, "Swap Roblox's cursor, sounds and fonts for files of your own."},
    {"Appearance", ui::Icon::Palette, "How Nexus looks."},
    {"FastFlag Settings", ui::Icon::Flag, "Switches for common FastFlags, and your full list. Both change the same flags."},
    {"Global Settings", ui::Icon::Pen, "Roblox's own saved settings, the ones in its settings menu."},
    {"Shortcuts", ui::Icon::Link,
     "Shortcuts open the copy of Nexus kept in your user folder, so they keep working if you move or delete this file."},
    {"About", ui::Icon::Info, "Nexus 0.2.0"},
    {"Account", ui::Icon::Person, "Your Roblox profile in Nexus. Nexus only reads what anyone can see on your profile."},
};

unsigned hue_of(std::int64_t place_id) { return unsigned(std::uint64_t(place_id) * 2654435761u % 360u); }

std::uint64_t icon_of(const SettingsView& v, std::int64_t place_id) {
    if (!v.game_icons) return 0;
    const auto it = v.game_icons->find(place_id);
    return it == v.game_icons->end() ? 0 : it->second;
}

void games_page(const SettingsView& v, SettingsState& st, SettingsActions& a) {
    if (ui::input_with_button("##pin", "Paste a game link or place ID", st.pin_text, sizeof st.pin_text, "Pin") && st.pin_text[0]) {
        a.pin = std::string(st.pin_text);
        st.pin_text[0] = '\0';
    }
    ui::space(2);
    ui::list_begin("##games", 28);
    if (v.experiences->empty())
        ui::empty_state("No games yet", "Paste a game link above, or join a game through Nexus and it shows up here.");
    for (int i = 0; i < int(v.experiences->size()); ++i) {
        const auto& e = (*v.experiences)[std::size_t(i)];
        const auto r = ui::experience_row(i, e.name, "Place " + std::to_string(e.place_id), i == v.selected, hue_of(e.place_id), true,
                                          icon_of(v, e.place_id));
        if (r.clicked || r.launched) a.select = i;
        if (r.launched) a.play = i;
        if (r.removed) a.remove = i;
    }
    ui::list_end();
    if (!v.experiences->empty()) ui::note("Double-click a game to play it.", false);
}

void account_page(const SettingsView& v, SettingsState& st, SettingsActions& a) {
    if (!v.account_connected) {
        ui::note("Type your Roblox username to see your avatar and favorite games here. Nexus never asks for your password, "
                 "so never type it into Nexus.",
                 false);
        ui::space(4);
        if (ui::input_with_button("##user", "Your Roblox username", st.username, sizeof st.username, v.account_busy ? "Connecting" : "Connect") &&
            st.username[0] && !v.account_busy)
            a.connect = std::string(st.username);
        if (!v.account_error.empty()) ui::note(v.account_error, true);
        return;
    }
    ui::profile_header(v.avatar, v.account_display, "@" + v.account_name);
    if (ui::action_card("Connected", "Nexus shows your avatar and public favorites. Disconnect to forget them.", "Disconnect", true))
        a.disconnect = true;
    ui::section("Favorite games");
    if (!v.account_error.empty()) ui::note(v.account_error, true);
    if (v.favorites->empty()) {
        ui::note(v.account_busy ? "Loading your favorites…" : "No favorites to show. Favorite a game on roblox.com and it shows up here.", false);
        return;
    }
    ui::list_begin("##favorites", 28);
    for (int i = 0; i < int(v.favorites->size()); ++i) {
        const auto& e = (*v.favorites)[std::size_t(i)];
        if (ui::experience_row(i, e.name, "Place " + std::to_string(e.place_id), false, hue_of(e.place_id), false, icon_of(v, e.place_id)).launched)
            a.play_favorite = i;
    }
    ui::list_end();
    ui::note("Double-click a game to play it.", false);
}

void party_page(const SettingsView& v, SettingsState& st, SettingsActions& a) {
    if (!v.parties_supported) {
        ui::note("Parties work on Windows for now.", false);
        return;
    }
    if (v.party_code.empty()) {
        ui::note("Start a party and tell your friends its code, or type the code a friend gave you. While Roblox is the window in front, "
                 "each Nexus reads its own player's health off the screen, and the whole party's shows on the left of the game.",
                 false);
        if (ui::action_card("Start a party", "Nexus makes a 4-letter code for your friends to join with.", "Start party", true)) a.party_start = true;
        ui::section("Join a friend's party");
        if (ui::input_with_button("##party", "Their code, like ABCD", st.party_code, sizeof st.party_code, "Join") && st.party_code[0])
            a.party_join = std::string(st.party_code);
        return;
    }
    ui::info_card("Party code", "Friends type this on their Party page. Anyone with the code can join, so give it to friends only.",
                  v.party_code.c_str(), ui::Tone::Signal);
    if (!v.party_status.empty()) ui::note(v.party_status, v.party_status_error);
    ui::section("In the party");
    for (const auto& m : v.party_members) ui::info_card(m.name.c_str(), m.detail, m.health.c_str(), m.tone);
    if (v.party_members.size() < 2) ui::note("Nobody else yet. Friends show up here when they join.", false);
    if (ui::action_card("Leave the party", "Your friends stop seeing your health.", "Leave", true)) a.party_leave = true;
}

void switches(const SettingsView& v, SettingsActions& a, const char* where_to_fix) {
    if (!v.fastflags_ok) ui::note(std::string("Your FastFlag list has a mistake. Fix it ") + where_to_fix + " to use these switches.", true);
    for (int i = 0; i < int(v.switches.size()); ++i) {
        const auto& s = v.switches[std::size_t(i)];
        if (s.options.size() == 2) {
            if (ui::toggle_card(s.title, s.body, s.selected == 1, v.fastflags_ok)) a.pick = {i, s.selected == 1 ? 0 : 1};
        } else if (const int o = ui::choice_card(s.title, s.body, s.options, s.selected, v.fastflags_ok); o >= 0) {
            a.pick = {i, o};
        }
    }
}

void profiles_page(const SettingsView& v, SettingsState& st, SettingsActions& a) {
    if (ui::input_with_button("##profile", "Name a new profile, like Competitive", st.profile_name, sizeof st.profile_name, "Create profile") &&
        st.profile_name[0]) {
        a.save_profile = std::string(st.profile_name);
        st.profile_name[0] = '\0';
    }
    ui::note("A profile keeps your FastFlags and Nexus settings as they are right now.", false);
    ui::space(6);
    if (v.profiles.empty()) ui::empty_state("No profiles yet", "Set things up the way you like, then name a profile above to save it.");
    for (int i = 0; i < int(v.profiles.size()); ++i) {
        ui::scope_begin(i);
        const auto r = ui::row_card(v.profiles[std::size_t(i)].title, v.profiles[std::size_t(i)].body, {"Load", "Remove"});
        ui::scope_end();
        if (r.button == 0) a.load_profile = i;
        if (r.button == 1) a.remove_profile = i;
    }
}

void nvidia_page(const SettingsView& v, SettingsActions& a) {
    if (!v.nvidia_ready) {
        ui::note(v.nvidia_status, v.nvidia_status_error);
        return;
    }
    const unsigned off = v.nvidia_busy ? 7u : v.nvidia_changed ? 0u : 3u;
    switch (ui::button_bar({"Apply", "Discard", "Restore defaults"}, 0, off)) {
        case 0: a.nvidia_apply = true; break;
        case 1: a.nvidia_discard = true; break;
        case 2: a.nvidia_defaults = true; break;
        default: break;
    }
    if (!v.nvidia_status.empty()) ui::note(v.nvidia_status, v.nvidia_status_error);
    ui::space(4);
    for (int i = 0; i < int(v.nvidia.size()); ++i) {
        const auto& s = v.nvidia[std::size_t(i)];
        if (const int o = ui::choice_card(s.title, s.body, s.options, s.selected, !v.nvidia_busy); o >= 0) a.nvidia_pick = {i, o};
    }
}

void macros_page(const SettingsView& v, SettingsState& st, SettingsActions& a) {
    ui::note("Macros start when you join their game through Nexus, stop when you leave, and only press keys while Roblox is the window in "
             "front. A macro works once it has a key: click Set key, then press the key you want (Esc cancels). Each game has a folder, "
             "and its subfolders sort macros into categories: drop in a .txt Nexus macro or an .ahk AutoHotkey script, or use Add file.",
             false);
    if (!v.macro_note.empty()) ui::note(v.macro_note, v.macro_note_error);
    using W = MacroClick::What;
    for (int g = 0; g < int(v.macro_groups.size()); ++g) {
        const auto& group = v.macro_groups[std::size_t(g)];
        ui::scope_begin(g);
        std::string kind;  // the category on show, "" when the game's macros aren't sorted
        int at = 0;
        if (!group.categories.empty()) {
            const auto it = std::ranges::find(group.categories, st.macro_kind[group.title]);
            if (it != group.categories.end()) at = int(it - group.categories.begin());
            kind = group.categories[std::size_t(at)];
        }
        if (const int b = ui::group_header(group.title, group.detail, {"Add file", "New macro", "Folder"}); b >= 0)
            a.macro = MacroClick{b == 0 ? W::Add : b == 1 ? W::New : W::Folder, g, -1, {}, kind};
        if (!kind.empty()) {
            std::vector<const char*> options;
            for (const auto& c : group.categories) options.push_back(c.c_str());
            if (const int o = ui::choice_card("Category", "Pick which macros to show. Add file and New macro put new ones here.", options, at);
                o >= 0)
                kind = group.categories[std::size_t(o)];
            st.macro_kind[group.title] = kind;
        }
        for (int i = 0; i < int(group.items.size()); ++i) {
            const auto& m = group.items[std::size_t(i)];
            if (!kind.empty() && m.category != kind) continue;
            const bool waiting = st.key_group == g && st.key_item == i;
            const std::string key = waiting ? "Press a key" : m.key.empty() ? "Set key" : "Key: " + m.key;
            std::vector<const char*> buttons{"Edit", "Remove"};
            if (m.takes_key) buttons.insert(buttons.begin(), key.c_str());
            ui::scope_begin(i);
            const auto r = ui::row_card(m.title, m.body, buttons, m.toggle, m.error);
            ui::scope_end();
            if (r.toggled) a.macro = MacroClick{W::Toggle, g, i};
            if (m.takes_key && r.button == 0) {  // clicking it again stops waiting
                st.key_group = waiting ? -1 : g;
                st.key_item = waiting ? -1 : i;
            } else if (r.button >= 0) {
                a.macro = MacroClick{r.button == int(buttons.size()) - 2 ? W::Edit : W::Remove, g, i};
            }
            if (!waiting) continue;
            if (const auto pressed = ui::pressed_key(m.mouse_ok); !pressed.empty()) {
                st.key_group = st.key_item = -1;
                if (pressed != "Escape") a.macro = MacroClick{W::Key, g, i, pressed};
            }
        }
        ui::scope_end();
    }
}

void integrations_page(const SettingsView& v, SettingsState& st, SettingsActions& a) {
    a.toggle_activity = ui::toggle_card("Track the games you join",
                                        "Games you join through Nexus are added to Games, and Discord can show which one you're in.", v.activity);
    ui::section("Discord");
    a.toggle_discord = ui::toggle_card("Show the game on Discord",
                                       v.discord_app_id.empty() ? "Needs a Discord application ID, below."
                                                                : "While you play, your Discord profile says which game you're in.",
                                       v.discord, !v.discord_app_id.empty() || v.discord);
    const std::string hint = v.discord_app_id.empty() ? "Discord application ID" : "Application ID " + v.discord_app_id;
    if (ui::input_with_button("##discord", hint.c_str(), st.discord_id, sizeof st.discord_id, "Save") && st.discord_id[0]) {
        a.discord_app_id = std::string(st.discord_id);
        st.discord_id[0] = '\0';
    }
    ui::note("Make a free application at discord.com/developers/applications, name it what Discord should show (Roblox, say), "
             "and paste its Application ID here.",
             false);
    ui::section("Apps that start with Roblox");
    a.toggle_close_apps = ui::toggle_card("Close them when Roblox closes", "Asks each app to close, the same as clicking its X.", v.close_apps);
    for (int i = 0; i < int(v.launch_apps.size()); ++i) {
        ui::scope_begin(i);
        if (ui::row_card(v.launch_apps[std::size_t(i)].title, v.launch_apps[std::size_t(i)].body, {"Remove"}).button == 0) a.remove_app = i;
        ui::scope_end();
    }
    a.add_app = ui::button_bar({"Add app"}, -1) == 0;
}

void mods_page(const SettingsView& v, SettingsActions& a) {
    if (!v.mods_supported) {
        ui::note("Mods change files inside Roblox's app, which macOS doesn't allow. They work on Windows.", false);
        return;
    }
    a.toggle_mods = ui::toggle_card("Use my mods",
                                    "When you press Play, Nexus puts your files into Roblox's folder, and puts Roblox's own back after you close it.",
                                    v.mods_on);
    ui::section("Files from your PC");
    for (int i = 0; i < int(v.mod_presets.size()); ++i) {
        const auto& m = v.mod_presets[std::size_t(i)];
        ui::scope_begin(i);
        const auto r = m.active ? ui::row_card(m.title, m.body, {"Change", "Remove"}) : ui::row_card(m.title, m.body, {"Choose file"});
        ui::scope_end();
        if (r.button == 0) a.mod_choose = i;
        if (r.button == 1) a.mod_clear = i;
    }
    ui::section("Everything else");
    a.open_mods = ui::action_card("Mods folder",
                                  "Files here go to the same place in Roblox's folder, like content/fonts. The files above are kept here too.",
                                  "Open folder", true);
}

void appearance_page(const SettingsView& v, SettingsActions& a) {
    a.theme = ui::choice_card("Theme", "Black is white on black. White is black on white.", {"Black", "White"}, v.theme);
    a.launch_style = ui::choice_card("Starting screen", "A lotus blooms while Roblox starts. Compact is a smaller window, with a smaller lotus.",
                                     {"Standard", "Compact"}, v.launch_style);
    a.preview = ui::action_card("Preview", "See the starting screen without opening Roblox.", "Preview", true);
}

void global_page(const SettingsView& v, SettingsActions& a) {
    if (!v.basic_status.empty()) ui::note(v.basic_status, v.basic_status_error);
    const char* section = nullptr;
    for (int i = 0; i < int(v.basic.size()); ++i) {
        const auto& row = v.basic[std::size_t(i)];
        if (!section || std::string_view(section) != row.section) ui::section(section = row.section);
        switch (row.kind) {
            case BasicRow::Kind::Toggle:
                if (ui::toggle_card(row.title, row.body, row.selected == 1, v.basic_editable)) a.basic_pick = {i, row.selected == 1 ? 0 : 1};
                break;
            case BasicRow::Kind::Choice:
                if (const int o = ui::choice_card(row.title, row.body, row.options, row.selected, v.basic_editable); o >= 0) a.basic_pick = {i, o};
                break;
            case BasicRow::Kind::Slider: {
                float value = row.value;
                if (ui::slider_card(row.title, row.body, value, row.min, row.max, row.percent, v.basic_editable)) a.basic_slide = {i, value};
                break;
            }
        }
    }
    ui::section("The file");
    a.open_roblox_folder = ui::action_card("Roblox's settings file",
                                           "Before its first change, Nexus keeps a copy of the file next to it, ending in .nexus-backup.",
                                           "Open folder", true);
}

}  // namespace

SettingsActions draw_settings(const SettingsView& v, SettingsState& st) {
    SettingsActions a;
    ui::root_begin(0);

    ui::sidebar_begin(232);
    if (ui::account_chip(v.avatar, v.account_connected ? v.account_display : "Connect Roblox",
                         v.account_connected ? "@" + v.account_name : "Show your avatar and games", v.page == Page::Account))
        a.page = Page::Account;
    for (int i = 0; i <= int(Page::About); ++i) {
        if (Page(i) == Page::About) ui::sidebar_bottom();
        if (ui::nav_item(pages[i].icon, pages[i].label, v.page == Page(i))) a.page = Page(i);
    }
    ui::sidebar_end();

    ui::content_begin(64);
    const PageInfo& info = pages[int(v.page)];
    ui::page_title(info.label, info.about);
    switch (v.page) {
        case Page::Account: account_page(v, st, a); break;
        case Page::Profiles: profiles_page(v, st, a); break;
        case Page::Nvidia: nvidia_page(v, a); break;
        case Page::Performance:
            a.toggle_priority = ui::toggle_card("Prioritize Roblox CPU time", "Your computer runs Roblox ahead of other apps while you play.",
                                                v.high_priority);
            switches(v, a, "on FastFlag Settings");
            break;
        case Page::Macros: macros_page(v, st, a); break;
        case Page::Party: party_page(v, st, a); break;
        case Page::Integrations: integrations_page(v, st, a); break;
        case Page::Bootstrapper:
            a.toggle_links = ui::toggle_card(
                "Open Nexus from Play buttons",
                v.nexus_has_links ? std::string("Play buttons on roblox.com open Nexus. Turn this off to give them back to the app that had them.")
                                  : "Play buttons on roblox.com open " + v.link_owner + " right now. Turn this on to have them open Nexus.",
                v.nexus_has_links);
            break;
        case Page::Games: games_page(v, st, a); break;
        case Page::Deployment:
            ui::info_card("Roblox", v.client_detail, v.client_word.c_str(), v.client_tone);
            ui::info_card("Where it is", v.client_folder.empty() ? std::string("No copy of Roblox found.") : v.client_folder);
            ui::note("Nexus starts the newest Roblox already installed, including copies other launchers installed. "
                     "It can't download Roblox updates yet.",
                     false);
            break;
        case Page::PresetMods: mods_page(v, a); break;
        case Page::Appearance: appearance_page(v, a); break;
        case Page::FastFlags:
            a.toggle_ask = ui::toggle_card("Ask before using FastFlags",
                                           v.ask_fastflags ? "When you press Play or open a game from roblox.com, Nexus asks whether to use your FastFlags."
                                                           : "Nexus always uses your FastFlags, without asking.",
                                           v.ask_fastflags);
            ui::section("Graphics");
            switches(v, a, "under Your FastFlags below");
            ui::section("Your FastFlags");
            ui::note("Every flag in one JSON list, like {\"FFlagExample\": true}. The switches above change it too.", false);
            a.fastflags_edited = ui::text_editor("##fastflags", *v.fastflags, 260);
            ui::note(v.fastflags_status, !v.fastflags_ok);
            break;
        case Page::GlobalSettings: global_page(v, a); break;
        case Page::Shortcuts:
            if (!v.shortcuts_supported) {
                ui::note("On a Mac, keep Nexus in Applications and drag it to the Dock to have it handy.", false);
                break;
            }
            a.add_desktop_shortcut = ui::action_card("Desktop", v.desktop_shortcut ? "Nexus is on your desktop." : "Put Nexus on your desktop.",
                                                     v.desktop_shortcut ? "Added" : "Add", !v.desktop_shortcut);
            a.add_start_shortcut =
                ui::action_card("Start menu", v.start_shortcut ? "Nexus is in your Start menu." : "Add Nexus to your Start menu so you can search for it.",
                                v.start_shortcut ? "Added" : "Add", !v.start_shortcut);
            break;
        case Page::About:
            ui::info_card("Nexus", "A launcher for Roblox, for Windows and Mac. Nexus isn't made by Roblox Corporation.");
            ui::info_card("Built with", "Dear ImGui (MIT licence) and NVIDIA's NVAPI headers (MIT licence), plus your computer's own fonts.");
            break;
    }
    ui::content_end();
    a.close = ui::footer(64, "Close", v.notice, v.notice_is_error);
    ui::root_end();
    return a;
}

}  // namespace nexus::shell
