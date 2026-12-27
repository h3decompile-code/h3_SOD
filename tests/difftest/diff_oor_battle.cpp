// oor-battle (re/notes/oor-battle.md): the round 22 follow-ups - the combat window's creature panel and the battle
// results window over stacks of a creature type outside 0..150 (a hacked army's slot). Both windows read the stack's
// creature record the way army::initialize left it: akCreatureTypeTraits[type] (the panel's base attack and defense,
// through the pointer at 0x6747b0) and m_monInfo's name pointers (the results' name of a hero-less side's strongest
// stack) - for -596 the exe's row inside advmgr's DEF name tables (re/notes/uitest22-battle.md). The portraits index
// the DEFs' frame vectors: iconWidget::setIconFrame takes (type + 2) % 151 (C's remainder: negative for a negative
// type), the casualty icons take type + 2 unchanged; a frame outside 0..150 reads the heap before or after
// CSprite::s[0]->f (CSprite::Draw* GOG 0x47bcf0.. index it unchecked), memory no game state determines. Those portraits
// are set to frame 0 on both sides before the windows are drawn (ours draws nothing for such a frame), the rest is
// compared pixel for pixel.
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <string>

#include "difftest/cache_guard.h"
#include "difftest/combat_stand.h"
#include "difftest/screen_stand.h"
#include "difftest/ui_stand.h"
#include "h3/combat/battle.h"
#include "h3/game/hero_level.h"
#include "h3/ui/combat/combat_results.h"
#include "h3/ui/combat/combat_window.h"
#include "test.h"

using namespace h3::ui;
using h3::combat::Battle;
using h3::combat::BattleStack;
using h3::combat::StackRef;

namespace {

uint32_t U32(uint32_t va) { return *reinterpret_cast<const uint32_t*>(uintptr_t(va)); }
uint32_t U32(const void* p) { return U32(uint32_t(uintptr_t(p))); }
bool Readable(uint32_t va) {
    MEMORY_BASIC_INFORMATION m{};
    if (!VirtualQuery(reinterpret_cast<const void*>(uintptr_t(va)), &m, sizeof m)) return false;
    return m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD));
}
int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

namespace cw {  // GOG addresses
constexpr uint32_t kCtor = 0x4721d0, kDtor = 0x472900, kDrawWindow = 0x4732f0, kUpdateScreen = 0x602bd0;
constexpr uint32_t kCreatureUpdate = 0x46dc30, kCreatureShow = 0x46df00, kCreatureUnShow = 0x46df80;
constexpr uint32_t kGetWidget = 0x5feff0;
}  // namespace cw
namespace crw {  // GOG addresses
constexpr uint32_t kCtor = 0x4702d0, kDtor = 0x471a70, kHandler = 0x471b90, kCombatResult = 0x695014;
constexpr uint32_t kVideoDrawCurrentFrame = 0x597740;
}  // namespace crw
constexpr uint32_t kEngCombatManager = 0x699420, kEngQuick = 0x6987cc, kEngRetreated = 0x6985f3,
                   kEngSurrendered = 0x697794, kEngDialogDeadline = 0x6977d4, kEngCreatureTraits = 0x6747b0;
constexpr uint32_t kCmSize = 0x140ec;
constexpr size_t kHeroBytes = 0x492;
constexpr uint32_t kIconFrame = 0x34;  // iconWidget::m_frame (after widget's 0x30 bytes and m_sprite)

// The rows outside the table a battle can hold that ours serves (CreatureRowAt): -596 (advmgr's DEF name tables), the
// creature window's rows 150..181 and the static .data rows 555..603; -596 the most.
const int32_t kOutside[] = {-596, -596, -596, -596, 150, 151, 160, 181, 555, 556, 603};

// The image's creature table (our stacks' stats in the table).
std::vector<h3::combat::CreatureStats> ImageStats() {
    const uint8_t* ct = reinterpret_cast<const uint8_t*>(uintptr_t(U32(ref::Addr{kEngCreatureTraits, 0})));
    std::vector<h3::combat::CreatureStats> stats(h3::game::kCreatureCount);
    for (int i = 0; i < h3::game::kCreatureCount; ++i)
        h3::combat::StatsFromBytes(ct + size_t(i) * h3::combat::kCreatureStatsSize, stats[size_t(i)]);
    return stats;
}

