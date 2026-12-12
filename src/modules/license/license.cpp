#include "modules/license/license.hpp"

#include <cctype>
#include <cstdlib>

#include "core/json_peek.hpp"

namespace nexus::license {

namespace {

bool is_true(const std::string& json, const std::string& key) {
    const auto at = core::json_detail::value_at(json, key, 0);
    return at && json.compare(*at, 4, "true") == 0;
}

}  // namespace

Saved parse_saved(const std::string& text) {
    Saved s;
    std::size_t start = 0;
    while (start < text.size()) {
        auto end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.starts_with("key=")) s.key = clean_key(line.substr(4)).value_or("");
        else if (line.starts_with("checked=")) s.checked = std::strtoll(line.c_str() + 8, nullptr, 10);
        else if (line.starts_with("machine=")) s.machine = line.substr(8);
        else if (line.starts_with("seal=")) s.seal = line.substr(5);
    }
    return s;
}

std::string format_saved(const Saved& s) {
    return "key=" + s.key + "\nchecked=" + std::to_string(s.checked) + "\nmachine=" + s.machine + "\nseal=" + s.seal + "\n";
}

bool still_good(const Saved& s, std::int64_t now) {
    constexpr std::int64_t day = 24 * 60 * 60;
    // A check "in the future" means the clock was moved; a day either way is a time zone or a slow clock.
    return !s.key.empty() && s.checked <= now + day && now - s.checked < offline_days * day;
}

std::optional<std::string> clean_key(std::string_view typed) {
    while (!typed.empty() && std::isspace(static_cast<unsigned char>(typed.front()))) typed.remove_prefix(1);
    while (!typed.empty() && std::isspace(static_cast<unsigned char>(typed.back()))) typed.remove_suffix(1);
    if (typed.size() < 8 || typed.size() > 64) return std::nullopt;
    for (const char c : typed)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-') return std::nullopt;
    return std::string(typed);
}

std::string verify_body(const std::string& product_id, const std::string& key, bool count) {
    // Both are plain: the id is Nexus's own and clean_key() let only letters, digits and dashes through.
    return R"({"product_id":")" + product_id + R"(","license_key":")" + key + R"(","increment_uses_count":")" +
           (count ? "true" : "false") + R"("})";
}

Verdict read_answer(const std::string& json, bool counted) {
    if (!is_true(json, "success")) return {false, "That key isn't right. Check it and try again."};
    if (is_true(json, "refunded") || is_true(json, "chargebacked")) return {false, "That key's purchase was refunded, so it doesn't unlock Nexus."};
    if (is_true(json, "disputed") && !is_true(json, "dispute_won"))
        return {false, "That key's purchase is being disputed, so it doesn't unlock Nexus for now."};
    if (core::json_string_field(json, "subscription_ended_at")) return {false, "That key's membership has ended."};
    if (counted && core::json_int_field(json, "uses").value_or(0) > max_uses)
        return {false, "That key has been used on too many PCs. Ask the seller for help."};
    return {true, {}};
}

}  // namespace nexus::license
