#pragma once
// The random map generator after the zone terrain: object prototypes (objects.txt by object type, rand_trn.txt
// placement rules), the treasure definitions, towns, mines, zone connections (ground crossings with guards and border
// guards, shipyards, subterranean gates, monoliths), the obstacle fill, treasure groups with their guards, seer huts
// and keymaster tents, decoration, roads and rivers, and the .h3m stream the generator writes. Reference: GOG
// HEROES3.EXE (homm3-decomp src/rmg.cpp); the address of each port is at its definition. The whole pipeline is
// TRandomMapRequest::generateToFile 0x54bf60: the generator's constructor 0x537b10 (seeds the CRT RNG with time(),
// loads the prototypes and the templates), generate 0x549930, writeMap 0x54abf0.
//
// Memory the original leaves uninitialized is taken as zero here (the tests zero it in the image): the allowed towns
// of the added water zones, a stack test zone of buildZoneBoundaries (zones.h), and m_nextKeyTentColor (+0xf5c),
// which the constructor never sets (generateToFile's stack). Accesses the original makes outside its arrays (cells
// off the map, a vector index past its end) cannot be reproduced: the port counts the cells (CellGrid::strayWrites)
// and throws NotReproduced for the rest.
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "h3/core/random.h"
#include "h3/game/adventure_data.h"
#include "h3/game/artifacts.h"
#include "h3/game/creatures.h"
#include "h3/game/heroes.h"
#include "h3/game/spells.h"
#include "h3/map/h3m_library.h"
#include "h3/rmg/hd_setup.h"
#include "h3/res/text.h"
#include "h3/rmg/rmg_ids.h"
#include "h3/rmg/zones.h"

namespace h3::rmg {

// The original would read or write memory that is not there (an index past a vector, a null prototype).
struct NotReproduced {
    const char* what;
};

// rand_trn.txt row (TRmgObjectPlacementRule, 0x4c bytes).
struct PlacementRule {
    int32_t index = 0;
    int32_t terrainScores[kRmgTerrainCount]{};
    std::vector<int32_t> adjacentScores, blockedScores;
};

// TRmgObjectPropertiesRef (0xe8 bytes): an objects.txt record with the generator's lazy footprint data.
struct Prototype {
    const map::ObjectTypeRecord* type = nullptr;
    int32_t preferredTerrain = -1;
    uint32_t refCount = 0;  // live objects; writeMap writes the prototypes in use
    int32_t prototypeIndex = 0;
    PlacementRule* placementRule = nullptr;
    std::vector<Point> outline;  // buildOutline 0x532c80
    int32_t overlapPriorities[kRmgFootprintWidth][kRmgFootprintHeight]{};
    bool prioritiesInitialized = false;

    void BuildOutline();             // 0x532c80
    void BuildOverlapPriorities();   // 0x532e40
};

// TObjectType's 8x6 masks: cell (x, y) counts from the bottom-right cell.
inline bool CellBit(uint64_t mask, uint32_t x, uint32_t y) { return (mask >> (47 - y * 8 - x)) & 1; }
inline bool IsPassableCell(const map::ObjectTypeRecord& t, uint32_t x, uint32_t y) { return CellBit(t.passability, x, y); }
inline bool IsTriggerCell(const map::ObjectTypeRecord& t, uint32_t x, uint32_t y) { return CellBit(t.entrances, x, y); }
inline bool IsPlacedCell(const map::ObjectTypeRecord& t, uint32_t x, uint32_t y) { return CellBit(t.colors, x, y); }
inline bool IsRecommendedTerrain(const map::ObjectTypeRecord& t, int32_t terrain) {
    if (uint32_t(terrain) >= uint32_t(kRmgTerrainCount)) throw NotReproduced{"terrain bit"};  // bitset::test throws out_of_range
    return (t.editorTerrains >> terrain) & 1;
}

// The generator's object classes (type_object and its 14 derived classes); one record with every class's fields.
enum class ObjectKind : uint8_t {
    Plain, Monster, Town, Flaggable, Artifact, ResourceLump, BlackBox, SeerHut, QuestArtifact, KeyTent, Scholar,
    Shrine, SpellScroll, WitchHut, Hero
};

struct Definition;

struct Object {
    ObjectKind kind = ObjectKind::Plain;
    Prototype* properties = nullptr;
    MapPosition position{-1, -1, -1};
    bool candidateCovers = false, candidateBehind = false, adjacentToCandidate = false, overlapsCandidate = false,
         blockedByCandidate = false;
    int32_t objectId = 0;                     // monster, town, hero
    int32_t count = 0, disposition = 3;       // monster
    int32_t player = -1;                      // town
    bool hasFort = false;                     // town
    int32_t experience = 0;                   // black box, seer hut, hero
    int32_t resources[kRmgResourceCount]{};   // black box
    int32_t creatureType = -1, creatureCount = 0;  // black box, seer hut
    std::vector<int32_t> spells;              // black box
    int32_t artifact = -1, resourceType = kRmgGold, resourceCount = 0;  // seer hut
    int32_t spell = 0;                        // spell scroll
    int32_t heroIndex = 0;                    // hero (prison)
    int32_t value = 0;                        // keymaster tent
    Object* seerHut = nullptr;                // quest artifact
    Definition* definition = nullptr;         // quest artifact
    bool deleted = false;

