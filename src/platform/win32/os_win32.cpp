#include "platform/os.hpp"

#include "platform/win32/win32_util.hpp"

#include <bcrypt.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <wincodec.h>
#include <winhttp.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwctype>
#include <system_error>

namespace nexus::platform {

namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;
using win32::narrow;
using win32::widen;
using win32::win_error;

namespace {

std::wstring lower(std::wstring s) {
    for (auto& c : s) c = wchar_t(std::towlower(c));
    return s;
}

fs::path own_exe() {
    wchar_t buf[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return fs::path(std::wstring(buf, n));
}

// Play buttons and shortcuts point at a copy in a fixed place, so they keep working if this file is moved or deleted.
core::Result<fs::path> install_copy() {
    const auto target = data_dir() / "nexus.exe";
    const auto self = own_exe();
    std::error_code ec;
    if (fs::equivalent(self, target, ec)) return target;
    fs::create_directories(target.parent_path(), ec);
    if (!CopyFileW(self.c_str(), target.c_str(), FALSE))
        return core::Error{"copy_failed", "Couldn't copy Nexus to " + utf8(target) + ". Close other Nexus windows and try again."};
    return target;
}

core::Result<std::string> request(const std::string& host, const std::string& path, const std::string& body) {
    struct Handle {
        HINTERNET h;
        ~Handle() {
            if (h) WinHttpCloseHandle(h);
        }
    };
    Handle session{WinHttpOpen(L"Nexus/0.2", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.h) return win_error("http_failed", "Couldn't open an internet connection");
    BOOL fast = TRUE;  // try IPv4 while IPv6 is still trying: without it, a PC with no IPv6 waits out the 5 s timeout
    WinHttpSetOption(session.h, WINHTTP_OPTION_IPV6_FAST_FALLBACK, &fast, sizeof fast);
    WinHttpSetTimeouts(session.h, 5000, 5000, 5000, 5000);
    Handle connection{WinHttpConnect(session.h, widen(host).c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0)};
    const bool post = !body.empty();
    Handle req{connection.h ? WinHttpOpenRequest(connection.h, post ? L"POST" : L"GET", widen(path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                                 WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                            : nullptr};
    const wchar_t* headers = post ? L"Content-Type: application/json\r\n" : WINHTTP_NO_ADDITIONAL_HEADERS;
    if (!req.h ||
        !WinHttpSendRequest(req.h, headers, post ? DWORD(-1) : 0, post ? const_cast<char*>(body.data()) : WINHTTP_NO_REQUEST_DATA,
                            DWORD(body.size()), DWORD(body.size()), 0) ||
        !WinHttpReceiveResponse(req.h, nullptr))
        return win_error("http_failed", "Couldn't reach " + host);

    DWORD status = 0, size = sizeof status;
    WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                        WINHTTP_NO_HEADER_INDEX);
    if (status != 200) return core::Error{status == 404 ? "not_found" : "http_failed", host + " answered HTTP " + std::to_string(status)};

    std::string out;
    for (DWORD available = 0; WinHttpQueryDataAvailable(req.h, &available) && available > 0;) {
        std::string chunk(available, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(req.h, chunk.data(), available, &read)) break;
        out.append(chunk, 0, read);
        if (out.size() > (4u << 20)) return core::Error{"http_failed", host + " sent more than Nexus expected"};
    }
    return out;
}

// "C:\...\JellyStrap-v1.0.0.exe" "%1"  ->  JellyStrap-v1.0.0
std::string handler_name(const std::wstring& command) {
    std::wstring exe = command;
    if (!exe.empty() && exe[0] == L'"') exe = exe.substr(1, exe.find(L'"', 1) - 1);
    else exe = exe.substr(0, exe.find(L' '));
    const auto stem = lower(fs::path(exe).stem().wstring());
    if (stem == L"robloxplayerbeta" || stem == L"robloxplayerlauncher") return "Roblox";
    return stem.empty() ? "nothing" : narrow(fs::path(exe).stem().wstring());
}

// ---------- link handler registration (HKCU only, never machine-wide) ----------

const wchar_t* const schemes[] = {L"roblox-player", L"roblox"};
const wchar_t* const saved_key = L"Software\\Nexus\\LinkHandlers";

std::optional<std::wstring> read_string(HKEY root, const std::wstring& key, const wchar_t* name) {
    DWORD size = 0;
    if (RegGetValueW(root, key.c_str(), name, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS) return std::nullopt;
    std::wstring value(size / sizeof(wchar_t), L'\0');
    if (RegGetValueW(root, key.c_str(), name, RRF_RT_REG_SZ, nullptr, value.data(), &size) != ERROR_SUCCESS) return std::nullopt;
    value.resize(wcslen(value.c_str()));
    return value;
}

bool write_string(const std::wstring& key, const wchar_t* name, const std::wstring& value) {
    return RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), name, REG_SZ, value.c_str(), DWORD((value.size() + 1) * sizeof(wchar_t))) ==
           ERROR_SUCCESS;
}

std::wstring command_key(const wchar_t* scheme) { return std::wstring(L"Software\\Classes\\") + scheme + L"\\shell\\open\\command"; }

core::Result<void> register_link_handler(const fs::path& exe) {
    const auto ours = L"\"" + exe.wstring() + L"\" \"%1\"";
    for (const auto* scheme : schemes) {
        const auto current = read_string(HKEY_CURRENT_USER, command_key(scheme), nullptr).value_or(L"");
        if (current == ours) continue;
        // Remember the handler we replace only the first time, so moving nexus.exe and re-registering keeps the original.
        if (!read_string(HKEY_CURRENT_USER, saved_key, scheme) && !write_string(saved_key, scheme, current))
            return win_error("register_failed", "Couldn't save the previous link handler");
        const auto base = std::wstring(L"Software\\Classes\\") + scheme;
        if (!write_string(base, nullptr, L"URL: Roblox Protocol") || !write_string(base, L"URL Protocol", L"") ||
            !write_string(command_key(scheme), nullptr, ours))
            return win_error("register_failed", "Couldn't register Nexus for Play buttons");
    }
    return {};
}

fs::path shortcut_path(ShortcutPlace place) {
    PWSTR dir = nullptr;
    const HRESULT hr = SHGetKnownFolderPath(place == ShortcutPlace::Desktop ? FOLDERID_Desktop : FOLDERID_Programs, 0, nullptr, &dir);
    fs::path out = SUCCEEDED(hr) ? fs::path(dir) / L"Nexus.lnk" : fs::path{};
    CoTaskMemFree(dir);
    return out;
}

struct ComScope {
    HRESULT hr;
    explicit ComScope(DWORD model) : hr(CoInitializeEx(nullptr, model)) {}
    ~ComScope() {
        if (SUCCEEDED(hr)) CoUninitialize();
    }
};

}  // namespace

fs::path win32::newest_version_dir(const wchar_t* exe) {
    const auto local_roblox = env_path(L"LOCALAPPDATA") / "Roblox";
    fs::path best;
    fs::file_time_type best_time{};
    std::error_code ec;
    std::vector<fs::path> roots{local_roblox, env_path(L"ProgramFiles(x86)") / "Roblox"};
    for (const auto& e : fs::directory_iterator(local_roblox.parent_path(), ec))
        if (e.path() != local_roblox && fs::is_directory(e.path() / "Versions", ec)) roots.push_back(e.path());
    ec.clear();
    for (const auto& root : roots) {
        for (const auto& e : fs::directory_iterator(root / "Versions", ec)) {
            const auto t = fs::last_write_time(e.path() / exe, ec);
            if (ec) continue;
            if (best.empty() || t > best_time) {
                best = e.path();
                best_time = t;
            }
        }
        ec.clear();
    }
    return best;
}

fs::path data_dir() {
    const auto local = win32::env_path(L"LOCALAPPDATA");
    return (local.empty() ? fs::temp_directory_path() : local) / "Nexus";
}

std::string utf8(const fs::path& p) { return narrow(p.wstring()); }

int own_pid() { return int(GetCurrentProcessId()); }

std::string machine_id() {
    wchar_t id[64] = {};
    DWORD size = sizeof id;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY,
                     nullptr, id, &size) != ERROR_SUCCESS)
        return {};
    return narrow(id);
}

std::string hmac_sha256(const std::string& key, const std::string& message) {
    unsigned char mac[32];
    if (!BCRYPT_SUCCESS(BCryptHash(BCRYPT_HMAC_SHA256_ALG_HANDLE, (PUCHAR)key.data(), ULONG(key.size()), (PUCHAR)message.data(),
                                   ULONG(message.size()), mac, sizeof mac)))
        return {};
    static const char digits[] = "0123456789abcdef";
    std::string hex;
    for (const unsigned char b : mac) {
        hex += digits[b >> 4];
        hex += digits[b & 15];
    }
    return hex;
}

core::Result<std::string> https_get(const std::string& host, const std::string& path) { return request(host, path, {}); }

core::Result<std::string> https_post_json(const std::string& host, const std::string& path, const std::string& json) {
    return request(host, path, json.empty() ? "{}" : json);
}

std::optional<Image> decode_image(const std::string& bytes) {
    ComScope com(COINIT_MULTITHREADED);  // usually called on a worker thread
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> rgba;
    UINT w = 0, h = 0;
    if (bytes.empty() || bytes.size() > (8u << 20) ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(const_cast<char*>(bytes.data())), DWORD(bytes.size()))) ||
        FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(factory->CreateFormatConverter(&rgba)) ||
        FAILED(rgba->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(rgba->GetSize(&w, &h)) || w == 0 || h == 0 || w > 1024 || h > 1024)
        return std::nullopt;
    Image img{int(w), int(h), std::vector<unsigned char>(std::size_t(w) * h * 4)};
    if (FAILED(rgba->CopyPixels(nullptr, w * 4, UINT(img.rgba.size()), img.rgba.data()))) return std::nullopt;
    return img;
}

