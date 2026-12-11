#include "modules/party/party.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace nexus::party {

namespace {

constexpr std::string_view tag = "nexus1";
constexpr std::size_t max_name = 40;

bool hex8(std::string_view s) {
    if (s.size() != 8) return false;
    for (const char c : s)
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    return true;
}

// Text recognition reads Deepwoken's digits as look-alike letters now and then: IOO% is 100%.
int digit_of(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    switch (c) {
        case 'O': case 'Q': return 0;
        case 'I': case 'L': case '|': case '!': return 1;
        case 'Z': return 2;
        case 'S': return 5;
        case 'B': return 8;
        default: return -1;
    }
}

// How many characters the % sign ending at i takes: %, now and then *, and close up 0/0, 0/ö (UTF-8) or 0b. 0 when it
// isn't there.
std::size_t percent_sign(const std::string& up, std::size_t i) {
    if (i >= 1 && (up[i - 1] == '%' || up[i - 1] == '*')) return 1;
    if (i >= 2 && up[i - 1] == 'B' && digit_of(up[i - 2]) == 0) return 2;
    std::size_t tail = 0;
    if (i >= 1 && digit_of(up[i - 1]) == 0) tail = 1;
    else if (i >= 2 && up[i - 2] == '\xC3' && (up[i - 1] == '\xB6' || up[i - 1] == '\x96')) tail = 2;  // ö, Ö
    return tail && i >= tail + 2 && up[i - tail - 1] == '/' && digit_of(up[i - tail - 2]) == 0 ? tail + 2 : 0;
}

}  // namespace

std::string new_code(std::uint32_t random) {
    std::string code;
    for (int i = 0; i < 4; ++i, random /= 26) code += char('A' + random % 26);
    return code;
}

std::optional<std::string> clean_code(std::string_view typed) {
    std::string code;
    for (const char c : typed) {
        if (std::isspace(static_cast<unsigned char>(c))) continue;
        if (!std::isalpha(static_cast<unsigned char>(c)) || code.size() == 4) return std::nullopt;
        code += char(std::toupper(static_cast<unsigned char>(c)));
    }
    if (code.size() != 4) return std::nullopt;
    return code;
}

std::string topic(const std::string& code) { return "nexus-roblox-launcher/party/v1/" + code; }

// nexus1|1a2b3c4d|72|Name   (health -1 while unknown, "bye" when leaving)
std::string encode(const Member& m) {
    std::string name = m.name.empty() ? "Player" : m.name;
    for (auto& c : name)
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f || c == '|') c = ' ';
    if (name.size() > max_name) {
        std::size_t cut = max_name;
        while (cut > 0 && (static_cast<unsigned char>(name[cut]) & 0xC0) == 0x80) --cut;  // don't split a UTF-8 character
        name.resize(cut);
    }
    return std::string(tag) + "|" + m.id + "|" + (m.leaving ? "bye" : std::to_string(m.health)) + "|" + name;
}

std::optional<Member> decode(std::string_view message) {
    if (!message.starts_with(std::string(tag) + "|")) return std::nullopt;
    message.remove_prefix(tag.size() + 1);
    const auto a = message.find('|');
    if (a == std::string_view::npos) return std::nullopt;
    const auto b = message.find('|', a + 1);
    if (b == std::string_view::npos) return std::nullopt;
    Member m;
    m.id = std::string(message.substr(0, a));
    const auto health = message.substr(a + 1, b - a - 1);
    const auto name = message.substr(b + 1);
    if (!hex8(m.id) || name.empty() || name.size() > max_name) return std::nullopt;
    for (const char c : name)
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f || c == '|') return std::nullopt;
    m.name = std::string(name);
    if (health == "bye") {
        m.leaving = true;
    } else if (health == "-1") {
        m.health = -1;
    } else {
        if (health.empty() || health.size() > 3) return std::nullopt;
        int v = 0;
        for (const char c : health) {
            if (c < '0' || c > '9') return std::nullopt;
            v = v * 10 + (c - '0');
        }
        if (v > 100) return std::nullopt;
        m.health = v;
    }
    return m;
}

std::optional<int> health_from_text(std::string_view text) {
    std::string up(text);
    for (auto& c : up) c = char(std::toupper(static_cast<unsigned char>(c)));
    for (auto at = up.find("HEALTH"); at != std::string::npos; at = up.find("HEALTH", at + 1)) {
        auto i = at;
        while (i > 0 && up[i - 1] == ' ') --i;
        const auto sign = percent_sign(up, i);
        if (!sign) continue;
        i -= sign;
        while (i > 0 && up[i - 1] == ' ') --i;
        // Up to three digits before the %; if three make more than 100, the first was a stray letter.
        int digits[3], n = 0;
        for (auto j = i; j > 0 && n < 3 && digit_of(up[j - 1]) >= 0; --j) digits[n++] = digit_of(up[j - 1]);
        for (; n > 0; --n) {
            int v = 0;
            for (int k = n - 1; k >= 0; --k) v = v * 10 + digits[k];
            if (v <= 100) return v;
        }
    }
    return std::nullopt;
}

