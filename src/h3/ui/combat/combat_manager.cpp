#include "h3/ui/combat/combat_manager.h"
#include "h3/mod/sodsp_state.h"
#include "h3/ui/combat/combat_options.h"
#include "h3/ui/combat/hd_hover.h"
#include "h3/ui/combat/sodsp_hints.h"
#include "h3/core/refusal.h"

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
#include "h3/combat/hd_quick_finish.h"
#include "h3/combat/next_army.h"
#include "h3/mod/options.h"
#include "h3/ui/combat/spell_hints.h"
#include "h3/ui/input.h"
#include "h3/ui/screens/hd_backpack.h"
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
    : ui_(ui), screen_(screen), view_(view), window_(window), b_(battle), world_(world) {
    // HD's reach display runs setupGridForArmy on the battle's own search (ui/combat/hd_hover.h HdDrawReach).
    screen_.hdSetupGrid = [this](combat::StackRef r) -> std::optional<bool> {
        if (!world_.loop || !world_.loop->search || !world_.loop->path || !world_.context) return std::nullopt;
        return SetupGridForArmy(screen_, b_, r, *world_.loop->search, *world_.loop->path, *world_.context);
    };
}

CombatManager::~CombatManager() { screen_.hdSetupGrid = nullptr; }

int CombatManager::Open() {
    status = 1;
    return 0;
}

void CombatManager::Fail(const std::string& what) {
    h3::refusal::NoteWhat("ui/combat/combat_manager Fail: " + what);
    if (!failed && world_.refused) world_.refused(what);
    failed = true;
    failure = what;
}

std::optional<bool> CombatManager::Computer() { return combat::IsComputerAction(b_); }

// The hero panel's values read and shown (rightClick, HD's panels that stay); false: refused.
bool CombatManager::ShowHeroPanel(int side) {
    if (!world_.loop || !world_.loop->luckWorld || !world_.db || !window_.heroPanels[side]) {
        Fail("the hero panel");
        return false;
    }
    const std::optional<HeroPanelValues> v = HeroPanelValuesOf(b_, side, *world_.context, *world_.loop->luckWorld, *world_.db);
    if (!v) {
        Fail("the hero panel");
        return false;
    }
    window_.heroPanels[side]->Update(*v);
    window_.heroPanels[side]->Show();
    return true;
}

// HD.UI.Battle.ShowAlwaysHeroInfo (main's HiHook 0x473a00, HD_SOD 0x01048ec0) around the rest.
void CombatManager::HeroInfoBefore(Message& msg) {
    if (Layout().w <= HdHeroInfo::kWiderThan || !ui_.hd || over || failed) return;
    if (msg.id == kMsgKeyDown) {
        if (msg.codeX == HdHeroInfo::kKeyI && world_.toggleHeroInfo) world_.toggleHeroInfo();
        return;
    }
    // With the option off too: HD forgets a panel shown by a right click when the mana changes, its picture stays.
    const bool stays = window_.world.HeroInfoStays();
    if (!b_.field.hidden)
        for (int side = 0; side < 2; ++side) {
            const game::HeroState* hero = b_.field.heroes[size_t(side)];
            if (!hero || !window_.heroPanels[side]) continue;
            if (heroInfo_.Refresh(side, uint16_t(hero->spellPoints), window_.heroPanels[side]->shown, stays) && !ShowHeroPanel(side))
                break;
        }
}

int CombatManager::Main(Message& msg) {
    if (world_.hdCombatMusic) world_.hdCombatMusic();
    // After a key both panels go (unShow itself leaves them while they stay).
    struct AfterKey {
        CombatWindow* window;
        ~AfterKey() {
            if (!window) return;
            for (auto& p : window->heroPanels)
                if (p) p->UnShow();
        }
    };
    const bool key = msg.id == kMsgKeyDown && Layout().w > HdHeroInfo::kWiderThan && ui_.hd && !over && !failed;
    if (const std::optional<int> early = SodSpMain(msg)) return *early;
    HeroInfoBefore(msg);
    const AfterKey afterKey{key ? &window_ : nullptr};
    // HD.UI.Ext.CombatMgr bit 2 (main's HiHook 0x473a00, handler 0x010b3e70) around the original: Q, while the local
    // human takes part against a non-human with quick combat off, asks HD's QuickFinishBattle (normalDialog(text, 2));
    // Yes finishes the battle as a quick combat. Before it the hover arms (HdHoverMain): the Ctrl / Shift reach
    // display, the tactics phase's stack pick and its pointer over an own stack.
    combat::HdQuickFinish& quick = combat::HdQuickFinishState();
    if (combat::HdQuickFinishOn())
        if (const std::optional<int> early = HdHoverMain(msg)) return *early;
    if (world_.dialog)
        combat::HdQuickFinishBeforeMain(quick, b_, msg.id, msg.codeX, [this](const char* text) {
            return world_.dialog(screens::HdWindowText("hd.battle.quickFinish", text), kDialogQuestion);
        });
    const int ret = MainOriginal(msg);
    if (leave != -1) return ret;  // HD jumps out of the battle: nothing after main runs
    // main returned 2: writePrefs (ENG 0x50c370); a running finish ends (quick combat off) and the prefs are written
    // again. At the battle's end the hidden flag is left for the host to refresh after the results (the original's
    // doVictory ran inside checkWin, before this).
    const int writes = combat::HdQuickFinishAfterMain(quick, over ? nullptr : &b_, ret);
    for (int k = 0; k < writes && world_.writePrefs; ++k) world_.writePrefs();
    return ret;
}

