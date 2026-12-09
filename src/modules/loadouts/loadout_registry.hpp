#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "contracts/types.hpp"
#include "core/result.hpp"

namespace nexus::loadouts {

// shortcut: flags only; mods, perf preset, macros and overlay layout join as their modules land.
struct Loadout {
    std::string name;
    std::string parent;  // empty for a root loadout
    std::map<std::string, contracts::FlagValue> flags;
};

class LoadoutRegistry {
public:
    core::Result<void> add(Loadout loadout);
    void bind(std::int64_t place_id, std::string loadout) { bindings_[place_id] = std::move(loadout); }
    void set_default(std::string loadout) { default_ = std::move(loadout); }

    // The bound loadout, else the default; empty when neither is set.
    std::string loadout_for(std::int64_t place_id) const;
    // Root first, so each child's values come after (and win over) its parent's.
    core::Result<std::vector<contracts::FlagAssignment>> flatten(const std::string& name) const;

private:
    std::map<std::string, Loadout> loadouts_;
    std::map<std::int64_t, std::string> bindings_;
    std::string default_;
};

}  // namespace nexus::loadouts
