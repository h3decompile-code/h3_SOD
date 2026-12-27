#pragma once
// HD Mod's adventure manager (HD.UI.Ext.AdvMgr bit 1, Options::Hd::extAdvMgr; HD_SOD.dll at 0x01000000, re/notes/hd_mod.md
// "Block B3 part 1"): what its hooks add to advManager's handlers (h3/adv/adv_manager.h).
//   processSelect 0x409740 -> 0x0101c290: the stacks of the lower right panel are chosen, moved, merged, split and shown
//     as in the hero screen, with HD's quick army keys (h3/town/hd_qam.h); the lists' order by a key and a click;
//   processDeSelect 0x4099d0 -> 0x0101bef0: a click on a stack does not turn the panel;
//   processRightSelect 0x402e70 -> 0x0101ccf0: a right click on a stack shows it;
//   processKeyPress' call 0x4089dc -> 0x0101d850: R, G, B and F5;
//   main 0x408710 -> 0x0101da00: the middle mouse button opens HD's menu.
#include "h3/adv/adv_manager.h"

namespace h3::adv {

// The panel's slot under a point of the screen (HD_SOD 0x0101bd20), -1 none; the slot's place on the screen
// (0x0101bde0: where its frame goes).
int HdPanelSlot(int mouseX, int mouseY);
struct HdPanelCell {
    int x = 0, y = 0;
    static constexpr int kSide = 0x24;
};
HdPanelCell HdPanelFrameAt(int slot);

// Each returns whether HD's code took the message (the original's handler then does not run).
bool HdSelect(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg);
bool HdDeSelect(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg);
bool HdRightSelect(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg);
// main's first test (HD_SOD 0x0101da00): the messages HD adds go no further; the middle button's release opens the menu.
bool HdMouse(AdvInputHost& host, const ui::Message& msg);
// processSearch 0x40ebf0 -> 0x0101ac00: true - the original digs. On the own turn: a hero with its whole day left is
// asked first; without a hero nothing.
bool HdMayDig(const AdvInputWorld& w, AdvInputHost& host);
// After processKeyPress took the key.
void HdKeyPressed(const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg);

// After processKeyPress, whatever it returned (HD.UI.Suits' hook on the call 0x4089dc, HD_SOD 0x010b01e0): the current
// hero of the own turn puts a costume on (h3/game/hd_suits.h).
void HdSuitKey(const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg);

}  // namespace h3::adv
