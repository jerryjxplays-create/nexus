#include "modules/launch/launch_module.hpp"

#include "contracts/events.hpp"
#include "modules/launch/link_parser.hpp"

namespace nexus::launch {

namespace cmd = contracts::cmd;
using contracts::Stage;
using contracts::StageStatus;

core::Result<void> LaunchModule::start(core::Context& ctx) {
    ctx_ = &ctx;
    if (!ctx.state.claim<contracts::state::LaunchState>("launch")) return core::Error{"state_taken", "launch state has another owner"};
    if (!ctx.commands.handle<cmd::Launch>([this](const cmd::Launch& c) { return run(c); }))
        return core::Error{"handler_taken", "Launch already has a handler"};
    return {};
}

core::Result<cmd::Launch::Reply> LaunchModule::run(const cmd::Launch& c) {
    if (running_.exchange(true)) return core::Error{"busy", "a launch is already in progress"};
    struct Release {
        std::atomic<bool>& flag;
        ~Release() { flag = false; }
    } release{running_};

    state_ = {};
    configured_ = false;
    cancel_ = c.cancel;
    cmd::ResolveLoadout::Reply loadout;
    int pid = 0;

    auto r = stage(Stage::Resolve, false, [&]() -> core::Result<void> {
        if (!c.link.empty()) {  // no link: the Roblox app opens on its home page
            auto req = parse_launch_link(c.link);
            if (!req) return req.error();
            state_.request = req.value();
        }
        auto lo = ctx_->commands.send(cmd::ResolveLoadout{state_.request.place_id});
        if (!lo) return lo.error();
        loadout = std::move(lo.value());
        state_.loadout = loadout.loadout;
        note(Stage::Resolve, (c.link.empty() ? std::string("the Roblox app") : "place " + std::to_string(state_.request.place_id)) +
                                 (state_.request.server_id.empty() ? "" : ", server " + state_.request.server_id) +
                                 ", loadout " + (loadout.loadout.empty() ? "none" : loadout.loadout));
        return {};
    });

    if (r) r = stage(Stage::Verify, c.skip_verify, [&]() -> core::Result<void> {
        auto have = host_.installed_version();
        if (!have) return have.error();
        auto want = host_.latest_version();
        if (!want) return want.error();
        if (have.value() == want.value()) {
            note(Stage::Verify, "client " + have.value() + " is current");
            return {};
        }
        note(Stage::Verify, "updating " + (have.value().empty() ? std::string("(not installed)") : have.value()) + " to " + want.value());
        return host_.install(want.value());
    });

    if (r) r = stage(Stage::Configure, c.skip_configure, [&]() -> core::Result<void> {
        // The player's FastFlags go on top of the experience's loadout. With neither, Roblox gets an empty file for
        // this launch; Stand down puts the old file (maybe another launcher's) back afterwards.
        auto assignments = loadout.flags;
        assignments.insert(assignments.end(), c.flags.begin(), c.flags.end());
        configured_ = true;  // before sending: a failed write may still have touched the file
        auto applied = ctx_->commands.send(cmd::ApplyFlags{assignments});
        if (!applied) return applied.error();
        note(Stage::Configure, assignments.empty() ? std::string("no FastFlags for this launch")
                                                   : std::to_string(assignments.size()) + " flag assignments applied");
        for (const auto& w : applied.value().warnings) note(Stage::Configure, "left out " + w);
        return {};
    });

    if (r) r = stage(Stage::Ignite, false, [&]() -> core::Result<void> {
        auto started = host_.start(c.link, c.high_priority);
        if (!started) return started.error();
        pid = started.value();
        note(Stage::Ignite, "client started, pid " + std::to_string(pid) + (c.high_priority ? ", above-normal priority" : ""));
        return {};
    });

    if (r) r = stage(Stage::Attach, false, [&]() -> core::Result<void> {
        return host_.follow(pid, [&](const std::string& line) {
            if (auto joined = parse_join_line(line)) {
                note(Stage::Attach, "joined place " + std::to_string(joined->place_id) + ", server " + joined->server_id);
                ctx_->events.publish(*joined);
            } else if (auto server = parse_server_line(line)) {
                ctx_->events.publish(contracts::evt::ServerConnected{*server});
            }
        });
    });

    if (r) r = stage(Stage::StandDown, false, [&]() -> core::Result<void> {
        if (!configured_) return {};
        configured_ = false;
        auto reverted = ctx_->commands.send(cmd::RevertFlags{});
        if (!reverted) return reverted.error();
        note(Stage::StandDown, "flags restored");
        return {};
    });

    if (!r) return r.error();
    return cmd::Launch::Reply{};
}

core::Result<void> LaunchModule::stage(Stage s, bool skip, const std::function<core::Result<void>()>& body) {
    const bool cancelled = s <= Stage::Ignite && cancel_ && cancel_->load();  // once Roblox is started, it's launched
    if (skip && !cancelled) {
        note(s, "skipped (launch anyway)");
        set_status(s, StageStatus::Skipped, "skipped");
        return {};
    }
    core::Result<void> r = core::Error{"cancelled", "Cancelled"};
    if (!cancelled) {
        set_status(s, StageStatus::Running, "");
        r = body();
    }
    if (r) {
        set_status(s, StageStatus::Done, "");
        return r;
    }
    note(s, r.error().message);
    if (configured_) {  // a scrubbed launch never leaves the loadout's flags behind
        configured_ = false;
        if (auto reverted = ctx_->commands.send(cmd::RevertFlags{}); !reverted)
            note(s, "could not restore flags: " + reverted.error().message);
    }
    state_.message = std::string("Scrubbed at ") + contracts::stage_name(s) + ": " + r.error().message;
    ctx_->log(state_.message);
    set_status(s, StageStatus::Scrubbed, state_.message);
    return r;
}

void LaunchModule::set_status(Stage s, StageStatus status, std::string message) {
    state_.stages[static_cast<std::size_t>(s)] = status;
    ctx_->state.publish("launch", state_);
    ctx_->events.publish(contracts::evt::StageChanged{s, status, std::move(message)});
}

void LaunchModule::note(Stage s, std::string line) { state_.logs[static_cast<std::size_t>(s)].push_back(std::move(line)); }

}  // namespace nexus::launch
