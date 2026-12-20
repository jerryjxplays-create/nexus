#include "platform/win32/client_host_win32.hpp"

#include "platform/os.hpp"
#include "platform/win32/win32_util.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <system_error>

namespace nexus::platform {

namespace fs = std::filesystem;

namespace {

// The client log Roblox opened for this run: newest *_Player_*_last.log written since we started it.
fs::path find_log(const fs::path& dir, fs::file_time_type since) {
    fs::path best;
    fs::file_time_type best_time = since - std::chrono::seconds(5);
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        const auto name = e.path().filename().wstring();
        if (name.find(L"_Player_") == std::wstring::npos || name.find(L"CrashHandler") != std::wstring::npos) continue;
        const auto t = e.last_write_time(ec);
        if (!ec && t >= best_time) {
            best = e.path();
            best_time = t;
        }
    }
    return best;
}

// The update channel Roblox put this player on, "" for the everyday one. Some players get test builds early, so
// Roblox's own update check asks for its channel's version.
std::string roblox_channel() {
    wchar_t buf[128];
    DWORD size = sizeof buf;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\ROBLOX Corporation\\Environments\\RobloxPlayer\\Channel", L"www.roblox.com",
                     RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS)
        return {};
    auto channel = win32::narrow(buf);
    const bool fits_a_url = std::ranges::all_of(channel, [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_'; });
    return fits_a_url ? channel : std::string{};
}

}  // namespace

Win32ClientHost::Win32ClientHost() : local_roblox_(win32::env_path(L"LOCALAPPDATA") / "Roblox") {}

Win32ClientHost::~Win32ClientHost() {
    if (process_) CloseHandle(process_);
}

// Roblox runs the version its update check asks for, and its installer records that client once it's in place. Started
// from another version folder, Roblox switches to the recorded one, leaving behind the FastFlags put in the first (as
// when it moves a player between test and everyday versions). Without a record, the newest folder.
fs::path Win32ClientHost::client_dir() const {
    wchar_t exe[MAX_PATH];
    DWORD size = sizeof exe;
    std::error_code ec;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\ROBLOX Corporation\\Environments\\roblox-player", L"clientExe", RRF_RT_REG_SZ,
                     nullptr, exe, &size) == ERROR_SUCCESS &&
        lstrcmpiW(fs::path(exe).filename().c_str(), L"RobloxPlayerBeta.exe") == 0 && fs::is_regular_file(exe, ec))
        return fs::path(exe).parent_path();
    return win32::newest_version_dir(L"RobloxPlayerBeta.exe");
}

core::Result<std::string> Win32ClientHost::installed_version() {
    const auto dir = client_dir();
    return dir.empty() ? std::string{} : dir.filename().string();
}

core::Result<std::string> Win32ClientHost::latest_version() {
    // Ask what Roblox's own update check asks. A channel Roblox won't answer about (like "production") falls back to the everyday version.
    const auto channel = roblox_channel();
    const std::string everyday = "/v2/client-version/WindowsPlayer";
    auto body = https_get("clientsettingscdn.roblox.com", channel.empty() ? everyday : everyday + "/channel/" + channel);
    if (!body && !channel.empty()) body = https_get("clientsettingscdn.roblox.com", everyday);
    if (!body) return body.error();
    const std::string key = "\"clientVersionUpload\":\"";
    const auto start = body.value().find(key);
    const auto end = start == std::string::npos ? start : body.value().find('"', start + key.size());
    if (end == std::string::npos) return core::Error{"bad_version", "Roblox's version answer had no version in it"};
    auto version = body.value().substr(start + key.size(), end - start - key.size());
    if (!version.starts_with("version-") || version.size() > 40 ||
        !std::ranges::all_of(version, [](unsigned char c) { return std::isalnum(c) || c == '-'; }))
        return core::Error{"bad_version", "Roblox's version answer looks wrong"};
    return version;
}

