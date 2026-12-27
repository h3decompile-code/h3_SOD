#pragma once
// Block B1 part 1: HD.TE's quick finish of a battle (HD.UI.Ext.CombatMgr bit 2) and its quick-combat question
// (HD.Option.AskQB), the logic half (re/notes/hd_mod.md "Block B1"). HD_SOD.dll keeps the state in process-wide
// variables; ours mirrors them in HdQuickFinishState().
//  - advManager::doCombat HiHook 0x4ad160 (handler 0x010b3580): the state reset and filled from the battle's sides
//    (HdDoCombatEntry); in a network game with quick combat on and AskQB set, a local human against a non-human is
//    asked "Quick Combat?" (GENRLTXT 575 + "?") and on any answer but Yes the battle runs with quick combat off.
//  - combatManager::main HiHook 0x473a00 (0x010b3e70): Q (scan code 0x10, a key down) while the local human takes part
//    against a non-human and quick combat is off asks HD's "QuickFinishBattle"; Yes turns the finish on and g_config's
//    quick combat on (isQuickCombat: the rest of the battle is hidden, the computer plays every stack). When main
//    returns 2 (forward: the battle's end) the prefs are written, and a running finish ends: quick combat off, the
//    prefs written again.
//  - combatManager::doSpellAI HiHook 0x422f20 (0x010b3430): while finishing, the human side's hero casts nothing.
//  - combatManager::checkWin HiHook 0x475c20 (0x010b4f20): a finish past round 30 stops (quick combat off) and the
//    round counter (+0x13d6c) becomes 1, before the original's quick-combat auto-resolve test.
#include <array>
#include <cstdint>
#include <functional>
#include <string>

#include "h3/combat/battle.h"
#include "h3/combat/battle_stack.h"

namespace h3::combat {

struct HdQuickFinish {
    bool finishing = false;     // 0x01119eb4: Q was answered Yes
    bool firstOfReplayable = false;  // 0x01119278 = 1: the first fight of a battle that can be fought again (hd_replay.h)
    // 0x01119aa8 / 0x01119ab0: the local human's player record and the other side's (a record pointer: set even when
    // the hero's owner byte is outside 0..7); the index each points at.
    bool mine = false, other = false;
    int32_t minePlayer = -1, otherPlayer = -1;
    // 0x01119994 / 0x01119ccc: the hero of the local human's side and the other hero (0 none, 1 left, 2 right).
    int32_t mineHero = 0, otherHero = 0;
    bool otherHuman = false;    // 0x01119cd8: the other side's player is human (no quick finish then)
    // doCombat's bottom view: the local human is the left hero (advManager +0x398 = 3, updBottomView(0, 1, 1)).
    bool bottomViewHero = false;
    // g_config's quick combat (ENG 0x6987cc) as the host keeps it (null: `ownQuickCombat`).
    int32_t* quickCombat = nullptr;
    int32_t ownQuickCombat = 0;
    // isQuickCombat's inputs other than the quick combat word (the battle's), to refresh BattleField::hidden after a
    // change; without them hidden follows the word alone.
    bool haveHiddenInput = false;
    HiddenBattleInput hiddenInput;
    // game::isHuman's records (players' +0xe2): game::isHuman clamps an index outside 0..7 to 0.
    std::array<uint8_t, 8> human{};

