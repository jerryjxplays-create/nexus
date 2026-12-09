#include "modules/flags/flags_module.hpp"

#include <algorithm>

#include "contracts/state.hpp"

namespace nexus::flags {

namespace cmd = contracts::cmd;

core::Result<void> FlagsModule::start(core::Context& ctx) {
    ctx_ = &ctx;
    if (!ctx.state.claim<contracts::state::FlagsState>("flags")) return core::Error{"state_taken", "flags state has another owner"};
    if (!ctx.commands.handle<cmd::ApplyFlags>([this](const cmd::ApplyFlags& c) { return apply(c); }) ||
        !ctx.commands.handle<cmd::RevertFlags>([this](const cmd::RevertFlags&) { return revert(); }))
        return core::Error{"handler_taken", "flag commands already have a handler"};
    return {};
}

void FlagsModule::stop() {
    ctx_->commands.remove<cmd::ApplyFlags>();
    ctx_->commands.remove<cmd::RevertFlags>();
}

core::Result<cmd::ApplyFlags::Reply> FlagsModule::apply(const cmd::ApplyFlags& c) {
    FlagStack stack;
    for (const auto& a : c.flags) stack.set(a);
    auto resolved = stack.resolve_all();
    const auto issues = validate(resolved, catalog_);

    cmd::ApplyFlags::Reply reply;
    std::vector<contracts::ResolvedFlag> clean;
    for (const auto& f : resolved) {
        auto it = std::ranges::find(issues, f.key, &FlagIssue::key);
        // Keys the catalog doesn't know still go in (players paste flags it hasn't heard of); known keys are checked.
        if (it == issues.end() || it->kind == IssueKind::UnknownKey) clean.push_back(f);
        else reply.warnings.push_back(f.key + ": " + it->message);
    }

    if (!holding_backup_) {
        auto previous = host_.read_settings();
        if (!previous) return previous.error();  // never overwrite a file we could not back up
        backup_ = previous.value();
        holding_backup_ = true;
    }
    if (auto w = host_.write_settings(to_settings_json(clean)); !w) return w.error();

    for (const auto& w : reply.warnings) ctx_->log(w);
    ctx_->state.publish("flags", contracts::state::FlagsState{std::move(resolved), reply.warnings});
    return reply;
}

core::Result<cmd::RevertFlags::Reply> FlagsModule::revert() {
    if (holding_backup_) {
        if (auto w = host_.write_settings(backup_); !w) return w.error();  // keep the backup for another try
        holding_backup_ = false;
        backup_.reset();
    }
    return cmd::RevertFlags::Reply{};
}

}  // namespace nexus::flags
