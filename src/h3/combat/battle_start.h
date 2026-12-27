#pragma once
// The start of a battle up to the first stack's turn, without the screen: the combat manager set up from the
// adventure-map inputs (heroes, army groups, the defending town, the map cell), the battlefield (its terrain,
// background, grid, walls, moat mines and random obstacles), the armies deployed, the tactics phase decided and the
// first stack chosen. Reference is the original English GOG exe (ENG HD and RUS addresses in parentheses); ported from
// homm3-decomp's source, confirmed by the asm and Diff_CombatStart:
//  - combatManager::setupCombat GOG 0x4639f0 (ENG 0x4635d0, RUS 0x463b80), determineCombatTerrain 0x4643b0 (0x463f90,
//    0x464540), getBackgroundName 0x4646d0 (0x4642b0, 0x464860), advManager::moreTreesNear 0x41adb0 (0x41ad10,
//    0x41ae40);
//  - combatManager::initializeArchers 0x466c50 (0x466830, 0x466de0), initNonVisualVars 0x463c60 (0x463840, 0x463df0)
//    with generateMap 0x4642d0 (0x463eb0, 0x464460), loadArmies 0x463600 (0x4631e0, 0x463790) and the inlined
//    checkNativeTerrain;
//  - combatManager::setupAndLoadObstacles 0x466290 (0x465e70, 0x466420), placeObstacle(id) 0x466010 (0x465bf0,
//    0x4661a0), placeLargeObstacle 0x4668a0 (0x466480, 0x466a30);
//  - combatManager::open 0x462a20 (0x462600, 0x462bb0): its battle part (the tactics decision, the round's state, the
//    luck and morale, the fidget timers and nextArmy(false)).
// UI-only parts not ported: the bitmaps, the combat window, sounds, music, the sprites of the walls, heroes and flags
// (their handles are loaded even in a quick combat; the archers' and obstacles' are kept as "loaded" flags), the
// mouse, the network pause object and the placement help dialog.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "h3/combat/battle.h"
#include "h3/combat/battle_loop.h"
#include "h3/core/random.h"
#include "h3/game/combat_data.h"
#include "h3/game/hero_state.h"
#include "h3/game/heroes.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_objects.h"
#include "h3/res/exe_image.h"

