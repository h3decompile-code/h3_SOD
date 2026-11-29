#include "h3/ui/combat/combat_manager.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "h3/adv/hero_magic.h"
#include "h3/combat/ai_melee.h"
#include "h3/combat/ai_retreat.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/battle_end.h"
#include "h3/combat/combat_path.h"
#include "h3/combat/siege.h"
#include "h3/combat/damage.h"
#include "h3/combat/next_army.h"
#include "h3/mod/options.h"
#include "h3/ui/combat/spell_hints.h"
#include "h3/ui/input.h"
#include "h3/ui/sprite.h"

namespace h3::ui {

using combat::Battle;
using combat::BattleStack;
using combat::StackRef;
using content::ArtifactId;
using content::BattleAction;
using content::CreatureId;
using content::SpellId;

namespace {

// mouseManager's pointer sets.
constexpr int32_t kSetCombat = 2, kSetSpell = 3;
constexpr int32_t kPointerDefault = 6;  // the combat set's arrow
// processCombatMsg's keys.
// The log's scroll up is keypad 8 (0x48) in the exe's key table (homm3-decomp names it KEYCODE_KP_MINUS, 0x4a: that
// key does nothing here).
constexpr int32_t kKeyF5 = 0x3f, kKeyF6 = 0x40, kKeyF7 = 0x41, kKeyF8 = 0x42, kKeyLogUp = kKeyKp8,
                  kKeyF = 0x21, kKeyT = 0x14;
constexpr int32_t kFaerieDragon = Raw(CreatureId::FaerieDragon);  // 0x86
constexpr uint32_t kImmobilized = 0x200000, kShooter = combat::kShooter;
// normalDialog's types (TCombatWindow's world dialog).
constexpr int32_t kDialogMessage = 1, kDialogQuestion = 2, kDialogQuickInfo = 4;
// combat::kWallTargets' rows: the upper tower, the lower tower, the keep.
constexpr int32_t kWallTargetUpperTower = 0, kWallTargetLowerTower = 6, kWallTargetKeep = 7;
constexpr int32_t kNoLastCommand = -99;  // m_lastCommand reset: the next command's hint is always shown
// GENERAL_TEXT_* of the hint line and the buttons.
enum : int32_t {
    kTextRetreatPrompt = 29,
    kTextNotEnoughGold = 30,
    kTextSurrenderOffer = 33,
    kTextAttackDamage = 37,
    kTextShootLastShot = 38,
    kTextNoHeroForSpell = 128,
    kTextSpellAlreadyCast = 129,
    kTextViewTowers = 157,
    kTextAttack = 221,
    kTextMoveCursor = 295,
    kTextFlyCursor = 296,
    kTextShootCursor = 297,
    kTextViewInfo = 298,
    kTextNoShotsLeft = 299,
    kTextViewHero = 418,
    kTextViewEnemyHero = 419,
    kTextFirstAid = 420,
};

bool InCombatArea(int32_t x, int32_t y) {
    return x >= kCombatAreaLimits.minX && x <= kCombatAreaLimits.maxX && y >= kCombatAreaLimits.minY &&
           y <= kCombatAreaLimits.maxY;
}

}  // namespace

CombatManager::CombatManager(Ui& ui, CombatScreen& screen, CombatView& view, CombatWindow& window, Battle& battle,
                             CombatManagerWorld& world)
    : ui_(ui), screen_(screen), view_(view), window_(window), b_(battle), world_(world) {}

int CombatManager::Open() {
    status = 1;
    return 0;
}

void CombatManager::Fail(const std::string& what) {
    if (!failed && world_.refused) world_.refused(what);
    failed = true;
    failure = what;
}

std::optional<bool> CombatManager::Computer() { return combat::IsComputerAction(b_); }

int CombatManager::Main(Message& msg) {
    auto terminate = [&msg] {
        msg.id = kMsgExecutive;
        msg.codeX = screens::kExecTerminate;
        return kForward;
    };
    if (over || failed) return terminate();
    combat::LoopInputs& loop = *world_.loop;
    if (!DoAnimations(screen_, b_, *world_.rng)) screen_.refused = 0;  // a frame not drawn: the battle goes on
    // Auto combat (or the solo seat) gives way to a key or a click: the other messages (the pointer's moves) are read
    // off the queue until one comes or the queue is empty.
    if (b_.thisNetHasControl && (b_.autoCombat || b_.options.goSolo)) {
        const std::optional<bool> computer = Computer();
        if (computer && *computer) {
            while (msg.id != kMsgKeyDown && msg.id != kMsgLeftDown && msg.id != kMsgLeftUp && msg.id != kMsgRightDown &&
                   msg.id != kMsgRightUp && msg.id != 0)
                msg = ui_.input->GetEvent();
        }
        if (computer && *computer && msg.id != 0) {
            if (world_.trace) world_.trace("auto combat gives way to message " + std::to_string(msg.id));
            ui_.input->Flush();
            b_.autoCombat = 0;
            if (world_.prepareSide) world_.prepareSide(b_.currentActiveSide);
            if (!combat::GetControl(b_, *loop.search, *loop.retreat, *loop.path, *world_.context, *world_.rng)) {
                Fail("getControl");
                return terminate();
            }
        }
    }
    if (world_.prepareSide) world_.prepareSide(b_.currentActiveSide);
    int ret = kConsume;
    loop.human = [this, &msg, &ret]() -> std::optional<bool> {
        ret = ProcessCombatMsg(msg);
        return failed ? std::nullopt : std::optional<bool>(true);
    };
    // RS_COMBAT_END_PLACEMENT from the other machine (main GOG 0x47451a..0x474567): finishCreaturePlacement (the
    // window's end and resetRound only while the placement runs), then nextArmy(1) in any case. Unlike the window's
    // end-of-placement button, main neither clears m_lastMovedArmy nor redraws the field (uitest8: ours did both).
    if (loop.net && !loop.net->endPlacement)
        loop.net->endPlacement = [this, &loop]() -> bool {
            if (combat::FinishCreaturePlacement(b_)) {
                window_.EndPlacementPhase();
                combat::LoopTrace trace;
                if (!combat::ResetBattleRound(b_, *world_.context, *world_.rng, &trace)) return false;
            }
            return combat::NextArmy(b_, true, loop.heroes, *loop.search, *loop.retreat, *loop.path, *world_.context,
                                    *world_.rng)
                .has_value();
        };
    const int32_t actionBefore = b_.nextAction;
    const std::optional<combat::LoopStep> step = combat::CombatMain(b_, loop, *world_.context, *world_.rng);
    if (world_.trace && (actionBefore != b_.nextAction || !step))
        world_.trace("main: action " + std::to_string(actionBefore) + " -> " + std::to_string(b_.nextAction) +
                     (step ? "" : " (refused)") + ", stack " + std::to_string(b_.currentMonSide) + "/" +
                     std::to_string(b_.currentMonIndex) + ", control " + std::to_string(b_.thisNetHasControl));
    loop.human = nullptr;
    // The loop's messages (the Shackles of War's refusals: formatted with the acting side's hero).
    if (loop.answers && world_.dialog) {
        for (int32_t text : loop.answers->told) {
            const int32_t side = b_.currentActiveSide;
            const game::HeroState* h = side == 0 || side == 1 ? b_.field.heroes[size_t(side)] : nullptr;
            const std::string name = h ? game::HeroNameText(*h) : std::string();
            world_.dialog(FormatText(view_.General(text).c_str(), name.c_str()), kDialogMessage);
        }
        loop.answers->told.clear();
    }
    if (!step) {
        Fail("combatManager::main");
        return terminate();
    }
    if (*step == combat::LoopStep::Exit) {  // the attacking player dropped: the battle is left as it stands
        over = true;
        return terminate();
    }
    if (*step == combat::LoopStep::Over) {
        if (!world_.end) {  // a stand without the battle's end (checkWin's doVictory): not reproduced there
            Fail("checkWin: no end inputs");
            return terminate();
        }
        result = combat::FinishBattle(b_, *world_.end, *world_.context);
        if (!result) Fail("checkWin: doVictory");
        over = true;
        return terminate();
    }
    return (msg.id & kMsgExecutive) ? kForward : ret;
}

void CombatManager::UnshowPanels() {
    for (auto& p : window_.heroPanels)
        if (p) p->UnShow();
    for (auto& p : window_.creaturePanels)
        if (p) p->UnShow();
}

int CombatManager::ProcessCombatMsg(Message& msg) {
    const combat::LoopInputs& loop = *world_.loop;
    switch (msg.id) {
    case kMsgWidget:
        if (msg.qualifier & kModRight) {
            if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
                if (msg.codeY == 0 || msg.codeY == 1) {
                    RightClick(b_.lastCellIndex);
                } else {
                    window_.ProcessRightSelect(msg);
                }
            }
            break;
        }
        if (msg.codeX == kEvSelect) {
            if (b_.thisNetHasControl && msg.codeY >= 0 && msg.codeY <= 1) {
                UnshowPanels();
                view_.DrawFrame(true, false, false, 0, true, false);
                if (b_.combatCommand == combat::kCommandSpellBook) {
                    // doCommand's COMBAT_COMMAND_SPELL_BOOK: not in the placement; the book; a spell already cast
                    // this round is refused with its message; else the panels hidden, the pointer, initiateSpell and
                    // resetMouse.
                    if (!b_.tacticsPhase) {
                        const std::optional<int32_t> spell = ViewSpellBook();
                        if (!spell) return kConsume;
                        const int32_t side = b_.currentActiveSide;
                        if (*spell >= 0 && side >= 0 && side <= 1 && b_.spellsCast[size_t(side)] && !b_.debugFlags[0]) {
                            if (world_.dialog) world_.dialog(view_.General(kTextSpellAlreadyCast), kDialogMessage);
                        } else if (*spell >= 0) {
                            UnshowPanels();
                            if (world_.setPointer) world_.setPointer(kPointerDefault, kSetCombat);
                            if (!InitiateSpell(*spell, false)) return kConsume;
                            combat::ResetMouse(b_);
                        }
                    }
                } else if (b_.combatCommand == combat::kCommandViewTowers) {
                    // doCommand's COMBAT_COMMAND_VIEW_TOWERS: the pointer, viewCastleBallista(0), resetMouse.
                    if (world_.setPointer) world_.setPointer(kPointerDefault, kSetCombat);
                    ViewCastleBallista(false);
                    combat::ResetMouse(b_);
                } else if (b_.combatCommand == combat::kCommandViewArmy) {
                    // doCommand's COMBAT_COMMAND_VIEW_ARMY: the pointer; on a cell of the field the stack's window
                    // (viewArmy(cell's army, 0)) and resetMouse.
                    if (world_.setPointer) world_.setPointer(kPointerDefault, kSetCombat);
                    const int32_t hex = b_.lastCellIndex;
                    if (hex >= 0 && hex < combat::kHexCount) {
                        if (world_.viewArmy && b_.field.cellSide[size_t(hex)] >= 0)
                            world_.viewArmy(combat::CellStack(b_, hex), false);
                        combat::ResetMouse(b_);
                    }
                } else if (!combat::DoCommand(b_, b_.combatCommand)) {
                    Fail("doCommand");
                }
            }
        } else if (msg.codeX == kEvDeselect && b_.thisNetHasControl) {
            Deselect(msg.codeY);
        }
        break;
    case kMsgMouseMove:
        MouseMove(msg);
        break;
    case kMsgKeyDown:
        KeyDown(msg.codeX);
        break;
    default:
        break;
    }
    (void)loop;
    return kConsume;
}

