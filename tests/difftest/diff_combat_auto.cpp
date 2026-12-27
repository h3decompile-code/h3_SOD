// Diff tests of the adventure AI's battle estimate and the auto-resolved battle (h3/combat/auto_combat) on the shared
// stand (combat_stand.h).
#include "difftest/combat_stand.h"
#include "difftest/hd_army_bias.h"
#include "difftest/h3m_objects_stand.h"
#include "h3/adv/terrain_cost.h"
#include "h3/combat/auto_combat.h"
#include "h3/mod/options.h"

using namespace combat_stand;

namespace {

constexpr ref::Addr kAiAutoCombat = {0x427210, 0x4270e0};     // fastcall (hero*, hero*, group&, group&, town*, cell*)
constexpr ref::Addr kAutoResolve = {0x475b30, 0x476190};      // thiscall cm::()
constexpr uint32_t kCmCell = 0x53bc, kCmArmyGroups = 0x54c4;

// The special grounds a cell's drawn object can be (by its template's type), and others.
constexpr int32_t kGrounds[] = {0x15, 0x2e, 0xe2, 0xe4, 0xe5, 0xe7, 0xde, 0xe0, 0xe3, 0x35, 0x10};
constexpr size_t kGroundCount = sizeof kGrounds / sizeof kGrounds[0];

// The image's map cell (0x26) with one drawn object, or the anti-magic garrison's entrance (type 0x21, subtype 1).
struct ImageCell {
    uint8_t bytes[0x26 + 2] = {};
    uint8_t draw[8] = {};
    h3::map::MapCell model;
    void Set(int kind) {  // kind < kGroundCount: object `kind` drawn; else the garrison
        std::memset(bytes, 0, sizeof bytes);
        std::memset(draw, 0, sizeof draw);
        model = h3::map::MapCell{};
        if (size_t(kind) < kGroundCount) {
            model.draws.push_back({uint16_t(kind), 0, 0});
            const uint16_t object = uint16_t(kind);
            std::memcpy(draw, &object, 2);
            const uint32_t b = uint32_t(uintptr_t(draw)), e = b + 4;
            std::memcpy(bytes + 0x12, &b, 4);
            std::memcpy(bytes + 0x16, &e, 4);
            std::memcpy(bytes + 0x1a, &e, 4);
        } else {
            model.objectType = 0x21;
            model.objectSubtype = 1;
            model.flags = 0x1000;
            Put32(bytes + 0x1e, 0x21);
            Put16(bytes + 0x22, 1);
            Put16(bytes + 0xc, 0x1000);
        }
    }
};

// An army group of the image (types at +0, counts at +0x1c).
void PutArmy(uint8_t* g, const AiArmy& a) {
    for (int i = 0; i < 7; ++i) {
        Put32(g + 4 * i, uint32_t(a.types[size_t(i)]));
        Put32(g + 0x1c + 4 * i, uint32_t(a.counts[size_t(i)]));
    }
}
AiArmy GetArmy(const uint8_t* g) {
    AiArmy a;
    for (int i = 0; i < 7; ++i) {
        a.types[size_t(i)] = int32_t(U32At(g + 4 * i));
        a.counts[size_t(i)] = int32_t(U32At(g + 0x1c + 4 * i));
    }
    return a;
}

AiArmy RandomArmy(std::mt19937& r, const AttackStand& s) {
    AiArmy a;
    for (int i = 0; i < 7; ++i) {
        if (r() % 3 == 0) continue;
        int32_t type;
        do type = int32_t(r() % 145);
        while (s.stats[size_t(type)].speed == 0);
        a.types[size_t(i)] = type;
        a.counts[size_t(i)] = int32_t(r() % 4 ? 1 + r() % 60 : 1 + r() % 2000);
    }
    hdbias::BiasArmy(a.types.data(), a.counts.data(), 7, r, true);  // the HD stand's H3_HD_ARMY_BIAS (QCoverflow)
    return a;
}

// A hero worth simulating: spells (a spellbook in most cases), mana, the skills the estimate reads.
void SpellHero(std::mt19937& r, HeroState& h) {
    h.owner = -1;
    if (r() % 4) h.bodyArtifacts[17] = {0, -1};
    for (h3::game::HeroArtifact& a : h.bodyArtifacts)
        if ((a.id == 0x7e || a.id == 0x53) && r() % 2) a.id = -1;  // the Orb of Inhibition, the Recanter's Cloak
    for (int sp = 0; sp < 70; ++sp) h.availableSpells[sp] = uint8_t(r() % 3 == 0);
    h.spellPoints = int16_t(r() % 5 == 0 ? 0 : r() % 120);
    for (int sk : {1, 10, 14, 15, 16, 17, 19, 25}) h.secSkill[sk] = combat_stand::SkillLevel(r, sk);
    for (int k = 0; k < 4; ++k) h.primarySkill[k] = int8_t(r() % 8 == 0 ? int8_t(r()) : int8_t(r() % 25));
}

// For a scope: one creature of the armies with speed 0 in both tables, which only SoD_SP's guard (LoHook 0x42437d on
// initializeCreatures' division) lets through; without the guard nothing.
class SpeedZero {
public:
    SpeedZero(AttackStand& s, const AiArmy& army, uint32_t pick) {
        constexpr uint32_t kRow = 0x74, kSpeed = 0x50;
        const int32_t type = army.types[pick % army.types.size()];
        if (!h3::mod::ZeroSpeedDivisorGuard() || type < 0 || size_t(type) >= s.stats.size()) return;
        ours_ = &s.stats[size_t(type)].speed;
        theirs_ = reinterpret_cast<int32_t*>(uintptr_t(*At<uint32_t>(ca::kCreaturesPtr) + uint32_t(type) * kRow + kSpeed));
        was_ = *ours_, theirsWas_ = *theirs_;
        *ours_ = *theirs_ = 0;
    }
    ~SpeedZero() {
        if (ours_) *ours_ = was_, *theirs_ = theirsWas_;
    }
    SpeedZero(const SpeedZero&) = delete;
    SpeedZero& operator=(const SpeedZero&) = delete;
    bool On() const { return ours_ != nullptr; }

private:
    int32_t *ours_ = nullptr, *theirs_ = nullptr;
    int32_t was_ = 0, theirsWas_ = 0;
};

}  // namespace

