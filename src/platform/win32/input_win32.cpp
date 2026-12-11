// Macro input on Windows: SendInput with scan codes (what games read), only while Roblox is the window in front.
#include "platform/os.hpp"

#include "modules/macros/macro.hpp"
#include "platform/win32/win32_util.hpp"

#include <timeapi.h>

#include <algorithm>
#include <chrono>
#include <thread>
#include <vector>

namespace nexus::platform {

namespace fs = std::filesystem;
using macros::Key;

namespace {

struct Vk {
    WORD code;
    bool extended;
};

Vk vk_of(Key k) {
    const int v = int(k);
    if (v >= int(Key::A) && v <= int(Key::Z)) return {WORD('A' + v - int(Key::A)), false};
    if (v >= int(Key::D0) && v <= int(Key::D9)) return {WORD('0' + v - int(Key::D0)), false};
    if (v >= int(Key::F1) && v <= int(Key::F24)) return {WORD(VK_F1 + v - int(Key::F1)), false};
    switch (k) {
        case Key::Space: return {VK_SPACE, false};
        case Key::Enter: return {VK_RETURN, false};
        case Key::Tab: return {VK_TAB, false};
        case Key::Escape: return {VK_ESCAPE, false};
        case Key::Backspace: return {VK_BACK, false};
        case Key::Delete: return {VK_DELETE, true};
        case Key::Insert: return {VK_INSERT, true};
        case Key::Home: return {VK_HOME, true};
        case Key::End: return {VK_END, true};
        case Key::PageUp: return {VK_PRIOR, true};
        case Key::PageDown: return {VK_NEXT, true};
        case Key::Up: return {VK_UP, true};
        case Key::Down: return {VK_DOWN, true};
        case Key::Left: return {VK_LEFT, true};
        case Key::Right: return {VK_RIGHT, true};
        case Key::Shift: return {VK_LSHIFT, false};
        case Key::Ctrl: return {VK_LCONTROL, false};
        case Key::Alt: return {VK_LMENU, false};
        case Key::CapsLock: return {VK_CAPITAL, false};
        case Key::Minus: return {VK_OEM_MINUS, false};
        case Key::Equals: return {VK_OEM_PLUS, false};
        case Key::Comma: return {VK_OEM_COMMA, false};
        case Key::Period: return {VK_OEM_PERIOD, false};
        case Key::Slash: return {VK_OEM_2, false};
        case Key::Semicolon: return {VK_OEM_1, false};
        case Key::Quote: return {VK_OEM_7, false};
        case Key::Backslash: return {VK_OEM_5, false};
        case Key::LeftBracket: return {VK_OEM_4, false};
        case Key::RightBracket: return {VK_OEM_6, false};
        case Key::Backtick: return {VK_OEM_3, false};
        default: return {0, false};
    }
}

class Win32Input final : public macros::Input {
public:
    Win32Input() { timeBeginPeriod(1); }  // 1 ms sleeps instead of 15.6 ms, so "wait 0.05" means 50 ms
    ~Win32Input() override { timeEndPeriod(1); }

    bool in_front() override {
        const HWND h = GetForegroundWindow();
        if (h != window_) {  // checking the process is slow; the window in front rarely changes
            window_ = h;
            roblox_ = h && win32::is_roblox_window(h);
        }
        return roblox_;
    }
    bool held(Key k) override {
        const WORD vk = k == Key::Shift ? WORD(VK_SHIFT) : k == Key::Ctrl ? WORD(VK_CONTROL) : k == Key::Alt ? WORD(VK_MENU) : vk_of(k).code;
        return vk && (GetAsyncKeyState(vk) & 0x8000) != 0;
    }
    void key(Key k, bool down) override {
        const Vk v = vk_of(k);
        if (!v.code) return;
        INPUT in{};
        in.type = INPUT_KEYBOARD;
        in.ki.wScan = WORD(MapVirtualKeyW(v.code, MAPVK_VK_TO_VSC));
        in.ki.dwFlags = KEYEVENTF_SCANCODE | (v.extended ? KEYEVENTF_EXTENDEDKEY : 0) | (down ? 0 : KEYEVENTF_KEYUP);
        SendInput(1, &in, sizeof in);
    }
    void mouse(int button, bool down) override {
        static constexpr DWORD flags[3][2] = {{MOUSEEVENTF_LEFTUP, MOUSEEVENTF_LEFTDOWN},
                                              {MOUSEEVENTF_RIGHTUP, MOUSEEVENTF_RIGHTDOWN},
                                              {MOUSEEVENTF_MIDDLEUP, MOUSEEVENTF_MIDDLEDOWN}};
        INPUT in{};
        in.type = INPUT_MOUSE;
        in.mi.dwFlags = flags[std::clamp(button, 0, 2)][down ? 1 : 0];
        SendInput(1, &in, sizeof in);
    }
    void move(int x, int y) override {
        // x, y count pixels from the top-left of Roblox's window; SendInput wants 0..65535 across every screen.
        POINT p{x, y};
        if (window_) ClientToScreen(window_, &p);
        const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN), vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        const int vw = std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN) - 1), vh = std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN) - 1);
        INPUT in{};
        in.type = INPUT_MOUSE;
        in.mi.dx = LONG((p.x - vx) * 65535LL / vw);
        in.mi.dy = LONG((p.y - vy) * 65535LL / vh);
        in.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
        SendInput(1, &in, sizeof in);
    }
    void scroll(int notches) override {
        INPUT in{};
        in.type = INPUT_MOUSE;
        in.mi.dwFlags = MOUSEEVENTF_WHEEL;
        in.mi.mouseData = DWORD(notches * WHEEL_DELTA);
        SendInput(1, &in, sizeof in);
    }
    void text(const std::string& utf8) override {
        std::vector<INPUT> ins;
        for (const wchar_t c : win32::widen(utf8)) {
            INPUT in{};
            in.type = INPUT_KEYBOARD;
            in.ki.wScan = WORD(c);
            in.ki.dwFlags = KEYEVENTF_UNICODE;
            ins.push_back(in);
            in.ki.dwFlags |= KEYEVENTF_KEYUP;
            ins.push_back(in);
        }
        if (!ins.empty()) SendInput(UINT(ins.size()), ins.data(), sizeof(INPUT));
    }
    void sleep(int ms) override { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

private:
    HWND window_ = nullptr;
    bool roblox_ = false;
};

