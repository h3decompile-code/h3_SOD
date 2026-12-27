#pragma once
// The shared stand of the hidden-battle diff tests (diff_combat_*.cpp): a random battle (both sides' stacks on
// the grid with their spells, links and dead lists, heroes, terrain, the combat manager flags) is written into the
// image's combat manager; our side first runs the procedure on a copy (a refusal skips the case), then the image
// runs its own function and every byte of the combat manager (the stacks' deques and link vectors by content), both
// hero records and the RNG must match. The image's GameTime::delay (the pause between strikes) is patched to return
// at once; nothing else of the image is changed.

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <set>
#include <random>
#include <string>
#include <vector>

#include "difftest/coverage.h"
#include "difftest/h3m_stand.h"
#include "h3/combat/ai_melee.h"
#include "h3/combat/ai_order.h"
#include "h3/combat/ai_spell_value.h"
#include "h3/combat/ai_retreat.h"
#include "h3/combat/ai_spellcaster.h"
#include "h3/combat/ai_targets.h"
#include "h3/combat/ai_values.h"
#include "h3/combat/attack.h"
#include "h3/combat/battle.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/combat_path.h"
#include "h3/combat/damage.h"
#include "h3/combat/morale_luck.h"
#include "h3/combat/siege.h"
#include "h3/combat/movement.h"
#include "h3/combat/next_army.h"
#include "h3/combat/spell_effects.h"
#include "h3/combat/turn.h"
#include "h3/core/refusal.h"
#include "h3/game/database.h"
#include "h3/game/hero_level.h"
#include "test.h"

using namespace h3::combat;
using h3::game::HeroState;
using h3mtest::At;
using h3mtest::Ptr;
using h3mtest::U32At;