void CombatManager::Deselect(int32_t id) {
    const combat::LoopInputs& loop = *world_.loop;
    const combat::CombatContext& c = *world_.context;
    const int32_t side = b_.currentActiveSide;
    if (side < 0 || side > 1) return Fail("the acting side");
    switch (id) {
    case combat::kButtonAutoCombat: {
        b_.autoCombat = !b_.autoCombat;
        if (world_.trace) world_.trace(std::string("auto combat ") + (b_.autoCombat ? "on" : "off"));
        if (b_.autoCombat &&
            !combat::GetControl(b_, *loop.search, *loop.retreat, *loop.path, c, *world_.rng))
            return Fail("getControl");
        const std::optional<bool> computer = Computer();
        if (b_.autoCombat && computer && *computer && window_.bar) window_.bar->DisableAllButtons();
        break;
    }
    case combat::kButtonDefend:
        b_.nextAction = Raw(BattleAction::Defend);
        break;
    case combat::kButtonOptions:
        // combatManager::combatSystemOptions GOG 0x4686b0: the window (TCombatOptionsWindow, the host's), then the
        // battlefield saved again, the grid's shading and a frame with the options' new values.
        if (world_.optionsWindow) world_.optionsWindow(side);
        screen_.backgroundDrawn = 0;
        view_.UpdateGrid(false, true);
        view_.DrawFrame(true, false, false, 0, true, false);
        break;
    case combat::kButtonCastSpell: {
        if (!b_.field.heroes[size_t(side)]) {
            if (world_.dialog) world_.dialog(view_.General(kTextNoHeroForSpell), kDialogMessage);
            break;
        }
        // initiateSpell(viewSpells(), 0); resetMouse().
        const std::optional<int32_t> spell = ViewSpellBook();
        if (!spell) return;
        if (*spell >= 0 && !InitiateSpell(*spell, false)) return;
        combat::ResetMouse(b_);
        break;
    }
    case combat::kButtonRetreat:
        if (world_.dialog && world_.dialog(view_.General(kTextRetreatPrompt), kDialogQuestion) ==
                                combat::kDialogAccept)
            b_.nextAction = Raw(BattleAction::Retreat);
        combat::ResetMouse(b_);
        break;
    case combat::kButtonSurrender: {
        const std::optional<int32_t> cost = combat::SurrenderCost(b_, c);
        if (!cost) return Fail("getSurrenderCost");
        if (world_.loop) world_.loop->surrenderCost = *cost;
        const game::HeroState* other = b_.field.heroes[size_t(1 - side)];
        const std::string text =
            FormatText(view_.General(kTextSurrenderOffer).c_str(), other ? game::HeroNameText(*other).c_str() : "", *cost);
        if (world_.dialog && world_.dialog(text, kDialogQuestion) == combat::kDialogAccept) {
            const int32_t player = b_.playerIds[size_t(side)];
            const int32_t gold =
                world_.gold && player >= 0 && player < kPlayerColors ? (*world_.gold)[size_t(player)] : 0;
            if (gold < *cost) {
                world_.dialog(view_.General(kTextNotEnoughGold), kDialogMessage);
            } else {
                b_.nextAction = Raw(BattleAction::Surrender);
                b_.nextActionExtra = *cost;
            }
        }
        combat::ResetMouse(b_);
        break;
    }
    case combat::kButtonWait:
    case combat::kButtonPlacementWait:
        b_.nextAction = Raw(BattleAction::Wait);
        break;
    case combat::kButtonEndPlacement:
        b_.activeStack = StackRef{};
        // A network battle: CEndPlacementPhaseMsg to the other side's machine before the placement ends here.
        if (loop.net && b_.options.network && loop.net->transmit)
            loop.net->transmit(combat::EndPlacementPhaseMsg(), b_.currentActiveSide);
        // finishCreaturePlacement (the window's end and resetRound only while the placement runs), then nextArmy(1)
        // in any case (as main's RS_COMBAT_END_PLACEMENT).
        if (combat::FinishCreaturePlacement(b_)) {
            window_.EndPlacementPhase();
            combat::LoopTrace trace;
            if (!combat::ResetBattleRound(b_, c, *world_.rng, &trace)) return Fail("resetRound");
        }
        if (!combat::NextArmy(b_, true, loop.heroes, *loop.search, *loop.retreat, *loop.path, c, *world_.rng))
            return Fail("nextArmy");
        screen_.backgroundDrawn = 0;
        view_.DrawFrame(true, false, false, 0, true, false);
        break;
    default:
        break;
    }
}

// combatManager::viewSpells GOG 0x59e900: the checks, the book (TSpellbookWindow in the combat context, the host's), the
// chosen spell's level checks; each refusal a message. -1: no spell; nullopt: refused.
std::optional<int32_t> CombatManager::ViewSpellBook() {
    const combat::CombatContext& c = *world_.context;
    const int32_t side = b_.currentActiveSide;
    combat::DialogAnswers log;
    const std::optional<bool> opens = combat::SpellBookOpens(b_, &log, c);
    if (!opens) return Fail("viewSpells"), std::nullopt;
    int32_t chosen = -1;
    if (*opens) chosen = world_.spellBook ? world_.spellBook(side) : -1;
    const std::optional<int32_t> spell = *opens ? combat::ViewSpells(b_, chosen, &log, c) : std::optional<int32_t>(-1);
    for (int32_t text : log.shown)
        if (world_.dialog) world_.dialog(SpellBookMessage(text), kDialogMessage);
    if (!spell) return Fail("viewSpells"), std::nullopt;
    return spell;
}

