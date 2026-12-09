#pragma once

#include <cctype>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/json_peek.hpp"

namespace nexus::core {

// A parsed JSON value: small and strict, for answers from web APIs and Nexus's own files.
struct Json {
    enum class Kind { Null, Bool, Number, String, Array, Object };
    Kind kind = Kind::Null;
    bool flag = false;
    std::string text;  // String: the value. Number: the number as written, so 64-bit ids stay exact.
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> fields;

    // A Null when the key or index isn't there, so lookups chain: j["data"][0]["id"].
    const Json& operator[](std::string_view key) const {
        for (const auto& [k, v] : fields)
            if (k == key) return v;
        return null_value();
    }
    const Json& operator[](std::size_t i) const { return i < items.size() ? items[i] : null_value(); }

    std::optional<std::int64_t> integer() const {
        std::int64_t v = 0;
        if (kind != Kind::Number) return std::nullopt;
        const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), v);
        if (ec != std::errc{} || end != text.data() + text.size()) return std::nullopt;
        return v;
    }
    std::string string() const { return kind == Kind::String ? text : std::string{}; }

    static std::optional<Json> parse(const std::string& s);

private:
    static const Json& null_value() {
        static const Json n;
        return n;
    }
};

namespace json_detail {

struct Parser {
    const std::string& s;
    std::size_t i = 0;
    int depth = 0;

    void ws() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
    }
    bool at(char c) {
        ws();
        if (i < s.size() && s[i] == c) return ++i, true;
        return false;
    }
    bool word(std::string_view w) {
        if (s.compare(i, w.size(), w) != 0) return false;
        i += w.size();
        return true;
    }
    bool string(std::string& out) {
        ws();
        if (i >= s.size() || s[i] != '"') return false;
        std::size_t end = 0;
        auto r = read_string(s, i, end);
        if (!r) return false;
        out = std::move(*r);
        i = end;
        return true;
    }
    bool number(Json& v) {
        const std::size_t start = i;
        while (i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) || s[i] == '-' || s[i] == '+' || s[i] == '.' || s[i] == 'e' || s[i] == 'E')) ++i;
        if (i == start) return false;
        v.text = s.substr(start, i - start);
        char* end = nullptr;
        std::strtod(v.text.c_str(), &end);  // not from_chars: older macOS libc++ lacks it for doubles
        v.kind = Json::Kind::Number;
        return end == v.text.c_str() + v.text.size();
    }
    bool value(Json& v) {
        if (++depth > 64) return false;
        ws();
        bool ok = false;
        if (i >= s.size()) {
        } else if (s[i] == '"') {
            v.kind = Json::Kind::String;
            ok = string(v.text);
        } else if (s[i] == '[') {
            ++i;
            v.kind = Json::Kind::Array;
            ok = at(']');
            while (!ok) {
                Json item;
                if (!value(item)) break;
                v.items.push_back(std::move(item));
                if (at(']')) ok = true;
                else if (!at(',')) break;
            }
        } else if (s[i] == '{') {
            ++i;
            v.kind = Json::Kind::Object;
            ok = at('}');
            while (!ok) {
                std::string key;
                Json item;
                if (!string(key) || !at(':') || !value(item)) break;
                v.fields.emplace_back(std::move(key), std::move(item));
                if (at('}')) ok = true;
                else if (!at(',')) break;
            }
        } else if (word("true")) {
            v.kind = Json::Kind::Bool;
            v.flag = ok = true;
        } else if (word("false")) {
            v.kind = Json::Kind::Bool;
            ok = true;
        } else if (word("null")) {
            ok = true;
        } else {
            ok = number(v);
        }
        --depth;
        return ok;
    }
};

}  // namespace json_detail

inline std::optional<Json> Json::parse(const std::string& s) {
    json_detail::Parser p{s};
    Json v;
    if (!p.value(v)) return std::nullopt;
    p.ws();
    if (p.i != s.size()) return std::nullopt;
    return v;
}

// "text" with quotes, backslashes and control characters escaped, ready to put in JSON.
inline std::string json_quote(std::string_view s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\', out += c;
        else if (c == '\n') out += "\\n";
        else if (c == '\t') out += "\\t";
        else if (static_cast<unsigned char>(c) < 0x20) {
            const char* hex = "0123456789abcdef";
            out += "\\u00";
            out += hex[(c >> 4) & 15];
            out += hex[c & 15];
        } else out += c;
    }
    return out + "\"";
}

}  // namespace nexus::core
