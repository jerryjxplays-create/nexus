#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "app/party.hpp"
#include "app/window_host.hpp"
#include "contracts/commands.hpp"
#include "core/module_host.hpp"
#include "modules/account/roblox_api.hpp"
#include "modules/macros/library.hpp"
#include "modules/macros/macro.hpp"
#include "platform/native_client_host.hpp"
#include "platform/os.hpp"
#include "shell/screens/home.hpp"
#include "shell/screens/launch.hpp"
#include "shell/screens/settings.hpp"

namespace nexus::app {

// The game (universe) a place belongs to, from Roblox's public API; 0 when it can't say. Blocks: workers only.
std::int64_t look_up_universe(std::int64_t place_id);

struct Size {
    int width = 0, height = 0;
};

// Builds the kernel, owns the worker threads, and turns screen actions into commands and file changes.
// Everything here runs on the UI thread; workers hand results back through on_ui().
class App {
public:
    App(WindowHost& window, std::string link);  // link: a Play link, "--settings", "--reopened" (by an update) or empty
    ~App();
    App(const App&) = delete;
    App& operator=(const App&) = delete;

    void frame();
    void on_message(Msg m, std::int64_t arg);
    void open_link(std::string link);                     // a Play button while Nexus is open (how macOS sends links)
    bool busy() const { return busy_; }                   // mid-launch: closing waits
    bool animating() const { return busy_ || preview_; }  // draw every frame, not only on input
    const std::filesystem::path& reopen() const { return reopen_; }  // Nexus updated itself: open this once it's closed
    Size min_size() const;                                // smallest window for the screen showing, in points

private:
    enum class Screen { Home, Settings, Launch, Unlock };
    struct Status {
        bool checked = false;
        std::string installed, latest, error, folder;
    };
    struct MacroFolder {
        std::int64_t place_id = 0;  // 0: every game
        std::string title;
        std::vector<macros::Entry> entries;
    };

    // ---- core (app.cpp)
    void show(Screen s);
    void begin(std::string link);  // what Nexus was opened with: a Play link, "--settings" or nothing
    void unlock();                 // the key typed on the unlock screen
    void check_key(std::string key);
    void ask(std::string link);
    void launch_with(bool flags);
    void start_launch(contracts::cmd::Launch command);
    void start_studio();
    void leave_launch();
    void roblox_closed();
    void pin(const std::string& text);
    void remember(std::int64_t place_id, std::string name);
    void look_up_name(std::int64_t place_id);
    void load_experiences();
    void save_experiences() const;
    void reparse_fastflags();
    void save_fastflags();
    void pick_switch(int index, int option);
    void load_fastflags();
    void load_settings();
    void save_settings();
    void apply_theme();
    void toggle_link_handler();
    void add_shortcut(platform::ShortcutPlace place);
    void handle(const shell::SettingsActions& a);
    void enter_page(shell::Page p);
    void say(std::string text, bool error = false);  // the notice in the footer
    void background(std::function<void()> work);
    void on_ui(std::function<void()> job);  // from a worker: run this on the UI thread before the next frame
    shell::HomeView home_view();
    shell::SettingsView settings_view();
    shell::LaunchView launch_view();

    // ---- features (features.cpp)
    void check_for_update(bool reopened);  // on Windows, the nexus.exe that's open keeps itself up to date, wherever it is
    void load_account();
    void connect_account(const std::string& username);
    void fetch_account_details();
    void fetch_game_icons();
    void disconnect_account();
    void start_party(const std::string& code);
    void leave_party();
    void scan_macros();
    void macro_click(const shell::MacroClick& c);
    void start_macros(std::int64_t place_id);
    void run_macro_folder(std::int64_t where);
    void stop_macros();
    void read_nvidia();
    void write_nvidia(std::vector<std::pair<std::uint32_t, std::optional<std::uint32_t>>> changes);
    void load_basic_settings();
    void change_basic_setting(int index, const std::string& value);
    void list_profiles();
    void save_profile(const std::string& name);
    void load_profile(int index);
    void remove_profile(int index);
    void load_launch_apps();
    void save_launch_apps();
    void start_launch_apps();
    void close_launch_apps();
    void update_discord(std::int64_t place_id);
    void show_server_place();  // where the game server Roblox just connected to is, over Roblox for a few seconds
    void choose_mod(int index);
    void clear_mod(int index);
    void handle_features(const shell::SettingsActions& a);
    void fill_feature_views(shell::SettingsView& v);

