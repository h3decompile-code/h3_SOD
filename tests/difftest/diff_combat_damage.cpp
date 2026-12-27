// Diff tests of the battle stack and the damage code (h3/combat/*): the image runs its own army / hero / combatManager
// functions on records we write into its memory (a combat manager buffer its global points at, the stacks in it, hero
// records, its own trait tables loaded by its loaders); our side runs the port on the same values. Every comparison
// covers the return value, the whole stack records (the active-spell deque by content) and the RNG afterwards.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include "difftest/boundary.h"
#include "difftest/coverage.h"
#include "difftest/throw_catch.h"
#include "difftest/h3m_stand.h"
#include "h3/combat/battle_stack.h"
#include "h3/combat/damage.h"
#include "h3/core/refusal.h"
#include "h3/game/database.h"
#include "h3/game/hero_level.h"
#ifdef H3_HD_STAND
#include "h3/ui/combat/sodsp_hints.h"
#endif
#include "test.h"
#include "difftest/leak_trace.h"
#include "difftest/rng_trace.h"

using namespace h3::combat;
using h3::game::HeroState;
using h3mtest::At;
using h3mtest::Ptr;
using h3mtest::U32At;

namespace {
namespace cd {
constexpr ref::Addr kNew = {0x617492, 0x616532};            // cdecl operator new(size)
constexpr ref::Addr kSrand = {0x61841f, 0x6174af};
constexpr ref::Addr kRand = {0x61842c, 0x6174bc};
constexpr ref::Addr kStrInit = {0x404130, 0x4040f0};        // thiscall H3String::Init(bool free) (tidy)
constexpr ref::Addr kArmyCtor = {0x43cf70, 0x43d7f0};       // thiscall army::army()
constexpr ref::Addr kInitialize = {0x43d450, 0x43dcd0};     // thiscall army::initialize(type, count, hero, side, idx, pos)
constexpr ref::Addr kInit = {0x43d5d0, 0x43de50};           // thiscall army::init(... , slot)
constexpr ref::Addr kSetLuck = {0x43dc40, 0x43e4c0};        // thiscall (hero, group, town, hero2, group2, terrain)
constexpr ref::Addr kSetMorale = {0x43dd20, 0x43e5a0};      // thiscall (hero, group, town, hero2, group2, terrain, u8)
constexpr ref::Addr kAdjAttack = {0x442130, 0x4429b0};      // thiscall (enemy, bool shooting) -> int
constexpr ref::Addr kAttackMod = {0x442270, 0x442af0};
constexpr ref::Addr kAdjDefense = {0x4422b0, 0x442b30};     // thiscall (attacker, bool defending) -> int
constexpr ref::Addr kDefenseMod = {0x442380, 0x442c00};     // thiscall () -> int
constexpr ref::Addr kAvgDamage = {0x442410, 0x442c90};      // thiscall () -> double
constexpr ref::Addr kAvgDamageAgainst = {0x4424a0, 0x442d20};  // thiscall (target&, bool, count, bool, hexes) -> int
constexpr ref::Addr kBaseDamage = {0x442e80, 0x443700};     // thiscall (u8 average) -> int
constexpr ref::Addr kAttackerBonus = {0x443040, 0x4438c0};  // thiscall (base, bool, target, bool hint, hexes) -> int
constexpr ref::Addr kDamageBonuses = {0x443560, 0x443de0};  // thiscall (base, bool, target, bool simulate, hexes) -> int
constexpr ref::Addr kAtkReduction = {0x4438b0, 0x444130};   // thiscall (target, bool) -> double
constexpr ref::Addr kDefReduction = {0x443ab0, 0x444330};   // thiscall (bool) -> double
constexpr ref::Addr kEstimated = {0x443b50, 0x4443d0};      // thiscall (target, base, bool, hexes) -> int
constexpr ref::Addr kAdjustDamage = {0x443c60, 0x4444e0};   // thiscall (target, base, bool, bool, hexes, int*) -> int
constexpr ref::Addr kDamage = {0x443db0, 0x444630};         // thiscall (amount) -> killed
constexpr ref::Addr kCancelSpell = {0x444230, 0x444ab0};    // thiscall (spell)
constexpr ref::Addr kPreview = {0x492f50, 0x4931a0};        // fastcall (H3String* out, army*, target, bool, hexes)
constexpr ref::Addr kStatBonuses = {0x4e6390, 0x4e6070};    // thiscall hero::(creature, info*)
constexpr ref::Addr kArchery = {0x4e43d0, 0x4e40b0};        // thiscall hero::() -> float
constexpr ref::Addr kOffense = {0x4e4520, 0x4e4200};
constexpr ref::Addr kArmorer = {0x4e4580, 0x4e4260};
constexpr ref::Addr kSpellBonus = {0x4e6260, 0x4e5f40};     // thiscall hero::(spell, level, base) -> int
constexpr ref::Addr kSorcery = {0x4e59d0, 0x4e56b0};        // thiscall hero::(spell, damage, army*) -> int
constexpr ref::Addr kCreatureSpell = {0x44b180, 0x44ba10};  // fastcall (damage, spell, creature) -> int
constexpr ref::Addr kProtection = {0x5a7ec0, 0x5a8000};     // stdcall (damage, spell, army*) -> int
constexpr ref::Addr kSpellOnTarget = {0x5a7bf0, 0x5a7d30};  // thiscall cm::(damage, spell, hero, hero, army*, bool)
constexpr ref::Addr kFireShield = {0x4225c0, 0x4224f0};     // thiscall cm::(damage, attacker, defender, health) -> int
constexpr ref::Addr kInMoat = {0x4699a0, 0x469f50};         // thiscall cm::(hex, int*) -> u8
constexpr ref::Addr kThroughWall = {0x4670f0, 0x4676a0};    // thiscall cm::(army*, from, to) -> u8
constexpr ref::Addr kNotOptimal = {0x4671e0, 0x467790};     // thiscall cm::(army*, army*) -> u8
constexpr ref::Addr kLineOfSight = {0x467420, 0x4679d0};    // thiscall cm::(from, to) -> u8
constexpr ref::Addr kHidden = {0x46a080, 0x46a630};         // thiscall cm::() -> u8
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
// .rdata constants.
constexpr ref::Addr kAttackStepA = {0x63ac58, 0x639c38};
constexpr ref::Addr kAttackCapA = {0x63ac28, 0x639c08};
constexpr ref::Addr kOneDA = {0x63ac50, 0x639c30};
constexpr ref::Addr kDefenseStepA = {0x63b8c0, 0x63a8a0};
constexpr ref::Addr kDefenseFloorA = {0x63b8b8, 0x63a898};
constexpr ref::Addr kHalfA = {0x63ac70, 0x639c50};
constexpr ref::Addr kHundredA = {0x63a698, 0x639678};
constexpr ref::Addr kTwoA = {0x63ac40, 0x639c20};
constexpr ref::Addr kSpellBonusStepA = {0x63ac08, 0x639be8};
constexpr ref::Addr kLevelStepA = {0x63eae4, 0x63dac4};
constexpr ref::Addr kOneFA = {0x63b6e0, 0x63a6c0};
constexpr ref::Addr kBowstringA = {0x63b8d0, 0x63a8b0};
constexpr ref::Addr kAngelFeatherA = {0x63eb28, 0x63db08};
constexpr ref::Addr kOrbFactorA = {0x63eb30, 0x63db10};
constexpr ref::Addr kBehemothA = {0x63b8b0, 0x63a890};
constexpr ref::Addr kAncientBehemothA = {0x63b8ac, 0x63a88c};
constexpr ref::Addr kSultanA = {0x63b8b4, 0x63a894};
constexpr ref::Addr kZeroFA = {0x63ac64, 0x639c44};
constexpr ref::Addr kSightStepsA = {0x63d3f4, 0x63c3d4};
// Game object and combat manager fields.
constexpr uint32_t kMapKind = 0x1f698, kTutorial = 0x1f69d, kPlayers = 0x20ad0;
constexpr uint32_t kCmLand = 0x5394, kCmSiegeKind = 0x53a4, kCmMoat = 0x53a8, kCmSpecial = 0x53c0, kCmTown = 0x53c8;
constexpr uint32_t kCmHeroes = 0x53cc, kCmNotAi = 0x54a4, kCmHeroOwner = 0x54a8, kCmSiege = 0x132f4;
constexpr uint32_t kCmSquares = 0x1c4, kSquareSize = 0x70;
}  // namespace cd

bool Eng() { return ref::CurrentBuild() != ref::Build::Rus; }
template <class R, class... A>
R CallStd(uint32_t a, A... args) { return reinterpret_cast<R(__stdcall*)(A...)>(uintptr_t(a))(args...); }
void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
void* Vp(const void* p) { return const_cast<void*>(p); }

uint8_t* ImageNew(size_t size) {
    uint8_t* p = static_cast<uint8_t*>(ref::CallCdecl<void*>(cd::kNew, unsigned(size)));
    leaktrace::Track(p);
    std::memset(p, 0, size);
    return p;
}

void Seed(h3::Random& rng, uint32_t seed) {
    ref::CallCdecl<void>(cd::kSrand, seed);
    rng.Seed(seed);
}
bool SameRng(h3::Random& rng) { return rngtrace::SameRng(cd::kRand, rng); }

bool SameBits(double a, double b) { return std::memcmp(&a, &b, sizeof a) == 0; }
bool SameBits(float a, float b) { return std::memcmp(&a, &b, sizeof a) == 0; }

// The image's deque<int> at +0x420 by content (VC6: iterators {first, last, next, map} at +0x424 and +0x434).
std::vector<int32_t> ReadQueue(const uint8_t* e) {
    std::vector<int32_t> v;
    const int32_t* p = reinterpret_cast<const int32_t*>(Ptr(e + 0x42c));
    const int32_t* end = reinterpret_cast<const int32_t*>(Ptr(e + 0x428));
    const uint8_t* map = Ptr(e + 0x430);
    const int32_t* last = reinterpret_cast<const int32_t*>(Ptr(e + 0x43c));
    for (int guard = 0; p != last && guard < 100000; ++guard) {
        v.push_back(*p);
        if (++p == end) {
            map += 4;
            p = reinterpret_cast<const int32_t*>(Ptr(map));
            end = p + 1024;
        }
    }
    return v;
}

// A spell queue whose window slid to the end of its first block (cov19): a stack whose spells came and went many
// times over a long battle (each erase near the front moves the deque's start on; VC6 blocks hold 1024 ints). The
// first m entries end the first block, the rest begin the next one; the map has room on both sides. The image's
// deque<int> at +0x420: iterators {first, last, next, map} at +4 and +0x14, the map +0x24, its size +0x28, the count
// +0x2c. cancelIndividualSpell's search then walks into the next block (GOG 0x444810).
int g_queueSlide = 0;
void WriteSlidQueue(uint8_t* q, const std::vector<int32_t>& v, int32_t m) {
    const int32_t n = int32_t(v.size());
    uint8_t* blocks[2] = {ImageNew(0x1000), ImageNew(0x1000)};
    uint8_t* map = ImageNew(8 * 4);
    Put32(map + 3 * 4, uint32_t(uintptr_t(blocks[0])));
    Put32(map + 4 * 4, uint32_t(uintptr_t(blocks[1])));
    for (int32_t k = 0; k < n; ++k) {
        uint8_t* at = k < m ? blocks[0] + 4 * (1024 - m + k) : blocks[1] + 4 * (k - m);
        Put32(at, uint32_t(v[size_t(k)]));
    }
    Put32(q + 0x04, uint32_t(uintptr_t(blocks[0])));
    Put32(q + 0x08, uint32_t(uintptr_t(blocks[0] + 0x1000)));
    Put32(q + 0x0c, uint32_t(uintptr_t(blocks[0] + 4 * (1024 - m))));
    Put32(q + 0x10, uint32_t(uintptr_t(map + 3 * 4)));
    Put32(q + 0x14, uint32_t(uintptr_t(blocks[1])));
    Put32(q + 0x18, uint32_t(uintptr_t(blocks[1] + 0x1000)));
    Put32(q + 0x1c, uint32_t(uintptr_t(blocks[1] + 4 * (n - m))));
    Put32(q + 0x20, uint32_t(uintptr_t(map + 4 * 4)));
    Put32(q + 0x24, uint32_t(uintptr_t(map)));
    Put32(q + 0x28, 8);
    Put32(q + 0x2c, uint32_t(n));
}

// Our stack into an image record: every field, an empty deque refilled by the image's push_back (or laid across two
// blocks, every third queue of two or more), empty vectors.
void WriteStack(uint8_t* e, const BattleStack& s) {
    StackToBytes(s, e);
    std::memset(e + kSpellQueueOffset, 0, kSpellQueueSize);
    std::memset(e + kStackVectorsOffset, 0, kStackVectorsSize);
    if (s.spellQueue.size() >= 2 && ++g_queueSlide % 3 == 0) {
        WriteSlidQueue(e + kSpellQueueOffset, s.spellQueue,
                       1 + int32_t(uint32_t(g_queueSlide / 3) % uint32_t(s.spellQueue.size() - 1)));
        return;
    }
    for (int32_t id : s.spellQueue) ref::CallThis<void>(cd::kDequePush, Vp(e + kSpellQueueOffset), &id);
}

std::string DiffStack(const uint8_t* e, const BattleStack& s) {
    uint8_t buf[kBattleStackSize] = {};
    StackToBytes(s, buf);
    std::string out;
    for (const StackField& f : StackFields()) {
        if (std::memcmp(e + f.offset, buf + f.offset, f.size) == 0) continue;
        uint32_t k = 0;
        while (e[f.offset + k] == buf[f.offset + k]) ++k;
        char tmp[96];
        std::snprintf(tmp, sizeof tmp, "%s[+%u] %02x/%02x ", f.name, k, e[f.offset + k], buf[f.offset + k]);
        out += tmp;
    }
    if (ReadQueue(e) != s.spellQueue) out += "spellQueue ";
    return out;
}

// The stand: the image's trait tables by its own loaders (creatures, artifacts, spells, specialties), ours by our
// early-setup chain from the same files; a game object (pH3Main) and a combat manager buffer (pH3CombatManager) with
// two hero records; the battle is hidden (quick combat) so that no hint touches the combat dialog.
struct CombatStand {
    h3mtest::MapStand st;
    h3::res::ExeImage exe;
    h3::game::GameDatabase db;
    h3::game::HeroConstants heroConstants;
    CombatConstants constants;
    std::vector<CreatureStats> stats;
    h3::game::HeroTables tables;
    std::vector<uint8_t> creatureWindow, creatureWindowBelow;  // uitest22: the rows around the table
    uint8_t* cm = nullptr;
    uint8_t* heroes[2] = {};
    uint32_t savedCm = 0, savedQuick = 0, savedNetwork = 0;
    bool ok = false;

