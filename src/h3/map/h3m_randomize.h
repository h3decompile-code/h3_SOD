#pragma once
// game::randomizeEvents 0x4c0980 (0x4c0a80), the step of game::newMap after processRandomObjects. The homm3-decomp name
// is imprecise: it sets up the cell data of every kind of object on a new map (counters, random contents, rewards),
// builds the game's object lists (black markets, creature banks, universities, monoliths, whirlpools, subterranean
// gates, obelisks) and claims the owned dwellings, mines, garrisons and shipyards (visibility). With its callees
// getRandomSpell, randomizeUniversity, initializeCreatureBank, claimGenerator, claimMine, claimShipyard and
// checkForFlaggedGeneratorWin (game::setVisibility is SetVisibility of town_setup.h). Checked against the instructions
// (identical in both builds); spec — re/notes/h3m.md §13.5.
//
// SoD_SP hooks randomizeEvents (LoHooks on the monolith cases 0x4c1313, 0x4c140c: mod/sodsp_map.h) and newMap's call
// of it (HiHook 0x4bfcbe: the map maker's blob, map/sodsp_records.h and NewMap). sendMapChange (a network message,
// sent only in a network game) is not modelled.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "h3/game/adventure_data.h"
#include "h3/game/spells.h"
#include "h3/map/h3m_header.h"
#include "h3/map/h3m_random.h"
#include "h3/map/newmap_gates_grail.h"
#include "h3/map/town_setup.h"
#include "h3/map/h3m_scenario.h"

namespace h3::game {
struct HeroTables;
}  // namespace h3::game

