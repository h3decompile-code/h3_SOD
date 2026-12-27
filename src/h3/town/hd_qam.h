#pragma once
// HD Mod's quick army management (QAM; block B5 part 1, re/notes/hd_mod.md "Block B5"): the shared helper set of
// HD_SOD.dll that HD's town screen, garrison window (here), hero screen, adventure panel and hero meeting (B3, B5
// part 2) call on a click with modifier keys over an army slot. Every function works on one or two armies (seven
// creature types, seven counts: H3Army) and is ported 1:1 from HD_SOD.dll (addresses with the DLL at 0x01000000):
//   FUN_010c9e40 the dispatcher (modifiers, army, slot, other army, owner hero, current slot);
//   FUN_010c8ed0 / FUN_010c8e00 Shift: an even split of the creature over its stacks (+ one empty slot) / a half
//     split into the first empty slot (UI.QuickArmyManagementMode = HD.Option.ArmyMngMode 0 / 1);
//   FUN_010c8b30 Ctrl: one creature into the first empty slot; FUN_010c8af0 merge a stack into another;
//   FUN_010c90d0 Alt: gather every stack of the creature into the slot;
//   FUN_010c9400 / FUN_010c9140 move a stack into the other army (mode 0: merge first / mode 1: same slot first);
//   FUN_010c9680 / FUN_010c9290 the same but the army's last stack leaves one creature behind;
//   FUN_010c9870 / FUN_010c9b20 move every stack (strongest first: level, upgrade tier, speed; the second keeps one
//     creature of the last stack, the clicked one moved last);
//   FUN_010c95d0 move all but one creature of a stack into a slot (the town / garrison window's commands 10 / 11);
//   FUN_010c8a20 / FUN_010c8a90 exchange two slots (B3's adventure panel).
// The upgrade tier is HD's own table (FUN_010ca400 builds it at start-up, DAT_01119ebc: 12 bytes per creature, +8).
#include <cstdint>
#include <functional>
#include <vector>

#include "h3/game/creatures.h"
#include "h3/town/recruit.h"

namespace h3::town::hdqam {

// The message qualifiers HD compares (message +0xc, exact values).
enum Mode : int32_t {
    kShift = 1,             // split (mode 0: even over the creature's stacks; mode 1: half to the first empty slot)
    kCtrl = 4,              // one creature to the first empty slot (a stack of one joins another stack)
    kCtrlShift = 5,         // one creature to every empty slot
    kAlt = 0x20,            // gather the creature's stacks into the slot
    kAltShift = 0x21,       // dismiss the stack (asks when it is not the army's only one)
    kCtrlAlt = 0x24,        // move the stack (or, on the owner cell, every stack) to the other army
    kCtrlAltShift = 0x25,   // move every stack to the other army (a hero keeps one creature)
};

// What the helpers read besides the armies: the creature table (level +4, speed +0x50), HD's creature count (the
// image's dword at 0x5c8047: 150) and the run-time mode (HD.Option.ArmyMngMode, UI.QuickArmyManagementMode).
struct Context {
    const std::vector<game::CreatureInfo>* creatures = nullptr;
    int32_t creatureLimit = game::kCreatureCount;
    bool mode1 = false;
    // The dismiss question (normalDialog(genrltxt line 13, 2, ...)): true when the player answered yes (0x7805).
    std::function<bool()> askDismiss;
    // Set when a step would read outside the creature table (a creature id outside 0..149 in an army being sorted;
    // HD reads memory past its tables there): the caller refuses.
    bool refused = false;
};

// HD's upgrade tier of a creature (FUN_010ca400's table +8): 0 a base creature, 1 an upgraded one, 2 the four
// dragons 132..135; ids past the creature limit read 0 (the callers' guard).
int32_t UpgradeTier(int32_t id);

// FUN_010c9e40(modifiers, army, slot, other, ownerHero, current): 0 - not handled (the original handler runs), any
// other value - handled. ownerHero is the clicked army's hero (-1: a town's or garrison's own army); current is the
// window's current slot (manager +0x128), used by Ctrl+Alt on the owner cell.
int32_t Dispatch(Context& c, int32_t modifiers, ArmyRef army, int32_t slot, const ArmyRef* other, int32_t ownerHero,
                 int32_t current);

// The single steps (the same names as HD's functions' roles).
int32_t SplitEven(ArmyRef a, int32_t slot);                   // FUN_010c8ed0
int32_t SplitHalf(ArmyRef a, int32_t slot);                   // FUN_010c8e00
int32_t SplitOne(ArmyRef a, int32_t slot);                    // FUN_010c8b30
void Merge(ArmyRef a, int32_t from, int32_t to);              // FUN_010c8af0
int32_t Gather(ArmyRef a, int32_t slot);                      // FUN_010c90d0
int32_t MoveStack(const Context& c, ArmyRef dst, ArmyRef src, int32_t slot);          // FUN_010c9400
int32_t MoveStackKeepOne(const Context& c, ArmyRef dst, ArmyRef src, int32_t slot);   // FUN_010c9680
void MoveAll(Context& c, ArmyRef dst, ArmyRef src);                                   // FUN_010c9870
void MoveAllKeepOne(Context& c, ArmyRef dst, ArmyRef src, int32_t keep);              // FUN_010c9b20
int32_t MoveAllButOne(ArmyRef dst, int32_t dstSlot, ArmyRef src, int32_t srcSlot);    // FUN_010c95d0
void Exchange(ArmyRef a, int32_t i, ArmyRef b, int32_t j);                            // FUN_010c8a20

// HD's recruit window amount (UI.RecruitDlg.AutoSet, HD.SoD 0x01038a00 / 0x01038b20 / 0x01038d30): the window code
// (ui/screens/recruit_window.cpp) sets the amount with RecruitClamp after each step.
// FUN_01038a00's bound: n within 0..maxAvail (min first, so a negative maxAvail gives 0).
inline int32_t RecruitClamp(int32_t n, int32_t maxAvail) {
    const int32_t v = n < maxAvail ? n : maxAvail;
    return v < 0 ? 0 : v;
}
// The Max button's release: all, or one when the amount already is all.
inline int32_t RecruitMaxToggle(int32_t numberToBuy, int32_t maxAvail) { return numberToBuy == maxAvail ? 1 : maxAvail; }
// Another creature picked: the amount kept, at least one.
inline int32_t RecruitKeepOnSwitch(int32_t numberToBuy) { return numberToBuy < 2 ? 1 : numberToBuy; }

}  // namespace h3::town::hdqam
