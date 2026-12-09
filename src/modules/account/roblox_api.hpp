#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/result.hpp"

// Roblox's public web API, as Nexus uses it to show your account: no password, no login cookie, only what
// anyone can see on your profile. The calls go out through platform::https_*; this file builds and reads them.
namespace nexus::account {

struct User {
    std::int64_t id = 0;
    std::string name;          // the @username
    std::string display_name;
};

struct FavoriteGame {
    std::int64_t place_id = 0;  // the game's start place, what a Play link needs
    std::string name;
};

struct Url {
    std::string host, path;
};

bool valid_username(const std::string& s);  // 3 to 20 letters, digits or underscores
// POST users.roblox.com/v1/usernames/users
std::string lookup_body(const std::string& username);
core::Result<User> parse_lookup(const std::string& json);
// GET thumbnails.roblox.com
std::string headshot_path(std::int64_t user_id);
std::optional<Url> parse_image_url(const std::string& json);  // only Roblox's own image servers
// GET games.roblox.com
std::string favorites_path(std::int64_t user_id);
std::vector<FavoriteGame> parse_favorites(const std::string& json);
// GET thumbnails.roblox.com: game icons, up to 100 places a call. Answers come in any order.
std::string game_icons_path(const std::vector<std::int64_t>& place_ids);
std::vector<std::pair<std::int64_t, Url>> parse_game_icons(const std::string& json);

}  // namespace nexus::account