namespace h3::map {

struct BlackMarket {  // TBlackMarket (0x1c), game+0x1f680
    std::array<int32_t, 7> artifacts{};
};

struct CreatureBank {                    // type_creature_bank (0x6c), game+0x4e3d8
    Army guards;                         // +0x00
    std::array<int32_t, 7> resources{};  // +0x38
    int32_t rewardType = 0;              // +0x54
    uint8_t rewardCount = 0;             // +0x58
    std::vector<int32_t> artifacts;      // +0x5c (VC6 vector; its allocator byte is stack garbage)
};

struct University {  // game+0x4e3c8 (0x10): the four secondary skills on offer
    std::array<int32_t, 4> skills{};
};

// The game's object lists randomizeEvents fills. NewfullMap::read and loadMap (§3.6) empty all of them before (the
// obelisk count comes from setupOrigData: 0).
struct ObjectLists {
    std::vector<BlackMarket> blackMarkets;                 // game+0x1f680
    std::vector<University> universities;                  // game+0x4e3c8
    std::vector<CreatureBank> creatureBanks;               // game+0x4e3d8
    std::array<std::vector<uint32_t>, 8> monolithsTwoWay;  // game+0x4e67c + 0x10·subtype (H3API: 4 bytes earlier)
    std::array<std::vector<uint32_t>, 8> monolithsOneWay;  // game+0x4e6fc + 0x10·subtype
    std::vector<uint32_t> whirlpools;                      // game+0x4e77c
    UndergroundGates gates;                                // game+0x4e78c, +0x4e79c (newmap_gates_grail.h)
    int8_t obeliskCount = 0;                               // game+0x4e3e8
};

// type_point {x:10, y:10, z:4} as the lists keep it: x in bits 0..9, y in 16..25, z in 26..29. randomizeEvents and
// the claim functions pack it in reused stack slots, so bits 10..15 and 30..31 are whatever the slot held (not
// reproduced: 0 here; compare with kPointMask).
constexpr uint32_t kPointMask = 0x3FFF03FFu;
uint32_t PackPoint(int32_t x, int32_t y, int32_t z);

struct RandomizeContext {
    // The map, the artifact and creature tables (also town, level, grow, advMapLow/High), the banned and used
    // artifacts, mapKind, the campaign and the RNG (library, resources and towns are not used).
    RandomObjectsContext objects;
    const std::vector<game::SpellInfo>* spells = nullptr;        // [0x687fa8]: level (+0x18), school (+0x1c) of 0..69
    const std::vector<game::CreatureBankSetup>* banks = nullptr; // [0x67029c] (crbanks.txt)
    const MapHeader* header = nullptr;  // pH3Main->mapInfo: teams (+0x0D), the victory condition (+0x30)
    const game::TownConstants* townConstants = nullptr;  // setVisibility: visionMargin (0x63ac70: 0.5)
    std::array<uint8_t, kPlayerCount> isDead{};  // game+0x1f636
    int32_t currentPlayer = 0;  // [0x69ccf4] (0x69bd18): the active player (its low byte goes into the records)
    bool activePlayer = false;  // [0x69ccfc] (0x69bd20) != NULL: the active player's record is set
    bool replaying = false;     // u8 [0x696a54] (0x695a74): recorded events are played (new records are dropped)
    bool tutorial = false;      // game+0x1f69d: the tutorial (a treasure chest then always gives 1500 gold)
    std::vector<std::string>* messages = nullptr;  // MessageBoxA texts ("Invalid Generator"), "caption|text"
    // The creature rows past the table as the image reads them (game::CreatureRowAt: the exe's data around it); null:
    // a monster subtype outside the table is refused.
    const game::HeroTables* heroTables = nullptr;
};

// The state randomizeEvents and its callees write besides MapObjects (cells, mines, dwellings, garrisons).
struct RandomizeState {
    ObjectLists* lists = nullptr;
    std::array<PlayerState, kPlayerCount>* players = nullptr;  // human (+0xE2), towns, shipyards (+0x8c)
    std::vector<ShroudRecord>* records = nullptr;              // game+0x4e7ac
    ScenarioState* scenario = nullptr;  // disabledShrines (+0x04: spells shrines took), disabledSpells, bannedSkills
    int64_t* stoppedAt = nullptr;       // RandomizeEvents: the cell where it stopped with kNotReproduced (diagnostics)
};

// game::getRandomSpell 0x4c9260 (0x4c9360)(bitset<5> levels): the spells 0..69 of a level in the set (level − 1 as
// the bit), with a school, not used by a shrine yet (game+0x04); with none, the used flags of those not disabled
// (game+0x4a) are cleared and it starts again (−1 if none). The Range(0, n − 1)-th is marked used. nullopt (not
// reproduced): a spell level outside 1..5 (bitset<5>::test throws).
std::optional<int32_t> RandomSpell(uint32_t levels, ScenarioState& scenario, const RandomizeContext& ctx);

// game::randomizeUniversity 0x4c03b0 (0x4c04b0)(cell): four different secondary skills not banned (game+0x4e658),
// each the Range(0, n − 1)-th of those left; the cell data gets the university's index (bits 13..24) and the skills
// are appended to the universities. kNotReproduced: fewer than four skills (bitset<28>::test throws).
int RandomizeUniversity(MapCell& c, const RandomizeState& st, const RandomizeContext& ctx);

// initializeCreatureBank 0x47a6c0 (0x47ad40)(bank, type): the level by Range(1, 100) against the levels' chances, its
// guards, resources and reward creature; relics, major, minor and treasure artifacts by their counts
// (RandomArtifactOfLevel 16, 8, 4, 2); one or two (or three) guard stacks are split into more (1 → 5 stacks, 2 → 2 + 3,
// 3 → 2 + 2) and, by Range(1, 100) against the upgrade chance, one stack is upgraded (none for the RoE elementals).
// kNotReproduced: a type outside the table, an artifact search that never ends, an upgrade of an empty stack or of a
// creature past the tables.
int InitializeCreatureBank(CreatureBank& b, int32_t type, const RandomizeContext& ctx);

// The upgrade tests initializeCreatureBank uses, for SoD_SP's blob records (h3/map/sodsp_records.h):
// isBaseCreature 0x47aa50 (H3Creature::HasUpgrade) and upgradedCreatureType 0x47aad0 (H3Creature::GetUpgrade, -1
// without one). nullopt: a creature outside the table or an entry past the town table.
std::optional<bool> CreatureHasUpgrade(int32_t creature, const std::vector<game::CreatureInfo>& creatures);
std::optional<int32_t> CreatureUpgrade(int32_t creature, const std::vector<game::CreatureInfo>& creatures);

// game::claimMine 0x4c63a0 (0x4c64a0)(index, owner, 0): the owner byte, then setVisibility(mine, owner, 3, 0) for an
// owner other than −1. kNotReproduced: an index past the mines or a visibility cell outside the array.
int ClaimMine(int32_t index, int32_t owner, MapObjects& s, const RandomizeState& st, const RandomizeContext& ctx);

// game::claimGenerator 0x4c6470 (0x4c6570)(index, owner): a new owner updates the dwelling's bonus in the old and the
// new owner's towns (not modelled: kNotReproduced when either owner has towns), then setVisibility(dwelling, owner,
// 3, 0) for an owner other than −1 and the "flag all dwellings" victory check (checkForFlaggedGeneratorWin 0x5f29a0
// (0x5f2dc0): kNotReproduced when it is won — checkEndGame is not modelled). kNotReproduced also for an index past
// the dwellings.
int ClaimGenerator(int32_t index, int32_t owner, MapObjects& s, const RandomizeState& st, const RandomizeContext& ctx);

// game::claimShipyard 0x4c66f0 (0x4c67f0)(point, owner): if the owner in the cell data (low byte, signed) differs: the
// point leaves the old owner's shipyards, a non-negative owner gets setVisibility(point, owner, 3, 0) and the point
// in its shipyards, and the low byte := owner. kNotReproduced: a hero on the cell (heroes are not modelled), a cell
// outside the array, an owner 8..127 (past the players).
int ClaimShipyard(uint32_t point, int32_t owner, MapObjects& s, const RandomizeState& st, const RandomizeContext& ctx);

// game::randomizeEvents: over the levels, rows and columns inside the map size, every entrance cell by its type (the
// table is in the .cpp). 0 or kNotReproduced (the state is then not meaningful).
int RandomizeEvents(MapObjects& s, const RandomizeState& st, const RandomizeContext& ctx);

}  // namespace h3::map
