#pragma once

// Helpers shared by the Windows platform files. Include only from src/platform/win32.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <filesystem>
#include <string>

#include "core/result.hpp"

namespace nexus::platform::win32 {

inline std::filesystem::path env_path(const wchar_t* name) {
    wchar_t buf[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(name, buf, MAX_PATH);
    return n == 0 || n >= MAX_PATH ? std::filesystem::path{} : std::filesystem::path(buf);
}

inline std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring out(std::size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
    return out;
}

inline std::string narrow(const std::wstring& s) {
    if (s.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(std::size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

inline core::Error win_error(const char* code, const std::string& what) {
    return core::Error{code, what + " (Windows error " + std::to_string(GetLastError()) + ")"};
}

// Newest Versions\version-* folder holding `exe`, across Roblox's own folders and other launchers'
// (Bloxstrap-style tools keep their own Versions folder under %LOCALAPPDATA%).
std::filesystem::path newest_version_dir(const wchar_t* exe);

bool is_roblox_window(HWND h);  // its program is RobloxPlayerBeta.exe

}  // namespace nexus::platform::win32
