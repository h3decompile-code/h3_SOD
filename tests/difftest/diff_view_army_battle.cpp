// The creature window of a battle stack (TViewArmyWindow(army, x, y, showOk) GOG 0x5f3360, h3/ui/screens/view_army.h)
// on the UI stand with the combat stand's image combat manager: random battles (combat_stand RandomWorld: stacks of
// every creature with their spells, shots, damage taken, morale and luck past the limits, heroes with random skills and
// artifacts, the defending town, the magic ground, the Angelic Alliance), the owning and the enemy army groups, the
// Faerie Dragon with and without its spell, on its controller's turn or not, in the tactics phase or not; the window
// modal (hovers over every widget and the spell icons, right clicks: the help and the morale and luck boxes, the cast
// button, OK or Escape) or as a quick view, at random places. Compared: the screens, the blits, the pointers, the
// message boxes' texts, the dialog return, the hover latch, the animation timer and the rand state.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/cache_guard.h"
#include "difftest/combat_stand.h"
#include "difftest/screen_stand.h"
#include "difftest/throw_catch.h"
#include "difftest/ui_stand.h"
#include "difftest/rng_trace.h"
#include "h3/mod/options.h"
#include "h3/ui/screens/view_army.h"
#include "h3/ui/sprite.h"
#include "test.h"

using namespace combat_stand;
using namespace h3::ui;

namespace {

namespace vb {  // GOG addresses
constexpr uistand::GogAddr kCtorArmy = 0x5f3360, kDtor = 0x5f45e0, kDoModal = 0x5f47f0, kDoQuickView = 0x602a40;
constexpr uistand::GogAddr kWindowManager = 0x699280, kHoverLatch = 0x68c660, kTimers = 0x698998;
constexpr uistand::GogAddr kCurrentPlayer = 0x69ccb0, kLocalGamePos = 0x699554;
constexpr ref::Addr kSrand = {0x61841f, 0}, kRand = {0x61842c, 0};
constexpr uint32_t kCmArmyGroups = 0x54c4, kCmCurrentSide = 0x132c0, kCmPlacement = 0x13d68;
constexpr uistand::GogAddr kQuickWait = 0x530d30;  // TQuickTownWindow::quickWindowWait: TViewArmyWindow::quickView folded into it
// combatManager::viewArmy (thiscall army*, isQuickView) and initiateSpell (thiscall spell, creatureSpell; recorded).
constexpr uistand::GogAddr kViewArmy = 0x468860, kInitiateSpell = 0x59ec50;
constexpr uint32_t kCmNextAction = 0x3c;
}  // namespace vb

// The image's initiateSpell from the creature window's cast button: recorded; the order it would leave (a cast
// aimed at a stack, 1, or none) is the case's choice.
std::vector<std::string> g_refInitiate;
int32_t g_initiateOrder = 0;
void __fastcall RecInitiateSpell(uint8_t* cm, void*, int32_t spell, int32_t creatureSpell) {
    g_refInitiate.push_back(std::to_string(spell) + "/" + std::to_string(creatureSpell));
    Put32(cm + vb::kCmNextAction, uint32_t(g_initiateOrder));
}

// A creature with a sprite (the placeholder slots "bad1".."bad4" become the creature before them).
int RealCreature(const AttackStand& s, int t) {
    while (t > 0 && s.db.creatures[size_t(t)].defName.find("bad") != std::string::npos) --t;
    return t;
}

// The image function's original first bytes over the screens' stand's recorder while the object lives.
class Restore {
public:
    Restore(const scrstand::Screens& s, uint32_t at) {
        if (const uint8_t* b = s.port.exe.At(at, 5))
            patch_ = std::make_unique<uistand::BytePatch>(at, std::vector<uint8_t>(b, b + 5));
    }

private:
    std::unique_ptr<uistand::BytePatch> patch_;
};

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

void Click(scrstand::Screens& s, int x, int y, bool right) {
    Message m;
    m.codeX = m.mouseX = x;
    m.codeY = m.mouseY = y;
    m.id = kMsgMouseMove;
    s.Post(m);
    m.id = right ? kMsgRightDown : kMsgLeftDown;
    s.Post(m);
    m.id = right ? kMsgRightUp : kMsgLeftUp;
    s.Post(m);
}

struct Rect {
    int x, y, w, h;
};
const Rect kTargets[] = {{20, 21, 258, 19},  {21, 160, 100, 20}, {21, 48, 100, 130}, {154, 48, 122, 17},
                         {154, 66, 122, 17}, {154, 85, 122, 17}, {154, 104, 122, 17}, {154, 123, 122, 17},
                         {154, 142, 122, 17}, {154, 161, 122, 17}, {23, 189, 42, 38}, {77, 189, 42, 38},
                         {127, 186, 48, 36}, {179, 186, 48, 36}, {231, 186, 48, 36}, {75, 237, 48, 36},
                         {216, 238, 64, 30}, {7, 285, 284, 19},  {20, 232, 192, 41}, {0, 0, 298, 311}};
constexpr int kTargetCount = int(sizeof kTargets / sizeof kTargets[0]);
// SoD_SP's numbers (a left click on them or on the morale and the luck explains the value; the HD stand's cases).
const Rect kNumbers[] = {{23, 189, 42, 38}, {77, 189, 42, 38}, {48, 209, 17, 18}, {101, 209, 18, 18},
                         {127, 202, 46, 20}, {179, 202, 46, 20}, {231, 202, 46, 20}, {75, 237, 48, 36}};
constexpr int kNumberCount = int(sizeof kNumbers / sizeof kNumbers[0]);

}  // namespace