    bool PlacementTouched() const { return adjacentToCandidate || blockedByCandidate || overlapsCandidate; }
    // type_object::clearPlacementMarks GOG 0x533150.
    void ClearMarks() { candidateCovers = candidateBehind = adjacentToCandidate = overlapsCandidate = blockedByCandidate = false; }
};

// type_treasure_def and its 16 derived classes (0x534160..0x534fd0).
enum class DefinitionKind : uint8_t {
    Treasure, Shrine, WitchHut, SpellScroll, BlackBoxCreature, Artifact, BlackBoxExperience, BlackBoxGold,
    BlackBoxSpells, KeyTent, MapDwelling, ResourceLump, Prison, Scholar, QuestCreature, QuestExperience, QuestGold
};

struct Definition {
    DefinitionKind kind = DefinitionKind::Treasure;
    int32_t objectType = 0, subtype = 0, value = 0, density = 0;
    // spell scroll: level; creature defs: type, count; experience/gold/prison: amount; spells: minimum, maximum,
    // school mask.
    int32_t a = 0, b = 0, c = 0;
};

// The game data the generator reads (the trait tables the image keeps as globals).
struct GeneratorData {
    const res::TextTable* rmgTxt = nullptr;
    const res::TextTable* randTrnTxt = nullptr;
    const std::vector<map::ObjectTypeRecord>* objectsTxt = nullptr;  // TObjectTypeTable::load("objects.txt")
    const map::ObjectImageRegistry* images = nullptr;
    const std::vector<game::ObjectTypeTraits>* objectTypes = nullptr;
    const std::vector<game::CreatureInfo>* creatures = nullptr;
    const std::vector<game::SpellInfo>* spells = nullptr;
    const std::vector<game::HeroInfo>* heroes = nullptr;
    const std::vector<game::ArtifactInfo>* artifacts = nullptr;
};

// TRandomMapRequest (0x50 bytes) and the results of generateToFile.
struct GeneratorRequest {
    GeneratorRequest();
    bool humanSeats[kRmgPlayerCount]{};
    int32_t townChoices[kRmgPlayerCount]{-1, -1, -1, -1, -1, -1, -1, -1};
    int32_t width = 72, height = 72, levels = 1;
    int32_t humanPlayers = 2, humanTeams = 2, computerPlayers = 0, computerTeams = 8;
    int32_t waterContent = kWaterRandom;
    int32_t monsterStrength = 0;
    int32_t mapVersion = kMapSod;
    HdMapSetup hd;  // ours: not in the original's 0x50 bytes
};

enum class GenerateResult : int32_t { Ok = 0, OpenFailed = 1, WriteFailed = 2, GenerationFailed = 3 };

class Generator;

// The stages of generate, in call order (a test hook after each call of generate's body).
enum class Stage : int32_t {
    InitializeZones = 1, BuildZoneBoundaries, PaintZoneTerrain, PlacePrimaryTown, PlaceAdditionalTowns,
    PrepareZoneConnections, PrepareJunctionZone, PlaceMines, BuildZoneConnectionPaths, PlaceZoneTreasures,
    DecorateUnderground, MarkCoastalTiles, DecorateMap, CreateRoads, CreateRivers,
    // Calls inside the stages: the value is the result (a bool, or type << 16 | subtype of a created object, -1).
    AssembleTreasureGroup, PlaceTreasureGroup, CreateTreasureObject, TryAddObject, AddGuard, PlaceKeyTentGuard,
    PlaceSeerHutForArtifact, PlaceQuestGroupForSeerHut, CreateGuard, AddGuardForKeyTent, PlaceQuestGroupForKeyTent
};
using Checkpoint = std::function<void(const Generator&, Stage, int32_t value)>;

// type_random_map_generator::selectPrisonHero 0x54b100 over a generator's disabled heroes: with `excluded` null the
// original (rand() % available over the first 128 / 145 heroes by the map version, chosen from the top), otherwise
// HD.Fix.RMG.StartingHeroInPrison's replacement (HiHook 0x54b5f0, HD_SOD 0x01034790): the heroes 0..155 neither
// disabled nor excluded, Range(0, n - 1) (no draw for one), chosen from the bottom. The chosen hero is disabled; -1
// when none is left.
int32_t SelectPrisonHeroFrom(uint8_t (&disabled)[kRmgHeroCount], int32_t mapVersion, Random& rng,
                             const uint8_t* excluded);
// generateToFile's LoHook 0x54c4db (HD_SOD 0x010348c0): the prison exclusion from the lobby's record (the starting
// hero of each seat, -1 none). A record value outside 0..155 other than -1 writes outside HD's array: left out here
// (not reproducible; the HD stand never draws one). Returns how many such values were met.
int32_t PrisonExclusionFrom(const std::array<int32_t, kRmgPlayerCount>& record, uint8_t (&excluded)[kRmgHeroCount]);

// generateToFile 0x54bf60 with `seed` as the value time() returns; `out` gets every byte writeMap writes (the
// stream TGzFile compresses). The request's player counts change as in the original.
GenerateResult GenerateToFile(GeneratorRequest& request, const GeneratorData& data, int32_t seed, Random& rng,
                              std::vector<uint8_t>& out, const Checkpoint* checkpoint = nullptr,
                              ProgressBar* progress = nullptr);

// TRandomMapRequest::generate 0x54c090, the hand-off of the generated map: TGzFile(path, "wb6") (OpenFailed when it
// cannot be opened), generateToFile into it, gzclose. The lobby then starts the file like any scenario (game::newMap
// reads it through loadMap). With `memory` the gzip stream goes there instead of a file.
GenerateResult GenerateRandomMap(GeneratorRequest& request, const GeneratorData& data, int32_t seed, Random& rng,
                                 const std::string& path, std::vector<uint8_t>* memory = nullptr,
                                 ProgressBar* progress = nullptr);

// insertRmgWorkItem: the floods' descending binary search, then both inserts at its index.
void InsertWorkItem(std::vector<MapPosition>& positions, std::vector<int32_t>& costs, MapPosition p, int32_t cost);

// generateRmgIslandMask 0x53ed00 (mask, width, height): the water zone island's noise (createWaterZoneIsland); cells
// the subdivision never reaches keep their bytes. Exposed for Diff_RmgIslandMask.
void IslandMask(uint8_t* mask, int32_t width, int32_t height, Random& rng);

// TRmgTreasureGroup (0x64 bytes): a 16x16 scratch map where a treasure group (and its guard) is assembled.
struct TreasureGroup {
    CellGrid map;
    ZoneBounds bounds;
    std::vector<Object*> objects;
    std::vector<Point> outline;
    bool hasGuard = false;
    Point guardPosition;
    MapPosition position;
    bool ready = false;

