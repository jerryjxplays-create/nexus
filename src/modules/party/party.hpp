#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// Parties: copies of Nexus that share a 4-letter code see each other's health. They talk through a free public MQTT
// server (app/party.cpp); this part is plain logic, so the tests can run it.
namespace nexus::party {

std::string new_code(std::uint32_t random);                     // 4 letters, A to Z
std::optional<std::string> clean_code(std::string_view typed);  // " ab cd" -> "ABCD"; nullopt unless 4 letters
std::string topic(const std::string& code);                     // where the party's messages go on the server

struct Member {
    std::string id;    // 8 hex digits, new each time Nexus joins
    std::string name;  // what the others see
    int health = -1;   // percent; -1 while Nexus can't read it
    bool leaving = false;
    bool operator==(const Member&) const = default;
};
std::string encode(const Member& m);  // a name too long, or with | in it, is cut and cleaned
std::optional<Member> decode(std::string_view message);  // nullopt for anything but a well-formed Nexus message

// Health from the words read off the screen, like "100% HEALTH"; nullopt when they don't say.
std::optional<int> health_from_text(std::string_view text);
// Health from the bar itself: one row of pixels (BGRA, `width` long) across a Deepwoken-style bar, just under the
// words "NN% HEALTH" in its middle, where HEALTH spans [word_x, word_x + word_w). Inside its light grey frame the bar
// is coloured up to the health and a flat dark grey after. nullopt when the row isn't across such a bar.
std::optional<int> health_from_bar(const unsigned char* bgra, int width, int word_x, int word_w);

// MQTT 3.1.1, only the parts parties use: https://docs.oasis-open.org/mqtt/mqtt/v3.1.1/mqtt-v3.1.1.html
namespace mqtt {

std::string connect(const std::string& client_id, int keep_alive_seconds);
std::string subscribe(int packet_id, const std::string& topic);
std::string publish(const std::string& topic, const std::string& payload);  // QoS 0
std::string disconnect();

struct Packet {
    int type = 0;  // 2 CONNACK, 3 PUBLISH, 9 SUBACK
    int code = 0;  // CONNACK: 0 when the server took the connection
    std::string topic, payload;  // PUBLISH
};

// Bytes from the server in, whole packets out: one WebSocket message can hold part of a packet, or several.
class Reader {
public:
    void feed(std::string_view bytes);
    std::optional<Packet> next();  // nullopt until a whole packet is in
    bool broken() const { return broken_; }  // the server sent something that isn't MQTT; reconnect

private:
    std::string buf_;
    bool broken_ = false;
};

}  // namespace mqtt

}  // namespace nexus::party