void open_in_shell(const fs::path& p) { ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

void open_url(const std::string& url) { ShellExecuteW(nullptr, L"open", widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

void edit_text(const fs::path& p) {
    // "edit" opens AutoHotkey's chosen editor for .ahk; plain .txt has no edit verb, so Notepad.
    if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"edit", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32) return;
    ShellExecuteW(nullptr, L"open", L"notepad.exe", (L"\"" + p.wstring() + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
}

std::optional<fs::path> pick_file(const char* title, const std::vector<std::string>& extensions) {
    ComScope com(COINIT_APARTMENTTHREADED);
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return std::nullopt;
    std::wstring spec;
    for (const auto& e : extensions) spec += (spec.empty() ? L"*." : L";*.") + widen(e);
    const std::wstring name = widen(title);
    const COMDLG_FILTERSPEC filter{name.c_str(), spec.c_str()};
    if (!spec.empty()) dialog->SetFileTypes(1, &filter);
    dialog->SetTitle(name.c_str());
    dialog->SetOptions(FOS_FILEMUSTEXIST | FOS_FORCEFILESYSTEM);
    ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (FAILED(dialog->Show(GetActiveWindow())) || FAILED(dialog->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
        return std::nullopt;
    fs::path out(path);
    CoTaskMemFree(path);
    return out;
}

core::Result<void> move_to_trash(const fs::path& p) {
    std::wstring from = p.wstring();
    from.push_back(L'\0');  // the list ends with two zeros
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    if (SHFileOperationW(&op) != 0 || op.fAnyOperationsAborted)
        return core::Error{"trash_failed", "Couldn't move " + utf8(p.filename()) + " to the Recycle Bin"};
    return {};
}

LinkStatus link_status() {
    const auto command = read_string(HKEY_CLASSES_ROOT, L"roblox-player\\shell\\open\\command", nullptr);
    const auto current = lower(command.value_or(L""));
    const auto installed = lower((data_dir() / "nexus.exe").wstring());
    const auto self = lower(own_exe().wstring());
    return {!current.empty() && (current.find(installed) != std::wstring::npos || current.find(self) != std::wstring::npos),
            command ? handler_name(*command) : "nothing"};
}

std::optional<fs::path> program_to_update() {
    auto self = own_exe();
    std::error_code ec;
    if (!fs::is_regular_file(self, ec)) return std::nullopt;  // own_exe cuts a path longer than MAX_PATH short
    return self;
}

core::Result<void> take_links() {
    const auto exe = install_copy();
    if (!exe) return exe.error();
    return register_link_handler(exe.value());
}

core::Result<void> give_back_links() {
    for (const auto* scheme : schemes) {
        const auto saved = read_string(HKEY_CURRENT_USER, saved_key, scheme);
        if (!saved) continue;  // we never replaced this one
        const auto base = std::wstring(L"Software\\Classes\\") + scheme;
        const bool ok = saved->empty() ? RegDeleteTreeW(HKEY_CURRENT_USER, base.c_str()) == ERROR_SUCCESS
                                       : write_string(command_key(scheme), nullptr, *saved);
        if (!ok) return win_error("unregister_failed", "Couldn't give Play buttons back");
        RegDeleteKeyValueW(HKEY_CURRENT_USER, saved_key, scheme);
    }
    return {};
}

core::Result<void> start_studio() {
    const auto dir = win32::newest_version_dir(L"RobloxStudioBeta.exe");
    if (dir.empty()) return core::Error{"not_installed", "Roblox Studio isn't installed. Get it from create.roblox.com, then try again."};
    std::wstring command = L"\"" + (dir / "RobloxStudioBeta.exe").wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &pi))
        return win_error("start_failed", "Couldn't start Roblox Studio");
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return {};
}

bool roblox_running() {
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e))
        found = _wcsicmp(e.szExeFile, L"RobloxPlayerBeta.exe") == 0;
    CloseHandle(snap);
    return found;
}

fs::path roblox_settings_file() { return win32::env_path(L"LOCALAPPDATA") / "Roblox" / "GlobalBasicSettings_13.xml"; }

bool shortcuts_supported() { return true; }

bool shortcut_exists(ShortcutPlace place) {
    std::error_code ec;
    const auto p = shortcut_path(place);
    return !p.empty() && fs::exists(p, ec);
}

core::Result<void> add_shortcut(ShortcutPlace place) {
    const auto exe = install_copy();
    if (!exe) return exe.error();
    const auto lnk = shortcut_path(place);
    if (lnk.empty()) return core::Error{"shortcut_failed", "Windows didn't say where that folder is"};
    ComScope com(COINIT_APARTMENTTHREADED);
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> file;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link));
    if (SUCCEEDED(hr)) {
        link->SetPath(exe.value().c_str());
        link->SetWorkingDirectory(exe.value().parent_path().c_str());
        link->SetDescription(L"Nexus, a Roblox launcher");
        link->SetIconLocation(exe.value().c_str(), 0);
        hr = link.As(&file);
    }
    if (SUCCEEDED(hr)) hr = file->Save(lnk.c_str(), TRUE);
    if (FAILED(hr)) return core::Error{"shortcut_failed", "Couldn't make the shortcut (Windows error " + std::to_string(static_cast<unsigned long>(hr)) + ")"};
    return {};
}

