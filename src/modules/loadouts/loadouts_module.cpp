#include "modules/loadouts/loadouts_module.hpp"

namespace nexus::loadouts {

namespace cmd = contracts::cmd;

core::Result<void> LoadoutsModule::start(core::Context& ctx) {
    ctx_ = &ctx;
    const bool ok = ctx.commands.handle<cmd::ResolveLoadout>(
        [this](const cmd::ResolveLoadout& c) -> core::Result<cmd::ResolveLoadout::Reply> {
            auto name = registry_.loadout_for(c.place_id);
            if (name.empty()) return cmd::ResolveLoadout::Reply{};
            auto flags = registry_.flatten(name);
            if (!flags) return flags.error();
            return cmd::ResolveLoadout::Reply{std::move(name), std::move(flags.value())};
        });
    if (!ok) return core::Error{"handler_taken", "ResolveLoadout already has a handler"};
    return {};
}

}  // namespace nexus::loadouts
