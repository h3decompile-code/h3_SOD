// Diff tests of the oor-recheck hero-ui group (re/notes/oor-recheck-hero-ui.md): the hero code under the values a
// hex-edited save or an edited text in a LOD gives it, the image's function against ours on the same records.
//  - Diff_OorHeroSpecialtyPast: a save's hero id is a byte (hero::load reads it unsigned), so ids 156..255 reach every
//    g_heroSpecificAbilities[m_id] read, which the original makes without a check: 40 bytes past the table, over
//    hero.cpp's .data and akHeroTraits' records 0..39 (game::ExtendSpecialtiesPastTable). The rows are compared with
//    the image's memory, then the five secondary-skill specialty tests of hero::getLuck, getMorale, getVisibility,
//    getSurrenderCostFactor and getExperienceBonusFactor run on every id 156..255 with the game's HOTRAITS.TXT (no
//    row there holds a skill specialty) and with an edited one whose army counts make a row (0, skill): the image then
//    takes the specialty's level scaling (the blocks the audit had as unreachable) and ours must give the same value.
#include <windows.h>

#include "difftest/combat_stand.h"
#include "h3/combat/ai_retreat.h"
#include "h3/combat/battle_end.h"
#include "h3/adv/hero_magic.h"
#include "h3/game/hero_level.h"

using namespace combat_stand;

namespace {
namespace oh {
// ENG addresses (GOG translated by the map; no RUS).
constexpr ref::Addr kVisibility = {0x4e42e0, 0};     // thiscall hero::getVisibility() -> int
constexpr ref::Addr kSurrender = {0x4e47f0, 0};      // thiscall hero::getSurrenderCostFactor() -> double (x87)
constexpr ref::Addr kExperience = {0x4e4ab0, 0};     // thiscall hero::getExperienceBonusFactor() -> double (x87)
constexpr ref::Addr kHeroTraitsPtr = {0x67dce8, 0};  // akHeroTraits (0x679dd0, 0x5c per hero)
}  // namespace oh

constexpr int kLuck = 9, kLeadership = 6, kScouting = 3, kDiplomacy = 4, kLearning = 21;

uint32_t Get32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

// The specialty tests of the five functions on hero `h` (written at s.heroes[0]): image against ours.
struct SkillCalls {
    AttackStand& s;
    const CombatContext& c;
    const h3::game::HeroLevelConstants& levels;
    LuckMoraleWorld lw;
    Counter& results;
    int refused = 0;

    void Run(const HeroState& h, int skill, const std::string& where) {
        uint8_t* e = s.heroes[0];
        PutHero(e, h);
        switch (skill) {
        case kLuck:
        case kLeadership: {
            const bool clamp = h.level % 2 != 0;
            const std::optional<int32_t> ours = skill == kLuck ? HeroLuckBonus(h, nullptr, false, clamp, c, lw)
                                                               : HeroMoraleBonus(h, nullptr, false, clamp, c, lw);
            if (!ours) {
                ++refused;
                return;
            }
            const int32_t theirs = ref::CallThis<int32_t>(skill == kLuck ? ca::kLuckBonus : ca::kMoraleBonus, Vp(e),
                                                          Vp(nullptr), uint8_t(0), uint8_t(clamp));
            results.Check(theirs == *ours, where + (skill == kLuck ? " getLuck " : " getMorale ") + Str(theirs) + "/" +
                                               Str(*ours));
            break;
        }
        case kScouting: {
            const std::optional<int32_t> ours = h3::game::ScoutingRadius(h, *c.tables, levels);
            if (!ours) {
                ++refused;
                return;
            }
            const int32_t theirs = ref::CallThis<int32_t>(oh::kVisibility, Vp(e));
            results.Check(theirs == *ours, where + " getVisibility " + Str(theirs) + "/" + Str(*ours));
            break;
        }
        case kDiplomacy:
        case kLearning: {
            const std::optional<double> ours =
                skill == kDiplomacy ? SurrenderCostFactor(h, c) : ExperienceBonusFactor(h, c);
            if (!ours) {
                ++refused;
                return;
            }
            const double theirs = ref::CallThis<double>(skill == kDiplomacy ? oh::kSurrender : oh::kExperience, Vp(e));
            results.Check(std::memcmp(&theirs, &*ours, sizeof theirs) == 0,
                          where + (skill == kDiplomacy ? " getSurrenderCostFactor " : " getExperienceBonusFactor ") +
                              std::to_string(theirs) + "/" + std::to_string(*ours));
            break;
        }
        }
    }
};
}  // namespace