// The adventure AI's estimate of a battle (h3/combat/auto_combat), ours against the image's: aiAutoCombat on random
// heroes (spells and mana, skills, artifacts) and armies, with and without the defender's hero, an enemy town's
// fortifications and a map cell on special ground; then combatManager::autoResolveCombat on random battles with army
// groups. The armies, the heroes (their mana), the battle and the RNG must match.
TEST(Diff_CombatAutoResolve) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    // The templates and objects the cells draw (getSpecialTerrain reads them through the game's full map).
    uint8_t* fm = s.Game() + h3mtest::o::kFullMap;
    h3::map::MapObjects objects;
    for (size_t k = 0; k < kGroundCount; ++k) {
        h3::map::ObjectTemplate t;
        t.type = kGrounds[k];
        objects.templates.push_back(t);
        h3::map::MapObject o;
        o.templateIndex = uint16_t(k);
        objects.objects.push_back(o);
    }
    std::vector<uint8_t> savedFm(fm, fm + 0x20);
    h3mtest::SetTemplates(fm, objects.templates);
    uint8_t* objs = ImageNew(12 * kGroundCount + 4);
    for (size_t k = 0; k < kGroundCount; ++k) Put16(objs + 12 * k + 8, uint16_t(k));
    Put32(fm + 0x14, uint32_t(uintptr_t(objs)));
    Put32(fm + 0x18, uint32_t(uintptr_t(objs + 12 * kGroundCount)));
    Put32(fm + 0x1c, uint32_t(uintptr_t(objs + 12 * kGroundCount)));
    const std::vector<h3::adv::HeroUnder> noHeroes;
    std::mt19937 r(2718);
    h3::Random rng;
    Counter estimate, resolve, rngs;
    int refused = 0, cast = 0, wiped = 0, changed = 0, withTown = 0, onGround = 0, noDefender = 0, stacksSet = 0;
    int emptySides = 0, slowOnes = 0;
    std::mt19937 r22(2222);  // coverage round 22's Sorcery specialists (their own stream)
    std::vector<int32_t> sorcerers;
    for (size_t id = 0; id < s.db.heroSpecialties.size() && id < 156; ++id)
        if (s.db.heroSpecialties[id].type == 0 && s.db.heroSpecialties[id].bonusId == 25) sorcerers.push_back(int32_t(id));
    int negativeSorcerers = 0;
    for (int it = 0; it < test::Cases(6000); ++it) {
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const bool battle = it % 4 == 3;  // autoResolveCombat on a battle
        World w;
        RandomWorld(r, s, w);
        for (int k = 0; k < 2; ++k) SpellHero(r, w.heroes[k]);
        if (!sorcerers.empty() && r22() % 6 == 0) {
            // Coverage round 22 (its own stream): a Sorcery specialist with basic Sorcery at a hex-edited level of
            // -420: the specialty scales the 0.05 factor by (1 + 0.05 * level) = -20, so 1 + factor is about 0 and
            // hero::modifySpellDamage gives 0 (type_monster_data::getSpellDamage's early return, GOG 0x423e59).
            HeroState& h = w.heroes[r22() % 2];
            h.id = sorcerers[r22() % sorcerers.size()];
            h.secSkill[25] = 1;
            h.level = -420;
            ++negativeSorcerers;
        }
        w.hasHero[0] = true;
        w.b.field.heroes[0] = &w.heroes[0];
        if (r() % 4 == 0) {
            w.hasHero[1] = false;
            w.b.field.heroes[1] = nullptr;
        } else {
            w.hasHero[1] = true;
            w.b.field.heroes[1] = &w.heroes[1];
        }
        AiArmy armies[2] = {RandomArmy(r, s), RandomArmy(r, s)};
        {  // its own stream: one battle in six with a side without creatures (its list is never allocated) or with
           // one stack only
            std::mt19937 re(uint32_t(it) * 2654435761u + 91u);
            if (re() % 6 == 0) {
                AiArmy& a = armies[re() % 2];
                const bool keepOne = re() % 2 != 0;
                bool kept = false;
                for (size_t q = 0; q < a.types.size(); ++q) {
                    if (keepOne && !kept && a.types[q] != -1) {
                        kept = true;
                        continue;
                    }
                    a.types[q] = -1;
                    a.counts[q] = 0;
                }
                ++emptySides;
            }
        }
        AiTown town{(uint64_t(r()) << 32 | r()) & (r() % 2 ? 0x380ull : 0x80ull << (r() % 3))};
        const bool hasTown = r() % 3 == 0;
        ImageCell cell;
        const bool hasCell = r() % 3 != 0;
        if (hasCell) cell.Set(int(r() % (kGroundCount + 1)));
        std::optional<int32_t> special;
        if (hasCell) {
            special = h3::adv::SpecialTerrain(cell.model, objects, noHeroes);
            if (!special) continue;
        }
        uint8_t* groups[2] = {ImageNew(0x38), ImageNew(0x38)};
        uint8_t* imageTown = ImageNew(0x168);
        std::memcpy(imageTown + 0x150, &town.built, 8);
        Seed(rng, r());
        const uint32_t state = rng.State();
        std::string where = "it " + Str(it);
        if (!battle) {
            HeroState heroes[2] = {w.heroes[0], w.heroes[1]};
            AiArmy ours[2] = {armies[0], armies[1]};
            const SpeedZero slow(s, armies[it % 2], uint32_t(it) * 2654435761u >> 16);
            slowOnes += slow.On();
            const CombatContext c = s.Context(w.b.field, mapKind);
            const std::optional<bool> o = AiAutoCombat(&heroes[0], w.hasHero[1] ? &heroes[1] : nullptr, ours[0],
                                                       ours[1], hasTown ? &town : nullptr, special, c, rng);
            if (!o) {
                ++refused;
                continue;
            }
            for (int k = 0; k < 2; ++k) {
                PutHero(s.heroes[k], w.heroes[k]);
                PutArmy(groups[k], armies[k]);
            }
            ref::CallCdecl<void>(ca::kSrand, state);
            ref::CallFast<void>(kAiAutoCombat, Vp(s.heroes[0]), w.hasHero[1] ? Vp(s.heroes[1]) : nullptr, Vp(groups[0]),
                                Vp(groups[1]), hasTown ? Vp(imageTown) : nullptr, hasCell ? Vp(cell.bytes) : nullptr);
            std::string d;
            for (int k = 0; k < 2; ++k) {
                const AiArmy a = GetArmy(groups[k]);
                if (a.types != ours[k].types || a.counts != ours[k].counts) d += "army" + Str(k) + " ";
                std::vector<uint8_t> buf(h3::game::kHeroStateSize, 0);
                PutHero(buf.data(), heroes[k]);
                if (std::memcmp(buf.data(), s.heroes[k], buf.size()) != 0) d += "hero" + Str(k) + " ";
                if (ours[k].types != armies[k].types || ours[k].counts != armies[k].counts) ++changed;
                bool any = false;
                for (int32_t t : ours[k].types) any |= t != -1;
                wiped += !any;
            }
            for (int k = 0; k < 2; ++k) cast += heroes[k].spellPoints != w.heroes[k].spellPoints;
            withTown += hasTown;
            onGround += special && *special != 0;
            noDefender += !w.hasHero[1];
            estimate.Check(d.empty(), where + ": " + d);
        } else {
            Battle& b = w.b;
            for (int k = 0; k < 2; ++k) {
                b.hasArmyGroup[size_t(k)] = true;
                b.armyGroupTypes[size_t(k)] = armies[k].types;
                b.armyGroupCounts[size_t(k)] = armies[k].counts;
                for (int32_t i = 0; i < b.stackCount[size_t(k)]; ++i)
                    b.stacks[size_t(k)][size_t(i)].slotIndex = int32_t(r() % 9) - 1;
            }
            b.field.hasTown = hasTown;
            b.field.townBuilt = town.built;
            WriteWorld(s, w);
            for (int k = 0; k < 2; ++k) {
                PutArmy(groups[k], armies[k]);
                Put32(s.cm + kCmArmyGroups + 4 * k, uint32_t(uintptr_t(groups[k])));
            }
            Put32(s.cm + kCmCell, hasCell ? uint32_t(uintptr_t(cell.bytes)) : 0);
            const std::vector<uint8_t> snapshot = Snapshot(s);
            World ours = w;
            const CombatContext c = s.Context(ours.b.field, mapKind);
            AutoResolveInputs in;
            in.heroes = {&ours.heroes[0], ours.hasHero[1] ? &ours.heroes[1] : nullptr};
            in.cellSpecial = special;
            in.town = hasTown ? &town : nullptr;
            if (!AutoResolveCombat(ours.b, in, c, rng)) {
                ++refused;
                continue;
            }
            ref::CallCdecl<void>(ca::kSrand, state);
            ref::CallThis<void>(kAutoResolve, Vp(s.cm));
            const std::string d = DiffWorld(s, ours, snapshot);
            for (int k = 0; k < 2; ++k)
                for (int32_t i = 0; i < ours.b.stackCount[size_t(k)]; ++i)
                    stacksSet += ours.b.stacks[size_t(k)][size_t(i)].count != w.b.stacks[size_t(k)][size_t(i)].count;
            resolve.Check(d.empty(), where + " battle: " + d);
        }
        rngs.Check(SameRng(rng), where + " rng");
    }
    std::memcpy(fm, savedFm.data(), savedFm.size());
    std::printf("  sides emptied or left with one stack %d; Sorcery specialists at level -420 (cov22) %d of %d\n",
                emptySides, negativeSorcerers, int(sorcerers.size()));
    std::printf("  estimates %d (mana spent %d, armies changed %d, wiped %d, with a town %d, on special ground %d, "
                "without a defender %d), auto-resolved battles %d (stacks set %d), refused %d\n",
                estimate.runs, cast, changed, wiped, withTown, onGround, noDefender, resolve.runs, stacksSet, refused);
    if (h3::mod::ZeroSpeedDivisorGuard()) {
        std::printf("  a creature of speed 0 in %d estimates\n", slowOnes);
        CHECK(slowOnes > 100);
    }
    for (const Counter* k : {&estimate, &resolve, &rngs}) CHECK_EQ(k->bad, 0);
    CHECK(cast > 0 && changed > 0 && wiped > 0 && withTown > 0 && onGround > 0 && noDefender > 0 && stacksSet > 0);
}