    CombatStand() : st(test::OriginalDir()) {
        if (!st.Ready()) return;
        if (!exe.Open(ref::ExePath())) return;
        const h3::game::ExeLayout layout = ref::ExeFor<h3::game::ExeLayout>();
        if (!h3::game::LoadEarlySetupData(st.rc, exe, layout, db, false)) return;
        if (!h3::game::LoadHeroConstants(exe, ref::ExeFor<h3::game::HeroExeData>(), heroConstants))
            return;
        if (!LoadCombatConstants(exe, ref::ExeFor<CombatExeData>(), constants)) return;
        ref::CallCdecl<void>(cd::kArtMasksCtor);
        ref::CallCdecl<void>(cd::kArtCombosCtor);
        for (ref::Addr init : {cd::kInitCreatures, cd::kInitArtifacts, cd::kInitSpells, cd::kInitSpecs})
            if (ref::CallFast<uint8_t>(init) != 1) return;
        const uint8_t* ct = Ptr(At<uint8_t>(cd::kCreaturesPtr));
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
        {  // uitest22: what the original reads for a creature type outside the table (game::CreatureRowAt)
            const h3::game::CreatureWindowExeData cwd = ref::ExeFor<h3::game::CreatureWindowExeData>();
            if (h3::game::LoadCreatureWindow(exe, cwd, creatureWindow)) tables.creatureWindow = &creatureWindow;
            if (h3::game::LoadCreatureWindowBelow(exe, cwd, creatureWindowBelow))
                tables.creatureWindowBelow = &creatureWindowBelow;
            tables.exe = &exe;
            tables.creatureTraits = cwd.traits;
            tables.creatureStatic = cwd.pointerSprites;
            tables.creatureAdvNames = cwd.advNameTables;
        }
        cm = ImageNew(kCombatManagerSize);
        heroes[0] = ImageNew(h3::game::kHeroStateSize);
        heroes[1] = ImageNew(h3::game::kHeroStateSize);
        savedCm = *At<uint32_t>(cd::kCombatManager);
        savedQuick = *At<uint32_t>(cd::kQuickCombat);
        savedNetwork = *At<uint32_t>(cd::kNetwork);
        *At<uint32_t>(cd::kCombatManager) = uint32_t(uintptr_t(cm));
        *At<uint32_t>(cd::kQuickCombat) = 1;
        *At<uint32_t>(cd::kNetwork) = 0;
        ok = true;
    }
    ~CombatStand() {
        if (ok) {
            *At<uint32_t>(cd::kCombatManager) = savedCm;
            *At<uint32_t>(cd::kQuickCombat) = savedQuick;
            *At<uint32_t>(cd::kNetwork) = savedNetwork;
        }
        h3mtest::PurgeRefCache("HeroSpec.txt");
    }
    uint8_t* Game() { return st.gameObj.data(); }
    uint8_t* Stack(int side, int index) {
        return cm + kStacksOffset + (size_t(side) * kStacksPerSide + size_t(index)) * kBattleStackSize;
    }
    CombatContext Context(const BattleField& f, int32_t mapKind) const {
        CombatContext c;
        c.field = &f;
        c.tables = &tables;
        c.creatures = &stats;
        c.spells = &db.spells;
        c.constants = &constants;
        c.mapKind = mapKind;
        return c;
    }
};

// The heroes' specialties replaced by random ones in the image's table and ours for the scope (restored after).
struct RandomSpecialties {
    CombatStand& s;
    std::vector<uint8_t> saved;
    std::vector<h3::game::HeroSpecialty> ours;
    RandomSpecialties(CombatStand& stand, std::mt19937& r) : s(stand), ours(stand.db.heroSpecialties) {
        uint8_t* t = const_cast<uint8_t*>(Ptr(At<uint8_t>(cd::kSpecPtr)));
        saved.assign(t, t + h3::game::kHeroCount * 0x28);
        static const int32_t kSkills[] = {1, 22, 23, 25, 2, 0};
        static const int32_t kSpells[] = {13, 15, 41, 43, 44, 45, 46, 47, 48, 51, 53, 55, 29, 14, 16, 0, 80};
        static const int32_t kCreatures[] = {0x70, 0x71, 0x72, 0x73, 0x92, 0x0a, 0x1a, 0x53, 0x96, 0x9b, 0x8a};
        for (int i = 0; i < h3::game::kHeroCount; ++i) {
            h3::game::HeroSpecialty& p = ours[size_t(i)];
            if (r() % 4 == 0) {  // keep the real one
                uint8_t* e = t + size_t(i) * 0x28;
                Put32(e, uint32_t(p.type));
                continue;
            }
            static const int32_t kTypes[] = {0, 1, 3, 4, 5, 7, 2, 6};
            p.type = kTypes[r() % 8];
            switch (p.type) {
            case 0: p.bonusId = kSkills[r() % 6]; break;
            case 3: p.bonusId = kSpells[r() % 17]; break;
            case 1:
            case 4: p.bonusId = r() % 2 ? kCreatures[r() % 11] % h3::game::kCreatureCount : int32_t(r() % 150); break;
            default: p.bonusId = int32_t(r() % 150); break;
            }
            p.attackBonus = int32_t(r() % 8) - 2;
            p.defenseBonus = int32_t(r() % 8) - 2;
            p.damageBonus = int32_t(r() % 5);
            uint8_t* e = t + size_t(i) * 0x28;
            Put32(e + 0x00, uint32_t(p.type));
            Put32(e + 0x04, uint32_t(p.bonusId));
            Put32(e + 0x08, uint32_t(p.attackBonus));
            Put32(e + 0x0c, uint32_t(p.defenseBonus));
            Put32(e + 0x10, uint32_t(p.damageBonus));
        }
        s.tables.specialties = &ours;
    }
    ~RandomSpecialties() {
        uint8_t* t = const_cast<uint8_t*>(Ptr(At<uint8_t>(cd::kSpecPtr)));
        std::memcpy(t, saved.data(), saved.size());
        s.tables.specialties = &s.db.heroSpecialties;
    }
};

// A hero as the combat code reads it: id 0..155, levels of Archery/Offense/Armorer/Sorcery/Artillery mostly 0..3
// (sometimes any byte: the factor tables are read past their ends), body artifacts with the bows, orbs, speed and
// health ones and combinations, primary attack/defense of any byte.
HeroState RandomHero(std::mt19937& r) {
    uint8_t raw[h3::game::kHeroStateSize];
    for (uint8_t& b : raw) b = uint8_t(r());
    HeroState h;
    h3::game::HeroFromBytes(raw, h);
    h.biography.clear();
    h.id = int32_t(r() % h3::game::kHeroCount);
    h.level = int16_t(r() % 6 == 0 ? int16_t(r()) : int16_t(r() % 40));
    for (int8_t& s : h.secSkill) s = int8_t(r() % 10 == 0 ? int8_t(r()) : int8_t(r() % 4));
    for (int k = 0; k < 4; ++k) h.primarySkill[k] = int8_t(r() % 5 == 0 ? int8_t(r()) : int8_t(r() % 30));
    // Round 8: one hero in eight with a hex-edited attack above 99 (getEstimatedDamage's ballista clamps at 99).
    if (h.id % 8 == 3) h.primarySkill[0] = int8_t(100 + h.id % 28);
    static const int32_t kUseful[] = {60, 61, 62, 79, 80, 81, 82, 84, 85, 91, 94, 95, 96, 97, 69, 99, 127, 131, 137, 129, 133};
    for (int k = 0; k < h3::game::kArtifactSlotCount; ++k) {
        h3::game::HeroArtifact& a = h.bodyArtifacts[k];
        const uint32_t pick = r() % 6;
        a.id = pick < 2 ? -1 : pick < 4 ? kUseful[r() % 21] : int32_t(r() % h3::game::kArtifactCount);
        a.extra = -1;
    }
    return h;
}

void PutHero(uint8_t* e, const HeroState& h) {
    std::vector<uint8_t> buf(h3::game::kHeroStateSize, 0);
    h3::game::HeroToBytes(h, buf.data());
    std::memset(buf.data() + h3::game::kHeroBiographyOffset, 0, 16);
    std::memcpy(e, buf.data(), buf.size());
}

float RandomFloat(std::mt19937& r) {
    static const float kValues[] = {0.0f, 0.5f, 0.3f, 1.5f, 1.0f, 0.75f, 0.2f, 0.1f, 2.0f, 0.25f};
    if (r() % 6 == 0) return float(int32_t(r() % 4000) - 1000) / 997.0f;
    return kValues[r() % 10];
}

// A stack in a state the damage code can meet: the creature's record (sometimes with flags flipped), a count, a
// position, some active spells with their values, a side; the rest random. Resource handles and containers empty.
BattleStack RandomStack(std::mt19937& r, const std::vector<CreatureStats>& stats, int side, int index) {
    uint8_t raw[kBattleStackSize];
    for (uint8_t& b : raw) b = uint8_t(r());
    BattleStack s;
    StackFromBytes(raw, s);
    static const int32_t kSpecial[] = {10, 11, 0, 1, 0x0c, 0x0d, 0x36, 0x37, 0x24, 0x25, 0x34, 0x35, 0x29, 0x53, 0x70, 0x71,
                                       0x72, 0x73, 0x7b, 0x7d, 0x7f, 0x81, 0x78, 0x79, 0x60, 0x61, 0x43, 0x92, 0x95, 0x89,
                                       0x88, 0x22, 0x23, 0x20, 0x21, 0x74, 0x75, 0x8a, 0x4e, 0x4f, 4, 5, 0x18, 0x19};
    // Boundary values (boundary.h): K - 1, K, K + 1 of the constants the damage functions compare with.
    static const std::vector<uint32_t> kDamageFunctions = {
        ref::Addr{0x442130, 0}, ref::Addr{0x442270, 0}, ref::Addr{0x4422b0, 0}, ref::Addr{0x442380, 0}, ref::Addr{0x442e80, 0},
        ref::Addr{0x443040, 0}, ref::Addr{0x443560, 0}, ref::Addr{0x4438b0, 0}, ref::Addr{0x443b50, 0}, ref::Addr{0x4225c0, 0}};
    static const bv::Field kType(kDamageFunctions, 0, h3::game::kCreatureCount - 1);
    static const bv::Field kCount(kDamageFunctions, 0, 3000);
    static const bv::Field kHexes(kDamageFunctions, 0, 20);
    s.type = kType(r, r() % 2 ? kSpecial[r() % 44] : int32_t(r() % h3::game::kCreatureCount));
    s.info = stats[size_t(s.type)];
    if (r() % 4 == 0) s.info.flags ^= 1u << (r() % 32);
    if (r() % 6 == 0) s.info.flags ^= kShooter;
    if (r() % 8 == 0) s.info.flags ^= kDoubleWide;
    if (s.info.hitPoints < 1) s.info.hitPoints = 1;
    if (r() % 5 == 0) s.info.hitPoints = int32_t(1 + r() % 300);
    s.info.attack = r() % 5 == 0 ? int32_t(r() % 90) : s.info.attack + int32_t(r() % 20);
    s.info.defence = r() % 5 == 0 ? int32_t(r() % 90) : s.info.defence + int32_t(r() % 20);
    if (r() % 5 == 0) {
        s.info.damageLow = int32_t(r() % 60);
        s.info.damageHigh = s.info.damageLow + int32_t(r() % 30) - (r() % 5 == 0 ? 10 : 0);
    }
    if (r() % 6 == 0) s.info.level = int32_t(r() % 7);
    s.count = kCount(r, int32_t(r() % 5 == 0 ? r() % 3 : 1 + r() % (r() % 3 ? 30 : 3000)));
    s.healthLost = s.info.hitPoints > 1 ? int32_t(r() % uint32_t(s.info.hitPoints)) : 0;
    s.side = side;
    s.sideIndex = index;
    s.position = int32_t(r() % kHexCount);
    s.orientation = r() % 3 ? 1 - side : int32_t(r() % 2);
    for (uint32_t& h : s.resources) h = 0;
    for (int k = 0; k < kSpellSlots; ++k) s.spellDuration[k] = r() % 7 == 0 ? int32_t(1 + r() % 3) : 0;
    if (r() % 4 == 0) s.spellDuration[kSpellHypnotize] = 0;
    s.activeSpellCount = int32_t(r() % 6);
    s.spellQueue.clear();
    for (int k = int(r() % 5); k > 0; --k)
        s.spellQueue.push_back(r() % 2 ? int32_t(r() % kSpellSlots) : (r() % 3 == 0 ? kSpellBlind : r() % 2 ? kSpellStoneGaze : kSpellParalyze));
    s.isLucky = int32_t(r() % 3 == 0 ? 1 : r() % 4 == 0 ? int32_t(r() % 5) - 2 : 0);
    s.slayerType = int32_t(r() % 6) - 1;
    s.blessDamage = int32_t(r() % 10);
    s.curseDamage = int32_t(r() % 10);
    s.bloodlust = int32_t(r() % 7);
    s.precision = int32_t(r() % 7);
    s.fortune = int32_t(r() % 4);
    s.misfortune = int32_t(r() % 4);
    s.mirth = int32_t(r() % 4);
    s.sorrow = int32_t(r() % 4);
    s.counterstrike = int32_t(r() % 3);
    s.hexesTraveled = kHexes(r, int32_t(r() % 3 == 0 ? r() % 20 : 0));
    s.frenzyMultiplier = RandomFloat(r);
    s.blindEffect = RandomFloat(r);
    s.fireShieldEffect = RandomFloat(r);
    s.protectAir = RandomFloat(r);
    s.protectFire = RandomFloat(r);
    s.protectWater = RandomFloat(r);
    s.protectEarth = RandomFloat(r);
    s.shieldEffect = RandomFloat(r);
    s.airShieldEffect = RandomFloat(r);
    s.blinded = uint8_t(r() % 5 == 0);
    s.paralyzed = uint8_t(r() % 5 == 0);
    s.luck = int32_t(r() % 7) - 3;
    return s;
}

// A random battlefield: heroes on either side (or none), terrain, moat/town/siege state and walls; written into the
// image's combat manager as well.
struct FieldSetup {
    BattleField f;
    HeroState heroes[2];
    std::vector<uint8_t> town;
};
void RandomField(std::mt19937& r, CombatStand& s, FieldSetup& out) {
    BattleField& f = out.f;
    f = BattleField{};
    for (int k = 0; k < 2; ++k) {
        out.heroes[k] = RandomHero(r);
        f.heroes[size_t(k)] = r() % 5 ? &out.heroes[k] : nullptr;
    }
    f.landType = int32_t(r() % 10);
    f.siegeKind = int32_t(r() % 4);
    f.hasMoat = uint8_t(r() % 3 == 0 ? 1 + r() % 2 : 0);
    f.specialTerrain = int32_t(r() % 7);
    f.hasTown = f.hasMoat != 0 || r() % 2;
    f.townType = uint8_t(r() % 3 == 0 ? 7 : r() % 9);
    f.siege = int32_t(r() % 2);
    for (uint8_t& b : f.obstacleBits) b = uint8_t(r() % 3 == 0 ? r() % 8 : 0);
    f.hidden = true;
    uint8_t* cm = s.cm;
    for (int k = 0; k < 2; ++k) {
        PutHero(s.heroes[k], out.heroes[k]);
        Put32(cm + cd::kCmHeroes + 4 * k, f.heroes[size_t(k)] ? uint32_t(uintptr_t(s.heroes[k])) : 0);
    }
    Put32(cm + cd::kCmLand, uint32_t(f.landType));
    Put32(cm + cd::kCmSiegeKind, uint32_t(f.siegeKind));
    Put32(cm + cd::kCmMoat, f.hasMoat);
    Put32(cm + cd::kCmSpecial, uint32_t(f.specialTerrain));
    out.town.assign(0x168, 0);
    out.town[4] = f.townType;
    Put32(cm + cd::kCmTown, f.hasTown ? uint32_t(uintptr_t(out.town.data())) : 0);
    Put32(cm + cd::kCmSiege, uint32_t(f.siege));
    for (int i = 0; i < kHexCount; ++i) cm[cd::kCmSquares + size_t(i) * cd::kSquareSize + 0x10] = f.obstacleBits[size_t(i)];
}

// The range as the hint shows it: SoD_SP's LoHook 0x493053 (ours a level above DamagePreview, in the combat manager's
// EstimatedDamageText) doubles it for a stack that strikes twice, by the command the image's combat manager holds.
void ShownRange([[maybe_unused]] const BattleStack& a, [[maybe_unused]] std::pair<int32_t, int32_t>& range) {
#ifdef H3_HD_STAND
    static h3::combat::Battle b;
    constexpr uint32_t kLastCommand = 0x132dc;
    std::memcpy(&b.lastCommand, *At<const uint8_t*>(cd::kCombatManager) + kLastCommand, 4);
    h3::ui::SodSpCaptureDamage(b, a, range.first, range.second);
#endif
}

struct Counter {
    int runs = 0, bad = 0, reported = 0;
    void Check(bool same, const std::string& what) {
        ++runs;
        if (same) return;
        ++bad;
        if (reported++ < 8) test::Fail(__FILE__, __LINE__, what);
    }
};

std::string Str(int64_t v) { return std::to_string(v); }

}  // namespace