    int32_t& Quick() { return quickCombat ? *quickCombat : ownQuickCombat; }
    int32_t QuickValue() const { return quickCombat ? *quickCombat : ownQuickCombat; }
    bool IsHuman(int32_t player) const { return human[size_t(player >= 0 && player < 8 ? player : 0)] != 0; }
};
// The process-wide state (HD_SOD's variables).
HdQuickFinish& HdQuickFinishState();
// HD.UI.Ext.CombatMgr bit 2 is in force (mod::Options::Hd::extCombatMgr).
bool HdQuickFinishOn();

// The texts: HD's #en.ini / #ru.ini QuickFinishBattle, and AskQB's format "%s?" (HD_SOD 0x0110bf58) over GENRLTXT 575
// (0x23f; the table's first line when it has fewer than 576 lines).
inline constexpr const char* kHdQuickFinishBattleEn = "Finish with {Quick Combat}?";
inline constexpr int32_t kHdAskQbTextLine = 0x23f;
std::string HdAskQuickBattleText(const std::string& line);
// The GENRLTXT line the question formats: 0x23f, or 0 when the table has no more than 0x23f lines.
size_t HdAskQuickBattleLine(size_t lines);

// doCombat's sides as its HiHook reads them (the owner bytes +0x22 of the heroes, the town's +1).
struct HdDoCombatInput {
    bool leftHero = false, rightHero = false;
    int8_t leftOwner = -1, rightOwner = -1;  // the heroes' owner bytes
    int32_t rightPlayer = -1;                // doCombat's iRightPlayer
    bool rightTown = false;
    int8_t rightTownOwner = -1;
    int32_t localPlayer = -1;                // game::getLocalPlayerGamePos
    std::array<uint8_t, 8> human{};          // playerData::isHuman of players 0..7
};
// The handler's state reset and filled (0x010b3580 up to the question), whatever the option (the callers test
// HdQuickFinishOn: HD installs the hook with the bit).
void HdDoCombatEntry(const HdDoCombatInput& in, HdQuickFinish& q);
// AskQB's question is asked: g_remoteOn, quick combat on, AskQB, the local human takes part, the other is not human.
bool HdAsksQuickBattle(const HdQuickFinish& q, bool remoteOn);
// main's Q: the question is asked for this key down (scan code).
inline constexpr int32_t kHdQuickFinishKey = 0x10;
bool HdQuickFinishAsks(const HdQuickFinish& q, int32_t scanCode);
// Q's Yes: the finish on, quick combat on, the battle's hidden flag refreshed.
void HdQuickFinishStart(HdQuickFinish& q, Battle& b);
// main returned 2 (forward): a running finish ends (quick combat off, hidden refreshed). Returns whether it was running
// (HD then writes the prefs a second time).
bool HdQuickFinishMainForward(HdQuickFinish& q, Battle* b);
// main's handler around the original (0x010b3e70, its quick finish part): before it, a key down (message 1) of Q
// asks through `ask` (normalDialog(text, 2): the dialog's return) and Yes starts the finish; after it, main's return
// 2 (forward) writes the prefs and ends a running finish (written again). Returns the number of writePrefs calls.
// The battle may be null at the battle's end (the host refreshes the hidden flag after the results).
inline constexpr int32_t kHdMsgKeyDown = 1, kHdMainForward = 2, kHdDialogYes = 0x7805;
void HdQuickFinishBeforeMain(HdQuickFinish& q, Battle& b, int32_t msgId, int32_t scanCode,
                             const std::function<int32_t(const char* text)>& ask);
int HdQuickFinishAfterMain(HdQuickFinish& q, Battle* b, int32_t mainReturn);
// checkWin's entry: past round 30 of a finish, the finish stops and the round counter becomes 1.
void HdQuickFinishCheckWin(HdQuickFinish& q, Battle& b);
// doSpellAI: the human side's spell turn is skipped while finishing, and in a quick combat the player may fight again by
// hand (hd_replay.h, HiHook 0x422f20 0x01089970: no spell point is spent) (doSpellAI's own early exits are the caller's;
// this is the handler's test after them: the side's player is human and the finish runs).
bool HdQuickFinishSkipsSpellAi(const HdQuickFinish& q, const Battle& b);
// BattleField::hidden as isQuickCombat gives it with the quick combat word now.
void HdRefreshHidden(const HdQuickFinish& q, Battle& b);


// Block B1 part 1b: the hover parts' process-wide state (HD_SOD's variables; the drawing is ui/combat/hd_hover.h).
struct HdCombatHover {
    // 0x01119da4: the stack whose reach the screen shows while Ctrl / Shift is held (none: side -1); cleared by
    // doCombat's handler at every battle's start.
    StackRef reach;
    bool keyDown = false;   // 0x01119db0: Ctrl or Shift is down (the first key down counts, its key up ends it)
    bool ctrl = false;      // 0x01119aac: the key was Ctrl (the reach ignores the other stacks), else Shift
    // 0x01114944: the reach may be drawn (1 from the start; 0 while processNextAction runs, restored after).
    int32_t reachAllowed = 1;
    // 0x01114914 / 0x0111491c: the attack cursor and the hex of the last attack shadow (-1: none; they survive
    // battles, as HD's do).
    int32_t lastCursor = -1, lastHex = -1;
};
HdCombatHover& HdCombatHoverState();
// processNextAction's HiHook (0x4786b0 -> 0x010b3c20): with the shaded moves option on in a shown battle, the reach is
// not drawn while the action runs (0x01114944 saved, cleared, restored). The flag is restored whatever that
// option, which only gates its drawing: the guard's effect is the same.
class HdActionGuard {
public:
    explicit HdActionGuard(const Battle& b);
    ~HdActionGuard();
    HdActionGuard(const HdActionGuard&) = delete;
    HdActionGuard& operator=(const HdActionGuard&) = delete;

private:
    bool active_ = false;
    int32_t saved_ = 0;
};

}  // namespace h3::combat