// army::initialize's record of a type: the table's, else the exe's row (null: an unknown row).
std::optional<h3::combat::CreatureStats> RecordOf(const scrstand::Screens& s,
                                                  const std::vector<h3::combat::CreatureStats>& stats, int32_t type) {
    if (type >= 0 && size_t(type) < stats.size()) return stats[size_t(type)];
    const uint8_t* row = h3::game::CreatureRowAt(s.port.heroTables, type);
    if (!row) return std::nullopt;
    h3::combat::CreatureStats out;
    h3::combat::StatsFromBytes(row, out);
    return out;
}

void SetupField(Battle& b) {
    h3::combat::SetupAdjacency(b);
    b.field.cellSide.fill(-1);
    b.field.cellIndex.fill(-1);
    b.field.cellSecondHex.fill(-1);
}

}  // namespace

// Probe (H3_OOR_PROBE): what CSprite::Draw* would read for the portraits of -596 on the stand - TwCrPort.def's frame
// (-594) % 151, CPRSMALL.def's frame -594 - and whether it is a readable pointer.
TEST(Diff_OorBattle_Probe) {
    if (!std::getenv("H3_OOR_PROBE")) SKIP("H3_OOR_PROBE not set");
    uistand::Session ses;
    uistand::Stand& st = ses.st;
    if (!st.Ok()) SKIP("no game data");
    cacheguard::Guard guard(st.cache);
    for (const char* name : {"TwCrPort.def", "cprsmall.def"}) {
        const uint32_t sp = uint32_t(uintptr_t(ref::CallFast<void*>(ref::Addr{0x55c9c0, 0}, name)));
        const uint32_t s = U32(sp + 0x1c), seq = U32(s), n = U32(seq), f = U32(seq + 8);
        const int frame = std::strcmp(name, "TwCrPort.def") == 0 ? -594 % int(n) : -594;
        const uint32_t at = f + uint32_t(4 * frame);
        const uint32_t p = Readable(at) ? U32(at) : 0, vt0 = U32(U32(f));
        std::printf("  %s: sprite %08x seq %08x frames %u f %08x; f[%d] at %08x = %08x readable %d", name, sp, seq, n, f,
                    frame, at, p, int(Readable(p)));
        if (Readable(p)) std::printf(" vft %08x (a frame's vft %08x)", U32(p), vt0);
        std::printf("\n");
    }
    // TViewArmyWindow's backdrop: g_creatureBackgroundNames (GOG 0x68290c)[town + 1] with -596's town (a pointer).
    const uint32_t town = U32(0x65f5a8u), at = 0x68290cu + 4u * (town + 1u);
    std::printf("  -596's town %08x: g_creatureBackgroundNames[town + 1] at %08x readable %d\n", town, at,
                int(Readable(at)));
}

