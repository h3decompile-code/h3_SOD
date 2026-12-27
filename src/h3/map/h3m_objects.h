#pragma once
// .h3m objects: NewfullMap::readObject 0x503450 (0x503140) and the per-type readers, checked against the instructions;
// spec — re/notes/h3m.md §5.4, §6. Ported so far: artifacts, spell scrolls and resources (readTreasureData), monsters,
// signs, scholars, garrisons, mines, lighthouses and abandoned mines, shrines, shipyards, witch huts, the grail, hero
// placeholders, random dwellings, Pandora's boxes and events (readBlackBox), creature dwellings (generator), boats,
// towns (readTownData, h3m_towns.*), seer huts and quest guards (h3m_quests.*), heroes, prisons and random heroes
// (h3m_heroes.*) — every object type of the original. kObjectNotPorted is no longer returned.
//
// Read failures: readObject ignores the result of a type reader and returns 1, so a short read inside the data only
// fails at the next checked read and the map is then abandoned; the state after a failure is not meaningful. A read
// result of -1 (a stream error) passes the original's unsigned checks and leaves stack values in place; inside object
// data that is not reproduced (kNotReproduced).
#include <array>
#include <bitset>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "h3/core/random.h"
#include "h3/game/artifacts.h"
#include "h3/game/creatures.h"
#include "h3/game/spells.h"
#include "h3/game/texts.h"
#include "h3/map/h3m_town_events.h"
#include "h3/map/h3m_header.h"
#include "h3/map/h3m_io.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_quests.h"
#include "h3/map/h3m_scenario.h"
#include "h3/res/loader.h"

namespace h3::game {
struct HeroState;
struct HeroTables;
struct TownState;
}

namespace h3::map {

constexpr int kObjectNotPorted = -3;

struct MapObject {                    // CObject (H3API H3ObjectDetails, 0xC); the defaults are readMapObjects' prototype
    uint32_t setup = 0xFFFFFFFF;      // +00: per-type data (an index into a list, or packed fields)
    uint8_t x = 0xFF, y = 0xFF, z = 0xFF;  // +04..+06
    uint16_t templateIndex = 0xFFFF;  // +08
    uint8_t random = 0;               // +0A: Range(0, 255), set by readMapObjects after the object
};

struct Army {  // H3Army (0x38): constructor 0x44a750
    int32_t types[7] = {-1, -1, -1, -1, -1, -1, -1};
    int32_t counts[7] = {};
};

struct Treasure {  // TreasureData (0x4C), NewfullMap+0x30: artifacts, spell scrolls, resources
    std::string message;
    uint8_t hasGuards = 0;  // +0x10
    Army guards;            // +0x14
};

struct MonsterMessage {  // MonsterData (0x30), NewfullMap+0x40
    std::string message;
    int32_t resources[7] = {};  // +0x10
    int32_t artifact = -1;      // +0x2C
};

struct BlackBox {  // BlackBoxData (0xE4), NewfullMap+0x50: Pandora's boxes and events
    Treasure treasure;                                 // +0x00: message and guards, read when hasTreasure
    uint8_t hasTreasure = 0;                           // +0x4C
    int32_t experience = 0, mana = 0;                  // +0x50, +0x54
    int8_t morale = 0, luck = 0;                       // +0x58, +0x59
    int32_t resources[7] = {};                         // +0x5C
    uint8_t primary[4] = {};                           // +0x78
    std::vector<std::pair<int32_t, int32_t>> skills;   // +0x7C: {skill, level}
    std::vector<int32_t> artifacts;                    // +0x8C
    std::vector<int32_t> spells;                       // +0x9C
    Army creatures;                                    // +0xAC
};

struct Sign {  // game+0x4e378 (0x14): signs and bottles
    uint8_t hasMessage = 0;
    std::string message;  // +0x04
};

struct Mine {  // H3Mine (0x40), game+0x4e388: mines, lighthouses (type 100), abandoned mines
    uint8_t owner = 0xFF;
    uint8_t type = 0xFF;
    uint8_t abandoned = 0;
    Army guards;                           // +0x04
    uint8_t x = 0xFF, y = 0xFF, z = 0xFF;  // +0x3C: the entrance
};

struct Garrison {  // H3Garrison (0x40), game+0x4e3a8
    uint8_t owner = 0;
    Army army;                    // +0x04
    uint8_t removable = 0;        // +0x3C
    uint8_t x = 0, y = 0, z = 0;  // +0x3D: the entrance
};

struct Dwelling {  // generator (0x5C), game+0x4e398: creature dwellings (objects 17 and 20)
    uint8_t type = 0xFF, subtype = 0xFF;   // +0x00, +0x01: the template's
    int32_t creatures[4] = {-1, -1, -1, -1};  // +0x04
    int16_t counts[4] = {};                // +0x14: creatures available (the growth after initialization)
    Army guards;                           // +0x1C: 3 × growth of level 4+ creatures
    uint8_t x = 0xFF, y = 0xFF, z = 0xFF;  // +0x54: the entrance
    uint8_t owner = 0xFF;                  // +0x57
    uint8_t unknown58 = 0xFF;              // +0x58