// combatManager::initiateSpell GOG 0x59ec50 (spell, creatureSpell) on the screen: combat::InitiateSpell (the order, its
// checks and messages, the Magic Mirror) with each target loop run as the original's doDialog with its handler
// (RunTargetDialog); the messages shown; the combat arrow at the end of the arms that leave the switch with break
// (0x59f65c: setPointer(6, COMBAT_SET)) - not after the early returns (a spell already cast this round, no spell) nor
// after the messages of Teleport, Sacrifice, Remove Obstacle and Clone, which return. false: refused.
bool CombatManager::InitiateSpell(int32_t spell, bool creatureSpell) {
    constexpr int32_t kSacrifice = Raw(SpellId::Sacrifice), kTeleport = Raw(SpellId::Teleport),
                      kRemoveObstacle = Raw(SpellId::RemoveObstacle), kClone = Raw(SpellId::Clone);
    const combat::CombatContext& c = *world_.context;
    combat::SpellClicks clicks;
    clicks.dialog = [this, spell, creatureSpell](combat::TargetDialog kind) {
        return RunTargetDialog(spell, creatureSpell, kind);
    };
    combat::DialogAnswers shown;
    const std::optional<bool> done = combat::InitiateSpell(b_, spell, creatureSpell, clicks, &shown, c, *world_.rng);
    if (failed) return false;
    if (!done) return Fail("initiateSpell"), false;
    for (int32_t text : shown.shown)
        if (world_.dialog) world_.dialog(view_.General(text), kDialogMessage);
    const bool returned = !*done || (!shown.shown.empty() && (spell == kSacrifice || spell == kTeleport ||
                                                             spell == kRemoveObstacle || spell == kClone));
    if (!returned && world_.setPointer) world_.setPointer(kPointerDefault, kSetCombat);
    return true;
}

CombatManager::CastWait* CombatManager::castWait_ = nullptr;
CombatManager::TargetStatics CombatManager::targetStatics_;

// The doDialog calls of initiateSpell's arms (kind), with what the arm does around them: updateSpellTargetFromMouse
// (mouseManager::mouseCoords, getGridIndex, updateSpellTarget) before handleCastSpell for the single-army and the area
// spells; setCombatGrid(showGrid, 1, 0, 1) before and setCombatGrid(showGrid, 1, 1, cancelled) after the area and the
// wall dialogs when the shade level and the mouse hex are on (the options as they were before the first call);
// g_teleportSourcePicked 1 for the destination (its hint). The cell the handler took, -1 cancelled; nullopt refused.
std::optional<int32_t> CombatManager::RunTargetDialog(int32_t spell, bool creatureSpell, combat::TargetDialog kind) {
    using combat::TargetDialog;
    DialogHandler handler = &CombatManager::HandleCastSpell;
    switch (kind) {
    case TargetDialog::kWall: handler = &CombatManager::HandleCastWallSpell; break;
    case TargetDialog::kTeleport: handler = &CombatManager::HandleCastTeleport; break;
    case TargetDialog::kTeleportDestination: handler = &CombatManager::HandleGetTeleportDestination; break;
    case TargetDialog::kSacrificeBeneficiary: handler = &CombatManager::HandleSacrificeBeneficiary; break;
    case TargetDialog::kSacrifice: handler = &CombatManager::HandleCastSacrifice; break;
    default: break;
    }
    const bool gridAround = (kind == TargetDialog::kArea || kind == TargetDialog::kWall) && screen_.prefs.shadeLevel &&
                            screen_.prefs.showMouseHex;
    const int32_t showGrid = screen_.prefs.showGrid;
    if (gridAround) {
        SetCombatGrid(showGrid, 1, 0, true);
        if (failed) return std::nullopt;
    }
    if (kind == TargetDialog::kSingleArmy || kind == TargetDialog::kArea) {  // updateSpellTargetFromMouse
        int x = 0, y = 0;
        ui_.host->MouseCoords(x, y);
        UpdateSpellTarget(spell, creatureSpell, combat::GridIndex(x, y));
        if (failed) return std::nullopt;
    }
    CastWait wait{this, spell, creatureSpell};
    CastWait* const outer = castWait_;
    castWait_ = &wait;
    ui_.wm->DoDialog(nullptr, handler, 0);
    castWait_ = outer;
    if (failed) return std::nullopt;
    if (wait.hex == -2) return Fail("the target dialog ended without a target"), std::nullopt;
    if (gridAround) {
        SetCombatGrid(showGrid, 1, 1, wait.hex == -1);
        if (failed) return std::nullopt;
    }
    return wait.hex;
}

namespace {
// The target handlers' ends: the message becomes the widget message that ends doDialog.
int EndTargetDialog(Message& m) {
    m.id = kMsgWidget;
    m.codeX = kEvEndDialog;
    return kForward;
}
}  // namespace

// handleCastSpell GOG 0x5a3070: doAnimations; a mouse move (unless another one is queued) onto a hex other than the
// held one holds updateSpellTarget's answer (the hex, or -1); a left button press on a held hex takes it, Escape or a
// right button press cancels - both clear the area highlights (clearAreaHighlights, inlined) and the held hex.
int CombatManager::HandleCastSpell(Message& m) {
    CastWait& w = *castWait_;
    CombatManager& self = *w.self;
    int32_t& held = targetStatics_.castSpellIndex;
    DoAnimations(self.screen_, self.b_, *self.world_.rng);
    if (self.failed) return w.hex = -1, EndTargetDialog(m);
    switch (m.id) {
    case kMsgMouseMove: {
        if (self.ui_.input->PeekEvent().id == kMsgMouseMove) break;
        const int32_t hex = combat::GridIndex(m.codeX, m.codeY);
        if (hex != held) held = self.UpdateSpellTarget(w.spell, w.creatureSpell, hex);
        if (self.failed) return w.hex = -1, EndTargetDialog(m);
        break;
    }
    case kMsgLeftDown:
        if (held == -1) break;
        w.hex = held;
        if (!combat::ClearAreaHighlights(self.b_)) self.Fail("clearAreaHighlights");
        held = -1;
        return EndTargetDialog(m);
    case kMsgKeyDown:
        if (m.codeX != kKeyEscape) break;
        [[fallthrough]];
    case kMsgRightDown:
        w.hex = -1;
        held = -1;
        if (!combat::ClearAreaHighlights(self.b_)) self.Fail("clearAreaHighlights");
        return EndTargetDialog(m);
    default:
        break;
    }
    return kConsume;
}

// handleCastWallSpell GOG 0x5a3250 (the casting hero read first, then doAnimations): a mouse move (unless another one
// is queued) onto a hex other than the last valid one: a valid hex becomes the target (the spell's pointer and hint;
// with the mouse hex shown and not Force Field, the wall's cells - two rows below advanced, three from it - in the
// mouse grid), an invalid one clears it (the combat pointer, the failure reason, the mouse grid on that hex alone); a
// left button press casts on the last valid hex (none: nothing); Escape or a right button press cancels. Its held hex
// (g_castWallIndexToCastOn GOG 0x688328) is never reset. The pointer goes through the world's setPointer
// (mouseManager::setPointer GOG 0x50cca0).
int CombatManager::HandleCastWallSpell(Message& m) {
    constexpr int32_t kForceField = Raw(SpellId::ForceField), kTextSelectTarget = 24;
    CastWait& w = *castWait_;
    CombatManager& self = *w.self;
    int32_t& held = targetStatics_.castWallIndex;
    DoAnimations(self.screen_, self.b_, *self.world_.rng);
    if (self.failed) return w.hex = -1, EndTargetDialog(m);
    const combat::CombatContext& c = *self.world_.context;
    const int32_t side = self.b_.currentActiveSide;
    switch (m.id) {
    case kMsgMouseMove: {
        if (self.ui_.input->PeekEvent().id == kMsgMouseMove) break;
        const int32_t hex = combat::GridIndex(m.codeX, m.codeY);
        if (hex == held) break;
        const game::HeroState* hero = side == 0 || side == 1 ? self.b_.field.heroes[size_t(side)] : nullptr;
        if (!hero) return self.Fail("handleCastWallSpell: no casting hero"), w.hex = -1, EndTargetDialog(m);
        const std::optional<int32_t> mastery =
            adv::SpellExpertise(*hero, w.spell, self.b_.field.specialTerrain, *c.tables);
        if (!mastery) return self.Fail("handleCastWallSpell: getSpellLevel"), w.hex = -1, EndTargetDialog(m);
        const std::optional<bool> valid = combat::ValidSpellTarget(self.b_, w.spell, *mastery, hex, side, true, 0, c);
        if (!valid) return self.Fail("validSpellTarget"), w.hex = -1, EndTargetDialog(m);
        SpellHintTexts t;
        std::vector<std::string> keep;
        keep.reserve(16);
        self.HintTexts(t, keep);
        std::optional<std::string> text;
        std::vector<int32_t> hexes;
        // SoD_SP loaded: Force Field's cells are shown too (patches 0x5a365d, 0x5a37b9 jump over the spell test), in
        // single player as the attacker's (LoHook 0x5a36a5, handler 0x1000ada0: the side 0 for the second row).
        const bool sodsp = mod::SodSpLoaded();
        const bool marked = self.screen_.prefs.showMouseHex && (w.spell != kForceField || sodsp);
        if (marked && w.spell == kForceField) mod::NoteChange("SoD_SP loaded: Force Field's cells");
        const int32_t rowSide = sodsp && !mod::Multiplayer() && w.spell == kForceField ? 0 : side;
        if (*valid) {
            held = hex;
            if (self.world_.setPointer) self.world_.setPointer(w.spell + 1, kSetSpell);
            text = SpellTargetMessage(self.b_, w.spell, hex, true, false, t, c);
            if (marked)  // markWallAreaEffect
                for (int32_t row = 0; row < (*mastery < 2 ? 2 : 3); ++row)
                    hexes.push_back(combat::SpellWallHexOf(hex, row, rowSide));
        } else {
            held = -1;
            if (self.world_.setPointer) self.world_.setPointer(0, kSetCombat);
            text = DisplayFailureReason(self.b_, w.spell, self.view_.General(kTextSelectTarget).c_str(), hex, t, c);
        }
        if (!text) return self.Fail("the spell's target hint"), w.hex = -1, EndTargetDialog(m);
        self.window_.CombatMessage(text->c_str(), false, false);
        if (marked) UpdateMouseGrid(self.screen_, self.b_, hex, hexes, false);
        break;
    }
    case kMsgLeftDown:
        if (held == -1) break;
        w.hex = held;
        return EndTargetDialog(m);
    case kMsgKeyDown:
        if (m.codeX != kKeyEscape) break;
        [[fallthrough]];
    case kMsgRightDown:
        w.hex = -1;
        return EndTargetDialog(m);
    default:
        break;
    }
    return kConsume;
}