// --- SoD_SP's panels beside the battle ---

QuickNames CombatManager::SpellNames() const {
    QuickNames n;
    n.creature = [this](int32_t type, int32_t count) { return view_.CreatureName(type, count); };
    n.general = [this](int32_t text) { return view_.General(text); };
    if (window_.world.texts) n.none = screens::TextLine(*window_.world.texts, game::TextFileId::AdvObjNames, 0);
    return n;
}

std::optional<int> CombatManager::SodSpMain(Message& msg) {
    constexpr int32_t kKey1 = 2, kKey0 = 11;  // the scan codes of the digits' row
    if (over || failed) return std::nullopt;
    // The keys and the list need no panel: they work on a small screen too.
    if (msg.id == kMsgKeyDown) {
        if (SoloBattle()) {
            constexpr int32_t kKeyZ = 0x2c, kKeyQ = 0x10, kKeyF9 = 0x43, kKeyF12 = 0x58;
            if (msg.codeX == kKeyZ && msg.qualifier == kModControl) {
                combat::SodSpDefendAll().Arm(b_);
                return 0;
            }
            if (msg.codeX == kKeyQ && msg.qualifier == 0 && mod::SodSpFeature(mod::kFeatureNoQuickFinish)) return 0;
            if (msg.codeX == kKeyF12 && (msg.qualifier == 0 || msg.qualifier == kModControl)) {
                if (world_.sodspOptions) world_.sodspOptions(msg.qualifier == kModControl);
                return std::nullopt;
            }
            if (msg.codeX == kKeyF9 && msg.qualifier == kModShift && world_.leaveGame) {
                constexpr int32_t kLoadGame = 102;
                if (world_.leaves && world_.leaves(kLoadGame)) return 0;
                LeaveBattle(kLoadGame, true);
                return EndMain(msg);  // SoD_SP jumps out of the battle: HD's links do not run
            }
        }
        if (!SoloBattle() || msg.codeX < kKey1 || msg.codeX > kKey0) return std::nullopt;
        if (msg.qualifier == 0) CastQuickSpell(msg.codeX - kKey1);
        else if (msg.qualifier == kModShift) TakeQuickTarget(msg.codeX - kKey1, b_.lastCellIndex);
        return std::nullopt;
    }
    if (msg.id == kMsgWidget && msg.codeX == kEvRightSelect && b_.creatureAtMousePos != -1 &&
        HeldModifiers() == kModAlt && SoloBattle()) {
        // The highlighted stack's cell (+0x132d0), not the cell under the pointer: over a hero it is -1, and
        // rightClick's hook below opens the hero's screen.
        // (A cell past the field: hexcell::getArmy reads other memory there; no stack.)
        if (b_.creatureAtMousePos >= 0 && b_.creatureAtMousePos < combat::kHexCount) {
            const StackRef r = combat::CellStack(b_, b_.creatureAtMousePos);
            if (!r.Null() && world_.stackEffects) world_.stackEffects(r);
        }
        return 0;
    }
    if (msg.id == kMsgWidget && msg.codeX == kEvRightSelect && msg.codeY == kCombatSpell && b_.creatureAtMousePos == -1 &&
        HeldModifiers() == kModAlt && SoloBattle()) {
        if (world_.dialog) world_.dialog(QuickSlotList(b_, *world_.context, SpellNames()), kDialogMessage);
        return 0;
    }
    if (!window_.panels) return std::nullopt;
    SodSpPanels& panels = *window_.panels;
    using Hover = SodSpPanels::Hover;
    if (msg.id == kMsgMouseMove) {
        if (!SlotHover(msg) && !CellHover(msg)) ShadeHover(Hover::kNone, -1);
        return std::nullopt;
    }
    if (msg.id != kMsgWidget || (msg.codeX != kEvDeselect && msg.codeX != kEvRightSelect)) return std::nullopt;
    const int32_t keys = HeldModifiers();
    const int slot = msg.codeY - SodSpPanels::kQuickSlot0;
    const bool onSlot = panels.set.quick && slot >= 0 && slot < kQuickSlots;
    if (msg.codeX == kEvDeselect) {
        if (!onSlot) return std::nullopt;
        QuickSlot q = GetQuickSlot(slot);
        if (keys == 0) {
            const int32_t spell = world_.pickQuickSpell ? world_.pickQuickSpell(b_.currentActiveSide) : -1;
            if (spell != -1) {
                q.spell = spell;
                SetQuickSlot(slot, q);
            }
            panels.DrawQuick();
        } else if (keys == kModAlt && q.spell != -1) {
            q.spell = -1;
            SetQuickSlot(slot, q);
            panels.ForgetSlotFrame();
            panels.DrawQuick();
            panels.FrameSlot(slot);
        }
        return std::nullopt;
    }
    if (keys == 0) {
        if (onSlot) {
            const std::string ask = FormatText(SodSpQuickText().resetConfirmation.c_str(), QuickDigit(slot));
            if (world_.dialog && world_.dialog(ask, kDialogQuestion) == combat::kDialogAccept) {
                ForgetQuickTarget(slot);
            }
        }
        const int cell = msg.codeY - SodSpPanels::kQueueCell0;
        if (panels.QueueOn() && cell >= 0 && cell < kQueueCells) {
            const StackRef r = panels.Cells()[size_t(cell)].stack;
            if (!r.Null() && uint32_t(b_.At(r).position) < uint32_t(combat::kHexCount) && world_.viewArmy)
                world_.viewArmy(r, true);
        }
    }
    return std::nullopt;
}

