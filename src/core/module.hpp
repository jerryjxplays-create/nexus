#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/command_bus.hpp"
#include "core/event_bus.hpp"
#include "core/result.hpp"
#include "core/state_store.hpp"

namespace nexus::core {

struct Manifest {
    std::string name;
    std::vector<std::string> provides;  // a module always provides its own name too
    std::vector<std::string> needs;
};

// The only way a module touches the rest of the system.
struct Context {
    EventBus& events;
    CommandBus& commands;
    StateStore& state;
    std::function<void(std::string_view)> log;
};

class Module {
public:
    virtual ~Module() = default;
    virtual Manifest manifest() const = 0;
    virtual Result<void> start(Context& ctx) = 0;
    virtual void stop() = 0;
};

}  // namespace nexus::core
