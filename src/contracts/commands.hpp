#pragma once

#include <atomic>

#include "contracts/types.hpp"

namespace nexus::contracts::cmd {

// Handled by Loadouts: the flag assignments of the loadout bound to a place, or the default.
struct ResolveLoadout {
    std::int64_t place_id = 0;
    struct Reply {
        std::string loadout;  // empty when no loadout applies
        std::vector<FlagAssignment> flags;
    };
};

// Handled by Flags: resolve, validate and write the client settings file, keeping a backup.
struct ApplyFlags {
    std::vector<FlagAssignment> flags;
    struct Reply {
        std::vector<std::string> warnings;  // flags left out of the file, with the reason
    };
};

// Handled by Flags: put back the settings file as it was before the first ApplyFlags.
struct RevertFlags {
    struct Reply {};
};

// Handled by Launch: run the pre-flight sequence for a launch link, or for the Roblox app when the link is empty.
struct Launch {
    std::string link;  // contains the Roblox auth ticket: never log or store it
    bool skip_verify = false;     // "launch anyway" after Verify was scrubbed
    bool skip_configure = false;  // "launch anyway" after Configure was scrubbed
    std::vector<FlagAssignment> flags;          // the player's FastFlags for this launch; empty: none
    const std::atomic<bool>* cancel = nullptr;  // set by the shell's Cancel; counts until Roblox is started
    bool high_priority = false;                 // Windows runs Roblox ahead of other apps
    struct Reply {};
};

}  // namespace nexus::contracts::cmd
