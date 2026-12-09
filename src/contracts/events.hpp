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

}  // namespace nexus::contracts::evt