// The field table covers the record but the containers; the constants and the exe tables equal the image's.
TEST(Diff_Combat_Layout) {
    uint32_t at = 0;
    for (const StackField& f : StackFields()) {
        if (at == kSpellQueueOffset) at += kSpellQueueSize;
        if (at == kStackVectorsOffset) at += kStackVectorsSize;
        if (f.offset != at) test::Fail(__FILE__, __LINE__, std::string("field ") + f.name + " is not at the expected offset");
        at = f.offset + f.size;
    }
    CHECK_EQ(at, uint32_t(kBattleStackSize));
    auto same = [](ref::Addr a, const void* v, size_t n) { return std::memcmp(At<void>(a), v, n) == 0; };
    CHECK(same(cd::kAttackStepA, &kAttackStep, 8));
    CHECK(same(cd::kAttackCapA, &kAttackCap, 8));
    CHECK(same(cd::kOneDA, &kOneD, 8));
    CHECK(same(cd::kDefenseStepA, &kDefenseStep, 8));
    CHECK(same(cd::kDefenseFloorA, &kDefenseFloor, 8));
    CHECK(same(cd::kHalfA, &kHalf, 8));
    CHECK(same(cd::kHundredA, &kHundred, 8));
    CHECK(same(cd::kTwoA, &kTwo, 8));
    CHECK(same(cd::kSpellBonusStepA, &kSpellBonusStep, 8));
    CHECK(same(cd::kLevelStepA, &kLevelStep, 4));
    CHECK(same(cd::kOneFA, &kOneF, 4));
    CHECK(same(cd::kBowstringA, &kBowstring, 4));
    CHECK(same(cd::kAngelFeatherA, &kAngelFeather, 4));
    CHECK(same(cd::kOrbFactorA, &kOrbFactor, 4));
    CHECK(same(cd::kBehemothA, &kBehemothFactor, 4));
    CHECK(same(cd::kAncientBehemothA, &kAncientBehemothFactor, 4));
    CHECK(same(cd::kSultanA, &kSultanFireShield, 4));
    CHECK(same(cd::kZeroFA, &kZeroF, 4));
    CHECK(same(cd::kSightStepsA, &kSightSteps, 4));
    const double third = 0.3;  // the literal computeAttackerDamageReduction stores (0x3fd3333333333333)
    CHECK(SameBits(third, kDefenseFloor));
    h3::res::ExeImage exe;
    if (!exe.Open(ref::ExePath())) SKIP("no exe");
    const CombatExeData d = ref::ExeFor<CombatExeData>();
    CombatConstants k;
    CHECK(LoadCombatConstants(exe, d, k));
    CHECK(std::memcmp(At<void>(d.archery - 512), k.archery, sizeof k.archery) == 0);
    CHECK(std::memcmp(At<void>(d.offense - 512), k.offense, sizeof k.offense) == 0);
    CHECK(std::memcmp(At<void>(d.armorer - 512), k.armorer, sizeof k.armorer) == 0);
    CHECK(std::memcmp(At<void>(d.sorcery - 512), k.sorcery, sizeof k.sorcery) == 0);
    CHECK(std::memcmp(At<void>(d.artillery - 512), k.artillery, sizeof k.artillery) == 0);
    CHECK(std::memcmp(At<void>(d.spellBonusA), k.spellBonusA, sizeof k.spellBonusA) == 0);
    CHECK(std::memcmp(At<void>(d.spellBonusB), k.spellBonusB, sizeof k.spellBonusB) == 0);
    CHECK(std::memcmp(At<void>(d.nativeTerrain - 4), k.nativeTerrain, sizeof k.nativeTerrain) == 0);
    CHECK(std::memcmp(At<void>(d.wallColumns), k.wallColumns, sizeof k.wallColumns) == 0);
    CHECK(std::memcmp(At<void>(d.moatA), k.moatA, sizeof k.moatA) == 0);
    CHECK(std::memcmp(At<void>(d.moatB), k.moatB, sizeof k.moatB) == 0);
    CHECK(std::memcmp(At<void>(d.berserkRadius - 512), k.berserkRadius, sizeof k.berserkRadius) == 0);
    CHECK(std::memcmp(At<void>(d.chainStrikes - 512), k.chainStrikes, sizeof k.chainStrikes) == 0);
    CHECK(std::memcmp(At<void>(d.quicksandCount - 512), k.quicksandCount, sizeof k.quicksandCount) == 0);
    CHECK(std::memcmp(At<void>(d.landMineCount - 512), k.landMineCount, sizeof k.landMineCount) == 0);
    CHECK(std::memcmp(At<void>(d.hypnotizeTurns - 512), k.hypnotizeTurns, sizeof k.hypnotizeTurns) == 0);
    CHECK(std::memcmp(At<void>(d.aiChainTargets - 512), k.aiChainTargets, sizeof k.aiChainTargets) == 0);
    for (uint32_t i = 0; i < 8; ++i)  // the records before the creature table, as the running image holds them
        CHECK_EQ(*At<int32_t>(d.creatureTable - (8 - i) * 0x74 + 0x4c), k.hitPointsBefore[i]);
    CHECK_EQ(k.hitPointsBefore[7], -1);
    for (const int32_t* t : {k.berserkRadius, k.chainStrikes, k.quicksandCount, k.landMineCount, k.hypnotizeTurns,
                             k.aiChainTargets})
        std::printf("  mastery table %d %d %d %d, then %d %d %d %d\n", t[128], t[129], t[130], t[131], t[132], t[133],
                    t[134], t[135]);
    std::printf("  %zu fields; archery %g %g %g %g, artillery %d %d %d %d, native terrain %d..%d\n", StackFields().size(),
                double(k.archery[128]), double(k.archery[129]), double(k.archery[130]), double(k.archery[131]),
                k.artillery[128], k.artillery[129], k.artillery[130], k.artillery[131], k.nativeTerrain[1], k.nativeTerrain[9]);
}