bool CombatManager::SoloBattle() const {
    return mod::SodSpLoaded() && !mod::Multiplayer() && !b_.field.hidden && !b_.options.goSolo;
}

void CombatManager::LeaveBattle(int32_t command, bool quick) {
    if (world_.trace) world_.trace("the battle is left with the command " + std::to_string(command));
    leave = command;
    window_.ClearCombatMessages();
    if (world_.leaveGame) world_.leaveGame(command, quick);
}

int32_t CombatManager::HeldModifiers() const {
    return ui_.host->CurrentQualifiers() & (kModShiftKeys | kModControl | kModAlt);
}

bool CombatManager::SlotHover(const Message& msg) {
    SodSpPanels& panels = *window_.panels;
    if (!panels.QuickOn()) return false;
    const Widget* w = panels.At(msg.mouseX, msg.mouseY);
    if (!w) return false;
    const int slot = SodSpPanels::SlotOf(w);
    panels.FrameSlot(slot);
    if (slot < 0) {
        if (panels.lastHover != SodSpPanels::Hover::kSlot) return false;
        panels.lastHover = SodSpPanels::Hover::kNone;
        panels.lastIndex = -1;
        ShadeHover(SodSpPanels::Hover::kNone, -1);
        return true;
    }
    if (!window_.hint) return false;
    window_.SetHint(QuickSlotHint(b_, slot, *world_.context, SpellNames()).c_str());
    ShadeHover(SodSpPanels::Hover::kSlot, slot);
    return true;
}

bool CombatManager::CellHover(const Message& msg) {
    SodSpPanels& panels = *window_.panels;
    if (!panels.QueueOn()) return true;
    const Widget* w = panels.At(msg.mouseX, msg.mouseY);
    const int cell = SodSpPanels::CellOf(w);
    if (cell >= 0) {
        panels.FrameCell(cell, false);
        ShadeHover(SodSpPanels::Hover::kCell, cell);
        return true;
    }
    if (!panels.FramedByField()) panels.UnframeQueue(b_);
    if (!w || panels.lastHover != SodSpPanels::Hover::kCell) return true;
    panels.lastHover = SodSpPanels::Hover::kNone;
    panels.lastIndex = -1;
    ShadeHover(SodSpPanels::Hover::kNone, -1);
    return false;
}

// The cells' shade picture on the field's saved background, as it is (the game's own shade halves the ground instead):
// the DLL draws it again at every move over the same place.
void CombatManager::ShadeHover(SodSpPanels::Hover kind, int index) {
    using Hover = SodSpPanels::Hover;
    SodSpPanels& panels = *window_.panels;
    const auto draw = [this] { view_.DrawFrame(true, false, false, 0, true, false); };
    if (kind == Hover::kNone) {
        screen_.backgroundDrawn = 0;
        return draw();
    }
    if (kind != panels.lastHover || index != panels.lastIndex) {
        screen_.backgroundDrawn = 0;
        draw();
        panels.lastHover = kind;
        panels.lastIndex = index;
    }
    std::vector<int32_t> cells;
    if (kind == Hover::kSlot) {
        const std::optional<std::vector<int32_t>> of = QuickSlotCells(b_, index, *world_.context);
        if (!of) return;
        cells = *of;
    } else {
        const StackRef r = panels.Cells()[size_t(index)].stack;
        if (r.Null()) return;
        cells.push_back(b_.At(r).position);
        if (b_.At(r).info.flags & combat::kDoubleWide) cells.push_back(combat::SecondHex(b_.At(r)));
    }
    constexpr int kCellShadowWidth = 45, kCellShadowHeight = 52;
    if (screen_.postGrid && screen_.cellShadow)
        for (int32_t hex : cells)
            if (hex >= 0 && hex < combat::kHexCount)
                DrawPcx8(screen_.cellShadow->pcx, 0, 0, kCellShadowWidth, kCellShadowHeight, *screen_.postGrid,
                         b_.squareRect[size_t(hex)][0], b_.squareRect[size_t(hex)][1], true);
    draw();
}

