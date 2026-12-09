#pragma once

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

}  // namespace nexus::shell