// army::army on random memory; army::initialize / army::init on random records (random heroes, specialties, terrain,
// map kinds); army::setLuck / setMorale without an armyGroup.
TEST(Diff_Combat_StackInit) {
    CombatStand s;
    if (!s.ok) SKIP("no game data");
    std::mt19937 r(5);
    Counter ctor, init, grid, luck;
    int native = 0, onGrid = 0, refused = 0, outside = 0, outsideRun = 0;  // uitest22: types outside the table
    for (int it = 0; it < test::Cases(4000); ++it) {
        // army::army.
        {
            uint8_t* e = s.Stack(0, 0);
            for (size_t k = 0; k < kBattleStackSize; ++k) e[k] = uint8_t(r());
            std::memset(e + 0x164, 0, 0x2c);  // released handles must be valid: none
            BattleStack ours;
            StackFromBytes(e, ours);
            ref::CallThis<void*>(cd::kArmyCtor, Vp(e));
            ConstructStack(ours);
            const std::string d = DiffStack(e, ours);
            ctor.Check(d.empty(), "army::army: " + d);
        }
        std::unique_ptr<RandomSpecialties> specs;
        if (it % 2) specs = std::make_unique<RandomSpecialties>(s, r);
        FieldSetup fs;
        RandomField(r, s, fs);
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + cd::kMapKind, uint32_t(mapKind));
        const CombatContext c = s.Context(fs.f, mapKind);
        const int side = int(r() % 2), index = int(r() % kStacksPerSide);
        uint8_t* e = s.Stack(side, index);
        BattleStack ours = RandomStack(r, s.stats, side, index);
        WriteStack(e, ours);
        int32_t type = int32_t(r() % h3::game::kCreatureCount);
        if (r() % 4 == 0) type = int32_t(0x70 + r() % 4);
        if (r() % 6 == 0) type = int32_t(4 + r() % 2);
        // uitest22 (a stream of its own): one case in five a type outside the table, as a hacked army's int16 slot
        // brings it: army::initialize copies the exe's row past akCreatureTypeTraits (ours: CreatureStatsAt) - the
        // windows around the table, the constant data, the static blocks (555, -596); unknown memory is refused by
        // ours and not run. Half of them on cursed ground (initialize then skips getNativeTerrain of the row's town).
        {
            std::mt19937 ro(uint32_t(it) * 2246822519u + 22u);
            if (ro() % 5 == 0) {
                static const int32_t kOutside[] = {-596, -595, -597, -1849, -1, -2, -8, -9, 150, 151, 160, 181, 182,
                                                   555, 556, 603, 0x7fff, -0x8000};
                type = kOutside[ro() % (sizeof kOutside / sizeof kOutside[0])];
                if (ro() % 2) {
                    fs.f.specialTerrain = 2;
                    Put32(s.cm + cd::kCmSpecial, 2);
                }
                ++outside;
            }
        }
        const int32_t count = int32_t(r() % 500);
        const HeroState* hero = fs.f.heroes[size_t(side)];
        const int32_t pos = r() % 3 ? int32_t(r() % kHexCount) : (r() % 2 ? -1 : int32_t(187 + r() % 5));
        const int32_t slot = int32_t(r() % 7);
        const bool full = r() % 2 == 0;  // army::init (else army::initialize)
        // Unicorns on the grid would run army::addAura (not ported); a double-wide stack must stay on the grid.
        if (full && pos >= 0 && pos < kHexCount && (type == 0x18 || type == 0x19)) continue;
        for (int i = 0; i < kHexCount; ++i) {
            uint8_t* sq = s.cm + cd::kCmSquares + size_t(i) * cd::kSquareSize;
            sq[0x18] = 0xff;
            sq[0x19] = 0xff;
            sq[0x1a] = 0xff;
        }
        fs.f.cellSide.fill(-1);
        fs.f.cellIndex.fill(-1);
        fs.f.cellSecondHex.fill(-1);
        BattleField field = fs.f;
        // Our side first decides whether the original is reproducible (a town past the native terrain table, a
        // creature-level specialty for a level -1 creature, a second hex outside the grid).
        BattleStack probe = ours;
        BattleField probeField = field;
        const std::optional<bool> ok =
            full ? InitStack(probe, type, count, hero, side, index, pos, slot, 0, probeField, c)
                 : InitializeStack(probe, type, count, hero, side, index, pos, 0, c);
        if (!ok) {
            ++refused;
            continue;
        }
        if (full)
            ref::CallThis<void>(cd::kInit, Vp(e), type, count, Vp(hero ? s.heroes[side] : nullptr), side, index, pos, slot);
        else
            ref::CallThis<void>(cd::kInitialize, Vp(e), type, count, Vp(hero ? s.heroes[side] : nullptr), side, index, pos);
        const uint32_t now = U32At(e + 0xfc);  // GameTime::get
        if (full)
            InitStack(ours, type, count, hero, side, index, pos, slot, now, field, c);
        else
            InitializeStack(ours, type, count, hero, side, index, pos, now, c);
        if (ours.onNativeTerrain) ++native;
        outsideRun += type < 0 || type >= h3::game::kCreatureCount;
        const std::string d = DiffStack(e, ours);
        init.Check(d.empty(), std::string(full ? "army::init" : "army::initialize") + " type " + Str(type) + ": " + d);
        if (full && pos >= 0 && pos < kHexCount) {
            ++onGrid;
            bool same = true;
            for (int i = 0; i < kHexCount; ++i) {
                const uint8_t* sq = s.cm + cd::kCmSquares + size_t(i) * cd::kSquareSize;
                same = same && int8_t(sq[0x18]) == field.cellSide[size_t(i)] && int8_t(sq[0x19]) == field.cellIndex[size_t(i)] &&
                       int8_t(sq[0x1a]) == field.cellSecondHex[size_t(i)];
            }
            grid.Check(same, "army::init grid, type " + Str(type) + " at " + Str(pos));
        }
        // setLuck / setMorale on the initialized stack.
        const HeroState* enemy = fs.f.heroes[size_t(1 - side)];
        const int32_t special = int32_t(r() % 7);
        ref::CallThis<void>(cd::kSetLuck, Vp(e), Vp(hero ? s.heroes[side] : nullptr), Vp(nullptr), Vp(nullptr),
                            Vp(enemy ? s.heroes[1 - side] : nullptr), Vp(nullptr), special);
        SetLuck(ours, hero, std::nullopt, enemy, special, c);
        ref::CallThis<void>(cd::kSetMorale, Vp(e), Vp(hero ? s.heroes[side] : nullptr), Vp(nullptr), Vp(nullptr),
                            Vp(enemy ? s.heroes[1 - side] : nullptr), Vp(nullptr), special, 0);
        SetMorale(ours, hero, std::nullopt, enemy, special, c);
        const std::string d2 = DiffStack(e, ours);
        luck.Check(d2.empty(), "setLuck/setMorale type " + Str(type) + " terrain " + Str(special) + ": " + d2);
    }
    Put32(s.Game() + cd::kMapKind, 0);
    std::printf("  army::army %d, initialize/init %d (native %d, on the grid %d, refused %d), luck/morale %d\n", ctor.runs,
                init.runs, native, onGrid, refused, luck.runs);
    std::printf("  uitest22: types outside the table %d, run (their row in the exe's data) %d\n", outside, outsideRun);
    CHECK(outsideRun > 0);
    CHECK_EQ(ctor.bad, 0);
    CHECK_EQ(init.bad, 0);
    CHECK_EQ(grid.bad, 0);
    CHECK_EQ(luck.bad, 0);
}

