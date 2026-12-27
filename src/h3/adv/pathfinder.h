#pragma once
// The adventure-map pathfinder: searchArray (H3API H3Pathfinder, 0x70 bytes; the game's object is [0x6992d4]
// ([0x6982fc])). Checked against the instructions (identical code in both builds; ENG addresses, RUS in parentheses):
//  - searchArray::init 0x4b11c0 (0x4b1290), close 0x4b1260 (0x4b1330), clear 0x4b1290 (0x4b1360);
//  - searchArray::seedPosition 0x56b710 (0x56b440): the search for a hero from a position, with pushPoint 0x4b17d0
//    (0x4b18a0) and testPossibleDirections 0x4b2060 (0x4b2130);
//  - the entrance rules: searchArray::enter_trigger 0x56ae10 (0x56ab40), enterLith 0x56a6d0 (0x56a400), enterGate
//    0x56aa00 (0x56a730), enterTown 0x56ab20 (0x56a850), check_adjacent_monster 0x56a630 (0x56a360);
//  - searchArray::buildPath 0x56a3a0 (0x56a0d0): the path to the hero's destination;
//  - helpers: advManager::findAdjacentMonster 0x41a3c0 (0x41a4f0), NewmapCell::cellIsTrigger 0x4fd2d0 (0x4fcff0),
//    NewmapCell::getMapObject 0x4fd220 (0x4fcf40), hero::CanFlyOnTile 0x4e5f50 (0x4e5c30), armyGroup::getNativeTerrain
//    0x44c260 (0x44caf0), armyGroup::getCreatureTotal 0x44aa90 (0x44b320), type_obscuring_object::restoreCell
//    0x4d7950 (0x4d7660) and obscureCell 0x4d7840 (0x4d7550), game::getTownId 0x4bb530 (0x4bb630),
//    game::getUndergroundGateExit 0x4cdb00 (0x4cdc00).
// Search types (type_search_type, homm3-decomp findpath.h; kSearchNormal .. kSearchAiAlternate below): 0 the movement arrows of the human player (H3AdventureManager::MovementCalculationsMouse 0x419400);
// 1 aiChooseDestination 0x42e0b0 (0x42df80); 2 the other heroes' reach in markDestinations 0x42f570 (0x42f440);
// 3 aiMarkDangerZones 0x42de50 and type_town_threat_checker::checkTowns 0x4280e0; 4 and 5 the AI's own destination
// search (findAllDestinations 0x42edd0 (0x42eca0) -> markDestinations: type 4 with the adventure spells when
// aiChooseDestination asks for them, 5 without — aiChooseDestination otherwise and valueOfHiring 0x431bd0 (0x431aa0)).
// Types above 3 set +0x04 and value the hostile objects on the way (aiValueOfEvent: an input, SearchAi); type 4 also
// considers Dimension Door, Fly, Water Walk, Summon Boat and Town Portal (the type-4 parts: searchArray::checkTownPortal
// 0x56b320 (0x56b050), enterHostileTrigger 0x56ada0 (0x56aad0), check_adjacent_monster's valuation, aiGetShipCost
// 0x431160 (0x431030) for bought boats; the spell helpers in h3/adv/hero_magic.h, the valuations in h3/adv/ai_value.h).
// HD Mod and SoD_SP hook some of these (hd_sodsp_patches.csv: obscureCell/restoreCell HiHooks of HD.SoD,
// testPossibleDirections 0x4b25b2/0x4b2855/0x4b2991/0x4b2a5c and enterLith 0x56a6d0.. of SoD_SP and wzx_HW); the hooks
// are not ported. Spec — re/notes/pathfinder.md.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/adv/ai_value.h"
#include "h3/adv/visit_state.h"
#include "h3/game/adventure_data.h"
#include "h3/game/game_ids.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_data.h"
#include "h3/game/town_state.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_objects.h"
#include "h3/map/h3m_quests.h"
#include "h3/map/player_record.h"
#include "h3/map/newmap_gates_grail.h"

