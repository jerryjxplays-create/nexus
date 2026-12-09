#pragma once

#include <utility>
#include <vector>

#include "contracts/types.hpp"

namespace nexus::flags {

// One setting of a switch: the flags it writes. No flags: Roblox decides.
struct PresetOption {
    const char* label;
    std::vector<std::pair<const char*, const char*>> flags;  // key, value as text ("True", "0"), as other launchers write them
};

// A switch for common FastFlags, kept in the player's own FastFlag list. Two options (off, on) show as an
// on/off switch, more as a dropdown.
struct Preset {
    const char* title;
    const char* body;
    std::vector<PresetOption> options;
};

const std::vector<Preset>& graphics_presets();     // FastFlag Settings
const std::vector<Preset>& performance_presets();  // Performance: on/off shortcuts to some of the same flags

// The option the flags match now, or -1 when they set these keys some other way.
int matching_option(const Preset& preset, const std::vector<contracts::FlagAssignment>& flags);
// Replaces every key the preset uses with the option's flags. Other flags keep their order.
void apply_option(const Preset& preset, int option, std::vector<contracts::FlagAssignment>& flags);

}  // namespace nexus::flags