// The hero factors and spell helpers: Archery/Offense/Armorer, getHeroSpellBonus for every spell and creature level,
// Sorcery with the orbs, the creature spell modifiers, protection, modifySpellDamage, isHiddenBattle.
TEST(Diff_Combat_HeroFactors) {
    CombatStand s;
    if (!s.ok) SKIP("no game data");
    std::mt19937 r(17);
    Counter factors, bonus, sorcery, creatureSpell, protect, onTarget, hidden;
    for (int it = 0; it < test::Cases(3000); ++it) {
        std::unique_ptr<RandomSpecialties> specs;
        if (it % 3) specs = std::make_unique<RandomSpecialties>(s, r);
        FieldSetup fs;
        RandomField(r, s, fs);
        const CombatContext c = s.Context(fs.f, 2);
        const HeroState& h = fs.heroes[0];
        uint8_t* he = s.heroes[0];
        {
            const float a = ref::CallThis<float>(cd::kArchery, Vp(he));
            const float o = ref::CallThis<float>(cd::kOffense, Vp(he));
            const double m = ref::CallThis<double>(cd::kArmorer, Vp(he));
            factors.Check(SameBits(a, ArcheryFactor(h, c)) && SameBits(o, OffenseFactor(h, c)) && SameBits(m, ArmorerFactor(h, c)),
                          "factors, hero " + Str(h.id) + " archery " + Str(h.secSkill[1]) + " offense " + Str(h.secSkill[22]) +
                              " armorer " + Str(h.secSkill[23]));
        }
        for (int k = 0; k < 6; ++k) {
            const int32_t spell = int32_t(r() % 3 ? (*c.tables->specialties)[size_t(h.id)].bonusId : int32_t(r() % kSpellSlots));
            const int32_t level = int32_t(r() % 8) - (r() % 10 == 0 ? 1 : 0);
            const int32_t base = int32_t(r() % 5 == 0 ? int32_t(r() % 200000) - 100000 : int32_t(r() % 500));
            const std::optional<int32_t> ours = HeroSpellBonus(h, spell, level, base, c);
            if (!ours) continue;
            const int32_t img = ref::CallThis<int32_t>(cd::kSpellBonus, Vp(he), spell, level, base);
            bonus.Check(img == *ours, "getHeroSpellBonus spell " + Str(spell) + " level " + Str(level) + " base " + Str(base) +
                                          ": " + Str(img) + "/" + Str(*ours));
        }
        BattleStack target = RandomStack(r, s.stats, 1, 0);
        target.info.level = int32_t(r() % 7);
        uint8_t* te = s.Stack(1, 0);
        WriteStack(te, target);
        for (int k = 0; k < 4; ++k) {
            const int32_t spell = int32_t(r() % 3 ? (*c.tables->specialties)[size_t(h.id)].bonusId % kSpellSlots
                                                  : int32_t(r() % kSpellSlots));
            const int32_t dmg = int32_t(r() % 5 == 0 ? r() % 100000 : r() % 500);
            const bool withTarget = r() % 2;
            const std::optional<int32_t> ours = SorceryDamage(h, spell < 0 ? 0 : spell, dmg, withTarget ? &target : nullptr, c);
            if (!ours || spell < 0) continue;
            const int32_t img = ref::CallThis<int32_t>(cd::kSorcery, Vp(he), spell, dmg, Vp(withTarget ? te : nullptr));
            sorcery.Check(img == *ours, "sorcery spell " + Str(spell) + " damage " + Str(dmg) + ": " + Str(img) + "/" + Str(*ours));
        }
        for (int k = 0; k < 8; ++k) {
            const int32_t creature = int32_t(r() % 2 ? 0x20 + r() % 0x62 : r() % 256);
            const int32_t spell = int32_t(r() % 3 ? 0x10 + r() % 0x2a : r() % kSpellSlots);
            const int32_t dmg = int32_t(r() % 4 == 0 ? int32_t(r()) : int32_t(r() % 2000) - 100);
            const int32_t img = ref::CallFast<int32_t>(cd::kCreatureSpell, dmg, spell, creature);
            creatureSpell.Check(img == CreatureSpellDamage(dmg, spell, creature),
                           "creature spell damage " + Str(creature) + " spell " + Str(spell) + " damage " + Str(dmg));
        }
        for (int k = 0; k < 4; ++k) {
            const int32_t spell = int32_t(r() % kSpellSlots);
            const int32_t dmg = int32_t(r() % 3000);
            const bool withTarget = r() % 4 != 0;
            const int32_t img = CallStd<int32_t>(cd::kProtection, dmg, spell, Vp(withTarget ? te : nullptr));
            protect.Check(img == ProtectionDamage(dmg, spell, withTarget ? &target : nullptr, c),
                          "protection spell " + Str(spell) + " damage " + Str(dmg));
        }
        for (int k = 0; k < 4; ++k) {
            const int32_t spell = int32_t(r() % kSpellSlots);
            const int32_t dmg = int32_t(r() % 3000);
            const int caster = int(r() % 3);  // hero 0, hero 1 (as set up) or none
            const HeroState* ch = caster == 2 ? nullptr : fs.f.heroes[size_t(caster)];
            const bool withTarget = r() % 4 != 0;
            const std::optional<int32_t> ours = SpellDamageOnTarget(dmg, spell, ch, withTarget ? &target : nullptr, c);
            if (!ours) continue;
            const int32_t img = ref::CallThis<int32_t>(cd::kSpellOnTarget, Vp(s.cm), dmg, spell,
                                                       Vp(ch ? s.heroes[caster] : nullptr), Vp(nullptr),
                                                       Vp(withTarget ? te : nullptr), 0);
            onTarget.Check(img == *ours, "modifySpellDamage spell " + Str(spell) + " damage " + Str(dmg) + ": " + Str(img) +
                                             "/" + Str(*ours));
        }
        {
            HiddenBattleInput in;
            in.tutorial = uint8_t(r() % 4 == 0);
            in.network = int32_t(r() % 2);
            in.notAi[0] = uint8_t(r() % 3 ? 1 : 0);
            in.notAi[1] = uint8_t(r() % 3 ? 1 : 0);
            const int32_t owner[2] = {int32_t(r() % 8), int32_t(r() % 8)};
            in.playerFlag[0] = int32_t(r() % 2);
            in.playerFlag[1] = owner[1] == owner[0] ? in.playerFlag[0] : int32_t(r() % 2);
            in.quickCombat = int32_t(r() % 2);
            uint8_t* g = s.Game();
            g[cd::kTutorial] = in.tutorial;
            *At<int32_t>(cd::kNetwork) = in.network;
            *At<int32_t>(cd::kQuickCombat) = in.quickCombat;
            s.cm[cd::kCmNotAi] = in.notAi[0];
            s.cm[cd::kCmNotAi + 1] = in.notAi[1];
            for (int k = 0; k < 2; ++k) {
                Put32(s.cm + cd::kCmHeroOwner + 4 * k, uint32_t(owner[k]));
                Put32(g + cd::kPlayers + 0x168 * size_t(owner[k]) + 0xe4, uint32_t(in.playerFlag[k]));
            }
            const bool img = ref::CallThis<uint8_t>(cd::kHidden, Vp(s.cm)) != 0;
            hidden.Check(img == IsHiddenBattle(in), "isQuickCombat");
            g[cd::kTutorial] = 0;
            *At<int32_t>(cd::kNetwork) = 0;
            *At<int32_t>(cd::kQuickCombat) = 1;
        }
    }
    std::printf("  factors %d, getHeroSpellBonus %d, sorcery %d, creature spell damage %d, protection %d, "
                "modifySpellDamage %d, isQuickCombat %d\n",
                factors.runs, bonus.runs, sorcery.runs, creatureSpell.runs, protect.runs, onTarget.runs, hidden.runs);
    CHECK_EQ(factors.bad, 0);
    CHECK_EQ(bonus.bad, 0);
    CHECK_EQ(sorcery.bad, 0);
    CHECK_EQ(creatureSpell.bad, 0);
    CHECK_EQ(protect.bad, 0);
    CHECK_EQ(onTarget.bad, 0);
    CHECK_EQ(hidden.bad, 0);
}