core::Result<void> Win32ClientHost::install(const std::string&) {
    if (client_dir().empty()) return core::Error{"not_installed", "Roblox isn't installed yet. Get it from roblox.com, then try again"};
    // Roblox checks for updates each time it starts and installs them with its own RobloxPlayerInstaller.exe, as when
    // roblox.com's Play button starts it.
    // shortcut: when Roblox updates or switches versions as it starts, that game runs without this launch's FastFlags
    // (they went into the folder Nexus started); run Roblox's installer first if players miss them.
    return {};
}

core::Result<std::optional<std::string>> Win32ClientHost::read_settings() {
    // Writes until the next read go here too: Roblox may put another version in place mid-game, and putting the file
    // back there would leave this launch's FastFlags behind in this folder.
    settings_dir_ = client_dir();
    if (settings_dir_.empty()) return core::Error{"not_installed", "Roblox isn't installed"};
    const auto path = settings_dir_ / "ClientSettings" / "ClientAppSettings.json";
    std::error_code ec;
    if (!fs::exists(path, ec)) return std::optional<std::string>{};
    std::ifstream in(path, std::ios::binary);
    if (!in) return core::Error{"read_failed", "could not read " + path.string()};
    return std::optional<std::string>{std::string(std::istreambuf_iterator<char>(in), {})};
}

core::Result<void> Win32ClientHost::write_settings(const std::optional<std::string>& contents) {
    const auto dir = settings_dir_.empty() ? client_dir() : settings_dir_;
    if (dir.empty()) return core::Error{"not_installed", "Roblox isn't installed"};
    const auto path = dir / "ClientSettings" / "ClientAppSettings.json";
    std::error_code ec;
    if (!contents) {
        fs::remove(path, ec);
        return ec ? core::Error{"write_failed", "could not delete " + path.string()} : core::Result<void>{};
    }
    fs::create_directories(path.parent_path(), ec);
    auto tmp = path;
    tmp += ".nexus-tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << *contents;
        if (!out.flush()) return core::Error{"write_failed", "could not write " + tmp.string()};
    }
    fs::rename(tmp, path, ec);  // replaces in one step, so Roblox never reads half a file
    if (ec) return core::Error{"write_failed", "could not replace " + path.string()};
    return {};
}

core::Result<int> Win32ClientHost::start(const std::string& link, bool high_priority) {
    const auto dir = client_dir();
    if (dir.empty()) return core::Error{"not_installed", "Roblox isn't installed"};
    std::wstring command = L"\"" + (dir / "RobloxPlayerBeta.exe").wstring() + L"\"";
    if (!link.empty()) command += L" \"" + win32::widen(link) + L"\"";  // no link: Roblox opens its app home, as other launchers do
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    started_at_ = fs::file_time_type::clock::now();
    // Above normal, not high: high can starve audio and voice apps.
    const DWORD priority = high_priority ? ABOVE_NORMAL_PRIORITY_CLASS : 0;
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, priority, nullptr, dir.c_str(), &si, &pi))
        return win32::win_error("start_failed", "could not start Roblox");
    CloseHandle(pi.hThread);
    if (process_) CloseHandle(process_);
    process_ = pi.hProcess;
    return int(pi.dwProcessId);
}

core::Result<void> Win32ClientHost::follow(int, const std::function<void(const std::string&)>& on_log_line) {
    if (!process_) return core::Error{"not_started", "Roblox is not running"};
    const auto logs = local_roblox_ / "logs";
    fs::path log;
    std::streamoff offset = 0;
    std::string partial;
    auto pump = [&] {
        if (log.empty()) log = find_log(logs, started_at_);
        if (log.empty()) return;
        std::ifstream in(log, std::ios::binary);  // MSVC opens shared, so Roblox keeps writing
        if (!in) return;
        in.seekg(offset);
        std::string chunk(std::istreambuf_iterator<char>(in), {});
        offset += std::streamoff(chunk.size());
        partial += chunk;
        for (std::size_t nl; (nl = partial.find('\n')) != std::string::npos; partial.erase(0, nl + 1)) {
            auto line = partial.substr(0, nl);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            on_log_line(line);
        }
    };
    while (WaitForSingleObject(process_, 250) == WAIT_TIMEOUT) pump();
    pump();
    CloseHandle(process_);
    process_ = nullptr;
    return {};
}

}  // namespace nexus::platform
