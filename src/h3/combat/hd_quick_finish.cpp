// Block B1 part 1: HD.TE's quick finish and AskQB (h3/combat/hd_quick_finish.h). Handlers of HD_SOD.dll (image base
// 0x01000000): doCombat 0x010b3580, main 0x010b3e70, doSpellAI 0x010b3430, checkWin 0x010b4f20.
#include "h3/combat/hd_quick_finish.h"

#include "h3/mod/options.h"

namespace h3::combat {

namespace {

constexpr int32_t kFinishRoundLimit = 30;  // checkWin's handler: `cmp [cm + 0x13d6c], 0x1e; jle`
constexpr int32_t kFinishRestartRound = 1;

// playerData::isHuman of the record at `player` (the handler indexes g_game's players by the owner byte unchecked):
// a record outside 0..7 is not modelled (read as not human).
bool RecordHuman(const HdDoCombatInput& in, int32_t player) {
    return player >= 0 && player < 8 && in.human[size_t(player)] != 0;
}

}  // namespace

HdQuickFinish& HdQuickFinishState() {
    static HdQuickFinish state;
    return state;
}

bool HdQuickFinishOn() { return mod::Current().hd.extCombatMgr; }

std::string HdAskQuickBattleText(const std::string& line) { return line + "?"; }

size_t HdAskQuickBattleLine(size_t lines) {
    return lines > size_t(kHdAskQbTextLine) ? size_t(kHdAskQbTextLine) : 0;
}

void HdQuickFinishBeforeMain(HdQuickFinish& q, Battle& b, int32_t msgId, int32_t scanCode,
                             const std::function<int32_t(const char* text)>& ask) {
    if (msgId != kHdMsgKeyDown || !HdQuickFinishAsks(q, scanCode) || !ask) return;
    if (ask(kHdQuickFinishBattleEn) == kHdDialogYes) HdQuickFinishStart(q, b);
}

int HdQuickFinishAfterMain(HdQuickFinish& q, Battle* b, int32_t mainReturn) {
    // Also at 2: updateMouseGrid's oldHexes (ENG 0x696a08) cleared - the hover parts' (not ported).
    if (!HdQuickFinishOn() || mainReturn != kHdMainForward) return 0;
    return HdQuickFinishMainForward(q, b) ? 2 : 1;
}

void HdDoCombatEntry(const HdDoCombatInput& in, HdQuickFinish& q) {
    // The seven variables cleared, and 0x01119da4 (the stack of the reach display: HdCombatHover).
    HdCombatHoverState().reach = StackRef{};
    q.finishing = false;
    q.mine = q.other = false;
    q.minePlayer = q.otherPlayer = -1;
    q.mineHero = q.otherHero = 0;
    q.otherHuman = false;
    q.bottomViewHero = false;
    bool leftHuman = false, rightHuman = false;
    if (in.rightTown && in.rightTownOwner >= 0 && in.rightTownOwner < 8) {
        q.other = true;
        q.otherPlayer = in.rightTownOwner;
    }
    if (in.leftHero) {
        leftHuman = RecordHuman(in, in.leftOwner);
        if (in.leftOwner == in.localPlayer) {
            q.mineHero = 1;
            if (in.rightHero) q.otherHero = 2;
        }
    }
    if (in.rightHero) {
        rightHuman = RecordHuman(in, in.rightOwner);
        if (in.rightOwner == in.localPlayer) {
            q.mineHero = 2;
            if (in.leftHero) q.otherHero = 1;
        }
    }
    if (in.rightPlayer != -1) {
        rightHuman = RecordHuman(in, in.rightPlayer);
        if (in.rightPlayer == in.localPlayer) {
            q.mine = true;
            q.minePlayer = in.rightPlayer;
            if (in.leftHero) {
                q.other = true;
                q.otherPlayer = in.leftOwner;
            }
        }
    }
    if (leftHuman && q.mineHero == 0) {
        q.mineHero = 1;  // leftHuman implies the left hero
        q.otherHero = in.rightHero ? 2 : 0;
    }
    if (rightHuman && q.mineHero == 0) {
        q.mineHero = in.rightHero ? 2 : 0;  // the human right player may have no hero: the variable stays null
        q.otherHero = in.leftHero ? 1 : 0;
    }
    if (q.mineHero != 0) {
        q.mine = true;
        q.minePlayer = q.mineHero == 1 ? in.leftOwner : in.rightOwner;
    }
    if (q.otherHero != 0) {
        q.other = true;
        q.otherPlayer = q.otherHero == 1 ? in.leftOwner : in.rightOwner;
    }
    if (q.other && RecordHuman(in, q.otherPlayer)) q.otherHuman = true;
    q.bottomViewHero = q.mineHero == 1;
}

bool HdAsksQuickBattle(const HdQuickFinish& q, bool remoteOn) {
    if (!HdQuickFinishOn() || !remoteOn || q.QuickValue() == 0 || !mod::Current().hd.askQuickBattle) return false;
    return q.mine && !q.otherHuman;
}

bool HdQuickFinishAsks(const HdQuickFinish& q, int32_t scanCode) {
    return HdQuickFinishOn() && q.mine && !q.otherHuman && q.QuickValue() == 0 && scanCode == kHdQuickFinishKey;
}

void HdRefreshHidden(const HdQuickFinish& q, Battle& b) {
    if (q.haveHiddenInput) {
        HiddenBattleInput in = q.hiddenInput;
        in.quickCombat = q.QuickValue();
        b.field.hidden = IsHiddenBattle(in);
    } else {
        b.field.hidden = q.QuickValue() != 0;
    }
}

void HdQuickFinishStart(HdQuickFinish& q, Battle& b) {
    mod::NoteChange("HD.UI.Ext.CombatMgr: QuickFinishBattle");
    q.finishing = true;
    q.Quick() = 1;
    HdRefreshHidden(q, b);
}

bool HdQuickFinishMainForward(HdQuickFinish& q, Battle* b) {
    if (!HdQuickFinishOn() || !q.finishing) return false;
    q.finishing = false;
    q.Quick() = 0;
    if (b) HdRefreshHidden(q, *b);
    return true;
}

void HdQuickFinishCheckWin(HdQuickFinish& q, Battle& b) {
    if (!HdQuickFinishOn() || q.QuickValue() == 0 || !q.finishing || b.turnNumber <= kFinishRoundLimit) return;
    mod::NoteChange("HD.UI.Ext.CombatMgr: the finish stops after round 30");
    q.finishing = false;
    q.Quick() = 0;
    b.turnNumber = kFinishRestartRound;
    HdRefreshHidden(q, b);
}

bool HdQuickFinishSkipsSpellAi(const HdQuickFinish& q, const Battle& b) {
    // The replay's handler (0x01089970) has the same tests of the side; its own: the first fight of a battle that can be
    // fought again (state 1), as a quick combat.
    const bool finishing = HdQuickFinishOn() && q.finishing;
    const bool replayable = q.firstOfReplayable && q.QuickValue() != 0;
    if (!finishing && !replayable) return false;
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return false;
    // HD's own test (handler 0x010b3430), past the original's spells-cast / tactics / siege-weapon tests: the AI
    // would cast for this side (no player, not a human, auto spells under auto combat or the solo seat, or a hidden
    // battle) and the side's player is human. HD reads game::isHuman (ENG 0x4ce600: an index outside 0..7 reads
    // player 0), not the battle's notAi copy the original's own test uses, and tests all of EAX (TEST EAX,EAX) where
    // isHuman sets only AL: EAX keeps the player's index times 45 (lea eax,[eax+eax*4]; lea eax,[eax+eax*8]), whose
    // upper bytes are not zero for players 6 and 7 (270, 315), so HD takes those two as human whatever their flag.
    const int32_t owner = b.playerIds[size_t(side)];
    const int32_t index = owner < 0 || owner >= 8 ? 0 : owner;
    const bool human = q.IsHuman(owner) || ((index * 45) & ~0xff) != 0;
    const bool aiCasts = owner < 0 || !human || ((b.autoCombat || b.options.goSolo) && b.options.autoSpells) ||
                         b.field.hidden;
    if (!aiCasts || !human) return false;
    mod::NoteChange(finishing ? "HD.UI.Ext.CombatMgr: doSpellAI skipped while finishing"
                              : "HD+.ReplayableQB: doSpellAI skipped in the quick combat");
    return true;
}


HdCombatHover& HdCombatHoverState() {
    static HdCombatHover state;
    return state;
}

HdActionGuard::HdActionGuard(const Battle& b) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b.field.hidden)
    if (!HdQuickFinishOn() || b.field.hidden) return;
    HdCombatHover& h = HdCombatHoverState();
    active_ = true;
    saved_ = h.reachAllowed;
    h.reachAllowed = 0;
}

HdActionGuard::~HdActionGuard() {
    if (active_) HdCombatHoverState().reachAllowed = saved_;
}

}  // namespace h3::combat