// QR-Q8-5: hero::getHeroSpellBonus GOG 0x4e5ff0 by a creature level outside 0..6 (an edited CRTRAITS.TXT level): the
// Bloodlust/Precision/Weakness/Stone Skin/Prayer/Haste arm reads [level*4 + spellBonusA] and the Slayer arm
// [level*4 + spellBonusB] unchecked. Ours reads the exe's word where it lies in a section the program never writes and
// refuses elsewhere: each level gives the image's bonus, or ours refuses where the image faults or reads writable data.
TEST(Diff_Combat_SpellBonusLevels) {
    CombatStand s;
    if (!s.ok) SKIP("no game data");
    std::mt19937 r(0x4e5ff0);
    FieldSetup fs;
    RandomField(r, s, fs);
    const CombatContext c = s.Context(fs.f, 2);
    const HeroState& h = fs.heroes[0];
    uint8_t* he = s.heroes[0];
    std::vector<h3::game::HeroSpecialty> ours = s.db.heroSpecialties;
    uint8_t* row = const_cast<uint8_t*>(Ptr(At<uint8_t>(cd::kSpecPtr))) + size_t(h.id) * 0x28;
    uint8_t savedRow[0x28];
    std::memcpy(savedRow, row, sizeof savedRow);
    s.tables.specialties = &ours;
    std::vector<int32_t> levels = {7, 8, 13, -2, -1, 9, 10, 20, 50, 100, -3, -8, -50, -100, 1000, -1000};
    for (int k = 0; k < 40; ++k) levels.push_back(int32_t(r() % 200001) - 100000);
    for (int k = 0; k < 10; ++k) levels.push_back(int32_t(r()));
    static const int32_t kSpells[] = {43, 44, 45, 46, 48, 53, 55};
    int equal = 0, named = 0, refusedFaults = 0, refusedRuns = 0;
    for (int32_t spell : kSpells) {
        ours[size_t(h.id)].type = 3;  // a spell specialty
        ours[size_t(h.id)].bonusId = spell;
        Put32(row, 3);
        Put32(row + 4, uint32_t(spell));
        for (int32_t level : levels) {
            const int32_t base = int32_t(r() % 500);
            // A coverage run (H3_COVERAGE): the word the level reaches may lie in the image's code, where a block's
            // int3 would change what the image reads; it loses its int3s for good.
            if (cov::Active())
                for (const uint32_t va : {c.constants->spellBonusAVa, c.constants->spellBonusBVa})
                    cov::Disarm(va + uint32_t(level) * 4u, 4);
            const std::optional<int32_t> o = HeroSpellBonus(h, spell, level, base, c);
            int32_t img = 0;
            const uint32_t fault = throwcatch::CallGuarded(
                [&] { img = ref::CallThis<int32_t>(cd::kSpellBonus, Vp(he), spell, level, base); });
            const std::string what = "getHeroSpellBonus spell " + Str(spell) + " level " + Str(level) + ": image " +
                                     (fault ? std::string("faulted") : Str(img)) + ", ours " +
                                     (o ? Str(*o) : std::string("refused"));
            if (o) {
                if (fault || img != *o) test::Fail(__FILE__, __LINE__, what);
                else ++equal, named += level == 7 || level == 8 || level == 13 || level == -2;
            } else if (fault) {
                ++refusedFaults;
            } else {
                ++refusedRuns;  // a word of the writable .data: ours does not know what the game left there
            }
        }
    }
    std::memcpy(row, savedRow, sizeof savedRow);
    s.tables.specialties = &s.db.heroSpecialties;
    std::printf("  getHeroSpellBonus at levels outside 0..6: equal %d (levels 7, 8, 13, -2: %d), refused where the image "
                "faults %d, refused at writable data %d\n", equal, named, refusedFaults, refusedRuns);
    CHECK_EQ(named, 4 * 7);
    CHECK(refusedFaults > 0);
}