void CombatManager::CastQuickSpell(int32_t slot) {
    const combat::CombatContext& c = *world_.context;
    const std::optional<QuickResult> r = CheckQuickSpell(b_, slot, c);
    if (!r) return Fail("the quick spell");
    const auto refresh = [this] {
        if (window_.panels) window_.panels->RefreshQueue(b_);
    };
    if (r->check == QuickCheck::kSilent) return;
    if (r->check == QuickCheck::kInitiate) {
        InitiateSpell(r->spell, false);
        if (!failed) refresh();
        return;
    }
    if (r->check != QuickCheck::kCast) {
        const std::string text = QuickRefusal(b_, *r, c, SpellNames());
        if (world_.dialog) world_.dialog(text, kDialogMessage);
        return;
    }
    const int32_t side = b_.currentActiveSide;
    combat::LoopInputs& loop = *world_.loop;
    if (world_.trace) world_.trace("quick spell " + std::to_string(r->spell) + " at " + std::to_string(r->hex));
    if (world_.prepareSide) world_.prepareSide(side);
    mod::NoteChange("QuickSpellPanel");
    combat::SodSpQuickCasting() = true;
    const std::optional<bool> cast =
        combat::CastSpell(b_, r->spell, r->hex, combat::Caster::Hero, -1, r->mastery, b_.spellPower[size_t(side)],
                          loop.heroes, c, *world_.rng);
    combat::SodSpQuickCasting() = false;
    if (!cast) return Fail("castSpell (a quick spell)");
    if (!b_.activeStack.Null() && b_.At(b_.activeStack).count == 0) {
        if (!combat::NextArmy(b_, true, loop.heroes, *loop.search, *loop.retreat, *loop.path, c, *world_.rng))
            return Fail("nextArmy (a quick spell)");
        return refresh();
    }
    QuickSlot q = GetQuickSlot(slot);
    if ((r->spell == Raw(SpellId::Resurrection) || r->spell == Raw(SpellId::AnimateDead)) && q.stack.Null() &&
        world_.dialog &&
        world_.dialog(FormatText(SodSpQuickText().newCreature.c_str(), QuickDigit(slot)), kDialogQuestion) ==
            combat::kDialogAccept) {
        const StackRef raised = combat::CellStack(b_, r->hex);
        if (!raised.Bad()) q.stack = raised;
        SetQuickSlot(slot, q);
    }
    refresh();
}

void CombatManager::TakeQuickTarget(int32_t slot, int32_t hex) {
    int x = 0, y = 0;
    ui_.host->MouseCoords(x, y);
    const int cell = window_.panels && window_.panels->QueueOn() ? SodSpPanels::CellOf(window_.panels->At(x, y)) : -1;
    if (cell >= 0) {
        const StackRef r = window_.panels->Cells()[size_t(cell)].stack;
        if (!r.Null()) hex = b_.At(r).position;
    }
    const std::optional<std::string> text = SetQuickTarget(b_, slot, hex, SpellNames());
    if (text && world_.dialog) world_.dialog(*text, kDialogMessage);
}

// While a spell waits for its target (HiHooks 0x5a3380, 0x5a3560, handler 0x10006ae0): the digit's release, not its press.
void CombatManager::QuickTargetKey(CombatManager& self, const Message& m, int32_t hex) {
    constexpr int32_t kKey1 = 2, kKey0 = 11;
    if (self.SoloBattle() && m.id == kMsgKeyUp && m.qualifier == kModShift && m.codeX >= kKey1 && m.codeX <= kKey0)
        self.TakeQuickTarget(m.codeX - kKey1, hex);
}

std::optional<int> CombatManager::HdHoverMain(Message& msg) {
    ui::HdHoverMainHost host;
    host.mouseCoords = [this](int32_t& x, int32_t& y) { ui_.host->MouseCoords(x, y); };
    host.setReach = [this](int32_t x, int32_t y) { return HdReachAt(x, y); };
    host.resetMouseGridIndex = [this] { screen_.lastMouseGridIndex = -1; };
    host.original = [this](Message& m) { return MainOriginal(m); };
    host.stopped = [this] { return failed || over; };
    host.updateScreen = [this] { ui_.wm->UpdateFull(0, 0, Layout().w, Layout().h); };  // HD: the whole surface
    host.setPointer = world_.setPointer;
    const ui::HdHoverResult r = ui::HdHoverMainArms(combat::HdCombatHoverState(), b_,
                                                    combat::HdQuickFinishState().QuickValue(), msg, host);
    if (r.step == ui::HdHoverStep::Refused) {
        Fail(r.what);
        return kConsume;
    }
    if (r.step == ui::HdHoverStep::Return) return r.ret;
    return std::nullopt;
}

