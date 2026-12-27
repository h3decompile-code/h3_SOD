#pragma once
// Block B1 part 1b: HD.TE's hover parts of the combat screen under HD.UI.Ext.CombatMgr bit 2 (re/notes/hd_mod.md
// "Block B1 part 1"). Handlers of HD_SOD.dll (image base 0x01000000; ENG addresses of the hooked code):
//  - updateMouseGrid(hex, allow) HiHook 0x493f10 -> 0x010b4570, in place of the original wrapper: a two-hex
//    creature's hover shadow covers both its cells (the hovered one and the tail its side stands on), and the shadow
//    is shown only on cells the acting stack can reach (the grid's shade); over another stack the shadow is left to
//    the attack hexes;
//  - checkSetMouseDirection HiHook 0x474330 -> 0x010b4a40, after the original: the cells the attacker will stand on
//    for the attack cursor (one or two by the creature's width) get the shadow;
//  - main HiHook 0x473a00 -> 0x010b3e70 (with its helper 0x010b3cb0): while Ctrl or Shift is held, the stack under the
//    pointer has its reach drawn over the battlefield (Ctrl: as if no stack stood anywhere), and in the tactics phase a
//    click on an own stack makes it the acting one (the placement's Wait until it comes up) with the arrow pointer over
//    such stacks;
//  - drawBackground's updateGrid call 0x4939d3 -> 0x010b3a00: the reach drawn (HD's CCNSShd.pcx shadow over the cells
//    setupGridForArmy shades for that stack), the battle's state put back after;
//  - processNextAction 0x4786b0 -> 0x010b3c20: combat/hd_quick_finish.h HdActionGuard.
// The process-wide variables are combat::HdCombatHover (combat/hd_quick_finish.h).
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/combat/battle.h"
#include "h3/combat/hd_quick_finish.h"
#include "h3/ui/message.h"

namespace h3::ui {

struct CombatScreen;

// The cursor frames of the attack directions the attack hexes know (combatDirections' frames 7..14).
inline constexpr int32_t kHdFirstAttackCursor = 7, kHdLastAttackCursor = 14;
// The scan codes of the reach keys and the tactics pick's message ({0x200, 0xc}: a click; the placement's Wait button
// 0x8fc sent as {0x200, 0xd, 0x8fc}).
inline constexpr int32_t kHdKeyCtrl = 0x1d, kHdKeyShift = 0x2a;
inline constexpr int32_t kHdClickEvent = 0xc, kHdWaitEvent = 0xd, kHdWaitButton = 0x8fc;

// updateMouseGrid(hex, hexes, force)'s call one of the handlers makes (none: call false).
struct HdMouseGridCall {
    bool call = false;
    int32_t hex = -1;
    std::vector<int32_t> hexes;
    bool force = false;
};

// updateMouseGrid(hex, allow)'s handler: nothing while an action runs unless allowed; else the call it makes and its
// statics (the attack shadow's cursor and hex reset when over another stack). nullopt: the acting stack outside the
// records (not reproduced).
std::optional<HdMouseGridCall> HdMouseGridHexes(combat::HdCombatHover& h, const combat::Battle& b, int32_t hex,
                                                bool allowDuringAction, bool processingAction, bool shadeMoves);
// checkSetMouseDirection's handler after the original (the cursor it set: b.lastAttackCursor): the attacker's cells;
// called when the cursor or the hex changed since the last attack shadow (both kept). The caller also sets
// updateMouseGrid's lastMouseGridIndex to -1 first, whatever the call. nullopt: as above.
std::optional<HdMouseGridCall> HdAttackHexes(combat::HdCombatHover& h, const combat::Battle& b, int32_t hex);
// The helper 0x010b3cb0: the stack under (x, y) becomes the reach display's (none over an empty cell, over the acting
// stack outside the tactics phase, or while the computer acts). Whether it changed: the caller then clears
// updateMouseGrid's old hexes, marks the battlefield for a redraw and draws a frame (resetLimitCreature,
// drawFrame(1, 0, 0, 0, 1, 0)). Nothing without the shaded moves option (0x698814, g_config +0x6c), in a hidden battle or without the window.
// nullopt: isComputerAction's refusal.
// `isComputerAction`: combatManager::isComputerAction(army) of the acting stack (unset: combat::IsComputerAction; the
// stand test scripts it).
std::optional<bool> HdSetReach(combat::HdCombatHover& h, const combat::Battle& b, int32_t x, int32_t y,
                               bool shadeMoves, bool haveWindow,
                               const std::function<std::optional<bool>()>& isComputerAction = {});
// The tactics arms of main's handler apply: quick combat off, the placement phase, the acting side's player a local
// human (playerData::isLocalHuman of the side's owner: the battle's copy, Battle::localHuman).
bool HdTacticsPickActive(const combat::Battle& b, int32_t quickCombat);
// The stack a tactics click at (x, y) picks: an own stack of the acting side, not the acting one (by its index), not a
// war machine or an arrow tower. Null: none. nullopt: a cell's stack outside the records (not reproduced).
std::optional<combat::StackRef> HdTacticsPickStack(const combat::Battle& b, int32_t x, int32_t y);
// main's handler arms before the quick finish, over the host's calls.
struct HdHoverMainHost {
    std::function<void(int32_t& x, int32_t& y)> mouseCoords;            // mouseManager::mouseCoords GOG 0x50d500
    // The helper 0x010b3cb0 (HdSetReach) with its redraw when it changed; nullopt: refused.
    std::function<std::optional<bool>(int32_t x, int32_t y)> setReach;
    std::function<void()> resetMouseGridIndex;                          // updateMouseGrid's lastMouseGridIndex = -1
    std::function<int(Message& msg)> original;                          // the original main
    std::function<bool()> stopped;                                      // the battle failed or ended
    std::function<void()> updateScreen;                                 // heroWindowManager::H3Redraw (whole screen)
    std::function<void(int32_t frame, int32_t set)> setPointer;         // mouseManager::SetCursor
};
enum class HdHoverStep { Continue, Return, Refused };
struct HdHoverResult {
    HdHoverStep step = HdHoverStep::Continue;
    int ret = 0;              // main's return with Return
    const char* what = "";    // the refusal
};
// The arms in HD's order: Ctrl / Shift down (once) - the reach at the pointer, a mouse move there sent to the
// original; their key up - the reach cleared, the same move; a tactics click on an own stack - the Wait until it acts,
// the screen updated, main returns 1; a mouse move - the reach follows it while the key is down, and over an own
// stack in the tactics phase the original runs, the arrow pointer is set and main returns 0. HD's endless Wait loop
// (a Wait that never brings the stack up) stops after two turns of every slot, refused.
HdHoverResult HdHoverMainArms(combat::HdCombatHover& h, const combat::Battle& b, int32_t quickCombat, Message& msg,
                              const HdHoverMainHost& host);
// drawBackground's handler after updateGrid: the reach of HdCombatHover::reach shaded over the saved battlefield
// (CombatScreen::postGrid) through HD's CCNSShd.pcx, setupGridForArmy run for that stack with the tactics flag off
// (and with Ctrl every cell's stack removed), the stack, the cells, the grid's shade and the flag put back after.
// `setupGrid`: setupGridForArmy on the battle's own search (its search state is not put back, as in HD). false: not
// reproduced (counted on the screen).
bool HdDrawReach(CombatScreen& s, combat::Battle& b,
                 const std::function<std::optional<bool>(combat::StackRef)>& setupGrid);

}  // namespace h3::ui