namespace combat_stand {

// A magic school level for the generators: mostly 0..3, one in six a value only a hacked map or save holds (the
// original indexes effect[], aiValue[] and the spells' own tables with it unchecked). One draw, as int8_t(r() % 4)
// took before: the generators' sequences stay as they were.
template <class R>
int8_t SchoolLevel(R& r) {
    static constexpr int8_t kHacked[] = {4, 5, 7, 22, 100, 127, -1, -128};
    const uint32_t v = uint32_t(r());
    if ((v / 4) % 6 == 0) return kHacked[(v / 24) % 8];
    return int8_t(v % 4);
}
// A secondary skill level 0..3; the magic schools (14..17) through SchoolLevel.
template <class R>
int8_t SkillLevel(R& r, int skill) {
    return skill >= 14 && skill <= 17 ? SchoolLevel(r) : int8_t(r() % 4);
}
namespace ca {
constexpr ref::Addr kNew = {0x617492, 0x616532};            // cdecl operator new(size)
constexpr ref::Addr kFree = {0x60b0f0, 0x60a190};           // cdecl operator delete
constexpr ref::Addr kSrand = {0x61841f, 0x6174af};
constexpr ref::Addr kRand = {0x61842c, 0x6174bc};
constexpr ref::Addr kDequePush = {0x43c810, 0x43d0c0};      // thiscall deque<int>::push_back(const int*)
constexpr ref::Addr kArtMasksCtor = {0x44c8d0, 0x44d180};
constexpr ref::Addr kArtCombosCtor = {0x44c630, 0x44cee0};
constexpr ref::Addr kInitCreatures = {0x47abc0, 0x47b240};
constexpr ref::Addr kInitArtifacts = {0x44ca20, 0x44d2d0};
constexpr ref::Addr kInitSpells = {0x59e390, 0x59e520};
constexpr ref::Addr kInitSpecs = {0x4d7410, 0x4d7120};
constexpr ref::Addr kCreaturesPtr = {0x6747b0, 0x6737d0};
constexpr ref::Addr kSpecPtr = {0x679c80, 0x678ca0};
constexpr ref::Addr kCombatManager = {0x699420, 0x698448};
constexpr ref::Addr kNetwork = {0x69959c, 0x6985c4};
constexpr ref::Addr kQuickCombat = {0x6987cc, 0x6977ec};
constexpr ref::Addr kDelay = {0x4f8a50, 0x4f8770};          // fastcall GameTime::delay(ms)
// The functions under test.
constexpr ref::Addr kSetupAdjacency = {0x463c80, 0x464230};  // thiscall cm::()
constexpr ref::Addr kAdjacentHex = {0x5242e0, 0x524120};    // thiscall army::(hex, dir) -> int
constexpr ref::Addr kRelativeHex = {0x524280, 0x5240c0};    // thiscall army::(hex, dir) -> int
constexpr ref::Addr kAdjacentNoArmy = {0x524370, 0x5241b0}; // fastcall (hex, dir) -> int
constexpr ref::Addr kValidAttack = {0x5240a0, 0x523ee0};    // thiscall army::(hex, dir, mode, target, int*) -> int
constexpr ref::Addr kAttackMask = {0x524010, 0x523e50};     // thiscall army::(hex, mode, target) -> u32
constexpr ref::Addr kDirToHex = {0x445560, 0x445de0};       // thiscall army::(hex, army*, hex) -> int
constexpr ref::Addr kDirToStack = {0x4455d0, 0x445e50};     // thiscall army::(hex, army*) -> int
constexpr ref::Addr kIsEnemy = {0x4425a0, 0x442e20};        // thiscall army::(army*) -> u8
constexpr ref::Addr kEnemyAdjacent = {0x442710, 0x442f90};  // thiscall army::(army*) -> u8
constexpr ref::Addr kCanShoot = {0x442610, 0x442e90};       // thiscall army::(army*) -> u8
constexpr ref::Addr kIncapacitated = {0x41f500, 0x41f430};  // thiscall army::() -> u8
constexpr ref::Addr kAddAura = {0x43e790, 0x43f010};        // thiscall army::()
constexpr ref::Addr kCancelSpell = {0x444230, 0x444ab0};    // thiscall army::(spell)
constexpr ref::Addr kApplySpell = {0x444610, 0x444e90};     // thiscall army::(spell, power, level, hero*)
constexpr ref::Addr kProcessDeath = {0x443e40, 0x4446c0};   // thiscall army::(int)
constexpr ref::Addr kCheatKillSide = {0x468f80, 0};          // thiscall combatManager::cheatKillSide(side)
constexpr ref::Addr kPowEffect = {0x468570, 0x468b20};      // thiscall cm::(anim, reset)
constexpr ref::Addr kCastSpell = {0x5a0140, 0x5a0280};      // thiscall cm::(spell, hex, type, hex2, level, power)
constexpr ref::Addr kWorkChance = {0x5a83a0, 0x5a84e0};     // thiscall cm::(spell, side, army*, p5, p6, p7) -> x87
constexpr ref::Addr kCastWorks = {0x5a8950, 0x5a8a90};      // thiscall cm::(spell, side, army*, p4, p5) -> u8
constexpr ref::Addr kSpellWorkChance = {0x44a1a0, 0x44aa30};  // fastcall (spell, creature, hero*, hero*) -> x87
constexpr ref::Addr kResistance = {0x4e4950, 0x4e4630};     // thiscall hero::() -> x87
constexpr ref::Addr kStrike = {0x441330, 0x441bb0};         // thiscall army::(army*, dir) -> u8
constexpr ref::Addr kMelee = {0x4419d0, 0x442250};          // thiscall army::(dir)
constexpr ref::Addr kShoot = {0x43f620, 0x43fea0};          // thiscall army::(army*)
constexpr ref::Addr kRangeAttack = {0x43fe80, 0x440700};    // thiscall army::()
constexpr ref::Addr kLuckBonus = {0x4e3930, 0x4e3610};      // thiscall hero::(hero*, u8 cursed, u8 clamp) -> int
constexpr ref::Addr kMoraleBonus = {0x4e3c20, 0x4e3900};
constexpr ref::Addr kGroupLuck = {0x44afa0, 0x44b830};      // thiscall group::(hero*, town*, hero*, group*, u8, u8)
constexpr ref::Addr kGroupMorale = {0x44ab30, 0x44b3c0};    // thiscall group::(hero*, town*, hero*, group*, u8, u8, u8)
// .rdata constants.
constexpr ref::Addr kPercentA = {0x63a698, 0x639678};
constexpr ref::Addr kHealthRoundA = {0x63b8c8, 0x63a8a8};
constexpr ref::Addr kAgingA = {0x63b8cc, 0x63a8ac};
constexpr ref::Addr kPoisonStepA = {0x63b8d0, 0x63a8b0};
constexpr ref::Addr kPoisonFloorA = {0x63ac70, 0x639c50};
constexpr ref::Addr kHasteA = {0x63b8e0, 0x63a8c0};
constexpr ref::Addr kSlowA = {0x63b8d8, 0x63a8b8};
constexpr ref::Addr kChanceScaleA = {0x63ac68, 0x639c48};
constexpr ref::Addr kAuraA = {0x63b8ac, 0x63a88c};
constexpr ref::Addr kBlindZeroA = {0x63ac38, 0x639c18};
// Game object and combat manager fields.
constexpr uint32_t kMapKind = 0x1f698, kPlayers = 0x20ad0, kPlayerSize = 0x168, kTowns = 0x21614;
constexpr uint32_t kCmLand = 0x5394, kCmSiegeKind = 0x53a4, kCmMoat = 0x53a8, kCmSpecial = 0x53c0, kCmTown = 0x53c8;
constexpr uint32_t kCmHeroes = 0x53cc, kCmReaction = 0x53dc, kCmMass = 0x547c, kCmCount = 0x54bc;
constexpr uint32_t kCmCurrentMon = 0x132b8, kCmActiveSide = 0x132c0, kCmActiveStack = 0x132c8;
constexpr uint32_t kCmBlue = 0x132cc, kCmMouse = 0x132d0, kCmSiege = 0x132f4, kCmVanish = 0x13438;
constexpr uint32_t kCmRemoveDead = 0x13460, kCmAdjacency = 0x13468, kCmUpdateRect = 0x13d38, kCmTowers = 0x13d78;
constexpr uint32_t kCmRedraw = 0x14000, kCmSquares = 0x1c4, kSquareSize = 0x70;
}  // namespace ca

inline bool Eng() { return ref::CurrentBuild() != ref::Build::Rus; }
inline void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
inline void Put16(uint8_t* p, uint16_t v) { std::memcpy(p, &v, 2); }
inline void* Vp(const void* p) { return const_cast<void*>(p); }
// A VC6 std::string an image function returned into `s` (16 bytes): its text, then its buffer (allocated at _Ptr - 1,
// the reference count) given back to the image's operator delete, so the test leaves the image's heap as it was.
inline std::string TakeImageString(uint8_t* s) {
    const std::string v = h3mtest::VcStr(s);
    if (const uint8_t* p = Ptr(s + 4)) ref::CallCdecl<void>(ca::kFree, const_cast<uint8_t*>(p - 1));
    std::memset(s, 0, 16);
    return v;
}
inline bool SameBits(double a, double b) { return std::memcmp(&a, &b, sizeof a) == 0; }
inline std::string Str(int64_t v) { return std::to_string(v); }
inline bool OnGrid(int32_t h) { return h >= 0 && h < kHexCount; }

// A zeroed block of the image's heap (operator new).
uint8_t* ImageNew(size_t size);
// The manager's reads before itself: markCreatureEffect(-1, -1) (turnOffHighlighter on an empty cell) reads
// m_armies[-1][-1].m_creatureType, 0x1f30 bytes before the manager. A bare heap block may start a heap region, and
// that read then faults depending on what ran before; the stands give the manager this much zeroed memory in front.
constexpr size_t kCmLead = 0x2000;
inline uint8_t* ImageNewManager(size_t size) { return ImageNew(size + kCmLead) + kCmLead; }
// The cell records of a stand-in searchArray (0x1e bytes each, hexes -4..255) and its moat bytes.
uint8_t* SearchCells();
uint8_t* SearchMoat();
void Seed(h3::Random& rng, uint32_t seed);
// A second pair of generators that a case starts and compares along with the game's (h3_hdstand HdPlus=1: HD+'s own).
struct SecondStream {
    void (*seed)(uint32_t) = nullptr;
    bool (*same)() = nullptr;
};
SecondStream& TheSecondStream();
bool SameRng(h3::Random& rng);
std::vector<int32_t> ReadQueue(const uint8_t* e);

struct Counter {
    int runs = 0, bad = 0, reported = 0;
    void Check(bool same, const std::string& what) {
        ++runs;
        if (same) return;
        ++bad;
        if (reported++ < 8) test::Fail(__FILE__, __LINE__, what);
    }
};

// The stand: the image's trait tables and ours (as in diff_combat_damage), a combat manager and two heroes in the
// image, quick combat on (a hidden battle), GameTime::delay patched to return.
struct AttackStand {
    h3mtest::MapStand st;
    h3::res::ExeImage exe;
    h3::game::GameDatabase db;
    h3::game::HeroConstants heroConstants;
    CombatConstants constants;
    AttackConstants attack;
    BuildingMasks masks;
    std::vector<CreatureStats> stats;
    h3::game::HeroTables tables;
    std::vector<uint8_t> creatureWindow;  // the rows after akCreatureTypeTraits (cov23: types past the table)
    uint8_t* cm = nullptr;
    uint8_t* heroes[2] = {};
    uint32_t savedCm = 0, savedQuick = 0, savedNetwork = 0;
    uint8_t savedDelay = 0;
    bool ok = false;