namespace h3::adv {

// type_point: a packed position, x in bits 0..9 and y in bits 16..25 (signed 10-bit fields), z in bits 26..29 (a signed
// 4-bit field). The original builds most of them in stack slots, so bits 10..15 and 30..31 are often stack garbage;
// every comparison masks them (kPointMask).
constexpr uint32_t kPointMask = 0x3fff03ffu;
constexpr uint32_t kPointXMask = 0x3ffu;        // bits 0..9: x
constexpr uint32_t kPointYMask = 0x3ff0000u;    // bits 16..25: y
constexpr uint32_t kPointZMask = 0x3c000000u;   // bits 26..29: z
constexpr int kPointYShift = 16, kPointZShift = 26;
constexpr int32_t kPointCoordBits = 0x3ff;      // a coordinate's 10-bit field
constexpr int32_t kPointLevelBits = 0xf;        // the level's 4-bit field
constexpr uint32_t kPointLevelOfHigh = kPointZMask >> kPointYShift;  // 0x3c00: z in the upper half-word
// The "no point" the searches start from (x 0xff, y 0xff, z 0xf): no monster / no exit found.
constexpr uint32_t kSearchNoPoint = 0x3cff00ffu;
constexpr int32_t kSearchNoPointX = 0xff;
inline int32_t PointX(uint32_t p) { return int32_t(int16_t(uint16_t(p << 6))) >> 6; }
inline int32_t PointY(uint32_t p) { return int32_t(int16_t(uint16_t((p >> 16) << 6))) >> 6; }
inline int32_t PointZ(uint32_t p) { return int32_t(int16_t(uint16_t((p >> 16) << 2))) >> 12; }
inline bool SamePoint(uint32_t a, uint32_t b) { return ((a ^ b) & kPointMask) == 0; }
inline uint32_t MakePoint(int32_t x, int32_t y, int32_t z) {
    return uint32_t(x & kPointCoordBits) | uint32_t(y & kPointCoordBits) << kPointYShift |
           uint32_t(z & kPointLevelBits) << kPointZShift;
}
// advManager::getCell(type_point) GOG 0x412bd0: the cell index of a packed point - cell 0 when type_point::isValid
// GOG 0x4b1330 refuses it (x or y outside 0..width-1 / 0..height-1; z is not tested), else (z·size + y)·size + x of
// its sign-extended fields (a negative z gives a negative index: memory before the cells).
inline int64_t AdvCellIndex(uint32_t p, int32_t mapWidth, int32_t mapHeight, int32_t size) {
    const int32_t x = PointX(p), y = PointY(p);
    if (x < 0 || x >= mapWidth || y < 0 || y >= mapHeight) return 0;
    return (int64_t(PointZ(p)) * size + y) * size + x;
}
// advManager::get_mouse_map_point GOG 0x407b10: the hovered cell's point - the radar origin plus the view's last hovered
// cell (m_lastHoverX +0xec, m_lastHoverY +0xf0), on the origin's level.
inline uint32_t MouseMapPoint(uint32_t radarOrigin, int32_t hoverX, int32_t hoverY) {
    return MakePoint(PointX(radarOrigin) + hoverX, PointY(radarOrigin) + hoverY, PointZ(radarOrigin));
}

// type_search_type: the search types described at the top of this file.
constexpr int32_t kSearchNormal = 0, kSearchAiTreasure = 1, kSearchAiAllied = 2, kSearchAiEnemy = 3, kSearchAi = 4,
                  kSearchAiAlternate = 5;

// The eight directions (0x678150 (0x677170): {dx, dy, 16, 0} each): 0 up, then clockwise. Directions 0, 1, 7 lead
// up, 3, 4, 5 down.
struct Direction {
    int8_t dx, dy;
};
constexpr int kDirectionCount = 8;
constexpr uint32_t kUpDirections = 0x83;    // directions 0, 1, 7 (as bits 1 << direction)
constexpr uint32_t kDownDirections = 0x38;  // directions 3, 4, 5
extern const std::array<Direction, kDirectionCount> kDirections;
// The native terrain of each town type, index town + 1 (0x6436a4 (0x64267c)): -1 for neutral creatures (town -1).
extern const std::array<int32_t, 10> kTownNativeTerrain;

// town::getNativeTerrain GOG 0x5c1440: townManager::getNativeTerrain(type) = kTownNativeTerrain[type + 1] (the type a
// signed char). A type outside -1..8 reads the exe's constant data around the table (ADV-F33, game::NativeTerrainAt);
// nullopt: outside it, or no exe registered.
std::optional<int32_t> TownNativeTerrain(const game::TownState& t);
// pathCell (0x1E bytes): one record of the search.
struct PathCell {
    uint32_t pos = 0;      // +0x00: type_point
    uint32_t flags = 0;    // +0x04: see below
    uint32_t parent = 0;   // +0x08: type_point of the cell it was reached from (a Dimension Door's origin with 0x800)
    uint32_t guard = 0;    // +0x0C: type_point of the monster whose zone was entered (passed along unchanged)
    int32_t value = 0;     // +0x10: the AI's value of the way (0 for the ported types)
    int32_t danger = 0;    // +0x14: the danger map's value (only with a danger map)
    uint16_t cost = 0;     // +0x18: movement points spent from the start (over days)
    uint16_t order = 0;    // +0x1A: cost plus penalties (rock, boats, spells, gates): the second sort key
    uint16_t left = 0;     // +0x1C: movement points left today
};
// pathCell flags.
enum : uint32_t {
    kCellReached = 0x1,      // the record holds a reached cell
    kCellEntrance = 0x2,     // the move enters an object (the cell's entrance flag): enter_trigger decides
    kCellBoat = 0x4,         // in a boat
    kCellNoMagic = 0x8,      // cursed ground or an anti-magic garrison under the way (only with spells)
    kCellFly = 0x10,         // flying
    kCellWaterWalk = 0x20,   // water walking
    kCellTownPortal = 0x40,  // reached by Town Portal (checkTownPortal)
    kCellDoor = 0x80,        // reached by Dimension Door
    kCellTownGate = 0x100,   // reached through a castle gate (enterTown)
    kCellSeedTrigger = 0x200,  // the start's own entrance (seedPosition, type 3)
    kCellGoesOn = 0x400,     // the way can go on from here; cleared where the move must stop (the second layer)
    kCellParentStops = 0x800,  // the parent's record is in the second layer
    kCellDirection = 0xF000, // bits 12..15: the direction it was reached in
    kCellDoorOffset = 0x3FF0000,  // bits 16..25: the Dimension Door offset (dx 5 bits, dy 5 bits)
};
constexpr int kCellGoesOnShift = 10, kCellParentStopsShift = 11, kCellDirectionShift = 12, kCellDoorOffsetShift = 16;

// searchArray. The cell arrays hold two layers per level: layer 0 for records with kCellGoesOn, layer 1 for the rest;
// index ((layer + 2·z)·height + y)·width + x with the search's global map size.
// searchArray::searchArray GOG 0x4b1370: these defaults (the water walk and flight levels -1); searchArray::~searchArray
// GOG 0x4b13e0 (close): the vectors free themselves.
struct SearchArray {
    uint32_t unk00 = 0;            // +0x00
    uint8_t aiSearch = 0;          // +0x04: type ≥ 4
    int32_t movement = 0;          // +0x08: the hero's movement points (the danger map counts beyond them)
    int32_t maxLand = 0;           // +0x0C: hero::getMobility(false), the left points of a new day on land
    int32_t maxWater = 0;          // +0x10: hero::getMobility(true)
    uint8_t summonBoat = 0;        // +0x14: type 4 only
    uint8_t dimensionDoor = 0;     // +0x15: type 4 only
    uint8_t canFly = 0;            // +0x16: type 4 only
    uint8_t canWaterWalk = 0;      // +0x17: type 4 only
    int32_t waterWalkLevel = -1;   // +0x18
    int32_t flyLevel = -1;         // +0x1C
    uint8_t limitReached = 0;      // +0x20: a cell was dropped for costing more than the limit
    bool allocated = false;        // +0x24 is not NULL
    std::vector<PathCell> cells;   // +0x24: (underground + 1)·2·width·height records
    int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // +0x28..+0x34: the searched rectangle
    std::vector<PathCell> open;    // +0x38: sorted by value, then by order descending; the next cell is the last
    std::vector<uint32_t> path;    // +0x48: buildPath's cells (indices into cells; the original keeps pointers)
    std::vector<uint32_t> fresh;   // +0x58: the cells first reached with kCellGoesOn (indices into cells)
    const std::vector<int32_t>* dangerMap = nullptr;  // +0x6C: the AI's danger per cell (set around AI moves)
    // Not the original's: the last call refused at the original's NULL dereference (an inlined getHero / getTown of
    // -1, the first undefined step of the call), where the original faults. The diff tests run the image then.
    bool refusedOnNull = false;
};

// What the AI's own searches (types 4 and above) read beyond the map.
struct SearchAi {
    // aiValueOfEvent 0x52c1f0 (0x52c040)(hero, pos) — the inner function with 0 movement points: the AI's value of the
    // object at pos for the searching hero (the search only asks for monsters, heroes and garrisons). nullopt: not
    // reproduced (the search then reports kNotReproduced).
    std::function<std::optional<int32_t>(const game::HeroState& hero, uint32_t pos)> valueOfEvent;
    // aiGetValueOfArtifact 0x433aa0 (0x433970)({artifact, -1}, player): artifact quests of quest guards
    // (AiValueOfArtifactForPlayer, h3/adv/ai_artifact.h).
    ArtifactValue valueOfArtifact;
    std::array<AiPlayer, game::kPlayerCount> players{};  // resources, the AI's resource values, shipyards
    int32_t playerId = 0;                   // [0x69ccf4] (0x69bd18): the current player's number (summonable boats)
    GameDate date;                          // quest deadlines
    const std::vector<map::QuestGuard>* questGuards = nullptr;  // NewfullMap+0x70
    const std::vector<map::Quest>* quests = nullptr;            // the guards' quests (QuestGuard::quest indexes them)
    const std::vector<QuestState>* questStates = nullptr;       // their run-time fields (parallel to quests)
    const game::BuildingCosts* costs = nullptr;                 // the castle gate and the shipyard (enterTown, aiGetShipCost)
    const game::TownConstants* townConstants = nullptr;         // town::canBuild's requirements
    uint8_t inTutorial = 0;                                     // game+0x1f69d
};

// The game state the search reads (and the cell and fields of the searching hero, which it takes off the map and puts
// back).
// The advManager's fields seedPosition writes (g_advManager +0x50 m_seedingValid, +0x54 m_fullySeeded).
struct SearchFlags {
    int32_t calculated = 0;  // +0x50: set to 1 by every search
    int32_t complete = 0;    // +0x54: 0 at a new search, 1 when the search ran out of cells
};

struct SearchWorld {
    map::MapBody* body = nullptr;                   // NewfullMap +0xD0..+0xD8 (cells by its size) and pH3TileVision
    map::MapObjects* objects = nullptr;             // boats (+0x06 visible, +0x0C type, +0x10 flag; type 4 may add one:
                                                    // canSummonBoat), garrisons (owner)
    std::vector<game::HeroState>* heroes = nullptr;  // pH3Main->heroes (156)
    std::vector<game::TownState>* towns = nullptr;  // pH3Main->towns (only read where a town is involved)
    const std::vector<game::ObjectTypeTraits>* types = nullptr;  // GlobalObjectSettings: cannotEnter, exitTop
    const game::HeroTables* tables = nullptr;       // getMobility, isWieldingArtifact, the creatures' towns
    const game::HeroWorld* heroWorld = nullptr;     // getMobility; mapKind (getNativeTerrain)
    int32_t mapWidth = 0, mapHeight = 0;            // globals 0x6783c8, 0x6783cc (0x6773e8, 0x6773ec)
    std::array<int8_t, game::kPlayerCount> teams{};  // game+0x1f879: the team of each player
    std::array<int8_t, game::kHeroCount> heroOwner{};  // game+0x4df18
    std::array<uint8_t, game::kPlayerCount> keymasters{};  // game+0x4e364: per keymaster colour, the players who visited
    const VisitState* visits = nullptr;             // what a keymaster colour past 7 reads (KeymasterByte); null: refused
    // Hacked maps/saves (DI-Q8-3): an owner byte of 8..127 reads mapInfo past the 8 teams (header +0x0d + owner); a
    // negative keymaster colour reads the game's bytes before the keymaster flags (map::GameTailByte: the info flags,
    // m_artifactDisabled, m_artifactUsed, ...). Read only. Null: refused.
    const map::MapHeader* header = nullptr;
    map::ScenarioState* scenario = nullptr;
    std::array<uint8_t, game::kArtifactCount>* randomArtifacts = nullptr;  // game+0x4e224 (GameTailByte's tail)
    SearchFlags* advFlags = nullptr;                // the advManager's search flags; null: the caller's
    uint8_t playerBit = 0;                          // u8 0x69cd10 (0x69bd34): the bit of the current player
    struct Player {                                 // playerData (game+0x20ad0 + i·0x168)
        int8_t townCount = 0;                       // +0x3e
        std::array<int8_t, map::kTownListSize> towns{};  // +0x40
        uint8_t isHuman = 0;                        // +0xe2
    };
    std::array<Player, game::kPlayerCount> players{};
    int32_t currentPlayer = 0;                      // [0x69ccfc] (0x69bd20) points at players[currentPlayer]
    // [[0x69ccfc]+4]: the current player's current hero, live (SoD_SP's HeroFusion test in testPossibleDirections
    // reads it, not the searching hero). Null: no hero.
    const int32_t* currentHero = nullptr;
    // Type 3: the exits of the monoliths and whirlpools (randomizeEvents), the subterranean gates.
    std::array<std::vector<uint32_t>, 8> oneWayExits;  // game+0x4e6fc + 16·subtype: type 44 entrances
    std::array<std::vector<uint32_t>, 8> twoWay;       // game+0x4e67c + 16·subtype: type 45 entrances
    std::vector<uint32_t> whirlpools;                  // game+0x4e77c: type 111 entrances
    const map::UndergroundGates* gates = nullptr;      // game+0x4e78c, +0x4e79c
    const SearchAi* ai = nullptr;                      // types 4 and above
};

// What the adventure manager gets from the search ([0x6992b8] (0x6982e0) +0x50 and +0x54).

// searchArray::init GOG 0x4b1460: frees and allocates the cell arrays for the global map size and the map's levels
// (zeroed here; the original's are uninitialized, and only the layers clear() zeroes are ever read), the rectangle 0,
// 0, width, height.
void InitSearch(SearchArray& s, const SearchWorld& w);
// searchArray::close GOG 0x4b1500: frees the cell arrays.
void CloseSearch(SearchArray& s);

// searchArray::seedPosition(hero, start, dest, limit, inBoat, type, movement, resume). Without resume: a new search
// from start (the open list, path and fresh lists emptied, layer 0 — and layer 1 when the hero can fly or walk on
// water — of every level cleared) with the hero's movement points; with resume it goes on with the open list of the
// previous search. It pops the open list (the last record: highest value, then lowest order; a record whose cell
// follows again is skipped), lets enter_trigger decide entrance records, skips boat records on land, applies the zone
// of control of an adjacent monster (types 0..3: only the monster's cell may follow) and expands the eight neighbours
// (testPossibleDirections); it stops when the destination's layer-0 record is reached (dest inside the map) or the
// open list is empty (flags.complete = 1). Records costing more than limit (> 0) are dropped (limitReached). The hero
// (its index into heroes) is taken off its cell for the search (restoreCell) and put back (obscureCell) when it was
// visible. Types above 3 (w.ai required) value the hostile objects on the way and the monsters next to it, board boats
// and price bought ones (cell flag 0x800); type 4 adds the spells (Dimension Door, Fly, Water Walk, Summon Boat — which
// may add a boat to the list — and Town Portal) and the castle gate budget. 0, or kNotReproduced: what the original
// does with undefined behaviour (indices past the arrays, a NULL hero or town, a cell array not matching the map size,
// getMobility's cases), a type above 3 without w.ai, or a valuation not reproduced.
int SeedPosition(SearchArray& s, SearchWorld& w, int hero, uint32_t start, uint32_t dest, int32_t limit, uint8_t inBoat,
                 int32_t type, int32_t movement, uint8_t resume, SearchFlags& flags);

// aiGetShipCost GOG 0x431160 (hero, pos): the price of a boat at pos for the hero's player (0..7): a town of the player
// whose boat cell is pos (its shipyard's cost unless built, plus 10 wood and 1000 gold), else a shipyard in the AI's
// list (AiPlayer::shipyards) on the same level whose cell data (bytes 1, 2) names pos (10 wood, 1000 gold), each as
// −aiResourceCost; else −200000. nullopt: an owner outside 0..7, a town −1 or past the towns, a shipyard cell past the
// map, or no w.ai.
std::optional<int32_t> AiShipCost(const SearchWorld& w, const game::HeroState& h, uint32_t pos);

// searchArray::buildPath(hero, maxCost): the path from the hero's destination (+0x35, +0x39, +0x3d) back to its
// position (not included), following the parents (layer from kCellParentStops); a cell enters `path` when its cost is
// at most maxCost. An unreached cell, an invalid position, a record of another cell, a parent equal to the cell or an
// order above the previous one (3200000 at first) empties the path. Returns the path's length, or kNotReproduced (no
// cell arrays, a cell past them).
int BuildPath(SearchArray& s, const SearchWorld& w, const game::HeroState& h, int32_t maxCost);

// advManager::findAdjacentMonster(pos, &out, exclude): the first cell (columns from x-1, rows from y-1 — from y when
// the cell at pos is a trigger without exitTop — within the map) of the 3x3 square around pos on its level that holds a
// monster entrance (type 54, flag 0x1000) on the same kind of terrain (water or not) and is not exclude. 1 (out gets
// its x, y and pos's z bits), 0, or kNotReproduced (cells past the arrays, a hero or boat past the lists).
int FindAdjacentMonster(const SearchWorld& w, uint32_t pos, uint32_t& out, uint32_t exclude);

// type_obscuring_object::obscureCell(HERO, id) for a hero not on the map (isVisible 0): it covers its cell (x, y, z):
// mixedPosition, the cell's type, entrance bit and data saved in the hero, the cell becomes a hero entrance with the
// hero's id; a town under it gets the hero as its visitor. 0, or kNotReproduced (a cell or town past the arrays, town
// data −1).
int ObscureCell(game::HeroState& h, SearchWorld& w);
// type_obscuring_object::restoreCell for a visible hero: its cell (by mixedPosition) gets back what the hero saved, the
// town under it loses its visitor, isVisible 0. 0 or kNotReproduced (as above).
int RestoreCell(game::HeroState& h, SearchWorld& w);

// armyGroup::getNativeTerrain GOG 0x44c590: the native terrain of the creatures' towns (elementals 112..115 count as
// town -1 on RoE maps), -1 if they differ (a later creature against the first non-empty one), or kNotReproduced (a
// creature or town past the tables). Returned through out.
int NativeTerrain(const game::HeroState& h, const SearchWorld& w, int32_t& out);

}  // namespace h3::adv
