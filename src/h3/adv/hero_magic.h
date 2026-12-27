#pragma once
// A hero's adventure-map magic and the boats it may summon, as the AI's own search (searchArray::seedPosition, type 4)
// reads them. Checked against the instructions (identical code in both builds; ENG addresses, RUS in parentheses):
//  - NewmapCell::getMagicTerrainType 0x4fd590 (0x4fd2b0), H3Hero::GetSpecialSpellTerrain 0x4e5210 (0x4e4ef0);
//  - hero::getSpellSchoolLevel 0x4e5370 (0x4e5050), H3Hero::GetSpellExpertise 0x4e52f0 (0x4e4fd0),
//    H3Hero::CalculateSpellCost 0x4e54b0 (0x4e5190) with H3Army::HasCreatureType 0x44a850 (0x44b0e0);
//  - hero::canSummonBoat 0x4e57c0 (0x4e54a0), hero::findSummonableBoat 0x4e5710 (0x4e53f0), game::getHeroBoat
//    0x4ce5c0 (0x4ce6c0), game::getNewBoatId 0x4bae30 (0x4baf40) with type_obscuring_object::type_obscuring_object
//    0x4d76e0 (0x4d73f0).
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/adv/terrain_cost.h"
#include "h3/content/ids.h"
#include "h3/game/hero_state.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_objects.h"

namespace h3::adv {

// Adventure spells the search looks at.
enum : int32_t {
    kSpellSummonBoat = content::Raw(content::SpellId::SummonBoat), kSpellFly = content::Raw(content::SpellId::Fly),
    kSpellWaterWalk = content::Raw(content::SpellId::WaterWalk),
    kSpellDimensionDoor = content::Raw(content::SpellId::DimensionDoor),
    kSpellTownPortal = content::Raw(content::SpellId::TownPortal),
};

// The magic terrains (MagicTerrainType's results; getSpellSchoolLevel's terrain argument).
enum : int32_t {
    kNoMagicTerrain = -1, kMagicPlainsTerrain = 1, kLucidPoolsTerrain = 6, kFieryFieldsTerrain = 7,
    kRocklandsTerrain = 8, kMagicCloudsTerrain = 9,
};

// NewmapCell::getMagicTerrainType GOG 0x4fcf40: the special ground of the cell (SpecialTerrain) as a magic terrain:
// 0x2E magic plains 1, 0xE2 fiery fields 7, 0xE4 lucid pools 6, 0xE5 magic clouds 9, 0xE7 rocklands 8, anything else
// -1. nullopt: what SpecialTerrain does not reproduce.
std::optional<int32_t> MagicTerrainType(const map::MapCell& c, const map::MapObjects& s, const std::vector<HeroUnder>& heroes);

// hero::getSpecialTerrain GOG 0x4e4fa0 [H3Hero::GetSpecialSpellTerrain]: -1 when the hero's position fields are x
// 0x3ff, y 0x3ff, z 0xf (no position); else the magic terrain of its cell (the 10-bit signed x, y and 4-bit signed z,
// indexed by the map's size without a check). nullopt: a cell past the map, or MagicTerrainType's cases.
std::optional<int32_t> SpecialSpellTerrain(const game::HeroState& h, const map::MapBody& m, const map::MapObjects& s,
                                           const std::vector<HeroUnder>& heroes);

// hero::getSpecialTerrainObjectType GOG 0x4e4ec0: 0 (NOTHING) for a hero without a position (getLocation equal to the
// packed (-1, -1, -1)); else NewmapCell::getSpecialTerrain of its cell (the special ground object type, 21 cursed
// ground). nullopt: a cell past the map, or SpecialTerrain's cases.
std::optional<int32_t> SpecialTerrainObjectType(const game::HeroState& h, const map::MapBody& m,
                                                const map::MapObjects& s, const std::vector<HeroUnder>& heroes);

// hero::getSpellSchoolLevel GOG 0x4e5100 (schools, terrain): 3 when the magic terrain covers one of the schools (1:
// all, 6: water 4, 7: fire 2, 8: earth 8, 9: air 1); else the best of the hero's school skills for them (air 0xd8 —
// only when above 0 —, fire 0xd7, earth 0xda, water 0xd9; signed levels).
int32_t SpellSchoolLevel(const game::HeroState& h, uint32_t schools, int32_t terrain);

// hero::getSpellLevel GOG 0x4e5080 [H3Hero::GetSpellExpertise] (spell, terrain): Armageddon (26) is expert with
// Armageddon's Blade (128) in a body slot or its combination worn; otherwise SpellSchoolLevel with the spell's schools.
// nullopt: a spell past the table.
std::optional<int32_t> SpellExpertise(const game::HeroState& h, int32_t spell, int32_t terrain, const game::HeroTables& t);
// hero::getSpellLevel GOG 0x4e5080 called on a null hero (combatManager::initiateSpell for a side without a hero: a
// faerie dragon's F in a hero-less garrison): 3 when the magic terrain covers the spell's schools - getSpellSchoolLevel
// GOG 0x4e5100 returns before it reads the hero. nullopt where the original reads the null hero (Armageddon's
// artifact test, the school skills) or a spell past the table.
std::optional<int32_t> SpellExpertiseWithoutHero(int32_t spell, int32_t terrain, const game::HeroTables& t);

// hero::getManaCost GOG 0x4e5240 (H3Hero::CalculateSpellCost)(spell, opponent, terrain): 0 for spell 57; else the spell's cost at its expertise (as
// SpellExpertise), +2 when the opponent's army (types; null: none) holds creatures 20 or 21 and then −2 when the hero's
// holds 34 or 35, at least 1. An expertise above 3 (a hacked school skill) reads past the four costs as the original
// does (game::SpellCostAt). nullopt: a spell past the table, a read the original makes into a heap pointer.
std::optional<int32_t> SpellCost(const game::HeroState& h, int32_t spell, const int32_t* opponentTypes, int32_t terrain,
                                 const game::HeroTables& t);

// game::getHeroBoat GOG 0x4ce900 (hero, 0) then hero::findSummonableBoat: the active boat of the hero (+0x20 the hero,
// +0x24 0); else the active boat with +0x24 0 owned by `player` ([0x69ccf4] (0x69bd18), the current player's number) or
// nobody (0xff) nearest to the hero (|dx| + |dy| of the signed 16-bit positions; the last of equal distances). Its
// index, or -1.
int32_t FindSummonableBoat(const game::HeroState& h, const std::vector<map::Boat>& boats, int32_t player);

// game::getNewBoatId GOG 0x4bb170: the first inactive boat (+0x18 0); with none, -1 when there are 64 boats or more,
// else a new boat is appended (type_obscuring_object's values: position -1, nothing obscured, inactive; the fields the
// constructor leaves are the caller's stack garbage, 0 here) and its index returned.
int32_t NewBoatId(std::vector<map::Boat>& boats);

// hero::canSummonBoat: the hero has Summon Boat (spell 0) available and its mana covers the spell's cost at the school
// level of its magic terrain (at least 1); then a summonable boat, or — with the school level 2 or more without the
// terrain — a new boat (NewBoatId: may append one). A school level above 3 reads past the costs (game::SpellCostAt).
// nullopt: a cell past the map, an empty spell table, a cost read the original makes into a heap pointer.
std::optional<bool> CanSummonBoat(const game::HeroState& h, const map::MapBody& m, map::MapObjects& s,
                                  const std::vector<HeroUnder>& heroes, const game::HeroTables& t, int32_t player);

}  // namespace h3::adv