    TreasureGroup();
};

// The skills a random map's witch huts may teach, a bit per skill: the original's, or HD+'s (without Navigation and
// Leadership) with mod::HdMapRules.
uint32_t WitchHutSkills();

// The .h3m stream writeMap produces (TAbstractFile::write of each field, little-endian).
struct Writer {
    std::vector<uint8_t>& out;
    void Bytes(const void* p, size_t n) {
        const uint8_t* b = static_cast<const uint8_t*>(p);
        out.insert(out.end(), b, b + n);
    }
    void U8(int32_t v) { out.push_back(uint8_t(v)); }
    void U16(int32_t v) { U8(v), U8(v >> 8); }
    void U32(int32_t v) { U16(v), U16(v >> 16); }
    void Zeros(size_t n) { out.insert(out.end(), n, 0); }
    void String(const std::string& s) {
        U32(int32_t(s.size()));
        Bytes(s.data(), s.size());
    }
    // encodePackedBits: bit i of the set goes to byte i / 8, bit i % 8.
    void Bits(const std::vector<bool>& bits) {
        std::vector<uint8_t> packed((bits.size() + 7) / 8, 0);
        for (size_t i = 0; i < bits.size(); ++i)
            if (bits[i]) packed[i >> 3] |= uint8_t(1 << (i & 7));
        Bytes(packed.data(), packed.size());
    }
};

// writeMapHeader's "<player> town choice is <town>" (player 0..7, choice != -1): the original's name is the player's
// index; with SoD_SP loaded the choice's (mod::Options::SodSp::loaded). NotReproduced: a choice whose low byte is not
// 0..8 with SoD_SP (the table read past its nine names).
const char* TownChoiceName(int32_t player, int32_t choice);

class Generator : public ZoneLayout {
public:
    // The constructor 0x537b10 (with the base 0x536070: time() is `seed`).
    Generator(const GeneratorData& data, const GeneratorRequest& request, int32_t strength, int32_t seed, Random& rng,
              ProgressBar* progress = nullptr);
    Generator(const Generator&) = delete;
    Generator& operator=(const Generator&) = delete;
    ~Generator();

