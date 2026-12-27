#pragma once
// The in-game town (H3API H3Town, 0x168 bytes; the game object keeps them in the vector game+0x21610) and the town
// functions that need no map state. Reference is ENG SoD 3.2 HD (RUS in parentheses); everything is ported from the
// instructions of both builds, which are identical for these functions (original names from homm3-decomp, H3API names
// in brackets):
//  - town::town 0x5be280 (0x5be690), the copy constructor std::_Construct 0x4d3650 (0x4d3360), town::operator=
//    0x4d3e10 (0x4d3b20) and town::~town 0x4acdd0 (0x4acf00) — the field layout;
//  - town::createBuilding 0x5bed30 (0x5bf110), town::initializeSpells 0x5bea00 (0x5bede0; RUS tests an always-true
//    range check with JL instead of JC), town::changeGeneratorBonus 0x5c0250 (0x5c0630), [H3Army::AddStack] 0x44a9b0
//    (0x44b240), [H3Town::IsBuildingBuilt] 0x4305a0 (0x430470);
//  - the static tables: initializeGameData 0x4eb810 (0x4eb4f0) with createRequirementMasks 0x4ebd30 (0x4eba30),
//    addToIncludedMask 0x4ebbf0 (0x4eb8f0), createIncludedMask 0x4ebc50 (0x4eb950), and town::initializeHordes
//    0x5be360 (0x5be770);
//  - the town name pools: [H3IndexVector] 0x50c8d0 (0x50c5a0) and [H3IndexVector::ChooseRandom] 0x50c930 (0x50c600).
// The town functions that read the map (town::initialize, game::claimTown, game::processOnMapTowns) are in
// h3/map/town_setup.h.
#include <array>
#include <bitset>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "h3/core/random.h"
#include "h3/game/creatures.h"
#include "h3/game/game_ids.h"
#include "h3/game/spells.h"
#include "h3/game/town_data.h"
#include "h3/res/exe_image.h"

