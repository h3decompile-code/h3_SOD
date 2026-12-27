// The combat screen's drawing primitives called directly (Diff_CombatScreen_Primitives): see combat_ui2.h. Each battle
// of ScreenTest's mode 9 runs, after the background, a few calls of the image's function and ours with the same
// arguments, the RNG seeded alike and the clock started alike; the RNG, the clock and the blits are compared after each
// call, the screen and the saved battlefields by the caller at the end of the battle.
//
// doBolt GOG 0x5a5c20: the game calls it from two places only, both with splitFrequency 0 (asm at 0x43f5be: the
// shooters' rays, thickness 5 -> 4, colours 0x12e / 0x130 / 0, no wander, handleResets 1; at 0x5a64ef: Chain
// Lightning, thickness 9 -> 2, colour 0x131, wander 10..80, handleResets 0). The forks, the spectrum colours and the
// clamps of addBolt are the function's own arms; the test calls it over every argument the function takes (within the
// colour tables' rows: a span wider than the table reads past it in the original and is not generated) so that the
// port is checked on each arm, not only on the two callers' constants.
#include "difftest/throw_catch.h"
#include "difftest/combat_ui2.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "h3/combat/cast_spell.h"
#include "h3/ui/combat/combat_screen.h"
#include "h3/ui/combat/combat_view.h"
#include "h3/ui/sprite.h"
#include "test.h"

using namespace combat_stand;
using namespace h3::combat;

