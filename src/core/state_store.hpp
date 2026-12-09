#pragma once

#include <memory>
#include <mutex>
#include <string>
#include <typeindex>
#include <unordered_map>

#include "core/event_bus.hpp"

namespace nexus::core {

// One slice per state type. Only the owner writes it; snapshots are immutable.
class StateStore {
public:
    template <class S>
    bool claim(const std::string& owner) {
        std::lock_guard lock(mutex_);
        auto [it, inserted] = slices_.try_emplace(typeid(S), Slice{owner, nullptr});
        return inserted || it->second.owner == owner;
    }

    // False unless `owner` claimed this slice.
    template <class S>
    bool publish(const std::string& owner, S value) {
        std::shared_ptr<const S> snapshot = std::make_shared<const S>(std::move(value));
        {
            std::lock_guard lock(mutex_);
            auto it = slices_.find(typeid(S));
            if (it == slices_.end() || it->second.owner != owner) return false;
            it->second.value = snapshot;
        }
        changes_.publish(snapshot);
        return true;
    }

    template <class S>
    std::shared_ptr<const S> get() const {
        std::lock_guard lock(mutex_);
        auto it = slices_.find(typeid(S));
        if (it == slices_.end()) return nullptr;
        return std::static_pointer_cast<const S>(it->second.value);
    }

    template <class S>
    SubscriptionId subscribe(std::function<void(const std::shared_ptr<const S>&)> handler) {
        return changes_.subscribe<std::shared_ptr<const S>>(std::move(handler));
    }

    void unsubscribe(SubscriptionId id) { changes_.unsubscribe(id); }

private:
    struct Slice {
        std::string owner;
        std::shared_ptr<const void> value;
    };
    mutable std::mutex mutex_;
    std::unordered_map<std::type_index, Slice> slices_;
    EventBus changes_;
};

}  // namespace nexus::core