// handleCastTeleport GOG 0x5a3570: a mouse move onto a hex other than the last one checks it (the casting hero's
// level, validSpellTarget: the stack to move) - the spell's pointer, hint and highlighter, or the combat pointer, the
// failure reason and the highlighter off; a left button press takes the valid hex; Escape or a right button press
// cancels. Both ends reset its two hexes (GOG 0x68832c, 0x688330).
int CombatManager::HandleCastTeleport(Message& m) {
    constexpr int32_t kTeleport = Raw(SpellId::Teleport), kTextSelectTarget = 24;
    CastWait& w = *castWait_;
    CombatManager& self = *w.self;
    TargetStatics& st = targetStatics_;
    switch (m.id) {
    case kMsgMouseMove: {
        const int32_t hex = combat::GridIndex(m.codeX, m.codeY);
        if (hex == st.teleportPreviousHex) break;
        const std::optional<int32_t> mastery = self.CastingHeroLevel(kTeleport);
        if (!mastery) return w.hex = -1, EndTargetDialog(m);
        const std::optional<bool> valid = combat::ValidSpellTarget(self.b_, kTeleport, *mastery, hex,
                                                                   self.b_.currentActiveSide, true, 0, *self.world_.context);
        if (!valid) return self.Fail("validSpellTarget"), w.hex = -1, EndTargetDialog(m);
        if (*valid) {
            st.teleportArmyHex = hex;
            self.TargetAccepted(kTeleport, hex, kTeleport + 1, kSetSpell, true, false, true);
        } else {
            st.teleportArmyHex = -1;
            self.TargetRefused(kTeleport, hex, kTextSelectTarget);
        }
        if (self.failed) return w.hex = -1, EndTargetDialog(m);
        st.teleportPreviousHex = hex;
        break;
    }
    case kMsgLeftDown:
        if (st.teleportArmyHex == -1) break;
        w.hex = st.teleportArmyHex;
        st.teleportPreviousHex = st.teleportArmyHex = -1;
        return EndTargetDialog(m);
    case kMsgKeyDown:
        if (m.codeX != kKeyEscape) break;
        [[fallthrough]];
    case kMsgRightDown:
        w.hex = -1;
        st.teleportPreviousHex = st.teleportArmyHex = -1;
        return EndTargetDialog(m);
    default:
        break;
    }
    return kConsume;
}

// handleGetTeleportDestination GOG 0x5a37d0: a mouse move onto a hex other than the last one, with the source
// (m_nextActionGridIndex) on the field: isValidTeleport of the source's stack - the 0x13 pointer and the destination's
// hint, or the combat pointer and "invalid destination"; a left button press takes the valid hex; Escape or a right
// button press cancels. Both ends reset its two hexes (GOG 0x688334, 0x688338).
int CombatManager::HandleGetTeleportDestination(Message& m) {
    constexpr int32_t kTeleport = Raw(SpellId::Teleport), kTextInvalidTeleport = 25;
    CastWait& w = *castWait_;
    CombatManager& self = *w.self;
    TargetStatics& st = targetStatics_;
    switch (m.id) {
    case kMsgMouseMove: {
        const int32_t hex = combat::GridIndex(m.codeX, m.codeY);
        if (hex == st.teleportHoverHex) break;
        const int32_t source = self.b_.nextActionGridIndex;
        if (source < 0 || source >= combat::kHexCount) break;
        const StackRef from = combat::CellStack(self.b_, source);
        if (from.Bad() || from.Null()) return self.Fail("the teleport's source"), w.hex = -1, EndTargetDialog(m);
        const std::optional<bool> valid = combat::ValidTeleport(self.b_, from, hex, *self.world_.context);
        if (!valid) return self.Fail("isValidTeleport"), w.hex = -1, EndTargetDialog(m);
        if (*valid) {
            st.teleportDestinationHex = hex;
            if (self.world_.setPointer) self.world_.setPointer(0x13, kSetCombat);
            SpellHintTexts t;
            std::vector<std::string> keep;
            keep.reserve(16);
            self.HintTexts(t, keep);
            const std::optional<std::string> text =
                SpellTargetMessage(self.b_, kTeleport, hex, true, true, t, *self.world_.context);
            if (!text) return self.Fail("the spell's target hint"), w.hex = -1, EndTargetDialog(m);
            self.window_.CombatMessage(text->c_str(), false, false);
        } else {
            st.teleportDestinationHex = -1;
            if (self.world_.setPointer) self.world_.setPointer(0, kSetCombat);
            self.window_.CombatMessage(self.view_.General(kTextInvalidTeleport).c_str(), false, false);
        }
        st.teleportHoverHex = hex;
        break;
    }
    case kMsgLeftDown:
        if (st.teleportDestinationHex == -1) break;
        w.hex = st.teleportDestinationHex;
        st.teleportHoverHex = st.teleportDestinationHex = -1;
        return EndTargetDialog(m);
    case kMsgKeyDown:
        if (m.codeX != kKeyEscape) break;
        [[fallthrough]];
    case kMsgRightDown:
        w.hex = -1;
        st.teleportHoverHex = st.teleportDestinationHex = -1;
        return EndTargetDialog(m);
    default:
        break;
    }
    return kConsume;
}

// handleSacrificeBeneficiary GOG 0x5a2d00: a mouse move onto a hex other than the last one (held first) checks it
// (the casting hero's level, validSpellTarget: the stack to raise) - the spell's pointer, hint and highlighter, or the
// combat pointer, the failure reason and the highlighter off; a left button press takes the valid hex; Escape or a
// right button press cancels. Both ends reset its hex and flag (GOG 0x68831c, 0x6a3cd4).
int CombatManager::HandleSacrificeBeneficiary(Message& m) {
    constexpr int32_t kSacrifice = Raw(SpellId::Sacrifice), kTextChooseRaised = 543;
    CastWait& w = *castWait_;
    CombatManager& self = *w.self;
    TargetStatics& st = targetStatics_;
    switch (m.id) {
    case kMsgMouseMove: {
        const int32_t hex = combat::GridIndex(m.codeX, m.codeY);
        if (hex == st.sacrificeBeneficiaryLastIndex) break;
        const std::optional<int32_t> mastery = self.CastingHeroLevel(kSacrifice);
        if (!mastery) return w.hex = -1, EndTargetDialog(m);
        st.sacrificeBeneficiaryLastIndex = hex;
        const std::optional<bool> valid = combat::ValidSpellTarget(self.b_, kSacrifice, *mastery, hex,
                                                                   self.b_.currentActiveSide, true, 0, *self.world_.context);
        if (!valid) return self.Fail("validSpellTarget"), w.hex = -1, EndTargetDialog(m);
        if (*valid) {
            st.sacrificeBeneficiaryValid = 1;
            self.TargetAccepted(kSacrifice, hex, kSacrifice + 1, kSetSpell, true, false, true);
        } else {
            st.sacrificeBeneficiaryValid = 0;
            self.TargetRefused(kSacrifice, hex, kTextChooseRaised);
        }
        if (self.failed) return w.hex = -1, EndTargetDialog(m);
        break;
    }
    case kMsgLeftDown:
        if (!st.sacrificeBeneficiaryValid) break;
        w.hex = st.sacrificeBeneficiaryLastIndex;
        st.sacrificeBeneficiaryLastIndex = -1;
        st.sacrificeBeneficiaryValid = 0;
        return EndTargetDialog(m);
    case kMsgKeyDown:
        if (m.codeX != kKeyEscape) break;
        [[fallthrough]];
    case kMsgRightDown:
        w.hex = -1;
        st.sacrificeBeneficiaryLastIndex = -1;
        st.sacrificeBeneficiaryValid = 0;
        return EndTargetDialog(m);
    default:
        break;
    }
    return kConsume;
}