std::optional<bool> CombatManager::HdReachAt(int32_t x, int32_t y) {
    const std::optional<bool> changed = ui::HdSetReach(combat::HdCombatHoverState(), b_, x, y,
                                                       screen_.prefs.shadeLevel != 0, screen_.window != nullptr);
    if (!changed || !*changed) return changed;
    screen_.oldMouseHexes.clear();  // updateMouseGrid's oldHexes emptied (their cells are not restored)
    screen_.backgroundDrawn = 0;
    ResetLimitCreature(screen_, b_);
    view_.DrawFrame(true, false, false, 0, true, false);
    return true;
}

void CombatManager::HdAttackShadow(int32_t gridIndex) {
    if (!combat::HdQuickFinishOn()) return;
    const std::optional<ui::HdMouseGridCall> c = ui::HdAttackHexes(combat::HdCombatHoverState(), b_, gridIndex);
    if (!c) return Fail("HD's attack hexes");
    screen_.lastMouseGridIndex = -1;
    if (!c->call) return;
    for (int32_t hex : c->hexes)
        if (hex < 0 || hex >= combat::kHexCount) return Fail("HD's attack hexes: a cell off the field");
    UpdateMouseGrid(screen_, b_, c->hex, c->hexes, c->force);
}

bool HdLoadGameKey(const Message& msg, bool network, const std::function<int32_t(const std::string&, int32_t)>& ask,
                   const std::string& question) {
    constexpr int kKeyL = 0x26;
    return msg.id == kMsgKeyDown && msg.codeX == kKeyL && !network && ask &&
           ask(question, kDialogQuestion) == combat::kDialogAccept;
}

bool CombatManager::HdLogMain(Message& msg) {
    if (!mod::Current().hd.bigCombatBar || !ui_.hd || over || failed) return false;
    for (int notches = world_.takeWheel ? world_.takeWheel() : 0; notches; notches += notches > 0 ? -1 : 1)
        window_.ScrollRollover(notches > 0 ? -1 : 1);
    const auto showLog = [this] {
        CombatLogWindow log(ui_, window_.messages, window_.world.localPlayer);
        log.DoModal(false);
    };
    if (msg.id == kMsgWidget && !b_.tacticsPhase) {
        if (msg.codeX == kEvSelect && window_.PressLog(msg.mouseX - window_.x, msg.mouseY - window_.y)) return true;
        if (msg.codeX == kEvDeselect && window_.ReleaseLog(msg.mouseX - window_.x, msg.mouseY - window_.y)) showLog();
    }
    constexpr int kKeyH = 0x23;
    if (msg.id == kMsgKeyDown && msg.codeX == kKeyH) {
        if (world_.setPointer) world_.setPointer(kPointerDefault, 0);
        showLog();
    }
    constexpr int kKeyL = 0x26;
    if (msg.id == kMsgKeyDown && msg.codeX == kKeyL && world_.leaves && world_.leaves(CombatOptionsWindow::kLeaveLoad)) return true;
    if (HdLoadKey(msg)) {
        EndMain(msg);
        return true;
    }
    return false;
}

// HD's main handler 0x01021590: L asks and leaves the battle for the load window (not in a network game).
bool CombatManager::HdLoadKey(const Message& msg) {
    constexpr int kTextLoadQuestion = 69;  // the adventure screen's question for the same command
    if (!HdLoadGameKey(msg, screen_.remoteOn != 0, world_.dialog, view_.General(kTextLoadQuestion))) return false;
    leave = CombatOptionsWindow::kLeaveLoad;
    return true;
}

int CombatManager::EndMain(Message& msg) {
    msg.id = kMsgExecutive;
    msg.codeX = screens::kExecTerminate;
    return kForward;
}