namespace combat_ui2 {

namespace {

namespace cu {  // GOG addresses
constexpr uistand::GogAddr kDoBolt = 0x5a5c20;  // thiscall, 17 arguments (handleResets .. flashLighten)
// thiscall (attacker name, attackerQty, damage, army* defender, deaths)
constexpr uistand::GogAddr kDamageMessage = 0x469a90;
constexpr uistand::GogAddr kShowSpellMessage = 0x5a8950;  // thiscall (isMonsterSpell, spell, army* target)
constexpr uistand::GogAddr kShowMassSpell = 0x5a67c0;     // thiscall (bool (&effected)[2][20], effect, showWince)
constexpr uint32_t kEffected = 0x547c;            // combatManager::m_effected[2][20]
constexpr uistand::GogAddr kResetLimitCreature = 0x493710;  // thiscall ()
constexpr uistand::GogAddr kComputeMaxExtent = 0x495bf0;    // thiscall ()
constexpr uistand::GogAddr kDrawFrame = 0x494440;           // thiscall (update, limitCreatureEffect, limitDraw, delay, ?, ?)
constexpr uint32_t kExtent = 0x13d38;               // combatManager::m_extent (min x, min y, max x, max y)
constexpr uistand::GogAddr kDrawObstacle = 0x495730;        // thiscall (hexcell&)
constexpr uint32_t kSaveBiggest = 0x13d2c, kLimitToExtent = 0x13d30, kComputeOnly = 0x13d34;
constexpr uistand::GogAddr kCombatMessage = 0x472e90;  // TCombatWindow::combatMessage (text, keep, priority): recorded
constexpr uistand::GogAddr kGame = 0x6994e8, kRemoteOn = 0x69954c;
constexpr uint32_t kTutorial = 0x1f69d, kPlayers = 0x20ad0, kPlayerSize = 0x168, kPlayerQuick = 0xe4;
constexpr uint32_t kNotAi = 0x54a4, kOwners = 0x54a8;  // combatManager: the sides' human flags, their players
}  // namespace cu

struct Totals {
    int cases = 0, bolts = 0, resets = 0, hidden = 0, forked = 0, refused = 0;
    int boltLoops = 0;  // doBolt calls stopped by the hang guard (the original loops)
    int damage = 0, damageQuick = 0, damageNetwork = 0, deaths = 0, wipedOut = 0, noDefender = 0;
    int spellMessages = 0, spellByCaster[3] = {}, spellNoTarget = 0, spellOutOfRange = 0, spellRefused = 0;
    int mass = 0, massWince = 0, massDying = 0, massRefused = 0;
    int extents = 0, extentFrames = 0, extentHeroes = 0, extentArchers = 0, extentRefused = 0;
    int obstacles = 0, obstaclesDrawn = 0;
} g_t;

std::vector<std::string> g_log;
void __fastcall LogCombatMessage(void*, void*, const char* text, int, int) { g_log.push_back(text ? text : ""); }

// The image's entry jumps to a thunk while the object lives.
class EntryJump {
public:
    EntryJump(uint32_t at, const void* thunk) : at_(reinterpret_cast<uint8_t*>(uintptr_t(at))) {
        std::memcpy(saved_, at_, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(thunk) - (uintptr_t(at_) + 5));
        at_[0] = 0xE9;
        std::memcpy(at_ + 1, &rel, 4);
    }
    ~EntryJump() { std::memcpy(at_, saved_, 5); }
    EntryJump(const EntryJump&) = delete;
    EntryJump& operator=(const EntryJump&) = delete;

private:
    uint8_t* at_;
    uint8_t saved_[5] = {};
};

// combatManager::damageMessage GOG 0x469a90 called directly (uitest10): the attackers' name and count, the damage, a
// defender (none, any stack, a war machine: the "wiped out" line) and its deaths, under isQuickCombat's arms - the
// quick combat option and a network battle of two humans with each player's quick-combat flag (+0xe4). Ours:
// CombatView::DamageMessage when IsHiddenBattle of the same inputs is false (its callers' Shown()).
void DamageMessages(combat_input::Case& c) {
    Battle& b = c.w.b;
    std::mt19937& r = c.r;
    uint8_t* game = *reinterpret_cast<uint8_t**>(uintptr_t(cu::kGame));
    if (!game) return;
    const EntryJump log(cu::kCombatMessage, reinterpret_cast<const void*>(&LogCombatMessage));
    int32_t& imageQuick = *At<int32_t>(ca::kQuickCombat);
    int32_t& remoteOn = *reinterpret_cast<int32_t*>(uintptr_t(cu::kRemoteOn));
    const int32_t savedQuick = imageQuick, savedRemote = remoteOn;
    uint8_t savedNotAi[2];
    std::memcpy(savedNotAi, c.cm + cu::kNotAi, 2);
    const uint8_t savedTutorial = game[cu::kTutorial];
    int32_t owners[2];
    std::memcpy(owners, c.cm + cu::kOwners, 8);
    const bool ownersOk = owners[0] >= 0 && owners[0] < 8 && owners[1] >= 0 && owners[1] < 8;
    int32_t savedFlags[2] = {};
    if (ownersOk)
        for (int k = 0; k < 2; ++k)
            std::memcpy(&savedFlags[k], game + cu::kPlayers + uint32_t(owners[k]) * cu::kPlayerSize + cu::kPlayerQuick, 4);
    std::vector<StackRef> machines;
    for (int sd = 0; sd < 2; ++sd)
        for (int32_t i = 0; i < b.stackCount[size_t(sd)]; ++i)
            if (b.stacks[size_t(sd)][size_t(i)].info.flags & kSiegeWeapon)
                machines.push_back(StackRef{int8_t(sd), int8_t(i)});
    h3::ui::CombatView view(c.scr, b, c.s.db);
    std::vector<std::string> ours;
    view.message = [&](const std::string& text, bool, bool) { ours.push_back(text); };
    for (int k = 0; k < 4; ++k) {
        static const char* const kNames[] = {"Pikemen", "Ogre Mage", "", "Gold Dragons", "x"};
        const std::string attacker = kNames[r() % 5];
        const int32_t qty = r() % 3 ? 1 + int32_t(r() % 3 == 0 ? r() % 500 : 0) : int32_t(r() % 3);
        const int32_t damage = int32_t(r() % 3000);
        StackRef defender{};
        const int pick = int(r() % 4);
        if (pick == 1 && !machines.empty()) defender = machines[r() % machines.size()];
        else if (pick >= 2) defender = PickStack(r, b);
        const int32_t deaths = r() % 3 == 0 ? 0 : r() % 2 ? 1 : int32_t(r() % 60);
        h3::combat::HiddenBattleInput in;
        in.quickCombat = r() % 4 == 0;
        const bool network = ownersOk && r() % 3 == 0;
        in.network = network;
        for (int q = 0; q < 2; ++q) {
            in.notAi[q] = network ? uint8_t(r() % 4 != 0) : savedNotAi[q];
            in.playerFlag[q] = network ? int32_t(r() % 2) : savedFlags[q];
        }
        in.tutorial = savedTutorial;
        imageQuick = in.quickCombat;
        remoteOn = in.network;
        std::memcpy(c.cm + cu::kNotAi, in.notAi, 2);
        if (network)
            for (int q = 0; q < 2; ++q)
                std::memcpy(game + cu::kPlayers + uint32_t(owners[q]) * cu::kPlayerSize + cu::kPlayerQuick,
                            &in.playerFlag[q], 4);
        // (both sides may belong to one player: the flags as the image reads them)
        if (network)
            for (int q = 0; q < 2; ++q)
                std::memcpy(&in.playerFlag[q], game + cu::kPlayers + uint32_t(owners[q]) * cu::kPlayerSize + cu::kPlayerQuick, 4);
        const bool hidden = h3::combat::IsHiddenBattle(in);
        g_log.clear();
        ours.clear();
        ref::CallThis<void>(cu::kDamageMessage, Vp(c.cm), attacker.c_str(), qty, damage,
                            defender.Null() ? nullptr : Vp(c.s.Stack(defender)), deaths);
        if (!hidden) view.DamageMessage(attacker, qty, damage, defender, deaths);
        ++g_t.damage;
        g_t.damageQuick += hidden;
        g_t.damageNetwork += network;
        g_t.deaths += deaths > 0 && !hidden;
        g_t.noDefender += defender.Null() && deaths > 0 && !hidden;
        g_t.wipedOut += !defender.Null() && deaths > 0 && !hidden && (b.At(defender).info.flags & kSiegeWeapon) != 0;
        std::string d;
        if (g_log != ours) {
            d = " log " + std::to_string(g_log.size()) + "/" + std::to_string(ours.size());
            if (!g_log.empty()) d += " [" + g_log[0] + "]";
            if (!ours.empty()) d += " [" + ours[0] + "]";
        }
        c.state.Check(d.empty(), "damageMessage:" + d + " case " + std::to_string(c.it) + " qty " + std::to_string(qty) +
                                     " deaths " + std::to_string(deaths) + (network ? " network" : "") +
                                     (hidden ? " hidden" : ""));
    }
    imageQuick = savedQuick;
    remoteOn = savedRemote;
    std::memcpy(c.cm + cu::kNotAi, savedNotAi, 2);
    if (ownersOk)
        for (int q = 0; q < 2; ++q)
            std::memcpy(game + cu::kPlayers + uint32_t(owners[q]) * cu::kPlayerSize + cu::kPlayerQuick, &savedFlags[q], 4);
}

// combatManager::showSpellMessage GOG 0x5a8950 called directly (uitest11): every caster kind (a hero, a creature, an
// artifact) with every spell of the table, a random stack or none as the target (a creature's curses and the hero's
// cast need what the original reads: a target, the side's hero - ours refuses those and the image is not run), now and
// then a target of a type outside 0..150 (a hacked map's stack: getName's "" arm). Ours: combat::ShowSpellMessageOf
// through the view's log.
void SpellMessages(combat_input::Case& c) {
    Battle& b = c.w.b;
    std::mt19937 r(uint32_t(c.it) * 2654435761u + 0x5a8950u);
    const EntryJump log(cu::kCombatMessage, reinterpret_cast<const void*>(&LogCombatMessage));
    h3::ui::CombatView view(c.scr, b, c.s.db);
    std::vector<std::string> ours;
    view.message = [&](const std::string& text, bool, bool) { ours.push_back(text); };
    h3::combat::BattleView* viewWas = b.view;
    b.view = &view;
    const CombatContext ctx = c.s.Context(b.field, c.mapKind);
    static const int32_t kCurses[] = {0x4b, 0x49, 0x4e, 0x3e, 0x2a, 0x46, 0x48, 0x47, 0x4a};
    static const int32_t kOutOfRange[] = {-1, -2, -149, 151, 152, 200, 1000, 0x7fff, -0x8000};
    for (int k = 0; k < 6; ++k) {
        const int32_t kind = int32_t(r() % 3);
        int32_t spell = int32_t(r() % uint32_t(std::min<size_t>(c.s.db.spells.size(), 81)));
        if (kind == 1 && r() % 2) spell = kCurses[r() % 9];
        StackRef target{};
        if (r() % 5) target = PickStack(r, b);
        // A hero's line reads m_name to its NUL: the stand's random heroes may fill all 13 bytes (the original then
        // reads the next fields; ours stops at the field's end) - only terminated names.
        const int32_t side = b.currentActiveSide;
        if (kind == 0 && side >= 0 && side < 2 && b.field.heroes[size_t(side)] &&
            strnlen(b.field.heroes[size_t(side)]->name, sizeof b.field.heroes[size_t(side)]->name) ==
                sizeof b.field.heroes[size_t(side)]->name)
            continue;
        int32_t typeWas = 0;
        const bool oor = !target.Null() && r() % 4 == 0;
        if (oor) {
            typeWas = b.At(target).type;
            b.At(target).type = kOutOfRange[r() % 9];
            Put32(c.s.Stack(target) + 0x34, uint32_t(b.At(target).type));
        }
        g_log.clear();
        ours.clear();
        const bool ok = h3::combat::ShowSpellMessageOf(b, h3::combat::Caster(kind), spell, target, ctx);
        if (ok)
            ref::CallThis<void>(cu::kShowSpellMessage, Vp(c.cm), kind, spell,
                                target.Null() ? nullptr : Vp(c.s.Stack(target)));
        if (oor) {
            b.At(target).type = typeWas;
            Put32(c.s.Stack(target) + 0x34, uint32_t(typeWas));
        }
        if (!ok) {
            ++g_t.spellRefused;
            continue;
        }
        ++g_t.spellMessages;
        ++g_t.spellByCaster[kind];
        g_t.spellNoTarget += target.Null();
        g_t.spellOutOfRange += oor;
        std::string d;
        if (g_log != ours) {
            d = " log " + std::to_string(g_log.size()) + "/" + std::to_string(ours.size());
            if (!g_log.empty()) d += " [" + g_log[0] + "]";
            if (!ours.empty()) d += " [" + ours[0] + "]";
        }
        c.state.Check(d.empty(), "showSpellMessage:" + d + " case " + std::to_string(c.it) + " caster " +
                                     std::to_string(kind) + " spell " + std::to_string(spell) +
                                     (target.Null() ? " no target" : "") + (oor ? " out of range" : ""));
    }
    b.view = viewWas;
}

// combatManager::showMassSpell GOG 0x5a67c0 called directly (uitest11): the effects its callers pass (Death Ripple,
// Destroy Undead, the mass Dispel and Cure, Berserk's), random marked stacks, the winces asked or not, now and then a
// marked stack without creatures (its death sequence, processDeath; not a war machine: its artifact is the hero's).
// The frames against the stacks' wince and death sequences (whichever is longest), the RNG (checkRebirth), the clock,
// the blits, the screen and the whole battle compared. Ours: combat::ShowMassSpellOf.
void MassSpells(combat_input::Case& c) {
    Battle& b = c.w.b;
    std::mt19937 r(uint32_t(c.it) * 2246822519u + 0x5a67c0u);
    if (r() % 2) return;
    // The stand's sprites: a stack without its DEF is not marked (the original reads m_stdIcon unchecked); a DEF
    // without the wince or death sequence is (GetNumFrames' 0 arms).
    auto drawable = [&](int side, int32_t i) { return c.scr.stackSprites[size_t(side)][size_t(i)] != nullptr; };
    // The callers' effects (Death Ripple, Destroy Undead, Dispel, Cure: 15 frames; Berserk's), and now and then any
    // effect of the table (the shorter ones: a wince or death sequence longer than the effect) or none (-1: no
    // sprite; the original's playImmEffect then reads g_spellEffectTraits[-1], the stand's immersion does nothing).
    static const int32_t kSpells[] = {24, 25, 35, 37};
    int32_t effect = 35;  // eSpellEffectBerserk
    const uint32_t pick = r() % 8;
    if (pick < 4 && size_t(kSpells[pick]) < c.s.db.spells.size()) effect = c.s.db.spells[size_t(kSpells[pick])].animation;
    else if (pick < 7) {
        const int32_t e = int32_t(r() % 83);  // (an effect without a DEF name: the image's GetSprite("") fails)
        if (!c.scr.data.tables->spellEffects[size_t(e)].sprite.empty()) effect = e;
    }
    else if (r() % 2) effect = -1;
    const bool wince = r() % 3 != 0;
    std::vector<std::pair<StackRef, int32_t>> counts;
    b.massSpellTarget.fill(0);
    std::memset(c.cm + cu::kEffected, 0, 40);
    bool dying = false;
    for (int side = 0; side < 2; ++side)
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            BattleStack& st = b.stacks[size_t(side)][size_t(i)];
            if (r() % 2 || st.count <= 0 || !drawable(side, i)) continue;
            b.massSpellTarget[size_t(side) * 20 + size_t(i)] = 1;
            c.cm[cu::kEffected + size_t(side) * 20 + size_t(i)] = 1;
            if (wince && r() % 4 == 0 && !(st.info.flags & kSiegeWeapon)) {
                counts.emplace_back(StackRef{int8_t(side), int8_t(i)}, st.count);
                st.count = 0;
                Put32(c.s.Stack(side, i) + 0x4c, 0);
                dying = true;
            }
        }
    const std::vector<uint8_t> before = Snapshot(c.s);
    const uint32_t seed = r();
    uistand::g_clock += uint32_t(r() % 160);
    const uint32_t c0 = uistand::g_clock;
    const size_t refBlits0 = c.st.refBlits.size(), myBlits0 = c.st.host.blits.size();
    // Ours first: a refusal leaves a partial state (the case ends, the image is not run).
    h3::Random rng;
    rng.Seed(seed);
    h3::ui::CombatView view(c.scr, b, c.s.db);
    h3::combat::BattleView* viewWas = b.view;
    b.view = &view;
    const CombatContext ctx = c.s.Context(b.field, c.mapKind);
    std::array<h3::game::HeroState*, 2> heroes = {c.w.hasHero[0] ? &c.w.heroes[0] : nullptr,
                                                  c.w.hasHero[1] ? &c.w.heroes[1] : nullptr};
    const bool ok = h3::combat::ShowMassSpellOf(b, effect, wince, heroes, ctx, rng);
    b.view = viewWas;
    const std::string what = " showMassSpell effect " + std::to_string(effect) + (wince ? " wince" : "") +
                             (dying ? " dying" : "");
    c.what += what;
    if (!ok) {
        ++g_t.massRefused;
        if (!c.scr.refused++) c.scr.refusedAt = __LINE__;
        return;
    }
    const uint32_t cMine = uistand::g_clock;
    uistand::g_clock = c0;
    ref::CallCdecl<void>(ca::kSrand, seed);
    ref::CallThis<void>(cu::kShowMassSpell, Vp(c.cm), Vp(c.cm + cu::kEffected), effect, uint32_t(wince));
    ++g_t.mass;
    g_t.massWince += wince;
    g_t.massDying += dying;
    std::string d;
    if (cMine != uistand::g_clock)
        d += " clock " + std::to_string(uistand::g_clock - c0) + "/" + std::to_string(cMine - c0);
    if (!SameRng(rng)) d += " rng";
    if (c.st.refBlits.size() - refBlits0 != c.st.host.blits.size() - myBlits0)
        d += " blits " + std::to_string(c.st.refBlits.size() - refBlits0) + "/" +
             std::to_string(c.st.host.blits.size() - myBlits0);
    if (uistand::DifferentPixels(c.st.refScreen, c.st.myScreen).count) d += " screen";
    const std::string dw = DiffWorld(c.s, c.w, before, {}, [](uint32_t off) {
        if (off >= 0x53ac && off < 0x53bc) return true;    // the saved screens
        if (off >= 0x5404 && off < 0x545c) return true;    // the heroes' pictures
        if (off >= 0x132e8 && off < 0x132f4) return true;  // the effect's sprite and the frame
        if (off >= 0x13d2c && off < 0x13d48) return true;  // the extent and the marks
        if (off >= 0x13df8 && off < 0x13f60) return true;
        if (off >= 0x13ff4 && off < 0x13ffc) return true;
        if (off >= kStacksOffset && off < kStacksOffset + 2 * kStacksPerSide * kBattleStackSize) {
            const uint32_t in = (off - kStacksOffset) % kBattleStackSize;
            if (in >= 0x164 && in < 0x190) return true;  // the sprites and the drawing state
        }
        return false;
    });
    if (!dw.empty()) d += " battle: " + dw;
    c.state.Check(d.empty(), "showMassSpell:" + d + " case " + std::to_string(c.it) + what);
    if (!d.empty() && !c.scr.refused++) c.scr.refusedAt = __LINE__;
    (void)counts;
}

// combatManager::computeMaxExtent GOG 0x495bf0 and drawFrame GOG 0x494440 with the creature effect limit, called
// directly (uitest11) after resetLimitCreature GOG 0x493710 with random redraw marks: the stacks, the heroes (their
// sprites at x -43 / 693 reach past the combat area: the extent's clamps), the flags and the siege's archers (drawn
// through drawSpriteObject with the biggest extent saved). The extent, the clock, the blits and the screen compared.
// Ours: ResetLimitCreature, ComputeMaxExtent, DrawFrame.
void Extents(combat_input::Case& c) {
    Battle& b = c.w.b;
    h3::ui::CombatScreen& scr = c.scr;
    std::mt19937 r(uint32_t(c.it) * 40503u + 0x495bf0u);
    for (int k = 0; k < 2 && !scr.refused; ++k) {
        ref::CallThis<void>(cu::kResetLimitCreature, Vp(c.cm));
        h3::ui::ResetLimitCreature(scr, b);
        bool heroes = false, archers = false;
        for (int side = 0; side < 2; ++side)
            for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
                const BattleStack& st = b.stacks[size_t(side)][size_t(i)];
                b.redraw[size_t(side) * 20 + size_t(i)] = uint8_t(r() % 4 == 0 && st.position >= 0 &&
                                                                   st.position < kHexCount &&
                                                                   scr.stackSprites[size_t(side)][size_t(i)]);
            }
        for (int side = 0; side < 2; ++side) {
            const bool both = scr.heroSprites[size_t(side)] && scr.flagSprites[size_t(side)];
            b.redraw[40 + size_t(side)] = uint8_t(both && r() % 2);
            b.redraw[42 + size_t(side)] = uint8_t(both && r() % 3 == 0);
            heroes = heroes || b.redraw[40 + size_t(side)] || b.redraw[42 + size_t(side)];
        }
        for (int q = 0; q < 3; ++q) {
            b.redraw[44 + size_t(q)] = uint8_t(scr.archerSprites[size_t(q)] && r() % 2);
            archers = archers || b.redraw[44 + size_t(q)];
        }
        std::memcpy(c.cm + ca::kCmRedraw, b.redraw.data(), 47);
        // Now and then the extent army::playAnimation GOG 0x446940 leaves: a stack's extent (clipped to the combat
        // area) widened by 17 on both sides, past x 0 or 799 for a stack at the field's edge (the clamps of
        // computeMaxExtent and of drawFrame's limited update). drawFrame with limitDraw alone takes the extent as it
        // is (its clamps); with the creature effect computeMaxExtent includes the marks into it.
        const uint32_t widen = r() % 3;
        if (widen) {
            const int32_t y0 = int32_t(r() % 400), y1 = y0 + int32_t(r() % 150);
            if (widen == 1) scr.extent = {-1 - int32_t(r() % 17), y0, int32_t(r() % 200), y1};
            else scr.extent = {600 + int32_t(r() % 200), y0, 800 + int32_t(r() % 17), y1};
            std::memcpy(c.cm + cu::kExtent, &scr.extent, 16);
        }
        const bool limitDraw = widen && r() % 2;
        const bool frame = limitDraw || r() % 2 != 0;
        uistand::g_clock += uint32_t(r() % 160);
        const uint32_t c0 = uistand::g_clock;
        const size_t refBlits0 = c.st.refBlits.size(), myBlits0 = c.st.host.blits.size();
        if (frame) h3::ui::DrawFrame(scr, b, true, !limitDraw, limitDraw, 0, true, false);
        else h3::ui::ComputeMaxExtent(scr, b);
        if (scr.refused) {
            ++g_t.extentRefused;
            if (!scr.refusedAt) scr.refusedAt = __LINE__;
            return;
        }
        const uint32_t cMine = uistand::g_clock;
        uistand::g_clock = c0;
        if (frame) ref::CallThis<void>(cu::kDrawFrame, Vp(c.cm), 1u, uint32_t(!limitDraw), uint32_t(limitDraw), 0u, 1u, 0u);
        else ref::CallThis<void>(cu::kComputeMaxExtent, Vp(c.cm));
        ++g_t.extents;
        g_t.extentFrames += frame;
        g_t.extentHeroes += heroes;
        g_t.extentArchers += archers;
        std::string d;
        int32_t refExtent[4];
        std::memcpy(refExtent, c.cm + cu::kExtent, 16);
        if (refExtent[0] != scr.extent.minX || refExtent[1] != scr.extent.minY || refExtent[2] != scr.extent.maxX ||
            refExtent[3] != scr.extent.maxY)
            d += " extent " + std::to_string(refExtent[0]) + "," + std::to_string(refExtent[1]) + "," +
                 std::to_string(refExtent[2]) + "," + std::to_string(refExtent[3]) + " / " +
                 std::to_string(scr.extent.minX) + "," + std::to_string(scr.extent.minY) + "," +
                 std::to_string(scr.extent.maxX) + "," + std::to_string(scr.extent.maxY);
        if (cMine != uistand::g_clock)
            d += " clock " + std::to_string(uistand::g_clock - c0) + "/" + std::to_string(cMine - c0);
        if (c.st.refBlits.size() - refBlits0 != c.st.host.blits.size() - myBlits0)
            d += " blits " + std::to_string(c.st.refBlits.size() - refBlits0) + "/" +
                 std::to_string(c.st.host.blits.size() - myBlits0);
        if (uistand::DifferentPixels(c.st.refScreen, c.st.myScreen).count) d += " screen";
        if (std::memcmp(c.cm + ca::kCmRedraw, b.redraw.data(), 47) != 0) d += " marks";
        const std::string what = std::string(limitDraw ? " drawFrame(limitDraw)" : frame ? " drawFrame(limit)" : " computeMaxExtent") +
                                 (widen ? " widened" : "") +
                                 (heroes ? " heroes" : "") + (archers ? " archers" : "");
        c.what += what;
        c.state.Check(d.empty(), "extent:" + d + " case " + std::to_string(c.it) + what);
        if (!d.empty()) {
            if (!scr.refused++) scr.refusedAt = __LINE__;
            return;
        }
    }
    ref::CallThis<void>(cu::kResetLimitCreature, Vp(c.cm));
    h3::ui::ResetLimitCreature(scr, b);
    // drawObstacle GOG 0x495730 with the biggest extent saved (castSpell's Remove Obstacle fizzle: compute only), now
    // and then drawn too and limited to the extent: drawSpriteObject's include, test and draw arms.
    std::vector<int32_t> anchors;
    for (int32_t h = 0; h < kHexCount; ++h) {
        const int32_t i = b.obstacleIndex[size_t(h)];
        if ((b.field.obstacleBits[size_t(h)] & 1) && i >= 0 && size_t(i) < scr.obstacleSprites.size() &&
            scr.obstacleSprites[size_t(i)] && h3::ui::SpriteFrames(*scr.obstacleSprites[size_t(i)], 0) > 0)
            anchors.push_back(h);
    }
    for (int k = 0; k < 2 && !anchors.empty(); ++k) {
        const int32_t hex = anchors[r() % anchors.size()];
        const bool draw = r() % 3 == 0, limit = draw && r() % 2;
        if (limit) {  // an extent of a random rectangle to test against
            const int32_t x = int32_t(r() % 800), y = int32_t(r() % 556);
            scr.extent = {x, y, x + int32_t(r() % 300), y + int32_t(r() % 200)};
            std::memcpy(c.cm + cu::kExtent, &scr.extent, 16);
        }
        c.cm[cu::kSaveBiggest] = 1;
        Put32(c.cm + cu::kLimitToExtent, uint32_t(limit));
        Put32(c.cm + cu::kComputeOnly, uint32_t(!draw));
        scr.saveBiggestExtent = 1;
        scr.limitToExtent = limit;
        scr.computeExtentOnly = !draw;
        const int mine = h3::ui::DrawObstacleOf(scr, b, hex);
        const int theirs = ref::CallThis<int>(cu::kDrawObstacle, Vp(c.cm), Vp(c.cm + ca::kCmSquares + size_t(hex) * ca::kSquareSize));
        c.cm[cu::kSaveBiggest] = 0;
        Put32(c.cm + cu::kLimitToExtent, 0);
        Put32(c.cm + cu::kComputeOnly, 0);
        scr.saveBiggestExtent = 0;
        scr.limitToExtent = 0;
        scr.computeExtentOnly = 0;
        ++g_t.obstacles;
        g_t.obstaclesDrawn += draw;
        int32_t refExtent[4];
        std::memcpy(refExtent, c.cm + cu::kExtent, 16);
        std::string d;
        if (mine != theirs) d += " result " + std::to_string(theirs) + "/" + std::to_string(mine);
        if (refExtent[0] != scr.extent.minX || refExtent[1] != scr.extent.minY || refExtent[2] != scr.extent.maxX ||
            refExtent[3] != scr.extent.maxY)
            d += " extent";
        if (uistand::DifferentPixels(c.st.refScreen, c.st.myScreen).count) d += " screen";
        c.state.Check(d.empty(), "drawObstacle:" + d + " case " + std::to_string(c.it) + " hex " + std::to_string(hex) +
                                     (draw ? " drawn" : "") + (limit ? " limited" : ""));
        if (!d.empty()) {
            if (!scr.refused++) scr.refusedAt = __LINE__;
            return;
        }
    }
    ref::CallThis<void>(cu::kResetLimitCreature, Vp(c.cm));
    h3::ui::ResetLimitCreature(scr, b);
}

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

