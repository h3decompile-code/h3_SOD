#pragma once
// The heroes of a new game: game::processOnMapHeroes 0x4caad0 (0x4cabd0) and game::createTownHeroes(HeroId*) 0x4c9d00
// (0x4c9e00), which game::newMap 0x4bfb30 (0x4bfc30) calls after processOnMapTowns and aiExamineMap, with
// hero::initialize(HeroExtra const*) 0x4d8da0 (0x4d8ab0), type_obscuring_object::obscureCell 0x4d7840 (0x4d7550) for
// a hero, town::placeInMap 0x5c17b0 (0x5c1b90), hero::placeInMap 0x4d7b70 (0x4d7880) with game::recordShowHero
// 0x49c790 (0x49c8c0) and town::giveSpells 0x5be430 (0x5be840); the level and artifact helpers are in
// h3/game/hero_level.h. Checked against the instructions; the code of both builds is the same except
// town::giveSpells: ENG's Conflux-grail branch gives the spells below Wisdom + 3 levels and never spell 57, RUS every
// spell the town does not exclude. sendMapChange (hero::placeInMap) only sends with network play and is not modelled.
// HD Mod / SoD_SP / plugins hook createTownHeroes (0x4c9e03 HD+ patch and a hook, 0x4c9e39), obscureCell (0x4d7840),
// hero::placeInMap (0x4d7bf0, 0x4d7c4b) and hero::initialize (0x4d91c0, 0x4d91c5). Ported in the mod: SoD_SP's 0x4d7bf0
// (mod::MarkHeroHired); the others are not.
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "h3/game/hero_level.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/map/h3m_header.h"
#include "h3/map/h3m_heroes.h"
#include "h3/map/h3m_random.h"
#include "h3/map/h3m_scenario.h"
#include "h3/map/town_setup.h"