// The cases, called by the test below and by the HD stand's (hd_diff_sodsp_windows.cpp) with SoD_SP's hooks kept:
// `sodsp` then sets the case's options and the mode on both sides.
void ViewArmyBattleCases(const std::function<void(uint32_t activeStack)>& sodsp);
TEST(Diff_ViewArmyBattle) { ViewArmyBattleCases({}); }

void ViewArmyBattleCases(const std::function<void(uint32_t activeStack)>& sodsp) {
    scrstand::Screens sc;  // the image's texts and the screens' comparison
    if (!sc.Ok()) SKIP("GOG with game data only");
    AttackStand s;  // the image's combat manager
    if (!s.ok) SKIP("no game data");
    h3::Random rng;
    sc.st.ui.rng = &rng;
    screens::ScreenWorld& world = sc.world;
    std::vector<uint8_t> refGroups(0x40 * 2, 0);
    // spellint.def's frames: the stacks' spells past them are dropped (the image crashes drawing a frame its DEF
    // lacks; the battle puts only the spells that can act on a stack into the queue).
    int spellFrames = 0;
    if (h3::res::Def* icons = sc.st.ui.GetSprite("spellint.def")) {
        spellFrames = h3::ui::SpriteFrames(*icons, 0);
        sc.st.ui.Dispose(icons);
    }
    sc.st.Patch(vb::kInitiateSpell, uistand::Jump(vb::kInitiateSpell, reinterpret_cast<const void*>(&RecInitiateSpell)));
    int viaManager = 0;
    std::mt19937 r(0x5f3360);
    int bad = 0, cases = 0, refused = 0, quick = 0, dragons = 0, casts = 0, withSpells = 0, dialogs = 0;
    const int n = test::Cases(1600);
    for (int c = 0; c < n && bad < 8; ++c) {
        World w;
        w.town.assign(0x200, 0);
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        sc.game.mapKind = mapKind;
        b.currentActiveSide = int32_t(r() % 2);
        b.tacticsPhase = uint8_t(r() % 5 == 0);
        for (int k = 0; k < 2; ++k) {
            b.hasArmyGroup[size_t(k)] = true;
            b.angelicAlliance[size_t(k)] = uint8_t(r() % 3 == 0);
            for (int i = 0; i < 7; ++i) {
                const int pick = int(r() % 4);
                b.armyGroupTypes[size_t(k)][size_t(i)] = pick == 0   ? -1
                                                         : pick == 1 ? RealCreature(s, std::min(148, b.stacks[size_t(k)][size_t(i)].type))
                                                                     : RealCreature(s, int(r() % 145));
                b.armyGroupCounts[size_t(k)][size_t(i)] =
                    b.armyGroupTypes[size_t(k)][size_t(i)] == -1 ? 0 : 1 + int32_t(r() % 50);
            }
        }
        const StackRef ref = PickStack(r, b);
        if (ref.Null()) continue;
        BattleStack& stack = b.At(ref);
        {  // a creature with a sprite (no placeholder slot, no arrow tower: the window is not opened on those)
            int t = stack.type >= 149 || stack.type < 0 ? 148 : stack.type;
            t = RealCreature(s, t);
            if (t != stack.type) {
                stack.type = t;
                const uint32_t flags = stack.info.flags;
                stack.info = s.stats[size_t(t)];
                stack.info.flags = flags;
            }
        }
        if (r() % 4 == 0) {  // the Faerie Dragon
            stack.type = 134;
            stack.info = s.stats[134];
            stack.info.spellCharges = int32_t(r() % 3);
            stack.faerieDragonSpell = int32_t(r() % 70);
            ++dragons;
        }
        if (c % 6 == 5 && stack.type != 134) {
            // A shooter stronger hand to hand (Bloodlust without Precision): the higher attack of the two is shown, with
            // HD+ the shooting one (0x5f37ea .. 0x5f3800).
            constexpr int kArcher = 2;
            stack.type = kArcher;
            const uint32_t flags = stack.info.flags;
            stack.info = s.stats[size_t(kArcher)];
            stack.info.flags |= flags;
            stack.spellDuration[h3::combat::kSpellBloodlust] = 3, stack.bloodlust = 6;
            stack.spellDuration[h3::combat::kSpellPrecision] = stack.spellDuration[h3::combat::kSpellForgetfulness] = 0;
        }
        if (r() % 3 == 0) stack.morale = Between(r, -8, 8);
        if (r() % 3 == 0) stack.luck = Between(r, -8, 8);
        {
            std::vector<int32_t> kept;
            for (int32_t sp : stack.spellQueue)
                if (sp + 1 < spellFrames) kept.push_back(sp);
            if (r() % 4 == 0) kept.clear();
            stack.spellQueue = kept;
        }
        withSpells += !stack.spellQueue.empty();
        // The heroes without an owner: the owner's towns (the morale and luck bonuses of a Castle or Rampart with the
        // Grail) are the group window's and Diff_MoraleTexts' cases; here the image would read another game object.
        for (HeroState& h : w.heroes) h.owner = -1;
        // UI round 16, a stream of its own: one case in three the heroes have owners who hold no towns (both game
        // objects' player records without towns): the window's background in the controller's colour (GOG 0x5f3562).
        static std::mt19937 owners(0x16b0);
        if (owners() % 3 == 0) {
            sc.game.players = {};
            sc.game.playerTowns = {};
            for (HeroState& h : w.heroes) h.owner = int8_t(owners() % 8);
        }
        WriteWorld(s, w);
        std::memcpy(w.town.data() + 0x158, &b.field.townBuilt2, 8);
        for (int k = 0; k < 2; ++k) {
            uint8_t* g = refGroups.data() + 0x40 * k;
            for (int i = 0; i < 7; ++i) {
                Put32(g + 4 * i, uint32_t(b.armyGroupTypes[size_t(k)][size_t(i)]));
                Put32(g + 0x1c + 4 * i, uint32_t(b.armyGroupCounts[size_t(k)][size_t(i)]));
            }
            Put32(s.cm + vb::kCmArmyGroups + 4 * k, uint32_t(uintptr_t(g)));
        }
        Put32(s.cm + vb::kCmCurrentSide, uint32_t(b.currentActiveSide));
        std::mt19937 rs(uint32_t(c) * 2654435761u + 0x5f3c43u);  // the SoD_SP cases' own stream
        if (sodsp) {
            b.activeStack = rs() % 2 ? ref : PickStack(rs, b);
            sodsp(uint32_t(uintptr_t(s.Stack(b.activeStack.Null() ? ref : b.activeStack))));
            if (b.activeStack.Null()) b.activeStack = ref;
        }
        s.cm[vb::kCmPlacement] = b.tacticsPhase;
        const int local = int(r() % 8);
        sc.SetPlayers(local, local, local);
        sc.Reset(uint32_t(r()));

        const bool quickView = r() % 4 == 0;
        int wx = Between(r, 0, 502), wy = Between(r, 0, 289);
        // A third of the windows through the combat manager (combatManager::viewArmy and ViewBattleArmy): the window
        // placed by the stack's cell (refX - 149, refY - 140 clamped), and the cast button's initiateSpell (recorded)
        // with a move order becoming the creature's cast (1 -> 10). Their own stream.
        std::mt19937 rv(uint32_t(c) * 2654435761u + 0x468860u);
        const bool manager = stack.position >= 0 && stack.position < kHexCount && rv() % 3 == 0;
        g_initiateOrder = rv() % 2 ? 1 : 0;
        const int32_t refX = manager ? b.squareX[size_t(stack.position)] : 0;
        const int32_t refY = manager ? b.squareY[size_t(stack.position)] : 0;
        if (manager) {
            wx = std::min(std::max(refX - 149, 0), 502);
            wy = std::min(std::max(refY - 140, 0), 275);
            ++viaManager;
        }
        Message lost;
        lost.id = kMsgMouseMove;
        sc.Post(lost);
        for (int i = Between(r, 0, 14); i > 0; --i) {
            const Rect& t = kTargets[r() % kTargetCount];
            const int px = wx + t.x + Between(r, 0, t.w - 1), py = wy + t.y + Between(r, 0, t.h - 1);
            if (quickView || r() % 3) {
                Message m;
                m.codeX = m.mouseX = px;
                m.codeY = m.mouseY = py;
                m.id = kMsgMouseMove;
                sc.Post(m);
            } else {
                Click(sc, px, py, true);
            }
        }
        for (int i = sodsp ? int(rs() % 6) : 0; i > 0; --i) {
            const Rect& t = kNumbers[rs() % (kNumberCount - 1)];
            const int px = wx + t.x + Between(rs, 0, t.w - 1), py = wy + t.y + Between(rs, 0, t.h - 1);
            const int how = quickView ? 0 : int(rs() % 3);
            Message m;
            m.codeX = m.mouseX = px;
            m.codeY = m.mouseY = py;
            m.id = kMsgMouseMove;
            if (how == 0) sc.Post(m);
            else Click(sc, px, py, how == 1);
        }
        if (quickView) {
            Message m;
            m.id = kMsgRightUp;
            sc.Post(m);
        } else {
            const int castX = h3::mod::SodSpLoaded() ? 21 : 75;  // SoD_SP moves the button
            if (r() % 2) Click(sc, wx + castX + 10, wy + 237 + 10, false);  // the cast button (or the blurb)
            sc.escapeWhenDone = true;
        }
        const int hover = r() % 2 ? -1 : 200 + int(r() % 26);
        uistand::At<int32_t>(vb::kHoverLatch) = hover;
        world.viewArmyHover = hover;
        const uint32_t seed = uint32_t(r());
        ref::CallCdecl<void>(vb::kSrand, seed);
        rng.Seed(seed);
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        std::vector<uint8_t> window(0x100, 0);
        {
            Restore q(sc, vb::kQuickWait), d(sc, vb::kDtor), e(sc, vb::kDoModal);
            g_refInitiate.clear();
            if (manager) {
                ref::CallThis<void>(vb::kViewArmy, static_cast<void*>(s.cm), static_cast<void*>(s.Stack(ref)),
                                    int(quickView));
            } else {
                ref::CallThis<void*>(vb::kCtorArmy, static_cast<void*>(window.data()), static_cast<void*>(s.Stack(ref)),
                                     wx, wy, int(!quickView));
                if (quickView) {
                    void* wm = reinterpret_cast<void*>(uintptr_t(uistand::At<uint32_t>(vb::kWindowManager)));
                    ref::CallThis<void>(vb::kDoQuickView, wm, static_cast<void*>(window.data()));
                } else {
                    ref::CallThis<void>(vb::kDoModal, static_cast<void*>(window.data()));
                }
                ref::CallThis<void>(vb::kDtor, static_cast<void*>(window.data()));
            }
        }
        int32_t refReturn;
        std::memcpy(&refReturn, sc.st.refWm + 0x38, 4);
        uistand::g_clock = clock0;
        std::vector<std::string> myInitiate;
        {
            const CombatContext ctx = s.Context(b.field, mapKind);
            LuckMoraleWorld towns;  // the heroes have no owner: no towns are read
            towns.masks = &s.masks;
            towns.mapKind = mapKind;
            world.refused = false;
            if (manager) {
                // The caller's part (h3_game's CombatManager world): the cast button's initiateSpell, a move -> a cast.
                if (screens::ViewBattleArmy(world, b, ref, refX, refY, quickView, ctx, towns)) {
                    myInitiate.push_back(std::to_string(stack.faerieDragonSpell) + "/1");
                    b.nextAction = g_initiateOrder;
                    if (b.nextAction == 1) b.nextAction = 10;
                }
            } else {
                screens::ViewArmyWindow mine(world, b, ref, wx, wy, !quickView, ctx, towns);
                if (quickView)
                    sc.st.wm->DoQuickView(&mine);
                else
                    mine.RunModal();
            }
        }
        ++cases;
        quick += quickView;
        casts += !quickView && sc.st.wm->dialogReturn == screens::ViewArmyWindow::kOk;
        dialogs += int(sc.refDialogs.size());
        std::string d = sc.Compare();
        if (d.empty() && !quickView && refReturn != sc.st.wm->dialogReturn)
            d = "the dialog return " + std::to_string(refReturn) + " vs " + std::to_string(sc.st.wm->dialogReturn);
        if (d.empty() && uistand::At<int32_t>(vb::kHoverLatch) != world.viewArmyHover) d = "the hover latch";
        if (d.empty() && (g_refInitiate != myInitiate || int32_t(U32At(s.cm + vb::kCmNextAction)) != b.nextAction))
            d = "initiateSpell " + std::to_string(g_refInitiate.size()) + "/" + std::to_string(myInitiate.size()) +
                ", the order " + std::to_string(int32_t(U32At(s.cm + vb::kCmNextAction))) + "/" +
                std::to_string(b.nextAction);
        if (d.empty() && uistand::At<uint32_t>(vb::kTimers) != sc.st.ui.timers[0]) d = "the animation timer";
        if (d.empty() && !rngtrace::SameRng(vb::kRand, rng)) d = "the rand state";
        if (sc.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " (creature " + std::to_string(stack.type) +
                                               ", quick " + std::to_string(quickView) + "): " + d);
    }
    // uitest19, a crash probe (re/notes/crash_proof.md): a stack of type -2 (a hacked save) whose own traits are row -2
    // of akCreatureTypeTraits, as army::initialize copies it (the exe's data right below the table: readable). The
    // image's TViewArmyWindow(army, ...) formats the name with army::getName's "" (GOG 0x5f35db) and faults in the
    // portrait (the row's DEF name pointer is 0x2a); ours refuses the type.
    int probes = 0, probeFaults = 0, probeRefused = 0;
    for (int k = 0; k < 4 && probes < 2; ++k) {
        World w;
        w.town.assign(0x200, 0);
        RandomWorld(r, s, w);
        Battle& b = w.b;
        sc.game.mapKind = 2;
        Put32(s.Game() + ca::kMapKind, 2u);
        for (HeroState& h : w.heroes) h.owner = -1;
        const StackRef ref = PickStack(r, b);
        if (ref.Null()) continue;
        b.At(ref).type = -2;
        b.At(ref).spellQueue.clear();
        WriteWorld(s, w);
        const uint32_t row = uistand::At<uint32_t>(0x6747b0) - 2 * 0x74;
        std::memcpy(s.Stack(ref) + 0x74, reinterpret_cast<const void*>(uintptr_t(row)), 0x74);
        sc.SetPlayers(0, 0, 0);
        sc.Reset(uint32_t(r()));
        std::vector<uint8_t> window(0x100, 0);
        uint8_t* stackPtr = s.Stack(ref);
        const uint32_t fault = throwcatch::CallGuarded([&] {
            ref::CallThis<void*>(vb::kCtorArmy, static_cast<void*>(window.data()), static_cast<void*>(stackPtr), 0x77,
                                 0x14, 1);
        });
        const CombatContext ctx = s.Context(b.field, 2);
        LuckMoraleWorld towns;
        towns.masks = &s.masks;
        towns.mapKind = 2;
        world.refused = false;
        { screens::ViewArmyWindow mine(world, b, ref, 0x77, 0x14, true, ctx, towns); }
        ++probes;
        probeFaults += fault == 0xC0000005u;
        probeRefused += world.refused;
    }
    std::printf("  uitest19 crash probe: %d windows over a type -2 stack, %d faults in the image, %d refused by ours\n",
                probes, probeFaults, probeRefused);
    CHECK(probes > 0);
    CHECK_EQ(probeFaults, probes);
    CHECK_EQ(probeRefused, probes);
    sc.st.ui.rng = nullptr;
    Put32(s.cm + vb::kCmArmyGroups, 0);
    Put32(s.cm + vb::kCmArmyGroups + 4, 0);
    std::printf("  %d windows (%d not reproduced, %d quick, %d dragons, %d casts, %d with spells, %d through combatManager::viewArmy), %d message boxes\n",
                cases, refused, quick, dragons, casts, withSpells, viaManager, dialogs);
    CHECK(cases > 0 && casts > 0 && withSpells > 0 && withSpells < cases);
    CHECK_EQ(bad, 0);
}