    // generate 0x549930 and its stages (the tests run the image's stages one by one).
    bool Generate();
    // generate's prelude after the template choice: the player map; returns the template index generate then uses.
    size_t MapPlayers(size_t templateIndex);
    void PlacePrimaryTown(Zone& zone);                             // 0x544a50
    void PlaceAdditionalTowns(Zone& zone);                         // 0x544ae0
    void PrepareZoneConnections();                                 // 0x544920
    void PrepareJunctionZone(Zone& zone);                          // 0x5446a0
    void PlaceMines();                                             // 0x545f60
    void CountPrimaryTowns();                                      // generate, after placeMines
    void BuildZoneConnectionPaths();                               // 0x5405d0
    void PlaceZoneTreasures(Zone& zone);                           // 0x547360
    void DecorateUnderground();                                    // 0x5439e0
    void MarkCoastalTiles();                                       // 0x531310
    void DecorateMap();                                            // 0x537970
    void CreateRoads();                                            // 0x548290
    void CreateRivers();                                           // 0x549870
    bool WriteMap(std::vector<uint8_t>& out);                      // 0x54abf0
    // removeObject 0x54bc50 on a state a test set up (Diff_RmgGenerate's remove probe: overlapping footprints).
    void ProbeRemoveObject(Object* object) { RemoveObject(object); }
    // Definition i's getValue in zone z (tests).
    int32_t DefinitionValueAt(size_t i, size_t z) const {
        return const_cast<Generator*>(this)->DefinitionValue(*objectGenerators[i], *zones[z]);
    }

    const GeneratorData& data;
    Random& rng;
    const Checkpoint* checkpoint = nullptr;
    int32_t randomSeed = 0;
    HdMapSetup hd;
    std::array<std::vector<Prototype*>, kRmgObjectTypeCount> prototypes;
    std::vector<PlacementRule> placementRules;
    std::vector<Object*> objects;
    uint8_t fixedHumanPlayers[kRmgPlayerCount]{};
    int32_t humanPlayerCount = 0, humanTeamCount = 0, computerPlayerCount = 0, computerTeamCount = 0;
    int32_t nextSeerHutPrototypeIndex = 0;
    int32_t nextKeyTentColor = 0;  // never set by the constructor (stack memory in the original)
    int32_t primaryTownZoneCount = 0;
    int32_t primaryTownZoneCountsByAlignment[kRmgTownTypeCount]{};
    uint8_t disabledHeroes[kRmgHeroCount]{};
    // HD.Fix.RMG.StartingHeroInPrison: the seats' starting heroes, kept out of the prisons (PrisonExclusionFrom).
    uint8_t prisonExcluded[kRmgHeroCount]{};
    uint8_t usedQuestArtifacts[kRmgArtifactCount]{};
    bool questArtifactPoolLow = false;
    int32_t monsterStrength = 0;
    std::string templateName;
    std::vector<std::unique_ptr<Template>> templates;
    std::vector<Definition*> objectGenerators;
    std::vector<uint8_t> disabledKeyTents;
    int32_t objectCountByType[kRmgObjectTypeCount]{};
    std::vector<MapPosition> roadTargets;
    std::vector<Object*> monolithsOneWay, monolithsTwoWay;
    // g_rmgMapObjectLimits 0x69ce4c, g_rmgZoneObjectLimits 0x69d1f4.
    int32_t mapObjectLimits[kRmgObjectTypeCount]{}, zoneObjectLimits[kRmgObjectTypeCount]{};

private:
    // Storage: the original news and deletes; deleted objects stay here (their reference counts are released).
    std::deque<Prototype> prototypeStore_;
    std::deque<Definition> definitionStore_;
    std::deque<Object> objectStore_;