namespace {

constexpr ref::Addr kValueOfCombat = {0x427330, 0x427200};  // fastcall (hero*, hero*, group*, town*, cell*) -> long
constexpr ref::Addr kQuickCombat = {0x4270c0, 0x426f90};    // fastcall (hero*, hero*, group&, town*, cell*) -> bool
constexpr ref::Addr kLocalPlayer = {0x69ccf4, 0x69bd18};    // g_netLocalGamePos
constexpr ref::Addr kHeroGoldCost = {0x67814c, 0x67716c};
constexpr ref::Addr kLastSeedA = {0x67fbe4, 0x67ebec};
constexpr ref::Addr kTerrainStatsA = {0x6818b0, 0x6808b8};
constexpr uint32_t kHeader = 0x1f86c, kHeaderEnd = 0x1f910, kTeams = 0x1f879, kVictoryA = 0x1f89c, kLoss = 0x1f8e8;
constexpr uint32_t kDifficulty = 0x1f6d8, kBannedA = 0x4e658;

}  // namespace

// The adventure AI's appraisal of a battle and its own quick battles (h3/combat/auto_combat), ours against the
// image's: aiValueOfCombat on random heroes (owners, levels, Necromancy, aggression), armies, towns and map cells,
// with the victory and loss conditions, the teams and humans, the difficulty; then aiQuickCombat of a hero against a
// guard without a hero (experience with level-ups, the skeletons, the bonuses cleared). The value or result, the
// heroes, the defending army and the RNG must match.
TEST(Diff_CombatAiValueOfCombat) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    h3::game::HeroLevelConstants levelConsts;
    if (!h3::game::LoadHeroLevelConstants(s.exe, ref::ExeFor<h3::game::HeroLevelExeData>(), levelConsts)) {
        test::Fail(__FILE__, __LINE__, "level constants");
        return;
    }
    for (ref::Addr init : {ref::Addr{0x4e6850, 0x4e6530}, ref::Addr{0x4e69d0, 0x4e66b0}})
        CHECK(ref::CallFast<uint8_t>(init) == 1);
    CHECK(std::memcmp(At<double>(ref::Addr{0x6604d0, 0x65f500}), kDefenseEstimates, sizeof kDefenseEstimates) == 0);
    CHECK(*At<float>(ref::Addr{0x6604f8, 0x65f528}) == kAttackComputerBonus);
    CHECK(*At<float>(ref::Addr{0x6604fc, 0x65f52c}) == kAttackHumanBonus);
    uint8_t* g = s.Game();
    const std::vector<uint8_t> savedHeader(g + kHeader, g + kHeaderEnd);
    const std::vector<uint8_t> savedPlayers(g + ca::kPlayers, g + ca::kPlayers + 8 * ca::kPlayerSize);
    const std::vector<uint8_t> savedTowns(g + ca::kTowns, g + ca::kTowns + 12);
    const std::vector<uint8_t> savedBanned(g + kBannedA, g + kBannedA + 28);
    const uint8_t savedDifficulty = g[kDifficulty];
    uint32_t* localSlot = At<uint32_t>(kLocalPlayer);
    const uint32_t savedLocal = *localSlot;
    uint32_t* seedSlot = At<uint32_t>(kLastSeedA);
    const uint32_t savedSeed = *seedSlot;
    std::memset(g + kBannedA, 0, 28);
    const std::array<uint8_t, 28> banned{};
    h3::game::HeroLevelWorld outsideLev;
    OutsideSetup outside(s, outsideLev);
    // Two towns for the Necropolis bonuses of getNecromancyFactor.
    uint8_t* imageTowns = ImageNew(2 * 0x168);
    LuckMoraleWorld towns;
    towns.masks = &s.masks;
    std::mt19937 r(4711);
    h3::Random rng;
    Counter value, quick, rngs;
    int refused = 0, quickRefused = 0, lost = 0, positive = 0, clamped = 0, bonus5m = 0, withTown = 0, raised = 0;
    int wins = 0, levelUps = 0, quickRaised = 0;
    for (int it = 0; it < test::Cases(4000); ++it) {
        const int32_t mapKind = int32_t(r() % 3);
        Put32(g + ca::kMapKind, uint32_t(mapKind));
        World w;
        RandomWorld(r, s, w);
        for (int k = 0; k < 2; ++k) SpellHero(r, w.heroes[k]);
        HeroState& att = w.heroes[0];
        HeroState& def = w.heroes[1];
        const bool quickOp = it % 3 == 2;
        att.owner = int8_t(int32_t(r() % 9) - 1);
        def.owner = int8_t(int32_t(r() % 9) - 1);
        att.level = int16_t(1 + r() % 25);
        att.experience = *h3::game::ExperienceForLevel(att.level, levelConsts) + int32_t(r() % 400);
        att.aiAggressiveness = float(75 + r() % 51) / 100.0f;
        att.heroClass = int32_t(r() % 18);
        att.x = att.y = att.z = -1;
        def.x = def.y = def.z = -1;
        if (r() % 3 == 0) att.secSkill[12] = int8_t(1 + r() % 3);  // Necromancy
        if (r() % 4 == 0) att.secSkill[21] = int8_t(1 + r() % 3);  // Learning
        for (int i = 0; i < 7; ++i) {
            const bool empty = r() % 3 == 0;
            int32_t type;
            do type = int32_t(r() % 145);
            while (s.stats[size_t(type)].speed == 0);
            att.armyTypes[i] = empty ? -1 : type;
            att.armyCounts[i] = empty ? 0 : int32_t(r() % 4 ? 1 + r() % 60 : 1 + r() % 1500);
        }
        hdbias::BiasArmy(att.armyTypes, att.armyCounts, 7, r, true);  // the HD stand's H3_HD_ARMY_BIAS (QCoverflow)
        const bool hasDefender = !quickOp && r() % 2;
        AiArmy defArmy = RandomArmy(r, s);
        if (quickOp) {  // a guard the hero can beat, a hero near its next level
            for (int32_t& n : defArmy.counts)
                if (n > 0) n = int32_t(1 + r() % 8);
            if (r() % 3) att.experience = *h3::game::ExperienceForLevel(att.level + 1, levelConsts) - 1 - int32_t(r() % 100);
        }
        const bool hasTown = !quickOp && r() % 4 == 0;
        AiTown town;
        town.built = (uint64_t(r()) << 32 | r()) & (r() % 2 ? 0x380ull : 0x80ull << (r() % 3));
        town.owner = int8_t(int32_t(r() % 9) - 1);
        // The map's conditions, the players.
        AiCombatWorld cw;
        static const int8_t kVictories[] = {-1, -1, 5, 5, 0};
        cw.victoryType = kVictories[r() % 5];
        cw.victoryForComputer = int8_t(r() % 3 == 0);
        cw.victoryHeroId = r() % 2 ? def.id : att.id;
        cw.lossType = int8_t(r() % 3 == 0 ? 1 : -1);
        cw.lossHeroId = r() % 2 ? def.id : att.id;
        for (int p = 0; p < 8; ++p) {
            cw.teams[size_t(p)] = int8_t(int32_t(r() % 5) - 1);
            cw.isHuman[size_t(p)] = uint8_t(r() % 4 == 0);
        }
        cw.localPlayer = int32_t(r() % 8);
        cw.difficulty = int8_t(r() % 5);
        cw.heroGoldCost = *At<int32_t>(kHeroGoldCost);
        cw.levels = &levelConsts;
        towns.towns.assign(2, TownBuildings{});
        for (TownBuildings& t : towns.towns) {
            t.type = uint8_t(r() % 2 ? 4 : r() % 9);
            t.built2[0] = r() & r();
            t.built2[1] = r() & r();
        }
        towns.mapKind = mapKind;
        for (int p = 0; p < 8; ++p) {
            LuckMoraleWorld::Player& tp = towns.players[size_t(p)];
            tp.townsCount = int8_t(r() % 3);
            for (int k = 0; k < tp.townsCount; ++k) tp.towns[k] = int8_t(r() % 2);
        }
        cw.towns = &towns;
        g[kVictoryA] = uint8_t(cw.victoryType);
        g[kVictoryA + 2] = uint8_t(cw.victoryForComputer);
        Put32(g + 0x1f8d0, uint32_t(cw.victoryHeroId));
        g[kLoss] = uint8_t(cw.lossType);
        Put32(g + 0x1f904, uint32_t(cw.lossHeroId));
        for (int p = 0; p < 8; ++p) {
            g[kTeams + p] = uint8_t(cw.teams[size_t(p)]);
            uint8_t* pe = g + ca::kPlayers + size_t(p) * ca::kPlayerSize;
            pe[0xe2] = cw.isHuman[size_t(p)];
            pe[0xe1] = uint8_t(r() % 2);
            pe[0x3e] = uint8_t(towns.players[size_t(p)].townsCount);
            std::memcpy(pe + 0x40, towns.players[size_t(p)].towns, 48);
        }
        for (int k = 0; k < 2; ++k) {
            uint8_t* e = imageTowns + k * 0x168;
            std::memset(e, 0, 0x168);
            e[4] = towns.towns[size_t(k)].type;
            std::memcpy(e + 0x158, towns.towns[size_t(k)].built2, 8);
        }
        Put32(g + ca::kTowns, uint32_t(uintptr_t(imageTowns)));
        Put32(g + ca::kTowns + 4, uint32_t(uintptr_t(imageTowns + 2 * 0x168)));
        Put32(g + ca::kTowns + 8, uint32_t(uintptr_t(imageTowns + 2 * 0x168)));
        *localSlot = uint32_t(cw.localPlayer);
        g[kDifficulty] = uint8_t(cw.difficulty);
        // The level-up inputs (aiQuickCombat).
        h3::game::HeroWorld hw;
        hw.mapKind = mapKind;
        h3::game::HeroLevelWorld lev;
        lev.tables = &s.tables;
        lev.constants = &levelConsts;
        lev.world = &hw;
        lev.bannedSkills = banned.data();
        lev.maxHeroLevel = uint8_t(r() % 6 == 0 ? 1 + r() % 30 : 0);
        g[kHeader + 0x0b] = lev.maxHeroLevel;
        std::memcpy(lev.terrain, At<void>(kTerrainStatsA), sizeof lev.terrain);
        lev.rng = &rng;
        lev.lastSeed = uint32_t(r());
        OutsideSetup::Read(s, lev);
        *seedSlot = lev.lastSeed;
        uint8_t* group = ImageNew(0x38);
        PutArmy(group, defArmy);
        uint8_t* imageTown = ImageNew(0x168);
        imageTown[1] = uint8_t(town.owner);
        std::memcpy(imageTown + 0x150, &town.built, 8);
        std::optional<int32_t> special;
        ImageCell cell;
        const bool hasCell = r() % 3 == 0;
        if (hasCell) {  // the anti-magic garrison (the special grounds are Diff_CombatAutoResolve's)
            cell.Set(int(kGroundCount));
            special = h3::adv::SpecialTerrain(cell.model, h3::map::MapObjects{}, {});
            if (!special) continue;
        }
        Seed(rng, r());
        const uint32_t state = rng.State();
        const CombatContext c = s.Context(w.b.field, mapKind);
        const std::string where = "it " + Str(it);
        HeroState ours[2] = {att, def};
        AiArmy oursArmy = defArmy;
        if (!quickOp) {
            const std::optional<int32_t> v = AiValueOfCombat(&ours[0], hasDefender ? &ours[1] : nullptr, oursArmy,
                                                             hasTown ? &town : nullptr, special, cw, c);
            if (!v) {
                ++refused;
                continue;
            }
            PutHero(s.heroes[0], att);
            PutHero(s.heroes[1], def);
            ref::CallCdecl<void>(ca::kSrand, state);
            const int32_t theirs = ref::CallFast<int32_t>(kValueOfCombat, Vp(s.heroes[0]),
                                                          hasDefender ? Vp(s.heroes[1]) : nullptr, Vp(group),
                                                          hasTown ? Vp(imageTown) : nullptr,
                                                          hasCell ? Vp(cell.bytes) : nullptr);
            lost += *v == -1000000000;
            positive += *v > 0;
            clamped += *v == 0;
            bonus5m += *v >= 5000000;
            withTown += hasTown;
            raised += att.secSkill[12] > 0 && *v != -1000000000;
            value.Check(*v == theirs, where + ": " + Str(*v) + " vs " + Str(theirs));
        } else {
            const std::optional<bool> o = AiQuickCombat(ours[0], nullptr, oursArmy, nullptr, special, cw, lev, c, rng);
            if (!o) {
                ++quickRefused;
                continue;
            }
            PutHero(s.heroes[0], att);
            ref::CallCdecl<void>(ca::kSrand, state);
            const uint8_t theirs = ref::CallFast<uint8_t>(kQuickCombat, Vp(s.heroes[0]), nullptr, Vp(group), nullptr,
                                                          hasCell ? Vp(cell.bytes) : nullptr);
            std::string d;
            if (theirs != uint8_t(*o)) d += "result ";
            std::vector<uint8_t> buf(h3::game::kHeroStateSize, 0);
            PutHero(buf.data(), ours[0]);
            for (size_t k = 0; k < buf.size(); ++k)
                if (buf[k] != s.heroes[0][k]) {
                    d += "hero +" + Str(int64_t(k)) + " ";
                    break;
                }
            const AiArmy a = GetArmy(group);
            if (a.types != oursArmy.types || a.counts != oursArmy.counts) d += "army ";
            if (*seedSlot != lev.lastSeed) d += "seed ";
            wins += *o;
            levelUps += ours[0].level != att.level;
            for (int i = 0; i < 7; ++i)
                quickRaised += ours[0].armyTypes[i] != att.armyTypes[i] && ours[0].armyTypes[i] != -1;
            quick.Check(d.empty(), where + " quick: " + d);
        }
        rngs.Check(SameRng(rng), where + " rng");
    }
    std::memcpy(g + kHeader, savedHeader.data(), savedHeader.size());
    std::memcpy(g + ca::kPlayers, savedPlayers.data(), savedPlayers.size());
    std::memcpy(g + ca::kTowns, savedTowns.data(), savedTowns.size());
    std::memcpy(g + kBannedA, savedBanned.data(), savedBanned.size());
    g[kDifficulty] = savedDifficulty;
    *localSlot = savedLocal;
    *seedSlot = savedSeed;
    std::printf("  values %d (lost %d, positive %d, 0 %d, with 5000000 %d, with a town %d, necromancers %d), refused "
                "%d; quick battles %d (won %d, level-ups %d, raised %d), refused %d\n",
                value.runs, lost, positive, clamped, bonus5m, withTown, raised, refused, quick.runs, wins, levelUps,
                quickRaised, quickRefused);
    for (const Counter* k : {&value, &quick, &rngs}) CHECK_EQ(k->bad, 0);
    CHECK(lost > 0 && positive > 0 && clamped > 0 && bonus5m > 0 && withTown > 0 && raised > 0 && wins > 0 &&
          levelUps > 0 && quickRaised > 0);
}