namespace {
// The image's damage hint string (getEstimatedDamage 0x492f50, fastcall with the result string in ECX).
std::string ImagePreview(uint8_t* a, uint8_t* t, bool shooting, int32_t hexes) {
    uint8_t str[16] = {};
    ref::CallFast<void*>(cd::kPreview, Vp(str), Vp(a), Vp(t), int32_t(shooting), hexes);
    const std::string v = h3mtest::VcStr(str);
    ref::CallThis<void>(cd::kStrInit, Vp(str), 1);
    return v;
}
}  // namespace

// The damage chain on random attacker/target pairs with random heroes, specialties, spells and battlefields: every
// function on its own (the RNG ones from the same seed), then army::damage and cancelIndividualSpell on the target.
TEST(Diff_Combat_Damage) {
    CombatStand s;
    if (!s.ok) SKIP("no game data");
    std::mt19937 r(29);
    h3::Random rng;
    Counter attack, defense, moat, sight, wall, range, base, bonus, bonuses, reduction, estimated, adjust, fire, average,
        preview, damage, cancel, records, rngs;
    int refused = 0, lucky = 0, plusBase = 0, kills = 0, throughWall = 0, notOptimal = 0, fireShields = 0;
    for (int it = 0; it < test::Cases(6000); ++it) {
        std::unique_ptr<RandomSpecialties> specs;
        if (it % 2) specs = std::make_unique<RandomSpecialties>(s, r);
        FieldSetup fs;
        RandomField(r, s, fs);
        const CombatContext c = s.Context(fs.f, 2);
        const int sa = int(r() % 2);
        BattleStack A = RandomStack(r, s.stats, sa, 0), T = RandomStack(r, s.stats, 1 - sa, 0);
        uint8_t* ea = s.Stack(0, 0);
        uint8_t* et = s.Stack(1, 0);
        WriteStack(ea, A);
        WriteStack(et, T);
        const bool shooting = r() % 2;
        const int32_t hexes = A.hexesTraveled;
        // Attack and defense.
        for (int k = 0; k < 2; ++k) {
            const BattleStack* enemy = r() % 4 ? &T : nullptr;
            const bool sh = r() % 2;
            const std::optional<int32_t> a = AdjustedAttack(A, enemy, sh, c);
            const std::optional<int32_t> am = AttackModifier(A, enemy, sh, c);
            if (!a || !am) {
                ++refused;
                continue;
            }
            const int32_t ia = ref::CallThis<int32_t>(cd::kAdjAttack, Vp(ea), Vp(enemy ? et : nullptr), int32_t(sh));
            const int32_t iam = ref::CallThis<int32_t>(cd::kAttackMod, Vp(ea), Vp(enemy ? et : nullptr), int32_t(sh));
            attack.Check(ia == *a && iam == *am, "attack type " + Str(A.type) + ": " + Str(ia) + "/" + Str(*a));
        }
        {
            const bool defending = r() % 2, withAttacker = r() % 4 != 0;
            const int32_t id = ref::CallThis<int32_t>(cd::kAdjDefense, Vp(et), Vp(withAttacker ? ea : nullptr), int32_t(defending));
            const int32_t od = AdjustedDefense(T, withAttacker ? &A : nullptr, defending, c);
            const int32_t idm = ref::CallThis<int32_t>(cd::kDefenseMod, Vp(et));
            defense.Check(id == od && idm == DefenseModifier(T, c).value_or(idm + 1),
                          "defense type " + Str(T.type) + " vs " + Str(A.type) + ": " + Str(id) + "/" + Str(od));
        }
        // Moat, line of sight, wall and range penalties.
        for (int k = 0; k < 4; ++k) {
            const int32_t hex = int32_t(r() % 2 ? r() % kHexCount : (r() % 2 ? 0x5e + r() % 2 : int32_t(r() % 200) - 10));
            const bool img = ref::CallThis<uint8_t>(cd::kInMoat, Vp(s.cm), hex, Vp(nullptr)) != 0;
            moat.Check(img == InMoat(hex, fs.f, s.constants), "isInMoat " + Str(hex));
            const int32_t from = int32_t(r() % kHexCount), to = int32_t(r() % kHexCount);
            const bool los = ref::CallThis<uint8_t>(cd::kLineOfSight, Vp(s.cm), from, to) != 0;
            sight.Check(los == InLineOfSight(from, to, fs.f, s.constants), "inLineOfSight " + Str(from) + " " + Str(to));
            const bool tw = ref::CallThis<uint8_t>(cd::kThroughWall, Vp(s.cm), Vp(ea), from, to) != 0;
            if (tw) ++throughWall;
            wall.Check(tw == ShotThroughWall(A, from, to, c), "shotIsThroughWall " + Str(from) + " " + Str(to));
        }
        {
            const bool no = ref::CallThis<uint8_t>(cd::kNotOptimal, Vp(s.cm), Vp(ea), Vp(et)) != 0;
            if (no) ++notOptimal;
            range.Check(no == ShotNotOptimal(A, T, c), "shotIsNotOptimal " + Str(A.position) + " " + Str(T.position));
        }
        // computeBaseDamage.
        int32_t baseValue = int32_t(r() % 3000);
        for (int avg = 0; avg < 2; ++avg) {
            Seed(rng, r());
            const std::optional<int32_t> b = BaseDamage(A, avg != 0, c, rng);
            if (!b) {
                ++refused;
                continue;
            }
            const int32_t ib = ref::CallThis<int32_t>(cd::kBaseDamage, Vp(ea), avg);
            base.Check(ib == *b, "computeBaseDamage type " + Str(A.type) + " count " + Str(A.count) + ": " + Str(ib) + "/" + Str(*b));
            rngs.Check(SameRng(rng), "computeBaseDamage rng");
            if (!avg && r() % 2) baseValue = *b;
        }
        // computeAttackerBonus / computeAttackerDamageBonuses.
        {
            const bool hint = r() % 2;
            const std::optional<int32_t> b = AttackerBonus(A, baseValue, shooting, &T, hint, hexes, c);
            if (b) {
                const int32_t ib = ref::CallThis<int32_t>(cd::kAttackerBonus, Vp(ea), baseValue, int32_t(shooting), Vp(et),
                                                          int32_t(hint), hexes);
                bonus.Check(ib == *b, "computeAttackerBonus " + Str(A.type) + " vs " + Str(T.type) + ": " + Str(ib) + "/" + Str(*b));
                if (A.isLucky > 0) ++lucky;
            } else {
                ++refused;
            }
            const bool simulate = r() % 3 == 0;
            Seed(rng, r());
            const std::optional<int32_t> bb = AttackerDamageBonuses(A, baseValue, shooting, T, simulate, hexes, c, rng);
            if (bb) {
                const int32_t ibb = ref::CallThis<int32_t>(cd::kDamageBonuses, Vp(ea), baseValue, int32_t(shooting), Vp(et),
                                                           int32_t(simulate), hexes);
                bonuses.Check(ibb == *bb, "computeAttackerDamageBonuses " + Str(A.type) + " vs " + Str(T.type) + ": " +
                                              Str(ibb) + "/" + Str(*bb));
                rngs.Check(SameRng(rng), "computeAttackerDamageBonuses rng");
                if (b && *bb != *b) ++plusBase;
            }
        }
        // The reductions.
        {
            const std::optional<double> red = AttackerDamageReduction(A, T, shooting, c);
            if (red) {
                const double ir = ref::CallThis<double>(cd::kAtkReduction, Vp(ea), Vp(et), int32_t(shooting));
                reduction.Check(SameBits(ir, *red), "computeAttackerDamageReduction " + Str(A.type) + " vs " + Str(T.type));
            }
            const double ird = ref::CallThis<double>(cd::kDefReduction, Vp(et), int32_t(shooting));
            reduction.Check(SameBits(ird, DefenderDamageReduction(T, shooting, c)), "computeDefenderDamageReduction " + Str(T.type));        }
        // getEstimatedDamage, adjustDamage (with and without the fire shield output, simulated or not).
        {
            const bool withTarget = r() % 8 != 0;
            const std::optional<int32_t> e = EstimatedDamage(A, withTarget ? &T : nullptr, baseValue, shooting, hexes, c);
            if (e) {
                const int32_t ie = ref::CallThis<int32_t>(cd::kEstimated, Vp(ea), Vp(withTarget ? et : nullptr), baseValue,
                                                          int32_t(shooting), hexes);
                estimated.Check(ie == *e, "getEstimatedDamage: " + Str(ie) + "/" + Str(*e));
            }
            const bool simulate = r() % 3 == 0, wantFs = r() % 3 != 0;
            Seed(rng, r());
            int32_t ofs = -7, ifs = -7;
            const std::optional<int32_t> d =
                AdjustDamage(A, withTarget ? &T : nullptr, baseValue, shooting, simulate, hexes, wantFs ? &ofs : nullptr, c, rng);
            if (d) {
                const int32_t id = ref::CallThis<int32_t>(cd::kAdjustDamage, Vp(ea), Vp(withTarget ? et : nullptr), baseValue,
                                                          int32_t(shooting), int32_t(simulate), hexes, Vp(wantFs ? &ifs : nullptr));
                adjust.Check(id == *d && ifs == ofs, "adjustDamage " + Str(A.type) + " vs " + Str(T.type) + " base " +
                                                         Str(baseValue) + ": " + Str(id) + "/" + Str(*d) + " fire shield " +
                                                         Str(ifs) + "/" + Str(ofs));
                rngs.Check(SameRng(rng), "adjustDamage rng");
                if (ofs > 0) ++fireShields;
            } else {
                ++refused;
            }
        }
        {
            const int32_t dmg = int32_t(r() % 5000), health = int32_t(r() % 5000);
            const std::optional<int32_t> f = FireShieldDamage(dmg, A, T, health, c);
            if (f) {
                const int32_t ifd = ref::CallThis<int32_t>(cd::kFireShield, Vp(s.cm), dmg, Vp(ea), Vp(et), health);
                fire.Check(ifd == *f, "computeFireShieldDamage " + Str(T.type) + ": " + Str(ifd) + "/" + Str(*f));
            }
        }
        // getAverageDamage (both), the hint.
        {
            const double ia = ref::CallThis<double>(cd::kAvgDamage, Vp(ea));
            average.Check(SameBits(ia, AverageDamage(A)), "getAverageDamage()");
            const int32_t count = int32_t(r() % 2000);
            const bool cap = r() % 2;
            const std::optional<int32_t> av = AverageDamageAgainst(A, T, shooting, count, cap, hexes, c);
            if (av) {
                const int32_t iav = ref::CallThis<int32_t>(cd::kAvgDamageAgainst, Vp(ea), Vp(et), int32_t(shooting), count,
                                                           int32_t(cap), hexes);
                average.Check(iav == *av, "getAverageDamage(target) " + Str(iav) + "/" + Str(*av));
            }
            const bool withTarget = r() % 8 != 0;
            auto p = DamagePreview(A, withTarget ? &T : nullptr, shooting, hexes, c);
            if (p) {
                const std::string img = ImagePreview(ea, withTarget ? et : nullptr, shooting, hexes);
                ShownRange(A, *p);
                const std::string ours = DamagePreviewText(p->first, p->second);
                preview.Check(img == ours, "damage hint '" + img + "' / '" + ours + "'");
            }
        }
        // army::damage and cancelIndividualSpell on the target.
        {
            const int32_t amount = int32_t(r() % 3 ? r() % 2000 : r() % 200000);
            BattleStack t2 = T;
            const std::optional<int32_t> killed = ApplyPhysicalDamage(t2, amount);
            if (killed) {
                const int32_t ik = ref::CallThis<int32_t>(cd::kDamage, Vp(et), amount);
                const std::string d = DiffStack(et, t2);
                damage.Check(ik == *killed && d.empty(),
                             "army::damage " + Str(amount) + ": " + Str(ik) + "/" + Str(*killed) + " " + d);
                kills += *killed;
                T = t2;
            }
            int32_t spell = int32_t(r() % kSpellSlots);
            if (r() % 2 && !T.spellQueue.empty()) spell = T.spellQueue[r() % T.spellQueue.size()];
            BattleStack t3 = T;
            if (CancelSpell(t3, spell)) {
                ref::CallThis<void>(cd::kCancelSpell, Vp(et), spell);
                const std::string d = DiffStack(et, t3);
                cancel.Check(d.empty(), "cancelIndividualSpell " + Str(spell) + ": " + d);
                T = t3;
            }
        }
        const std::string da = DiffStack(ea, A), dt = DiffStack(et, T);
        records.Check(da.empty() && dt.empty(), "records changed: attacker " + da + " target " + dt);
    }
    // COV-4 (a stream of its own): the hint of a ballista without Bless or Curse whose controlling hero's attack byte
    // is 0 or negative (a hex-edited hero): getEstimatedDamage's two clamps take their zero arms (GOG 0x493464,
    // 0x49348a); the main loop meets that once in many thousand cases.
    int ballistaHints = 0;
    {
        std::mt19937 rb(0x493464);
        for (int it = 0; it < 64; ++it) {
            h3::refusal::Clear();  // each case its own coverage segment
            FieldSetup fs;
            RandomField(rb, s, fs);
            for (int k = 0; k < 2; ++k) {
                const uint32_t pick = rb() % 4;
                fs.heroes[k].primarySkill[0] =
                    int8_t(pick == 0 ? 0 : pick == 1 ? -int32_t(1 + rb() % 128) : pick == 2 ? int32_t(rb() % 3) : int8_t(rb()));
                fs.f.heroes[size_t(k)] = &fs.heroes[k];
                PutHero(s.heroes[k], fs.heroes[k]);
                Put32(s.cm + cd::kCmHeroes + 4 * k, uint32_t(uintptr_t(s.heroes[k])));
            }
            const CombatContext c = s.Context(fs.f, 2);
            const int sa = int(rb() % 2);
            BattleStack A = RandomStack(rb, s.stats, sa, 0), T = RandomStack(rb, s.stats, 1 - sa, 0);
            A.type = 0x92;
            A.info = s.stats[size_t(A.type)];
            A.spellDuration[kSpellBless] = 0;
            A.spellDuration[kSpellCurse] = 0;
            uint8_t* ea = s.Stack(0, 0);
            uint8_t* et = s.Stack(1, 0);
            WriteStack(ea, A);
            WriteStack(et, T);
            const bool shooting = rb() % 2;
            const bool withTarget = rb() % 8 != 0;
            auto p = DamagePreview(A, withTarget ? &T : nullptr, shooting, A.hexesTraveled, c);
            if (!p) {
                ++refused;
                continue;
            }
            const std::string img = ImagePreview(ea, withTarget ? et : nullptr, shooting, A.hexesTraveled);
            ShownRange(A, *p);
            const std::string ours = DamagePreviewText(p->first, p->second);
            preview.Check(img == ours, "ballista hint '" + img + "' / '" + ours + "'");
            ++ballistaHints;
        }
        h3::refusal::Clear();
    }
    std::printf("  COV-4: ballista hints with the hero's attack 0 or below or small %d\n", ballistaHints);
    std::printf("  attack %d, defense %d, isInMoat %d, inLineOfSight %d, shotIsThroughWall %d (%d), shotIsNotOptimal %d (%d)\n",
                attack.runs, defense.runs, moat.runs, sight.runs, wall.runs, throughWall, range.runs, notOptimal);
    std::printf("  computeBaseDamage %d, computeAttackerBonus %d (lucky %d), computeAttackerDamageBonuses %d (+base %d), "
                "reductions %d\n",
                base.runs, bonus.runs, lucky, bonuses.runs, plusBase, reduction.runs);
    std::printf("  getEstimatedDamage %d, adjustDamage %d (fire shield %d), computeFireShieldDamage %d, getAverageDamage %d, "
                "hint %d, army::damage %d (killed %d), cancelIndividualSpell %d, refused %d\n",
                estimated.runs, adjust.runs, fireShields, fire.runs, average.runs, preview.runs, damage.runs, kills, cancel.runs,
                refused);
    for (const Counter* k : {&attack, &defense, &moat, &sight, &wall, &range, &base, &bonus, &bonuses, &reduction, &estimated,
                             &adjust, &fire, &average, &preview, &damage, &cancel, &records, &rngs})
        CHECK_EQ(k->bad, 0);
}

