#pragma once

#include <cstddef>
#include <string>

namespace nexus::shell {

struct HomeView {
    std::string note;  // e.g. "Roblox isn't installed yet"; empty when all is well
    bool note_is_error = false;
};

struct HomeActions {
    bool play = false;
    bool studio = false;
    bool settings = false;
};

// The small first window: the Nexus name and a settings button, then Play and Studio.
HomeActions draw_home(const HomeView& view);

struct UnlockView {
    bool busy = false;     // checking a key
    bool can_buy = false;  // there's a page that sells keys
    std::string error;
};

struct UnlockActions {
    bool unlock = false;
    bool buy = false;
};

// In place of everything else until a key unlocks Nexus. `key` is the text box, edited in place.
UnlockActions draw_unlock(const UnlockView& view, char* key, std::size_t key_size);

}  // namespace nexus::shell
