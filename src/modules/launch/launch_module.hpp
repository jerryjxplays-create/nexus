#pragma once

#include <atomic>
#include <functional>

#include "contracts/commands.hpp"
#include "contracts/state.hpp"
#include "core/module.hpp"
#include "platform/client_host.hpp"

namespace nexus::launch {

// The pre-flight sequence: Resolve, Verify, Configure, Ignite, Attach, Stand down.
class LaunchModule final : public core::Module {
public:
    explicit LaunchModule(platform::ClientHost& host) : host_(host) {}

    core::Manifest manifest() const override { return {"launch", {}, {"loadouts", "flags"}}; }
    core::Result<void> start(core::Context& ctx) override;
    void stop() override { ctx_->commands.remove<contracts::cmd::Launch>(); }

private:
    // shortcut: the whole sequence runs on the caller's thread; move it to the task scheduler when the shell lands.
    core::Result<contracts::cmd::Launch::Reply> run(const contracts::cmd::Launch& c);
    core::Result<void> stage(contracts::Stage s, bool skip, const std::function<core::Result<void>()>& body);
    void set_status(contracts::Stage s, contracts::StageStatus status, std::string message);
    void note(contracts::Stage s, std::string line);

    platform::ClientHost& host_;
    core::Context* ctx_ = nullptr;
    std::atomic<bool> running_ = false;
    contracts::state::LaunchState state_;
    bool configured_ = false;  // flags were (maybe partly) written and must be reverted
    const std::atomic<bool>* cancel_ = nullptr;  // the running launch's Cancel flag
};

}  // namespace nexus::launch