    AttackStand() : st(test::OriginalDir()) {
        if (!st.Ready()) return;
        if (!exe.Open(ref::ExePath())) return;
        const h3::game::ExeLayout layout = ref::ExeFor<h3::game::ExeLayout>();
        if (!h3::game::LoadEarlySetupData(st.rc, exe, layout, db, false)) return;
        if (!h3::game::LoadHeroConstants(exe, ref::ExeFor<h3::game::HeroExeData>(), heroConstants))
            return;
        if (!LoadCombatConstants(exe, ref::ExeFor<CombatExeData>(), constants)) return;
        if (!LoadAttackConstants(exe, ref::ExeFor<AttackExeData>(), attack)) return;
        if (!LoadBuildingMasks(exe, uint32_t(ref::Addr{kBuildingMasksEng, kBuildingMasksRus}), masks)) return;
        ref::CallCdecl<void>(ca::kArtMasksCtor);
        ref::CallCdecl<void>(ca::kArtCombosCtor);
        for (ref::Addr init : {ca::kInitCreatures, ca::kInitArtifacts, ca::kInitSpells, ca::kInitSpecs})
            if (ref::CallFast<uint8_t>(init) != 1) return;
        const uint8_t* ct = Ptr(At<uint8_t>(ca::kCreaturesPtr));
        stats.resize(h3::game::kCreatureCount);
        for (int i = 0; i < h3::game::kCreatureCount; ++i) StatsFromBytes(ct + size_t(i) * kCreatureStatsSize, stats[size_t(i)]);
        tables.heroes = &db.heroes;
        tables.classes = &db.heroClasses;
        tables.specialties = &db.heroSpecialties;
        tables.creatures = &db.creatures;
        tables.artifacts = &db.artifacts;
        tables.artifactSlots = &db.artifactSlots;
        tables.spells = &db.spells;
        tables.movement = &db.movement;
        tables.constants = &heroConstants;
        {  // what the original reads for a creature type past the table (game::CreatureRowAt; coverage round 23)
            const h3::game::CreatureWindowExeData cwd = ref::ExeFor<h3::game::CreatureWindowExeData>();
            if (h3::game::LoadCreatureWindow(exe, cwd, creatureWindow)) tables.creatureWindow = &creatureWindow;
            tables.exe = &exe;
            tables.creatureTraits = cwd.traits;
            tables.creatureStatic = cwd.pointerSprites;  // uitest21: rows 555..603
            tables.creatureAdvNames = cwd.advNameTables;  // uitest22: row -596
        }
        cm = ImageNewManager(kCombatManagerSize);
        heroes[0] = ImageNew(h3::game::kHeroStateSize);
        heroes[1] = ImageNew(h3::game::kHeroStateSize);
        savedCm = *At<uint32_t>(ca::kCombatManager);
        savedQuick = *At<uint32_t>(ca::kQuickCombat);
        savedNetwork = *At<uint32_t>(ca::kNetwork);
        *At<uint32_t>(ca::kCombatManager) = uint32_t(uintptr_t(cm));
        *At<uint32_t>(ca::kQuickCombat) = 1;
        *At<uint32_t>(ca::kNetwork) = 0;
        // The original byte (cov::Byte: under H3_COVERAGE an unvisited block start reads 0xCC, and writing that back
        // later leaves an int3 the coverage handler no longer owns - a fault in the next Chain Lightning).
        savedDelay = cov::Byte(uint32_t(uintptr_t(At<uint8_t>(ca::kDelay))));
        *At<uint8_t>(ca::kDelay) = 0xc3;  // RET: the pause between strikes (fastcall, no stack arguments)
        ok = true;
    }
    ~AttackStand() {
        if (ok) {
            *At<uint32_t>(ca::kCombatManager) = savedCm;
            *At<uint32_t>(ca::kQuickCombat) = savedQuick;
            *At<uint32_t>(ca::kNetwork) = savedNetwork;
            *At<uint8_t>(ca::kDelay) = savedDelay;
            Put32(Game() + ca::kTowns, 0);
        }
        h3mtest::PurgeRefCache("HeroSpec.txt");
    }
    uint8_t* Game() { return st.gameObj.data(); }
    // WriteWorld makes every fourth battle a network one (the hidden battles' tests only: a visible battle would turn
    // hidden by the players' words).
    bool networkBattles = false;
    // WriteWorld's network battles: the players whose quick-combat word (+0xe4) it set, and their old words.
    int32_t quickWordPlayer[2] = {-1, -1};
    uint32_t quickWordSaved[2] = {};
    uint8_t* Stack(int side, int index) {
        return cm + kStacksOffset + (size_t(side) * kStacksPerSide + size_t(index)) * kBattleStackSize;
    }
    uint8_t* Stack(StackRef r) { return Stack(r.side, r.index); }
    StackRef RefOf(uint32_t p) const {
        StackRef r;
        if (p == 0) return r;
        const int32_t flat = int32_t((p - uint32_t(uintptr_t(cm)) - kStacksOffset) / kBattleStackSize);
        r.side = int8_t(flat / kStacksPerSide);
        r.index = int8_t(flat % kStacksPerSide);
        return r;
    }
    CombatContext Context(const BattleField& f, int32_t mapKind) const {
        CombatContext c;
        c.field = &f;
        c.tables = &tables;
        c.creatures = &stats;
        c.spells = &db.spells;
        c.constants = &constants;
        c.attack = &attack;
        c.mapKind = mapKind;
        return c;
    }
};

// A battle with its heroes (the field points at them): copies redirect the hero pointers.
struct World {
    Battle b;
    HeroState heroes[2];
    bool hasHero[2] = {};
    std::vector<uint8_t> town;  // the image's town record (+4 type)
    bool network = false;       // WriteWorld: a network battle (g_remoteOn) in the image
    World() = default;
    World(const World& o) : b(o.b), town(o.town) { *this = o; }
    World& operator=(const World& o) {
        b = o.b;
        town = o.town;
        network = o.network;
        for (int k = 0; k < 2; ++k) {
            heroes[k] = o.heroes[k];
            hasHero[k] = o.hasHero[k];
            b.field.heroes[size_t(k)] = hasHero[k] ? &heroes[k] : nullptr;
        }
        return *this;
    }
};

// A stand-in for an obstacle's DEF: removeObstacle calls its vtable slot 1 (release) and stores NULL.
// An obstacle's sprite: the release (vftable slot 1) and what drawObstacle reads for the drawing extent (CSprite
// +0x1c the sequences, +0x28 their count, +0x2c the valid mask, +0x30 / +0x34 the size; a sequence's frame count at
// +0).
struct FakeObstacleDef {
    virtual void Unused() {}
    virtual void Release() { ++released; }
    int released = 0;
    uint8_t unused8[0x14] = {};
    const int32_t* const* sequences = &sequence;
    uint8_t unused20[8] = {};
    int32_t sequenceCount = 1;
    const int32_t* validMask = &valid;
    int32_t width = 60, height = 50;
    int32_t frames = 1, valid = 1;
    const int32_t* sequence = &frames;
};
static_assert(offsetof(FakeObstacleDef, sequences) == 0x1c && offsetof(FakeObstacleDef, height) == 0x34);

// A bias RandomWorld applies after its own draws, from its own random stream (the tests' sequences stay as they
// are): states the plain generator draws seldom. Diff_Combat_Biased (diff_combat_cov7.cpp) runs the random battle
// tests again under each. Bits: 1 many stacks hypnotized or berserk; 2 single-hex stacks moved to the edge columns
// (0 and 16, the war machines' cells); 4 stacks of one creature, unhurt; 8 zero speed, damage, shots, hit points
// lost.
extern int g_bias;
// 16 war machines, arrow towers (off the grid) and regenerating creatures among the stacks, dead stacks to remove.
enum : int { kBiasHypnotized = 1, kBiasEdges = 2, kBiasOnes = 4, kBiasZeros = 8, kBiasMachines = 16 };

extern const int32_t kSpecial[];  // the creatures the attack code treats specially, picked often
extern const size_t kSpecialCount;
HeroState RandomHero(std::mt19937& r);
// Parity P4 (refusals are failures on real data): the hero as an ordinary game holds it, drawn from rh (the callers'
// own stream, so their sequences stay as they were): its class from the hero table, level 1..40, at most 8 secondary
// skills of level 1..3 (positions 1..n), primary skills 0..30 (power and knowledge from 1), spell points 0..150,
// spells known 0/1 (only 0..69), artifacts of the table (none disabled), luck and morale bonuses -3..3, no flags but
// the boat and the stables bits, an army of real creatures. Fields a battle does not read are left as they are.
void MakeHeroInRange(std::mt19937& rh, const AttackStand& s, HeroState& h);
// A creature an ordinary army holds: 0..144 without the four unused rows (122, 124, 126, 128).
int32_t RealCreature(uint32_t v);
void PutHero(uint8_t* e, const HeroState& h);
float RandomFloat(std::mt19937& r);
BattleStack RandomStack(std::mt19937& r, const std::vector<CreatureStats>& stats, int side, int index);
// A random battle: stacks of both sides on free cells (columns 1..15), some off the grid or gone, links between
// them, dead lists, heroes (and an owner with towns), the combat manager flags.
void RandomWorld(std::mt19937& r, const AttackStand& s, World& w);
// Parity P4: RandomWorld's battle made one an ordinary game can hold (ri: the caller's own stream). The heroes through
// MakeHeroInRange; every stack of the counted slots a real creature (not the four unused rows nor a war machine) with
// its table row (no flipped flags, attack and defence the row's plus up to 20, hit points the row's, shots up to the
// row's), 1..count troops, the top one's loss below its hit points, the active spells' queue and count consistent;
// the stacks off the grid only where RandomWorld put them (a tower position or gone); no dead lists, links or clones;
// the obstacle bits only "blocked"; a siege only with a town; the current stack a living one on the grid.
// false: no living stack on the grid (the caller draws another battle).
bool MakeWorldInRange(std::mt19937& ri, const AttackStand& s, World& w);
void WriteLinks(uint8_t* v, const std::vector<StackRef>& refs, AttackStand& s);
std::vector<StackRef> ReadLinks(const uint8_t* v, const AttackStand& s);
// The model's non-container fields of the combat manager into a buffer (the image's layout).
void SerializeBattle(const Battle& b, uint8_t* cm, uint32_t cmAddress);
// Frees the image's containers of the previous battle (deque blocks, link vectors).
void ReleaseContainers(AttackStand& s);
void WriteWorld(AttackStand& s, World& w);
// The whole combat manager against the model (the containers by content, the update rectangle excluded), and the
// heroes.
// extra: writes what the model holds beyond SerializeBattle into the expected bytes; skip: offsets not compared.
std::string DiffWorld(AttackStand& s, const World& w, const std::vector<uint8_t>& before,
                      const std::function<void(uint8_t*)>& extra = {}, const std::function<bool(uint32_t)>& skip = {});
std::vector<uint8_t> Snapshot(const AttackStand& s);
// A stack on the grid of the given side (or any), else null.
StackRef PickStack(std::mt19937& r, const Battle& b, int side = -1);
// A direction from the stack to an adjacent stack (an enemy when possible), -1 if none.
int32_t PickDirection(std::mt19937& r, const Battle& b, StackRef self, bool enemyOnly);
// Move an enemy stack next to `self` (so that attacks find targets).
void BringEnemy(std::mt19937& r, World& w, StackRef self);

// A battle's level-ups happen outside game::newMap (g_inSetup 0): an owned hero's skill choice weighs its army. The
// image's g_inSetup is cleared while this lives; lev gets inSetup 0, the players' local-human flags and AI gold values
// from the image, and the school valuation (SchoolValue with the stand's tables, the heroes off the map).
struct OutsideSetup {
    uint8_t* flag;
    uint8_t saved;
    OutsideSetup(AttackStand& s, h3::game::HeroLevelWorld& lev);
    ~OutsideSetup() { *flag = saved; }
    // The image's state of the players may change between battles: read it again.
    static void Read(AttackStand& s, h3::game::HeroLevelWorld& lev);
};

}  // namespace combat_stand
