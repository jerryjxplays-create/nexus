#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <typeindex>
#include <vector>

namespace nexus::core {

using SubscriptionId = std::uint64_t;

// Events are past-tense facts with any number of subscribers.
class EventBus {
public:
    template <class E>
    SubscriptionId subscribe(std::function<void(const E&)> handler) {
        std::lock_guard lock(mutex_);
        const auto id = next_id_++;
        subs_.push_back({id, typeid(E), [h = std::move(handler)](const void* e) { h(*static_cast<const E*>(e)); }});
        return id;
    }

    void unsubscribe(SubscriptionId id) {
        std::lock_guard lock(mutex_);
        std::erase_if(subs_, [id](const Sub& s) { return s.id == id; });
    }

    // shortcut: delivers synchronously on the publisher's thread; move to the kernel dispatcher once the shell has a UI thread.
    template <class E>
    void publish(const E& event) {
        std::vector<std::function<void(const void*)>> targets;
        {
            std::lock_guard lock(mutex_);
            for (const auto& s : subs_)
                if (s.type == typeid(E)) targets.push_back(s.fn);
        }
        for (const auto& fn : targets) fn(&event);  // outside the lock so handlers may publish or subscribe
    }

private:
    struct Sub {
        SubscriptionId id;
        std::type_index type;
        std::function<void(const void*)> fn;
    };
    std::mutex mutex_;
    std::vector<Sub> subs_;
    SubscriptionId next_id_ = 1;
};

}  // namespace nexus::core