// A screen coordinate: mostly on the battlefield, now and then on its edges or past them (addBolt clamps).
int32_t Coord(std::mt19937& r, int32_t size) {
    const int k = int(r() % 10);
    if (k == 0) return Between(r, -80, -1);
    if (k == 1) return Between(r, size, size + 80);
    if (k == 2) return r() % 2 ? 0 : size - 1;
    return Between(r, 0, size - 1);
}

// The bolt's arguments.
struct BoltArgs {
    int32_t handleResets = 0, sx = 0, sy = 0, dx = 0, dy = 0, split = 0, maxSplit = 0, startThick = 1, endThick = 1;
    int32_t color = 0, distortMin = 0, distortMax = 0, segment = 1, draws = 1, distortAlways = 0, delay = 0, flash = 0;
};

BoltArgs RandomBolt(std::mt19937& r) {
    BoltArgs a;
    const int kind = int(r() % 8);
    if (kind == 0) {  // the shooters' rays as the game passes them
        static const int32_t kColors[] = {0x12e, 0x130, 0};
        a.color = kColors[r() % 3];
        a.startThick = 5;
        a.endThick = 4;
        a.segment = Between(r, 15, 60);
        a.delay = 10;
    } else if (kind == 1) {  // Chain Lightning as the game passes it
        a.color = 0x131;
        a.maxSplit = 80;
        a.startThick = 9;
        a.endThick = 2;
        a.distortMin = 10;
        a.distortMax = 80;
        a.segment = Between(r, 8, 30);
        a.draws = 2 + (a.segment > 20);
    } else {
        static const int32_t kColors[] = {0x12c, 0x12e, 0x12f, 0x130, 0x131, 0x12d, 0x7fff, 0xf800, 0};
        a.color = kColors[r() % (sizeof kColors / sizeof kColors[0])];
        // HD.SoD's LoHook at 0x5a5a88 (the spectrum's pixels; no caller in the game asks for them) replaces 5 bytes,
        // not the store after them, which then writes through the bitmap object's address: heap damage in HD itself.
        if (uistand::g_surface.Large() && (a.color == 0x12c || a.color == 0x12f)) a.color = 0x12e;
        // The span's rows: white / green 5 per edge (thickness up to 9, one more along the taper), the spectrum's 15.
        const int32_t widest = a.color == 0x12e || a.color == 0x130 ? 9 : a.color == 0x12c || a.color == 0x12f ? 14 : 16;
        a.startThick = Between(r, 1, widest);
        a.endThick = Between(r, 1, widest);
        a.split = r() % 3 ? Between(r, 0, 80) : 0;
        a.maxSplit = Between(r, 4, 120);
        a.distortMin = Between(r, -100, 100);
        a.distortMax = r() % 4 == 0 ? a.distortMin : Between(r, -100, 100);
        if (r() % 5 == 0) a.distortMin = a.distortMax = 0;
        a.segment = Between(r, 1, 40);
        a.distortAlways = int32_t(r() % 3 == 0);
        // The wander kept to the end: a bolt more than about a quarter radian off (or segments longer than 20) can
        // circle its target for ever without coming within the 15 pixels that end it (seen: -90..-90 over 38-pixel
        // segments, both sides looping). Within these bounds every segment lands closer.
        if (a.distortAlways) {
            a.distortMin = a.distortMin % 21;
            a.distortMax = a.distortMax % 21;
            a.segment = 1 + a.segment % 20;
        }
        a.delay = Between(r, 0, 40);
    }
    a.sx = Coord(r, 800);
    a.sy = Coord(r, 556);
    a.dx = Coord(r, 800);
    a.dy = Coord(r, 556);
    const int shape = int(r() % 8);
    if (shape == 0) a.dx = a.sx;              // straight up or down (resetBoltAngle's atan2 quadrants)
    if (shape == 1) a.dy = a.sy;              // flat
    if (shape == 2) a.dx = a.sx, a.dy = a.sy; // one pixel apart (moved below)
    if (shape == 3) a.dx = a.sx + Between(r, -12, 12), a.dy = a.sy + Between(r, -12, 12);  // closer than 15
    // A bolt (or a fork) whose ends meet after addBolt's clamps has no length: resetBoltAngle divides 0 by 0 and the
    // NaN angle never brings it home - the original and the port both loop for ever (the stand's blit records run the
    // process out of memory). Not generated: the ends kept apart, the forks at least 2 pixels long (maxSplitLength 4).
    auto clampX = [](int32_t v) { return v < 0 ? 0 : v > 799 ? 799 : v; };
    auto clampY = [](int32_t v) { return v < 0 ? 0 : v > 555 ? 555 : v; };
    if (clampX(a.sx) == clampX(a.dx) && clampY(a.sy) == clampY(a.dy)) a.dx = clampX(a.sx) < 400 ? clampX(a.sx) + 1 : clampX(a.sx) - 1;
    // The same for a fork made on the area's edge: a fork from a pixel on the border aimed outwards nearly square to it
    // (or from a corner) has both ends clamped to that pixel. H3_FULL's case 118 (a forked bolt to (796,0)) looped so in
    // the image until the stand's blit records exhausted its heap (operator new threw in doBolt: abort). A forked
    // bolt keeps both ends 64 pixels inside the area (addBolt's clamps stay covered by the bolts without forks).
    if (a.split != 0) {
        auto inside = [](int32_t v, int32_t hi) { return v < 64 ? 64 : v > hi - 64 ? hi - 64 : v; };
        a.sx = inside(a.sx, 799), a.dx = inside(a.dx, 799), a.sy = inside(a.sy, 555), a.dy = inside(a.dy, 555);
        if (a.sx == a.dx && a.sy == a.dy) a.dx = a.sx < 400 ? a.sx + 1 : a.sx - 1;
    }
    return a;
}

}  // namespace