    const map::ObjectTypeRecord& Type(const Object* o) const { return *o->properties->type; }
    const game::ObjectTypeTraits& Traits(int32_t type) const;
    const game::CreatureInfo& Creature(int32_t c) const;
    Zone& ZoneAt(int32_t index);
    // getMapItem on a path predecessor: off the map the original follows whatever memory is there.
    MapCell& Walk(const MapPosition& p, const char* site);
    void Note(Stage stage, int32_t value) const {
        if (checkpoint) (*checkpoint)(*this, stage, value);
    }
    template <class T>
    static T& At(std::vector<T>& v, size_t i) {
        if (i >= v.size()) throw NotReproduced{"vector index"};
        return v[i];
    }

    Object* NewObject(Prototype* p, ObjectKind kind = ObjectKind::Plain);
    void DeleteObject(Object* o);
    void ReleaseObject(Object* o);
    void DestroyQuestArtifact(Object* o);
    Definition* NewDefinition(DefinitionKind kind, int32_t type, int32_t subtype, int32_t value, int32_t density);

    // Construction.
    void LoadObjectPrototypes();       // 0x536200
    void ReadObjectPlacementRules();   // 0x536560
    void InitializeObjectGenerators(); // 0x538b10
    Definition* NewBlackBoxCreatureDefinition(DefinitionKind kind, int32_t creature);
    Definition* NewShrineDefinition(int32_t type, int32_t value);
    Definition* NewWitchHutDefinition();
    Definition* NewSpellScrollDefinition(int32_t level, int32_t value);

    // type_random_map's operations on the main map or a treasure group's scratch map.
    bool HasConnectedOutline(const std::vector<Point>& outline, MapPosition position, bool allowEntrances,
                             const Zone& zone, bool requirePathClearance);   // 0x531170
    void FloodConnectionCosts(MapPosition position, bool waterZone);         // 0x531460
    bool IsPlacementBlocked(CellGrid& g, Prototype* p, MapPosition position, int32_t zoneIndex,
                            bool rejectObstacleFill);                         // 0x5318b0
    void OpenPathPatch(int32_t x, int32_t y, int32_t level);                 // 0x531ad0
    void MarkObstacleFillPatch(MapPosition position);                        // 0x531bd0
    bool CanPlaceObject(Prototype* p, MapPosition position, const Zone& zone);  // 0x531cf0
    static void MapAddObject(CellGrid& g, Object& object, MapPosition position);  // 0x531ea0
    Point TraceBranchEnd(Point from, Point toward, int32_t level);           // 0x543c70

    // The generator base.
    int32_t ScoreObjectPlacement(Prototype* p, MapPosition position);      // 0x536bc0
    void DecorateMapCell(MapPosition position, int32_t progressSteps);     // 0x5373a0
    void AddObject(Object* object, MapPosition position);                  // 0x5402a0 (with the base 0x5371c0)

