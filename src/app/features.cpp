// The Settings pages beyond launching: account, macros, NVIDIA, Roblox's own settings, profiles,
// Discord and apps that start with Roblox, and mods.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <random>

#include "app/app.hpp"
#include "app/files.hpp"
#include "app/image_util.hpp"
#include "modules/launch/link_parser.hpp"
#include "modules/tweaks/basic_settings.hpp"
#include "modules/tweaks/tweaks.hpp"
#include "modules/update/update.hpp"
#include "shell/ui/kit.hpp"

namespace nexus::app {

namespace fs = std::filesystem;
using shell::Page;

namespace {

// What a profile keeps.
const std::vector<std::string> profile_files = {"fastflags.json", "settings.txt"};

// Files in Roblox's folder people like to swap (paths checked against a Windows install from December 2026).
struct ModPreset {
    const char* title;
    const char* kind;  // what to choose, in words
    const char* extension;
    std::vector<const char*> targets;  // where the file goes, under Roblox's folder
};

const std::vector<ModPreset>& mod_presets() {
    static const std::vector<ModPreset> list = {
        {"Mouse cursor", "a PNG picture", "png",
         {"content/textures/Cursors/KeyboardMouse/ArrowCursor.png", "content/textures/Cursors/KeyboardMouse/ArrowFarCursor.png"}},
        {"Death sound", "an OGG sound", "ogg", {"content/sounds/ouch.ogg"}},
    };
    return list;
}

// The category shown for macros that sit in a game's folder itself, not in a subfolder.
constexpr const char* unsorted = "Other";

// A macro key for people: "z" -> "Z", "XButton1" -> "Mouse 4".
std::string key_label(const std::string& k) {
    if (k == "XButton1") return "Mouse 4";
    if (k == "XButton2") return "Mouse 5";
    if (k == "MButton") return "Middle mouse";
    if (k.size() == 1) return std::string(1, char(std::toupper(static_cast<unsigned char>(k[0]))));
    return k;
}

std::string lower(std::string s) {
    for (auto& ch : s) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

std::string game_name(const std::vector<shell::ExperienceItem>& a, const std::vector<shell::ExperienceItem>& b, std::int64_t place_id) {
    for (const auto* list : {&a, &b})
        for (const auto& e : *list)
            if (e.place_id == place_id) return e.name;
    return {};
}

}  // namespace

// ---------- pages that read files other apps change ----------

void App::enter_page(Page p) {
    page_checked_ = std::chrono::steady_clock::now();
    switch (p) {
        case Page::Macros: scan_macros(); break;
        case Page::Nvidia:
            if (!nvidia_asked_) read_nvidia();
            break;
        case Page::GlobalSettings: load_basic_settings(); break;
        case Page::Profiles: list_profiles(); break;
        case Page::Bootstrapper: links_ = platform::link_status(); break;
        case Page::Games:
        case Page::Account: fetch_game_icons(); break;
        default: break;
    }
}

// ---------- game icons ----------

// Pictures for the games listed (and favorites), kept in Icons/ for a week so the pages fill in at once.
void App::fetch_game_icons() {
    std::vector<std::int64_t> want;
    for (const auto* list : {&experiences_, &favorites_})
        for (const auto& e : *list)
            if (want.size() < 100 && icons_asked_.insert(e.place_id).second) want.push_back(e.place_id);
    if (want.empty()) return;
    // shortcut: a failed lookup isn't retried until Nexus restarts; retry with a back-off if people go offline a lot.
    const int size = int(std::lround(34 * ui::scale()));  // the tile in a game row
    background([this, want, size, cache = data_ / "Icons"] {
        std::vector<std::pair<std::int64_t, platform::Image>> got;
        std::vector<std::int64_t> missing;
        std::error_code ec;
        for (const auto id : want) {
            const auto file = cache / (std::to_string(id) + ".png");
            const auto written = fs::last_write_time(file, ec);
            if (!ec && fs::file_time_type::clock::now() - written < std::chrono::hours(24 * 7))
                if (const auto img = platform::decode_image(read_file(file))) {
                    got.emplace_back(id, shrink(*img, size));
                    continue;
                }
            missing.push_back(id);
        }
        if (!missing.empty())
            if (auto r = platform::https_get("thumbnails.roblox.com", account::game_icons_path(missing)); r)
                for (const auto& [id, url] : account::parse_game_icons(r.value())) {
                    if (std::ranges::find(missing, id) == missing.end()) continue;  // only what was asked for
                    auto png = platform::https_get(url.host, url.path);
                    const auto img = png ? platform::decode_image(png.value()) : std::nullopt;
                    if (!img) continue;
                    write_file(cache / (std::to_string(id) + ".png"), png.value());
                    got.emplace_back(id, shrink(*img, size));
                }
        if (got.empty()) return;
        on_ui([this, got] {  // textures are made on the UI thread
            for (const auto& [id, img] : got)
                if (!game_icons_.contains(id))
                    if (const auto t = window_.make_texture(img.rgba.data(), img.width, img.height)) game_icons_[id] = t;
        });
    });
}

// ---------- account: username only, never a password ----------

// account.txt: "id=", "name=" and "display=" lines.
void App::load_account() {
    std::string text = read_file(data_ / "account.txt");
    account::User u;
    std::size_t at = 0;
    while (at < text.size()) {
        auto end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const auto key = line.substr(0, eq), value = line.substr(eq + 1);
        if (key == "id" && !value.empty() && value.size() <= 18 && std::ranges::all_of(value, [](unsigned char ch) { return std::isdigit(ch); }))
            u.id = std::stoll(value);
        else if (key == "name") u.name = value;
        else if (key == "display") u.display_name = value.substr(0, 80);
    }
    if (u.id <= 0 || !account::valid_username(u.name)) return;
    account_ = u;
    fetch_account_details();
}

void App::connect_account(const std::string& username) {
    if (account_busy_) return;
    if (!account::valid_username(username)) {
        account_error_ = "Roblox usernames are 3 to 20 letters, numbers or underscores.";
        return;
    }
    account_busy_ = true;
    account_error_.clear();
    background([this, username] {
        account::User user;
        std::string error;
        if (auto r = platform::https_post_json("users.roblox.com", "/v1/usernames/users", account::lookup_body(username)); !r) {
            error = "Couldn't reach Roblox: " + r.error().message;
        } else if (auto u = account::parse_lookup(r.value()); !u) {
            error = u.error().message;
        } else {
            user = u.value();
        }
        on_ui([this, user, error] {
            account_busy_ = false;
            account_error_ = error;
            if (!error.empty()) return;
            account_ = user;
            settings_state_.username[0] = '\0';
            if (!write_file(data_ / "account.txt",
                            "id=" + std::to_string(user.id) + "\nname=" + user.name + "\ndisplay=" + user.display_name + "\n"))
                say("Couldn't save your account, so Nexus forgets it when it closes.", true);
            fetch_account_details();
        });
    });
}

// The avatar picture and favorite games, both public.
void App::fetch_account_details() {
    account_busy_ = true;
    const std::int64_t id = account_.id;
    background([this, id] {
        std::optional<platform::Image> picture;
        if (auto r = platform::https_get("thumbnails.roblox.com", account::headshot_path(id)); r)
            if (const auto url = account::parse_image_url(r.value()))
                if (auto png = platform::https_get(url->host, url->path); png) picture = platform::decode_image(png.value());
        std::vector<shell::ExperienceItem> games;
        std::string error;
        if (auto r = platform::https_get("games.roblox.com", account::favorites_path(id)); r) {
            for (auto& g : account::parse_favorites(r.value())) games.push_back({g.place_id, std::move(g.name)});
        } else {
            error = "Couldn't load your favorites: " + r.error().message;
        }
        on_ui([this, id, picture, games, error] {  // the texture is made here: only the UI thread may
            account_busy_ = false;
            if (account_.id != id) return;  // disconnected, or another account, meanwhile
            if (picture) {
                if (avatar_) window_.free_texture(avatar_);
                avatar_ = window_.make_texture(picture->rgba.data(), picture->width, picture->height);
            }
            favorites_ = games;
            account_error_ = error;
        });
    });
}

// ---------- party ----------

void App::start_party(const std::string& code) {
    const std::string name = !account_.display_name.empty() ? account_.display_name : !account_.name.empty() ? account_.name : "Player";
    leave_party();
    party_ = std::make_shared<PartyLink>(code, name, [this] { window_.post(Msg::Wake); });
}

// Saying goodbye can wait on the network: on a worker, so the window doesn't.
void App::leave_party() {
    if (party_) background([old = std::move(party_)] {});
}

void App::disconnect_account() {
    account_ = {};
    favorites_.clear();
    account_error_.clear();
    // This frame may still draw the picture: let it go at the start of the next one.
    if (avatar_) on_ui([this, t = avatar_] { window_.free_texture(t); });
    avatar_ = 0;
    std::error_code ec;
    fs::remove(data_ / "account.txt", ec);
}

// ---------- macros ----------

void App::scan_macros() {
    macros_allowed_ = platform::macros_allowed();
    const bool ahk1 = platform::autohotkey_installed(false), ahk2 = platform::autohotkey_installed(true);
    std::vector<std::pair<std::int64_t, std::string>> games{{0, "All games"}};
    const auto add = [&](std::int64_t id, const std::string& name) {
        if (std::ranges::none_of(games, [&](const auto& g) { return g.first == id; })) games.emplace_back(id, name);
    };
    for (const auto& e : experiences_) add(e.place_id, e.name);
    for (const auto& e : favorites_) add(e.place_id, e.name);
    for (const auto id : macro_library_.places()) add(id, "Place " + std::to_string(id));

    macro_folders_.clear();
    for (const auto& [id, name] : games) {
        MacroFolder f{id, name, macro_library_.list(id)};
        for (auto& e : f.entries) {
            if (!e.ahk || (e.v2 ? ahk2 : ahk1)) continue;
            e.broken = true;
#ifdef _WIN32
            e.about = e.v2 ? "Needs AutoHotkey v2, from autohotkey.com." : "Needs AutoHotkey v1.1, from autohotkey.com.";
#else
            e.about = "AutoHotkey scripts run on Windows only. Nexus macros (.txt) work on a Mac.";
#endif
        }
        macro_folders_.push_back(std::move(f));
    }
}

void App::macro_click(const shell::MacroClick& c) {
    if (c.group < 0 || c.group >= int(macro_folders_.size())) return;
    const MacroFolder& folder = macro_folders_[std::size_t(c.group)];
    using W = shell::MacroClick::What;
    const std::string kind = c.kind == unsorted ? "" : c.kind;
    std::error_code ec;
    switch (c.what) {
        case W::Add: {
            const auto file = platform::pick_file("Add a macro", {"txt", "ahk"});
            if (!file) return;
            if (auto r = macro_library_.add_copy(folder.place_id, *file, kind); !r) say(r.error().message, true);
            else say("Added " + platform::utf8(r.value().filename()) + " to " + folder.title + ".");
            break;
        }
        case W::New:
            if (auto r = macro_library_.add_new(folder.place_id, kind); !r) say(r.error().message, true);
            else platform::edit_text(r.value());
            break;
        case W::Folder:
            fs::create_directories(macro_library_.folder(folder.place_id), ec);
            platform::open_in_shell(macro_library_.folder(folder.place_id));
            break;
        default: {
            if (c.item < 0 || c.item >= int(folder.entries.size())) return;
            const macros::Entry& e = folder.entries[std::size_t(c.item)];
            if (c.what == W::Edit) {
                platform::edit_text(e.file);
            } else if (c.what == W::Toggle) {
                if (auto r = macro_library_.set_enabled(e.file, !e.enabled); !r) say(r.error().message, true);
            } else if (c.what == W::Key) {
                if (auto r = macro_library_.set_key(e, c.key); !r) {
                    say(r.error().message, true);
                    break;
                }
                if (!e.enabled) (void)macro_library_.set_enabled(e.file, true);  // a key means you want to use it
                const auto same = std::ranges::find_if(folder.entries, [&](const macros::Entry& o) {
                    return &o != &e && o.takes_key && !o.key.empty() && key_label(o.key) == key_label(c.key);
                });
                std::string said = e.name + "'s key is " + key_label(c.key);
                if (same != folder.entries.end()) said += ", the same as " + same->name + "'s, so that key runs both";
                say(said + ".", same != folder.entries.end());
            } else if (auto r = platform::move_to_trash(e.file); !r) {
                say(r.error().message, true);
            } else {
                say("Moved " + platform::utf8(e.file.filename()) + " to the " +
#ifdef _WIN32
                    "Recycle Bin."
#else
                    "Trash."
#endif
                );
            }
            break;
        }
    }
    // A game that's open picks up the change straight away.
    if (macro_place_ && (c.what == W::Toggle || c.what == W::Key || c.what == W::Remove)) {
        const auto place = macro_place_;
        stop_macros();
        start_macros(place);
    }
    scan_macros();
}

// Called when you join a place: the every-game macros, and the macros filed under any place of the same game.
// Games like Deepwoken move you through many places, so a game's macros live under any one of its places.
void App::start_macros(std::int64_t place_id) {
    if (place_id == macro_place_) return;  // same place, already running
    stop_macros();
    macro_place_ = place_id;
    if (!platform::macros_allowed()) return;
    run_macro_folder(0);
    if (place_id == 0) return;
    run_macro_folder(place_id);
    std::vector<std::int64_t> others;
    for (const auto id : macro_library_.places())
        if (id != place_id) others.push_back(id);
    if (others.empty()) return;
    // shortcut: a lookup that fails (offline, rate limit) isn't retried until the next place you join.
    background([this, run = macro_run_, place_id, others, known = universes_] {
        std::unordered_map<std::int64_t, std::int64_t> found;
        const auto universe = [&](std::int64_t id) {
            if (const auto it = known.find(id); it != known.end()) return it->second;
            const auto u = look_up_universe(id);
            if (u) found[id] = u;
            return u;
        };
        std::vector<std::int64_t> same;
        if (const auto mine = universe(place_id))
            for (const auto id : others)
                if (universe(id) == mine) same.push_back(id);
        on_ui([this, run, found, same] {
            universes_.insert(found.begin(), found.end());
            if (run != macro_run_) return;  // you left that place, or Roblox closed
            for (const auto id : same) run_macro_folder(id);
        });
    });
}

// Starts the switched-on macros in one folder (0: every game), each on its own thread.
void App::run_macro_folder(std::int64_t where) {
    for (const auto& e : macro_library_.list(where)) {
        if (!e.enabled || e.broken || (e.takes_key && e.key.empty())) continue;  // no key, no macro
        if (e.ahk) {
            if (auto r = platform::run_autohotkey(e.file, e.v2); r) scripts_.push_back(r.value());
        } else if (auto script = macros::parse(read_file(e.file)); script) {
            runners_.push_back(std::make_unique<macros::Runner>(std::move(script.value()), platform::roblox_input()));
        }
    }
}

void App::stop_macros() {
    runners_.clear();  // each stops and lets go of its keys
    scripts_.clear();  // closing the job ends the AutoHotkey script
    macro_place_ = 0;
    ++macro_run_;
}

// ---------- NVIDIA ----------

void App::read_nvidia() {
    if (nvidia_busy_) return;
    nvidia_busy_ = nvidia_asked_ = true;
    nvidia_status_ = "Reading your driver settings…";
    nvidia_status_error_ = false;
    std::vector<std::uint32_t> ids;
    for (const auto& s : tweaks::nvidia_settings()) ids.push_back(s.id);
    background([this, ids] {
        auto r = platform::nvidia_read(ids);
        std::vector<std::optional<std::uint32_t>> values;
        std::string error;
        if (r) values = r.value();
        else error = r.error().message;
        on_ui([this, values, error] {
            nvidia_busy_ = false;
            nvidia_ready_ = error.empty();
            nvidia_status_ = error;  // no NVIDIA card isn't a mistake: shown plain
            if (nvidia_ready_) nvidia_saved_ = nvidia_staged_ = values;
        });
    });
}

void App::write_nvidia(std::vector<std::pair<std::uint32_t, std::optional<std::uint32_t>>> changes) {
    if (nvidia_busy_ || changes.empty()) return;
    nvidia_busy_ = true;
    nvidia_status_ = "Saving…";
    nvidia_status_error_ = false;
    background([this, changes] {
        auto r = platform::nvidia_write(changes);
        const std::string error = r ? std::string() : r.error().message;
        on_ui([this, error] {
            nvidia_busy_ = false;
            nvidia_status_error_ = !error.empty();
            if (!error.empty()) {
                nvidia_status_ = error;
                return;
            }
            nvidia_saved_ = nvidia_staged_;
            nvidia_status_ = "Saved. Roblox uses these the next time it starts.";
        });
    });
}

// ---------- Roblox's own settings ----------

void App::load_basic_settings() {
    roblox_open_ = platform::roblox_running();
    basic_xml_ = read_file(platform::roblox_settings_file());
}

void App::change_basic_setting(int index, const std::string& value) {
    const auto& list = tweaks::basic_settings();
    if (index < 0 || index >= int(list.size())) return;
    if (platform::roblox_running()) {  // it would save its own copy over ours when it closes
        roblox_open_ = true;
        return;
    }
    const fs::path file = platform::roblox_settings_file();
    std::string xml = read_file(file);  // fresh, so nothing Roblox saved since is lost
    const auto& s = list[std::size_t(index)];
    if (xml.empty() || !tweaks::set_basic_setting(xml, s.name, value)) {
        basic_status_ = std::string("Roblox's settings file has no ") + s.title + " setting yet. Change it in Roblox once, then here.";
        basic_status_error_ = true;
        return;
    }
    std::error_code ec;
    auto backup = file;
    backup += ".nexus-backup";
    if (!fs::exists(backup, ec)) fs::copy_file(file, backup, ec);
    if (!write_file(file, xml)) {
        basic_status_ = "Couldn't save Roblox's settings file.";
        basic_status_error_ = true;
        return;
    }
    basic_xml_ = std::move(xml);
    basic_status_.clear();
}

// ---------- profiles ----------

void App::list_profiles() { profiles_ = tweaks::list_profiles(data_ / "Profiles"); }

void App::save_profile(const std::string& name) {
    if (auto r = tweaks::save_profile(data_ / "Profiles", name, data_, profile_files); !r) say(r.error().message, true);
    else say("Saved " + name + ".");
    list_profiles();
}

void App::load_profile(int index) {
    if (index < 0 || index >= int(profiles_.size())) return;
    const std::string name = profiles_[std::size_t(index)];
    if (auto r = tweaks::load_profile(data_ / "Profiles", name, data_, profile_files); !r) {
        say(r.error().message, true);
        return;
    }
    load_settings();
    apply_theme();
    load_fastflags();
    say("Loaded " + name + ".");
}

void App::remove_profile(int index) {
    if (index < 0 || index >= int(profiles_.size())) return;
    const std::string name = profiles_[std::size_t(index)];
    if (auto r = platform::move_to_trash(data_ / "Profiles" / utf8_path(name)); !r) say(r.error().message, true);
    else say("Removed " + name + ".");
    list_profiles();
}

// ---------- apps that start with Roblox ----------

// launch_apps.txt: one path per line.
void App::load_launch_apps() {
    const std::string text = read_file(data_ / "launch_apps.txt");
    std::size_t at = 0;
    while (at < text.size() && launch_apps_.size() < 20) {
        auto end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) launch_apps_.push_back(utf8_path(line));
    }
}

void App::save_launch_apps() {
    std::string text;
    for (const auto& p : launch_apps_) text += platform::utf8(p) + "\n";
    if (!write_file(data_ / "launch_apps.txt", text)) say("Couldn't save your apps.", true);
}

void App::start_launch_apps() {
    for (const auto& p : launch_apps_)
        if (auto r = platform::start_program(p); r) launched_pids_.push_back(r.value());
}

void App::close_launch_apps() {
    for (const int pid : launched_pids_) platform::close_program(pid);
    launched_pids_.clear();
}

// ---------- Discord ----------

void App::update_discord(std::int64_t place_id) {
    if (!discord_ || discord_app_.empty() || place_id == 0) return;
    if (!discord_pipe_.open(tweaks::discord_hello(discord_app_))) return;  // Discord isn't running
    if (!playing_since_) playing_since_ = std::int64_t(std::time(nullptr));
    std::string game = game_name(experiences_, favorites_, place_id);
    if (game.empty()) game = "a game";
    discord_pipe_.send(1, tweaks::discord_activity(platform::own_pid(), game, place_id, playing_since_, ++discord_nonce_));
}

// ---------- where the server is ----------

void App::show_server_place() {
#ifdef _WIN32  // the panel over Roblox is Windows only (platform::Overlay)
    std::string address;
    {
        std::lock_guard lock(mutex_);
        address = server_;
    }
    background([this, address] {
        // ipinfo.io's free lookup, no account needed. The address is from Roblox's log: only digits and dots.
        const auto answer = platform::https_get("ipinfo.io", "/" + address + "/json");
        const auto place = answer ? launch::server_place(answer.value()) : std::string();
        if (!place.empty()) server_note_.show({{"Server: " + place, -1, false}}, 10);
    });
#endif
}

// ---------- mods ----------

void App::choose_mod(int index) {
    const auto& list = mod_presets();
    if (index < 0 || index >= int(list.size())) return;
    const ModPreset& m = list[std::size_t(index)];
    const auto file = platform::pick_file(m.title, {m.extension});
    if (!file) return;
    std::error_code ec;
    if (lower(platform::utf8(file->extension())) != std::string(".") + m.extension) {
        say(std::string(m.title) + " needs " + m.kind + ".", true);
        return;
    }
    if (fs::file_size(*file, ec) > 20u * 1024 * 1024 || ec) {
        say("That file is too big.", true);
        return;
    }
    for (const char* t : m.targets) {
        const fs::path to = data_ / "Mods" / utf8_path(t);
        fs::create_directories(to.parent_path(), ec);
        if (!fs::copy_file(*file, to, fs::copy_options::overwrite_existing, ec) || ec) {
            say("Couldn't copy that file into the Mods folder.", true);
            return;
        }
    }
    say(std::string(m.title) + " set. Roblox uses it the next time you press Play" + (mods_ ? "." : ", once Use my mods is on."));
}

void App::clear_mod(int index) {
    const auto& list = mod_presets();
    if (index < 0 || index >= int(list.size())) return;
    std::error_code ec;
    for (const char* t : list[std::size_t(index)].targets) fs::remove(data_ / "Mods" / utf8_path(t), ec);  // Nexus's own copy
    say(std::string(list[std::size_t(index)].title) + " is back to Roblox's own.");
}

// ---------- clicks ----------

void App::handle_features(const shell::SettingsActions& a) {
    if (a.connect) connect_account(*a.connect);
    if (a.disconnect) disconnect_account();

    if (a.party_start) start_party(party::new_code(std::random_device{}()));
    if (a.party_join) {
        if (const auto code = party::clean_code(*a.party_join)) {
            start_party(*code);
            settings_state_.party_code[0] = '\0';
        } else {
            say("A party code is 4 letters, like ABCD.", true);
        }
    }
    if (a.party_leave) leave_party();

    if (a.save_profile) {
        save_profile(*a.save_profile);
        settings_state_.profile_name[0] = '\0';
    }
    if (a.load_profile >= 0) load_profile(a.load_profile);
    if (a.remove_profile >= 0) remove_profile(a.remove_profile);

    const auto& nv = tweaks::nvidia_settings();
    if (a.nvidia_pick && nvidia_ready_ && a.nvidia_pick->first >= 0 && a.nvidia_pick->first < int(nv.size()) &&
        nvidia_staged_.size() == nv.size()) {
        const auto& [i, o] = *a.nvidia_pick;
        const auto& options = nv[std::size_t(i)].options;
        if (o == 0) nvidia_staged_[std::size_t(i)].reset();
        else if (o - 1 < int(options.size())) nvidia_staged_[std::size_t(i)] = options[std::size_t(o - 1)].value;
        nvidia_status_.clear();
    }
    if (a.nvidia_discard) nvidia_staged_ = nvidia_saved_;
    if (a.nvidia_defaults) std::ranges::fill(nvidia_staged_, std::nullopt);
    if ((a.nvidia_apply || a.nvidia_defaults) && nvidia_staged_.size() == nv.size() && nvidia_saved_.size() == nv.size()) {
        std::vector<std::pair<std::uint32_t, std::optional<std::uint32_t>>> changes;
        for (std::size_t i = 0; i < nv.size(); ++i)
            if (nvidia_staged_[i] != nvidia_saved_[i]) changes.emplace_back(nv[i].id, nvidia_staged_[i]);
        write_nvidia(std::move(changes));
    }

    if (a.macro) macro_click(*a.macro);

    if (a.toggle_activity) activity_ = !activity_;
    if (a.toggle_discord) {
        discord_ = !discord_;
        if (!discord_) discord_pipe_.close();
    }
    if (a.toggle_close_apps) close_apps_ = !close_apps_;
    if (a.toggle_mods) mods_ = !mods_;
    if (a.discord_app_id) {
        if (tweaks::valid_discord_app_id(*a.discord_app_id)) {
            discord_app_ = *a.discord_app_id;
            say("Saved. Turn on Show the game on Discord to use it.");
        } else {
            say("An application ID is 17 to 20 digits. Copy it from your application's page on Discord.", true);
        }
    }
    if (a.theme >= 0 && a.theme != theme_) {
        theme_ = a.theme;
        apply_theme();
    }
    if (a.launch_style >= 0) compact_ = a.launch_style == 1;
    if (a.toggle_activity || a.toggle_discord || a.toggle_close_apps || a.toggle_mods || a.discord_app_id || a.theme >= 0 || a.launch_style >= 0)
        save_settings();

    if (a.add_app) {
#ifdef _WIN32
        const auto file = platform::pick_file("Choose an app", {"exe"});
#else
        const auto file = platform::pick_file("Choose an app", {"app"});
#endif
        if (file && std::ranges::find(launch_apps_, *file) == launch_apps_.end()) {
            launch_apps_.push_back(*file);
            save_launch_apps();
        }
    }
    if (a.remove_app >= 0 && a.remove_app < int(launch_apps_.size())) {
        launch_apps_.erase(launch_apps_.begin() + a.remove_app);
        save_launch_apps();
    }

    if (a.open_mods) {
        std::error_code ec;
        fs::create_directories(data_ / "Mods", ec);
        platform::open_in_shell(data_ / "Mods");
    }
    if (a.mod_choose >= 0) choose_mod(a.mod_choose);
    if (a.mod_clear >= 0) clear_mod(a.mod_clear);

    if (a.preview) {
        preview_ = true;
        came_from_ = Screen::Settings;
        show(Screen::Launch);
    }

    const auto& basic = tweaks::basic_settings();
    const auto setting = [&](int row) { return row >= 0 && row < int(basic_index_.size()) ? basic_index_[std::size_t(row)] : -1; };
    if (const int i = a.basic_pick ? setting(a.basic_pick->first) : -1; i >= 0) {
        const auto& s = basic[std::size_t(i)];
        const int o = a.basic_pick->second;
        if (s.kind == tweaks::SettingKind::Toggle) change_basic_setting(i, o == 1 ? "true" : "false");
        else if (o >= 0 && o < int(s.values.size())) change_basic_setting(i, s.values[std::size_t(o)]);
    }
    if (const int i = a.basic_slide ? setting(a.basic_slide->first) : -1; i >= 0) {
        char text[32];
        std::snprintf(text, sizeof text, "%.4g", double(a.basic_slide->second));
        change_basic_setting(i, text);
    }
    if (a.open_roblox_folder) platform::open_in_shell(platform::roblox_settings_file().parent_path());
}

// ---------- what the pages show ----------

void App::fill_feature_views(shell::SettingsView& v) {
    v.account_connected = account_.id != 0;
    v.account_busy = account_busy_;
    v.account_name = account_.name;
    v.account_display = account_.display_name.empty() ? account_.name : account_.display_name;
    v.account_error = account_error_;
    v.avatar = avatar_;
    v.favorites = &favorites_;
    v.game_icons = &game_icons_;

#ifdef _WIN32
    v.parties_supported = true;
#else
    v.parties_supported = false;
#endif
    if (party_) {
        auto pv = party_->view();
        v.party_code = party_->code();
        v.party_status = std::move(pv.status);
        v.party_status_error = pv.error;
        for (std::size_t i = 0; i < pv.members.size(); ++i) {
            const auto& m = pv.members[i];
            const bool you = i == 0;
            shell::PartyRow row{m.name, you ? "You" : "In your party", m.health >= 0 ? std::to_string(m.health) + "%" : "?"};
            if (m.health < 0) row.detail += you ? ". Your health shows while Roblox is in front." : ". Their health shows while their Roblox is in front.";
            row.tone = m.health < 0 ? ui::Tone::Neutral : m.health > 60 ? ui::Tone::Go : m.health > 30 ? ui::Tone::Hold : ui::Tone::Scrub;
            v.party_members.push_back(std::move(row));
        }
    }

    v.activity = activity_;
    v.discord = discord_;
    v.close_apps = close_apps_;
    v.discord_app_id = discord_app_;
#ifdef _WIN32
    v.mods_supported = true;
#else
    v.mods_supported = false;
#endif
    v.mods_on = mods_;

    std::error_code ec;
    switch (page_) {
        case Page::Profiles:
            for (const auto& p : profiles_) v.profiles.push_back({p, "FastFlags and Nexus settings."});
            break;
        case Page::Nvidia: {
            const auto& nv = tweaks::nvidia_settings();
            v.nvidia_ready = nvidia_ready_ && nvidia_staged_.size() == nv.size();
            v.nvidia_busy = nvidia_busy_;
            v.nvidia_changed = nvidia_staged_ != nvidia_saved_;
            v.nvidia_status = nvidia_status_;
            v.nvidia_status_error = nvidia_status_error_;
            for (std::size_t i = 0; v.nvidia_ready && i < nv.size(); ++i) {
                shell::SwitchItem item{nv[i].title, nv[i].body, {"Driver default"}, nvidia_staged_[i] ? -1 : 0};
                for (std::size_t o = 0; o < nv[i].options.size(); ++o) {
                    item.options.push_back(nv[i].options[o].label);
                    if (nvidia_staged_[i] == nv[i].options[o].value) item.selected = int(o) + 1;
                }
                v.nvidia.push_back(std::move(item));
            }
            break;
        }
        case Page::Macros:
            if (!macros_allowed_)
                v.macro_note = "Macros need two Mac permissions: System Settings, Privacy & Security, then turn on Nexus under "
                               "Accessibility and under Input Monitoring.";
            for (const auto& f : macro_folders_) {
                shell::MacroGroup g{f.title, f.place_id ? "Place " + std::to_string(f.place_id) : "Runs in every game", {}, {}};
                bool loose = false;
                for (const auto& e : f.entries) {
                    if (e.category.empty()) loose = true;
                    else if (std::ranges::find(g.categories, e.category) == g.categories.end()) g.categories.push_back(e.category);
                    g.items.push_back({e.name, e.about, e.category.empty() ? unsorted : e.category, e.key.empty() ? "" : key_label(e.key),
                                       e.takes_key, e.ahk, e.broken, e.enabled ? 1 : 0});
                }
                std::ranges::sort(g.categories);
                if (!g.categories.empty() && loose) g.categories.push_back(unsorted);
                v.macro_groups.push_back(std::move(g));
            }
            break;
        case Page::Integrations:
            for (const auto& p : launch_apps_) v.launch_apps.push_back({platform::utf8(p.stem()), platform::utf8(p)});
            break;
        case Page::PresetMods:
            for (const auto& m : mod_presets()) {
                const bool set = fs::exists(data_ / "Mods" / utf8_path(m.targets[0]), ec);
                v.mod_presets.push_back({m.title,
                                         set ? std::string("Yours. Remove it to go back to Roblox's own.")
                                             : std::string("Roblox's own. Choose ") + m.kind + " to use yours.",
                                         false, -1, set});
            }
            break;
        case Page::GlobalSettings: {
            v.basic_editable = !roblox_open_ && !basic_xml_.empty();
            if (basic_xml_.empty()) v.basic_status = "Roblox hasn't saved its settings on this computer yet. Open Roblox once, then come back.";
            else if (roblox_open_) v.basic_status = "Close Roblox to change these: it saves its own settings when it closes, over any change made now.";
            else v.basic_status = basic_status_, v.basic_status_error = basic_status_error_;
            basic_index_.clear();
            const auto& all = tweaks::basic_settings();
            for (std::size_t k = 0; k < all.size(); ++k) {
                const auto& s = all[k];
                const auto value = tweaks::basic_setting(basic_xml_, s.name);
                if (!value) continue;  // not in this file: nothing to change
                basic_index_.push_back(int(k));
                shell::BasicRow row;
                row.section = s.section;
                row.title = s.title;
                row.body = s.body;
                if (s.kind == tweaks::SettingKind::Toggle) {
                    row.kind = shell::BasicRow::Kind::Toggle;
                    row.selected = *value == "true" ? 1 : 0;
                } else if (s.kind == tweaks::SettingKind::Choice) {
                    row.kind = shell::BasicRow::Kind::Choice;
                    row.options = s.labels;
                    for (std::size_t i = 0; i < s.values.size(); ++i)
                        if (*value == s.values[i]) row.selected = int(i);
                } else {
                    row.kind = shell::BasicRow::Kind::Slider;
                    row.value = std::clamp(std::strtof(value->c_str(), nullptr), s.min, s.max);
                    row.min = s.min;
                    row.max = s.max;
                    row.percent = s.percent;
                }
                v.basic.push_back(std::move(row));
            }
            break;
        }
        default: break;
    }
}

// ---------- keeping Nexus up to date ----------

void App::check_for_update(bool reopened) {
    const auto self = platform::program_to_update();
    if (!self || std::string(NEXUS_REPO).empty()) return;  // NEXUS_REPO: CMakeLists.txt
    background([this, exe = *self, reopened] {
        std::error_code ec;
        fs::remove(fs::path(exe) += ".old", ec);  // what the last update replaced; it stays if that one's still open
        const auto answer = platform::https_get("api.github.com", "/repos/" NEXUS_REPO "/releases/tags/latest");
        const auto latest = answer ? update::parse_release(answer.value()) : std::nullopt;
        if (!latest || latest->commit == NEXUS_COMMIT) return;
        // shortcut: https_get stops at 4 MB, so updates stop if nexus.exe outgrows that; raise its cap then.
        const auto program = platform::https_get("github.com", "/" NEXUS_REPO "/releases/latest/download/nexus.exe");
        if (!program || std::int64_t(program.value().size()) != latest->exe_size || !program.value().starts_with("MZ"))
            return;  // cut short, or not a program
        if (!update::replace_program(exe, program.value())) return;  // this version stays and tries again next start
        if (reopened) return;  // once per open: a build that never matches its release can't keep reopening
        // The new one opens now (main.cpp), unless that would cut something short: then it opens next time.
        on_ui([this, exe] {
            if (busy_ || unlock_busy_ || party_ || (screen_ != Screen::Home && screen_ != Screen::Unlock)) return;
            reopen_ = exe;
            window_.quit();
        });
    });
}

}  // namespace nexus::app