// handleCastSacrifice GOG 0x5a2e90: as the beneficiary's handler for the victim (validSpellTarget's second target, and
// a stack other than the beneficiary cell's: m_cells[hex].getArmy() against m_cells[m_nextActionGridIndex]'s) - the
// 0x12 pointer; its hex and flag GOG 0x688320, 0x6a3cd8.
int CombatManager::HandleCastSacrifice(Message& m) {
    constexpr int32_t kSacrifice = Raw(SpellId::Sacrifice), kTextChooseSacrificed = 544;
    CastWait& w = *castWait_;
    CombatManager& self = *w.self;
    TargetStatics& st = targetStatics_;
    switch (m.id) {
    case kMsgMouseMove: {
        const int32_t hex = combat::GridIndex(m.codeX, m.codeY);
        if (hex == st.sacrificeLastIndex) break;
        const std::optional<int32_t> mastery = self.CastingHeroLevel(kSacrifice);
        if (!mastery) return w.hex = -1, EndTargetDialog(m);
        st.sacrificeLastIndex = hex;
        std::optional<bool> valid = combat::ValidSpellTarget(self.b_, kSacrifice, *mastery, hex,
                                                             self.b_.currentActiveSide, false, 0, *self.world_.context);
        if (!valid) return self.Fail("validSpellTarget"), w.hex = -1, EndTargetDialog(m);
        if (*valid) {
            const int32_t raised = self.b_.nextActionGridIndex;
            const StackRef victim = combat::CellStack(self.b_, hex);
            const StackRef beneficiary =
                raised >= 0 && raised < combat::kHexCount ? combat::CellStack(self.b_, raised) : StackRef{};
            if (victim.Bad() || beneficiary.Bad()) return self.Fail("the sacrifice's stacks"), w.hex = -1, EndTargetDialog(m);
            valid = victim != beneficiary;
        }
        if (*valid) {
            st.sacrificeValid = 1;
            self.TargetAccepted(kSacrifice, hex, 0x12, kSetCombat, false, false, true);
        } else {
            st.sacrificeValid = 0;
            self.TargetRefused(kSacrifice, hex, kTextChooseSacrificed);
        }
        if (self.failed) return w.hex = -1, EndTargetDialog(m);
        break;
    }
    case kMsgLeftDown:
        if (!st.sacrificeValid) break;
        w.hex = st.sacrificeLastIndex;
        st.sacrificeLastIndex = -1;
        st.sacrificeValid = 0;
        return EndTargetDialog(m);
    case kMsgKeyDown:
        if (m.codeX != kKeyEscape) break;
        [[fallthrough]];
    case kMsgRightDown:
        w.hex = -1;
        st.sacrificeLastIndex = -1;
        st.sacrificeValid = 0;
        return EndTargetDialog(m);
    default:
        break;
    }
    return kConsume;
}

// combatManager::setCombatGrid GOG 0x479fc0 (showEntireGrid, showMouseHex, gridLevel, drawItNow): nothing when the three
// options are already so; else the mouse grid cleared, the options stored, the background redrawn, the current stack's
// grid set up when shaded (updateGrid's setupGrid), the frame drawn when asked, the mouse reset.
// not ported: writePrefs GOG 0x50c1b0 — the options go to the registry the installed game reads (App::WritePrefs).
void CombatManager::SetCombatGrid(int showGrid, int showMouseHex, int shadeLevel, bool drawItNow) {
    CombatDisplayPrefs& p = screen_.prefs;
    if (p.showGrid == showGrid && p.showMouseHex == showMouseHex && p.shadeLevel == shadeLevel) return;
    UpdateMouseGrid(screen_, b_, -1, false);
    p.showGrid = showGrid;
    p.showMouseHex = showMouseHex;
    p.shadeLevel = shadeLevel;
    screen_.backgroundDrawn = 0;
    if (shadeLevel) {  // setupGridForArmy(getCurrentArmy())
        const combat::StackRef cur{int8_t(b_.currentMonSide), int8_t(b_.currentMonIndex)};
        if (!world_.loop || !world_.loop->search || !world_.loop->path ||
            !SetupGridForArmy(screen_, b_, cur, *world_.loop->search, *world_.loop->path, *world_.context))
            return Fail("setupGridForArmy");
    }
    if (drawItNow) view_.DrawFrame(true, false, false, 0, true, false);
    // resetMouse (inlined in the exe) through combat::ResetMouse and the view's mouseReset (the host's):
    // left out: combatManager::isQuickCombat GOG 0x46a4a0 and game::isHuman GOG 0x4ce940 (ResetMouse reads the hidden
    // flag and the sides' human flags), TCombatWindow::clearCombatMessages GOG 0x472bf0, inputManager::forceMouseMove
    // GOG 0x4ecc00 and mouseManager::setPointer GOG 0x50cca0 (ui only: the view's mouseReset).
    combat::ResetMouse(b_);
}

// combatManager::rightClick GOG 0x4769c0 (newIndex): the castle's keep (s_wallTargets[7]'s hex) shows the towers'
// quick info; a stack its quick view (viewArmy(army, 1) with the pointer and resetMouse); in a castle the two towers'
// hexes (s_wallTargets[0], [6]) the towers' quick info.
// The heroes (0xfd the defender, 0xfc the attacker): the hero panel updated (TCombatHeroSubWindow::update GOG 0x46cc10)
// and shown while the button is held (doQuickView GOG 0x602a40), left shown when the info level is on.
void CombatManager::RightClick(int32_t newIndex) {
    constexpr int32_t kAttackerHero = 0xfc, kDefenderHero = 0xfd;
    if (newIndex == kDefenderHero || newIndex == kAttackerHero) {
        const int32_t side = newIndex == kDefenderHero ? 1 : 0;
        if (!b_.field.heroes[size_t(side)]) return;
        if (!world_.loop || !world_.loop->luckWorld || !world_.db || !window_.heroPanels[side]) return Fail("the hero panel");
        const std::optional<HeroPanelValues> v =
            HeroPanelValuesOf(b_, side, *world_.context, *world_.loop->luckWorld, *world_.db);
        if (!v) return Fail("the hero panel");
        window_.heroPanels[side]->Update(*v);
        window_.heroPanels[side]->Show();
        ui_.wm->DoQuickView(nullptr);
        if (screen_.prefs.armyInfoLevel) return;
        window_.heroPanels[side]->UnShow();
        return;
    }
    if (newIndex == combat::kWallTargets[kWallTargetKeep].targetHex) {
        ViewCastleBallista(true);
        return;
    }
    if (newIndex >= 0 && newIndex < combat::kHexCount && b_.field.cellSide[size_t(newIndex)] >= 0) {
        if (world_.setPointer) world_.setPointer(kPointerDefault, kSetCombat);
        if (world_.viewArmy) world_.viewArmy(combat::CellStack(b_, newIndex), true);
        combat::ResetMouse(b_);
        return;
    }
    if (b_.field.siege == combat::kSiegeCastle &&
        (newIndex == combat::kWallTargets[kWallTargetUpperTower].targetHex ||
         newIndex == combat::kWallTargets[kWallTargetLowerTower].targetHex))
        ViewCastleBallista(true);
}

// combatManager::viewCastleBallista GOG 0x47a380 (isQuickInfo): the towers' text (combat::ViewCastleBallistaText) in
// normalDialog(text, isQuickInfo ? 4 : 1).
void CombatManager::ViewCastleBallista(bool quickInfo) {
    std::string text;
    const combat::GeneralText general = [this](int32_t line) {
        return world_.db ? screens::TextLine(world_.db->texts, game::TextFileId::General, line) : std::string();
    };
    const std::optional<bool> shown =
        combat::ViewCastleBallistaText(b_, world_.db ? world_.db->walls : std::vector<game::WallSection>(), general, text);
    if (!shown) return Fail("viewCastleBallista");
    if (*shown && world_.dialog) world_.dialog(text, quickInfo ? kDialogQuickInfo : kDialogMessage);
}