namespace h3::combat {

// The exe tables of the battle's start (ENG addresses; the same in GOG; Rus() for RUS).
struct StartExeData {
    uint32_t deployHexes = 0x63d0a8;       // int32[2][7]: the deployment hexes by side and ordinal
    uint32_t deploySurrounded = 0x63d0e0;  // int32[2][7]: the hexes of a surrounded side
    uint32_t deploySpread = 0x63d118;      // int32[7][7]: the ordinals by army size and stack (loose formation)
    uint32_t deployGrouped = 0x63d1dc;     // int32[7][7]: the same for the tight formation
    uint32_t obstacles = 0x63c7c8;         // combatManager::s_obstacleInfo[91] (0x14 each)
    uint32_t overlays = 0x63bec0;          // s_elevationOverlay[34] (0x44 each)
    uint32_t landMine = 0x63cf00;          // s_landMineInfo[0] (0x14)
    uint32_t boatHexes = 0x63d368;         // int32[32]: the hulls of two boats
    uint32_t archers = 0x63cf88;           // s_archerTraits[9] (0x20 each)
    uint32_t moatDamage = 0x63bd18;        // g_moatDamage int32[9]
    static StartExeData Rus();
};

// An obstacle shape (TObstacleInfo, 0x14): the terrain masks it may appear on, the first row it may be anchored in,
// its width, and the cells it covers relative to the anchor.
struct ObstacleShape {
    uint16_t terrainMask = 0, specialMask = 0;  // +0x00, +0x02
    uint8_t minRow = 0, width = 0;              // +0x04, +0x05
    std::vector<int8_t> cells;                  // +0x06 count, +0x08 offsets
};
// A large obstacle (the elevation overlay, 0x44): its terrain masks and up to 25 blocked hexes (-1 ends the list).
struct ElevationOverlay {
    uint16_t terrainMask = 0, specialMask = 0;  // +0x00, +0x02
    std::array<int16_t, 25> blocked{};          // +0x0c
};
// A siege of a town whose type byte (town::m_type, a signed char a hacked map or save sets to anything) is outside
// 0..8 (oor-close-siege): combatManager::open runs loadIcons even in a quick combat, and loadIcons passes every
// non-null file name pointer of s_wallTraits[type] (18 sections x 5) to GetBitmap816; with a citadel
// initializeArchers reads s_archerTraits[type], akCreatureTypeTraits[its creature].m_sprite_name and the row's missile
// name, both given to GetSprite; setupAndLoadObstacles copies the 18 sections' m_hitpoints into m_wallLevel. Past the
// 9 rows those reads land in other data of the exe. What a read finds is known when the bytes are static: a section
// the exe never writes (.text, .rdata) or a .data range proven never written at run time (LoadOorSiegeRows). A name
// pointer below 0x10000 or from 0x80000000 faults (the null page, the kernel's half; the exe is not large address
// aware); one inside the exe's image is a readable string (a name no archive holds: the "could not find" message box,
// then GetBitmap816's default.pcx or GetSprite's 0 - the screen's business, the battle does not read them); any other
// address depends on the process's layout.
enum class OorRead : uint8_t {
    Unknown,  // a read of run-time memory (data the game writes, an address outside the image): not reproduced
    Faults,   // the original faults (ours refuses there)
    Runs,     // the original goes on with the static bytes below
};
struct OorSiegeRow {
    OorRead icons = OorRead::Unknown;    // loadIcons' 90 name pointers
    OorRead archers = OorRead::Unknown;  // initializeArchers (a citadel or castle)
    bool hitPointsKnown = false;         // the 18 m_hitpoints words are static
    std::array<int16_t, 18> hitPoints{};
    int32_t archer[8] = {};              // s_archerTraits[type] (always .rdata): creature, x / y pairs, missile name
};
struct StartConstants {
    int32_t deployHexes[kSides][kHeroArmySlots] = {}, deploySurrounded[kSides][kHeroArmySlots] = {};
    int32_t deploySpread[kHeroArmySlots][kHeroArmySlots] = {}, deployGrouped[kHeroArmySlots][kHeroArmySlots] = {};
    std::vector<ObstacleShape> obstacles;     // 91
    std::vector<ElevationOverlay> overlays;   // 34
    ObstacleShape landMine;
    int32_t boatHexes[32] = {};
    int32_t archers[9][8] = {};               // per town: kind, then x, y of the keep, lower and upper tower, unused
    int32_t moatDamage[9] = {};
    // The rows of the town types outside 0..8, [type + 128] (the entries 128..136 unused). All Unknown unless
    // LoadOorSiegeRows ran (the GOG exe only: the static .data ranges are known for it alone).
    std::array<OorSiegeRow, 256> oorSiege{};
    // The GOG exe LoadOorSiegeRows read (HeroSpriteRead looks a hero class's rows up in it); null: no model.
    const res::ExeImage* oorExe = nullptr;
};
// false: an address outside the exe's data.
bool LoadStartConstants(const res::ExeImage& exe, const StartExeData& data, StartConstants& out);
// The out-of-range siege rows of the GOG exe (the reference; its addresses, homm3-decomp's DATA). false: the image
// does not hold the tables there.
bool LoadOorSiegeRows(const res::ExeImage& gogExe, StartConstants& out);

// The combat hero picture loadIcons gives GetSprite (in a quick combat too): g_combatHeroSprites[town][sex].m_defName
// (GOG 0x63bd40, 9 x 2 records of 0x10) with town = akHeroClassTraits[class].m_townType (GOG 0x67d868, 18 rows of 0x40)
// and sex = akHeroTraits[id].m_sex. A hero class is an int32 of the hero record (a hacked save sets anything): a class
// outside 0..17 reads the town from the bytes past the class rows, and a town outside 0..8 the name pointer past the
// picture rows (oor-close-siege). The same OorRead model as the siege rows: read Runs with the town and the name
// pointer (an address inside the exe's image), Faults, or Unknown (run-time memory; no model: every class outside
// 0..17). sex -1: not known (both are tried; Unknown when they differ).
struct HeroSpriteName {
    OorRead read = OorRead::Unknown;
    int32_t town = -1;
    uint32_t name = 0;  // the m_defName pointer (Runs)
};
HeroSpriteName HeroSpriteRead(const StartConstants& k, int32_t heroClass, int32_t sex);
// The record a Runs read lands on (QR1-T11a): its m_defName string and the cast point / frame after it (+4, +8, +0xc),
// where the running image holds them as the file has them. known: the name's bytes are fixed (a string of the exe's
// read-only or static data); castKnown: the three words are too.
struct HeroSpriteRecord {
    bool known = false;
    std::string name;
    bool castKnown = false;
    int32_t castX = 0, castY = 0, castFrame = 0;
};
HeroSpriteRecord HeroSpriteRecordRead(const StartConstants& k, int32_t heroClass, int32_t sex);

// What the battle's start reads of the adventure map at the combat point.
struct MineInfo {
    uint8_t type = 0;       // mine +0x01
    uint8_t abandoned = 0;  // mine +0x02
};
struct BattleSite {
    int16_t x = 0, y = 0, z = 0;  // the map point (type_point; 10-bit x and y, 4-bit z)
    int32_t objectType = 0;       // NewmapCell::getMapObject
    uint32_t extraInfo = 0;       // NewmapCell::getMapExtraInfo (a mine's index into the game's mines)
    uint16_t flags = 0;           // the cell's +0x0c: 0x1000 the entrance (isTrigger), 0x200 a beach
    uint8_t terrain = 0;          // the cell's +0x04 (groundSet)
    int16_t objectIndex = 0;      // the cell's +0x22 (an anti-magic garrison: 1)
    int32_t specialTerrain = 0;   // NewmapCell::getSpecialTerrain
    int32_t trees = 2;            // advManager::moreTreesNear: 0 dead vegetation, 1 mountains, 2 trees
    const std::vector<MineInfo>* mines = nullptr;  // game +0x4e388
};

// advManager::moreTreesNear(point): over the cells within 3 of the point (clamped to the map) the decorations counted
// by the cell's raw object type: 0 when dead vegetation (0x77) outnumbers both trees (0x72, 0x73, 0x87, 0x89, 0x9b,
// 0x9f, 0xa0) and mountains (0x7b, 0x85, 0x86, 0x88, 0x9d, 0x9e), 1 when mountains outnumber both, else 2. nullopt:
// a z outside the map's levels (type_point::isValid checks x and y only: the original reads past the cells).
std::optional<int32_t> MoreTreesNear(const map::MapBody& m, int32_t width, int32_t height, int32_t x, int32_t y,
                                     int32_t z);
// The site of a battle at a map point: getMapObject / getMapExtraInfo of its cell (a boat's or hero's cell reads what
// is under it), its terrain, flags, object index and special terrain, and moreTreesNear. nullopt: what those
// functions do not reproduce, or a cell outside the map's cells (a point outside x/y reads cell 0, as getCell does).
std::optional<BattleSite> SiteAt(const map::MapBody& m, const map::MapObjects& s,
                                 const std::vector<game::HeroState>& heroes, const std::vector<MineInfo>* mines,
                                 int32_t width, int32_t height, int32_t x, int32_t y, int32_t z);

// The players' state setupCombat reads (game::isHuman, isLocalHuman, player::hasGivenArtifact(Angelic Alliance)).
struct StartPlayer {
    uint8_t human = 0, localHuman = 0, angelicAlliance = 0;
};
// The defending town (town +0x04 type, +0x150 built, +0x158 built2, +0x160 legal).
struct StartTown {
    int8_t type = 0;
    uint64_t built = 0, built2 = 0, legal = 0;
};

// setupCombat's arguments and what the start reads besides the battle.
struct StartInputs {
    // The left (attacker) and right (defender) hero, mutable: a town's bonuses go to the defender.
    std::array<game::HeroState*, kSides> heroes{};
    // The two army groups (+0x54c4).
    std::array<std::array<int32_t, kHeroArmySlots>, kSides> groupTypes{}, groupCounts{};
    int32_t rightPlayer = -1;
    const StartTown* town = nullptr;           // the right side's town (null: none)
    BattleSite site;
    std::array<StartPlayer, 8> players{};
    int32_t x = 0, y = 0, seed = 0;            // sRand(x * 0x1aed3 + y * 0x28f79 + 0x13ea1); g_combatSeed = seed
    bool surrounded = false;
    const StartConstants* start = nullptr;
    const std::vector<game::WallSection>* walls = nullptr;  // combatManager::s_wallTraits (walls.txt)
    const std::vector<game::HeroInfo>* heroInfo = nullptr;  // akHeroTraits (m_sex: a class outside 0..17's picture)
};

// The globals the start writes.
struct StartGlobals {
    int32_t combatSeed = 0;    // g_combatSeed GOG 0x66d840
    uint32_t lastSeed = 0;     // sRand's seed GOG 0x67fb94
    uint8_t retreated = 0, surrendered = 0;  // g_combatRetreated, g_combatSurrendered (cleared)
    int32_t combatActive = 0;  // g_combatActive GOG 0x698a18 (combatManager +0x539c)
    // combatManager::open clears g_config.m_showCombatMouseHex (GOG 0x6987c0) at its start and puts it back only on its
    // visible path: a quick combat that opens the combat manager leaves the option off (set here: the caller clears
    // its option). The mouse manager's m_noChangePointer (+0x38) likewise stays 1 after a quick combat (the host's).
    uint8_t mouseHexCleared = 0;
    // SetupCombat / OpenBattle refused where the original faults (an out-of-range town type or hero class whose row
    // gives GetBitmap816 / GetSprite an unmapped name, a background entry in the null page); a refusal with it clear
    // is a read ours does not reproduce.
    uint8_t originalFaults = 0;
};

// The background picture getBackgroundName chose (combatManager +0x13464 holds the name): a siege town's
// (kSiegeBackground + town), a magic terrain's (kMagicBackground + terrain), the boat, deck or beach picture, or the
// terrain's by moreTreesNear (terrain * 3 + trees).
constexpr int32_t kSiegeBackground = 100, kMagicBackground = 200, kBoatBackground = 300, kDeckBackground = 301,
                  kBeachBackground = 302;

// combatManager::determineCombatTerrain: the battlefield's terrain (+0x5394: the town's native terrain; water on a
// boat — either hero in a boat, a shipwreck or derelict ship's entrance —; subterranean underground or at the entrance
// of a mine of type 4 or 6 or an abandoned one; sand on a beach, which also makes +0x53c0 0; else the cell's), the
// magic terrain (+0x53c0) from the cell's special terrain, the anti-magic garrison (+0x53c4), on boats (+0x53c6).
// nullopt: a mine index past the mines.
std::optional<bool> DetermineCombatTerrain(Battle& b, const BattleSite& site, const CombatContext& c);
// combatManager::getBackgroundName: the background code (+0x13464); +0x539c = 1, +0x5398 = -1.
int32_t BackgroundCode(Battle& b, const BattleSite& site);
// combatManager::setupCombat: g_combatSeed, sRand from the battle's map position, the map point, auto-retreat on, the
// sides' players, heroes and army groups, the players' flags (human, local human, Angelic Alliance), the side flags
// (artifact casts on, no spells cast, the enchanters' rounds 30000), the fortification and moat by the town's fort,
// citadel or castle (Tower and RoE/AB Stronghold have no moat, the Fortress a wide one), the drawbridge up,
// determineCombatTerrain, surrounded, the background. nullopt: a player past the eight, DetermineCombatTerrain's, or
// a town's native terrain outside 0..9 for the background picture (a town type outside 0..8 without a fort).
std::optional<bool> SetupCombat(Battle& b, const StartInputs& in, const CombatContext& c, Random& rng,
                                StartGlobals& g);
// combatManager::initializeArchers: the archer records cleared; with a citadel the keep's archer, with a castle the
// two towers' too (the town's archer traits, their DEFs loaded, group 2).
void InitializeArchers(Battle& b, const StartConstants& k);
// combatManager::generateMap: every cell's screen coordinates and rectangle, attributes 0, no obstacle, no stack, no
// corpses, the mouse shade off and background offset -1.
void GenerateMap(Battle& b);
// combatManager::loadArmies(surrounded): slots 0..19 of both sides emptied (initClean); each army group's stacks
// deployed (the surrounded hexes, else the loose or — a computer-played hero with the tight formation flag — tight
// layout by the group's size), then with a hero (not surrounded) the catapult (attacker in a siege), ballista (not the
// defender of a fortified town), first aid tent and ammo cart it wears; the defender's arrow towers (keep with a
// citadel: calcNumLevelArchers; two half towers with a castle). nullopt: a creature type outside the table or what
// army::init refuses.
std::optional<bool> LoadArmies(Battle& b, bool surrounded, const StartInputs& in, const CombatContext& c);
// combatManager::initNonVisualVars: the battle's flags cleared, the defender's original attack, defense, power and
// mana kept and the town's bonuses given (Tower's Grail +150 mana; Inferno's building 21 +2 power; Dungeon's Grail +12
// power; Stronghold's Grail +20 attack; Fortress' buildings 21 / 22 +2 attack / defense and Grail +10 both), the
// heroes' spell power, the hero animation and reaction flags, Eagle Eye's spells, the turn state (the current stack
// (1, 0), side 1), the retreat and surrender flags, the winner 3, the selector and highlighter off; the adjacency, the
// map, the armies and the native terrain flags. nullopt: LoadArmies'.
std::optional<bool> InitNonVisualVars(Battle& b, const StartInputs& in, const CombatContext& c, StartGlobals& g);
// combatManager::setupAndLoadObstacles: nothing when surrounded; in a siege the walls' strength (s_wallTraits; the
// three archer sections 1; a castle's walls 6, 8, 10, 12 one more) and frames, the wall column blocked, a Tower's moat
// mines (citadel or castle: one per row but the gate's, the greater of the moat's 150 and the hero's Land Mine on SoD;
// the hero's Land Mine or power 3 before); then (not in a siege but an RoE/AB Stronghold with a citadel) two boats
// block their hulls and nothing else; else Range(5, 12) (a fortified RoE/AB Stronghold: Range(10, 16)) hexes of
// random obstacles of the terrain (or magic terrain), 40% of the time after a large one. nullopt: a cell outside the
// grid.
std::optional<bool> SetupAndLoadObstacles(Battle& b, const StartInputs& in, const CombatContext& c, Random& rng);
// combatManager::placeAllObstacles GOG 0x466a70 (the combat menu's "rebuild obstacles", handleAppSpecificMenuCommands
// GOG 0x4f4350): every obstacle shape of the battle's terrain (or magic terrain), in TPickANumber(0, 90)'s order, is
// placed once more where it fits (placeObstacle GOG 0x466010), over the obstacles already there. nullopt: a cell
// outside the grid.
std::optional<bool> PlaceAllObstacles(Battle& b, const StartConstants& k, const CombatContext& c, Random& rng);

// What the start went through (the tests' coverage counters).
struct StartTrace {
    int largeObstacle = 0, obstacles = 0, mines = 0, deployed = 0;
    bool boats = false, tactics = false;
    int stage = 0;  // how far OpenBattle got: 1 the armies, 2 the obstacles, 3 the luck and morale, 4 nextArmy, 5 done
};
// combatManager::open's battle part after setupCombat: initializeArchers, initNonVisualVars, setupAndLoadObstacles,
// the heroes' animation frames 0 (loadIcons), the tactics phase (the Tactics difference; not when surrounded; a visible
// battle also asks a computer side's formation), the round 0 with side 1's stack (1, 0) current,
// updateArmyLuckAndMorale, the wait phase off, resetCycleTimers and nextArmy(false). nullopt: not reproduced.
std::optional<bool> OpenBattle(Battle& b, const StartInputs& in, LoopInputs& loop, const CombatContext& c, Random& rng,
                               StartGlobals& g, StartTrace* trace = nullptr);

}  // namespace h3::combat