namespace h3::map {

constexpr int32_t kHeroObject = 34;
constexpr uint8_t kPrisonOwner = 0x41;  // heroOwner of a prison's hero (readHeroData)

// What the two functions read and write.
struct HeroPlacement {
    game::HeroLevelWorld level;                // tables, constants, banned skills, the level limit, aiExamineMap's
                                               // statistics, the campaign (level.world), the RNG and sRand's seed
    const game::HeroWorld* world = nullptr;    // equipArtifact (map kind, build), getMobility (mines, towns, players,
                                               // difficulty), isHuman (createTownHeroes), the campaign
    game::HeroWorld* liveWorld = nullptr;      // *world when it is writable: its players' AI type follows a hero
                                               // list appended past the 8 slots (newMap; null: a snapshot)
    TownWorld* towns = nullptr;                // cells (body), visibility, teams (header), map size, the town vector,
                                               // the spell table, the current player
    ScenarioState* scenario = nullptr;         // hero setups (+0x301 written), biographies, heroOwner, heroMayBeHiredBy
    GameStart* start = nullptr;                // townType, heroMaybe (written), hero classes (createTownHeroes)
    const MapHeader* header = nullptr;         // the player slots: generate hero (+0x0b), main town (+0x14, +0x16)
    std::vector<game::HeroState>* heroes = nullptr;  // the 156 heroes
    std::array<PlayerState, kPlayerCount>* players = nullptr;  // heroCount (+0x01), heroes (+0x08)
    const std::array<int32_t, 8>* chosenHeroes = nullptr;  // createTownHeroes' argument (newMap's heroes; may be null)
    std::vector<ShowHeroRecord>* records = nullptr;
    // newMap's list of all records in order (game+0x4e7ac's order; null: none). With the heroes' look (game::HeroLook)
    // the shroud records come between the heroes': the looks go here, and the heroes after the first look too.
    PlayRecordList* playRecords = nullptr;
    bool rus = false;                          // town::giveSpells' Conflux-grail branch
};

// hero::initialize GOG 0x4d8b30 (setup) for heroes[index] from scenario setup `setup` (0..155): number, position,
// owner, id, class, patrol, and what the setup customizes — name (strncpy 13), portrait, primary skills, secondary
// skills (giveSS of each listed skill), army, spells, artifacts (all removed, the setup's equipped in their slots, the
// backpack emptied and refilled), gender, biography, experience (set to 0 and given with checkLevel, then checkLevel;
// campaign 8 map 3: the experience of hero 151's level + 5) — then spell points and movement. 0 or kNotReproduced: a
// hero id outside 0..155 or past the tables, a listed skill outside 0..27, a skill list reaching a biography string, an
// equipped artifact id outside 0..143, a scroll spell past 0..69 whose byte is not in the records (SP-24), or what
// the called functions do not reproduce (the hero is partly updated).
int InitializeHeroFromSetup(game::HeroState& h, int setup, HeroPlacement& c);

// type_obscuring_object::obscureCell(type, id) for a hero: nothing if it is visible; otherwise it becomes visible,
// its position goes into +0x07, the cell's object type, entrance flag and data are kept in the hero and replaced by
// {type, id} with the entrance flag; a town entrance underneath gets the hero as its visiting hero. 0 or
// kNotReproduced: a cell outside the array, or a town underneath outside the town vector (-1: NULL in the original).
int ObscureHeroCell(game::HeroState& h, int32_t type, int32_t id, HeroPlacement& c);

// hero::placeInMap(player, position, flag): a show-hero record, the hero into the player's list, heroOwner and
// heroMayBeHiredBy, owner and position (+0x47 := 2), flag: flags bits 17 and 18 cleared, then ObscureHeroCell(34, id).
// heroIndex: the hero's index in the 156 (the record keeps its pointer). 0 or kNotReproduced: a player outside 0..7,
// a ninth hero in a player's list, a hero id outside 0..155, or what ObscureHeroCell does not reproduce.
int PlaceHero(int heroIndex, int32_t player, uint32_t position, bool flag, HeroPlacement& c);

// town::giveSpells GOG 0x5be030 (hero): with a hero, it; without, the visiting and then the garrison hero (none:
// nothing). A hero with a spellbook in a town with a mage guild learns the guild's spells of levels below Wisdom + 2
// (up to the guild's level), or in a Conflux with the grail every spell the town does not exclude (ENG: below Wisdom +
// 3 levels and not 57). 0 or kNotReproduced: a hero id outside 0..155, a guild level past 4, a guild slot past the 30,
// a spell id outside 0..69, or a spell table shorter than 70.
int GiveTownSpells(const game::TownState& t, int hero, HeroPlacement& c);

// game::processOnMapHeroes: for each of the 156 hero setups — the setup's hero on the map (x not negative) whose cell
// to the left (x - 1) is a town entrance (and not a prison's) moves onto it (x - 1 in the setup); hero::initialize
// (setup); a hero on the map that is not a prison's joins its owner's list, obscures its cell and reveals its scouting
// radius (setVisibility without a record). 0 or kNotReproduced: a cell outside the array (a hero at x 0 of the first
// row of level 0: the original reads the cell before the array), a setup hero outside 0..155 (NULL), an owner outside
// 0..7, a ninth hero in a player's list, or what the called functions do not reproduce.
int ProcessOnMapHeroes(HeroPlacement& c);

// The heroes' look while the map is made (game::HeroLook): setVisibility around the hero for its owner, recorded into
// `records` (null: with the towns' records). `towns` must outlive it.
std::function<void(const game::HeroState&)> NewMapLook(const game::HeroTables* tables,
                                                       const game::HeroLevelConstants* constants, TownWorld& towns,
                                                       PlayRecordList* records);

// game::createTownHeroes(heroes): for each player whose slot generates a hero: the town at the slot's main town
// position, the hero (the chosen one of a human player, else getStartingHeroId of the player's town type), heroMaybe if
// unset, heroOwner, town::placeInMap (hero::placeInMap at the town with flag 1), town::giveSpells; campaign 8 map 3:
// giveExperience(experience of hero 151's level + 5). 0 or kNotReproduced: no town there (NULL in the original), no
// starting hero (StartingHeroId), a hero outside 0..155, or what the called functions do not reproduce.
int CreateTownHeroes(HeroPlacement& c);

}  // namespace h3::map
