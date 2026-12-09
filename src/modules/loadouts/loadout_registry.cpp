#include "modules/loadouts/loadout_registry.hpp"

#include <algorithm>

namespace nexus::loadouts {

using contracts::FlagAssignment;
using contracts::Layer;

core::Result<void> LoadoutRegistry::add(Loadout loadout) {
    if (loadout.name.empty()) return core::Error{"bad_loadout", "a loadout needs a name"};
    auto name = loadout.name;
    if (!loadouts_.try_emplace(std::move(name), std::move(loadout)).second)
        return core::Error{"duplicate_loadout", "a loadout with that name already exists"};
    return {};
}

std::string LoadoutRegistry::loadout_for(std::int64_t place_id) const {
    auto it = bindings_.find(place_id);
    return it == bindings_.end() ? default_ : it->second;
}

core::Result<std::vector<FlagAssignment>> LoadoutRegistry::flatten(const std::string& name) const {
    std::vector<const Loadout*> chain;  // child first
    for (std::string n = name; !n.empty();) {
        auto it = loadouts_.find(n);
        if (it == loadouts_.end()) return core::Error{"unknown_loadout", "no loadout named " + n};
        if (std::ranges::find(chain, &it->second) != chain.end())
            return core::Error{"loadout_cycle", "loadout " + name + " inherits from itself"};
        chain.push_back(&it->second);
        n = it->second.parent;
    }

    std::vector<FlagAssignment> out;
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        const auto layer = (*it)->parent.empty() ? Layer::Base : Layer::Loadout;
        for (const auto& [key, value] : (*it)->flags) out.push_back({key, value, layer, "loadout " + (*it)->name});
    }
    return out;
}

}  // namespace nexus::loadouts