// The luck roll inline at the start of army::rangeAttack 0x43f620 (0x43fea0): the image's function is cut right after
// the roll (its epilogue patched over the call to army::animateMissile at +0xd6) and run from the same RNG state.
TEST(Diff_Combat_Luck) {
    CombatStand s;
    if (!s.ok) SKIP("no game data");
    constexpr ref::Addr kRangeAttack = {0x43f620, 0x43fea0};  // thiscall army::rangeAttack(army* target)
    uint8_t* site = At<uint8_t>(uint32_t(kRangeAttack) + 0xd6);
    static const uint8_t kExpect[7] = {0x8B, 0x7D, 0x08, 0x8B, 0xCE, 0x57, 0xE8};  // MOV EDI,[EBP+8]; MOV ECX,ESI; PUSH EDI; CALL
    uint8_t code[sizeof kExpect];
    cov::ReadCode(uint32_t(uintptr_t(site)), code, sizeof code);
    if (std::memcmp(code, kExpect, sizeof kExpect) != 0) {
        test::Fail(__FILE__, __LINE__, "army::rangeAttack: unexpected code at the cut");
        return;
    }
    uint8_t saved[9];
    std::memcpy(saved, site, sizeof saved);
    static const uint8_t kReturn[9] = {0x5F, 0x5E, 0x5B, 0x8B, 0xE5, 0x5D, 0xC2, 0x04, 0x00};  // POP EDI/ESI/EBX, LEAVE, RET 4
    std::memcpy(site, kReturn, sizeof kReturn);
    std::mt19937 r(41);
    h3::Random rng;
    Counter luck, rngs;
    int lucky = 0;
    for (int it = 0; it < test::Cases(6000); ++it) {
        FieldSetup fs;
        RandomField(r, s, fs);
        BattleStack A = RandomStack(r, s.stats, int(r() % 2), 0);
        A.luck = int32_t(r() % 9) - 3;
        if (r() % 10 == 0) A.luck = int32_t(r());
        uint8_t* ea = s.Stack(0, 0);
        WriteStack(ea, A);
        Seed(rng, r());
        ref::CallThis<void>(kRangeAttack, Vp(ea), Vp(s.Stack(1, 0)));
        RollLuck(A, fs.f, rng);
        if (A.isLucky) ++lucky;
        const std::string d = DiffStack(ea, A);
        luck.Check(d.empty(), "luck " + Str(A.luck) + ": " + d);
        rngs.Check(SameRng(rng), "luck rng");
    }
    std::memcpy(site, saved, sizeof saved);
    std::printf("  %d rolls, %d lucky\n", luck.runs, lucky);
    CHECK_EQ(luck.bad, 0);
    CHECK_EQ(rngs.bad, 0);
}
