#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <typeindex>
#include <unordered_map>

#include "core/result.hpp"

namespace nexus::core {

// Commands are requests with exactly one handler and a typed reply (C::Reply).
class CommandBus {
public:
    template <class C>
    using Handler = std::function<Result<typename C::Reply>(const C&)>;

    // False if another handler already owns this command.
    template <class C>
    bool handle(Handler<C> handler) {
        std::lock_guard lock(mutex_);
        return handlers_.try_emplace(typeid(C), std::make_shared<Handler<C>>(std::move(handler))).second;
    }

    template <class C>
    void remove() {
        std::lock_guard lock(mutex_);
        handlers_.erase(typeid(C));
    }

    // shortcut: runs the handler on the caller's thread with no timeout; add timeouts when handlers go async.
    template <class C>
    Result<typename C::Reply> send(const C& command) {
        std::shared_ptr<void> handler;
        {
            std::lock_guard lock(mutex_);
            if (auto it = handlers_.find(typeid(C)); it != handlers_.end()) handler = it->second;
        }
        if (!handler) return Error{"no_handler", std::string("no handler for ") + typeid(C).name()};
        return (*static_cast<Handler<C>*>(handler.get()))(command);  // outside the lock: handlers send commands too
    }

private:
    std::mutex mutex_;
    std::unordered_map<std::type_index, std::shared_ptr<void>> handlers_;
};

}  // namespace nexus::core