    // Definitions.
    int32_t DefinitionValue(Definition& d, Zone& zone);
    static int32_t TreasureValue(const Definition& d);
    int32_t BlackBoxCreatureValue(const Definition& d, const Zone& zone);
    int32_t MapDwellingValue(const Definition& d, const Zone& zone);
    int32_t QuestCreatureValue(const Definition& d, const Zone& zone);
    int32_t QuestRewardValue(const Definition& d);
    int32_t KeyTentValue(const Definition& d);
    bool RequiresLinkedPlacement(const Definition& d) const;
    Object* GenerateObject(Definition& d, Prototype* p, Zone& zone);
    Object* GenerateTreasure(Prototype* p);
    Object* GenerateArtifact(Prototype* p);
    Object* GenerateBlackBoxCreatures(const Definition& d, Prototype* p);
    Object* GenerateBlackBoxExperience(const Definition& d, Prototype* p);
    Object* GenerateBlackBoxGold(const Definition& d, Prototype* p);
    Object* GenerateBlackBoxSpells(const Definition& d, Prototype* p);
    Object* GenerateFlaggable(Prototype* p);
    Object* GenerateResourceLump(Prototype* p);
    Object* GeneratePrison(const Definition& d, Prototype* p);
    Object* GenerateScholar(Prototype* p);
    Object* GenerateShrine(Prototype* p);
    Object* GenerateWitchHut(Prototype* p);
    Object* NewQuestArtifact(Definition& d, Prototype* p, Object*& hut);
    Object* GenerateQuestCreatures(Definition& d, Prototype* p);
    Object* GenerateQuestExperience(Definition& d, Prototype* p);
    Object* GenerateQuestGold(Definition& d, Prototype* p);
    Object* GenerateSpellScroll(const Definition& d, Prototype* p);
    Object* GenerateKeyTent(const Definition& d, Prototype* p);

    // Objects' virtual operations.
    void ReleaseReservation(Object* o);
    bool CompletePlacement(Object* o);
    bool CompleteKeyTentPlacement(Object* o);
    bool CompleteQuestArtifactPlacement(Object* o);

    // Connections.
    void CarveBranchingPaths();                                            // 0x543e20
    bool Contains(const Point& p) const { return p.x >= 0 && p.x < width && p.y >= 0 && p.y < height; }
    void MarkZoneBoundaryObstacles();                                      // 0x53f880
    void PopulateWaterZoneIslands(Zone& zone);                             // 0x53f470
    void CreateWaterZoneIsland(const ZoneBounds& bounds, int32_t level);   // 0x53efa0
    void FloodWaterZoneDistances(MapPosition position, int32_t zoneIndex); // 0x53f1a0
    void RepairWaterZoneBorders();                                         // 0x53fcb0
    void ConnectZones();                                                   // 0x543240
    void OpenConnectionPath(MapPosition position, bool narrow);            // 0x5408e0
    Object* CreateGuard(int32_t value, Zone& zone);                        // 0x540b20
    int32_t PlaceBorderGuard(MapPosition position, int32_t count, Zone& zone);  // 0x540d60
    void MarkBorderObjectArea(MapPosition position, int32_t color);        // 0x540fc0
    void PlaceGuard(int32_t value, MapPosition position);
    bool CreateGroundConnection(Zone& source, ZoneConnection& connection, std::vector<MapCell*>& borderItems,
                                std::vector<MapPosition>& borderPositions);  // 0x541140
    void FloodConnectionRegion(MapPosition position);                      // 0x541780
    bool CanPlaceShipyard(MapPosition position);                           // 0x541960
    void FloodShipyardWater(Object* shipyard);
    bool CreateShipyardConnection(Zone& source, ZoneConnection& connection);  // 0x541ad0
    bool CreateSubterraneanGate(Zone& source, ZoneConnection& connection);    // 0x542080
    bool PlaceObjectInZone(Object* object, Zone& zone);                    // 0x542930
    bool PlaceMonolithBorderGuard(MapPosition position, Zone& zone);       // 0x542b00
    void CreateMonolithConnection(Zone& source, ZoneConnection& connection, int32_t prototypeIndex);  // 0x542ce0
    void ConnectJunctionEntrance(Point from, Point to, Zone& zone);        // 0x5443a0

    // Towns and mines.
    bool TryPlacePrimaryTown(Zone& zone, int32_t alignment, int32_t player, bool hasFort);  // 0x545250
    bool TryPlaceAdditionalTown(Zone& zone, int32_t alignment, int32_t player, bool hasFort, int32_t spacing);  // 0x544d90
    int32_t ZoneGuardValue(const Zone& zone, int32_t value) const;
    bool PlaceMineSite(Object* object, Zone& zone, bool startingMine, int32_t spacing);  // 0x545580
    bool TryPlaceMine(Zone& zone, int32_t resource, bool startingMine, int32_t spacing);  // 0x545990
    void PlaceExtraMines(Zone& zone);                                      // 0x545e60
    Prototype* SelectObjectPrototype(int32_t terrain, int32_t objectType, int32_t subtype);  // 0x546040

