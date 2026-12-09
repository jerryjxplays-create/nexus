#pragma once

#include "contracts/commands.hpp"
#include "core/module.hpp"
#include "modules/loadouts/loadout_registry.hpp"

namespace nexus::loadouts {

class LoadoutsModule final : public core::Module {
public:
    explicit LoadoutsModule(LoadoutRegistry registry) : registry_(std::move(registry)) {}

    core::Manifest manifest() const override { return {"loadouts", {}, {}}; }
    core::Result<void> start(core::Context& ctx) override;
    void stop() override { ctx_->commands.remove<contracts::cmd::ResolveLoadout>(); }

private:
    LoadoutRegistry registry_;
    core::Context* ctx_ = nullptr;
};

}  // namespace nexus::loadouts
