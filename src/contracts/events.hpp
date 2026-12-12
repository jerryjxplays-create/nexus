#pragma once

#include "contracts/types.hpp"

namespace nexus::contracts::evt {

struct StageChanged {
    Stage stage;
    StageStatus status;
    std::string message;
};

struct GameJoined {
    std::int64_t place_id;
    std::string server_id;
    std::string address;
};

// Roblox connected to a game server at this public address (GameJoined's is often one inside Roblox's own network).
struct ServerConnected {
    std::string address;
};

}  // namespace nexus::contracts::evt