void Arm(uistand::Stand& st) {
    constexpr uistand::GogAddr kPixelFormat = 0x68c850;  // DDPIXELFORMAT: +0x10 R, +0x14 G, +0x18 B masks
    // HD's 32-bit surface gives its own masks there; HD.True32's hook of doBolt puts the 565 ones in for the call.
    const h3::ui::ChannelMasks masks =
        uistand::g_surface.deep ? h3::ui::ChannelMasks{0xff0000, 0xff00, 0xff} : h3::ui::Bitmap16::masks;
    st.SetGlobal(kPixelFormat + 0x10, masks.r);
    st.SetGlobal(kPixelFormat + 0x14, masks.g);
    st.SetGlobal(kPixelFormat + 0x18, masks.b);
}

// The evidence for the triage of the drawing's inlined GetNumFrames arms (a sequence a creature's sprite lacks): which
// creature DEFs of the game's archives have no frames in each of the battle sequences 0..16.
void SpriteCensus(combat_input::Case& c) {
    std::string out;
    for (int seq = 0; seq <= 16; ++seq) {
        std::string lacking;
        int n = 0;
        for (int t = 0; t < 150; ++t) {
            if (size_t(t) >= c.s.db.creatures.size()) break;
            const std::string& name = c.s.db.creatures[size_t(t)].defName;
            if (name.empty() || name.find("bad") != std::string::npos) continue;
            h3::res::Def* d = c.st.ui.GetSprite(name.c_str());
            if (!d) continue;
            if (h3::ui::SpriteFrames(*d, seq) <= 0) {
                if (n++ < 12) lacking += " " + std::to_string(t);
            }
            c.st.ui.Dispose(d);
        }
        out += "      sequence " + std::to_string(seq) + ": " + std::to_string(n) + " sprites without frames" +
               (n ? " (" + lacking + (n > 12 ? " ..." : "") + " )" : "") + "\n";
    }
    std::printf("    creature sprites (types 0..149 but the placeholders, 149 the arrow tower):\n%s", out.c_str());
    // armageddon's and showMassSpell's longest sequence: the effect's frames against the creatures' wince (3) and death
    // (5) sequences (the spells' animation, akSpellTraits +0x08, into g_spellEffectTraits).
    int maxWince = 0, maxDeath = 0;
    for (int t = 0; t < 150 && size_t(t) < c.s.db.creatures.size(); ++t) {
        const std::string& name = c.s.db.creatures[size_t(t)].defName;
        if (name.empty() || name.find("bad") != std::string::npos) continue;
        if (h3::res::Def* d = c.st.ui.GetSprite(name.c_str())) {
            maxWince = std::max(maxWince, h3::ui::SpriteFrames(*d, 3));
            maxDeath = std::max(maxDeath, h3::ui::SpriteFrames(*d, 5));
            c.st.ui.Dispose(d);
        }
    }
    std::string effects;
    for (int spell = 0; spell < 70 && size_t(spell) < c.s.db.spells.size(); ++spell) {
        const int32_t e = c.s.db.spells[size_t(spell)].animation;
        int frames = -1;
        if (e >= 0 && e < 83 && !c.scr.data.tables->spellEffects[size_t(e)].sprite.empty())
            if (h3::res::Def* d = c.st.ui.GetSprite(c.scr.data.tables->spellEffects[size_t(e)].sprite.c_str())) {
                frames = h3::ui::SpriteFrames(*d, 0);
                c.st.ui.Dispose(d);
            }
        effects += " " + std::to_string(spell) + ":" + std::to_string(frames);
    }
    std::printf("    the creatures' longest wince %d, death %d; the spells' effect frames (-1: none):%s\n", maxWince,
                maxDeath, effects.c_str());
    // uitest11: every effect of g_spellEffectTraits (83): a DEF named but missing or without frames in group 0
    // (army::drawToBuffer's pow overlay 0x43e7c9), a placement past 3 (0x43e98e, spellEffect 0x4968dd).
    std::string noFrames, placements, unnamed;
    for (int e = 0; e < 83; ++e) {
        const h3::ui::CombatScreenTables::SpellEffect& se = c.scr.data.tables->spellEffects[size_t(e)];
        if ((se.flags & 0xf) > 3) placements += " " + std::to_string(e) + ":" + std::to_string(se.flags & 0xf);
        if (se.sprite.empty()) {
            unnamed += " " + std::to_string(e);
            continue;
        }
        h3::res::Def* d = c.st.ui.GetSprite(se.sprite.c_str());
        if (!d || h3::ui::SpriteFrames(*d, 0) <= 0) noFrames += " " + std::to_string(e);
        if (d) c.st.ui.Dispose(d);
    }
    std::printf("    the 83 spell effects: without a DEF name:%s; a named DEF missing or without group 0 frames:%s; a "
                "placement past 3:%s\n", unnamed.c_str(), noFrames.empty() ? " none" : noFrames.c_str(),
                placements.empty() ? " none" : placements.c_str());
    // uitest11: cycleCombatScreen's idle animations - the 18 combat hero DEFs (by town and sex) and the siege archers'
    // creature DEFs (by town): the groups without frames (0x49669a reads the hero's group 1, 0x49679b the archer's
    // current group, 2 or a shot's).
    std::string heroGroups, archerGroups;
    const h3::ui::CombatScreenTables& tt = *c.scr.data.tables;
    for (size_t town = 0; town < tt.heroSprites.size(); ++town)
        for (size_t sex = 0; sex < 2; ++sex) {
            h3::res::Def* d = tt.heroSprites[town][sex].empty() ? nullptr : c.st.ui.GetSprite(tt.heroSprites[town][sex].c_str());
            if (!d) {
                heroGroups += " " + tt.heroSprites[town][sex] + ":missing";
                continue;
            }
            std::string lack;
            for (int g = 0; g < 5; ++g)
                if (h3::ui::SpriteFrames(*d, g) <= 0) lack += std::to_string(g);
            if (!lack.empty()) heroGroups += " " + tt.heroSprites[town][sex] + ":" + lack;
            c.st.ui.Dispose(d);
        }
    for (size_t town = 0; town < tt.archerTypes.size(); ++town) {
        const int32_t kind = tt.archerTypes[town];
        if (kind < 0 || size_t(kind) >= c.s.db.creatures.size()) continue;
        h3::res::Def* d = c.st.ui.GetSprite(c.s.db.creatures[size_t(kind)].defName.c_str());
        if (!d) {
            archerGroups += " " + std::to_string(kind) + ":missing";
            continue;
        }
        std::string lack;
        for (int g : {2, 14, 15, 16})
            if (h3::ui::SpriteFrames(*d, g) <= 0) lack += " " + std::to_string(g);
        archerGroups += " " + std::to_string(kind) + (lack.empty() ? ":all" : ":lacks" + lack);
        c.st.ui.Dispose(d);
    }
    std::string placed;  // the spells whose animation (akSpellTraits +0x08) has a placement past 3
    for (size_t sp = 0; sp < c.s.db.spells.size(); ++sp) {
        const int32_t e = c.s.db.spells[sp].animation;
        if (e >= 0 && e < 83 && (tt.spellEffects[size_t(e)].flags & 0xf) > 3)
            placed += " " + std::to_string(sp) + ":" + std::to_string(e) + "/" +
                      std::to_string(tt.spellEffects[size_t(e)].flags & 0xf);
    }
    std::printf("    spells whose effect has a placement past 3 (spell:effect/placement):%s\n", placed.c_str());
    std::printf("    combat hero DEFs lacking groups 0..4:%s; siege archers (groups 2, 14-16):%s\n",
                heroGroups.empty() ? " none" : heroGroups.c_str(), archerGroups.c_str());
    // drawMoatOverlay's first clip (the cell's band refX..refX+43 x refY+36..refY+41 against the combat area): the
    // moat and inner moat hexes' bands (generateMap's fixed geometry).
    const h3::ui::CombatScreenTables& t = *c.scr.data.tables;
    int32_t minX = 9999, maxX = -9999, minY = 9999, maxY = -9999;
    for (int k = 0; k < 11; ++k)
        for (int32_t hex : {t.moat[size_t(k)], t.innerMoat[size_t(k)]}) {
            const int32_t x = c.w.b.squareX[size_t(hex)], y = c.w.b.squareY[size_t(hex)];
            minX = std::min(minX, x), maxX = std::max(maxX, x + 43), minY = std::min(minY, y + 36),
            maxY = std::max(maxY, y + 41);
        }
    std::printf("    the moat hexes' overlay bands: x %d..%d, y %d..%d (the combat area 0..799 x 0..555)\n", minX, maxX,
                minY, maxY);
}

