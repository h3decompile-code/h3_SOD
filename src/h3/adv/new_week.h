#pragma once
// The new week and the new month: game::perWeek 0x4c8440 (0x4c8540) and game::perMonth 0x4c8c00 (0x4c8d00) with their
// callees, checked against the instructions (identical code in both builds; ENG addresses, RUS in parentheses):
//  - town::getGrowthRate 0x5bff60 (0x5c0340), town::getLegionBonus 0x5bfd00 (0x5c00e0), playerData::hasGivenArtifact
//    0x4ba970 (0x4baa80), town::increasePopulation 0x5c01d0 (0x5c05b0), town::setSummoningGenerator 0x5bdb50
//    (0x5bdf60);
//  - generator::grow 0x4b8760 (0x4b8870) with armyGroup::initialize 0x44a7d0 (0x44b060) and [H3Army::AddStack];
//  - game::giveTroopsToNeutralTown 0x4bf230 (0x4bf330) with town::getArmy 0x5c1860 (0x5c1c40),
//    armyGroup::getCreatureTotal 0x44aa90 (0x44b320), armyGroup::canJoin 0x44a920 (0x44b1b0), [H3Army::Clear]
//    0x44a830 (0x44b0c0);
//  - H3Main::PlaceObjectOnMap 0x4c9550 (0x4c9650) (NewfullMap::setObjectType and placeObject: h3m_resolve.h,
//    h3m_place.h), [H3Main::GetHero] 0x4317d0 (0x4316a0).
// Ported elsewhere and called from here: setWeeklyRecruits (newmap_recruits.h), getRandomMonster and
// GetRandomArtifactOfLevel (h3m_random.h), the rumour setters and setupAdjacentMons (newmap_tail.h),
// type_obscuring_object::obscureCell/restoreCell of a hero (pathfinder.h). Not ported: advManager::completeDraw
// 0x40f7d0 (0x40f8d0) at the end of perMonth (it redraws the adventure map; a callback).
//
// game::perDay 0x4c7ca0 calls them: day > 7 → day := 1 and perWeek (which increments the week); then week > 4 → week
// := 1 and perMonth (which increments the month).
//
// The mod's hooks (h3/mod/options.h): SoD_SP's HiHooks on perWeek's Range(1, 4) 0x4c848e (DisableWeeklyGrowth) and
// perMonth's Range(1, 10) 0x4c8c1e (DisablePlague, DisableDoubleGrowth), its LoHook 0x4c8872 (the monster growth, with
// the pack loaded). Not ported: wzx_HW LoHooks 0x4c884d (perWeek's cell switch), 0x4c8ddd,
// 0x4c8eaf, 0x4c8ee1 (perMonth's monster placement) and its HiHook on giveTroopsToNeutralTown 0x4bf230.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_objects.h"
#include "h3/map/newmap.h"
#include "h3/model/game.h"

