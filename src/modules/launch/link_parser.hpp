#pragma once

#include <optional>
#include <string_view>

#include "contracts/events.hpp"
#include "core/result.hpp"

namespace nexus::launch {

// Accepts roblox-player: and roblox: links. Untrusted input: any web page can open one.
core::Result<contracts::LaunchRequest> parse_launch_link(std::string_view link);

// Finds a join in one client log line.
std::optional<contracts::evt::GameJoined> parse_join_line(std::string_view line);
// Finds the game server's public address in one client log line, "serverId: <address>|<port>".
std::optional<std::string> parse_server_line(std::string_view line);
// Where a server is, from ipinfo.io's answer about its address, like "Ashburn, Virginia, US"; empty when it doesn't say.
std::string server_place(const std::string& ipinfo_json);

// What a user pastes to pin a game: a roblox.com/games/<id>/<Name> link, a launch link, or a bare place ID.
struct PlaceReference {
    std::int64_t place_id;
    std::string name;  // from the link's name part ("Adopt-Me" -> "Adopt Me"); empty when there is none
};
std::optional<PlaceReference> parse_place_reference(std::string_view text);

}  // namespace nexus::launch