void Steps(combat_input::Case& c) {
    static bool census = false;
    if (!census) {
        census = true;
        SpriteCensus(c);
    }
    Battle& b = c.w.b;
    std::mt19937& r = c.r;
    ++g_t.cases;
    int32_t& imageQuick = *At<int32_t>(ca::kQuickCombat);
    for (int k = 0; k < 6 && !c.scr.refused; ++k) {
        BoltArgs a = RandomBolt(r);
        // handleResets: the acting stack's attack sequence run out afterwards. The original divides the attack time
        // by the sequence's frames (a stack without its sprite or the sequence faults): those get handleResets 0.
        if (r() % 3 == 0) {
            const int32_t side = b.currentMonSide, slot = b.currentMonIndex;
            BattleStack& st = b.stacks[size_t(side)][size_t(slot)];
            const h3::res::Def* icon = c.scr.stackSprites[size_t(side)][size_t(slot)];
            const bool attackFrames = h3::ui::stackfield::FrameInfo(st, 0x40) != 0;
            if (!attackFrames || (icon && h3::ui::SpriteFrames(*icon, h3::ui::stackfield::FrameType(st)) > 0))
                a.handleResets = 1;
        }
        const bool hidden = r() % 12 == 0;  // isQuickCombat: the option on
        const uint32_t seed = r();
        uistand::g_clock += uint32_t(r() % 160);
        const uint32_t c0 = uistand::g_clock;
        const size_t refBlits0 = c.st.refBlits.size(), myBlits0 = c.st.host.blits.size();
        ref::CallCdecl<void>(ca::kSrand, seed);
        if (combat_stand::TheSecondStream().seed) combat_stand::TheSecondStream().seed(seed);  // HD+'s bolts (the HD stand)
        if (hidden) imageQuick = 1;
        if (std::getenv("H3_SCREEN_TRACE")) {
            std::fprintf(stderr, "  [bolt] case %d resets %d (%d,%d)-(%d,%d) split %d/%d thick %d/%d color %x distort %d..%d "
                                 "seg %d always %d delay %d\n",
                         c.it, a.handleResets, a.sx, a.sy, a.dx, a.dy, a.split, a.maxSplit, a.startThick, a.endThick,
                         a.color, a.distortMin, a.distortMax, a.segment, a.distortAlways, a.delay);
            std::fflush(stderr);
        }
        // A hang guard: arguments the game never passes can make a bolt circle its target for ever in the original
        // (and so in the port, the same arithmetic; H3_FULL's case 322: (373,115)-(64,491) split 19/96 seg 1 distort
        // 4..13 always). A bolt the game draws takes at most a few thousand blits.
        c.st.refBlitLimit = refBlits0 + 200000;
        const uint32_t boltFault = throwcatch::CallGuarded([&] {
            ref::CallThis<void>(cu::kDoBolt, Vp(c.cm), a.handleResets, a.sx, a.sy, a.dx, a.dy, a.split, a.maxSplit,
                                a.startThick, a.endThick, a.color, a.distortMin, a.distortMax, a.segment, a.draws,
                                a.distortAlways, a.delay, a.flash);
        });
        c.st.refBlitLimit = 0;
        imageQuick = 0;
        if (boltFault) {
            c.st.refBlits.resize(refBlits0);
            if (boltFault == uistand::Stand::kRefBlitLimitCode) {  // the original loops: ours is not run (it would too)
                ++g_t.boltLoops;
            } else {
                char code[16];
                std::snprintf(code, sizeof code, "%08x", unsigned(boltFault));
                c.state.Check(false, "doBolt: the image faulted (" + std::string(code) + ") case " + std::to_string(c.it));
            }
            if (!c.scr.refused++) c.scr.refusedAt = __LINE__;
            break;
        }
        const uint32_t c1 = uistand::g_clock;
        uistand::g_clock = c0;
        h3::Random rng;
        rng.Seed(seed);
        b.field.hidden = hidden;
        const bool ok = h3::ui::DoBolt(c.scr, b, rng, a.handleResets != 0, a.sx, a.sy, a.dx, a.dy, a.split, a.maxSplit,
                                       a.startThick, a.endThick, a.color, a.distortMin, a.distortMax, a.segment,
                                       a.distortAlways, a.delay);
        b.field.hidden = false;
        ++g_t.bolts;
        g_t.resets += a.handleResets;
        g_t.hidden += hidden;
        g_t.forked += a.split != 0;
        const std::string what = " bolt(" + std::to_string(a.sx) + "," + std::to_string(a.sy) + ")-(" +
                                 std::to_string(a.dx) + "," + std::to_string(a.dy) + ") split " + std::to_string(a.split) +
                                 " thick " + std::to_string(a.startThick) + "/" + std::to_string(a.endThick) + " color " +
                                 std::to_string(a.color) + " distort " + std::to_string(a.distortMin) + ".." +
                                 std::to_string(a.distortMax) + " seg " + std::to_string(a.segment) + " resets " +
                                 std::to_string(a.handleResets) + (hidden ? " hidden" : "");
        c.what += what;
        if (!ok) {
            ++g_t.refused;
            if (!c.scr.refused++) c.scr.refusedAt = __LINE__;
            break;
        }
        std::string d;
        if (c1 != uistand::g_clock)
            d += " clock " + std::to_string(c1 - c0) + "/" + std::to_string(uistand::g_clock - c0);
        uistand::g_clock = c1;
        if (!SameRng(rng)) d += " rng";
        if (c.st.refBlits.size() - refBlits0 != c.st.host.blits.size() - myBlits0)
            d += " blits " + std::to_string(c.st.refBlits.size() - refBlits0) + "/" +
                 std::to_string(c.st.host.blits.size() - myBlits0);
        if (uistand::DifferentPixels(c.st.refScreen, c.st.myScreen).count) {
            d += " screen";
            int shown = 0;
            for (size_t q = 0; q < c.st.refScreen.size() && shown < 4; ++q)
                if (c.st.refScreen[q] != c.st.myScreen[q]) {
                    char buf[64];
                    std::snprintf(buf, sizeof buf, " (%d,%d) %04x/%04x", int(q % 800), int(q / 800), c.st.refScreen[q],
                                  c.st.myScreen[q]);
                    d += buf;
                    ++shown;
                }
        }
        c.state.Check(d.empty(), "doBolt:" + d + " case " + std::to_string(c.it) + what);
        if (!d.empty()) break;
    }
    if (!c.scr.refused) DamageMessages(c);
    if (!c.scr.refused) SpellMessages(c);
    if (!c.scr.refused) MassSpells(c);
    if (!c.scr.refused) Extents(c);
}