core::Result<int> start_program(const fs::path& p) {
    std::error_code ec;
    if (!fs::exists(p, ec)) return core::Error{"missing", utf8(p.filename()) + " isn't there any more"};
    std::wstring command = L"\"" + p.wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, p.parent_path().c_str(), &si, &pi))
        return win_error("start_failed", "Couldn't start " + utf8(p.filename()));
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return int(pi.dwProcessId);
}

void close_program(int pid) {
    EnumWindows(
        [](HWND h, LPARAM want) -> BOOL {
            DWORD owner = 0;
            GetWindowThreadProcessId(h, &owner);
            if (owner == DWORD(want) && IsWindowVisible(h) && !GetWindow(h, GW_OWNER)) PostMessageW(h, WM_CLOSE, 0, 0);
            return TRUE;
        },
        LPARAM(pid));
}

bool macros_allowed() { return true; }
bool screen_allowed() { return true; }

// ---------- Discord ----------

DiscordPipe::DiscordPipe() : handle_(std::intptr_t(INVALID_HANDLE_VALUE)) {}
DiscordPipe::~DiscordPipe() { close(); }

void DiscordPipe::close() {
    if (handle_ != std::intptr_t(INVALID_HANDLE_VALUE)) CloseHandle(HANDLE(handle_));
    handle_ = std::intptr_t(INVALID_HANDLE_VALUE);
}

