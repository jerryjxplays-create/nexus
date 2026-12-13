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
// A fixed id for this computer (Windows' MachineGuid, a Mac's hardware UUID); empty when it can't be read.
std::string machine_id();
// HMAC-SHA256 of `message` keyed with `key`, as 64 lowercase hex digits.
std::string hmac_sha256(const std::string& key, const std::string& message);

// HTTPS with 5 s timeouts and answers up to 4 MB; an error unless the answer is HTTP 200 (code "not_found" for 404).
core::Result<std::string> https_get(const std::string& host, const std::string& path);
core::Result<std::string> https_post_json(const std::string& host, const std::string& path, const std::string& json);

struct Image {
    int width = 0, height = 0;
    std::vector<unsigned char> rgba;  // width * height * 4 bytes, rows top to bottom
};
std::optional<Image> decode_image(const std::string& png_or_jpeg);

void open_in_shell(const std::filesystem::path& p);  // a folder in Explorer or Finder; a file in the app it belongs to
void open_url(const std::string& url);               // a web page in the default browser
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
// The running nexus.exe, wherever it was opened from (Downloads, the desktop, or the copy shortcuts and Play buttons
// open): it keeps itself up to date (app/features.cpp). Windows only: a Mac's app in Applications is updated by
// downloading it again.
std::optional<std::filesystem::path> program_to_update();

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

// ---- Parties (app/party.cpp): win32/party_win32.cpp and mac/party_mac.mm.

class WebSocket {
public:
    virtual ~WebSocket() = default;
    virtual bool send(const std::string& bytes) = 0;   // one binary message; false once the connection is gone
    virtual std::optional<std::string> receive() = 0;  // waits for the next message; nullopt once the connection is gone
    virtual void close() = 0;                          // from any thread: a waiting receive() returns
};
// wss://host:port/path, asking for `protocol` (Sec-WebSocket-Protocol).
core::Result<std::unique_ptr<WebSocket>> connect_websocket(const std::string& host, int port, const std::string& path,
                                                           const std::string& protocol);

// The words in the middle of Roblox's lower screen, where games like Deepwoken draw health, read by the OS's own text
// recognition, then how full the health bar there is, as "N% HEALTH", for when the words' number can't be read.
// nullopt unless Roblox is the window in front. Takes a few dozen milliseconds: workers only.
std::optional<std::string> read_roblox_hud();
bool screen_allowed();  // macOS: Nexus may record the screen, which read_roblox_hud needs. The first call asks for it.

struct OverlayRow {
    std::string name;
    int health = -1;  // percent; -1 while unknown
    bool bar = true;  // false: only the name, as a line of text
};
// A small panel over Roblox's window listing these rows, on its left or in its bottom left corner. It shows only while
// Roblox is the window in front, and clicks go through it to the game. Any thread.
class Overlay {
public:
    enum class Where { Left, BottomLeft };  // Left: a third of the way down
    explicit Overlay(Where where = Where::Left);
    ~Overlay();
    Overlay(const Overlay&) = delete;
    Overlay& operator=(const Overlay&) = delete;
    void show(std::vector<OverlayRow> rows, int seconds = 0);  // empty: hidden; seconds: gone that long after it first shows

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace nexus::platform