void CombatManager::KeyDown(int32_t code) {
    switch (code) {
    case kKeyF5:
        screen_.prefs.armyInfoLevel = (screen_.prefs.armyInfoLevel + 1) % 3;
        view_.DrawFrame(true, false, false, 0, true, false);
        break;
    case kKeyF6:
    case kKeyF7:
    case kKeyF8: {
        CombatDisplayPrefs p = screen_.prefs;
        if (code == kKeyF6) p.showGrid = !p.showGrid;
        if (code == kKeyF7) p.showMouseHex = !p.showMouseHex;
        if (code == kKeyF8) p.shadeLevel = !p.shadeLevel;
        SetCombatGrid(p.showGrid, p.showMouseHex, p.shadeLevel, true);
        break;
    }
    case kKeyLogUp:
        window_.ScrollRollover(-1);
        break;
    case h3::ui::kKeyKp2:
        window_.ScrollRollover(1);
        break;
    case kKeyF: {
        if (b_.tacticsPhase) break;
        const std::optional<bool> computer = Computer();
        if ((b_.autoCombat || b_.options.goSolo) && computer && *computer) break;
        const BattleStack& cur = b_.At(StackRef{int8_t(b_.currentMonSide), int8_t(b_.currentMonIndex)});
        if (cur.type != kFaerieDragon || cur.info.spellCharges == 0) break;  // m_monInfo.m_hasSpell: any non-zero count
        // initiateSpell(m_faerieDragonSpell, 1) with its target dialog; a hero's order (1) becomes the creature's (10).
        // (After the lottery of setNextArmy - chooseFaerieDragonSpell GOG 0x447510: eight damage spells - the order is
        // 10 or 0: 0x475cf2 is unreachable, see re/notes/uitest21-combat.md.)
        if (!InitiateSpell(cur.faerieDragonSpell, true)) return;
        if (b_.nextAction == Raw(BattleAction::CastSpell)) b_.nextAction = Raw(BattleAction::MonsterSpell);
        break;
    }
    case kKeyT:
        if (b_.tacticsPhase) break;
        UnshowPanels();
        if (world_.setPointer) world_.setPointer(kPointerDefault, kSetCombat);
        if (world_.viewArmy) world_.viewArmy(StackRef{int8_t(b_.currentMonSide), int8_t(b_.currentMonIndex)}, false);
        combat::ResetMouse(b_);
        break;
    default:
        break;
    }
}

void CombatManager::CheckChangeHighlighter(int32_t index) {
    if (b_.field.hidden || b_.battleOver) return;
    StackRef r;
    if (index >= 0 && index < combat::kHexCount && b_.field.cellSide[size_t(index)] >= 0) r = combat::CellStack(b_, index);
    if (!r.Null() && !r.Bad() && b_.At(r).position == b_.creatureAtMousePos) return;
    ResetLimitCreature(screen_, b_);
    if (b_.blueHighlight) {
        const int32_t h = b_.creatureAtMousePos;
        if (h >= 0 && h < combat::kHexCount && b_.field.cellSide[size_t(h)] >= 0)
            combat::MarkRedraw(b_, b_.field.cellSide[size_t(h)], b_.field.cellIndex[size_t(h)]);
        b_.blueHighlight = 0;
        b_.creatureAtMousePos = -1;
    }
    if (!r.Null() && !r.Bad()) {
        BattleStack& st = b_.At(r);
        b_.creatureAtMousePos = st.position;
        b_.blueHighlight = 1;
        const res::Def* icon = screen_.stackSprites[size_t(r.side)][size_t(r.index)];
        if (icon && SpriteFrames(*icon, combat::kSeqFidget) > 0 && st.animation != combat::kSeqFidget) {
            st.animation = combat::kSeqFidget;
            st.animationFrame = 0;
        } else if (st.animation != combat::kSeqWait) {
            st.animation = combat::kSeqWait;
            st.animationFrame = 0;
        }
        combat::MarkRedraw(b_, r.side, r.index);
    }
    view_.DrawFrame(true, true, false, 0, true, false);
}

void CombatManager::MouseMove(const Message& msg) {
    const combat::LoopInputs& loop = *world_.loop;
    const combat::CombatContext& c = *world_.context;
    const std::optional<bool> computer = Computer();
    if ((b_.autoCombat || b_.options.goSolo) && computer && *computer) return;
    if (ui_.input->PeekEvent().id == kMsgMouseMove) return;
    const int32_t x = msg.mouseX, y = msg.mouseY;
    const int32_t gridIndex = combat::GridIndex(x, y);
    UpdateMouseGrid(screen_, b_, gridIndex, false);
    if (!InCombatArea(x, y)) {
        // turnOffHighlighter(1): a highlighter left on a cell without a stack marks the redraw at a negative index
        // in the original (a write into the manager's fields before m_creatureEffect): refused.
        if (!combat::TurnOffHighlighter(b_)) return Fail("turnOffHighlighter");
        UnshowPanels();
        Message hover = msg;
        ui_.wm->ConvertToHover(hover);  // heroWindowManager::convertToHover GOG 0x602360: the bar's rollover
        if (world_.setPointer) world_.setPointer(kPointerDefault, kSetCombat);
        b_.lastCellIndex = -1;
        b_.lastCommand = kNoLastCommand;
        return;
    }
    bool pointerChanged = false;
    if (gridIndex == b_.lastCellIndex && gridIndex != -1) {
        if (b_.combatCommand == combat::kCommandAttack) {
            const std::optional<bool> changed = combat::CheckSetMouseDirection(b_, x, y, gridIndex);
            if (!changed) return Fail("checkSetMouseDirection");
            pointerChanged = *changed;
            // checkSetMouseDirection's pointer: the attack cursor of the new direction (only when it changed).
            if (pointerChanged && world_.setPointer) world_.setPointer(b_.lastAttackCursor, kSetCombat);
        }
    } else {
        if (gridIndex != b_.lastCellIndex) {
            UnshowPanels();
            ShowInfoPanels(gridIndex);
            CheckChangeHighlighter(gridIndex);
        }
        b_.lastCellIndex = gridIndex;
        b_.lastCommand = kNoLastCommand;
        const std::optional<int32_t> command = combat::GetCommand(b_, *loop.search, gridIndex, *loop.path, c);
        if (!command) return Fail("getCommand");
        b_.combatCommand = *command;
        b_.lastAttackCursor = 6;
        if (b_.combatCommand == combat::kCommandAttack) {
            if (!combat::SetCombatDirections(b_, *loop.search, gridIndex, *loop.path, c)) return Fail("setCombatDirections");
            const std::optional<bool> changed = combat::CheckSetMouseDirection(b_, x, y, gridIndex);
            if (!changed) return Fail("checkSetMouseDirection");
            pointerChanged = *changed;
            // checkSetMouseDirection's pointer: the attack cursor of the new direction (only when it changed).
            if (pointerChanged && world_.setPointer) world_.setPointer(b_.lastAttackCursor, kSetCombat);
        } else if (b_.combatCommand == combat::kCommandCreatureSpell) {
            if (world_.setPointer) world_.setPointer(0, kSetSpell);
        } else if (world_.setPointer) {
            const int32_t cmd = b_.combatCommand;
            world_.setPointer(cmd == combat::kCommandViewOtherHero || cmd == combat::kCommandViewTowers ? 5 : cmd,
                              kSetCombat);
        }
    }
    if (b_.combatCommand != b_.lastCommand || (b_.combatCommand == combat::kCommandAttack && pointerChanged)) {
        b_.lastCommand = b_.combatCommand;
        CommandMessage(b_.combatCommand);
    }
}

// processCombatMsg's information panels under the pointer (with the creature info level of the options): a hero's
// (TCombatHeroSubWindow::update GOG 0x46cc10 / show 0x46cdf0), or the stack's full (verbose) or spells-only (compact)
// panel on its side (TCombatCreatureSubWindow::update 0x46dc30 / show 0x46df00).
void CombatManager::ShowInfoPanels(int32_t gridIndex) {
    constexpr int32_t kAttackerHero = 0xfc, kDefenderHero = 0xfd;
    const int32_t level = screen_.prefs.armyInfoLevel;
    const combat::CombatContext& c = *world_.context;
    if (gridIndex == kAttackerHero || gridIndex == kDefenderHero) {
        const int32_t side = gridIndex == kDefenderHero ? 1 : 0;
        if (!b_.field.heroes[size_t(side)] || !level || !world_.loop || !world_.loop->luckWorld || !world_.db) return;
        const std::optional<HeroPanelValues> v = HeroPanelValuesOf(b_, side, c, *world_.loop->luckWorld, *world_.db);
        if (!v || !window_.heroPanels[side]) return Fail("the hero panel");
        window_.heroPanels[side]->Update(*v);
        window_.heroPanels[side]->Show();
        return;
    }
    if (gridIndex < 0 || gridIndex >= combat::kHexCount || level == 0) return;
    const combat::StackRef r = combat::CellStack(b_, gridIndex);
    if (r.Null() || r.Bad()) return;
    const int32_t side = b_.At(r).side;
    if (side < 0 || side > 1) return;
    const game::HeroState* owner = b_.field.heroes[size_t(side)];  // army::getOwner
    const int32_t panel = (level == 1 ? 0 : level == 2 ? 2 : -1);
    if (panel < 0) return;
    const std::optional<CreaturePanelValues> v =
        CreaturePanelValuesOf(b_, r, owner ? owner->owner : -1, window_.world.localPlayer, c);
    if (!v || !window_.creaturePanels[panel + side]) return Fail("the creature panel");
    window_.creaturePanels[panel + side]->Update(*v);
    window_.creaturePanels[panel + side]->Show();
}