    // generator::generator GOG 0x4b8550: no template, owner, entrance or town (-1), no creatures (-1, 0 available),
    // the guards' armyGroup::armyGroup (the member initializers above).
    Dwelling() {}
};

struct Boat {  // type_obscuring_object (0x28), game+0x4e3b8
    uint16_t x = 0xFFFF, y = 0xFFFF, z = 0xFFFF;  // +0x00, +0x02, +0x04
    uint8_t obscuring = 0;   // +0x06: the cell under the boat has been saved below
    uint16_t px = 0, py = 0;  // +0x07: the position bitfields x:10, y:10 (at bit 16) and z:4 (at bit 26); the other bits
    uint8_t pz = 0;           // are stack garbage
    int32_t cellObjectType = 0;      // +0x0C: the cell's object type before the boat
    uint8_t cellEntrance = 0;        // +0x10: bit 12 of the cell's flags before the boat
    uint32_t cellSetup = 0;          // +0x14: the cell's object data before the boat
    uint8_t active = 0;              // +0x18
    uint8_t index = 0;               // +0x19
    uint8_t subtype = 0;             // +0x1A
    uint8_t unknown1b = 0;           // +0x1B: 2
    uint8_t owner = 0;               // +0x1C
    int32_t hero = 0;                // +0x20: −1
    uint8_t unknown24 = 0;           // +0x24: 0
};

struct HeroPlaceholder {  // NewfullMap+0xA0 (0x10)
    uint32_t object = 0;  // +0x00: CObject* — here the object's index
    uint8_t owner = 0;    // +0x04
    int32_t hero = -1;    // +0x08
    uint8_t power = 0;    // +0x0C: read only for hero −1 (otherwise uninitialized in the original; 0 here)
};

struct RandomDwelling {  // NewfullMap+0xC0 (0x10): objects 216..218
    int32_t town = 0;        // +0x00: identifier of the town that decides the faction (0 — none)
    uint16_t factions = 0;   // +0x04: read only when town is 0 (otherwise uninitialized for 216/217; 0 here)
    uint8_t owner = 0;       // +0x06
    uint8_t minLevel = 0;    // +0x07
    uint8_t maxLevel = 0;    // +0x08
    uint32_t object = 0;     // +0x0C: CObject* — here the object's index
};

struct MonsterIdentifier {  // game+0x4e7bc: {identifier, packed position}
    uint32_t id = 0;
    uint8_t x = 0, y = 0, z = 0;  // bits 0..9, 16..25, 26..29 of the packed word (the other bits are stack garbage)
};

struct Grail {  // game+0x1f690
    uint16_t x = 0, y = 0;
    uint8_t z = 0, radius = 0;
    bool set = false;  // written by a grail object (the original has no flag)
};

struct TownEvent {               // TTownEvent (0x50), NewfullMap+0x90
    TownTimedEvent event;        // +0x00
    uint8_t town = 0;            // +0x34: the low byte of the town's index in townSetups
    uint64_t buildings = 0;      // +0x38: bitset<48> (6 file bytes; bytes 6..7 are 0)
    uint16_t creatures[7] = {};  // +0x40: read directly, so a short read fills the leading bytes only
};

struct TownSetup {                    // H3SetupTown (0x88), game+0x94 (townSetups)
    uint32_t id = 0;                  // +0x00: RoE — 0
    uint8_t owner = 0;                // +0x04
    uint8_t customBuildings = 0;      // +0x05: the raw byte
    uint64_t built = 0;               // +0x08: bitset<48>; built and disabled are read only with custom buildings
    uint64_t disabled = 0;            // +0x10: (otherwise uninitialized in the original; 0 here)
    uint8_t fort = 0;                 // +0x18: read only without custom buildings (otherwise uninitialized; 0 here)
    uint8_t customGarrison = 0;       // +0x19: the raw byte
    Army garrison;                    // +0x1C
    uint8_t customName = 0;           // +0x54: the raw byte
    std::string name;                 // +0x58
    int32_t type = 0;                 // +0x68: faction
    uint8_t formation = 0;            // +0x6C: the raw byte
    std::bitset<70> possibleSpells;   // +0x70
    std::bitset<70> forcedSpells;     // +0x7C: RoE — empty
};

// What readMapObjects and the object readers write.
struct MapObjects {
    std::vector<ObjectTemplate> templates;       // NewfullMap+0x00
    std::vector<res::Def*> templateDefs;         // NewfullMap+0x20: ResourceManager::GetSprite per template (cache refs)
    std::vector<int32_t> noMaskTemplates;        // global 0x6996e0 (0x698708): templates read without their .msk
    std::vector<MapObject> objects;              // NewfullMap+0x10
    std::vector<Treasure> treasures;             // NewfullMap+0x30
    std::vector<MonsterMessage> monsterMessages; // NewfullMap+0x40
    std::vector<BlackBox> blackBoxes;            // NewfullMap+0x50
    std::vector<HeroPlaceholder> placeholders;   // NewfullMap+0xA0
    std::vector<RandomDwelling> randomDwellings; // NewfullMap+0xC0
    std::vector<Sign> signs;                     // game+0x4e378
    std::vector<Mine> mines;                     // game+0x4e388
    std::vector<Garrison> garrisons;             // game+0x4e3a8
    std::vector<MonsterIdentifier> monsterIds;   // game+0x4e7bc
    std::vector<Dwelling> dwellings;             // game+0x4e398
    std::vector<Boat> boats;                     // game+0x4e3b8
    Grail grail;                                 // game+0x1f690
    std::vector<TownEvent> townEvents;           // NewfullMap+0x90
    std::vector<TownSetup> townSetups;           // game+0x94
    std::vector<SeerHut> seerHuts;               // NewfullMap+0x60
    std::vector<QuestGuard> questGuards;         // NewfullMap+0x70
    std::vector<Quest> quests;                   // NewfullMap+0xB0: type_quest* of huts and guards in reading order
};

struct GameStart;  // h3m_heroes.h

constexpr size_t kSetupRecordSize = 0x1cc;  // SGameSetupOptions, game+0x1f6a0
constexpr int64_t kGameBeforeSetup = 0x1f454;  // game::m_difficultyRating, right after the 156 hero setups
constexpr size_t kGameBeforeSetupSize = 0x24c;  // up to SGameSetupOptions (game+0x1f6a0)

struct ObjectReadContext {
    const std::vector<ObjectTemplate>* templates = nullptr;  // NewfullMap+0x00
    int32_t version = kVersionSoD;    // readObject's argument and pH3Main->mapInfo.version (the same value)
    int32_t mapWidth = 0, mapHeight = 0;  // globals 0x6783c8, 0x6783cc (used by findTrigger)
    const std::vector<game::SpellInfo>* spells = nullptr;  // scholars: school (+0x1C) of spells 0..69
    ScenarioState* scenario = nullptr;  // scholars: disabledSpells, bannedSkills; heroes: hero setups and biographies,
                                        // heroOwner (written), heroMayBeHiredBy
    Random* rng = nullptr;
    MapBody* body = nullptr;  // the cells (a boat saves and takes over the cell under it)
    const std::vector<game::CreatureInfo>* creatures = nullptr;  // dwellings: town, level, growth
    // Towns per player (playersInfo, game+0x20ad0 + p·0x168, count at +0x3E). A dwelling given an owner updates the
    // owner's towns of its creature's faction (town 0x5c0250); while a map is read the players have no towns yet, and
    // that update is not modelled here: a dwelling owned by a player with towns is reported as not reproduced.
    std::array<uint8_t, 8> playerTownCounts{};
    // Random towns (readTownData): the player slots of pH3Main->mapInfo (bytes +0 "human may play" and +1 "computer
    // may play" of each slot), playersInfo.townType (game+0x1f6b0, set by initNewGame before the map is read), the
    // resource mode *g_lodSearchModePtr ([0x69928c]) and mapKind (game+0x1f698: 0 RoE, 1 AB, 2 SoD).
    const MapHeader* header = nullptr;
    std::array<int32_t, 8> townTypes{};  // the same game field as GameStart::townType (heroes); keep them equal
    // SGameSetupOptions (game+0x1f6a0, 0x1cc bytes) as the lobby left it. A random town's sample player or owner
    // outside 0..7 reads it, and mapInfo after it, through the slot and town type arrays (GF-IO-01); the live fields
    // (townTypes - start->townType when start is set -, start->heroMaybeBefore and heroMaybe) are laid over it.
    // nullptr: those reads are not reproduced. A hero's owner outside -1..7 also writes into it (GF-IO-03a).
    std::array<uint8_t, kSetupRecordSize>* setup = nullptr;
    // mapInfo for those writes (the same record as `header`); nullptr: a write into mapInfo is not reproduced.
    MapHeader* writableHeader = nullptr;
    int32_t resourceMode = 3;
    int32_t mapKind = 2;
    // Seer huts and quest guards (h3m_quests.h):
    const game::SeerHutTexts* seerHut = nullptr;  // the seer names ([0x69e780] -> 0x69fb08) and the seer text columns
    const std::vector<game::ArtifactInfo>* artifacts = nullptr;  // artifact names (RoE seer hut texts)
    std::array<uint8_t, game::kArtifactCount>* artifactBanned = nullptr;  // game+0x4e2b4: quest artifacts are banned
    // GF-IO13-B2: the game's fields around artifactBanned (GameTailByte, h3m_scenario.h) that a quest artifact outside
    // 0..143 writes through the unchecked index; `scenario` gives the scenario's own (heroOwner .. artifactBanned).
    ScenarioTail tail;
    GameStart* start = nullptr;  // heroes: lobby heroes, playersInfo (read and written), hero classes
    // The file argument's value: the quest and hero readers reuse its stack slot for unchecked reads, so its bytes are
    // what a short read leaves in place.
    uint32_t filePointer = 0;
    // The exe-row models (generator1Types, CreatureRowAt) for a first dwelling's subtype past the table (ADV-F33).
    const game::HeroTables* tables = nullptr;
    // A hero object's id past the 156 setups writes its setup record (game + 0xa4 + id*0x334) into what follows them
    // (GF-IO-03c, BT-Q7-4). game::setupOrigData has initialized the hero records and randomizeHeroPool drawn their
    // armies before newMap's loadMap, so ids 167+ write into those records as they stand: `heroes` (game+0x21620,
    // through HeroToBytes / HeroFromBytes; the biographies' VC6 strings refused). nullptr: not reproduced.
    std::vector<game::HeroState>* heroes = nullptr;
    // RoE's hero byte 0x81 (id 156) writes over the game fields between the setups and SGameSetupOptions
    // (game+0x1f454..+0x1f6a0: difficultyRating, SCampaign, the save name, the player counts and flags, the date, the
    // black market, the grail, the game version): their bytes as the game holds them. A write into one of their VC6
    // containers (SCampaign's string and four vectors, the black market vector) is reproduced only where it leaves the
    // byte as it was. nullptr: not reproduced.
    std::array<uint8_t, kGameBeforeSetupSize>* beforeSetup = nullptr;
};

// The container bytes of the game+0x1f454..+0x1f6a0 block (offsets into ObjectReadContext::beforeSetup): SCampaign's
// m_campaignFilename (+0x14) and its four vectors (+0x3c..+0x7b), m_blackMarkets (+0x1f680).
bool BeforeSetupContainer(size_t k);

// The game object's SGameSetupOptions (+0x1f6a0, 0x1cc bytes) and mapInfo (+0x1f86c, 0x304 bytes), which the readers'
// unchecked player indexes reach (GF-IO-01, GF-IO-03).
constexpr int64_t kGameSetup = 0x1f6a0, kGameHeader = 0x1f86c;

// mapInfo's container regions (VC6 vectors, map and strings: allocator byte, heap pointers, sizes) by mapInfo offset:
// the port's header does not hold them as bytes.
bool HeaderContainerByte(size_t off);

// The game byte at `at` (a game+ offset): ctx.setup with its live fields laid over it (ctx.townTypes; ctx.start's
// heroMaybeBefore and heroMaybe), or ctx.header outside its containers (VC6 vectors, map and strings). false: memory the
// context does not hold (no setup record, a container, or outside both records).
bool GameSetupOrHeaderByte(const ObjectReadContext& ctx, int64_t at, int& out);
bool GameSetupOrHeaderI32(const ObjectReadContext& ctx, int64_t at, int32_t& out);  // little-endian, 4 such bytes
// The writes into the same bytes (the live fields through ctx.start, mapInfo through ctx.writableHeader); false where
// GameSetupOrHeaderByte would refuse the read or the record is not writable here. Nothing is written then.
bool SetGameSetupOrHeaderI32(const ObjectReadContext& ctx, int64_t at, int32_t v);
// The byte itself (writable), nullptr where GameSetupOrHeaderByte refuses or the record is not writable here.
uint8_t* GameSetupOrHeaderBytePtr(const ObjectReadContext& ctx, int64_t at);

// generator::initialize 0x4b8560 (0x4b8670) with generator::grow 0x4b8760 (0x4b8870): the creatures of the dwelling's
// type/subtype, their growth as the available counts, 3 × growth of level 4+ creatures as guards, then the owner. A
// first dwelling's subtype past the table reads the exe there and a creature past the table its row
// (ctx.tables: game::Generator1CreatureAt, CreatureInfoAt). 0 or kNotReproduced (no such model, unknown memory, a
// fourth dwelling's subtype past its .data table, or an owner whose player has towns or who is outside 0..7).
int InitDwelling(Dwelling& d, int32_t owner, const ObjectReadContext& ctx);

// type_obscuring_object::obscureCell 0x4d7840 (0x4d7550)(type, setup) for a boat: nothing if it already obscures a cell;
// otherwise the position goes into the bitfields (x:10, y:10, z:4, read back as signed), the cell's object type,
// entrance flag (0x1000) and data are saved in the boat and replaced by {type, setup}, and the entrance flag is set.
// A town entrance underneath: the original writes the setup into the town's visiting hero (+0x10) through getTown of
// the cell's data; towns null (the loader), data −1 (NULL) or past the towns: false (not reproduced). false also for a
// cell outside the cell array.
bool ObscureCell(Boat& b, int32_t type, uint32_t setup, MapBody& body, std::vector<game::TownState>* towns = nullptr);
// type_obscuring_object::restoreCell 0x4d7950 (0x4d7660): nothing if the boat obscures no cell; otherwise the saved
// object type, entrance flag and data go back into the cell at the stored position. false as for ObscureCell (the
// original writes −1 into the visiting hero of a town found underneath).
bool RestoreCell(Boat& b, MapBody& body, std::vector<game::TownState>* towns = nullptr);
// The boat's stored position (+0x07, the bitfields signed) as x, y, z.
void ObscuredXyz(const Boat& b, int32_t& cx, int32_t& cy, int32_t& cz);

// CObject::getObjectTypePtr GOG 0x4fec10: the object's template (&objectTypes[typeIndex]). The original does not check
// the index; nullptr here for one past the list (its read would go past the vector).
const ObjectTemplate* ObjectTypeOf(const MapObjects& s, const MapObject& o);

// CObject::findTrigger 0x4ff280 (0x4fefa0): the first entrance cell of the template's 8×6 mask, rows from the bottom,
// columns from the right, inside the map; (−1, −1) if none. false: a template larger than 8×6 (the original's bitset
// access throws std::out_of_range).
bool FindTrigger(const MapObject& o, const ObjectTemplate& t, const ObjectReadContext& ctx, int32_t& x, int32_t& y);

// readObject GOG 0x502e00: x, y, z, template index, padding, then the type's data. 1, −1 (a failed checked read of the
// common part), kObjectNotPorted (the common part is read) or kNotReproduced (template index past the list, a stream
// error inside the data, or a case the original handles with undefined behaviour).
int ReadMapObject(MapFile& f, MapObject& o, uint32_t index, MapObjects& s, const ObjectReadContext& ctx);

// SoD_SP's map maker's marker (readResourceData's LoHook 0x4ffbdd; h3/mod/sodsp_blob.h): with the pack loaded, a
// Random Resource at (mapWidth, 0, 0) on a type 0x4c / subtype 13, 2 x 2 template with passability 0x7f3fffffffff and
// the DEF "AVWdwrx0.def" (case ignored).
bool SodSpBlobMarker(const MapObject& o, const ObjectTemplate& t, int32_t mapWidth);

struct MapObjectsReadContext {
    TemplateContext templates;                  // .msk lookup, objectID remap, object names, messages
    res::ResourceContext* resources = nullptr;  // the template DEFs
    ObjectReadContext objects;                  // objects.templates is set to the list being read
    // NewfullMap::rebuildObjectTypeIndex 0x504910 (library templates); false: a template type outside the library
    // (m_objectTypeIndex[type] unchecked: the image reads past the array and faults or matches garbage).
    std::function<bool()> rebuildIndex;
    std::function<void()> progress;             // incProgressBar(1) 0x4ed930 (0x4ed630)
};

// NewfullMap::readMapObjects 0x504ac0 (0x5047b0): templates (with their DEFs: the new ones are loaded before the old
// ones are released), then the objects; each object gets Range(0, 255) in +0A after it is read, and one Range(0, 255)
// is drawn for the prototype before. 1, −1, kObjectNotPorted or kNotReproduced.
int ReadMapObjects(MapFile& f, MapObjects& s, MapObjectsReadContext& ctx);

}  // namespace h3::map
