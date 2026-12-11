#include "shell/screens/home.hpp"

#include "shell/ui/kit.hpp"

namespace nexus::shell {

HomeActions draw_home(const HomeView& v) {
    HomeActions a;
    ui::root_begin(24);
    a.settings = ui::brand_header();
    ui::space(10);
    a.play = ui::big_button(ui::Icon::Game, "Play", true, true);
    ui::space(2);
    a.studio = ui::big_button(ui::Icon::Wrench, "Studio", false, true);
    if (!v.note.empty()) ui::note(v.note, v.note_is_error);
    ui::root_end();
    return a;
}

UnlockActions draw_unlock(const UnlockView& v, char* key, std::size_t key_size) {
    UnlockActions a;
    ui::root_begin(24);
    ui::centered_text("Unlock Nexus", true);
    ui::space(6);
    ui::note("Paste the key from your purchase. Gumroad emails it to you, and it's on your Gumroad library page.", false);
    ui::space(4);
    a.unlock = ui::input_with_button("##key", "Your key", key, key_size, v.busy ? "Checking" : "Unlock") && key[0] && !v.busy;
    if (!v.error.empty()) ui::note(v.error, true);
    if (v.can_buy) {
        ui::space(6);
        a.buy = ui::big_button(ui::Icon::Link, "Get a key", false, true);
    }
    ui::root_end();
    return a;
}

}  // namespace nexus::shell
