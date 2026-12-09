#pragma once

#include <cctype>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace nexus::contracts {

// Keys a macro can press or watch. Each platform maps them to its own key codes.
enum class Key : int {
    None = 0,
    A, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    D0, D1, D2, D3, D4, D5, D6, D7, D8, D9,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12, F13, F14, F15, F16, F17, F18, F19, F20, F21, F22, F23, F24,
    Space, Enter, Tab, Escape, Backspace, Delete, Insert, Home, End, PageUp, PageDown,
    Up, Down, Left, Right, Shift, Ctrl, Alt, CapsLock,
    Minus, Equals, Comma, Period, Slash, Semicolon, Quote, Backslash, LeftBracket, RightBracket, Backtick,
    Count
};

inline constexpr std::pair<std::string_view, Key> key_words[] = {
    {"space", Key::Space}, {"enter", Key::Enter}, {"return", Key::Enter}, {"tab", Key::Tab}, {"esc", Key::Escape},
    {"escape", Key::Escape}, {"backspace", Key::Backspace}, {"delete", Key::Delete}, {"del", Key::Delete},
    {"insert", Key::Insert}, {"home", Key::Home}, {"end", Key::End}, {"pageup", Key::PageUp}, {"pagedown", Key::PageDown},
    {"up", Key::Up}, {"down", Key::Down}, {"left", Key::Left}, {"right", Key::Right}, {"shift", Key::Shift},
    {"ctrl", Key::Ctrl}, {"control", Key::Ctrl}, {"alt", Key::Alt}, {"capslock", Key::CapsLock},
    {"minus", Key::Minus}, {"-", Key::Minus}, {"equals", Key::Equals}, {"=", Key::Equals}, {"comma", Key::Comma},
    {",", Key::Comma}, {"period", Key::Period}, {".", Key::Period}, {"slash", Key::Slash}, {"/", Key::Slash},
    {"semicolon", Key::Semicolon}, {";", Key::Semicolon}, {"quote", Key::Quote}, {"'", Key::Quote},
    {"backslash", Key::Backslash}, {"\\", Key::Backslash}, {"lbracket", Key::LeftBracket}, {"[", Key::LeftBracket},
    {"rbracket", Key::RightBracket}, {"]", Key::RightBracket}, {"backtick", Key::Backtick}, {"`", Key::Backtick},
};

// "e", "F6", "Space": any case.
inline std::optional<Key> key_from_name(std::string_view name) {
    std::string s(name);
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (s.size() == 1 && s[0] >= 'a' && s[0] <= 'z') return Key(int(Key::A) + (s[0] - 'a'));
    if (s.size() == 1 && s[0] >= '0' && s[0] <= '9') return Key(int(Key::D0) + (s[0] - '0'));
    if (s.size() >= 2 && s.size() <= 3 && s[0] == 'f') {
        int n = 0;
        for (std::size_t i = 1; i < s.size(); ++i) {
            if (s[i] < '0' || s[i] > '9') return std::nullopt;
            n = n * 10 + (s[i] - '0');
        }
        if (n >= 1 && n <= 24) return Key(int(Key::F1) + n - 1);
        return std::nullopt;
    }
    for (const auto& [word, key] : key_words)
        if (word == s) return key;
    return std::nullopt;
}

// For people: "E", "F6", "Space".
inline std::string key_label(Key k) {
    const int v = int(k);
    if (v >= int(Key::A) && v <= int(Key::Z)) return std::string(1, char('A' + v - int(Key::A)));
    if (v >= int(Key::D0) && v <= int(Key::D9)) return std::string(1, char('0' + v - int(Key::D0)));
    if (v >= int(Key::F1) && v <= int(Key::F24)) return "F" + std::to_string(v - int(Key::F1) + 1);
    for (const auto& [word, key] : key_words)
        if (key == k && word.size() > 1) {
            std::string out(word);
            out[0] = char(std::toupper(static_cast<unsigned char>(out[0])));
            return out;
        }
    return "?";
}

}  // namespace nexus::contracts
