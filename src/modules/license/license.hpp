#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// The key that unlocks Nexus. Gumroad makes one per sale and checks it: POST api.gumroad.com/v2/licenses/verify.
// The app sends the request (app/app.cpp); this part is plain logic, so the tests can run it.
namespace nexus::license {

// license.txt: the key, when Gumroad last said it was good (Unix seconds), the PC it's on, and the app's seal over all
// three (app/app.cpp), so a copied or edited file doesn't count.
struct Saved {
    std::string key;
    std::int64_t checked = 0;
    std::string machine, seal;
};
Saved parse_saved(const std::string& text);
std::string format_saved(const Saved& s);

// A key keeps Nexus unlocked without internet for this long after Gumroad last said it was good.
constexpr std::int64_t offline_days = 14;
bool still_good(const Saved& s, std::int64_t now);

// The key as typed, trimmed; nullopt when it can't be a Gumroad key (letters, digits and dashes).
std::optional<std::string> clean_key(std::string_view typed);

// What Nexus sends Gumroad. `count` adds one to the key's use count: done once per PC, when the key is typed in.
std::string verify_body(const std::string& product_id, const std::string& key, bool count);

// More PCs than this typing in the same key, and it stops unlocking new ones.
constexpr std::int64_t max_uses = 5;

struct Verdict {
    bool ok = false;
    std::string why;  // when not ok, in words for the person
};
// Gumroad's answer. It answers HTTP 404 for a key it doesn't know: pass "" for that.
Verdict read_answer(const std::string& json, bool counted);

}  // namespace nexus::license
