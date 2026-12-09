#pragma once

#include <memory>
#include <vector>

#include "core/module.hpp"

namespace nexus::core {

// The kernel: owns the three channels and starts modules in dependency order.
class ModuleHost {
public:
    using Sink = std::function<void(std::string_view module, std::string_view message)>;

    explicit ModuleHost(Sink sink = nullptr);
    ~ModuleHost();
    ModuleHost(const ModuleHost&) = delete;
    ModuleHost& operator=(const ModuleHost&) = delete;

    void add(std::unique_ptr<Module> module);
    Result<void> start_all();  // on failure, already-started modules are stopped again
    void stop_all();           // reverse start order

    EventBus& events() { return events_; }
    CommandBus& commands() { return commands_; }
    StateStore& state() { return state_; }

private:
    struct Entry {
        std::unique_ptr<Module> module;
        Manifest manifest;
        std::unique_ptr<Context> ctx;
    };
    EventBus events_;
    CommandBus commands_;
    StateStore state_;
    Sink sink_;
    std::vector<Entry> modules_;
    std::vector<std::size_t> started_;
};

}  // namespace nexus::core
