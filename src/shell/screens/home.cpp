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

}  // namespace nexus::shell
