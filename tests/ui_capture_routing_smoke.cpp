// Provider-neutral Player/PIE UI input routing contract.
#include "../engine/northstarcpp/modules/viewport/ui_input_capture.hpp"
#include <cassert>
int main() {
    using namespace northstarcpp;
    UiDocument scene;
    UiDocumentNode hud;
    hud.kind=NORTHSTAR_UI_PANEL;
    hud.id="hud.htmlPanel";
    assert(!ui_input::captures(scene));
    assert(!ui_input::hit_testable(hud));
    UiPropertyValue enabled;
    enabled.kind=NORTHSTAR_UI_VALUE_BOOL;
    enabled.boolean=true;
    hud.properties.emplace_back("capture_input",enabled);
    assert(ui_input::captures(hud));
    assert(ui_input::hit_testable(hud));
    scene.nodes.push_back(hud);
    assert(ui_input::captures(scene));
    scene.nodes.front().properties.front().second.boolean=false;
    assert(!ui_input::captures(scene));
    UiDocumentNode control;
    control.kind=NORTHSTAR_UI_INPUT;
    assert(ui_input::hit_testable(control));
    control.kind=NORTHSTAR_UI_BUTTON;
    assert(ui_input::hit_testable(control));
    control.kind=NORTHSTAR_UI_TEXT;
    assert(!ui_input::hit_testable(control));
    return 0;
}
