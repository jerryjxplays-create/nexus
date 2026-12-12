#include "modules/launch/link_parser.hpp"

#include <algorithm>
#include <cctype>
#include <regex>
#include <string>

#include "core/json_peek.hpp"

namespace nexus::launch {

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// roblox-player links carry the place inside a percent-encoded placelauncherurl.
std::string percent_decode(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && hex(s[i + 1]) >= 0 && hex(s[i + 2]) >= 0) {
            out += static_cast<char>(hex(s[i + 1]) * 16 + hex(s[i + 2]));
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

// Value of `key=` (key in lower case, matched case-insensitively and only at a word boundary).
std::string param(const std::string& decoded, const std::string& lowered, const std::string& key) {
    const auto needle = key + "=";
    auto pos = lowered.find(needle);
    while (pos != std::string::npos && pos > 0 && std::isalnum(static_cast<unsigned char>(lowered[pos - 1])))
        pos = lowered.find(needle, pos + 1);
    if (pos == std::string::npos) return {};
    const auto start = pos + needle.size();
    const auto end = decoded.find_first_of("&+?#/ ", start);
    return decoded.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

}  // namespace

core::Result<contracts::LaunchRequest> parse_launch_link(std::string_view link) {
    // The raw link is passed on to the client's command line, so no quotes or control characters.
    if (link.size() > 8192 || std::ranges::any_of(link, [](unsigned char c) { return c == '"' || c < 0x20; }))
        return core::Error{"bad_link", "launch link has unexpected characters"};
    const auto decoded = percent_decode(link);
    const auto lowered = lower(decoded);
    if (!lowered.starts_with("roblox-player:") && !lowered.starts_with("roblox:"))
        return core::Error{"bad_link", "not a Roblox launch link"};

    contracts::LaunchRequest req;
    const auto place = param(decoded, lowered, "placeid");
    if (!place.empty()) {
        if (place.size() > 18 || !std::ranges::all_of(place, [](unsigned char c) { return std::isdigit(c); }))
            return core::Error{"bad_link", "place id is not a number"};
        req.place_id = std::stoll(place);
    }
    auto server = param(decoded, lowered, "gameinstanceid");
    if (server.empty()) server = param(decoded, lowered, "gameid");
    if (server.size() > 64 || !std::ranges::all_of(server, [](unsigned char c) { return std::isalnum(c) || c == '-'; }))
        return core::Error{"bad_link", "server id has unexpected characters"};
    req.server_id = std::move(server);
    return req;
}

std::optional<PlaceReference> parse_place_reference(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return std::nullopt;
    text = text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
    auto digits_at = [&](const std::string& s, std::size_t at) {
        std::size_t end = at;
        while (end < s.size() && std::isdigit(static_cast<unsigned char>(s[end]))) ++end;
        return s.substr(at, end - at);
    };
    auto to_id = [](const std::string& d) -> std::optional<std::int64_t> {
        if (d.empty() || d.size() > 18) return std::nullopt;
        const auto v = std::stoll(d);
        return v > 0 ? std::optional<std::int64_t>(v) : std::nullopt;
    };

    const std::string s(text);
    if (std::ranges::all_of(s, [](unsigned char c) { return std::isdigit(c); })) {
        if (auto id = to_id(s)) return PlaceReference{*id, {}};
        return std::nullopt;
    }
    const auto lowered = lower(s);
    if (const auto g = lowered.find("roblox.com/games/"); g != std::string::npos) {
        const auto at = g + std::string_view("roblox.com/games/").size();
        const auto d = digits_at(s, at);
        auto id = to_id(d);
        if (!id) return std::nullopt;
        std::string name;
        if (at + d.size() < s.size() && s[at + d.size()] == '/') {
            const auto start = at + d.size() + 1;
            name = percent_decode(s.substr(start, s.find_first_of("/?#", start) - start));
            std::ranges::replace(name, '-', ' ');
        }
        return PlaceReference{*id, name};
    }
    if (lowered.starts_with("roblox")) {
        auto req = parse_launch_link(s);
        if (req && req.value().place_id > 0) return PlaceReference{req.value().place_id, {}};
    }
    return std::nullopt;
}

std::optional<contracts::evt::GameJoined> parse_join_line(std::string_view line) {
    // shortcut: matches the "! Joining game '<job>' place <id> at <ip>" line; recheck against current client logs before M2.
    static const std::regex re(R"(Joining game '([0-9A-Za-z-]+)' place (\d{1,18}) at ([0-9.]+))");
    std::match_results<std::string_view::const_iterator> m;
    if (!std::regex_search(line.begin(), line.end(), m, re)) return std::nullopt;
    return contracts::evt::GameJoined{std::stoll(m[2].str()), m[1].str(), m[3].str()};
}

std::optional<std::string> parse_server_line(std::string_view line) {
    if (line.find("serverId: ") == std::string_view::npos) return std::nullopt;  // most lines: skip the regex
    static const std::regex re(R"(serverId: (\d{1,3}(?:\.\d{1,3}){3})\|\d+)");
    std::match_results<std::string_view::const_iterator> m;
    if (!std::regex_search(line.begin(), line.end(), m, re)) return std::nullopt;
    return m[1].str();
}

std::string server_place(const std::string& ipinfo_json) {
    std::string out, last;
    for (const char* key : {"city", "region", "country"}) {
        const auto part = core::json_string_field(ipinfo_json, key).value_or("");
        if (part.empty() || part == last) continue;  // "Singapore, Singapore" once is enough
        out += (out.empty() ? "" : ", ") + part;
        last = part;
    }
    return out;
}

}  // namespace nexus::launch