std::string CombatManager::SpellBookMessage(int32_t text) const {
    constexpr int32_t kTextAntiMagicArtifact = 684, kTextArtifactBlocksLevel = 537;
    constexpr int32_t kOrbOfInhibition = Raw(ArtifactId::OrbOfInhibition),
                      kRecantersCloak = Raw(ArtifactId::RecantersCloak);
    const std::string format = view_.General(text);
    auto artifact = [this](int32_t id) {
        return world_.db && size_t(id) < world_.db->artifacts.size() ? world_.db->artifacts[size_t(id)].name : "";
    };
    auto heroName = [](const game::HeroState* h) {
        return h ? game::HeroNameText(*h) : std::string();
    };
    if (text == kTextAntiMagicArtifact) {
        const int32_t k = combat::SpellBlockerHero(b_, false, *world_.context);
        if (k < 0) return format;
        return FormatText(format.c_str(), heroName(b_.field.heroes[size_t(k)]).c_str(), artifact(kOrbOfInhibition).c_str());
    }
    if (text == kTextArtifactBlocksLevel) {
        const int32_t side = b_.currentActiveSide;
        const game::HeroState* h = side == 0 || side == 1 ? b_.field.heroes[size_t(side)] : nullptr;
        return FormatText(format.c_str(), artifact(kRecantersCloak).c_str(), heroName(h).c_str());
    }
    return format;
}

void CombatManager::CommandMessage(int32_t command) {
    if (!screen_.combatShowIt || b_.field.hidden) return;
    const int32_t side = b_.currentMonSide, slot = b_.currentMonIndex;
    if (side < 0 || side > 1 || slot < 0 || slot >= combat::kStacksPerSide) return;
    const StackRef cur{int8_t(side), int8_t(slot)};
    const BattleStack& st = b_.At(cur);
    StackRef target;
    if (st.targetSide >= 0 && st.targetIndex >= 0 && st.targetSide <= 1 && st.targetIndex < combat::kStacksPerSide)
        target = StackRef{int8_t(st.targetSide), int8_t(st.targetIndex)};
    bool priority = false;
    std::string text;
    auto general = [this](int32_t line) { return view_.General(line); };
    switch (command) {
    case combat::kCommandNone:
        if ((st.info.flags & kShooter) && st.info.shots == 0 && !target.Null()) text = general(kTextNoShotsLeft);
        break;
    case combat::kCommandWalk:
        text = FormatText(general(kTextMoveCursor).c_str(), view_.StackName(cur, -1).c_str());
        break;
    case combat::kCommandFly:
        text = FormatText(general(kTextFlyCursor).c_str(), view_.StackName(cur, -1).c_str());
        break;
    case combat::kCommandAttack:
        if (target.Null()) break;
        if (screen_.prefs.armyInfoLevel) {
            const std::string damage = EstimatedDamageText(cur, target, false, combat::HexDistance(st.position, b_.lastMoveToIndex));
            if (failed) return;
            text = FormatText(general(kTextAttackDamage).c_str(), view_.StackName(target, -1).c_str(), damage.c_str());
        } else {
            text = FormatText(general(kTextAttack).c_str(), view_.StackName(target, -1).c_str());
        }
        priority = true;
        break;
    case combat::kCommandShoot:
    case combat::kCommandShootPenalty: {
        if (target.Null()) break;
        const int32_t distance = combat::HexDistance(st.position, b_.At(target).position);
        // not ported: aiGetAttackDamage GOG 0x435980 with army::getTotalHitPoints - its result is not used (no side effects)
        if (!screen_.prefs.armyInfoLevel) {
            text = FormatText(general(kTextAttack).c_str(), view_.StackName(target, -1).c_str());
        } else {
            const std::string damage = EstimatedDamageText(cur, target, true, distance);
            if (failed) return;
            if (st.info.shots == 1)
                text = FormatText(general(kTextShootLastShot).c_str(), view_.StackName(target, -1).c_str(),
                                  damage.c_str());
            else
                text = FormatText(general(kTextShootCursor).c_str(), view_.StackName(target, -1).c_str(),
                                  st.info.shots, damage.c_str());
        }
        priority = true;
        break;
    }
    case combat::kCommandSpellBook:
        text = general(kTextViewHero);
        break;
    case combat::kCommandViewOtherHero:
        text = general(kTextViewEnemyHero);
        break;
    case combat::kCommandViewTowers:
        text = general(kTextViewTowers);
        break;
    case combat::kCommandViewArmy: {
        // A cell of the field: "view %s" with the cell's stack, "" without one; off the field (a network battle's
        // heroes and towers while the other machine has the control) g_text is left as it was (GOG 0x492da1 /
        // 0x492dad jump past the switch; uitest8: ours cleared it).
        const int32_t hex = b_.lastCellIndex;
        if (hex < 0 || hex >= combat::kHexCount)
            text = gText_;
        else if (b_.field.cellSide[size_t(hex)] >= 0)
            text = FormatText(general(kTextViewInfo).c_str(), view_.StackName(combat::CellStack(b_, hex), 1).c_str());
        break;
    }
    case combat::kCommandBombardWall: {
        // The acting stack's target index (army +0x14) equal to a wall target's hex: "attack %s" with the defending
        // town's wall section name (walls.txt); no match leaves g_text as it was (the last line formatted here).
        constexpr size_t kWallSections = 18;
        text = gText_;
        for (const combat::WallTarget& t : combat::kWallTargets) {
            if (st.targetIndex != t.targetHex) continue;
            if (!b_.field.hasTown) return Fail("combatMessage: the walls of no town");  // m_defendingTown->m_type
            const size_t at = size_t(b_.field.townType) * kWallSections + size_t(t.wall);
            if (!world_.db || at >= world_.db->walls.size()) return Fail("combatMessage: the walls' table");
            text = FormatText(general(kTextAttack).c_str(), world_.db->walls[at].name.c_str());
            break;
        }
        break;
    }
    case combat::kCommandCreatureSpell: {
        const std::optional<std::string> t = CreatureSpellCursorText(cur);
        if (failed) return;
        text = t ? *t : gText_;
        break;
    }
    case combat::kCommandFirstAid: {
        const int32_t hex = b_.lastCellIndex;
        if (hex >= 0 && hex < combat::kHexCount && b_.field.cellIndex[size_t(hex)] >= 0)
            text = FormatText(general(kTextFirstAid).c_str(),
                              view_.StackName(StackRef{int8_t(side), b_.field.cellIndex[size_t(hex)]}, -1).c_str());
        break;
    }
    default:
        break;
    }
    if (command == combat::kCommandNone || command == combat::kCommandWalk || command == combat::kCommandFly ||
        command == combat::kCommandViewArmy) {
        const std::optional<std::string> error = CreatureSpellError(cur);
        if (failed) return;
        if (error) {
            text = *error;
            priority = true;
        }
    }
    gText_ = text;
    if (world_.hintLine) world_.hintLine(text, priority);
    window_.CombatMessage(text.c_str(), false, priority);
}

// getCreatureSpellMessage (drawing.cpp's helper, inlined in combatMessage(command)): the cursor's line of the
// acting caster on the hex - the archangel's resurrection target (format 300), the pit lord's demons (301), the master
// genie's target (302), the faerie dragon's spell alone (27) or on the cell's stack (28), the elementals' protections and
// the ogre mage's Bloodlust on the cell's stack (28). Off the field: "". Another creature: nullopt (g_text unchanged).
// A missing target is read through NULL in the original: refused.
std::optional<std::string> CombatManager::CreatureSpellCursorText(StackRef cur) {
    constexpr int32_t kArchangel = Raw(CreatureId::Archangel), kMasterGenie = Raw(CreatureId::MasterGenie),
                      kPitLord = Raw(CreatureId::PitLord), kOgreMage = Raw(CreatureId::OgreMage),
                      kIceElemental = Raw(CreatureId::IceElemental), kMagmaElemental = Raw(CreatureId::MagmaElemental),
                      kStormElemental = Raw(CreatureId::StormElemental),
                      kEnergyElemental = Raw(CreatureId::EnergyElemental);
    constexpr int32_t kTextCastSpell = 27, kTextCastSpellOn = 28, kTextResurrectCursor = 300, kTextSummonDemons = 301,
                      kTextGenieCursor = 302;
    constexpr int32_t kResurrection = Raw(SpellId::Resurrection), kBloodlust = Raw(SpellId::Bloodlust),
                      kProtAir = Raw(SpellId::ProtectionFromAir), kProtFire = Raw(SpellId::ProtectionFromFire),
                      kProtWater = Raw(SpellId::ProtectionFromWater), kProtEarth = Raw(SpellId::ProtectionFromEarth);
    const int32_t hex = b_.lastCellIndex;
    if (hex < 0 || hex >= combat::kHexCount) return std::string();
    const BattleStack& st = b_.At(cur);
    const int32_t side = combat::ControllingSide(st);
    auto general = [this](int32_t line) { return view_.General(line); };
    auto cellStack = [this, hex]() -> StackRef {
        return b_.field.cellSide[size_t(hex)] >= 0 ? combat::CellStack(b_, hex) : StackRef{};
    };
    auto named = [&](int32_t line, StackRef t) -> std::optional<std::string> {
        if (t.Null() || t.Bad()) return Fail("getCreatureSpellMessage: no target"), std::nullopt;
        return FormatText(general(line).c_str(), view_.StackName(t, -1).c_str());
    };
    auto onTarget = [&](int32_t spell, StackRef t) -> std::optional<std::string> {
        if (t.Null() || t.Bad()) return Fail("getCreatureSpellMessage: no target"), std::nullopt;
        return FormatText(general(kTextCastSpellOn).c_str(), view_.SpellName(spell).c_str(), view_.StackName(t, -1).c_str());
    };
    switch (st.type) {
    case kArchangel: {
        const std::optional<StackRef> t = combat::ResurrectionTarget(b_, kResurrection, side, hex, 1, *world_.context);
        if (!t) return Fail("findResurrectionTarget"), std::nullopt;
        return named(kTextResurrectCursor, *t);
    }
    case kMasterGenie: return named(kTextGenieCursor, cellStack());
    case kPitLord: {
        const std::optional<StackRef> t = combat::DemonicResurrectionTarget(b_, side, hex);
        if (!t) return Fail("findDemonicResurrectionTarget"), std::nullopt;
        return named(kTextSummonDemons, *t);
    }
    case kFaerieDragon: {
        const StackRef t = cellStack();
        if (t.Null()) return FormatText(general(kTextCastSpell).c_str(), view_.SpellName(st.faerieDragonSpell).c_str());
        return onTarget(st.faerieDragonSpell, t);
    }
    case kStormElemental: return onTarget(kProtAir, cellStack());
    case kIceElemental: return onTarget(kProtWater, cellStack());
    case kEnergyElemental: return onTarget(kProtFire, cellStack());
    case kMagmaElemental: return onTarget(kProtEarth, cellStack());
    case kOgreMage: return onTarget(kBloodlust, cellStack());
    default: return std::nullopt;
    }
}

