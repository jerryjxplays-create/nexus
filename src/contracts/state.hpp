#pragma once

#include <array>

#include "contracts/types.hpp"

namespace nexus::contracts::state {

// Owner: launch.
struct LaunchState {
    LaunchRequest request;
    std::string loadout;
    std::array<StageStatus, stage_count> stages{};  // all Pending
    std::array<std::vector<std::string>, stage_count> logs;
    std::string message;  // e.g. "Scrubbed at Verify: download failed"
};

// Owner: flags.
struct FlagsState {
    std::vector<ResolvedFlag> flags;  // the full stack, provenance included
    std::vector<std::string> warnings;
};

}  // namespace nexus::contracts::state