// AutoHotkey's own installer puts v2 in <dir>\v2 and v1 in <dir> or <dir>\v1.x, for all users or just this one.
fs::path find_autohotkey(bool v2) {
    std::vector<fs::path> roots;
    for (const HKEY hive : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        wchar_t buf[MAX_PATH];
        DWORD size = sizeof buf;
        if (RegGetValueW(hive, L"SOFTWARE\\AutoHotkey", L"InstallDir", RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS) roots.emplace_back(buf);
    }
    if (const auto pf = win32::env_path(L"ProgramW6432"); !pf.empty()) roots.push_back(pf / "AutoHotkey");
    if (const auto pf = win32::env_path(L"ProgramFiles"); !pf.empty()) roots.push_back(pf / "AutoHotkey");
    if (const auto local = win32::env_path(L"LOCALAPPDATA"); !local.empty()) roots.push_back(local / "Programs" / "AutoHotkey");
    std::error_code ec;
    for (const auto& root : roots) {
        std::vector<fs::path> candidates;
        if (v2) {
            candidates = {root / "v2" / "AutoHotkey64.exe", root / "v2" / "AutoHotkey32.exe"};
        } else {
            candidates = {root / "AutoHotkeyU64.exe", root / "AutoHotkeyU32.exe"};
            for (const auto& e : fs::directory_iterator(root, ec))
                if (e.path().filename().string().starts_with("v1")) candidates.push_back(e.path() / "AutoHotkeyU64.exe");
            ec.clear();
        }
        for (const auto& c : candidates)
            if (fs::exists(c, ec)) return c;
    }
    return {};
}

}  // namespace

bool win32::is_roblox_window(HWND h) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return false;
    wchar_t path[MAX_PATH];
    DWORD n = MAX_PATH;
    const bool ok = QueryFullProcessImageNameW(p, 0, path, &n);
    CloseHandle(p);
    return ok && _wcsicmp(fs::path(std::wstring(path, n)).filename().c_str(), L"RobloxPlayerBeta.exe") == 0;
}

std::unique_ptr<macros::Input> roblox_input() { return std::make_unique<Win32Input>(); }

bool autohotkey_installed(bool v2) { return !find_autohotkey(v2).empty(); }

core::Result<std::shared_ptr<void>> run_autohotkey(const fs::path& script, bool v2) {
    const auto exe = find_autohotkey(v2);
    if (exe.empty()) return core::Error{"no_autohotkey", v2 ? "AutoHotkey v2 isn't installed" : "AutoHotkey v1 isn't installed"};
    // A job that ends the script, and anything it starts, when Nexus lets go of it or closes.
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (!job) return win32::win_error("start_failed", "Couldn't start AutoHotkey");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
    std::wstring command = L"\"" + exe.wstring() + L"\" \"" + script.wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, script.parent_path().c_str(), &si, &pi)) {
        const auto err = win32::win_error("start_failed", "Couldn't start AutoHotkey");
        CloseHandle(job);
        return err;
    }
    AssignProcessToJobObject(job, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return std::shared_ptr<void>(job, [](void* h) { CloseHandle(h); });
}

}  // namespace nexus::platform
