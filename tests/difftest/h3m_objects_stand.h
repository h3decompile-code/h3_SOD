#pragma once
// Shared stand pieces of the .h3m object tests (diff_h3m_objects.cpp and the tests of what follows readMapObjects):
// image addresses, image-side lists and their comparison with ours, the image state the object readers use, a game
// object made by the game constructor, the library templates on both sides.
#include <algorithm>
#include <array>
#include <bitset>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "h3/mod/options.h"
#include "difftest/h3m_stand.h"
#include "h3/map/h3m_events.h"
#include "h3/map/h3m_header.h"
#include "h3/map/h3m_heroes.h"
#include "h3/map/h3m_library.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_objects.h"
#include "h3/map/h3m_scenario.h"

namespace h3mtest {

namespace o {
constexpr ref::Addr kReadObject = {0x503450, 0x503140};  // thiscall NewfullMap::readObject(file, CObject*, int version)
constexpr ref::Addr kGameCtor = {0x4cdbe0, 0x4cdce0};    // thiscall game::game()
constexpr ref::Addr kNew = {0x617492, 0x616532};         // cdecl operator new(size)
constexpr ref::Addr kSrand = {0x61841f, 0x6174af};       // cdecl srand(seed)
constexpr ref::Addr kInitSeerHut = {0x56c6b0, 0x56c3e0};  // fastcall() -> u8: seerhut.txt
constexpr ref::Addr kSeerNamesPtr = {0x69e780, 0x69eb30}; // vector<string>* of seer names (a C++ initializer sets it)
constexpr ref::Addr kSeerNames = {0x69fb08, 0x69eb20};    // the vector itself
constexpr ref::Addr kLobbyHeroes = {0x69fb80, 0x69eb9c};  // i32[8]: heroes chosen in the lobby (−1: none)
constexpr ref::Addr kRand = {0x61842c, 0x6174bc};         // cdecl rand()
constexpr ref::Addr kQuestVtables = {0x641798, 0x640770}; // vtable of quest type 1; type t at +0x3C·(t − 1)
constexpr uint32_t kArtifactBanned = 0x4e2b4;            // game -> u8[144]
constexpr ref::Addr kHeroInfo = {0x679dd0, 0x678df0};    // H3HeroInfo[156] (0x5c), class at +8 (static exe data)
constexpr ref::Addr kStrAssign = {0x404180, 0x404140};   // thiscall H3String::Assign(const char*, size_t)
constexpr uint32_t kSetups = 0xa4;                       // game -> heroSetup[156] (0x334)
constexpr uint32_t kTownType = 0x1f6b0;                  // game -> playersInfo.townType[8]
constexpr uint32_t kHeroMaybeBefore = 0x1f840;           // game -> playersInfo+0x1a0 ("heroMaybe[-1]")
constexpr uint32_t kHeroMaybe = 0x1f844;                 // game -> playersInfo.heroMaybe[8]
constexpr ref::Addr kInitCreatures = {0x47abc0, 0x47b240};  // fastcall() -> u8: InitializeCreatureTypeTraitsTable
constexpr ref::Addr kCreaturesPtr = {0x6747b0, 0x6737d0};   // H3CreatureInformation* (150 x 0x74)
constexpr ref::Addr kCreatureTable = {0x6703b8, 0x66f3d8};
constexpr ref::Addr kDwellingTable = {0x63d570, 0x63c550};   // i32[80]: creature of dwelling 17 by subtype
constexpr ref::Addr kDwelling4Table = {0x677938, 0x676958};  // i32[2][4]: creatures of dwelling 20 by subtype
constexpr ref::Addr kReadMapObjects = {0x504ac0, 0x5047b0};  // thiscall NewfullMap::readMapObjects(file, version)
constexpr ref::Addr kNoMaskList = {0x6996e0, 0x698708};      // vector<int>: templates read without their .msk
constexpr ref::Addr kResError = {0x559750, 0x5599e0};        // fastcall(func, type, name): "could not find" box
constexpr uint32_t kHeroClass = 0x21650;                 // game -> heroes[i].hero_class, + i * 0x492
constexpr uint32_t kHeroOwner = 0x4df18;                 // game -> heroOwner[156]
constexpr uint32_t kHiredBy = 0x4dfb4;                   // game -> heroMayBeHiredBy[156] (bitset<8>, 4 bytes)
constexpr uint32_t kFullMap = 0x1fb70;                   // game -> NewfullMap
constexpr uint32_t kVersion = 0x1f86c;                   // game -> mapInfo.version
constexpr ref::Addr kLoadTemplates = {0x5063f0, 0x5060e0};   // thiscall NewfullMap::loadObjectTypeTemplates()
constexpr ref::Addr kResolveDwellings = {0x5031b0, 0x502ea0};  // thiscall NewfullMap::resolveRandomDwellings()
constexpr ref::Addr kTownCreatures = {0x6747b4, 0x6737d4};   // i32[9][14]: creatures of each town type
constexpr uint32_t kLibrary = 0xDC;                          // NewfullMap -> 232 x vector<CObjectType> (0x44)
}  // namespace o

// A VC6 vector of the image: {allocator, begin, end, capacity}.
struct ImageVec {
    const uint8_t* begin = nullptr;
    size_t count = 0;
    const uint8_t* At(size_t i, size_t elem) const { return begin + i * elem; }
};

ImageVec Vec(const uint8_t* v, size_t elem);

inline int32_t I32At(const uint8_t* p) { return int32_t(U32At(p)); }

bool SameArmy(const Army& a, const uint8_t* e);

// The image-side lists this test compares, with their element sizes and the sizes before the current map.
struct Lists {
    const uint8_t* game;
    const uint8_t* fm;
    struct L {
        uint32_t off;
        size_t elem;
        size_t before = 0;
    };
    L treasures{0x30, 0x4C}, monsterMessages{0x40, 0x30}, blackBoxes{0x50, 0xE4}, townEvents{0x90, 0x50},
        placeholders{0xA0, 0x10}, randomDwellings{0xC0, 0x10}, seerHuts{0x60, 0x13}, questGuards{0x70, 5}, quests{0xB0, 4};
    L townSetups{0x94, 0x88}, signs{0x4e378, 0x14}, mines{0x4e388, 0x40}, garrisons{0x4e3a8, 0x40}, monsterIds{0x4e7bc, 8};
    L dwellings{0x4e398, 0x5C}, boats{0x4e3b8, 0x28};
    ImageVec Map(const L& l) const { return Vec(fm + l.off, l.elem); }
    ImageVec Game(const L& l) const { return Vec(game + l.off, l.elem); }
    void Mark() {
        for (L* l : {&treasures, &monsterMessages, &blackBoxes, &townEvents, &placeholders, &randomDwellings, &seerHuts,
                     &questGuards, &quests})
            l->before = Map(*l).count;
        for (L* l : {&townSetups, &signs, &mines, &garrisons, &monsterIds, &dwellings, &boats}) l->before = Game(*l).count;
    }
};

// Compares our lists (this map only) with the image's elements appended for this map. cobj: the image's CObject array.
// afterNewMap: game::newMap has run: +0x44/+0x48 of quest types 3 and 4 (setDefaultText wrote them) are compared with
// Quest::target and Quest::monster instead of the constructor's values, and the grail is not (randomizeHolyGrail moves
// it; the caller compares the game's grail fields).
std::string CompareLists(const MapObjects& s, const Lists& L, const uint8_t* cobj, bool afterNewMap = false);

// The image state readTownData reads for random towns, from our context: playersInfo.townType, the player slots of
// mapInfo ("human"/"computer may play" bytes only), mapKind and the resource mode.
void SetTownState(uint8_t* g, const ObjectReadContext& ctx);

// Random player slots (mostly 0/1, sometimes other bytes), town types (mostly 0..8), mapKind and resource mode.
void RandomTownState(std::mt19937& rng, MapHeader& header, ObjectReadContext& ctx);

// The cell fields object readers change (boats): data, flags, object type.
std::string CompareCellObjects(const MapBody& m, const uint8_t* fm);

// The image's seer hut texts (seerhut.txt: text columns and seer names; the loader never clears the name vector, so it
// is emptied first) and ours from our loader. TSeerHut::read finds the names through [0x69e780], which a C++
// initializer sets.
bool InitSeerHutTexts(MapStand& st, h3::game::GameTexts& texts);

// Our artifact table with the names of the image's (setDefaultText of RoE seer huts).
std::vector<h3::game::ArtifactInfo> ArtifactsWithNames(const TraitTables& t);

// What NewfullMap::read (and loadMap §3.6) clear before reading objects: end := begin (the elements are leaked here).
void ClearLists(uint8_t* game, uint8_t* fm);

// The image's creature table after its own loader (crtraits.txt), and the fields the dwellings read: town, level, growth.
std::vector<h3::game::CreatureInfo> ImageCreatures();

// Our dwelling creature tables equal the exe's.
bool DwellingTablesMatch();

std::string CompareTemplateFields(const ObjectTemplate& o, const uint8_t* e);

// "could not find" resource errors of both sides: {func, type, name}.
extern std::vector<std::string> g_resErrors;

void __fastcall RecordResError(const char* func, int type, const char* name);

// A game object made by the game's constructor (in the image's heap).
uint8_t* NewGame();

// The image's NewfullMap template list (+0x00) from ours: the fields the object readers use.
void SetTemplates(uint8_t* fm, const std::vector<ObjectTemplate>& templates);

// Our reading up to the first object: header and loadMap data, cells, templates, object count.
struct Parsed {
    MapHeader h;
    ScenarioState scenario;
    MapBody body;
    std::vector<ObjectTemplate> templates;
    uint32_t objectCount = 0;
    size_t bodyAt = 0, templatesAt = 0, objectsAt = 0;
};

bool ParseToObjects(const std::vector<uint8_t>& bytes, const TraitTables& t, const TemplateContext& tctx, Parsed& p);

inline bool IsHero(int32_t type) { return type == 34 || type == 62 || type == 70; }

// Hero classes as hero::initialize leaves them: from the image's hero table.
void TableHeroClasses(GameStart& st);

// The image's hero state from ours: setups (the biography strings through the image's string), hero classes,
// heroOwner, heroMayBeHiredBy, playersInfo, the lobby heroes and the campaign flag.
void PutHeroState(uint8_t* g, const ScenarioState& s, const GameStart& st);

// The image's hero state against ours: everything readHeroData writes or reads. maskPos: setups whose position words
// (+0x301, +0x303) hold stack bits in the original (bits 10..15 and 14..15), compared without them.
std::string CompareHeroState(const uint8_t* g, const ScenarioState& s, const GameStart& st,
                             const std::array<bool, h3::game::kHeroCount>& maskPos);

// The library templates (objects.txt) on both sides: the image's NewfullMap as the game constructor left it, then
// loadObjectTypeTemplates where it is still empty; ours loaded once. false: the lists differ (+42 not compared).
bool LoadLibraries(MapStand& st, uint8_t* fm, ObjectImageRegistry& registry, ObjectLibrary& library);

// The image's library +42 indices against ours.
std::string CompareLibraryIndex(const ObjectLibrary& ours, const uint8_t* fm);

// Compares our header with the image's NewSMapHeader at hdr; returns an empty string or the first difference.
std::string CompareHeader(const MapHeader& h, const uint8_t* hdr);
// A byte of the image's NewSMapHeader that CompareHeader does not compare as a byte: the vectors, the map and the
// strings (compared by their contents).
bool HeaderPointerByte(size_t off);

// Compares our scenario state with the image's game object g; returns an empty string or the first difference.
std::string CompareScenario(const ScenarioState& s, const uint8_t* g, bool heroes = true);

// Our events against the image's list at NewfullMap+0x80 (every field the reader writes; +2F is padding).
std::string CompareEvents(const std::vector<TimedEvent>& ours, const uint8_t* fm);

// Our cells after placement against the image's NewfullMap fm: size, terrain, flags, the drawing lists in order, the
// cell's object type, subtype and drawn object, its data, and the visibility array (pH3TileVision).
std::string ComparePlacedCells(const MapBody& m, const uint8_t* fm);

// The image's event records (a vector of pointers at `vec`), newMap's shroud records before its show-hero records: ours
// keeps the two in lists of their own, and with HD+.MapRules a hero put into a town looks around at once, so the
// image has them in turns (HD clears both when newMap ends: ClearNewMapRecords). The records of play keep their place.
inline std::vector<const uint8_t*> RecordsByKind(const uint8_t* vec, uint32_t shroudVtable, size_t ofNewMap) {
    const ImageVec v = Vec(vec, 4);
    std::vector<const uint8_t*> out;
    for (size_t i = 0; i < v.count; ++i) out.push_back(Ptr(v.At(i, 4)));
    if (h3::mod::HdMapRules())
        std::stable_partition(out.begin(), out.begin() + ptrdiff_t(std::min(ofNewMap, out.size())),
                              [shroudVtable](const uint8_t* r) { return r && U32At(r) == shroudVtable; });
    return out;
}

}  // namespace h3mtest