TEST(Diff_OorHeroSpecialtyPast) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    if (!Eng()) SKIP("ENG addresses only");
    const std::vector<h3::game::HeroSpecialty>& rows = s.db.heroSpecialties;
    CHECK_EQ(int(rows.size()), h3::game::kSpecialtyRowsWithPast);
    if (int(rows.size()) != h3::game::kSpecialtyRowsWithPast) return;
    // The image's akHeroTraits army counts as the game loads them from HOTRAITS.TXT (rows 165..255 read them): ours
    // written into the image's records 0..39 for the test and restored after (the stand loads no HOTRAITS.TXT; the
    // image's loader is not called: its name pointers would outlive the test's resources).
    struct Counts {
        uint8_t* traits;
        std::vector<uint8_t> saved;
        Counts(uint8_t* t, const std::vector<h3::game::HeroInfo>& heroes) : traits(t), saved(t, t + 40 * 0x5c) {
            for (int i = 0; i < 40; ++i)
                for (int k = 0; k < 3; ++k) {
                    Put32(traits + i * 0x5c + 0x44 + 8 * k, uint32_t(heroes[size_t(i)].armyLow[k]));
                    Put32(traits + i * 0x5c + 0x48 + 8 * k, uint32_t(heroes[size_t(i)].armyHigh[k]));
                }
        }
        ~Counts() { std::memcpy(traits, saved.data(), saved.size()); }
    } counts(const_cast<uint8_t*>(Ptr(At<uint8_t>(oh::kHeroTraitsPtr))), s.db.heroes);
    h3::game::HeroLevelConstants levels;
    CHECK(h3::game::LoadHeroLevelConstants(s.exe, ref::ExeFor<h3::game::HeroLevelExeData>(), levels));

    // 1. Rows 156..255 against the image's memory past its table (the known dwords; the name pointers differ).
    const uint8_t* table = Ptr(At<uint8_t>(ca::kSpecPtr));
    Counter window;
    int unknownDwords = 0;
    for (int r = h3::game::kHeroCount; r < h3::game::kSpecialtyRowsWithPast; ++r) {
        const h3::game::HeroSpecialty& o = rows[size_t(r)];
        const int32_t mine[7] = {o.type, o.bonusId, o.attackBonus, o.defenseBonus, o.damageBonus, o.upgrade2, o.upgradeTo};
        CHECK(o.pastTable);
        for (int k = 0; k < 7; ++k) {
            const uint32_t theirs = Get32(table + size_t(r) * 0x28 + size_t(4 * k));
            if (o.unknown & (1u << k)) {
                ++unknownDwords;
                // A heap pointer in the game (never a small id: the specialty tests compare with 0..27); 0 in this
                // stand, which loads no HOTRAITS.TXT names.
                window.Check(theirs == 0 || theirs >= 0x10000u, "row " + Str(r) + " dword " + Str(k) + ": the unknown dword " + Str(theirs));
                continue;
            }
            window.Check(uint32_t(mine[k]) == theirs, "row " + Str(r) + " dword " + Str(k) + ": " + Str(theirs) + "/" +
                                                           Str(mine[k]));
        }
    }

    // 2. Every id 156..255 with the game's texts: no row holds a skill specialty, the image and ours agree.
    std::mt19937 rng(156);
    BattleField f;
    const CombatContext c = s.Context(f, 2);
    Counter results;
    SkillCalls calls{s, c, levels, {}, results};
    calls.lw.masks = &s.masks;
    const int skills[] = {kLuck, kLeadership, kScouting, kDiplomacy, kLearning};
    int stockMatches = 0;
    for (int id = h3::game::kHeroCount; id < h3::game::kSpecialtyRowsWithPast; ++id) {
        for (int skill : skills) {
            const h3::game::HeroSpecialty& sp = rows[size_t(id)];
            if (sp.type == 0 && sp.bonusId == skill) ++stockMatches;
            for (int8_t level : {int8_t(-1), int8_t(0), int8_t(1), int8_t(2), int8_t(3), int8_t(4)}) {
                HeroState h = RandomHero(rng);
                h.id = id;
                h.owner = -1;  // getLuck / getMorale read no town list
                h.level = decltype(h.level)(1 + rng() % 40);
                h.secSkill[size_t(skill)] = level;
                calls.Run(h, skill, "id " + Str(id) + " skill " + Str(skill) + " level " + Str(level));
            }
        }
    }

    // 3. An edited HOTRAITS.TXT: the army counts of akHeroTraits' records 0..39 are rows 165..255's dwords, so a row
    // whose type and bonus both lie on counts becomes (0, skill) for a skill specialty. The image's record and ours
    // get the same counts; the image takes the level scaling of the specialty.
    uint8_t* traits = const_cast<uint8_t*>(Ptr(At<uint8_t>(oh::kHeroTraitsPtr)));
    const uint32_t specVa = uint32_t(uintptr_t(table)), traitsVa = uint32_t(uintptr_t(traits));
    auto countSlot = [&](uint32_t va, int& hero, int& slot) {  // the count dword at va: hero record and 0..5
        if (va < traitsVa) return false;
        const uint32_t off = va - traitsVa;
        hero = int(off / 0x5c);
        const uint32_t in = off % 0x5c;
        if (hero >= h3::game::kHeroCount || in < 0x44 || (in - 0x44) % 4 != 0) return false;
        slot = int((in - 0x44) / 4);
        return true;
    };
    int edited = 0;
    for (int skill : skills) {
        int row = -1, heroA = 0, slotA = 0, heroB = 0, slotB = 0;
        for (int r = h3::game::kHeroCount + 9 + skill % 7; r < h3::game::kSpecialtyRowsWithPast && row < 0; ++r) {
            const uint32_t va = specVa + uint32_t(r) * 0x28;
            if (countSlot(va, heroA, slotA) && countSlot(va + 4, heroB, slotB)) row = r;
        }
        CHECK(row >= 0);
        if (row < 0) continue;
        ++edited;
        std::vector<h3::game::HeroInfo> heroes = s.db.heroes;
        std::vector<h3::game::HeroSpecialty> ours(s.db.heroSpecialties.begin(),
                                                  s.db.heroSpecialties.begin() + h3::game::kHeroCount);
        auto setCount = [&](int hero, int slot, int32_t v) {
            h3::game::HeroInfo& hi = heroes[size_t(hero)];
            (slot % 2 ? hi.armyHigh : hi.armyLow)[slot / 2] = v;
        };
        setCount(heroA, slotA, 0);
        setCount(heroB, slotB, skill);
        CHECK(h3::game::ExtendSpecialtiesPastTable(s.exe, ref::ExeFor<h3::game::ExeLayout>().heroSpecialtyTable,
                                                   ref::ExeFor<h3::game::ExeLayout>().heroTable, heroes, ours));
        CHECK(ours[size_t(row)].type == 0 && ours[size_t(row)].bonusId == skill);
        uint8_t* a = traits + size_t(heroA) * 0x5c + 0x44 + size_t(slotA) * 4;
        uint8_t* b = traits + size_t(heroB) * 0x5c + 0x44 + size_t(slotB) * 4;
        const uint32_t savedA = Get32(a), savedB = Get32(b);
        Put32(a, 0);
        Put32(b, uint32_t(skill));
        h3::game::HeroTables tables = s.tables;
        tables.specialties = &ours;
        CombatContext ce = c;
        ce.tables = &tables;
        SkillCalls edit{s, ce, levels, {}, results};
        edit.lw.masks = &s.masks;
        for (int it = 0; it < 24; ++it) {
            HeroState h = RandomHero(rng);
            h.id = row;
            h.owner = -1;
            h.level = decltype(h.level)(it < 4 ? it : 1 + rng() % 70);
            h.secSkill[size_t(skill)] = int8_t(it % 4 == 0 ? 0 : 1 + it % 3);
            edit.Run(h, skill, "edited HOTRAITS row " + Str(row) + " skill " + Str(skill) + " it " + Str(it));
        }
        calls.refused += edit.refused;
        Put32(a, savedA);
        Put32(b, savedB);
    }
    std::printf("  rows 156..255: %d unknown dwords (name pointers), %d stock skill specialties; %d edited rows, "
                "refused %d\n",
                unknownDwords, stockMatches, edited, calls.refused);
    CHECK_EQ(window.bad, 0);
    CHECK_EQ(results.bad, 0);
    CHECK_EQ(stockMatches, 0);
    CHECK_EQ(calls.refused, 0);
}