int CombatManager::MainOriginal(Message& msg) {
    if (HdLogMain(msg)) return leave != -1 ? kForward : kConsume;
    // not needed: destroyMsg GOG 0x555910 (CMessageKill frees the received network message);
    // LoopNet::getRemoteData hands back the bytes by value, nothing to free.
    auto terminate = [&msg] {
        msg.id = kMsgExecutive;
        msg.codeX = screens::kExecTerminate;
        return kForward;
    };
    if (over || failed || leave != -1) return terminate();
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
    if (window_.panels) loop.afterAction = [this] { window_.panels->RefreshQueue(b_); };
    // Inlined here: sRand GOG 0x50c5f0 (in combat::CombatMain's RS_COMBAT_MAIN arm)
    // The arm seeds the game's RNG with the message's seed (srand); sRand's copy of the seed, g_randomSeed, is never
    // read in the image (sRand's store is its only reference).
    const std::optional<combat::LoopStep> step = combat::CombatMain(b_, loop, *world_.context, *world_.rng);
    if (world_.trace && (actionBefore != b_.nextAction || !step))
        world_.trace("main: action " + std::to_string(actionBefore) + " -> " + std::to_string(b_.nextAction) +
                     (step ? "" : " (refused)") + ", stack " + std::to_string(b_.currentMonSide) + "/" +
                     std::to_string(b_.currentMonIndex) + ", control " + std::to_string(b_.thisNetHasControl));
    loop.human = nullptr;
    loop.afterAction = nullptr;
    if (leave != -1) return EndMain(msg);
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
    // The attacking player dropped, or the action's send failed (shutDown): the battle is left as it stands.
    if (*step == combat::LoopStep::Exit || *step == combat::LoopStep::ShutDown) {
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
                    // (viewArmy(cell's army, 0)) and resetMouse. An empty cell (a command left from another cell) gives
                    // hexcell::getArmy's null: viewArmy is still called and its null test shows nothing (COV-4,
                    // Diff_CombatInput H3_FULL case 570).
                    if (world_.setPointer) world_.setPointer(kPointerDefault, kSetCombat);
                    // host: world_.viewArmy - combatManager::viewArmy GOG 0x468860 (app/combat.cpp: ViewBattleArmy)
                    const int32_t hex = b_.lastCellIndex;
                    if (hex >= 0 && hex < combat::kHexCount) {
                        if (world_.viewArmy) world_.viewArmy(combat::CellStack(b_, hex), false);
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
        // Inlined here: army::getOwner GOG 0x4426d0 (ShowInfoPanels: the stack's side's hero, b_.field.heroes)
        // covers: combatManager::combatMessage GOG 0x492840 via MouseMove -> CommandMessage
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
        // Inlined here: combatManager::combatSystemOptions GOG 0x4686b0
        // (the window - TCombatOptionsWindow, the host's - then the battlefield saved again, the grid's shading and a
        // frame with the options' new values).
        if (world_.optionsWindow) world_.optionsWindow(side);
        if (leave != -1) return;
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
        if (window_.panels) window_.panels->RefreshQueue(b_);  // SoD_SP's LoHook 0x474b9d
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
    if (*opens && window_.panels) window_.panels->Redraw(b_);  // SoD_SP's LoHook 0x59ed32 after the book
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
    // The two formatted refusals: Clone's sprintf(g_text, general[184], m_numArmies[side]) and the elemental's
    // sprintf(g_text, general[539], hero->m_name, getArmyName(m_summonedElemental[side], 2), his / her pronoun
    // (general[540] when hero::isMale, m_sex +0x3d5 == 0, else general[541])).
    constexpr int32_t kTextSummonLimit = 184, kTextElementalLimit = 539, kTextHisPronoun = 540,
                      kTextHerPronoun = 541;
    constexpr int32_t kPluralCount = 2;  // getArmyName's count: any count but 1 gives the plural name
    const int32_t side = b_.currentActiveSide;
    for (int32_t text : shown.shown) {
        std::string message = view_.General(text);
        if (text == kTextSummonLimit && (side == 0 || side == 1)) {
            message = FormatText(message.c_str(), b_.stackCount[size_t(side)]);
        } else if (text == kTextElementalLimit && (side == 0 || side == 1)) {
            const game::HeroState* h = b_.field.heroes[size_t(side)];
            if (!h) return Fail("initiateSpell: no casting hero"), false;  // castingHero->isMale(): a null read
            const int32_t elemental = b_.summonedElemental[size_t(side)];
            const std::string creature = elemental >= 0 && elemental <= game::kCreatureCount
                                             ? view_.CreatureName(elemental, kPluralCount)
                                             : std::string();
            const std::string pronoun = view_.General(h->isFemale == 0 ? kTextHisPronoun : kTextHerPronoun);
            message = FormatText(message.c_str(), game::HeroNameText(*h).c_str(), creature.c_str(), pronoun.c_str());
        }
        if (world_.dialog) world_.dialog(message, kDialogMessage);
    }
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
        if (failed) return H3_REFUSED;
    }
    if (kind == TargetDialog::kSingleArmy || kind == TargetDialog::kArea) {  // updateSpellTargetFromMouse
        int x = 0, y = 0;
        ui_.host->MouseCoords(x, y);
        UpdateSpellTarget(spell, creatureSpell, combat::GridIndex(x, y));
        if (failed) return H3_REFUSED;
    }
    CastWait wait{this, spell, creatureSpell};
    CastWait* const outer = castWait_;
    castWait_ = &wait;
    ui_.wm->DoDialog(nullptr, handler, 0);
    castWait_ = outer;
    if (failed) return H3_REFUSED;
    if (wait.hex == -2) return Fail("the target dialog ended without a target"), std::nullopt;
    if (gridAround) {
        SetCombatGrid(showGrid, 1, 1, wait.hex == -1);
        if (failed) return H3_REFUSED;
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
    case kMsgKeyUp:
        QuickTargetKey(self, m, held);
        break;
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
        const std::optional<int32_t> mastery =
            hero ? adv::SpellExpertise(*hero, w.spell, self.b_.field.specialTerrain, *c.tables)
                 : adv::SpellExpertiseWithoutHero(w.spell, self.b_.field.specialTerrain, *c.tables);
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
            self.FrameTarget(w.spell, hex);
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
    case kMsgKeyUp:
        QuickTargetKey(self, m, held);
        break;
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
// grid set up when shaded (updateGrid's setupGrid), the frame drawn when asked, the mouse reset, then writePrefs GOG
// 0x50c1b0 (host: prefsChanged, which also stores the options in g_config).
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
    // flag and the sides' human flags).
    // host: MouseReset - TCombatWindow::clearCombatMessages GOG 0x472bf0 (the human side)
    // host: MouseReset - inputManager::forceMouseMove GOG 0x4ecc00 (the human side)
    // host: MouseReset - mouseManager::setPointer GOG 0x50cca0 (otherwise the arrow of the combat set)
    combat::ResetMouse(b_);
    if (world_.prefsChanged) world_.prefsChanged(screen_.prefs);
}

// SoD_SP's HiHook on rightClick (0x100236d0): Alt + right click on a hero opens the hero's screen to look at.
bool CombatManager::SodSpLooksAtHero(int32_t newIndex) const {
    constexpr int32_t kAttackerHero = 0xfc, kDefenderHero = 0xfd;
    return mod::SodSpLoaded() && (newIndex == kAttackerHero || newIndex == kDefenderHero) && !mod::Multiplayer() &&
           HeldModifiers() == kModAlt && !mod::SodSpFeature(mod::kFeatureNoAltDetails) &&
           b_.field.heroes[size_t(newIndex - kAttackerHero)];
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
        if (world_.viewHero && SodSpLooksAtHero(newIndex)) return world_.viewHero(side);
        if (!ShowHeroPanel(side)) return;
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
        // host: world_.viewArmy - combatManager::viewArmy GOG 0x468860 (app/combat.cpp: ViewBattleArmy, the quick view)
        // (SoD_SP's CombatRMBTextbox may keep it open)
        const StackRef clicked = combat::CellStack(b_, newIndex);
        if (world_.viewArmy) world_.viewArmy(clicked, SodSpQuickView(b_, clicked));
        // resetMouse (inlined in the exe) is combat::ResetMouse: its isQuickCombat test reads field.hidden (set from
        // isQuickCombat's inputs when the battle starts) and its game::isHuman test the sides' notAi flags.
        // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b_.field.hidden in combat::ResetMouse)
        // Inlined here: game::isHuman GOG 0x4ce940 (b_.notAi of the side's player in combat::ResetMouse)
        // host: MouseReset - TCombatWindow::clearCombatMessages GOG 0x472bf0 and inputManager::forceMouseMove GOG
        // host: MouseReset - 0x4ecc00 (the human side; app/combat.cpp's view.mouseReset)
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
        // setCombatViewArmy: g_config's info level, the frame, writePrefs (host: prefsChanged).
        screen_.prefs.armyInfoLevel = (screen_.prefs.armyInfoLevel + 1) % 3;
        view_.DrawFrame(true, false, false, 0, true, false);
        if (world_.prefsChanged) world_.prefsChanged(screen_.prefs);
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
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b_.field.hidden, set from its inputs at the start)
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
            HdAttackShadow(gridIndex);  // HD.UI.Ext.CombatMgr bit 2: the HiHook 0x474330 after the original
        }
    } else {
        if (gridIndex != b_.lastCellIndex) {
            UnshowPanels();
            ShowInfoPanels(gridIndex);
            const std::optional<bool> shown = ShowObstacleDebugLine(gridIndex);
            if (!shown) return Fail("the obstacle's debug line");
            if (*shown) {  // the message is consumed: no highlighter, no command, no pointer, no hint
                b_.lastCellIndex = gridIndex;
                return;
            }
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
            HdAttackShadow(gridIndex);  // HD.UI.Ext.CombatMgr bit 2: the HiHook 0x474330 after the original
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
    // SoD_SP's hook formats the durations in g_text.
    if (mod::SodSpLoaded() && !mod::Multiplayer()) gText_ = window_.creaturePanels[panel + side]->durationText;
    window_.creaturePanels[panel + side]->Show();
}

// processCombatMsg's mouse move with the cheat menu's "show blocked hexes" on (debugFlags[2], manager +0x13d76;
// GOG 0x4757ed..): a valid hex with no stack, blocked (attributes & 2) and with an obstacle on it puts
// "Obstacle name: %s, owner: %d, visible:%s" (the shape's sprite name, the owner byte as a char, +0x0a) into the
// combat log (TCombatWindow::combatMessage(g_text, 0, 0)) and consumes the message. nullopt: an obstacle index
// outside the vector or a shape ours does not know (the original reads past them).
std::optional<bool> CombatManager::ShowObstacleDebugLine(int32_t gridIndex) {
    if (!b_.debugFlags[combat::Battle::kDebugBlockedHexes] || gridIndex < 0 || gridIndex >= combat::kHexCount) return false;
    if (!combat::CellStack(b_, gridIndex).Null()) return false;
    constexpr uint8_t kBlocked = 2;  // hexcell::blocked
    if (!(b_.field.obstacleBits[size_t(gridIndex)] & kBlocked)) return false;
    const int32_t index = b_.obstacleIndex[size_t(gridIndex)];
    if (index == -1) return false;
    if (index < 0 || size_t(index) >= b_.obstacles.size()) return std::nullopt;
    const combat::Battle::Obstacle& o = b_.obstacles[size_t(index)];
    if (o.shape < 0 || o.shape >= kShapeCount || !screen_.data.tables) return std::nullopt;
    const std::string text = FormatText("Obstacle name: %s, owner: %d, visible:%s",
                                        screen_.data.tables->shapes[size_t(o.shape)].sprite.c_str(), int(o.ownerSide),
                                        o.triggered ? "true" : "false");
    window_.CombatMessage(text.c_str(), false, false);
    return true;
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

// combatManager::combatMessage GOG 0x492840 (command)
void CombatManager::CommandMessage(int32_t command) {
    if (!screen_.combatShowIt || b_.field.hidden) return;  // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0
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
        // not ported: aiGetAttackDamage GOG 0x435980 with army::getTotalHitPoints GOG 0x443080 - its result is not used (no side effects)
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
    text = SodSpCombatHint(text, b_);  // SoD_SP's HiHook on this call (0x492e4f): g_text stays
    FrameField(b_.lastCellIndex);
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
    default: return H3_REFUSED;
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
    const std::optional<int32_t> level =
        hero ? adv::SpellExpertise(*hero, spell, b_.field.specialTerrain, *world_.context->tables)
             : adv::SpellExpertiseWithoutHero(spell, b_.field.specialTerrain, *world_.context->tables);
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
    if (spell != Raw(SpellId::RemoveObstacle)) FrameTarget(spell, hex);
    window_.CombatMessage(text->c_str(), false, false);  // TCombatWindow::combatMessage(text, 0, 0)
    if (highlighter) CheckChangeHighlighter(hex);
}

// SoD_SP's LoHook 0x5a8bf9 (spellTargetMessage): the place of the target's stack in the order of moves.
void CombatManager::FrameTarget(int32_t spell, int32_t hex) {
    if (!window_.panels) return;
    std::optional<StackRef> target;
    if (spell == Raw(SpellId::Resurrection) || spell == Raw(SpellId::AnimateDead))
        target = combat::ResurrectionTarget(b_, spell, b_.currentActiveSide, hex, 0, *world_.context);
    else if (hex >= 0 && hex < combat::kHexCount)
        target = combat::CellStack(b_, hex);
    if (!target || target->Null() || target->Bad()) window_.panels->UnframeQueue(b_);
    else window_.panels->FrameStack(*target);
}

// The stack under the pointer framed in the order of moves, none: no frame (0x100169c0).
void CombatManager::FrameField(int32_t hex) {
    if (!window_.panels) return;
    const bool column = hex > 0 && hex < combat::kHexCount && hex % combat::kHexColumns != 0 &&
                        hex % combat::kHexColumns != combat::kHexColumns - 1;
    const StackRef r = column ? combat::CellStack(b_, hex) : StackRef{};
    if (r.Null() || r.Bad()) window_.panels->UnframeQueue(b_);
    else window_.panels->FrameStack(r);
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
    // SoD_SP's LoHook 0x59fabd, a hex off the field too. For -1 it reads the "cell -1", the grid's shades before the cells
    // (combatManager +0x16c, +0x16d): a pointer off the field frames one of the sides' first two stacks.
    constexpr size_t kSideOfNone = 0x16c - 0x107, kIndexOfNone = kSideOfNone + 1;
    if (hex == -1 && window_.panels && b_.gridShade[kSideOfNone] < combat::kSides)
        window_.panels->FrameStack(StackRef{int8_t(b_.gridShade[kSideOfNone]), int8_t(b_.gridShade[kIndexOfNone])});
    else if (visibleColumn || hex < 0 || hex >= combat::kHexCount) FrameField(hex);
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
    if (!r.shown) return std::nullopt;  // no error to show
    return r.text;
}

// getEstimatedDamage GOG 0x4933d0 (the hint's damage range): DamagePreview (the simulated adjustDamage of the low and
// high damage) formatted by formatRounded GOG 0x493650 (DamagePreviewText).
std::string CombatManager::EstimatedDamageText(combat::StackRef cur, combat::StackRef target, bool ranged,
                                               int32_t distance) {
    std::optional<std::pair<int32_t, int32_t>> d =
        combat::DamagePreview(b_.At(cur), &b_.At(target), ranged, distance, *world_.context);
    if (!d) {
        Fail("getEstimatedDamage");
        return {};
    }
    SodSpCaptureDamage(b_, b_.At(cur), d->first, d->second);  // SoD_SP's LoHook 0x493053
    return combat::DamagePreviewText(d->first, d->second);
}

void CombatManager::ControlButtons() {
    // getControl's buttons for a local human's side; dimmed otherwise (the host decides who is local).
}

}  // namespace h3::ui