void Report() {
    if (g_t.boltLoops) std::printf("    doBolt: %d calls loop for ever in the original (stopped by the hang guard)\n", g_t.boltLoops);
    std::printf("    doBolt %d (handleResets %d, hidden %d, with forks %d), refused %d, in %d battles\n", g_t.bolts,
                g_t.resets, g_t.hidden, g_t.forked, g_t.refused, g_t.cases);
    std::printf("    damageMessage %d (quick %d, network %d; with deaths %d: wiped out %d, no defender %d)\n", g_t.damage,
                g_t.damageQuick, g_t.damageNetwork, g_t.deaths, g_t.wipedOut, g_t.noDefender);
    std::printf("    showSpellMessage %d (hero %d, creature %d, artifact %d; no target %d, a target of a type outside "
                "0..150 %d), refused %d (uitest11)\n", g_t.spellMessages, g_t.spellByCaster[0], g_t.spellByCaster[1],
                g_t.spellByCaster[2], g_t.spellNoTarget, g_t.spellOutOfRange, g_t.spellRefused);
    std::printf("    showMassSpell %d (winces asked %d, with a marked stack dying %d), refused %d (uitest11)\n", g_t.mass,
                g_t.massWince, g_t.massDying, g_t.massRefused);
    std::printf("    computeMaxExtent / drawFrame(limit) %d (drawFrame %d, heroes marked %d, archers marked %d), refused %d "
                "(uitest11)\n", g_t.extents, g_t.extentFrames, g_t.extentHeroes, g_t.extentArchers, g_t.extentRefused);
    std::printf("    drawObstacle with the biggest extent saved %d (drawn %d) (uitest11)\n", g_t.obstacles, g_t.obstaclesDrawn);
    g_t = Totals{};
}

}  // namespace combat_ui2
