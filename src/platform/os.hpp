#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/result.hpp"

namespace nexus::macros {
class Input;
}

// What Nexus needs from the operating system, apart from the Roblox client itself (client_host.hpp).
// One implementation per OS: win32/os_win32.cpp and mac/os_mac.mm.
namespace nexus::platform {

// Where Nexus keeps its files: %LOCALAPPDATA%\Nexus on Windows, ~/Library/Application Support/Nexus on a Mac.
std::filesystem::path data_dir();
std::string utf8(const std::filesystem::path& p);  // for showing a path to people
int own_pid();

// HTTPS with 5 s timeouts and answers up to 4 MB; an error unless the answer is HTTP 200.
core::Result<std::string> https_get(const std::string& host, const std::string& path);
core::Result<std::string> https_post_json(const std::string& host, const std::string& path, const std::string& json);

struct Image {
    int width = 0, height = 0;
    std::vector<unsigned char> rgba;  // width * height * 4 bytes, rows top to bottom
};
std::optional<Image> decode_image(const std::string& png_or_jpeg);

void open_in_shell(const std::filesystem::path& p);  // a folder in Explorer or Finder; a file in the app it belongs to
void edit_text(const std::filesystem::path& p);      // a text file in a text editor, never run
// The OS's own Open dialog. `extensions` like {"txt", "ahk"}; empty for any file. nullopt when cancelled.
std::optional<std::filesystem::path> pick_file(const char* title, const std::vector<std::string>& extensions);
core::Result<void> move_to_trash(const std::filesystem::path& p);  // Recycle Bin or Trash, so it can be got back

// Who opens Play buttons on roblox.com.
struct LinkStatus {
    bool nexus = false;
    std::string owner;  // e.g. "JellyStrap-v1.0.0", "Roblox" or "nothing"
};
LinkStatus link_status();
core::Result<void> take_links();       // Play buttons open Nexus
core::Result<void> give_back_links();  // ...and back to whatever had them before
// The copy of Nexus that Play buttons and shortcuts open, when that's the one running: it keeps itself up to date
// (app/features.cpp). Windows only: a Mac's app in Applications is updated by downloading it again.
std::optional<std::filesystem::path> running_installed_copy();

core::Result<void> start_studio();
bool roblox_running();
std::filesystem::path roblox_settings_file();  // Roblox's GlobalBasicSettings_13.xml; it may not exist yet

enum class ShortcutPlace { Desktop, StartMenu };
bool shortcuts_supported();
bool shortcut_exists(ShortcutPlace place);
core::Result<void> add_shortcut(ShortcutPlace place);

// Another program, started alongside Roblox. close_program asks it to close the way its close button would.
core::Result<int> start_program(const std::filesystem::path& p);
void close_program(int pid);

// NVIDIA driver settings in Roblox's driver profile (Windows with an NVIDIA card). Slow: call off the UI thread.
// nullopt: nobody set it for Roblox, so the driver's default applies; writing nullopt puts the default back.
core::Result<std::vector<std::optional<std::uint32_t>>> nvidia_read(const std::vector<std::uint32_t>& ids);
core::Result<void> nvidia_write(const std::vector<std::pair<std::uint32_t, std::optional<std::uint32_t>>>& changes);

// Macros: real key presses and clicks, into Roblox only.
std::unique_ptr<macros::Input> roblox_input();
bool macros_allowed();  // macOS: Nexus has Accessibility access. The first call asks for it.
// An AutoHotkey script that runs for as long as the returned handle lives. Windows, with AutoHotkey installed.
bool autohotkey_installed(bool v2);
core::Result<std::shared_ptr<void>> run_autohotkey(const std::filesystem::path& script, bool v2);

// Discord's local connection, for showing the game you're in on your Discord profile.
class DiscordPipe {
public:
    DiscordPipe();
    ~DiscordPipe();
    DiscordPipe(const DiscordPipe&) = delete;
    DiscordPipe& operator=(const DiscordPipe&) = delete;
    bool open(const std::string& handshake);  // connects and says hello, unless already connected; false when Discord isn't running
    bool send(int opcode, const std::string& json);  // false, and closed, when Discord went away
    void close();

private:
    std::intptr_t handle_;
};

}  // namespace nexus::platform
