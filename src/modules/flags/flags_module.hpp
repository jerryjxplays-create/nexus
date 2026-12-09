#pragma once

#include <optional>

#include "contracts/commands.hpp"
#include "core/module.hpp"
#include "modules/flags/flag_stack.hpp"
#include "platform/client_host.hpp"

namespace nexus::flags {

class FlagsModule final : public core::Module {
public:
    FlagsModule(platform::ClientHost& host, FlagCatalog catalog) : host_(host), catalog_(std::move(catalog)) {}

    core::Manifest manifest() const override { return {"flags", {}, {}}; }
    core::Result<void> start(core::Context& ctx) override;
    void stop() override;

private:
    core::Result<contracts::cmd::ApplyFlags::Reply> apply(const contracts::cmd::ApplyFlags& c);
    core::Result<contracts::cmd::RevertFlags::Reply> revert();

    platform::ClientHost& host_;
    FlagCatalog catalog_;
    core::Context* ctx_ = nullptr;
    // shortcut: the backup lives in memory, so a crash mid-session leaves the loadout's flags on disk; move it to the change journal (M-perf).
    bool holding_backup_ = false;
    std::optional<std::string> backup_;  // nullopt: there was no settings file
};

}  // namespace nexus::flags