    // Treasures.
    Object* CreateTreasureObject(Zone& zone, int32_t minimum, int32_t maximum, int32_t* value, bool primary,
                                 bool allowLinkedPlacement, bool compact, MapPosition position);  // 0x546190
    void NoteTreasure(const Object* o, Stage stage = Stage::CreateTreasureObject) const;
    int32_t FillTreasureGroup(Zone& zone, TreasureGroup& group, bool compact, int32_t value);  // 0x546520
    bool AssembleTreasureGroup(Zone& zone, TreasureGroup& group, bool compact, int32_t minimum, int32_t maximum);  // 0x5466e0
    void CommitTreasureGroup(TreasureGroup& group, MapPosition position);  // 0x5469b0
    bool CanPlaceTreasureGroup(TreasureGroup& group, MapPosition position, Zone& zone);  // 0x546c70
    bool PlaceTreasureGroup(TreasureGroup& group, Zone& zone, int32_t spacing);  // 0x5470d0
    void ResetGroup(TreasureGroup& g);                                      // 0x535040
    void DiscardGroup(TreasureGroup& g);
    void MarkPlacementOutline(TreasureGroup& g);
    bool ObjectsAllowEntrances(const TreasureGroup& g) const;
    void GroupAddObject(TreasureGroup& g, Object* object, Point point);
    bool AddGuard(TreasureGroup& g, Object* guard);                         // 0x535110
    bool CanFitObject(TreasureGroup& g, Prototype* p, MapPosition position);  // 0x5355e0
    bool TryAddObject(TreasureGroup& g, Object* object);                    // 0x535970
    void UpdateBounds(TreasureGroup& g);                                    // 0x535df0
    void TraceOutline(TreasureGroup& g);                                    // 0x535ee0
    int32_t SelectPrisonHero();                                             // 0x54b100
    void CalculateQuestZoneDistances(Zone& origin);                         // 0x54b180
    bool PlaceQuestGroup(TreasureGroup& group, Zone& origin);               // 0x54b300
    bool PlaceSeerHutForArtifact(Object* object);                          // 0x54b490
    bool PlaceKeyTentGuard(Object* object, int32_t maxValue);              // 0x54b8c0
    void RemoveObject(Object* object);                                      // 0x54bc50
    void ReplaceObjectWithTreasure(Object* object, int32_t value);

    // Roads and rivers.
    void ResetMovementCosts();
    void BuildRoadCostMap(MapPosition position);                            // 0x547880
    bool PaintRoad(MapPosition position, int32_t roadType);                 // 0x548040
    void CreateRiverToJoin(MapPosition source);                             // 0x548500
    void MarkRiverCoastTarget(MapPosition position, int32_t direction);     // 0x548a40
    void MarkRiverOutletTargets();                                          // 0x548c70
    void CreateRiverToOutlet(MapPosition source);                           // 0x548df0
    void MarkRiverJoinTargets();                                            // 0x5497a0

    // Writing.
    void WriteMapHeader(std::vector<uint8_t>& out);                         // 0x549cb0
    void WriteObject(std::vector<uint8_t>& out, const Object& o);
    void WriteObjectBase(Writer& w, const Object& o);
    void WriteMonster(Writer& w, const Object& o);
    void WriteTown(Writer& w, const Object& o);
    void WriteFlaggable(Writer& w, const Object& o);
    void WriteRandomArtifact(Writer& w, const Object& o);
    void WriteResourceLump(Writer& w, const Object& o);
    void WriteBlackBox(Writer& w, const Object& o);
    void WriteSeerHut(Writer& w, const Object& o);
    void WriteHero(Writer& w, const Object& o);
    void WriteScholar(Writer& w, const Object& o);
    void WriteShrine(Writer& w, const Object& o);
    void WriteSpellScroll(Writer& w, const Object& o);
    void WriteWitchHut(Writer& w, const Object& o);
    void WriteCell(Writer& w, const MapCell& c);
    void WritePrototype(std::vector<uint8_t>& out, const map::ObjectTypeRecord& t);  // 0x54ae30
};

}  // namespace h3::rmg
