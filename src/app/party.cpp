#include "app/party.hpp"

#include <algorithm>
#include <cstdio>
#include <random>

namespace nexus::app {

namespace {

using namespace std::chrono_literals;

// HiveMQ's free public MQTT server (https://www.hivemq.com/mqtt/public-mqtt-broker/), over TLS. Anyone can read what's
// sent there, so parties send only a name and a health number.
constexpr const char* server = "broker.hivemq.com";
constexpr int server_port = 8884;
constexpr auto heartbeat = 5s;   // a message at least this often, so the others know you're still there
constexpr auto forget_after = 15s;
constexpr std::size_t max_others = 8;  // a stranger with the code can't fill the panel

std::string random_id() {
    char id[9];
    std::snprintf(id, sizeof id, "%08x", unsigned(std::random_device{}()));
    return id;
}

}  // namespace

PartyLink::PartyLink(std::string code, std::string name, std::function<void()> changed)
    : code_(std::move(code)), topic_(party::topic(code_)), me_{random_id(), std::move(name), -1, false}, changed_(std::move(changed)),
      thread_([this] { run(); }) {}

PartyLink::~PartyLink() {
    {
        std::lock_guard lock(mutex_);
        leaving_ = true;
    }
    wake_.notify_all();
    thread_.join();
}

PartyLink::View PartyLink::view() const {
    std::lock_guard lock(mutex_);
    return view_;
}

bool PartyLink::wait(Clock::duration d) {
    std::unique_lock lock(mutex_);
    return !wake_.wait_for(lock, d, [this] { return leaving_; });
}

void PartyLink::set_status(std::string text, bool error) {
    {
        std::lock_guard lock(mutex_);
        if (view_.status == text && view_.error == error) return;
        view_.status = std::move(text);
        view_.error = error;
    }
    changed_();
}

void PartyLink::run() {
    refresh(Clock::now());  // you're in the party from the start
    Clock::time_point read_at{};  // when the screen last showed a health number
    for (;;) {
        set_status("Connecting to the party server…", false);
        auto connected = platform::connect_websocket(server, server_port, "/mqtt", "mqtt");
        if (!connected) {
            set_status("Can't reach the party server right now. Nexus keeps trying.", true);
            if (!wait(10s)) return;
            continue;
        }
        const auto socket = std::move(connected.value());
        lost_ = false;
        bool ok = socket->send(party::mqtt::connect("nexus-" + me_.id, 30)) && socket->send(party::mqtt::subscribe(1, topic_));
        std::thread listener([&] { listen(*socket); });
        Clock::time_point sent_at{};
        int sent_health = -2;
        bool leaving = false;
        while (ok) {  // MQTT lets a client send before the server has answered CONNECT
            // Roblox not in front: the screen shows something else, so the last health stands. It also stands for a few
            // seconds when a read misses the number, as one now and then does, so the panel doesn't blink to ?.
            if (const auto text = platform::read_roblox_hud()) {
                const auto health = party::health_from_text(*text);
                if (health) read_at = Clock::now();
                if (health || Clock::now() - read_at > 3s) me_.health = health.value_or(-1);
            }
            const auto now = Clock::now();
            if (me_.health != sent_health || now - sent_at >= heartbeat) {
                ok = socket->send(party::mqtt::publish(topic_, party::encode(me_)));
                sent_health = me_.health;
                sent_at = now;
            }
            ok = ok && !lost_;
            refresh(now);
            if (ok && !wait(1s)) leaving = true;
            ok = ok && !leaving;
        }
        if (leaving) {
            auto bye = me_;
            bye.leaving = true;
            if (socket->send(party::mqtt::publish(topic_, party::encode(bye))) && socket->send(party::mqtt::disconnect())) {
                // The server hangs up once it has read the DISCONNECT, so the goodbye is through when the listener stops.
                // Closing first can lose it.
                for (int i = 0; i < 30 && !lost_; ++i) std::this_thread::sleep_for(100ms);
            }
        }
        socket->close();
        listener.join();
        if (leaving) return;
        set_status("Lost the party server. Reconnecting…", true);
        if (!wait(3s)) return;
    }
}

// The listener's thread: everything the server sends.
void PartyLink::listen(platform::WebSocket& socket) {
    party::mqtt::Reader reader;
    while (const auto bytes = socket.receive()) {
        reader.feed(*bytes);
        while (const auto p = reader.next()) {
            if (p->type == 2) {  // the server's answer to connecting
                if (p->code == 0) set_status({}, false);
                else socket.close();
            } else if (p->type == 3 && p->topic == topic_) {
                const auto m = party::decode(p->payload);
                if (!m || m->id == me_.id) continue;  // your own messages come back too
                std::lock_guard lock(mutex_);
                const auto it = std::find_if(others_.begin(), others_.end(), [&](const auto& o) { return o.first.id == m->id; });
                if (m->leaving) {
                    if (it != others_.end()) others_.erase(it);
                } else if (it != others_.end()) {
                    *it = {*m, Clock::now()};
                } else if (others_.size() < max_others) {
                    others_.push_back({*m, Clock::now()});
                }
            }
        }
        if (reader.broken()) break;
    }
    lost_ = true;
}

void PartyLink::refresh(Clock::time_point now) {
    std::vector<platform::OverlayRow> rows;
    bool changed = false;
    {
        std::lock_guard lock(mutex_);
        std::erase_if(others_, [&](const auto& o) { return now - o.second > forget_after; });
        std::vector<party::Member> members{me_};
        for (const auto& o : others_) members.push_back(o.first);
        changed = members != view_.members;
        view_.members = std::move(members);
        for (const auto& m : view_.members) rows.push_back({m.name, m.health});
    }
    overlay_.show(std::move(rows));
    if (changed) changed_();
}

}  // namespace nexus::app
