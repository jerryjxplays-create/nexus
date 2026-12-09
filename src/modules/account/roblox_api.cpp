#include "modules/account/roblox_api.hpp"

#include <algorithm>
#include <cctype>

#include "core/json.hpp"

namespace nexus::account {

namespace {

// Text from the web that ends up on screen and in files: one line, bounded length.
std::string clean(std::string s, std::size_t max) {
    for (auto& c : s)
        if (static_cast<unsigned char>(c) < 0x20) c = ' ';
    if (s.size() > max) {
        std::size_t cut = max;
        while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) --cut;  // don't split a UTF-8 character
        s.resize(cut);
    }
    return s;
}

}  // namespace

bool valid_username(const std::string& s) {
    return s.size() >= 3 && s.size() <= 20 && std::ranges::all_of(s, [](unsigned char c) { return std::isalnum(c) || c == '_'; });
}

std::string lookup_body(const std::string& username) {
    return "{\"usernames\":[" + core::json_quote(username) + "],\"excludeBannedUsers\":true}";
}

core::Result<User> parse_lookup(const std::string& json) {
    const auto j = core::Json::parse(json);
    if (!j) return core::Error{"bad_answer", "Roblox sent an answer Nexus couldn't read."};
    const auto& u = (*j)["data"][0];
    const auto id = u["id"].integer();
    if (!id || *id <= 0) return core::Error{"no_user", "There's no Roblox account with that username."};
    User out{*id, clean(u["name"].string(), 40), clean(u["displayName"].string(), 40)};
    if (out.display_name.empty()) out.display_name = out.name;
    return out;
}

std::string headshot_path(std::int64_t user_id) {
    return "/v1/users/avatar-headshot?userIds=" + std::to_string(user_id) + "&size=150x150&format=Png&isCircular=false";
}

namespace {

// Only Roblox's own image servers, over HTTPS.
std::optional<Url> roblox_image(const std::string& url) {
    const std::string scheme = "https://";
    if (!url.starts_with(scheme)) return std::nullopt;
    const auto slash = url.find('/', scheme.size());
    if (slash == std::string::npos) return std::nullopt;
    Url out{url.substr(scheme.size(), slash - scheme.size()), url.substr(slash)};
    const bool roblox_host = out.host.ends_with(".rbxcdn.com") &&
                             std::ranges::all_of(out.host, [](unsigned char c) { return std::isalnum(c) || c == '.' || c == '-'; });
    if (!roblox_host || out.path.find_first_of(" \r\n") != std::string::npos) return std::nullopt;
    return out;
}

}  // namespace

std::optional<Url> parse_image_url(const std::string& json) {
    const auto j = core::Json::parse(json);
    if (!j) return std::nullopt;
    return roblox_image((*j)["data"][0]["imageUrl"].string());
}

std::string game_icons_path(const std::vector<std::int64_t>& place_ids) {
    std::string ids;
    for (const auto id : place_ids) ids += (ids.empty() ? "" : ",") + std::to_string(id);
    return "/v1/places/gameicons?placeIds=" + ids + "&returnPolicy=PlaceHolder&size=150x150&format=Png&isCircular=false";
}

std::vector<std::pair<std::int64_t, Url>> parse_game_icons(const std::string& json) {
    std::vector<std::pair<std::int64_t, Url>> out;
    const auto j = core::Json::parse(json);
    if (!j) return out;
    for (const auto& g : (*j)["data"].items) {
        const auto place = g["targetId"].integer();
        if (auto url = roblox_image(g["imageUrl"].string()); place && *place > 0 && url) out.emplace_back(*place, std::move(*url));
    }
    return out;
}

std::string favorites_path(std::int64_t user_id) {
    return "/v2/users/" + std::to_string(user_id) + "/favorite/games?accessFilter=2&limit=50&sortOrder=Desc";
}

std::vector<FavoriteGame> parse_favorites(const std::string& json) {
    std::vector<FavoriteGame> out;
    const auto j = core::Json::parse(json);
    if (!j) return out;
    for (const auto& g : (*j)["data"].items) {
        const auto place = g["rootPlace"]["id"].integer();
        if (place && *place > 0) out.push_back({*place, clean(g["name"].string(), 120)});
    }
    return out;
}

}  // namespace nexus::account
