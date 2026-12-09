#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace nexus::core {

// shortcut: reads one field out of a small, trusted-shape JSON answer; swap for nlohmann/json once loadout files land.
namespace json_detail {

inline int hex4(const std::string& s, std::size_t at) {
    if (at + 4 > s.size()) return -1;
    int v = 0;
    for (std::size_t i = at; i < at + 4; ++i) {
        const char c = s[i];
        const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return -1;
        v = v * 16 + d;
    }
    return v;
}

inline void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
        out += char(cp);
    } else if (cp < 0x800) {
        out += char(0xC0 | (cp >> 6));
        out += char(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += char(0xE0 | (cp >> 12));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    } else {
        out += char(0xF0 | (cp >> 18));
        out += char(0x80 | ((cp >> 12) & 0x3F));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    }
}

// Position just after `"key":` (and any spaces), searching from `from`.
inline std::optional<std::size_t> value_at(const std::string& s, const std::string& key, std::size_t from) {
    const auto k = s.find("\"" + key + "\"", from);
    if (k == std::string::npos) return std::nullopt;
    auto i = s.find_first_not_of(" \t\r\n", k + key.size() + 2);
    if (i == std::string::npos || s[i] != ':') return std::nullopt;
    i = s.find_first_not_of(" \t\r\n", i + 1);
    if (i == std::string::npos) return std::nullopt;
    return i;
}

// The JSON string whose opening quote is at `at`, unescaped to UTF-8; `end` is set just past its closing quote.
inline std::optional<std::string> read_string(const std::string& s, std::size_t at, std::size_t& end) {
    std::string out;
    for (std::size_t i = at + 1; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '"') {
            end = i + 1;
            return out;
        }
        if (c != '\\') {
            out += c;
            continue;
        }
        if (++i >= s.size()) break;
        switch (s[i]) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u': {
                int cp = json_detail::hex4(s, i + 1);
                if (cp < 0) return std::nullopt;
                i += 4;
                if (cp >= 0xD800 && cp < 0xDC00 && i + 2 < s.size() && s[i + 1] == '\\' && s[i + 2] == 'u') {
                    const int lo = json_detail::hex4(s, i + 3);
                    if (lo >= 0xDC00 && lo < 0xE000) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        i += 6;
                    }
                }
                json_detail::append_utf8(out, std::uint32_t(cp));
                break;
            }
            default: out += s[i];  // \" \\ \/
        }
    }
    return std::nullopt;
}

}  // namespace json_detail

// The first string value of `key` at or after `from`, unescaped to UTF-8.
inline std::optional<std::string> json_string_field(const std::string& s, const std::string& key, std::size_t from = 0) {
    auto at = json_detail::value_at(s, key, from);
    if (!at || s[*at] != '"') return std::nullopt;
    std::size_t end = 0;
    return json_detail::read_string(s, *at, end);
}

// The first non-negative integer value of `key`.
inline std::optional<std::int64_t> json_int_field(const std::string& s, const std::string& key, std::size_t from = 0) {
    auto at = json_detail::value_at(s, key, from);
    if (!at) return std::nullopt;
    std::int64_t v = 0;
    std::size_t i = *at, digits = 0;
    for (; i < s.size() && s[i] >= '0' && s[i] <= '9' && digits < 18; ++i, ++digits) v = v * 10 + (s[i] - '0');
    if (digits == 0) return std::nullopt;
    return v;
}

}  // namespace nexus::core
