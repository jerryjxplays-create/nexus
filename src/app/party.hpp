#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "modules/party/party.hpp"
#include "platform/os.hpp"

namespace nexus::app {

// One party: a connection to the party server that sends this player's health, hears everyone else's, and keeps the
// panel over Roblox up to date. Destroying it says goodbye to the party and stops its threads.
class PartyLink {
public:
    struct View {
        std::string status;  // how the connection is going; empty once it's up
        bool error = false;
        std::vector<party::Member> members;  // you first
    };

    // `changed` is called on the party's own thread whenever view() would answer differently.
    PartyLink(std::string code, std::string name, std::function<void()> changed);
    ~PartyLink();
    PartyLink(const PartyLink&) = delete;
    PartyLink& operator=(const PartyLink&) = delete;

    const std::string& code() const { return code_; }
    View view() const;

private:
    using Clock = std::chrono::steady_clock;
    void run();
    void listen(platform::WebSocket& socket);
    void set_status(std::string text, bool error);
    void refresh(Clock::time_point now);  // forget the quiet ones, redraw the panel
    bool wait(Clock::duration d);         // false once leaving

    const std::string code_, topic_;
    party::Member me_;  // the party thread's own
    const std::function<void()> changed_;
    platform::Overlay overlay_;
    std::atomic<bool> lost_ = false;  // the connection ended under the listener

    mutable std::mutex mutex_;  // guards what's below
    std::condition_variable wake_;
    bool leaving_ = false;
    View view_;
    std::vector<std::pair<party::Member, Clock::time_point>> others_;  // and when each was last heard

    std::thread thread_;  // last, so everything above is ready when it starts
};

}  // namespace nexus::app