// hero::fly (GOG 0x4e59a0): the flight level and useSpell(getManaCost(FLY)) inlined. An edited SPTRAITS.TXT may give
// Fly a cost of 0 or below at a mastery (getManaCost's minimum of 1, unreachable with the game's costs 20 / 15 / 15 /
// 15); a hero without a position (the packed (-1, -1, -1): a hacked save's current hero off the map) takes the
// no-magic-terrain arm of the inlined getSpecialTerrain. The image's fly against ours (the flight level, then
// h3/adv/adv_spells' UseSpell: SpellCost with the hero's terrain -1), the whole hero record compared.
TEST(Diff_OorHeroFly) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    if (!Eng()) SKIP("ENG addresses only");
    constexpr ref::Addr kFly = {0x4e5c10, 0};          // thiscall hero::fly(int level)
    constexpr ref::Addr kSpellsPtr = {0x687fa8, 0};    // H3Spell* (81 x 0x88)
    constexpr int kSpellFly = 6;
    uint8_t* spell = const_cast<uint8_t*>(Ptr(At<uint8_t>(kSpellsPtr))) + size_t(kSpellFly) * 0x88;
    uint8_t savedCosts[16];
    std::memcpy(savedCosts, spell + 0x20, sizeof savedCosts);
    // hero::useSpell reads g_advManager's status: a zeroed manager (not active: no hero locator update).
    constexpr ref::Addr kAdvManager = {0x6992b8, 0};
    std::vector<uint8_t> advManager(0x1000, 0);
    const uint32_t savedAdv = *At<uint32_t>(kAdvManager);
    *At<uint32_t>(kAdvManager) = uint32_t(uintptr_t(advManager.data()));
    std::vector<h3::game::SpellInfo> spells = s.db.spells;
    h3::game::HeroTables tables = s.tables;
    tables.spells = &spells;
    std::mt19937 rng(6);
    Counter results;
    int refused = 0, minimum = 0;
    static const int32_t kCosts[] = {0, -1, -20, 1, 2, 15, 20, INT32_MIN, 0x7fffffff};
    for (int it = 0; it < test::Cases(4000); ++it) {
        for (int level = 0; level < 4; ++level) {
            const int32_t cost = it % 3 ? kCosts[rng() % std::size(kCosts)] : 15;
            spells[size_t(kSpellFly)].cost[level] = cost;
            Put32(spell + 0x20 + 4 * level, uint32_t(cost));
        }
        HeroState h = RandomHero(rng);
        h.x = -1;
        h.y = -1;
        h.z = -1;
        h.spellPoints = int16_t(rng() % 3 ? int(rng() % 60) : int(int16_t(rng())));
        for (int k : {14, 15, 16, 17}) h.secSkill[size_t(k)] = int8_t(rng() % 4 ? int(rng() % 4) : int(int8_t(rng())));
        const int32_t flyLevel = int32_t(rng() % 4);
        uint8_t* e = s.heroes[0];
        PutHero(e, h);
        const std::optional<int32_t> cost = h3::adv::SpellCost(h, kSpellFly, nullptr, -1, tables);
        if (!cost) {
            ++refused;
            continue;
        }
        h.flyPower = int8_t(flyLevel);
        const int32_t left = h.spellPoints - *cost;
        h.spellPoints = int16_t(left < 0 ? 0 : left);
        minimum += *cost == 1;
        ref::CallThis<void>(kFly, Vp(e), flyLevel);
        std::vector<uint8_t> mine(h3::game::kHeroStateSize, 0);
        h3::game::HeroToBytes(h, mine.data());
        std::memset(mine.data() + h3::game::kHeroBiographyOffset, 0, 16);  // as PutHero
        results.Check(std::memcmp(e, mine.data(), h3::game::kHeroStateSize) == 0,
                      "it " + Str(it) + " fly level " + Str(flyLevel) + " cost " + Str(*cost) + ": the hero record");
    }
    std::memcpy(spell + 0x20, savedCosts, sizeof savedCosts);
    *At<uint32_t>(kAdvManager) = savedAdv;
    std::printf("  refused %d, at the minimum cost 1: %d\n", refused, minimum);
    CHECK_EQ(results.bad, 0);
    CHECK(minimum > 0);
}