void CombatManager::HintTexts(SpellHintTexts& t, std::vector<std::string>& keep) {
    t.general = [this, &keep](int line) {
        keep.push_back(view_.General(line));
        return keep.back().c_str();
    };
    t.armyName = [this, &keep](int type, int count) {
        keep.push_back(view_.CreatureName(type, count));
        return keep.back().c_str();
    };
}

// The casting hero's getSpellLevel in the Teleport and Sacrifice handlers (m_heroes[m_currentSide], not tested for
// null: the book's casts always have one). nullopt: refused.
std::optional<int32_t> CombatManager::CastingHeroLevel(int32_t spell) {
    const int32_t side = b_.currentActiveSide;
    const game::HeroState* hero = side == 0 || side == 1 ? b_.field.heroes[size_t(side)] : nullptr;
    if (!hero) return Fail("the target handler: no casting hero"), std::nullopt;
    const std::optional<int32_t> level =
        adv::SpellExpertise(*hero, spell, b_.field.specialTerrain, *world_.context->tables);
    if (!level) return Fail("the target handler: getSpellLevel"), std::nullopt;
    return level;
}

// A valid hovered target: the pointer, spellTargetMessage(spell, hex, first) on the hint line, checkChangeHighlighter
// when asked.
void CombatManager::TargetAccepted(int32_t spell, int32_t hex, int32_t frame, int32_t set, bool first,
                                   bool sourcePicked, bool highlighter) {
    SpellHintTexts t;
    std::vector<std::string> keep;
    keep.reserve(16);
    HintTexts(t, keep);
    if (world_.setPointer) world_.setPointer(frame, set);
    const std::optional<std::string> text = SpellTargetMessage(b_, spell, hex, first, sourcePicked, t, *world_.context);
    if (!text) return Fail("the spell's target hint");
    window_.CombatMessage(text->c_str(), false, false);  // TCombatWindow::combatMessage(text, 0, 0)
    if (highlighter) CheckChangeHighlighter(hex);
}

// An invalid hovered target: the combat pointer, displayFailureReason(spell, GENERAL_TEXT[line], hex) on the hint
// line, turnOffHighlighter(1).
void CombatManager::TargetRefused(int32_t spell, int32_t hex, int32_t line) {
    SpellHintTexts t;
    std::vector<std::string> keep;
    keep.reserve(16);
    HintTexts(t, keep);
    if (world_.setPointer) world_.setPointer(0, kSetCombat);
    const std::optional<std::string> text =
        DisplayFailureReason(b_, spell, view_.General(line).c_str(), hex, t, *world_.context);
    if (!text) return Fail("the spell's target hint");
    window_.CombatMessage(text->c_str(), false, false);
    if (!combat::TurnOffHighlighter(b_)) return Fail("turnOffHighlighter");
}

// updateSpellTarget GOG 0x59f700 (hex): the spell and the creature flag of the order (here the caller's); the casting
// hero's level, none without a hero (0x59f748: a faerie dragon of a hero-less side); the area spells (the mark-area
// flags 0x280, Berserk) mark the area instead of the highlighter. A hex off the edge columns that validSpellTarget
// accepts (Chain Lightning not on the caster's own stack): the spell's pointer, its hint, the highlighter - the hex;
// else the combat pointer, the failure reason, the highlighter off - -1. Then markAreaHighlights for the area spells.
int32_t CombatManager::UpdateSpellTarget(int32_t spell, bool creatureSpell, int32_t hex) {
    constexpr int32_t kChainLightning = Raw(SpellId::ChainLightning), kBerserk = Raw(SpellId::Berserk),
                      kTextSelectTarget = 24;
    constexpr uint32_t kMarkArea = 0x280;  // SPELL_TARGET_MARK_AREA
    const combat::CombatContext& c = *world_.context;
    const int32_t side = b_.currentActiveSide;
    if (side < 0 || side > 1 || spell < 0 || size_t(spell) >= c.spells->size())
        return Fail("the spell's target hint"), -1;
    const game::HeroState* hero = b_.field.heroes[size_t(side)];
    int32_t mastery = 0;
    if (hero) {
        const std::optional<int32_t> level = adv::SpellExpertise(*hero, spell, b_.field.specialTerrain, *c.tables);
        if (!level) return Fail("the spell's target hint: getSpellLevel"), -1;
        mastery = *level;
    }
    const bool markArea = ((*c.spells)[size_t(spell)].flags & kMarkArea) == kMarkArea || spell == kBerserk;
    // inInvisibleColumn; validSpellTarget refuses a hex off the field (validHex) itself.
    const bool visibleColumn = hex >= 0 && hex < combat::kHexCount && hex % combat::kHexColumns != 0 &&
                               hex % combat::kHexColumns != combat::kHexColumns - 1;
    bool ok = false;
    if (visibleColumn) {
        const std::optional<bool> valid =
            combat::ValidSpellTarget(b_, spell, mastery, hex, side, true, creatureSpell ? 1 : 0, c);
        if (!valid) return Fail("validSpellTarget"), -1;
        ok = *valid;
        if (ok && spell == kChainLightning) {
            const StackRef on = combat::CellStack(b_, hex);
            if (on.Bad()) return Fail("the chain lightning's stack"), -1;
            ok = on.Null() || b_.At(on).side != side;
        }
    }
    if (ok)
        TargetAccepted(spell, hex, spell + 1, kSetSpell, true, false, !markArea);
    else
        TargetRefused(spell, hex, kTextSelectTarget);
    if (failed) return -1;
    if (markArea && !MarkAreaHighlights(screen_, b_, spell, mastery, hex, c)) return Fail("markAreaHighlights"), -1;
    return ok ? hex : -1;
}

std::optional<std::string> CombatManager::CreatureSpellError(StackRef cur) {
    SpellHintTexts t;
    std::vector<std::string> keep;
    keep.reserve(16);
    t.general = [this, &keep](int line) {
        keep.push_back(view_.General(line));
        return keep.back().c_str();
    };
    t.armyName = [this, &keep](int type, int count) {
        keep.push_back(view_.CreatureName(type, count));
        return keep.back().c_str();
    };
    const CreatureSpellErrorResult r = h3::ui::CreatureSpellError(b_, cur, t, *world_.context);
    if (r.refused) return Fail("showCreatureSpellError"), std::nullopt;
    if (!r.shown) return std::nullopt;
    return r.text;
}

// getEstimatedDamage GOG 0x4933d0 (the hint's damage range): DamagePreview (the simulated adjustDamage of the low and
// high damage) formatted by formatRounded GOG 0x493650 (DamagePreviewText).
std::string CombatManager::EstimatedDamageText(combat::StackRef cur, combat::StackRef target, bool ranged,
                                               int32_t distance) {
    const std::optional<std::pair<int32_t, int32_t>> d =
        combat::DamagePreview(b_.At(cur), &b_.At(target), ranged, distance, *world_.context);
    if (!d) {
        Fail("getEstimatedDamage");
        return {};
    }
    return combat::DamagePreviewText(d->first, d->second);
}

void CombatManager::ControlButtons() {
    // getControl's buttons for a local human's side; dimmed otherwise (the host decides who is local).
}

}  // namespace h3::ui