namespace h3::adv {

// The weights of the dwelling levels giveTroopsToNeutralTown draws (0x6779b0 (0x6769d0), i32[6]; the sum past them
// gives level 6).
extern const std::array<int32_t, 6> kNeutralTroopLevelWeights;
// The creatures of a "month of the X" (0x63e678 (0x63d658), i8[12]).
extern const std::array<int8_t, 12> kMonthCreatures;
constexpr int32_t kStatueOfLegion = 133;  // the growth artifact getGrowthRate asks hasGivenArtifact about
constexpr int32_t kImp = 42, kFamiliar = 43;  // the week of the imp (an Inferno with the grail)

// What the town growth functions read besides the town.
struct GrowthWorld {
    const std::vector<game::CreatureInfo>* creatures = nullptr;  // [0x6747b0] (0x6737d0): grow
    const game::TownConstants* townConstants = nullptr;          // hordes 0x6887f0, horde buildings 0x642e30
    const game::HeroTables* tables = nullptr;                    // hero::isWieldingArtifact
    // The heroes (game+0x21620), the towns (game+0x21610, hasGivenArtifact's garrisons) and the players' lists
    // (playersInfo heroCount +0x01, heroes +0x08, towns +0x3e / +0x40) on the model facade: model::GameOf(g) for a
    // classic game, model::Game::Extended for a game with more players.
    model::Game game;
    // getLegionBonus: the hero standing in the town's entrance. The extended storage has no map yet: null there (no
    // hero is standing in a town's entrance).
    const map::MapBody* body = nullptr;
};

// playerData::hasGivenArtifact(art): a hero of the player (+0x08, heroCount of them), then the garrison hero of one of
// the player's towns (+0x40, townCount of them) wields it (hero::isWieldingArtifact). nullopt: a hero index of −1 or
// past the heroes, a town index of −1 or past the towns (the original dereferences NULL or reads past the vectors).
std::optional<bool> HasGivenArtifact(const model::Game& g, int32_t player, int32_t artifact, const game::HeroTables& t);
std::optional<bool> HasGivenArtifact(int32_t player, int32_t artifact, const GrowthWorld& w);

// town::getLegionBonus GOG 0x5bf900 (level): the pieces of the Statue of Legion (118..122) worn by the garrison hero
// (+0x0c) and by the visiting hero (+0x10; when there is none, the hero standing in the town's entrance cell), each
// giving 5, 4, 3, 2, 1 creatures for the levels whose level % 7 is 1..5 (none for 0 and 6). nullopt: a hero index past
// the heroes, a cell outside the cells.
std::optional<int32_t> LegionBonus(model::Town t, int32_t level, const GrowthWorld& w);
std::optional<int32_t> LegionBonus(const game::TownState& t, int32_t level, const GrowthWorld& w);

// town::getCastleGrowthBonus GOG 0x5bf570 (creature): the creature's growth with a castle (hasBuilding(9, false)),
// half of it with a citadel (8), else 0. nullopt: a creature past the creature table (with a castle or citadel).
std::optional<int32_t> CastleGrowthBonus(model::Town t, int32_t creature, const GrowthWorld& w);
std::optional<int32_t> CastleGrowthBonus(const game::TownState& t, int32_t creature, const GrowthWorld& w);

// town::getAssembledLegionBonus GOG 0x5bf810 (dwelling): for an owned town whose owner has the Statue of Legion
// (playerData::hasGivenArtifact), (getCastleGrowthBonus + growth) / 2 of the dwelling's creature
// (g_dwellingType[type][dwelling]); else 0. nullopt: a type outside 0..8 or a dwelling outside 0..13 (past the
// table's row), what HasGivenArtifact or CastleGrowthBonus refuse.
std::optional<int32_t> AssembledLegionBonus(model::Town t, int32_t dwelling, const GrowthWorld& w);
std::optional<int32_t> AssembledLegionBonus(const game::TownState& t, int32_t dwelling, const GrowthWorld& w);

// town::hasGarrison GOG 0x5bdfe0: a visiting hero, or a creature in town::getArmy (the garrison hero's army, else the
// town's). nullopt: a garrison hero past the heroes.
std::optional<bool> TownHasGarrison(const game::TownState& t, const std::vector<game::HeroState>& heroes);

// town::getGrowthRate GOG 0x5bfb60 (level) (a short): 0 without the dwelling of the level (builtIncluded bit 30 +
// level) or, for levels 0..6, with the upgraded dwelling; else the creature's growth (kTownCreatures[type][level]) +
// the castle's (built bit 9: the growth) or the citadel's (bit 8: half of it); for an owned town + the Statue of
// Legion's ((castle ? growth : citadel ? growth/2 : 0) + growth)/2 when the owner has it, + LegionBonus; + the bonus of
// the first built horde building (18, 19, 24, 25 in builtIncluded) whose level is this one; + the low word of
// dwellingBonus[level]; with the grail (builtIncluded bit 26) + half of that. 16-bit arithmetic. level 0..14 (perMonth
// asks for 14: the dwelling bit 44 is never set). nullopt: a level outside 0..14, a town type outside 0..8 or level 14
// with bit 44 set (the original reads another row of the creature table), an owner past the players, what
// HasGivenArtifact or LegionBonus do not reproduce.
std::optional<int16_t> GrowthRate(model::Town t, int32_t level, const GrowthWorld& w);
std::optional<int16_t> GrowthRate(const game::TownState& t, int32_t level, const GrowthWorld& w);

// town::increasePopulation(creature1, creature2, bonus): for levels 0..13 with a positive growth rate the recruits of
// the level grow by it, + bonus when the level's creature is creature1 or creature2, halved (toward zero) in a neutral
// town (owner −1). 16-bit arithmetic. 0 or kNotReproduced (GrowthRate).
int IncreasePopulation(model::Town t, int32_t creature1, int32_t creature2, int32_t bonus, const GrowthWorld& w);
int IncreasePopulation(game::TownState& t, int32_t creature1, int32_t creature2, int32_t bonus, const GrowthWorld& w);

// generator::grow GOG 0x4b8a60 (0): the guards are emptied; every creature (≠ −1) of the dwelling gets its growth as
// the count available (a short), and a creature of level 4 or more also a guard stack of 3 × that count (AddStack(c,
// 3·n, −1)). false: a creature past the creature table.
bool GrowGenerator(map::Dwelling& d, const std::vector<game::CreatureInfo>& creatures);

// town::setSummoningGenerator: the dwellings whose owner (+0x57) is the town's owner; none: portalCreature := −1.
// Otherwise one by Range(0, n − 1) and, among its creatures ≠ −1 (none: nothing changes), the (rand() % count)-th
// becomes portalCreature with its growth as portalCount (a short). false: a creature past the creature table.
bool SetSummoningGenerator(game::TownState& t, const std::vector<map::Dwelling>& dwellings,
                           const std::vector<game::CreatureInfo>& creatures, Random& rng);

// What giveTroopsToNeutralTown reads besides the town.
struct NeutralTroopsWorld {
    const std::vector<game::CreatureInfo>* creatures = nullptr;
    std::vector<game::HeroState>* heroes = nullptr;  // town::getArmy: a garrison hero's army
    map::GameDate date;                              // game+0x1f63e
    Random* rng = nullptr;
};

// game::giveTroopsToNeutralTown(i): the week number w = min((short)((month·4 + week − 5)·7 + day) / 7, 8); s =
// three Range(0, w + 1) summed; the level is the first whose weight (kNeutralTroopLevelWeights) is at least what is
// left of s (6 past them). The creature is the town type's creature of the level, or its upgrade if the army
// (getArmy: the garrison hero's, else the town's) already has some of it; n = its growth. If it cannot join (no stack
// of it, no empty slot), the stack with the lowest aiValue × count below the creature's aiValue × n is cleared (none:
// nothing more happens). Then AddStack(creature, n, −1), the recruits of the level and of its upgrade lose n (not below
// 0, 16-bit), and a base creature becomes the upgrade in every stack with a 5% chance (Range(1, 100) <= 5). 0 or
// kNotReproduced: a town type outside 0..8, a garrison hero past the heroes, a creature past the table.
int GiveTroopsToNeutralTown(game::TownState& t, const NeutralTroopsWorld& w);

// H3Main::PlaceObjectOnMap(x, y, z, type, subtype, setup): type 71 (a random monster) becomes 54; a new object {setup,
// x, y, z, template 0, random Range(0, 255)} gets its template by setObjectType(type, subtype, −1) — for a hole (124)
// setObjectType(124, 0, the cell's terrain) —, is appended to the objects and placed (placeObject(last, 1); a hero in
// a covered cell is lifted around its recalculation). 0 or kNotReproduced (what SetObjectType or PlaceObject do not
// reproduce, a hole's cell outside the cells).
struct PlaceOnMapContext {
    map::MapObjects* objects = nullptr;
    map::MapBody* body = nullptr;
    int32_t mapWidth = 0, mapHeight = 0;
    map::ObjectLibrary* library = nullptr;
    res::ResourceContext* resources = nullptr;
    Random* rng = nullptr;
    // A hero standing in a cell the object covers (restoreCell, the cell recalculated, obscureCell).
    std::vector<game::HeroState>* heroes = nullptr;
    std::vector<game::TownState>* towns = nullptr;
};
int PlaceObjectOnMap(int32_t x, int32_t y, int32_t z, int32_t type, int32_t subtype, uint32_t setup,
                     PlaceOnMapContext& c);

// What perWeek and perMonth read besides the game state: the tables, texts and callbacks of game::newMap's context
// (tables, townConstants, objectTypes, the library and resources of `load`, the rumour texts, rus, categoryStat) and
// completeDraw.
struct WeekContext {
    map::NewMapContext* game = nullptr;
    std::function<void()> completeDraw;  // advManager::completeDraw(false) at the end of perMonth (UI; may be empty)
    const char* failedStep = nullptr;    // output: the step that returned kNotReproduced
};

// game::perWeek:
//  - the week: weekType := 0, weekCreature := Range(0, 14); unless week (before the increment) is 4, Range(1, 4) == 1
//    makes it a week of a creature: weekType := 1, and the creature is the (rand() % n)-th, counting down from 117 (RoE)
//    or 144, of the creatures with a town and a level ≥ 0 (RoE: without 112..115; the second pass also skips town 8 —
//    the count does not), −1 if the count runs out; then an Inferno (type 3) with the grail (built bit 26) makes it the
//    week of the imp: weekType 2, creatures 42 and 43 with the imp's growth as the bonus (else the week's creature with
//    bonus 5);
//  - every town: increasePopulation(creature, creature2, bonus) and manaVortex := 1; week += 1;
//  - the players' tavern heroes (+0x28, +0x2c) are released (heroOwner 0xFF, slot −1) unless flags bit 17 is set;
//    setWeeklyRecruits for every living player; every dwelling grows (generator::grow);
//  - every entrance cell (levels, rows, columns inside the map size): a hero is taken off first (restoreCell) and put
//    back after (obscureCell), then by the object type: fountain of fortune (30) Range(0, 3) (0: 15) into bits 13..16;
//    magic spring (48) bit 6 set; monster (54) without bit 18 grows by a tenth (the count in bits 0..11 · 16 + 27..30,
//    at most 64000); mystical garden (55) bits 6..9 cleared, then 0x15 or 0x16 (Range(0, 1)) << 6 ORed in (bit 10 is set); refugee camp (78) a random
//    monster of level 0..6 as the subtype with its growth as the data; water wheel (109) bits 0, 2..4 cleared and bit
//    1 set; windmill (112) resource Range(1, 5) into bits 0..3 (xor of the cleared field) and amount Range(3, 6) into
//    13..16;
//  - every hero's flags bit 1 is cleared; the rumour (Range(1, 100): < 33 canned, < 66 map, else special);
//  - every neutral town (owner < 0) gets troops (giveTroopsToNeutralTown) with Range(0, 100) < 80 with a fort, citadel
//    or castle (built bits 7..9), else < 40;
//  - every living player's Dungeon towns (type 5) with the summoning portal (built bit 22): setSummoningGenerator.
// 0 or kNotReproduced (ctx.failedStep names the step; the state is then partly changed).
int PerWeek(map::NewMapGame& g, WeekContext& ctx);

// game::perMonth: month += 1; r = Range(1, 10); after the week of the imp monthType 1 with creature 42; else r <= 5 or
// the tutorial: monthType 0, monthCreature Range(0, 9); r <= 9: monthType 1 (the month of a creature), the creature
// kMonthCreatures[Range(0, 11)]; r = 10: monthType 2 (the plague). Every town, levels 0..14 with a positive growth
// rate: in a month of a creature (not after the week of the imp) the recruits of the creature's level double (16-bit
// shift); in the plague they lose the growth rate (not below 0) and are halved. In a month of a creature, every cell
// (levels; then rows by the width, columns by the height — the original swaps the bounds) that is no entrance, can be
// dug (flag 0x40), is neither water nor rock nor an event gets with Range(1, 200) == 1 a monster of the creature
// (PlaceObjectOnMap(x, y, z, 71, creature, 0)) with Range(advMapLow, advMapHigh) in bits 1..11 (bit 0 cleared) and
// Range(1, 10) in bits 12..16; then setupAdjacentMons. Then the merchant's 7 artifacts (GetRandomArtifactOfLevel 2, 2,
// 2, 4, 4, 4, 8) and completeDraw. 0 or kNotReproduced (ctx.failedStep).
int PerMonth(map::NewMapGame& g, WeekContext& ctx);

// The RandomObjectsContext of the game during play (GetRandomArtifactOfLevel, getRandomMonster, RefreshMapItemAppearance
// — game::convertObject).
map::RandomObjectsContext PlayObjectsContext(map::NewMapGame& g, const map::NewMapContext& nc);

}  // namespace h3::adv
