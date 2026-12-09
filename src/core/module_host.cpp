#include "core/module_host.hpp"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <string>

namespace nexus::core {

ModuleHost::ModuleHost(Sink sink) : sink_(std::move(sink)) {
    if (!sink_) {
        sink_ = [](std::string_view module, std::string_view message) {
            std::fprintf(stderr, "[%.*s] %.*s\n", int(module.size()), module.data(), int(message.size()), message.data());
        };
    }
}

ModuleHost::~ModuleHost() { stop_all(); }

void ModuleHost::add(std::unique_ptr<Module> module) {
    auto manifest = module->manifest();
    modules_.push_back({std::move(module), std::move(manifest), nullptr});
}

Result<void> ModuleHost::start_all() {
    const auto n = modules_.size();
    auto provider = [&](const std::string& need) -> std::optional<std::size_t> {
        for (std::size_t i = 0; i < n; ++i) {
            const auto& m = modules_[i].manifest;
            if (m.name == need || std::ranges::find(m.provides, need) != m.provides.end()) return i;
        }
        return std::nullopt;
    };

    enum Mark { New, Visiting, Done };
    std::vector<Mark> mark(n, New);
    std::vector<std::size_t> order;
    std::function<Result<void>(std::size_t)> visit = [&](std::size_t i) -> Result<void> {
        if (mark[i] == Done) return {};
        if (mark[i] == Visiting) return Error{"dependency_cycle", "dependency cycle through " + modules_[i].manifest.name};
        mark[i] = Visiting;
        for (const auto& need : modules_[i].manifest.needs) {
            auto p = provider(need);
            if (!p) return Error{"missing_dependency", modules_[i].manifest.name + " needs " + need};
            if (auto r = visit(*p); !r) return r;
        }
        mark[i] = Done;
        order.push_back(i);
        return {};
    };
    for (std::size_t i = 0; i < n; ++i)
        if (auto r = visit(i); !r) return r;

    for (auto i : order) {
        auto& e = modules_[i];
        const auto name = e.manifest.name;
        e.ctx = std::make_unique<Context>(Context{events_, commands_, state_, [this, name](std::string_view msg) { sink_(name, msg); }});
        if (auto r = e.module->start(*e.ctx); !r) {
            stop_all();
            return Error{r.error().code, name + ": " + r.error().message};
        }
        started_.push_back(i);
    }
    return {};
}

void ModuleHost::stop_all() {
    for (auto it = started_.rbegin(); it != started_.rend(); ++it) modules_[*it].module->stop();
    started_.clear();
}

}  // namespace nexus::core