bool DiscordPipe::send(int opcode, const std::string& json) {
    if (handle_ == std::intptr_t(INVALID_HANDLE_VALUE)) return false;
    std::string frame(8, '\0');
    const auto put = [&](int at, std::uint32_t v) {
        for (int i = 0; i < 4; ++i) frame[std::size_t(at + i)] = char((v >> (8 * i)) & 0xFF);
    };
    put(0, std::uint32_t(opcode));
    put(4, std::uint32_t(json.size()));
    frame += json;
    DWORD wrote = 0;
    if (!WriteFile(HANDLE(handle_), frame.data(), DWORD(frame.size()), &wrote, nullptr) || wrote != frame.size()) {
        close();
        return false;
    }
    // Discord answers every frame; read the answers so its side of the pipe never fills up.
    for (DWORD avail = 0; PeekNamedPipe(HANDLE(handle_), nullptr, 0, nullptr, &avail, nullptr) && avail > 0;) {
        std::string sink(std::min<DWORD>(avail, 1 << 16), '\0');
        DWORD got = 0;
        if (!ReadFile(HANDLE(handle_), sink.data(), DWORD(sink.size()), &got, nullptr)) break;
    }
    return true;
}

bool DiscordPipe::open(const std::string& handshake) {
    if (handle_ != std::intptr_t(INVALID_HANDLE_VALUE)) return true;
    for (int i = 0; i < 10 && handle_ == std::intptr_t(INVALID_HANDLE_VALUE); ++i) {
        const auto name = L"\\\\.\\pipe\\discord-ipc-" + std::to_wstring(i);
        handle_ = std::intptr_t(CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr));
    }
    return send(0, handshake);
}

}  // namespace nexus::platform
