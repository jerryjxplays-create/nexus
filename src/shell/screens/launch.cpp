#include "shell/screens/launch.hpp"

#include "shell/ui/kit.hpp"

namespace nexus::shell {

LaunchActions draw_launch(const LaunchView& v) {
    LaunchActions a;
    ui::root_begin(28);
    switch (v.phase) {
        case LaunchPhase::Ask: {
            ui::vcenter(v.compact ? 118.0f : 178.0f);
            if (!v.compact) {
                ui::centered_mark(52);
                ui::space(8);
            }
            ui::centered_text(v.title, true);
            ui::centered_text(v.detail, false);
            ui::space(12);
            const int b = ui::button_row({"No", "Yes"}, 1, v.can_say_yes ? -1 : 1);
            a.no = b == 0;
            a.yes = b == 1;
            break;
        }
        case LaunchPhase::Running: {
            if (v.compact) {
                ui::vcenter(110.0f);
            } else {
                ui::lotus(148.0f);  // the space under it: the status, the bar and Cancel
                ui::space(8);
            }
            ui::centered_text(v.title, true);
            ui::space(10);
            ui::progress_bar(v.progress);
            ui::space(16);
            a.cancel = ui::button_row({v.cancelling ? "Cancelling" : "Cancel"}, -1, v.cancelling ? 0 : -1) == 0;
            break;
        }
        case LaunchPhase::Failed: {
            ui::hazard_card(v.detail);
            ui::space(12);
            int b = -1;
            if (v.offer_anyway) b = ui::button_row({"Close", "Retry", "Launch anyway"}, 1);
            else if (v.offer_retry) b = ui::button_row({"Close", "Retry"}, 1);
            else b = ui::button_row({"Close"}, -1);
            a.close = b == 0;
            a.retry = b == 1;
            a.anyway = b == 2;
            break;
        }
    }
    ui::root_end();
    return a;
}

}  // namespace nexus::shell