// The combat window's creature panels over a stack of a type outside the table: TCombatCreatureSubWindow::update GOG
// 0x46dc30 (the row's attack and defense in "%d(%d)", the stack's own damage, hit points, morale, luck, count and
// spells) and show, the image's against ours (CreaturePanelValuesOf, CombatCreatureSubWindow) on random stacks, both
// panel levels. The full-stat panel's portrait frame must be the same on both sides ((type + 2) % 151); a negative one
// is set to 0 before the show (the heap, see above). The screens and the blits must match.
TEST(Diff_OorBattle_CreaturePanel) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    const std::vector<h3::combat::CreatureStats> stats = ImageStats();
    cacheguard::Guard guard(s.st.cache);
    void* refSmall = uistand::Stand::RefGetFont("smalfont.fnt");
    s.st.SetGlobal(0x698a08, uint32_t(uintptr_t(refSmall)));
    std::vector<uint8_t> cm(kCmSize, 0);
    uint32_t* cmSlot = reinterpret_cast<uint32_t*>(uintptr_t(ref::Addr{kEngCombatManager, 0}));
    uint32_t* quickSlot = reinterpret_cast<uint32_t*>(uintptr_t(ref::Addr{kEngQuick, 0}));
    const uint32_t savedCm = *cmSlot, savedQuick = *quickSlot;
    *cmSlot = uint32_t(uintptr_t(cm.data()));
    *quickSlot = 0;
    std::mt19937 r(0x0596);
    int bad = 0, cases = 0, panels = 0, negative = 0;
    for (int c = 0; c < test::Cases(64) && bad < 8; ++c) {
        s.Reset(uint32_t(r()));
        Battle b;
        SetupField(b);
        b.field.hidden = false;
        b.playerIds = {int32_t(r() % 9) - 1, int32_t(r() % 9) - 1};
        b.currentActiveSide = int32_t(r() % 2);
        b.stackCount = {1, 1};
        const int oorSide = int(r() % 2);
        for (int side = 0; side < 2; ++side) {
            BattleStack& x = b.stacks[size_t(side)][0];
            x.type = side == oorSide ? kOutside[r() % (sizeof kOutside / sizeof kOutside[0])]
                                     : scrstand::RealCreature(s.port, int(r() % 145));
            x.info = RecordOf(s, stats, x.type).value_or(h3::combat::CreatureStats{});
            x.count = Between(r, 1, side == oorSide ? 300 : 3000);
            x.side = side;
            x.position = side ? 49 : 35;  // row 2, far apart (canShoot's neighbours: none)
            x.morale = Between(r, -5, 5);
            x.luck = Between(r, -5, 5);
            x.previousCount = r() % 4 ? -1 : Between(r, 0, 99);
            for (int k = int(r() % 5); k > 0; --k) x.spellQueue.push_back(int32_t(r() % 81));
        }
        std::fill(cm.begin(), cm.end(), uint8_t(0));
        combat_stand::SerializeBattle(b, cm.data(), uint32_t(uintptr_t(cm.data())));
        for (int side = 0; side < 2; ++side) {
            uint8_t* e = cm.data() + h3::combat::kStacksOffset + size_t(side) * 21 * h3::combat::kBattleStackSize;
            std::memset(e + h3::combat::kSpellQueueOffset, 0, h3::combat::kSpellQueueSize);
            for (int32_t id : b.stacks[size_t(side)][0].spellQueue)
                ref::CallThis<void>(ref::Addr{0x43c810, 0}, static_cast<void*>(e + h3::combat::kSpellQueueOffset), &id);
        }
        combat_stand::Put32(cm.data() + 0x13300, 1);  // shown
        CombatWindowWorld world;
        world.texts = &s.port.db.texts;
        world.panelPlayer = b.playerIds[size_t(b.currentActiveSide)];
        world.localPlayer = *reinterpret_cast<int32_t*>(uintptr_t(scrstand::g::kLocalGamePos));
        std::vector<uint8_t> rw(0x100, 0);
        ref::CallThis<void*>(cw::kCtor, rw.data(), 0u);
        ref::CallThis<void>(cw::kDrawWindow, rw.data(), 1u, kAllWidgetsLow, kAllWidgetsHigh);
        ref::CallThis<void>(cw::kUpdateScreen, static_cast<void*>(s.st.refWm), 0, 0, 800, 600);
        auto mine = std::make_unique<CombatWindow>(s.st.ui, world, false);
        mine->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        s.st.wm->UpdateScreen();
        std::string d = s.Compare();
        h3::combat::CombatContext ctx;
        ctx.field = &b.field;
        ctx.tables = &s.port.heroTables;
        ctx.creatures = &stats;
        ctx.spells = &s.port.db.spells;
        ctx.constants = &s.port.combatConstants;
        ctx.attack = &s.port.attackConstants;
        ctx.mapKind = 2;
        std::string what;
        for (int step = 0; d.empty() && step < 4; ++step) {
            const int side = step % 2 == 0 ? oorSide : int(r() % 2);
            const int panel = (r() % 3 ? 0 : 2) + side;  // the full-stat panels the most
            uint8_t* refPanel = reinterpret_cast<uint8_t*>(uintptr_t(U32(rw.data() + 0x7c + 4 * panel)));
            const uint8_t* refStack =
                cm.data() + h3::combat::kStacksOffset + size_t(side) * 21 * h3::combat::kBattleStackSize;
            const std::optional<CreaturePanelValues> v =
                CreaturePanelValuesOf(b, StackRef{int8_t(side), 0}, -1, world.localPlayer, ctx);
            what += " panel" + std::to_string(panel) + " type " + std::to_string(b.stacks[size_t(side)][0].type);
            if (!v) {
                d = "refused";
                break;
            }
            ref::CallThis<void>(cw::kCreatureUpdate, refPanel, refStack, nullptr);
            CombatCreatureSubWindow& my = *mine->creaturePanels[panel];
            my.Update(*v);
            if (IconWidget* portrait = my.Portrait()) {
                const uint32_t refIcon = U32(refPanel + 0x38);
                const int32_t refFrame = int32_t(U32(refIcon + kIconFrame));
                if (refFrame != portrait->frame) {
                    d = "portrait frame " + std::to_string(refFrame) + " vs " + std::to_string(portrait->frame);
                    break;
                }
                if (refFrame < 0) {  // before the frame vector: the heap
                    ++negative;
                    *reinterpret_cast<int32_t*>(uintptr_t(refIcon + kIconFrame)) = 0;
                    portrait->frame = 0;
                }
            }
            ref::CallThis<void>(cw::kCreatureShow, refPanel);
            my.Show();
            ++panels;
            d = s.Compare();
            if (d.empty() && r() % 2) {
                ref::CallThis<void>(cw::kCreatureUnShow, refPanel);
                my.UnShow();
                d = s.Compare();
            }
        }
        mine.reset();
        ref::CallThis<void>(cw::kDtor, rw.data());
        ++cases;
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d + " after" + what);
    }
    {  // the font reference taken for g_smallFont
        const uint32_t vtable = U32(refSmall);
        ref::CallThis<void>(U32(vtable + 4), refSmall);
    }
    *cmSlot = savedCm;
    *quickSlot = savedQuick;
    std::printf("  %d windows, %d panels shown (%d portraits before the frame vector set to 0)\n", cases, panels, negative);
    CHECK(panels > 0 && negative > 0);
    CHECK_EQ(bad, 0);
}