std::optional<int> health_from_bar(const unsigned char* bgra, int width, int word_x, int word_w) {
    // 0: the empty part's dark grey; 1: the bar's colour; 2: dark, like the outlines and the line where the colour ends;
    // 3: light grey, like the frame round the bar.
    const auto kind = [bgra](int x) {
        const unsigned char* p = bgra + std::size_t(x) * 4;
        const int lum = (p[0] * 29 + p[1] * 150 + p[2] * 77) >> 8, spread = std::max({p[0], p[1], p[2]}) - std::min({p[0], p[1], p[2]});
        if (spread <= 30 && lum > 150) return 3;
        if (lum < 35) return 2;
        return spread <= 16 && lum <= 90 ? 0 : 1;
    };
    const int from = word_x + word_w / 2;
    if (word_w <= 0 || from <= 0 || from >= width - 1 || kind(from) == 3) return std::nullopt;
    int left = from, right = from;
    while (left > 0 && kind(left - 1) != 3) --left;
    while (right < width - 1 && kind(right + 1) != 3) ++right;
    // The frame on both sides, about 11 words apart, and "NN% HEALTH" in the middle: a little left of HEALTH's middle.
    const int n = right - left + 1;
    if (left == 0 || right == width - 1 || n < 8 * word_w || n > 14 * word_w ||
        std::abs(left + right - 2 * word_x - word_w * 3 / 10) > word_w)
        return std::nullopt;
    int count[4] = {};
    for (int x = left; x <= right; ++x) ++count[kind(x)];
    if (count[0] + count[1] == 0) return std::nullopt;
    // Rounded down: measured, the bar runs up to 2 points ahead of the number the game shows.
    return count[1] * 100 / (count[0] + count[1]);
}

namespace mqtt {

namespace {

std::string length_bytes(std::size_t n) {  // MQTT's "remaining length": 7 bits a byte, low first
    std::string out;
    do {
        char b = char(n % 128);
        n /= 128;
        if (n) b = char(b | 0x80);
        out += b;
    } while (n);
    return out;
}

std::string str(const std::string& s) { return std::string{char(s.size() >> 8), char(s.size() & 0xff)} + s; }

std::string packet(unsigned char header, const std::string& body) { return char(header) + length_bytes(body.size()) + body; }

}  // namespace

std::string connect(const std::string& client_id, int keep_alive_seconds) {
    std::string body = str("MQTT");
    body += char(4);     // protocol level: 3.1.1
    body += char(0x02);  // clean session
    body += char(keep_alive_seconds >> 8);
    body += char(keep_alive_seconds & 0xff);
    return packet(0x10, body + str(client_id));
}

std::string subscribe(int packet_id, const std::string& topic) {
    return packet(0x82, std::string{char(packet_id >> 8), char(packet_id & 0xff)} + str(topic) + char(0));
}

std::string publish(const std::string& topic, const std::string& payload) { return packet(0x30, str(topic) + payload); }

std::string disconnect() { return std::string("\xE0\x00", 2); }

void Reader::feed(std::string_view bytes) { buf_.append(bytes); }

std::optional<Packet> Reader::next() {
    if (broken_ || buf_.size() < 2) return std::nullopt;
    std::size_t length = 0, i = 1;
    for (int shift = 0;; shift += 7, ++i) {
        if (i >= buf_.size()) return std::nullopt;  // the length isn't all here yet
        if (i > 4) {
            broken_ = true;
            return std::nullopt;
        }
        const auto b = static_cast<unsigned char>(buf_[i]);
        length |= std::size_t(b & 0x7f) << shift;
        if (!(b & 0x80)) break;
    }
    if (length > (64u << 10)) {  // parties send a few dozen bytes; anything this big isn't for us
        broken_ = true;
        return std::nullopt;
    }
    const std::size_t start = i + 1;
    if (buf_.size() < start + length) return std::nullopt;
    const auto header = static_cast<unsigned char>(buf_[0]);
    const std::string body = buf_.substr(start, length);
    buf_.erase(0, start + length);

    Packet p;
    p.type = header >> 4;
    if (p.type == 2 && body.size() >= 2) p.code = static_cast<unsigned char>(body[1]);
    if (p.type == 3) {
        if (body.size() < 2) {
            broken_ = true;
            return std::nullopt;
        }
        const std::size_t n = (std::size_t(static_cast<unsigned char>(body[0])) << 8) | static_cast<unsigned char>(body[1]);
        std::size_t at = 2 + n;
        if ((header >> 1) & 3) at += 2;  // QoS 1 or 2 carry a packet id
        if (at > body.size()) {
            broken_ = true;
            return std::nullopt;
        }
        p.topic = body.substr(2, n);
        p.payload = body.substr(at);
    }
    return p;
}

}  // namespace mqtt

}  // namespace nexus::party