namespace h3::game {

constexpr uint32_t kGameTowns = 0x21610;  // game -> vector<town> (VC6: allocator, begin, end, capacity)
constexpr size_t kTownStateSize = 0x168;
constexpr int kBuildingCount = 44;        // building ids 0..43 (the bit table 0x66cd98 (0x66bdb8) holds 1 << k)
constexpr int kMapBuildingCount = 41;     // .h3m building bits a town setup's masks use (0..40)
constexpr int kGuildLevelCount = 5;
constexpr int kGuildSlotCount = 6;
constexpr int kBuildingBitCount = 64;    // the building masks are bitset<64>
constexpr int kHordesPerTown = 2;        // horde table entries per town type (each with its upgrade)
constexpr int kHordeBuildingCount = 4;   // 18, 19, 24, 25
constexpr uint8_t kNoDock = 0xff;        // TownState::boatX without a shipyard site
constexpr int kVillageHall = content::Raw(content::BuildingId::VillageHall);

inline uint64_t BuildingBit(int k) { return k >= 0 && k < kBuildingBitCount ? uint64_t(1) << k : 0; }

// H3Town. The offsets and sizes are those the copy constructor and operator= copy field by field; the bytes they skip
// are padding (+0x0a, +0x0b, +0x15, +0x35..+0x37, +0x42, +0x43, +0xc1..+0xc3). The defaults are town::town's values;
// the fields marked "not set by town::town" keep what the memory held (the prototype of processOnMapTowns is a stack
// local), here 0.
struct TownState {
    uint8_t number = 0;                  // +0x00: the index in the vector (truncated to a byte)
    int8_t owner = -1;                   // +0x01
    uint8_t builtThisTurn = 0;           // +0x02
    uint8_t unk03 = 0;                   // +0x03: not set by town::town
    uint8_t type = 0;                    // +0x04: faction 0..8
    uint8_t x = 0, y = 0, z = 0;         // +0x05..+0x07: the entrance cell
    uint8_t boatX = 0, boatY = 0;        // +0x08, +0x09: where the shipyard puts a boat (0xff: none); not set by town::town
    int32_t garrisonHero = -1;           // +0x0c
    int32_t visitingHero = -1;           // +0x10
    int8_t mageLevel = 0;                // +0x14: the highest mage guild level built
    int16_t recruits[kTownCreatureCount] = {};  // +0x16: creatures to recruit by dwelling level, then upgraded; not
                                                // set by town::town
    uint8_t unk32 = 0;                   // +0x32: cleared when the owner changes (claimTown); not set by town::town
    uint8_t manaVortex = 1;              // +0x33
    int8_t mysticPondCount = 0;          // +0x34
    int32_t mysticPondType = -1;         // +0x38
    int32_t portalCreature = -1;         // +0x3c: the summoning portal's creature
    int16_t portalCount = 0;             // +0x40: not set by town::town
    int32_t spells[kGuildLevelCount][kGuildSlotCount] = {};  // +0x44: the mage guild's spells (-1: none); not set by
                                                             // town::town
    uint8_t guildSpells[kGuildLevelCount] = {};  // +0xbc: spells offered on each guild level; not set by town::town
    std::string name;                    // +0xc4: VC6 std::string (16 bytes)
    uint32_t excludedSpells[3] = {};     // +0xd4: bitset<70>, spells the mage guild never offers
    int32_t garrisonTypes[kArmySlotCount] = {-1, -1, -1, -1, -1, -1, -1};  // +0xe0: H3Army
    int32_t garrisonCounts[kArmySlotCount] = {};  // +0xfc
    int32_t dwellingBonus[kTownCreatureCount] = {};  // +0x118: creature dwellings owned outside the town, per town
                                                     // creature (H3API: guards0); not set by town::town
    uint64_t built = BuildingBit(kVillageHall);  // +0x150: built buildings (bitset<64>; town::town: the village hall)
    uint64_t builtIncluded = BuildingBit(kVillageHall);  // +0x158: built plus the buildings they include
    uint64_t buildable = 0;              // +0x160: buildings this town may have; not set by town::town
};

// Field table of the 0x168-byte record (for comparing with and writing into the original's memory). The name (+0xc4,
// 16 bytes) is not in it: it is a VC6 std::string, compared by content.
struct TownField {
    const char* name;
    uint32_t offset, size;
};
const std::vector<TownField>& TownFields();
constexpr uint32_t kTownNameOffset = 0xc4;
// Every field but the name to/from the original's layout (padding and the 16 name bytes are left alone / ignored).
void TownToBytes(const TownState& t, uint8_t* out);
void TownFromBytes(const uint8_t* in, TownState& t);

// town::town on memory holding `memory`: the constructor's values over the fields it sets, the rest kept.
TownState ConstructTown(const TownState& memory = TownState{});

// Static exe data the town functions read (ENG addresses; Rus() for RUS).
struct TownExeData {
    uint32_t requirementLists[kTownTypeCount] = {0x63ec80, 0x63ee24, 0x63efe4, 0x63f1a0, 0x63f364,
                                                 0x63f51c, 0x63f6d0, 0x63f870, 0x63fa14};
    uint32_t includedCommon = 0x63fbc4;
    uint32_t includedLists[kTownTypeCount] = {0x63fca0, 0x63fccc, 0x63fd14, 0x63fd34, 0x63fd70,
                                              0x63fd90, 0x63fdb0, 0x63fdd0, 0x63fdf0};
    uint32_t hordes = 0x6887f0;           // 9 x 2 x 0x10: initial values of the horde table
    uint32_t hordeBuildings = 0x642e30;   // i32[4]: 18, 19, 24, 25, and the word after them
    uint32_t mapBuildings = 0x688910;     // i32[9][41]
    uint32_t neutralChance = 0x688ed4;    // i32[4]; low 0x688ee4, high 0x688ef4 follow
    uint32_t guildSpells = 0x6782a3;      // i8[6]
    uint32_t visionMargin = 0x63ac70;     // double
    uint32_t buildingBits = 0x66cd98;     // u64[64]: 1 << k (checked when loading)
    static TownExeData Rus();
};

// A horde building's creature (town::initializeHordes): entry j of town t at 0x6887f0 (0x687810) + t * 0x20 + j * 0x10.
struct Horde {
    int32_t creature = -1;        // +0x00
    int16_t bonus = 0;            // +0x04
    int16_t level = 0;            // +0x06: the creature's index in the town's 14 creatures (computed)
    int32_t upgraded = -1;        // +0x08 (computed)
    int16_t upgradedBonus = 0;    // +0x0c (computed: = bonus)
    int16_t upgradedLevel = 0;    // +0x0e (computed: level + 7)
};

// The tables the town functions read: static exe data and what initializeGameData and town::initializeHordes compute
// from it at startup.
struct TownConstants {
    uint64_t allowed[kTownTypeCount] = {};                         // 0x697740 (0x696760)
    uint64_t requirements[kTownTypeCount][kBuildingCount] = {};    // 0x6977e8 (0x696808)
    // 0x6a8c20 (0x6a7c60; GOG 0x6a8bb8): the buildings each building includes, [t * 44 + b]. The original indexes it
    // with .h3m building 44 ("none") and with a town type past 8 (TH-Q1) too: the entries after the 396 are the dwelling
    // costs that follow the table in memory (BuildingCosts::dwelling, 126 * 0x1c bytes = 441 qwords, up to GOG
    // 0x6aa0e0), so types 9..18 read them (IncludedAt).
    static constexpr int kIncludedPastCosts = kTownTypeCount * kTownCreatureCount * 0x1c / 8;
    uint64_t included[kTownTypeCount * kBuildingCount + kIncludedPastCosts] = {};
    Horde hordes[kTownTypeCount][kHordesPerTown];                  // 0x6887f0 (0x687810)
    int32_t hordeBuildings[kHordeBuildingCount + 1] = {};          // 0x642e30 (0x641e08)
    int32_t mapBuildings[kTownTypeCount][kMapBuildingCount] = {};  // 0x688910 (0x687930): .h3m bit -> building
    int32_t neutralChance[4] = {}, neutralLow[4] = {}, neutralHigh[4] = {};  // 0x688ed4.. (0x687ef4..)
    int8_t guildSpells[kGuildLevelCount + 1] = {};                 // 0x6782a3 (0x6772c3): [1..5]
    double visionMargin = 0;                                       // 0x63ac70 (0x639c50): 0.5
};
// false: an address is outside the exe's data, a list runs past it, a list names a building outside 0..63, or the
// building bit table is not 1 << k. costs: the building costs (their first dwelling entry follows the included table).
bool LoadTownConstants(const res::ExeImage& exe, const TownExeData& data, const BuildingCosts& costs, TownConstants& out);

// The included table read flat (type * 44 + building) as the original does, the dwelling costs after it included
// (TH-Q1: a town type 9..18). nullopt: before the table, or past the dwelling costs (memory not modelled).
std::optional<uint64_t> IncludedAt(const TownConstants& c, int64_t index);

// town::updateFullBuildingMask (inlined in buildBuilding GOG 0x5bede0 and the ship's update): builtIncluded = built
// plus the included masks of every built building, read flat for the signed type byte (IncludedAt). false: an entry
// not modelled (a negative type, or past type 18); the town is left with builtIncluded = built then.
bool UpdateFullBuildingMask(TownState& t, const TownConstants& c);

// town::hasBuilding GOG 0x4305a0 [H3Town::IsBuildingBuilt](id, withIncluded): the building's bit in built (or
// builtIncluded). id: 0..63.
bool IsBuildingBuilt(const TownState& t, int id, bool withIncluded);

// town::isLegalBuilding GOG 0x5c12a0 (id): the building's bit in the town's legal (buildable) mask. id: 0..63.
bool IsLegalBuilding(const TownState& t, int id);

// The adventure map picture of a town as the town branch of H3Main::RefreshMapItemAppearrance 0x4c9650 (0x4c9750)
// chooses it: 2 with the capitol (13; "AVCcasz0" names, 0x677a54 (0x676a74)), 1 with a fort, citadel or castle (7, 8,
// 9 via IsBuildingBuilt; "AVCcasx0", 0x677a30 (0x676a50)), else 0 ("AVCcast0", 0x677a0c (0x676a2c)); the name is
// taken by the cell's subtype.
int TownMapArt(const TownState& t);

// town::createBuilding(b): the building is added, the buildings it includes are removed; the horde buildings (18, 19,
// 24, 25 with the town's two horde levels) clear the dwelling of their level and become the upgraded horde when the
// upgraded dwelling is there (and the upgraded dwelling turns a horde into the upgraded one); a dwelling 30..36 sets
// the recruits of its level to its creature's growth (low 16 bits), an upgraded dwelling 37..43 moves them to the
// upgraded level; in Rampart, Necropolis and Conflux the halls 10..13 also create 23, 27, 28, 29. false (not
// reproduced): b outside 0..43, a town type outside 0..8, or the horde chain past its fourth building (the original
// reads the word after the table).
bool CreateBuilding(TownState& t, int b, const TownConstants& c, const std::vector<CreatureInfo>& creatures);

// town::createBuilding's result (its return: the building installed - a horde building becomes the upgraded horde when
// the upgraded dwelling is there, an upgraded dwelling turns its horde into the upgraded one), from the town's built
// mask as createBuilding steps it; the town is not changed (townManager::buildObj's newBuilding). The horde slots'
// levels are read only where createBuilding reads them (its g_bitNumber reads), as the original does. nullopt: b
// outside 0..43 or a town type outside 0..8 (not reproduced), or crash set: the horde chain past its fourth building
// (the original reads the word after g_hordeBuildings, a code address, and faults indexing g_bitNumber with it).
std::optional<int> CreatedBuildingId(const TownState& t, int b, const TownConstants& c, bool& crash);

// town::changeGeneratorBonus(creature, delta): the first of the town type's 14 creatures equal to it gets delta in
// dwellingBonus, a base creature also in its upgrade's entry. type: 0..8.
void ChangeGeneratorBonus(TownState& t, int32_t creature, int32_t delta);

// [H3Army::AddStack](type, amount, slot): slot -1 takes the slot of that type, else the first empty one (none: 0
// returned); the type is set, a negative count becomes 0, the amount is added. Returns 1 or 0.
int AddStack(int32_t types[kArmySlotCount], int32_t counts[kArmySlotCount], int32_t type, int32_t amount, int slot);

// town::initializeSpells(setup): spells excluded by the town (excludedSpells) or disabled in the map are never
// offered; for each guild level L, guildSpells[L] + 1 slots (the spare one is for the Tower's library): the first
// forced spell of level L that is still free, else a random free spell of level L weighted by its chance for the town
// type (Range(1, total)), or -1. Then mageLevel and the spells offered per built level (guildSpells[L], +1 for a Tower
// with the library 22, minus trailing -1). forced: the setup's +0x7c. disabled: game+0x4a, 70 bytes. false (not
// reproduced): a town type outside 0..8, fewer than 70 spells, or a weighted choice that runs past spell 69 (negative
// chances; the original throws).
bool InitializeSpells(TownState& t, const std::bitset<kHeroSpellCount>& forced, const std::vector<SpellInfo>& spells,
                      const uint8_t* disabled, const TownConstants& c, Random& rng);

// H3IndexVector (0x18): the town name pools 0x6971f0 (0x696210), one per town type (a C++ initializer makes them with
// (0, 15): 16 names each).
struct NameIndex {
    int32_t minimum = 0;          // +0x00
    int32_t available = 0;        // +0x04
    std::vector<uint8_t> unused;  // +0x0c: 1 while the index has not been chosen
};
// [H3IndexVector::H3IndexVector](min, max).
NameIndex MakeNameIndex(int32_t min, int32_t max);
// [H3IndexVector::ChooseRandom]: minimum - 1 if nothing is available; else the k-th unused index (k = rand() %
// available, no rand for one), which is marked used. nullopt (not reproduced): available is larger than the unused
// entries (the original scans past the buffer).
std::optional<int32_t> ChooseRandom(NameIndex& v, Random& rng);

// The town's small queries (homm3-decomp's town.cpp). A town type outside 0..8 indexes the exe tables past their rows:
// the functions that read one refuse it (nullopt).
// town::getPortraitFrame GOG 0x5bd700 (isSmall): the type (a signed char) times 2, + 18 without a fort
// (hasBuilding(7, true)), + 1 when built this turn, + 2 for the small portrait.
int32_t TownPortraitFrame(const TownState& t, bool isSmall);
// town::canBuildDock GOG 0x5bf4e0: a dock site (+0x08 not 0xff).
bool TownCanBuildDock(const TownState& t);
// town::calcNumLevelArchers GOG 0x5bf4f0: the arrow towers' level 10 and 4 archers + one per building (0..43) both
// legal and built.
void CalcNumLevelArchers(const TownState& t, int32_t& numArchers, int32_t& archerLevel);
// town::getHorde GOG 0x5bf6d0 (dwelling): with the dwelling (hasBuilding(30 + dwelling, true)) the first built horde
// building (18, 19, 24, 25) whose effect is this dwelling's, else 44 (none). nullopt: a dwelling outside 0..33 (a
// building past the 64-bit mask) or a type outside 0..8.
std::optional<int32_t> TownHorde(const TownState& t, int32_t dwelling, const TownConstants& c);
// town::getHordeBonus GOG 0x5bf770 (dwelling): the bonus of the last built horde building of the dwelling (0 without
// the dwelling or such a building). nullopt as TownHorde.
std::optional<int32_t> TownHordeBonus(const TownState& t, int32_t dwelling, const TownConstants& c);
// town::getHordeEffect GOG 0x5c1230 (building): the slot (0..3) of the building among the horde buildings, -1 for
// another building (NULL); the effect is the town type's row of the horde table at that slot (HordeEffect).
int32_t TownHordeEffect(int32_t building, const TownConstants& c);
// town::getTypeName GOG 0x5c1450: townManager::getTownTypeName(type) = g_townTypeNames[type + 1] (the type a signed
// char): the index into the ten town type names (0: neutral); outside 0..9 the original reads past the table.
int32_t TownTypeNameIndex(const TownState& t);
// The horde table's entry {creature, bonus, dwelling} of the town type's slot 0..3 (two records of 0x10 per Horde).
void HordeEffect(const TownConstants& c, int32_t type, int32_t slot, int32_t& creature, int16_t& bonus, int16_t& dwelling);

}  // namespace h3::game