// The battle results window over stacks of types outside the table: TCombatResultsWindow::TCombatResultsWindow GOG
// 0x4702d0 names a hero-less side by its strongest stack's m_monInfo name pointers ("ah06_.def" / "ah05_.def" for -596)
// with its portrait (TwCrPort.def, setIconFrame(type + 2)); the casualties of such stacks are left out (CPRSMALL.def's
// frame type + 2 is past or before the frame vector for every such type: the heap). Random stacks, one or both sides
// without a hero; the window opened, drawn and closed with OK. The screens, the blits and g_combatResult must match.
TEST(Diff_OorBattle_Results) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    const std::vector<h3::combat::CreatureStats> stats = ImageStats();
    cacheguard::Guard guard(s.st.cache);
    std::vector<uint8_t> cm(kCmSize, 0);
    uint32_t* cmSlot = reinterpret_cast<uint32_t*>(uintptr_t(ref::Addr{kEngCombatManager, 0}));
    uint8_t* retreatedG = reinterpret_cast<uint8_t*>(uintptr_t(ref::Addr{kEngRetreated, 0}));
    uint8_t* surrenderedG = reinterpret_cast<uint8_t*>(uintptr_t(ref::Addr{kEngSurrendered, 0}));
    uint32_t* deadlineG = reinterpret_cast<uint32_t*>(uintptr_t(ref::Addr{kEngDialogDeadline, 0}));
    int32_t* resultG = reinterpret_cast<int32_t*>(uintptr_t(crw::kCombatResult));
    const uint32_t savedCm = *cmSlot;
    const uint8_t savedRetreated = *retreatedG, savedSurrendered = *surrenderedG;
    *cmSlot = uint32_t(uintptr_t(cm.data()));
    s.UseHandlers(crw::kHandler, CombatResultsWindow::ResultsHandler);
    s.st.Patch(crw::kVideoDrawCurrentFrame, {0xC3});  // no video plays on the stand
    std::mt19937 r(0x596e5);
    int bad = 0, cases = 0, refused = 0, named = 0, named596 = 0, negative = 0;
    for (int c = 0; c < test::Cases(64) && bad < 8; ++c) {
        s.Reset(uint32_t(r()));
        const int local = int(r() % 8);
        s.SetPlayers(local, local, local);
        Battle b;
        SetupField(b);
        bool hasOor[2] = {};
        for (int side = 0; side < 2; ++side) {
            const int n = Between(r, 1, 20);
            b.stackCount[size_t(side)] = n;
            for (int i = 0; i < 20; ++i) {
                BattleStack& x = b.stacks[size_t(side)][size_t(i)];
                x.side = side;
                x.position = -1;
                if (i >= n || r() % 7 == 0) {
                    x.type = -1;
                    continue;
                }
                const bool outside = r() % 3 == 0;
                x.type = outside ? kOutside[r() % (sizeof kOutside / sizeof kOutside[0])]
                                 : scrstand::RealCreature(s.port, int(r() % 145));
                hasOor[side] = hasOor[side] || outside;
                x.info = RecordOf(s, stats, x.type).value_or(h3::combat::CreatureStats{});
                if (r() % 8 == 0) x.info.aiValue = 0;
                x.startCount = Between(r, 1, outside ? 300 : 3000);
                const int k = int(r() % 4);
                x.count = k == 0 ? x.startCount : k == 1 ? 0 : Between(r, 0, x.startCount);
                if (outside) x.count = x.startCount;  // no casualty icon (CPRSMALL's frame: the heap)
            }
        }
        std::fill(cm.begin(), cm.end(), uint8_t(0));
        combat_stand::SerializeBattle(b, cm.data(), uint32_t(uintptr_t(cm.data())));
        std::vector<uint8_t> refHeroes[2];
        h3::game::HeroState heroes[2];
        const h3::game::HeroState* hp[2] = {};
        for (int side = 0; side < 2; ++side) {
            if (hasOor[side] ? r() % 4 != 0 : r() % 2 != 0) continue;  // a side with such a stack mostly hero-less
            h3::game::HeroState& h = heroes[side];
            const h3::game::HeroState& from = s.game.heroes[r() % s.game.heroes.size()];
            std::memcpy(h.name, from.name, sizeof h.name);
            h.picture = uint8_t(r() % s.port.db.heroes.size());
            refHeroes[side].assign(kHeroBytes, 0);
            std::memcpy(refHeroes[side].data() + 0x23, h.name, sizeof h.name);
            refHeroes[side][0x34] = h.picture;
            hp[side] = &h;
        }
        CombatResultsInputs in;
        in.attacker = hp[0];
        in.defender = hp[1];
        in.winningSide = Between(r, -1, 1);
        in.mySide = r() % 2 ? in.winningSide : (in.winningSide == -1 ? 2 : 1 - in.winningSide);
        in.isSiege = r() % 3 == 0;
        in.experience = r() % 4 ? Between(r, 0, 20000) : 0;
        in.surrendered = r() % 4 == 0;
        in.retreated = r() % 4 == 0;
        in.localPlayer = local;
        in.battle = &b;
        in.db = &s.port.db;
        in.tables = &s.port.heroTables;
        in.videoOpen = [&s](int32_t id) { s.host.VideoOpen(id, 272, 89, 0, 0, 1, 1, 1); };
        in.videoClose = [&s] { s.host.VideoClose(); };
        *retreatedG = uint8_t(in.retreated);
        *surrenderedG = uint8_t(in.surrendered);
        *deadlineG = 0;
        *resultG = -1;
        {  // Ours decides first: a name pointer the exe does not map faults in the image's text copy (not run there).
            CombatResultsInputs dry = in;
            dry.videoOpen = nullptr;
            dry.videoClose = nullptr;
            if (CombatResultsWindow(s.st.ui, dry).refused) {
                ++refused;
                continue;
            }
        }
        std::vector<uint8_t> rw(0x100, 0);
        ref::CallThis<void*>(crw::kCtor, rw.data(), hp[0] ? static_cast<void*>(refHeroes[0].data()) : nullptr,
                             hp[1] ? static_cast<void*>(refHeroes[1].data()) : nullptr, in.mySide, in.winningSide,
                             uint32_t(in.isSiege), in.experience);
        const int32_t refResult = *resultG;
        auto mine = std::make_unique<CombatResultsWindow>(s.st.ui, in);
        std::string d;
        if (mine->refused) {
            ++refused;
        } else {
            if (refResult != mine->combatResult)
                d = "g_combatResult " + std::to_string(refResult) + " vs " + std::to_string(mine->combatResult);
            // The hero-less sides' names and portraits.
            for (int side = 0; side < 2 && d.empty(); ++side) {
                if (hp[side]) continue;
                const int nameId = side ? CombatResultsWindow::kDefenderName : CombatResultsWindow::kAttackerName;
                const int portraitId = side ? CombatResultsWindow::kDefenderPortrait : CombatResultsWindow::kAttackerPortrait;
                void* refPortrait = ref::CallThis<void*>(cw::kGetWidget, rw.data(), portraitId);
                auto* myPortrait = dynamic_cast<IconWidget*>(mine->GetWidget(portraitId));
                (void)nameId;
                if (!refPortrait || !myPortrait) {
                    d = "portrait widget";
                    break;
                }
                int32_t& refFrame = *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(refPortrait) + kIconFrame);
                if (refFrame != myPortrait->frame) {
                    d = "portrait frame " + std::to_string(refFrame) + " vs " + std::to_string(myPortrait->frame);
                    break;
                }
                if (refFrame < 0) {  // before the frame vector: the heap
                    ++negative;
                    refFrame = 0;
                    myPortrait->frame = 0;
                }
                // The strongest stack's type (the window's own pick, repeated): out of the table means a row name.
                int32_t amount = 0, slot = 0;
                for (int i = 0; i < 20; ++i) {
                    const BattleStack& x = b.stacks[size_t(side)][size_t(i)];
                    if (x.type == -1 || x.type == 149) continue;
                    if (x.info.aiValue > amount) amount = x.info.aiValue, slot = i;
                }
                const int32_t type = b.stacks[size_t(side)][size_t(slot)].type;
                named += type < 0 || type > 149;
                named596 += type == -596;
            }
            s.escapeWhenDone = true;
            const uint32_t clock0 = uistand::g_clock;
            const int refCalls = s.RunRef(rw.data(), 400);
            uistand::g_clock = clock0;
            const int myCalls = s.RunMine(*mine, 400);
            if (d.empty()) d = s.Compare();
            if (d.empty() && (refCalls >= 400) != (myCalls >= 400)) d = "the dialog's end";
        }
        mine.reset();
        ref::CallThis<void>(crw::kDtor, rw.data());
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    s.UseHandlers(0, nullptr);
    s.escapeWhenDone = false;
    *cmSlot = savedCm;
    *retreatedG = savedRetreated;
    *surrenderedG = savedSurrendered;
    *deadlineG = 0;
    std::printf("  %d windows (%d refused: a name pointer the exe does not map); hero-less sides named by a row outside "
                "the table %d (-596 %d), portraits before the frame vector set to 0: %d\n",
                cases, refused, named, named596, negative);
    CHECK(named596 > 0 && negative > 0);
    CHECK_EQ(bad, 0);
}

// diff_combat_start.cpp's battle start and loop (Diff_CombatStart) with its oor stream instead of the random battles:
// cursed ground under the battle (the cell's drawn template 0x15), one to three group slots of a type outside the table
// (-596 the most; 1..300 troops), the hidden battle opened and run to doVictory; the combat manager, the heroes, the
// globals and the RNG compared after every step. Here, among the last tests: the image's battles with such stacks leave
// its heap in a state the object visits' tests later read differently (seen as Diff_ObjectVisits mismatches when the
// stream ran inside Diff_CombatStart; no heap check finds a corruption - re/notes/oor-battle.md).
void CombatStartRun(int mode);
TEST(Diff_OorBattle_HiddenBattles) { CombatStartRun(1); }
// oor-close-siege: hidden battles at a town whose type byte is outside 0..8 (diff_combat_start.cpp, mode 2).
TEST(Diff_OorSiege_HiddenBattles) { CombatStartRun(2); }