    WindowHost& window_;
    std::filesystem::path data_;       // where Nexus keeps its files
    platform::NativeClientHost host_;  // before kernel_: its modules hold a reference
    core::ModuleHost kernel_{[](std::string_view, std::string_view) {}};
    std::atomic<bool> busy_ = false;
    std::atomic<bool> cancel_ = false;
    std::thread worker_;
    std::vector<std::thread> workers_;
    std::mutex mutex_;  // guards ui_jobs_ and server_
    std::vector<std::function<void()>> ui_jobs_;
    std::string server_;  // the address of the game server Roblox connected to last
    platform::Overlay server_note_{platform::Overlay::Where::BottomLeft};
    Status status_;
    std::filesystem::path reopen_;  // check_for_update: the new nexus.exe, in place and nothing to cut short

    Screen screen_ = Screen::Home;
    Screen came_from_ = Screen::Home;  // where Close and Cancel on the starting screen go back to
    bool opened_by_link_ = false;      // a Play button opened Nexus just for this launch
    bool preview_ = false;             // the starting screen is showing from Appearance's Preview
    // Once Roblox has started, the starting screen stays until its lotus has bloomed: when it went up, and when to go.
    std::chrono::steady_clock::time_point launch_shown_{}, hide_at_{};
    shell::LaunchPhase phase_ = shell::LaunchPhase::Ask;
    std::string pending_link_;  // what Yes or No starts: a game link, or empty for the Roblox app
    bool with_flags_ = false;
    bool last_was_studio_ = false;
    contracts::cmd::Launch last_launch_;
    std::string failure_;

    shell::Page page_ = shell::Page::Bootstrapper;
    shell::SettingsState settings_state_;
    std::chrono::steady_clock::time_point page_checked_{};
    std::vector<shell::ExperienceItem> experiences_;
    std::int64_t selected_place_ = 0;
    std::string fastflags_text_;
    std::vector<contracts::FlagAssignment> fastflags_;
    std::string fastflags_error_;
    platform::LinkStatus links_;
    std::string notice_;
    bool notice_error_ = false;

    // settings.txt
    bool ask_fastflags_ = true, high_priority_ = false;
    int theme_ = 0;  // 0 Black, 1 White
    bool compact_ = false;
    bool activity_ = true, discord_ = false, close_apps_ = true, mods_ = false;
    std::string discord_app_;

    // account
    account::User account_;  // id 0: not connected
    std::uint64_t avatar_ = 0;
    std::uint64_t logo_ = 0;
    std::unordered_map<std::int64_t, std::uint64_t> game_icons_;  // place id -> texture
    std::set<std::int64_t> icons_asked_;
    std::vector<shell::ExperienceItem> favorites_;
    bool account_busy_ = false;
    std::string account_error_;

    // macros
    macros::Library macro_library_;
    std::vector<MacroFolder> macro_folders_;
    std::vector<std::unique_ptr<macros::Runner>> runners_;
    std::vector<std::shared_ptr<void>> scripts_;  // AutoHotkey scripts running
    std::int64_t macro_place_ = 0;  // the place you're in, while Roblox runs
    int macro_run_ = 0;              // changes whenever macros stop, so a late lookup can't start old ones
    std::unordered_map<std::int64_t, std::int64_t> universes_;  // place id -> its game (universe) id
    bool macros_allowed_ = true;

    // NVIDIA
    bool nvidia_busy_ = false, nvidia_ready_ = false, nvidia_asked_ = false;
    std::vector<std::optional<std::uint32_t>> nvidia_saved_, nvidia_staged_;
    std::string nvidia_status_;
    bool nvidia_status_error_ = false;

    // Global Settings
    std::string basic_xml_;
    bool roblox_open_ = false;
    std::string basic_status_;
    bool basic_status_error_ = false;
    std::vector<int> basic_index_;  // row on the page -> tweaks::basic_settings(), for the frame being drawn

    // Profiles, Integrations
    std::vector<std::string> profiles_;
    std::vector<std::filesystem::path> launch_apps_;
    std::vector<int> launched_pids_;
    platform::DiscordPipe discord_pipe_;
    int discord_nonce_ = 0;
    std::int64_t playing_since_ = 0;

    // The key lock (license.txt)
    bool locked_ = false, unlock_busy_ = false;
    std::string unlock_error_;
    std::string held_link_;  // what Nexus was opened with, for once it's unlocked
    char key_text_[72] = {};

    // Party: last, so it says goodbye before the rest goes
    std::shared_ptr<PartyLink> party_;
};

}  // namespace nexus::app
