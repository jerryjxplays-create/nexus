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

// What a user pastes to pin a game: a roblox.com/games/<id>/<Name> link, a launch link, or a bare place ID.
struct PlaceReference {
    std::int64_t place_id;
    std::string name;  // from the link's name part ("Adopt-Me" -> "Adopt Me"); empty when there is none
};
std::optional<PlaceReference> parse_place_reference(std::string_view text);

}  // namespace nexus::launch
