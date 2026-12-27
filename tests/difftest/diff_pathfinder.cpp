// Diff tests of the adventure-map pathfinder (h3/adv/pathfinder.*): the exe's tables; findAdjacentMonster,
// getNativeTerrain and obscureCell/restoreCell on random inputs; seedPosition (types 0..3, new and resumed searches)
// and buildPath on random small worlds and on the test maps after game::loadMap (LoadMapStand), with a synthetic
// hero put on the map by obscureCell on both sides. After every search the whole searchArray is compared (its fields,
// both layers of every level of the cell arrays, the open list, the path and the fresh-cell list) with the map cells,
// the hero record, the towns' visitors and the adventure manager's two flags.
//
// The original leaves stack garbage in some bits of the records it builds (type_point bits 10..15 and 30..31 of the
// positions, parents and guards, flags bits 26..31 of the start record, which every record copies): those bits are
// compared masked (adv::kPointMask, kFlagsMask). The search reads what newMap's later steps make (towns, monolith and
// gate lists, players): the test puts the same values on both sides.
// Case generators that outlive a call (function-level statics in the helpers below) are test::Stream / test::Tick:
// they restart in every test and every item (map, case) from seed = f(base, test name, item index) (tests/test.h),
// so a test's cases do not depend on the test order or on the suite runner's split, and a case reruns alone.
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>
#include <cstdlib>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "difftest/throw_catch.h"
#include "difftest/ai_artifact_stand.h"
#include "difftest/h3m_load_stand.h"
#include "difftest/h3m_objects_stand.h"
#include "difftest/h3m_stand.h"
#include "h3/adv/hero_magic.h"
#include "h3/adv/pathfinder.h"
#include "h3/game/database.h"
#include "h3/game/hero_level.h"
#include "h3/game/town_build.h"
#include "h3/mod/sodsp_fusion.h"
#include "h3/res/exe_image.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::map;
using namespace h3mtest;
using h3::game::HeroState;
using h3::game::TownState;
namespace adv = h3::adv;

namespace {

// Our aiGetValueOfArtifact on the image's state, while an AI test has one (the searches' quests, the quest payments).
aitest::ArtifactValueStand* g_artifactValues = nullptr;
int g_artifactsValued = 0, g_artifactsAbove10 = 0;  // the values our port gave the searches

// The heroes as the cells' special ground reads them.
std::vector<adv::HeroUnder> HeroesUnder(const std::vector<HeroState>& heroes) {
    std::vector<adv::HeroUnder> under(heroes.size());
    for (size_t i = 0; i < heroes.size(); ++i)
        under[i] = {heroes[i].isVisible, heroes[i].objectTypeUnder, heroes[i].objectBelowFlag};
    return under;
}

namespace pf {
constexpr ref::Addr kCtor = {0x4b10d0, 0x4b11a0};          // thiscall searchArray::searchArray()
constexpr ref::Addr kInit = {0x4b11c0, 0x4b1290};          // thiscall searchArray::init()
constexpr ref::Addr kSeed = {0x56b710, 0x56b440};          // thiscall seedPosition(hero*, start, dest, limit, boat, type,
                                                           // movement, resume)
constexpr ref::Addr kBuildPath = {0x56a3a0, 0x56a0d0};     // thiscall buildPath(hero*, maxCost) -> int
constexpr ref::Addr kFindMonster = {0x41a3c0, 0x41a4f0};   // thiscall advManager::findAdjacentMonster(pos, out*, excl)
constexpr ref::Addr kNativeTerrain = {0x44c260, 0x44caf0}; // thiscall armyGroup::getNativeTerrain() -> int
constexpr ref::Addr kObscure = {0x4d7840, 0x4d7550};       // thiscall type_obscuring_object::obscureCell(type, id)
constexpr ref::Addr kRestore = {0x4d7950, 0x4d7660};       // thiscall type_obscuring_object::restoreCell()
constexpr ref::Addr kDirections = {0x678150, 0x677170};    // {dx, dy, 16, 0}[8]
constexpr ref::Addr kNativeTable = {0x6436a4, 0x64267c};   // i32[10]: town -1..8
constexpr ref::Addr kAdvManager = {0x6992b8, 0x6982e0};    // advManager*
constexpr ref::Addr kCurrentPlayer = {0x69ccfc, 0x69bd20}; // playerData*
constexpr ref::Addr kPlayerBit = {0x69cd10, 0x69bd34};     // u8
constexpr ref::Addr kInitCreatures = {0x47abc0, 0x47b240}; // fastcall() -> u8 (crtraits.txt)
constexpr ref::Addr kInitArtifacts = {0x44ca20, 0x44d2d0}; // fastcall() -> u8
constexpr ref::Addr kInitSpells = {0x59e390, 0x59e520};    // fastcall() -> u8
constexpr ref::Addr kInitHeroes = {0x4e6850, 0x4e6530};    // fastcall() -> u8 (hotraits.txt)
constexpr ref::Addr kInitClasses = {0x4e69d0, 0x4e66b0};   // fastcall() -> u8 (hctraits.txt)
constexpr ref::Addr kInitSpecs = {0x4d7410, 0x4d7120};     // fastcall() -> u8 (HeroSpec.txt)
constexpr ref::Addr kInitBallistics = {0x4d74b0, 0x4d71c0};  // fastcall() -> u8 (ballist.txt, movement.txt)
// Game object fields.
constexpr uint32_t kHeroes = 0x21620, kTowns = 0x21610, kPlayers = 0x20ad0, kTeams = 0x1f879, kHeroOwner = 0x4df18;
constexpr uint32_t kKeymasters = 0x4e364, kGarrisons = 0x4e3a8, kBoats = 0x4e3b8, kMines = 0x4e388;
constexpr uint32_t kTwoWay = 0x4e67c, kOneWay = 0x4e6fc, kWhirlpools = 0x4e77c, kGatePositions = 0x4e78c,
                   kGateExits = 0x4e79c;
constexpr uint32_t kMapKind = 0x1f698, kDifficulty = 0x1f6d8;
constexpr size_t kPlayerSize = 0x168, kTownSize = 0x168, kSearchSize = 0x70, kAdvSize = 0x400;
// Types 4 and above.
constexpr ref::Addr kValueOfEvent = {0x52c1f0, 0x52c040};   // fastcall aiValueOfEvent(hero*, -, point) -> long
constexpr ref::Addr kArtifactValue = {0x433aa0, 0x433970};  // fastcall aiGetValueOfArtifact(const artifact*, player)
constexpr ref::Addr kResourceCost = {0x527150, 0x526fa0};   // fastcall aiResourceCost(playerData*, const int*) -> int
constexpr ref::Addr kResourceCostN = {0x5271a0, 0x526ff0};  // fastcall aiResourceCost(player, const int*) -> int
constexpr ref::Addr kShipCost = {0x431160, 0x431030};       // fastcall aiGetShipCost(hero*, -, point) -> long
constexpr ref::Addr kCanBuild = {0x5c1120, 0x5c1500};       // thiscall town::canBuild(short) -> bool
constexpr ref::Addr kBuildCost = {0x5c14f0, 0x5c18d0};      // thiscall town::getBuildCost(b, int* out)
constexpr ref::Addr kHasExpired = {0x56cf80, 0x56ccb0};     // thiscall type_quest::hasExpired() -> bool
constexpr ref::Addr kSchoolLevel = {0x4e5370, 0x4e5050};    // thiscall hero::getSpellSchoolLevel(schools, terrain)
constexpr ref::Addr kExpertise = {0x4e52f0, 0x4e4fd0};      // thiscall H3Hero::GetSpellExpertise(spell, terrain)
constexpr ref::Addr kSpellCost = {0x4e54b0, 0x4e5190};      // thiscall H3Hero::CalculateSpellCost(spell, army*, terrain)
constexpr ref::Addr kSpellTerrain = {0x4e5210, 0x4e4ef0};   // thiscall H3Hero::GetSpecialSpellTerrain()
constexpr ref::Addr kSpecialObjectType = {0x4e5130, 0};    // thiscall hero::getSpecialTerrainObjectType() (GOG 0x4e4ec0)
constexpr ref::Addr kCanSummonBoat = {0x4e57c0, 0x4e54a0};  // thiscall hero::canSummonBoat() -> bool
constexpr ref::Addr kFindBoat = {0x4e5710, 0x4e53f0};       // thiscall hero::findSummonableBoat() -> boat*
constexpr ref::Addr kNewBoatId = {0x4bae30, 0x4baf40};      // thiscall game::getNewBoatId() -> int
constexpr ref::Addr kPlayerId = {0x69ccf4, 0x69bd18};       // int: the current player's number
constexpr ref::Addr kInitBuildingCosts = {0x5c18c0, 0x5c1ca0};  // fastcall town::initializeBuildingCostsTables() -> u8
constexpr ref::Addr kInitGameData = {0x4eb810, 0x4eb4f0};   // fastcall initializeGameData()
constexpr ref::Addr kQuestVtables = {0x641798, 0x640770};   // vtable of quest type 1; type t at +0x3C·(t − 1)
constexpr uint32_t kDate = 0x1f63e, kTutorial = 0x1f69d;     // game: day, week, month (u16); inTutorial (u8)
constexpr uint32_t kQuestGuards = 0x70;                      // NewfullMap: vector<TQuestGuard> (5 bytes)
constexpr uint32_t kPlayerShipyards = 0x8c, kPlayerResources = 0x9c, kPlayerResourceValues = 0x128;
}  // namespace pf

constexpr size_t kRecord = 0x1e;
constexpr size_t kHeroSize = h3::game::kHeroStateSize;
constexpr int kHeroCount = h3::game::kHeroCount;
constexpr uint32_t kFlagsMask = 0x03ffffffu;

void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
void Put16(uint8_t* p, uint16_t v) { std::memcpy(p, &v, 2); }
uint16_t U16(const uint8_t* p) {
    uint16_t v;
    std::memcpy(&v, p, 2);
    return v;
}
std::string Hex(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "%x", v);
    return b;
}

// Saves bytes of the image and puts them back at the end of the scope.
class Saved {
public:
    Saved(void* p, size_t size) : p_(static_cast<uint8_t*>(p)), bytes_(p_, p_ + size) {}
    ~Saved() { std::memcpy(p_, bytes_.data(), bytes_.size()); }
    Saved(const Saved&) = delete;
    Saved& operator=(const Saved&) = delete;

private:
    uint8_t* p_;
    std::vector<uint8_t> bytes_;
};

// Points a VC6 vector of the image ({allocator, begin, end, capacity}) at our buffer (NULL when empty).
void PointVec(uint8_t* vec, const void* begin, size_t bytes) {
    const uint32_t b = bytes ? uint32_t(uintptr_t(begin)) : 0, e = bytes ? b + uint32_t(bytes) : 0;
    Put32(vec + 4, b);
    Put32(vec + 8, e);
    Put32(vec + 12, e);
}

// The hero tables getMobility reads: the image's own loaders, ours from the same files.
struct HeroTablesStand {
    h3::res::ExeImage exe;
    h3::game::GameDatabase db;
    h3::game::HeroConstants constants;
    bool ok = false;

    explicit HeroTablesStand(MapStand& st) {
        const bool eng = ref::CurrentBuild() != ref::Build::Rus;  // an English build (GOG or ENG HD)
        if (!exe.Open(ref::ExePath())) return;
        if (!h3::game::LoadEarlySetupData(st.rc, exe, ref::ExeFor<h3::game::ExeLayout>(), db, false))
            return;
        if (!h3::game::LoadHeroConstants(exe, ref::ExeFor<h3::game::HeroExeData>(), constants))
            return;
        ref::CallCdecl<void>(a::kArtMasksCtor);
        ref::CallCdecl<void>(a::kArtCombosCtor);
        for (ref::Addr init : {pf::kInitCreatures, pf::kInitArtifacts, pf::kInitSpells, pf::kInitHeroes, pf::kInitClasses,
                               pf::kInitSpecs, pf::kInitBallistics, pf::kInitBuildingCosts})
            if (ref::CallFast<uint8_t>(init) != 1) return;
        ref::CallFast<void>(pf::kInitGameData);  // the town requirement masks
        if (!h3::game::LoadTownConstants(exe, ref::ExeFor<h3::game::TownExeData>(), db.buildingCosts,
                                         townConstants))
            return;
        ok = true;
    }
    h3::game::TownConstants townConstants;
    ~HeroTablesStand() { PurgeRefCache("HeroSpec.txt"); }
    h3::game::HeroTables Tables() const {
        h3::game::HeroTables t;
        t.heroes = &db.heroes;
        t.classes = &db.heroClasses;
        t.specialties = &db.heroSpecialties;
        t.creatures = &db.creatures;
        t.artifacts = &db.artifacts;
        t.artifactSlots = &db.artifactSlots;
        t.spells = &db.spells;
        t.movement = &db.movement;
        t.constants = &constants;
        return t;
    }
};

// The image's object settings (cannotEnter, exitTop) as ours.
std::vector<h3::game::ObjectTypeTraits> ImageTypes() {
    std::vector<h3::game::ObjectTypeTraits> types(h3::game::kObjectTypeCount);
    const uint8_t* settings = Ptr(At<const uint8_t>(t::kObjSettings));
    for (size_t i = 0; i < types.size(); ++i) {
        types[i].cannotEnter = settings[0x10 * i];
        types[i].exitTop = settings[0x10 * i + 1];
    }
    return types;
}

void WriteHero(uint8_t* e, const HeroState& h) {
    uint8_t buf[kHeroSize];
    std::memcpy(buf, e, kHeroSize);
    h3::game::HeroToBytes(h, buf);
    std::memcpy(e, buf, h3::game::kHeroBiographyOffset);
    const size_t after = h3::game::kHeroBiographyOffset + 16;
    std::memcpy(e + after, buf + after, kHeroSize - after);
}
HeroState ReadHero(const uint8_t* e) {
    HeroState h;
    h3::game::HeroFromBytes(e, h);
    return h;
}

adv::PathCell ReadRecord(const uint8_t* e) {
    adv::PathCell c;
    std::memcpy(&c.pos, e, 4);
    std::memcpy(&c.flags, e + 4, 4);
    std::memcpy(&c.parent, e + 8, 4);
    std::memcpy(&c.guard, e + 0xc, 4);
    std::memcpy(&c.value, e + 0x10, 4);
    std::memcpy(&c.danger, e + 0x14, 4);
    c.cost = U16(e + 0x18);
    c.order = U16(e + 0x1a);
    c.left = U16(e + 0x1c);
    return c;
}
std::string RecordText(const adv::PathCell& c) {
    return "pos " + Hex(c.pos) + " flags " + Hex(c.flags) + " parent " + Hex(c.parent) + " guard " + Hex(c.guard) +
           " value " + std::to_string(c.value) + " danger " + std::to_string(c.danger) + " cost " + std::to_string(c.cost) +
           " order " + std::to_string(c.order) + " left " + std::to_string(c.left);
}
bool SameRecord(const adv::PathCell& a, const adv::PathCell& b) {
    return ((a.pos ^ b.pos) & adv::kPointMask) == 0 && ((a.flags ^ b.flags) & kFlagsMask) == 0 &&
           ((a.parent ^ b.parent) & adv::kPointMask) == 0 && ((a.guard ^ b.guard) & adv::kPointMask) == 0 &&
           a.value == b.value && a.danger == b.danger && a.cost == b.cost && a.order == b.order && a.left == b.left;
}

// The image's searchArray against ours, with the adventure manager's flags.
std::string CompareSearch(const uint8_t* o, const adv::SearchArray& s, const uint8_t* advm, const adv::SearchFlags& f) {
    auto i32 = [&](uint32_t off) { return I32At(o + off); };
    if (o[4] != s.aiSearch || i32(8) != s.movement || i32(0xc) != s.maxLand || i32(0x10) != s.maxWater ||
        o[0x14] != s.summonBoat || o[0x15] != s.dimensionDoor || o[0x16] != s.canFly || o[0x17] != s.canWaterWalk ||
        i32(0x18) != s.waterWalkLevel || i32(0x1c) != s.flyLevel || o[0x20] != s.limitReached)
        return "fields: movement " + std::to_string(i32(8)) + "/" + std::to_string(s.movement) + " land " +
               std::to_string(i32(0xc)) + "/" + std::to_string(s.maxLand) + " sea " + std::to_string(i32(0x10)) + "/" +
               std::to_string(s.maxWater) + " ww " + std::to_string(i32(0x18)) + "/" + std::to_string(s.waterWalkLevel) +
               " fly " + std::to_string(i32(0x1c)) + "/" + std::to_string(s.flyLevel) + " limit " +
               std::to_string(o[0x20]) + "/" + std::to_string(s.limitReached);
    if (i32(0x28) != s.x0 || i32(0x2c) != s.y0 || i32(0x30) != s.x1 || i32(0x34) != s.y1) return "rectangle";
    if (I32At(advm + 0x50) != f.calculated || I32At(advm + 0x54) != f.complete)
        return "adventure manager flags " + std::to_string(I32At(advm + 0x50)) + "," + std::to_string(I32At(advm + 0x54)) +
               " / " + std::to_string(f.calculated) + "," + std::to_string(f.complete);
    const uint8_t* cells = Ptr(o + 0x24);
    if ((cells != nullptr) != s.allocated) return "cell array allocated";
    for (size_t i = 0; i < s.cells.size(); ++i) {
        const adv::PathCell t = ReadRecord(cells + kRecord * i);
        if (!SameRecord(t, s.cells[i]))
            return "record " + std::to_string(i) + ": theirs " + RecordText(t) + " ours " + RecordText(s.cells[i]);
    }
    const ImageVec open = Vec(o + 0x38, kRecord);
    if (open.count != s.open.size())
        return "open list size " + std::to_string(open.count) + "/" + std::to_string(s.open.size());
    for (size_t i = 0; i < open.count; ++i) {
        const adv::PathCell t = ReadRecord(open.At(i, kRecord));
        if (!SameRecord(t, s.open[i]))
            return "open " + std::to_string(i) + ": theirs " + RecordText(t) + " ours " + RecordText(s.open[i]);
    }
    auto indices = [&](uint32_t off, const std::vector<uint32_t>& list, const char* what) -> std::string {
        const ImageVec v = Vec(o + off, 4);
        if (v.count != list.size())
            return std::string(what) + " size " + std::to_string(v.count) + "/" + std::to_string(list.size());
        for (size_t i = 0; i < v.count; ++i) {
            const uint32_t idx = uint32_t((U32At(v.At(i, 4)) - uint32_t(uintptr_t(cells))) / kRecord);
            if (idx != list[i])
                return std::string(what) + " " + std::to_string(i) + ": " + std::to_string(idx) + "/" + std::to_string(list[i]);
        }
        return {};
    };
    if (std::string d = indices(0x48, s.path, "path"); !d.empty()) return d;
    return indices(0x58, s.fresh, "fresh");
}

// The cell fields the search changes (the hero's cell), over the whole map.
std::string CompareCells(const MapBody& m, const uint8_t* cells) {
    for (size_t i = 0; i < m.cells.size(); ++i) {
        const uint8_t* e = cells + i * kCellSize;
        const MapCell& c = m.cells[i];
        if (U32At(e) != c.setup || U16(e + 0xc) != c.flags || I32At(e + 0x1e) != c.objectType)
            return "cell " + std::to_string(i) + ": setup " + Hex(U32At(e)) + "/" + Hex(c.setup) + " flags " +
                   Hex(U16(e + 0xc)) + "/" + Hex(c.flags) + " type " + std::to_string(I32At(e + 0x1e)) + "/" +
                   std::to_string(c.objectType);
    }
    return {};
}

std::string CompareHero(const uint8_t* e, const HeroState& h) {
    const HeroState t = ReadHero(e);
    if (t.isVisible != h.isVisible || ((t.mixedPosition ^ h.mixedPosition) & adv::kPointMask) != 0 ||
        t.objectTypeUnder != h.objectTypeUnder || t.objectBelowFlag != h.objectBelowFlag ||
        t.objectBelowSetup != h.objectBelowSetup)
        return "hero: visible " + std::to_string(t.isVisible) + "/" + std::to_string(h.isVisible) + " pos " +
               Hex(t.mixedPosition) + "/" + Hex(h.mixedPosition) + " under " + std::to_string(t.objectTypeUnder) + "/" +
               std::to_string(h.objectTypeUnder) + " flag " + std::to_string(t.objectBelowFlag) + "/" +
               std::to_string(h.objectBelowFlag) + " setup " + Hex(t.objectBelowSetup) + "/" + Hex(h.objectBelowSetup);
    return {};
}

// ---- The world both sides search.

struct World {
    MapBody body;  // synthetic maps only (the test maps use LoadMapStand's)
    MapObjects objects;
    std::vector<HeroState> heroes;
    std::vector<TownState> towns;
    UndergroundGates gates;
    h3::game::HeroWorld heroWorld;
    std::vector<h3::game::ObjectTypeTraits> types;
    h3::game::HeroTables tables;
    adv::SearchWorld sw;
    adv::VisitState visits;  // what a border gate's colour past 7 reads (sw.visits, set one time in three)
    // DI-Q8-3 (sw.header / sw.scenario set in a hacked world only): mapInfo's bytes after the 8 teams (a garrison
    // owner of 8..127) and the game's bytes before the keymaster flags (a negative gate colour: artifactBanned, the
    // info flags).
    h3::map::MapHeader header;
    h3::map::ScenarioState scenario;
    std::array<uint8_t, h3::game::kArtifactCount> randomArtifacts{};
    std::vector<int32_t> danger;
    bool useDanger = false;
    adv::SearchAi ai;                       // types 4 and above (and bought boats of any type)
    std::vector<adv::QuestState> questStates;
    std::array<std::vector<int32_t>, 8> playerHeroes;  // image only: playerData +0x01 count, +0x08 heroes (the valuations)
    int32_t currentHero = -1;  // HD-A6c: the current player's current hero (sw.currentHero points here when drawn)

    void Link(MapBody* b, MapObjects* o) {
        sw.body = b;
        sw.objects = o;
        sw.heroes = &heroes;
        sw.towns = &towns;
        sw.types = &types;
        sw.tables = &tables;
        sw.heroWorld = &heroWorld;
        sw.gates = &gates;
        sw.ai = &ai;
        ai.questGuards = &o->questGuards;
        ai.quests = &o->quests;
        ai.questStates = &questStates;
    }
};

// The image's quest object (type_quest and its classes) from ours: vtable, deadline and the class's fields.
std::vector<uint8_t> QuestBlob(const h3::map::Quest& q, const adv::QuestState& st, std::vector<std::vector<uint8_t>>& keep) {
    std::vector<uint8_t> b(0x80, 0);
    Put32(b.data(), uint32_t(pf::kQuestVtables) + 0x3c * uint32_t(q.type - 1));
    b[4] = q.seerHut;
    Put32(b.data() + 0x38, uint32_t(q.textVariant));
    Put32(b.data() + 0x3c, uint32_t(q.deadline));
    auto vec = [&](uint32_t off, const std::vector<int32_t>& v) {
        keep.emplace_back(v.size() * 4 + 4, uint8_t(0));
        if (!v.empty()) std::memcpy(keep.back().data(), v.data(), v.size() * 4);
        PointVec(b.data() + off, keep.back().data(), v.size() * 4);
    };
    switch (q.type) {
    case 2: std::memcpy(b.data() + 0x40, q.primary.data(), 4); break;
    case 5: vec(0x40, q.artifacts); break;
    case 6: vec(0x40, q.creatureCounts); vec(0x50, q.creatureTypes); break;
    case 7: std::memcpy(b.data() + 0x40, q.resources.data(), 28); break;
    default: Put32(b.data() + 0x40, q.value); break;
    }
    if (q.type == 3 || q.type == 4) Put32(b.data() + 0x44, q.target);
    if (q.type == 3) Put32(b.data() + 0x48, st.defeatedBy);
    if (q.type == 4) {
        Put32(b.data() + 0x48, uint32_t(q.monster));
        Put32(b.data() + 0x4c, uint32_t(st.killer));
    }
    return b;
}

// A boat record (0x28) from ours.
void BoatToBytes(const Boat& s, uint8_t* e) {
    Put16(e, s.x);
    Put16(e + 2, s.y);
    Put16(e + 4, s.z);
    e[6] = s.obscuring;
    Put32(e + 0xC, uint32_t(s.cellObjectType));
    e[0x10] = s.cellEntrance;
    Put32(e + 0x14, s.cellSetup);
    e[0x18] = s.active;
    e[0x19] = s.index;
    e[0x1a] = s.subtype;
    e[0x1c] = s.owner;
    Put32(e + 0x20, uint32_t(s.hero));
    e[0x24] = s.unknown24;
}

// The image's boats against ours: count and the fields the type_obscuring_object constructor sets (a boat getNewBoatId
// adds has stack garbage in the others).
std::string CompareBoats(const uint8_t* g, const std::vector<Boat>& boats) {
    const ImageVec v = Vec(g + pf::kBoats, 0x28);
    if (v.count != boats.size()) return "boats " + std::to_string(v.count) + "/" + std::to_string(boats.size());
    for (size_t i = 0; i < v.count; ++i) {
        const uint8_t* e = v.At(i, 0x28);
        const Boat& b = boats[i];
        if (U16(e) != b.x || U16(e + 2) != b.y || U16(e + 4) != b.z || e[6] != b.obscuring ||
            I32At(e + 0xC) != b.cellObjectType || e[0x10] != b.cellEntrance || U32At(e + 0x14) != b.cellSetup ||
            e[0x18] != b.active)
            return "boat " + std::to_string(i);
    }
    return {};
}

// What the image holds of a world: our buffers its vectors point at, the bytes it saved.
struct ImageWorld {
    std::vector<std::unique_ptr<Saved>> saved;
    std::vector<uint8_t> cells, objects, templates, boats, garrisons, towns, mines, vision, adv, gatePos, gateExits;
    std::vector<std::vector<uint8_t>> draws, lists, questBlobs, questVectors, shipyards;
    std::vector<uint8_t> guards;

    void Save(void* p, size_t n) { saved.push_back(std::make_unique<Saved>(p, n)); }

    // synthetic: the map itself (cells, objects, templates, boats, garrisons, mines, vision) comes from ours too.
    void Install(uint8_t* g, World& w, bool synthetic) {
        uint8_t* fm = g + o::kFullMap;
        const adv::SearchWorld& sw = w.sw;
        Save(At<uint8_t>(a::kMain), 4);
        Save(At<uint8_t>(a::kMapSize), 8);
        Save(At<uint8_t>(a::kTileVision), 4);
        Save(At<uint8_t>(pf::kAdvManager), 4);
        Save(At<uint8_t>(pf::kCurrentPlayer), 4);
        Save(At<uint8_t>(pf::kPlayerBit), 1);
        Save(g + pf::kHeroes, kHeroCount * kHeroSize);
        Save(g + pf::kTowns, 16);
        Save(g + pf::kPlayers, 8 * pf::kPlayerSize);
        Save(g + pf::kTeams, 8);
        Save(g + pf::kHeroOwner, kHeroCount);
        Save(g + pf::kKeymasters, 8);
        Save(g + 0x4e36c, 16);  // the cartographer masks and flags, the padding around the sign vector's allocator byte
        Save(g + pf::kTwoWay, 17 * 16);
        Save(g + pf::kGatePositions, 32);
        Save(g + pf::kMapKind, 4);
        Save(g + pf::kDifficulty, 1);
        Save(At<uint8_t>(pf::kPlayerId), 4);
        Save(g + pf::kDate, 6);
        Save(g + pf::kTutorial, 1);
        Save(fm + pf::kQuestGuards, 16);
        MapStand::Use(g);
        At<int32_t>(a::kMapSize)[0] = sw.mapWidth;
        At<int32_t>(a::kMapSize)[1] = sw.mapHeight;
        if (synthetic) {
            Save(fm, a::kFullMapSize);
            Save(g + pf::kGarrisons, 16);
            Save(g + pf::kBoats, 16);
            Save(g + pf::kMines, 16);
            const MapBody& m = *sw.body;
            cells.assign(m.cells.size() * kCellSize + 4, 0);
            draws.assign(m.cells.size(), {});
            for (size_t i = 0; i < m.cells.size(); ++i) {
                const MapCell& c = m.cells[i];
                uint8_t* e = cells.data() + i * kCellSize;
                Put32(e, c.setup);
                e[4] = c.terrain;
                e[5] = c.terrainSprite;
                e[6] = c.river;
                e[7] = c.riverSprite;
                e[8] = c.road;
                e[9] = c.roadSprite;
                Put16(e + 0xC, c.flags);
                for (const ObjectDraw& d : c.draws) {
                    draws[i].push_back(uint8_t(d.object));
                    draws[i].push_back(uint8_t(d.object >> 8));
                    draws[i].push_back(d.tile);
                    draws[i].push_back(d.layer);
                }
                PointVec(e + 0xE, draws[i].data(), draws[i].size());
                Put32(e + 0x1E, uint32_t(c.objectType));
                Put16(e + 0x22, uint16_t(c.objectSubtype));
                Put16(e + 0x24, c.drawnObject);
            }
            Put32(fm + 0xD0, uint32_t(uintptr_t(cells.data())));
            Put32(fm + 0xD4, uint32_t(m.size));
            fm[0xD8] = m.underground;
            const MapObjects& s = w.objects;
            objects.assign(s.objects.size() * 12 + 4, 0);
            for (size_t i = 0; i < s.objects.size(); ++i) std::memcpy(objects.data() + i * 12 + 8, &s.objects[i].templateIndex, 2);
            templates.assign(s.templates.size() * 0x44 + 4, 0);
            for (size_t i = 0; i < s.templates.size(); ++i) Put32(templates.data() + i * 0x44 + 0x38, uint32_t(s.templates[i].type));
            PointVec(fm + 0x00, templates.data(), s.templates.size() * 0x44);
            PointVec(fm + 0x10, objects.data(), s.objects.size() * 12);
            // The boats in the image's heap: getNewBoatId may grow the vector (and free the old buffer).
            uint8_t* boatBuffer = nullptr;
            if (!s.boats.empty()) {
                boatBuffer = static_cast<uint8_t*>(ref::CallCdecl<void*>(o::kNew, unsigned(s.boats.size() * 0x28)));
                std::memset(boatBuffer, 0, s.boats.size() * 0x28);
                for (size_t i = 0; i < s.boats.size(); ++i) BoatToBytes(s.boats[i], boatBuffer + i * 0x28);
            }
            PointVec(g + pf::kBoats, boatBuffer, s.boats.size() * 0x28);
            // The quest guards and their quests.
            questBlobs.clear();
            questBlobs.reserve(s.quests.size());
            for (size_t i = 0; i < s.quests.size(); ++i)
                questBlobs.push_back(QuestBlob(s.quests[i], i < w.questStates.size() ? w.questStates[i] : adv::QuestState{},
                                               questVectors));
            guards.assign(s.questGuards.size() * 5 + 4, 0);
            for (size_t i = 0; i < s.questGuards.size(); ++i) {
                const int32_t q = s.questGuards[i].quest;
                Put32(guards.data() + 5 * i, q < 0 ? 0 : uint32_t(uintptr_t(questBlobs[size_t(q)].data())));
                guards[5 * i + 4] = s.questGuards[i].visited;
            }
            PointVec(fm + pf::kQuestGuards, guards.data(), s.questGuards.size() * 5);
            garrisons.assign(s.garrisons.size() * 0x40 + 4, 0);
            for (size_t i = 0; i < s.garrisons.size(); ++i) {
                garrisons[i * 0x40] = s.garrisons[i].owner;
                std::memcpy(&garrisons[i * 0x40 + 4], s.garrisons[i].army.types, 28);
                std::memcpy(&garrisons[i * 0x40 + 0x20], s.garrisons[i].army.counts, 28);
                garrisons[i * 0x40 + 0x3c] = s.garrisons[i].removable;
            }
            PointVec(g + pf::kGarrisons, garrisons.data(), s.garrisons.size() * 0x40);
            mines.assign(s.mines.size() * 0x40 + 4, 0);
            for (size_t i = 0; i < s.mines.size(); ++i) {
                mines[i * 0x40] = s.mines[i].owner;
                mines[i * 0x40 + 1] = s.mines[i].type;
            }
            PointVec(g + pf::kMines, mines.data(), s.mines.size() * 0x40);
            vision = m.tileVision;
            vision.resize(vision.size() + 4);
            *At<uint32_t>(a::kTileVision) = uint32_t(uintptr_t(vision.data()));
        }
        std::memcpy(g + pf::kTeams, sw.teams.data(), 8);
        if (sw.scenario && sw.visits) {  // DI-Q8-3: artifactBanned and the info flags (gate colours -1..-176)
            Save(g + 0x4e2b4, 144 + 32);
            std::memcpy(g + 0x4e2b4, sw.scenario->artifactBanned.data(), 144);
            std::memcpy(g + 0x4e344, sw.visits->infoFlags.data(), 32);
        }
        std::memcpy(g + pf::kHeroOwner, sw.heroOwner.data(), kHeroCount);
        adv.assign(pf::kAdvSize, 0);
        Put32(adv.data() + 0x5c, uint32_t(uintptr_t(fm)));
        *At<uint32_t>(pf::kAdvManager) = uint32_t(uintptr_t(adv.data()));
        for (int i = 0; i < kHeroCount; ++i) WriteHero(g + pf::kHeroes + size_t(i) * kHeroSize, w.heroes[size_t(i)]);
        towns.assign(w.towns.size() * pf::kTownSize + 4, 0);
        for (size_t i = 0; i < w.towns.size(); ++i) h3::game::TownToBytes(w.towns[i], towns.data() + i * pf::kTownSize);
        PointVec(g + pf::kTowns, towns.data(), w.towns.size() * pf::kTownSize);
        for (size_t p = 0; p < 8; ++p) {
            uint8_t* e = g + pf::kPlayers + p * pf::kPlayerSize;
            const adv::SearchWorld::Player& pl = sw.players[p];
            e[0x3e] = uint8_t(pl.townCount);
            std::memcpy(e + 0x40, pl.towns.data(), 48);
            e[0xe2] = pl.isHuman;
            Put32(e + 0x34, uint32_t(w.heroWorld.players[p].aiType));
        }
        std::memcpy(g + pf::kKeymasters, sw.keymasters.data(), 8);
        std::memcpy(g + 0x4e36c, w.visits.cartographerMasks.data(), 6);
        std::memcpy(g + 0x4e372, w.visits.cartographers.data(), 3);
        std::memcpy(g + 0x4e375, w.visits.padding4e375.data(), 3);
        std::memcpy(g + 0x4e379, w.visits.paddingSigns.data(), 3);
        lists.assign(17, {});
        for (size_t k = 0; k < 17; ++k) {
            const std::vector<uint32_t>& l = k < 8 ? sw.twoWay[k] : k < 16 ? sw.oneWayExits[k - 8] : sw.whirlpools;
            lists[k].assign(l.size() * 4 + 4, 0);
            if (!l.empty()) std::memcpy(lists[k].data(), l.data(), l.size() * 4);
            PointVec(g + pf::kTwoWay + 16 * k, lists[k].data(), l.size() * 4);
        }
        gatePos.assign(w.gates.positions.size() * 4 + 4, 0);
        gateExits.assign(w.gates.exits.size() * 4 + 4, 0);
        if (!w.gates.positions.empty()) std::memcpy(gatePos.data(), w.gates.positions.data(), w.gates.positions.size() * 4);
        if (!w.gates.exits.empty()) std::memcpy(gateExits.data(), w.gates.exits.data(), w.gates.exits.size() * 4);
        PointVec(g + pf::kGatePositions, gatePos.data(), w.gates.positions.size() * 4);
        PointVec(g + pf::kGateExits, gateExits.data(), w.gates.exits.size() * 4);
        Put32(g + pf::kMapKind, uint32_t(w.heroWorld.mapKind));
        g[pf::kDifficulty] = uint8_t(w.heroWorld.difficulty);
        *At<uint32_t>(pf::kCurrentPlayer) = uint32_t(uintptr_t(g + pf::kPlayers + size_t(sw.currentPlayer) * pf::kPlayerSize));
        if (synthetic) {  // HD-A6c: playerData +4, the current hero (SoD_SP's HeroFusion skip 0x4b25b2 reads it); -1: none
            for (size_t p = 0; p < 8; ++p) Put32(g + pf::kPlayers + p * pf::kPlayerSize + 4, 0xffffffffu);
            if (sw.currentHero)
                Put32(g + pf::kPlayers + size_t(sw.currentPlayer) * pf::kPlayerSize + 4, uint32_t(*sw.currentHero));
        }
        *At<uint8_t>(pf::kPlayerBit) = sw.playerBit;
        // What the AI's searches read.
        const adv::SearchAi& ai = w.ai;
        *At<int32_t>(pf::kPlayerId) = ai.playerId;
        Put16(g + pf::kDate, ai.date.day);
        Put16(g + pf::kDate + 2, ai.date.week);
        Put16(g + pf::kDate + 4, ai.date.month);
        g[pf::kTutorial] = ai.inTutorial;
        shipyards.assign(8, {});
        for (size_t p = 0; p < 8; ++p) {
            uint8_t* e = g + pf::kPlayers + p * pf::kPlayerSize;
            const adv::AiPlayer& a = ai.players[p];
            std::memcpy(e + pf::kPlayerResources, a.resources.data(), 28);
            std::memcpy(e + pf::kPlayerResourceValues, a.resourceValue.data(), 56);
            shipyards[p].assign(a.shipyards.size() * 4 + 4, 0);
            if (!a.shipyards.empty()) std::memcpy(shipyards[p].data(), a.shipyards.data(), a.shipyards.size() * 4);
            PointVec(e + pf::kPlayerShipyards, shipyards[p].data(), a.shipyards.size() * 4);
            e[1] = uint8_t(w.playerHeroes[p].size());
            for (size_t k = 0; k < w.playerHeroes[p].size(); ++k) Put32(e + 8 + 4 * k, uint32_t(w.playerHeroes[p][k]));
        }
    }

    // The towns' visitors against ours.
    std::string CompareTowns(const World& w) const {
        for (size_t i = 0; i < w.towns.size(); ++i)
            if (I32At(towns.data() + i * pf::kTownSize + 0x10) != w.towns[i].visitingHero)
                return "town " + std::to_string(i) + " visitor";
        return {};
    }
};

// The HeroWorld getMobility reads, from the world's towns, mines and players.
void FillHeroWorld(World& w, std::mt19937& r) {
    h3::game::HeroWorld& hw = w.heroWorld;
    hw.rus = ref::CurrentBuild() == ref::Build::Rus;
    hw.difficulty = int8_t(r() % 5);
    for (size_t p = 0; p < 8; ++p) {
        hw.players[p].isHuman = w.sw.players[p].isHuman;
        hw.players[p].aiType = int32_t(r() % 4);
    }
    hw.mines.clear();
    for (const Mine& m : w.objects.mines) hw.mines.push_back({int8_t(m.owner), int8_t(m.type)});
    hw.towns.clear();
    for (const TownState& t : w.towns) {
        h3::game::HeroWorld::Town ht;
        ht.type = t.type;
        std::memcpy(ht.built, &t.built, 8);
        hw.towns.push_back(ht);
    }
}

// Random players, teams, keymasters and the current player.
void RandomPlayers(World& w, std::mt19937& r) {
    adv::SearchWorld& sw = w.sw;
    for (size_t p = 0; p < 8; ++p) {
        adv::SearchWorld::Player& pl = sw.players[p];
        pl.isHuman = uint8_t(r() % 2);
        pl.townCount = int8_t(w.towns.empty() ? 0 : r() % 5);
        pl.towns.fill(-1);
        for (int k = 0; k < pl.townCount; ++k)
            pl.towns[size_t(k)] = int8_t(r() % 12 == 0 ? -1 : int(r() % w.towns.size()));
        if (r() % 25 == 0) pl.townCount = 0;
    }
    for (int8_t& t : sw.teams) t = int8_t(r() % 4);
    for (uint8_t& k : sw.keymasters) k = uint8_t(r());
    // The bytes after borderTentVisitFlags that a gate's colour 8..23 reads (KeymasterBytePtr).
    for (uint16_t& m : w.visits.cartographerMasks) m = uint16_t(r());
    for (uint8_t& b : w.visits.cartographers) b = uint8_t(r());
    for (uint8_t& b : w.visits.padding4e375) b = uint8_t(r() % 2 ? 0 : r());
    for (uint8_t& b : w.visits.paddingSigns) b = uint8_t(r() % 2 ? 0 : r());
    w.visits.keymasters = sw.keymasters;
    sw.visits = r() % 3 == 0 ? &w.visits : nullptr;
    sw.currentPlayer = int32_t(r() % 8);
    sw.playerBit = uint8_t(r() % 10 == 0 ? r() : 1u << sw.currentPlayer);
}

// A random creature that may stand in an army: 0..144 with a speed (not the unused slots 122, 124, 126, 128).
int32_t RealCreature(const std::vector<h3::game::CreatureInfo>& creatures, std::mt19937& r) {
    for (;;) {
        const int32_t t = int32_t(r() % 145);
        if (size_t(t) < creatures.size() && creatures[size_t(t)].speed > 0) return t;
    }
}

// A random quest of type 1..9 (fields in range of what a hero and player may have).
h3::map::Quest RandomQuest(std::mt19937& r) {
    h3::map::Quest q;
    q.type = int32_t(1 + r() % 9);
    q.deadline = r() % 3 ? -1 : int32_t(r() % 200);
    q.textVariant = int32_t(r() % 3);
    switch (q.type) {
    case 1: q.value = r() % 30; break;
    case 2: for (uint8_t& p : q.primary) p = uint8_t(r() % 6 == 0 ? r() : r() % 12); break;
    case 3: q.value = r() % 156; q.target = r() % 156; break;
    case 4: q.value = r(); q.target = r(); q.monster = int32_t(r() % 150); break;
    case 5: for (int k = int(1 + r() % 3); k > 0; --k) q.artifacts.push_back(int32_t(r() % 144)); if (r() % 10 == 0) q.artifacts.clear(); break;
    case 6:
        for (int k = int(r() % 4); k > 0; --k) {
            q.creatureTypes.push_back(int32_t(r() % 150));
            q.creatureCounts.push_back(int32_t(r() % 50));
        }
        break;
    case 7: for (int32_t& v : q.resources) v = int32_t(r() % 4 == 0 ? 0 : r() % 30000); break;
    case 8: q.value = r() % 4 ? r() % 156 : 0xffffffffu; break;
    case 9: q.value = r() % 9; break;
    }
    return q;
}

// The AI's inputs, random: the players' resources, resource values and shipyards, the current player's number, the date,
// the tutorial flag; for a synthetic world (body given) also the boats' positions and owners, the towns' boat cells,
// cells with boats to buy, the quest guards of the quest guard cells and the armies of garrisons and heroes.
void RandomAi(World& w, std::mt19937& r, MapBody* body) {
    adv::SearchAi& ai = w.ai;
    const int32_t size = w.sw.mapWidth;
    auto randomPoint = [&](int levels) {
        return adv::MakePoint(int32_t(r() % size), int32_t(r() % size), int32_t(r() % levels)) | (r() % 4 == 0 ? (r() & 0xc000fc00u) : 0);
    };
    const int levels = body ? body->underground + 1 : w.sw.body->underground + 1;
    for (adv::AiPlayer& p : ai.players) {
        for (int32_t& v : p.resources) v = int32_t(r() % 5 == 0 ? r() % 100 : r() % 40000);
        for (double& v : p.resourceValue) v = r() % 6 == 0 ? double(r() % 5) : double(r() % 100000) / 64.0;
        p.shipyards.clear();
        for (int k = int(r() % 4); k > 0; --k) p.shipyards.push_back(randomPoint(levels));
    }
    for (adv::SearchWorld::Player& p : w.sw.players)  // the valuations read every town of a player: none is -1
        for (int k = 0; k < p.townCount && k < 48; ++k)
            if (p.towns[size_t(k)] < 0) p.towns[size_t(k)] = int8_t(w.towns.empty() ? 0 : r() % w.towns.size());
    for (adv::SearchWorld::Player& p : w.sw.players)
        if (w.towns.empty()) p.townCount = 0;
    for (std::vector<int32_t>& v : w.playerHeroes) {
        v.clear();
        for (int k = int(r() % 4); k > 0; --k) v.push_back(int32_t(r() % kHeroCount));
    }
    ai.playerId = r() % 8 == 0 ? int32_t(r() % 10) - 1 : w.sw.currentPlayer;
    ai.date.day = uint16_t(1 + r() % 7);
    ai.date.week = uint16_t(1 + r() % 4);
    ai.date.month = uint16_t(1 + r() % 8);
    ai.inTutorial = uint8_t(r() % 10 == 0);
    for (TownState& t : w.towns) {
        t.boatX = uint8_t(r() % 3 == 0 ? 0xff : r() % size);
        t.boatY = uint8_t(r() % size);
        t.builtThisTurn = uint8_t(r() % 8 == 0);
        t.buildable = r() % 6 ? ~uint64_t(0) : (uint64_t(r()) << 32 | r());
        if (r() % 3) t.builtIncluded |= (uint64_t(r()) << 32 | r()) & 0x3fffffffffffull;
    }
    if (!body) return;
    const bool full = r() % 8 == 0;  // near getNewBoatId's limit of 64 boats, all active
    if (full)
        while (w.objects.boats.size() < 62 + r() % 3) w.objects.boats.push_back(Boat{});
    for (Boat& b : w.objects.boats) {
        b.x = uint16_t(r() % size);
        b.y = uint16_t(r() % size);
        b.z = uint16_t(r() % levels);
        b.active = uint8_t(r() % 4 != 0 || full);
        b.owner = uint8_t(r() % 3 == 0 ? 0xff : r() % 8);
        b.hero = r() % 4 == 0 ? int32_t(r() % kHeroCount) : -1;
        b.unknown24 = uint8_t(r() % 6 == 0);
        b.cellSetup = r();
    }
    // Boats to buy next to water, shipyard cells naming a boat cell.
    for (size_t i = 0; i < body->cells.size(); ++i) {
        MapCell& c = body->cells[i];
        if (c.terrain == 8 && r() % 12 == 0) c.flags |= 0x800;
    }
    for (adv::AiPlayer& p : ai.players)
        for (const uint32_t s : p.shipyards)
            if (r() % 2) {
                MapCell& c = body->cells[size_t((adv::PointZ(s) * size + adv::PointY(s)) * size + adv::PointX(s))];
                if (c.objectType != 0 && c.objectType != 0x57) continue;  // keep the other objects' data valid
                c.setup = (c.setup & 0xff0000ffu) | uint32_t(r() % size) << 8 | uint32_t(r() % size) << 16;
            }
    // Quest guards.
    MapObjects& s = w.objects;
    s.quests.clear();
    s.questGuards.clear();
    w.questStates.clear();
    for (size_t i = 0; i < body->cells.size(); ++i) {
        MapCell& c = body->cells[i];
        if (c.objectType != 0xd7) continue;
        if (r() % 3) c.flags |= 0x1000;
        QuestGuard g;
        if (r() % 8) {
            g.quest = int32_t(s.quests.size());
            s.quests.push_back(RandomQuest(r));
            adv::QuestState st;
            st.defeatedBy = r() % 2 ? r() : 0;
            st.killer = int32_t(r() % 10) - 1;
            w.questStates.push_back(st);
        }
        g.visited = uint8_t(r() % 3 == 0 ? 0xff : r());
        c.setup = uint32_t(s.questGuards.size());
        s.questGuards.push_back(g);
    }
    // Armies of garrisons and heroes (the AI values them).
    auto army = [&](int32_t* types, int32_t* counts) {
        for (int k = 0; k < 7; ++k) {
            types[k] = r() % 3 == 0 ? -1 : RealCreature(*w.tables.creatures, r);
            counts[k] = int32_t(1 + r() % (r() % 4 == 0 ? 500 : 20));
        }
    };
    for (MapCell& c : body->cells)  // monster counts (setup bits 0..11) of every size
        if (c.objectType == 0x36) c.setup = (c.setup & ~0xfffu) | (r() % 3 == 0 ? r() % 4096 : 1 + r() % 60);
    for (Garrison& g : s.garrisons) army(g.army.types, g.army.counts);
    for (HeroState& h : w.heroes) {
        army(h.armyTypes, h.armyCounts);
        h.aiAggressiveness = float(75 + r() % 51) / 100.0f;
    }
}

// The towns of town entrance cells (by their data), with random owners, factions, castle gates and visitors.
void TownsFromCells(World& w, const MapBody& m, std::mt19937& r) {
    w.towns.clear();
    for (int32_t z = 0; z <= int32_t(m.underground); ++z)
        for (int32_t y = 0; y < m.size; ++y)
            for (int32_t x = 0; x < m.size; ++x) {
                const MapCell& c = m.cells[size_t((z * m.size + y) * m.size + x)];
                if (c.objectType != 0x62 || !(c.flags & 0x1000) || c.setup >= 48) continue;
                if (w.towns.size() <= c.setup) w.towns.resize(c.setup + 1);
                TownState& t = w.towns[c.setup];
                t.number = uint8_t(c.setup);
                t.x = uint8_t(x);
                t.y = uint8_t(y);
                t.z = uint8_t(z);
            }
    for (size_t i = 0; i < w.towns.size(); ++i) {
        TownState& t = w.towns[i];
        t.number = uint8_t(i);
        t.owner = int8_t(r() % 4 == 0 ? -1 : int(r() % 8));
        t.type = uint8_t(r() % 2 ? 3 : r() % 9);
        if (r() % 2) t.builtIncluded |= uint64_t(1) << 22;
        t.built = t.builtIncluded;
        t.visitingHero = r() % 4 == 0 ? int32_t(r() % kHeroCount) : -1;
    }
}

// Monolith and whirlpool lists from the cells (entrances of 44/45/111 by subtype), with a random extra position now and
// then; the subterranean gates (entrances of 103) paired at random.
// The gates' cells get their index as data (as randomizeEvents does), on both sides (imageCells: the image's cells, or
// NULL when they are ours).
void TeleportsFromCells(World& w, MapBody& m, std::mt19937& r, uint8_t* imageCells) {
    adv::SearchWorld& sw = w.sw;
    for (auto& l : sw.oneWayExits) l.clear();
    for (auto& l : sw.twoWay) l.clear();
    sw.whirlpools.clear();
    w.gates = UndergroundGates{};
    for (int32_t z = 0; z <= int32_t(m.underground); ++z)
        for (int32_t y = 0; y < m.size; ++y)
            for (int32_t x = 0; x < m.size; ++x) {
                const size_t ci = size_t((z * m.size + y) * m.size + x);
                MapCell& c = m.cells[ci];
                if (!(c.flags & 0x1000)) continue;
                const uint32_t p = adv::MakePoint(x, y, z) | (r() % 4 == 0 ? (r() & 0xc000fc00u) : 0);
                const int16_t sub = c.objectSubtype;
                if (c.objectType == 0x2c && sub >= 0 && sub < 8) sw.oneWayExits[size_t(sub)].push_back(p);
                if (c.objectType == 0x2d && sub >= 0 && sub < 8) sw.twoWay[size_t(sub)].push_back(p);
                if (c.objectType == 0x6f) sw.whirlpools.push_back(p);
                if (c.objectType == 0x67) {
                    if (r() % 12) {
                        c.setup = uint32_t(w.gates.positions.size());
                        if (imageCells) Put32(imageCells + ci * kCellSize, c.setup);
                    }
                    w.gates.positions.push_back(p);
                    w.gates.exits.push_back(-1);
                }
            }
    const int32_t n = int32_t(w.gates.positions.size());
    for (int32_t i = 0; i < n; ++i)
        if (r() % 3) w.gates.exits[size_t(i)] = int32_t(r() % n);
    if (r() % 4 == 0 && m.size > 0) {
        const uint32_t extra = adv::MakePoint(int32_t(r() % m.size), int32_t(r() % m.size), int32_t(r() % (m.underground + 1)));
        (r() % 2 ? sw.twoWay[r() % 8] : sw.whirlpools).push_back(extra);
    }
}

// ---- Random small worlds.

int g_gatesPastSeven = 0;  // border guards and gates of colours 8..23 drawn (Diff_Pathfinder_Synthetic's printout)
int g_hackedWorlds = 0, g_gatesNegative = 0;  // DI-Q8-3: hacked worlds, gates of a negative colour in them
int g_fusionSeeds = 0;  // HD-A6c: worlds whose searching hero flies from a Border Gate's entrance
int g_fusionCurrent = 0;  // HD-A6c: worlds with a current hero in a boat and heroes out of a boat on water
int32_t PickType(std::mt19937& r) {
    static const int32_t kTypes[] = {0, 0, 0, 0, 0, 0, 0, 0, 3, 3, 8, 0x21, 0x22, 0x36, 0x36, 0x50, 0x55, 0x62,
                                     0xd4, 9, 0x2b, 0x2c, 0x2d, 0x67, 0x6f, 0xd7, 0x15, 5, 54, 101, 12};
    return r() % 12 == 0 ? int32_t(r() % 232) : kTypes[r() % std::size(kTypes)];
}

void RandomWorld(World& w, std::mt19937& r, const std::vector<HeroState>& defaults, bool forceClean = false) {
    // A tenth of the worlds is large and open (the open list then grows past its 500 records).
    const bool open = r() % 10 == 0;
    const int32_t size = open ? int32_t(60 + r() % 50) : int32_t(5 + r() % 30);
    const uint8_t underground = uint8_t(r() % 3 == 0);
    w.objects = MapObjects{};
    MapObjects& s = w.objects;
    const size_t nt = 1 + r() % 12, no = 1 + r() % 24;
    static const int32_t kSpecial[] = {0x15, 0x2E, 0xDE, 0xDF, 0xE0, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7};
    for (size_t i = 0; i < nt; ++i) {
        ObjectTemplate t;
        t.type = r() % 3 == 0 ? kSpecial[r() % std::size(kSpecial)] : int32_t(r() % 232);
        s.templates.push_back(t);
    }
    for (size_t i = 0; i < no; ++i) {
        MapObject ob;
        ob.templateIndex = uint16_t(r() % nt);
        s.objects.push_back(ob);
    }
    for (size_t i = r() % 6; i > 0; --i) {
        Boat b;
        b.obscuring = uint8_t(r() % 2);
        b.cellObjectType = PickType(r);
        b.cellEntrance = uint8_t(r() % 2);
        s.boats.push_back(b);
    }
    for (size_t i = 1 + r() % 4; i > 0; --i) {
        Garrison g;
        g.owner = uint8_t(r() % 3 == 0 ? 0xff : r() % 8);
        s.garrisons.push_back(g);
    }
    for (size_t i = r() % 4; i > 0; --i) {
        Mine m;
        m.owner = uint8_t(r() % 9);
        m.type = uint8_t(r() % 2 ? 100 : r() % 8);
        s.mines.push_back(m);
    }
    w.heroes = defaults;
    for (size_t i = 0; i < w.heroes.size(); ++i) {
        HeroState& h = w.heroes[i];
        h.id = int32_t(i);
        h.isVisible = uint8_t(r() % 2);
        h.objectTypeUnder = PickType(r);
        h.objectBelowFlag = uint8_t(r() % 2);
        h.owner = int8_t(r() % 4 == 0 ? -1 : int(r() % 8));
    }
    MapBody& m = w.body;
    m = MapBody{};
    m.size = size;
    m.underground = underground;
    const size_t n = size_t(size) * size_t(size) * (underground ? 2 : 1);
    m.cells.resize(n);
    m.tileVision.assign(2 * n, 0);
    const uint8_t seen = uint8_t(r() % 4 == 0 ? r() : 0xff);
    const uint32_t townCount = 1 + r() % 4;
    // Most worlds are clean (valid references and terrains); the others have what the original reads past its arrays
    // now and then. The share of water and of objects varies.
    const bool clean = r() % 5 != 0 || forceClean;
    const uint32_t water = r() % 40, density = open ? 40 : 2 + r() % 10, entrances = open ? 400 : 15 + r() % 40,
                   blocked = open ? 400 : 10 + r() % 40;
    for (size_t i = 0; i < n; ++i) {
        MapCell& c = m.cells[i];
        const uint32_t t = r() % 100;
        c.terrain = uint8_t(t < water ? 8 : t < water + 3 ? 9 : !clean && r() % 50 == 0 ? r() % 16 : r() % 8);
        c.road = uint8_t(r() % 6 == 0 ? 1 + r() % 3 : 0);
        c.flags = uint16_t((r() & 0xbf) | (r() % 10 ? 0x40 : 0));
        if (r() % blocked == 0) c.flags |= 0x100;
        if (r() % entrances == 0) c.flags |= 0x1000;
        if (r() % 6 == 0) c.flags |= 0x200;
        if (!clean && r() % 150 == 0) c.flags |= 0x800;
        c.objectType = r() % density == 0 ? PickType(r) : (c.flags & 0x200) && c.terrain != 8 ? 3 : 0;
        if (c.objectType == 0x62 || c.objectType == 0x22 || c.objectType == 0x67 || c.objectType == 0x2d ||
            c.objectType == 0x2c || c.objectType == 0x6f || c.objectType == 0x36 || c.objectType == 8 || c.objectType == 0x21)
            if (r() % 3) c.flags |= 0x1000;
        c.objectSubtype = int16_t(!clean && r() % 20 == 0 ? int(r() % 30) - 5 : int(r() % 8));
        // Border guards and gates of colours past 7 (extended editors: Astralium's gates of colour 22) read the bytes
        // after borderTentVisitFlags (with sw.visits set: compared; colour 20 and past 23 refused).
        if ((c.objectType == 0xd4 || c.objectType == 9) && !clean && r() % 3 == 0) {
            c.objectSubtype = int16_t(8 + r() % 16);
            ++g_gatesPastSeven;
        }
        c.setup = r() % 2 ? r() : r() % 8;
        if (c.objectType == 0x22) c.setup = !clean && r() % 30 == 0 ? r() : r() % kHeroCount;
        if (c.objectType == 8) {
            if (s.boats.empty() && clean) c.objectType = 0;
            c.setup = !s.boats.empty() && (clean || r() % 30) ? uint32_t(r() % s.boats.size()) : r() % 9;
        }
        if (c.objectType == 0x21) c.setup = clean || r() % 30 ? uint32_t(r() % s.garrisons.size()) : r() % 9;
        if (c.objectType == 0x62) c.setup = r() % townCount;
        for (size_t k = r() % 3; k > 0; --k)
            c.draws.push_back({uint16_t(r() % no), uint8_t(r() % 48), uint8_t(r() % 8)});
        m.tileVision[2 * i] = uint8_t(!open && r() % 10 == 0 ? r() : seen);
        m.tileVision[2 * i + 1] = uint8_t(r() % 12 == 0 ? 1 : 0);
    }
    // Monster zones: the cells around monsters.
    for (int32_t z = 0; z <= int32_t(underground); ++z)
        for (int32_t y = 0; y < size; ++y)
            for (int32_t x = 0; x < size; ++x) {
                const MapCell& c = m.cells[size_t((z * size + y) * size + x)];
                if (c.objectType != 0x36 || !(c.flags & 0x1000)) continue;
                for (int32_t dy = -1; dy <= 1; ++dy)
                    for (int32_t dx = -1; dx <= 1; ++dx) {
                        const int32_t nx = x + dx, ny = y + dy;
                        if (nx < 0 || ny < 0 || nx >= size || ny >= size) continue;
                        if (r() % 6) m.tileVision[2 * size_t((z * size + ny) * size + nx) + 1] |= 1;
                    }
            }
    w.sw = adv::SearchWorld{};
    w.sw.mapWidth = w.sw.mapHeight = size;
    for (size_t i = 0; i < size_t(kHeroCount); ++i) w.sw.heroOwner[i] = int8_t(r() % 3 == 0 ? -1 : int(r() % 8));
    TownsFromCells(w, m, r);
    if (w.towns.empty() && r() % 2) w.towns.resize(1 + r() % 3);
    RandomPlayers(w, r);
    if (r() % 4 == 0 && !w.towns.empty()) {  // Infernos with castle gates of one player
        const int8_t owner = int8_t(r() % 8);
        adv::SearchWorld::Player& pl = w.sw.players[size_t(owner)];
        pl.townCount = int8_t(w.towns.size() < 48 ? w.towns.size() : 48);
        for (size_t i = 0; i < size_t(pl.townCount); ++i) {
            TownState& t = w.towns[i];
            pl.towns[i] = int8_t(i);
            t.owner = owner;
            t.type = 3;
            if (r() % 5) t.builtIncluded |= uint64_t(1) << 22;
            if (r() % 3) t.visitingHero = -1;
        }
    }
    TeleportsFromCells(w, m, r, nullptr);
    for (const uint32_t p : w.gates.positions)  // a hero standing on the gate
        if (r() % 4 == 0) {
            MapCell& c = m.cells[size_t((adv::PointZ(p) * size + adv::PointY(p)) * size + adv::PointX(p))];
            c.objectType = 0x22;
            c.setup = r() % kHeroCount;
        }
    w.heroWorld.mapKind = int32_t(r() % 3);
    FillHeroWorld(w, r);
    w.Link(&w.body, &w.objects);
}

// A hero for the search: id = index, a position on the map, random skills, artifacts, army and movement powers.
// A skill or spell mastery for the generators: mostly 0..3, one in six a value only a hacked map or save holds (the
// cost tables are indexed with it unchecked). One draw, as r() % 4 took before (combat_stand::SchoolLevel).
int8_t HackedLevel(std::mt19937& r) {
    static constexpr int8_t kHacked[] = {4, 5, 7, 22, 100, 127, -1, -128};
    const uint32_t v = uint32_t(r());
    if ((v / 4) % 6 == 0) return kHacked[(v / 24) % 8];
    return int8_t(v % 4);
}

void RandomHero(HeroState& h, int index, int32_t x, int32_t y, int32_t z, bool boat, std::mt19937& r) {
    h.id = index;
    h.x = int16_t(x);
    h.y = int16_t(y);
    h.z = int16_t(z);
    h.isVisible = 0;
    h.owner = int8_t(r() % 6 == 0 ? -1 : int(r() % 8));
    for (int8_t& sk : h.secSkill) sk = 0;
    h.secSkill[0] = HackedLevel(r);  // Pathfinding (one in six past expert: the cost windows)
    h.secSkill[2] = int8_t(r() % 4);  // Logistics
    h.secSkill[5] = HackedLevel(r);  // Navigation (past expert: SeaMovement)
    h.flags = (r() % 4 == 0 ? 2u : 0u) | (boat ? 0x40000u : 0u);
    h.level = int16_t(1 + r() % 30);
    h.flyPower = r() % 5 == 0 ? int32_t(HackedLevel(r)) : -1;
    h.waterwalkPower = r() % 5 == 0 ? int32_t(HackedLevel(r)) : -1;
    for (auto& a : h.bodyArtifacts) a = {-1, -1};
    static const int32_t kArts[] = {0x48, 0x5a, 98, 70, 71, 123, 129, 131};
    for (int k = int(r() % 3); k > 0; --k) h.bodyArtifacts[r() % 13] = {kArts[r() % std::size(kArts)], -1};
    for (int k = 0; k < 7; ++k) {
        h.armyTypes[k] = r() % 3 == 0 ? -1 : r() % 8 == 0 ? 0x8e : int32_t(r() % 150);
        h.armyCounts[k] = int32_t(1 + r() % 40);
    }
    h.movement = int32_t(r() % 3000);
}

// The image's searchArray: one object, re-initialized for every world (init frees and allocates the cell arrays for
// the global map size; their memory is zeroed, ours starts zeroed).
struct ImageSearch {
    uint8_t* obj = nullptr;
    ImageSearch() {
        obj = static_cast<uint8_t*>(ref::CallCdecl<void*>(o::kNew, unsigned(pf::kSearchSize)));
        std::memset(obj, 0, pf::kSearchSize);
        ref::CallThis<void*>(pf::kCtor, static_cast<void*>(obj));
    }
    void Init(const World& w) {
        ref::CallThis<void>(pf::kInit, static_cast<void*>(obj));
        const size_t n = size_t(w.sw.body->underground + 1) * size_t(w.sw.mapWidth) * size_t(w.sw.mapHeight) * 2;
        std::memset(const_cast<uint8_t*>(Ptr(obj + 0x24)), 0, n * kRecord);
        Put32(obj + 0x6c, w.useDanger ? uint32_t(uintptr_t(w.danger.data())) : 0);
    }
};

struct Counts {
    int searches = 0, resumed = 0, notReproduced = 0, paths = 0, pathCells = 0, records = 0, limitHits = 0,
        boats = 0, layer1 = 0, triggers = 0, valuations = 0, negative = 0, hopeless = 0, spells = 0, portals = 0, doors = 0, boatsAdded = 0,
        nullFaults = 0;
    int byType[7] = {};
};

enum class Run { Same, Dropped, Different };

// A random cell of layer 0 the search reached, or ~0u.
uint32_t ReachedCell(const adv::SearchArray& s, std::mt19937& r) {
    if (s.cells.empty()) return ~0u;
    for (int tries = 0; tries < 64; ++tries) {
        const adv::PathCell& c = s.cells[r() % s.cells.size()];
        if ((c.flags & 1) && (c.flags & 0x400)) return c.pos & adv::kPointMask;
    }
    return ~0u;
}

// The adventure spells a hero of the AI's searches may have: Summon Boat, Fly, Water Walk, Dimension Door, Town
// Portal, mana, the magic schools, Armageddon's Blade now and then.
void RandomAiHero(HeroState& h, const std::vector<h3::game::CreatureInfo>& creatures, std::mt19937& r) {
    for (const int spell : {0, 6, 7, 8, 9}) h.availableSpells[spell] = uint8_t(r() % 2);
    h.spellPoints = int16_t(r() % 4 == 0 ? r() % 30 : r() % 300);
    for (int k = 14; k <= 17; ++k) h.secSkill[k] = int8_t(r() % 12 == 0 ? int(r() % 8) - 2 : int(r() % 4));
    if (r() % 10 == 0) h.bodyArtifacts[r() % 13] = {128, -1};
    if (h.owner < 0 || h.owner > 7 || r() % 3 == 0) h.owner = int8_t(r() % 8);  // an AI hero has a player
    h.maxMovement = int32_t(1000 + r() % 1500);  // valueOfEnemyTown divides by it
    // Only real creatures in the army (the AI's combat estimate divides by the creatures' speed).
    for (int32_t& t : h.armyTypes)
        if (t != -1) t = RealCreature(creatures, r);
    // Mostly strong armies, so that the AI's estimates of the fights on the way vary (won, won with losses, lost).
    const uint32_t scale = r() % 4 == 0 ? 20 : r() % 2 ? 300 : 3000;
    for (int k = 0; k < 7; ++k) h.armyCounts[k] = int32_t(1 + r() % scale);
    for (int8_t& p : h.primarySkill) p = int8_t(r() % 20);
    h.level = int16_t(1 + r() % 30);
    h.aiAggressiveness = float(75 + r() % 51) / 100.0f;  // hero::initialize's range
}

// One world: the hero put on the map on both sides, then searches (new, resumed) and paths, all compared. Dropped: our
// side met what the original does with undefined behaviour (the image was not run; our state is no longer the image's).
// aiTypes: types 4..6 (the AI's own searches), else 0..3. The AI's valuations come from the image (aiValueOfEvent,
// aiGetValueOfArtifact): our search asks the image's functions while the image is in the state our search sees (the
// hero taken off its cell). Both searches start from the same CRT rand() state, which must end equal too.
Run RunWorld(uint8_t* g, World& w, ImageWorld& iw, ImageSearch& is, int heroIndex, std::mt19937& r, Counts& n, int& bad,
             const std::string& where, bool aiTypes) {
    HeroState& h = w.heroes[size_t(heroIndex)];
    uint8_t* he = g + pf::kHeroes + size_t(heroIndex) * kHeroSize;
    MapBody& m = *w.sw.body;
    const uint8_t* imageCells = Ptr(g + o::kFullMap + 0xD0);
    auto fail = [&](const std::string& what) {
        if (bad++ < 8) test::Fail(__FILE__, __LINE__, where + ": " + what);
        return Run::Different;
    };
    w.ai.valueOfEvent = [&n, &w, g](const HeroState& hh, uint32_t pos) -> std::optional<int32_t> {
        ++n.valuations;
        if (std::getenv("H3_PF_TRACE")) {
            const MapCell& c = w.sw.body->cells[size_t((adv::PointZ(pos) * w.sw.body->size + adv::PointY(pos)) * w.sw.body->size + adv::PointX(pos))];
            std::fprintf(stderr, "  value %x type %d sub %d setup %x\n", pos, c.objectType, c.objectSubtype, c.setup);
            for (const uint32_t id : {uint32_t(hh.id), c.objectType == 0x22 ? c.setup : uint32_t(hh.id)}) {
                const uint8_t* e = g + pf::kHeroes + size_t(id) * kHeroSize;
                std::fprintf(stderr, "   hero %u:", id);
                const uint8_t* cr = Ptr(At<const uint8_t>(o::kCreaturesPtr));
                for (int k = 0; k < 7; ++k) {
                    const int32_t t = I32At(e + 0x91 + 4 * k);
                    std::fprintf(stderr, " %d/%d(s%d)", t, I32At(e + 0xad + 4 * k), t >= 0 && t < 150 ? I32At(cr + 0x74 * t + 0x50) : -9);
                }
                std::fprintf(stderr, "\n");
            }
            std::fflush(stderr);
        }
        // Guarded: the crash case's town list starting with -1 (checkTownPortal's) is read by the valuation too
        // (playerData::hasGivenArtifact: getTown(-1)); a fault there is the search's refusal (RunWorld then runs the
        // image's search guarded).
        int32_t v = 0;
        if (throwcatch::CallGuarded([&] {
                v = ref::CallFast<int32_t>(pf::kValueOfEvent, static_cast<void*>(g + pf::kHeroes + size_t(hh.id) * kHeroSize), 0, pos);
            }) != 0)
            return std::nullopt;
        if (v <= -500000000)
            ++n.hopeless;
        else if (v < 0)
            ++n.negative;
        return v;
    };
    if (aitest::ArtifactValueStand* av = g_artifactValues) {
        // Our port, on the image's state at the first value the search asks for (the hero then stands on its cell).
        av->w.magicTerrain = [&m, &w](const HeroState& hh) {
            return adv::SpecialSpellTerrain(hh, m, *w.sw.objects, HeroesUnder(w.heroes));
        };
        auto read = std::make_shared<bool>(false);
        w.ai.valueOfArtifact = [av, g, read](int32_t art, int32_t player) -> std::optional<int32_t> {
            if (!*read) {
                av->Read(g);
                *read = true;
            }
            const std::optional<int32_t> v = av->Value({art, -1}, player);
            ++g_artifactsValued;
            g_artifactsAbove10 += v && *v > 10;
            return v;
        };
    } else {
        w.ai.valueOfArtifact = [](int32_t art, int32_t player) -> std::optional<int32_t> {
            int32_t a[2] = {art, -1};
            return ref::CallFast<int32_t>(pf::kArtifactValue, static_cast<void*>(a), player);
        };
    }
    if (adv::ObscureCell(h, w.sw) != 0) {
        ++n.notReproduced;
        return Run::Dropped;
    }
    ref::CallThis<void>(pf::kObscure, static_cast<void*>(he), 0x22, h.id);
    if (std::string d = CompareHero(he, h); !d.empty()) return fail("obscureCell " + d);
    if (std::string d = CompareCells(m, imageCells); !d.empty()) return fail("obscureCell " + d);
    is.Init(w);
    adv::SearchArray s;
    s.dangerMap = w.useDanger ? &w.danger : nullptr;
    adv::SearchFlags f;
    uint8_t* advm = iw.adv.data();
    const uint32_t start = adv::MakePoint(h.x, h.y, h.z);
    for (int step = 0; step < 3; ++step) {
        int32_t type = r() % 3 == 0 ? 3 : int32_t(r() % 4);
        if (aiTypes) type = r() % 3 ? 4 : r() % 4 ? 5 : 6;
        const uint8_t resume = uint8_t(step > 0 && r() % 2);
        if (resume && s.open.empty()) continue;
        uint32_t dest;
        const uint32_t pick = r() % 4;
        const uint32_t reached = ReachedCell(s, r);
        if (pick == 0)
            dest = 0x3cff00ffu;  // invalid: the whole search (the AI's searches)
        else if (pick == 1 && reached != ~0u)
            dest = reached;  // a cell the previous search reached: a later search stops there, the open list remains
        else
            dest = adv::MakePoint(int32_t(r() % w.sw.mapWidth), int32_t(r() % w.sw.mapHeight),
                                  int32_t(r() % (m.underground + 1)));
        int32_t limit = 59999;
        const uint32_t lp = r() % 6;
        if (lp == 0) limit = int32_t(r() % 2000);
        if (lp == 1) limit = r() % 2 ? 0 : -1;
        const uint8_t boat = uint8_t(r() % 10 == 0 ? !((h.flags >> 18) & 1) : (h.flags >> 18) & 1);
        const int32_t movement = r() % 5 == 0 ? int32_t(r() % 300) : h.movement;
        const uint32_t from = r() % 8 == 0 ? adv::MakePoint(int32_t(r() % w.sw.mapWidth), int32_t(r() % w.sw.mapHeight),
                                                             int32_t(r() % (m.underground + 1)))
                                           : start;
        f.calculated = I32At(advm + 0x50);
        f.complete = I32At(advm + 0x54);
        const size_t boatsBefore = w.objects.boats.size();
        const uint32_t seed = r();
        ref::CallCdecl<void>(o::kSrand, seed);
        const bool visible = he[6] != 0;
        if (visible) ref::CallThis<void>(pf::kRestore, static_cast<void*>(he));
        const int ours = adv::SeedPosition(s, w.sw, heroIndex, from, dest, limit, boat, type, movement, resume, f);
        if (visible) ref::CallThis<void>(pf::kObscure, static_cast<void*>(he), 0x22, h.id);
        const int ourRand = ref::CallCdecl<int>(o::kRand);
        if (ours != 0) {
            ++n.notReproduced;
            // A refusal at the original's NULL (a hero cell, a monolith exit or a town list holding -1, as a hacked
            // save can): the image's search must fault there. Under throwcatch::CallGuarded; the world is dropped
            // after it (the image's hero may be left off its cell).
            if (s.refusedOnNull) {
                ref::CallCdecl<void>(o::kSrand, seed);
                const uint32_t fault = throwcatch::CallGuarded([&] {
                    ref::CallThis<void>(pf::kSeed, static_cast<void*>(is.obj), static_cast<void*>(he), from, dest,
                                        limit, uint32_t(boat), type, movement, uint32_t(resume));
                });
                ++n.nullFaults;
                if (fault != EXCEPTION_ACCESS_VIOLATION)
                    return fail("ours refused at a NULL of the original, the image's fault " + std::to_string(fault));
            }
            return Run::Dropped;
        }
        ref::CallCdecl<void>(o::kSrand, seed);
        ref::CallThis<void>(pf::kSeed, static_cast<void*>(is.obj), static_cast<void*>(he), from, dest, limit,
                            uint32_t(boat), type, movement, uint32_t(resume));
        const int theirRand = ref::CallCdecl<int>(o::kRand);
        ++n.searches;
        n.resumed += resume;
        ++n.byType[type];
        n.limitHits += s.limitReached;
        n.spells += s.dimensionDoor + s.canFly + s.canWaterWalk + s.summonBoat;
        n.boatsAdded += int(w.objects.boats.size() - boatsBefore);
        for (const adv::PathCell& c : s.cells) {
            if (!(c.flags & 1)) continue;
            ++n.records;
            if (!(c.flags & 0x400)) ++n.layer1;
            if (c.flags & 4) ++n.boats;
            if (c.flags & 2) ++n.triggers;
            if (c.flags & 0x40) ++n.portals;
            if (c.flags & 0x80) ++n.doors;
        }
        const std::string ctx = " (step " + std::to_string(step) + ", type " + std::to_string(type) + ", resume " +
                                std::to_string(resume) + ", from " + Hex(from) + ", dest " + Hex(dest) + ", limit " +
                                std::to_string(limit) + ")";
        if (ourRand != theirRand) return fail("rand() after the search" + ctx);
        if (std::string d = CompareSearch(is.obj, s, advm, f); !d.empty()) return fail(d + ctx);
        if (std::string d = CompareHero(he, h); !d.empty()) return fail(d + ctx);
        if (std::string d = CompareCells(m, imageCells); !d.empty()) return fail(d + ctx);
        if (std::string d = iw.CompareTowns(w); !d.empty()) return fail(d + ctx);
        if (std::string d = CompareBoats(g, w.objects.boats); !d.empty()) return fail(d + ctx);
        // Paths to a few destinations.
        for (int k = 0; k < 3; ++k) {
            int32_t dx = int32_t(r() % w.sw.mapWidth), dy = int32_t(r() % w.sw.mapHeight);
            int32_t dz = int32_t(r() % (m.underground + 1));
            const uint32_t to = ReachedCell(s, r);
            if (k > 0 && to != ~0u) {  // mostly a reached cell: a real path
                dx = adv::PointX(to);
                dy = adv::PointY(to);
                dz = adv::PointZ(to);
            }
            // Coverage round 21: one first path in four to a destination off the map (the hero's "none", x -1, or
            // one past the edge): buildPath's walk starts on an invalid point and returns an empty path (GOG
            // 0x56a2eb). Counted apart from the random stream (the cases' sequence stays).
            static test::Tick<uint32_t> offMapTick{"offMapTick"};
            if (k == 0 && ++offMapTick % 4 == 0) {
                if ((offMapTick / 4) % 2) dx = -1;
                else dy = int32_t(w.sw.mapHeight);
            }
            h.destX = dx;
            h.destY = dy;
            h.destZ = int16_t(dz);
            Put32(he + 0x35, uint32_t(dx));
            Put32(he + 0x39, uint32_t(dy));
            Put16(he + 0x3d, uint16_t(dz));
            const int32_t maxCost = r() % 3 == 0 ? int32_t(r() % 1500) : 59999;
            const int ourLength = adv::BuildPath(s, w.sw, h, maxCost);
            if (ourLength == kNotReproduced) {
                // The image's buildPath is not called (its walk would not end), so its path keeps the previous
                // result while ours holds the refused walk's cells: the world's later searches are not compared.
                ++n.notReproduced;
                return Run::Dropped;
            }
            const int theirs = ref::CallThis<int>(pf::kBuildPath, static_cast<void*>(is.obj), static_cast<void*>(he), maxCost);
            ++n.paths;
            n.pathCells += ourLength;
            if (theirs != ourLength) return fail("buildPath " + std::to_string(theirs) + "/" + std::to_string(ourLength) + ctx);
            if (std::string d = CompareSearch(is.obj, s, advm, f); !d.empty()) return fail("buildPath " + d + ctx);
        }
    }
    return Run::Same;
}

// The image's default hero records (the game constructor's).
std::vector<HeroState> DefaultHeroes(const uint8_t* g) {
    std::vector<HeroState> v(kHeroCount);
    for (int i = 0; i < kHeroCount; ++i) v[size_t(i)] = ReadHero(g + pf::kHeroes + size_t(i) * kHeroSize);
    return v;
}

}  // namespace

TEST(Diff_Pathfinder_Tables) {
    const std::string game = test::OriginalDir();
    if (game.empty() || !std::filesystem::exists(game + "/Data")) SKIP("no game data");
    for (size_t i = 0; i < 8; ++i) {
        const int8_t* e = At<const int8_t>(pf::kDirections) + 4 * i;
        CHECK_EQ(int(e[0]), int(adv::kDirections[i].dx));
        CHECK_EQ(int(e[1]), int(adv::kDirections[i].dy));
    }
    for (size_t i = 0; i < adv::kTownNativeTerrain.size(); ++i)
        CHECK_EQ(I32At(At<const uint8_t>(pf::kNativeTable) + 4 * i), adv::kTownNativeTerrain[i]);
    // Our object-type traits (the database loader) against the image's GlobalObjectSettings.
    MapStand st(game);
    CHECK(st.Ready());
    HeroTablesStand hs(st);
    CHECK(hs.ok);
    ref::CallFast<void>(t::kInitObjTypes);
    const std::vector<h3::game::ObjectTypeTraits> types = ImageTypes();
    CHECK_EQ(hs.db.objectTypes.size(), types.size());
    int differ = 0;
    // The Border Gate's byte as the exe holds it (SoD_SP's HeroFusion writes it: mod::BlocksLanding).
    for (size_t i = 0; i < types.size() && i < hs.db.objectTypes.size(); ++i)
        differ += types[i].cannotEnter != h3::mod::BlocksLanding(int32_t(i), hs.db.objectTypes[i].cannotEnter) ||
                  types[i].exitTop != hs.db.objectTypes[i].exitTop;
    CHECK_EQ(differ, 0);
}

// findAdjacentMonster, getNativeTerrain, obscureCell and restoreCell on random worlds and inputs.
TEST(Diff_Pathfinder_Helpers) {
    const std::string game = test::OriginalDir();
    if (game.empty() || !std::filesystem::exists(game + "/Data")) SKIP("no game data");
    MapStand st(game);
    CHECK(st.Ready());
    HeroTablesStand hs(st);
    CHECK(hs.ok);
    ref::CallFast<void>(t::kInitObjTypes);
    uint8_t* g = NewGame();
    const std::vector<HeroState> defaults = DefaultHeroes(g);
    std::mt19937 r(7341);
    int bad = 0, monsters = 0, found = 0, natives = 0, mixed = 0, covers = 0, skipped = 0;
    // oor-battle: armies with creature types outside the table, from a stream of their own (the rows ours serves from
    // the exe: row 555's town is 0; -596's town is a pointer, the original faults - ours refuses, the image is not run).
    h3::res::ExeImage oorExe;
    const bool oorOk = oorExe.Open(ref::ExePath());
    const h3::game::CreatureWindowExeData oorCw = ref::ExeFor<h3::game::CreatureWindowExeData>();
    std::vector<uint8_t> oorWindow, oorBelow;
    h3::game::LoadCreatureWindow(oorExe, oorCw, oorWindow);
    h3::game::LoadCreatureWindowBelow(oorExe, oorCw, oorBelow);
    std::mt19937 oorR(0x555);
    int oorNatives = 0, oorRefused = 0;
    for (int round = 0; round < 60 && bad < 8; ++round) {
        World w;
        w.types = ImageTypes();
        w.tables = hs.Tables();
        w.ai.costs = &hs.db.buildingCosts;
        w.ai.townConstants = &hs.townConstants;
        RandomWorld(w, r, defaults);
        ImageWorld iw;
        iw.Install(g, w, true);
        uint8_t* advm = iw.adv.data();
        const int32_t size = w.body.size;
        for (int k = 0; k < 300; ++k) {
            const uint32_t pos = adv::MakePoint(int32_t(r() % size), int32_t(r() % size), int32_t(r() % (w.body.underground + 1))) |
                                 (r() & 0xc000fc00u);
            const uint32_t exclude = r() % 3 ? adv::MakePoint(int32_t(r() % size), int32_t(r() % size), 0) : r();
            uint32_t ours = r(), theirs = ours;
            const int o = adv::FindAdjacentMonster(w.sw, pos, ours, exclude);
            if (o == kNotReproduced) {
                ++skipped;
                continue;
            }
            const uint8_t t = ref::CallThis<uint8_t>(pf::kFindMonster, static_cast<void*>(advm), pos,
                                                    static_cast<void*>(&theirs), exclude);
            ++monsters;
            found += o;
            if (int(t) != o || theirs != ours) {
                if (bad++ < 8)
                    test::Fail(__FILE__, __LINE__, "findAdjacentMonster " + Hex(pos) + ": " + std::to_string(t) + "/" +
                                                       std::to_string(o) + " " + Hex(theirs) + "/" + Hex(ours));
            }
        }
        for (int k = 0; k < 100; ++k) {
            HeroState h = defaults[0];
            RandomHero(h, 0, 0, 0, 0, false, r);
            if (r() % 4 == 0)
                for (int j = 0; j < 7; ++j) h.armyTypes[j] = r() % 3 ? -1 : int32_t(0x70 + r() % 4);
            if (r() % 2) {  // the creatures of one town (or neutrals), a stranger now and then
                const int32_t town = int32_t(r() % 10) - 1;
                std::vector<int32_t> pool;
                for (size_t c = 0; c < hs.db.creatures.size(); ++c)
                    if (hs.db.creatures[c].town == town) pool.push_back(int32_t(c));
                for (int j = 0; j < 7; ++j)
                    h.armyTypes[j] = r() % 3 == 0 || pool.empty() ? -1 : r() % 15 == 0 ? int32_t(r() % 150) : pool[r() % pool.size()];
            }
            int32_t ours = 0;
            if (adv::NativeTerrain(h, w.sw, ours) != 0) {
                ++skipped;
                continue;
            }
            uint8_t army[0x38];
            std::memcpy(army, h.armyTypes, 0x1c);
            std::memcpy(army + 0x1c, h.armyCounts, 0x1c);
            const int32_t theirs = ref::CallThis<int32_t>(pf::kNativeTerrain, static_cast<void*>(army));
            ++natives;
            mixed += ours == -1;
            if (theirs != ours && bad++ < 8)
                test::Fail(__FILE__, __LINE__, "getNativeTerrain " + std::to_string(theirs) + "/" + std::to_string(ours));
        }
        if (oorOk) {
            h3::game::HeroTables& t = w.tables;
            t.exe = &oorExe;
            t.creatureTraits = oorCw.traits;
            t.creatureStatic = oorCw.pointerSprites;
            t.creatureAdvNames = oorCw.advNameTables;
            t.creatureWindow = &oorWindow;
            t.creatureWindowBelow = &oorBelow;
            static const int32_t kOutside[] = {555, 555, 555, -596, 556, 603, 150, 151, 160, 181, -1, -8};
            for (int k = 0; k < 8; ++k) {
                HeroState h = defaults[0];
                for (int j = 0; j < 7; ++j) {
                    const uint32_t pick = oorR() % 4;
                    h.armyTypes[j] = pick == 0 ? -1 : pick == 1 ? kOutside[oorR() % (sizeof kOutside / sizeof kOutside[0])]
                                                   : int32_t(oorR() % 2 ? oorR() % 14 : 116 + oorR() % 2);  // town 0 or neutral
                    h.armyCounts[j] = h.armyTypes[j] == -1 ? 0 : 1;
                }
                int32_t ours = 0;
                if (adv::NativeTerrain(h, w.sw, ours) != 0) {
                    ++oorRefused;
                    continue;
                }
                uint8_t army[0x38];
                std::memcpy(army, h.armyTypes, 0x1c);
                std::memcpy(army + 0x1c, h.armyCounts, 0x1c);
                const int32_t theirs = ref::CallThis<int32_t>(pf::kNativeTerrain, static_cast<void*>(army));
                ++oorNatives;
                if (theirs != ours && bad++ < 8)
                    test::Fail(__FILE__, __LINE__, "getNativeTerrain (types outside the table) " + std::to_string(theirs) +
                                                       "/" + std::to_string(ours));
            }
            t.exe = nullptr;
            t.creatureTraits = t.creatureStatic = t.creatureAdvNames = 0;
            t.creatureWindow = t.creatureWindowBelow = nullptr;
        }
        // obscureCell then restoreCell for random heroes on random cells.
        const uint8_t* imageCells = Ptr(g + o::kFullMap + 0xD0);
        for (int k = 0; k < 20; ++k) {
            const int idx = int(r() % kHeroCount);
            HeroState& h = w.heroes[size_t(idx)];
            uint8_t* he = g + pf::kHeroes + size_t(idx) * kHeroSize;
            h.x = int16_t(r() % size);
            h.y = int16_t(r() % size);
            h.z = int16_t(r() % (w.body.underground + 1));
            h.isVisible = 0;
            h.id = idx;
            WriteHero(he, h);
            if (adv::ObscureCell(h, w.sw) != 0) {
                ++skipped;
                break;  // our side changed: the world is dropped
            }
            ref::CallThis<void>(pf::kObscure, static_cast<void*>(he), 0x22, h.id);
            std::string d = CompareHero(he, h);
            if (d.empty()) d = CompareCells(w.body, imageCells);
            if (d.empty()) d = iw.CompareTowns(w);
            if (d.empty()) {
                if (adv::RestoreCell(h, w.sw) != 0) {
                    ++skipped;
                    break;
                }
                ref::CallThis<void>(pf::kRestore, static_cast<void*>(he));
                d = CompareHero(he, h);
                if (d.empty()) d = CompareCells(w.body, imageCells);
                if (d.empty()) d = iw.CompareTowns(w);
            }
            ++covers;
            if (!d.empty()) {
                if (bad++ < 8) test::Fail(__FILE__, __LINE__, "obscure/restore: " + d);
                break;
            }
        }
    }
    MapStand::Use(st.gameObj.data());
    std::printf("  findAdjacentMonster %d (%d found), getNativeTerrain %d (%d mixed), obscure/restore %d, %d not reproduced\n",
                monsters, found, natives, mixed, covers, skipped);
    std::printf("  getNativeTerrain with types outside the table %d (%d refused: a town outside -1..8 or an unknown row)\n",
                oorNatives, oorRefused);
    CHECK(oorNatives > 0 && oorRefused > 0);
    CHECK_EQ(bad, 0);
}

void PrintCounts(const Counts& n) {
    std::printf("%d searches (types %d/%d/%d/%d/%d/%d/%d, %d resumed, %d hit the limit), %d records (%d in layer 1, %d in a "
                "boat, %d entrances, %d by Dimension Door, %d by Town Portal), %d spell flags, %d boats added, %d "
                "valuations (%d negative, %d hopeless), %d paths (%d cells), %d not reproduced (%d of them the "
                "original's NULL: the image faulted)\n",
                n.searches, n.byType[0], n.byType[1], n.byType[2], n.byType[3], n.byType[4], n.byType[5], n.byType[6],
                n.resumed, n.limitHits, n.records, n.layer1, n.boats, n.triggers, n.doors, n.portals, n.spells,
                n.boatsAdded, n.valuations, n.negative, n.hopeless, n.paths, n.pathCells, n.notReproduced, n.nullFaults);
}

// The quest guards of a loaded map: their quests' run-time fields (type 3 +0x48, type 4 +0x4c) and the guards'
// visited players, random on both sides (the image's restored with the world).
void MapQuests(World& w, uint8_t* fm, std::mt19937& r, ImageWorld& iw) {
    const ImageVec quests = Vec(fm + 0xB0, 4);
    w.questStates.assign(w.objects.quests.size(), adv::QuestState{});
    for (size_t i = 0; i < w.objects.quests.size() && i < quests.count; ++i) {
        uint8_t* q = const_cast<uint8_t*>(Ptr(quests.At(i, 4)));
        adv::QuestState& st = w.questStates[i];
        if (w.objects.quests[i].type == 3) {
            iw.Save(q + 0x48, 4);
            st.defeatedBy = r() % 2 ? r() : 0;
            Put32(q + 0x48, st.defeatedBy);
        } else if (w.objects.quests[i].type == 4) {
            iw.Save(q + 0x4c, 4);
            st.killer = int32_t(r() % 10) - 1;
            Put32(q + 0x4c, uint32_t(st.killer));
        }
    }
    const ImageVec guards = Vec(fm + pf::kQuestGuards, 5);
    for (size_t i = 0; i < w.objects.questGuards.size() && i < guards.count; ++i) {
        uint8_t* e = const_cast<uint8_t*>(guards.At(i, 5));
        iw.Save(e + 4, 1);
        w.objects.questGuards[i].visited = e[4] = uint8_t(r() % 3 == 0 ? 0xff : r());
    }
}

// seedPosition and buildPath on random small worlds (ai: clean worlds with the AI's inputs, types 4..6).
LONG WINAPI TraceCrash(EXCEPTION_POINTERS* e) {
    std::fprintf(stderr, "exception %lx at %p\n", e->ExceptionRecord->ExceptionCode, e->ExceptionRecord->ExceptionAddress);
    const CONTEXT* c = e->ContextRecord;
    std::fprintf(stderr, "eax %lx ebx %lx ecx %lx edx %lx esi %lx edi %lx ebp %lx esp %lx\n", c->Eax, c->Ebx, c->Ecx, c->Edx,
                 c->Esi, c->Edi, c->Ebp, c->Esp);
    const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(c->Esp));
    for (int i = 0; i < 64; ++i)
        if (sp[i] >= 0x401000 && sp[i] < 0x640000) std::fprintf(stderr, " stack+%x %x\n", i * 4, sp[i]);
    std::fflush(stderr);
    return EXCEPTION_CONTINUE_SEARCH;
}

void WINAPI TraceExit(UINT code) {
    std::fprintf(stderr, "image ExitProcess(%u)\n", code);
    const uint32_t* sp = reinterpret_cast<const uint32_t*>(&code);
    for (int i = 0; i < 400; ++i)
        if (sp[i] >= 0x401000 && sp[i] < 0x640000) std::fprintf(stderr, " stack+%x %x\n", i * 4, sp[i]);
    std::fflush(stderr);
    ExitProcess(code);
}

void SyntheticTest(bool ai, uint32_t seed, int rounds) {
    if (std::getenv("H3_PF_TRACE")) AddVectoredExceptionHandler(1, TraceCrash);
    const std::string game = test::OriginalDir();
    if (game.empty() || !std::filesystem::exists(game + "/Data")) SKIP("no game data");
    MapStand st(game);
    CHECK(st.Ready());
    HeroTablesStand hs(st);
    CHECK(hs.ok);
    aitest::ArtifactValueStand av(hs.exe, hs.Tables());
    g_artifactValues = ai && av.ok ? &av : nullptr;
    ref::CallFast<void>(t::kInitObjTypes);
    uint8_t* g = NewGame();
    const std::vector<HeroState> defaults = DefaultHeroes(g);
    ImageSearch is;
    std::mt19937 r(seed);
    Counts n;
    int bad = 0, worlds = 0;
    for (int round = 0; round < rounds && bad < 8; ++round) {
        World w;
        w.types = ImageTypes();
        w.tables = hs.Tables();
        w.ai.costs = &hs.db.buildingCosts;
        w.ai.townConstants = &hs.townConstants;
        RandomWorld(w, r, defaults, ai);
        if (ai) RandomAi(w, r, &w.body);
        const int32_t size = w.body.size;
        const int heroIndex = int(r() % kHeroCount);
        int32_t x = int32_t(r() % size), y = int32_t(r() % size), z = int32_t(r() % (w.body.underground + 1));
        int8_t owner = -2;
        if (!w.towns.empty() && r() % 6 == 0) {  // on a town, often of the hero's player
            const TownState& t = w.towns[r() % w.towns.size()];
            x = t.x < size ? t.x : 0;
            y = t.y < size ? t.y : 0;
            z = t.z <= w.body.underground ? t.z : 0;
            if (r() % 2) owner = t.owner;
        }
        const bool water = w.body.cells[size_t((z * size + y) * size + x)].terrain == 8;
        RandomHero(w.heroes[size_t(heroIndex)], heroIndex, x, y, z, r() % 8 ? water : !water, r);
        if (ai) RandomAiHero(w.heroes[size_t(heroIndex)], *w.tables.creatures, r);
        if (owner != -2 && (!ai || owner >= 0)) w.heroes[size_t(heroIndex)].owner = owner;
        // A hacked save's -1 where the original's search dereferences NULL, one world in six: a monolith exit holding
        // a hero cell with data -1 (enterLith), or (the AI's searches) a hero with Town Portal and mana whose
        // player's town list starts with -1 (checkTownPortal). Ours refuses; RunWorld runs the image under
        // CallGuarded then.
        if (r() % 6 == 0) {
            HeroState& h = w.heroes[size_t(heroIndex)];
            if (ai && r() % 2 && h.owner >= 0 && h.owner < 8) {
                h.availableSpells[9] = 1;
                h.spellPoints = int16_t(200 + r() % 300);
                adv::SearchWorld::Player& pl = w.sw.players[size_t(h.owner)];
                if (pl.townCount < 1 || pl.townCount > 8) pl.townCount = int8_t(1 + r() % 3);
                pl.towns[0] = -1;
            } else {
                std::vector<uint32_t>* lists[17] = {};
                size_t nl = 0;
                for (auto& l : w.sw.oneWayExits)
                    if (!l.empty()) lists[nl++] = &l;
                for (auto& l : w.sw.twoWay)
                    if (!l.empty()) lists[nl++] = &l;
                if (!w.sw.whirlpools.empty()) lists[nl++] = &w.sw.whirlpools;
                if (nl > 0) {
                    const std::vector<uint32_t>& l = *lists[r() % nl];
                    const uint32_t p = l[r() % l.size()];
                    const int64_t ci = (int64_t(adv::PointZ(p)) * size + adv::PointY(p)) * size + adv::PointX(p);
                    if (ci >= 0 && ci < int64_t(w.body.cells.size())) {
                        w.body.cells[size_t(ci)].objectType = 0x22;
                        w.body.cells[size_t(ci)].setup = 0xffffffffu;
                    }
                }
            }
        }
        // DI-Q8-3 (a stream of its own: the main stream's worlds stay as they were): one world in four is hacked:
        // garrisons of owner 8, 9, 50 or 127 (the team byte read past mapInfo's 8 teams) and border gates / guards
        // of colour -1, -16, -100 or -176 (the game's bytes before the keymaster flags: the info flags and
        // artifactBanned, random on both sides); mapInfo past the teams is the image's, copied to ours.
        {
            std::mt19937 rh(seed * 7919u + uint32_t(round) * 2654435761u + 3u);
            if (rh() % 4 == 0) {
                static const uint8_t kOwners[] = {8, 9, 50, 127};
                static const int16_t kColours[] = {-1, -16, -100, -176};
                for (Garrison& gr : w.objects.garrisons)
                    if (rh() % 2) gr.owner = kOwners[rh() % 4];
                for (MapCell& c : w.body.cells)
                    if ((c.objectType == 0xd4 || c.objectType == 9) && rh() % 2) {
                        c.objectSubtype = kColours[rh() % 4];
                        ++g_gatesNegative;
                    }
                // mapInfo past the teams as the image's game holds it (its victory and loss fields and so on).
                std::memcpy(w.header.raw.data() + 0x0d + 8, g + pf::kTeams + 8, 120);
                for (size_t p = 0; p < 8; ++p) w.header.raw[0x0d + p] = uint8_t(w.sw.teams[p]);
                for (uint8_t& b : w.scenario.artifactBanned) b = uint8_t(rh() % 2 ? rh() % 2 : rh());
                for (uint8_t& b : w.visits.infoFlags) b = uint8_t(rh());
                w.sw.header = &w.header;
                w.sw.scenario = &w.scenario;
                w.sw.randomArtifacts = &w.randomArtifacts;
                w.sw.visits = &w.visits;
                ++g_hackedWorlds;
            }
        }
        // HD-A6c (a stream of its own): one world in six, the searching hero out of a boat flies (flyPower or the
        // Angel Wings) from a Border Gate's entrance on land: seedPosition's isFlying(1) reads the gate (SoD_SP's
        // HiHook 0x56bb5c lets a hero land there with HeroFusion; the gate blocks landing then).
        {
            std::mt19937 rf(seed * 40503u + uint32_t(round) * 2246822519u + 5u);
            HeroState& h = w.heroes[size_t(heroIndex)];
            if (rf() % 6 == 0 && !(h.flags & 0x40000u)) {
                MapCell& c = w.body.cells[size_t((z * size + y) * size + x)];
                if (c.terrain >= 8) c.terrain = uint8_t(rf() % 8);
                c.objectType = 0xd4;
                c.objectSubtype = int16_t(rf() % 8);
                c.flags = uint16_t(c.flags | 0x1000 | 0x40);
                if (rf() % 2)
                    h.flyPower = int32_t(rf() % 3);
                else
                    h.bodyArtifacts[1] = {72, -1};  // the Angel Wings in the cape slot
                ++g_fusionSeeds;
            }
            // HD-A6c: one world in four, the current player's current hero (another or the searching one) is in a
            // boat and a few water cells hold a hero out of a boat: testPossibleDirections' HeroFusion skip
            // (SoD_SP's LoHook 0x4b25b2). In play a hero out of a boat does not stand on water.
            if (rf() % 4 == 0) {
                w.currentHero = int32_t(rf() % kHeroCount);
                w.sw.currentHero = &w.currentHero;
                w.heroes[size_t(w.currentHero)].flags |= 0x40000u;
                for (int k = int(2 + rf() % 6); k > 0; --k) {
                    const int32_t occ = int32_t(rf() % kHeroCount);
                    if (occ == heroIndex) continue;
                    w.heroes[size_t(occ)].flags &= ~0x40000u;
                    const int32_t cx = int32_t(rf() % size), cy = int32_t(rf() % size);
                    const int32_t cz = int32_t(rf() % (w.body.underground + 1));
                    MapCell& c = w.body.cells[size_t((cz * size + cy) * size + cx)];
                    if (cx == x && cy == y && cz == z) continue;
                    c.terrain = 8;
                    c.objectType = 0x22;
                    c.setup = uint32_t(occ);
                    c.flags = uint16_t(c.flags | 0x1000);
                }
                ++g_fusionCurrent;
            }
        }
        w.useDanger = r() % 5 == 0;
        if (w.useDanger) {
            w.danger.resize(w.body.cells.size());
            for (int32_t& d : w.danger) d = r() % 20 == 0 ? -500000000 - int32_t(r() % 3) : -int32_t(r() % 3000);
        }
        ImageWorld iw;
        iw.Install(g, w, true);
        ++worlds;
        if (std::getenv("H3_PF_TRACE")) {
            std::fprintf(stderr, "round %d\n", round);
            std::fflush(stderr);
        }
        RunWorld(g, w, iw, is, heroIndex, r, n, bad, "world " + std::to_string(round), ai);
        Put32(is.obj + 0x6c, 0);
    }
    MapStand::Use(st.gameObj.data());
    std::printf("  %d worlds (%d gates of colours 8..23; DI-Q8-3: %d hacked worlds, %d gates of a negative colour): ",
                worlds, g_gatesPastSeven, g_hackedWorlds, g_gatesNegative);
    PrintCounts(n);
    std::printf("  HD-A6c: %d worlds with the hero flying from a Border Gate (seedPosition 0x56bb5c), %d with a current hero "
                "in a boat and heroes on water (0x4b25b2)%c", g_fusionSeeds, g_fusionCurrent, 10);
    if (g_artifactValues)
        std::printf("  artifact values from our port: %d (above 10: %d)\n", g_artifactsValued, g_artifactsAbove10);
    g_artifactValues = nullptr;
    CHECK_EQ(bad, 0);
}

// seedPosition and buildPath on the test maps after loadMap (ai: with the AI's inputs, types 4..6).
void MapsTest(bool ai, uint32_t seed) {
    if (std::getenv("H3_PF_TRACE")) {
        AddVectoredExceptionHandler(1, TraceCrash);
        ref::HookImport("KERNEL32.dll", "ExitProcess", reinterpret_cast<const void*>(&TraceExit));
    }
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    MapStand st(game);
    LoadMapStand ls(st);
    CHECK(ls.Ready());
    HeroTablesStand hs(st);
    CHECK(hs.ok);
    aitest::ArtifactValueStand av(hs.exe, hs.Tables());
    g_artifactValues = ai && av.ok ? &av : nullptr;
    ImageSearch is;
    std::mt19937 r(seed);
    Counts n;
    int bad = 0, loaded = 0, skipped = 0;
    for (size_t mi = 0; mi < maps.size() && bad < 8; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        std::string diff;
        if (ls.Load(gz.Data(), mi, uint32_t(mi * 31 + 5), &diff) != LoadMapStand::Result::Same) {
            ++skipped;
            continue;
        }
        ++loaded;
        World w;
        w.types = ImageTypes();
        w.tables = hs.Tables();
        w.ai.costs = &hs.db.buildingCosts;
        w.ai.townConstants = &hs.townConstants;
        w.heroes = DefaultHeroes(ls.g);
        w.objects = ls.ours.map.objects;  // the lists (boats, garrisons, mines); the cells are ls.ours.map.body
        MapBody& body = ls.ours.map.body;
        w.sw = adv::SearchWorld{};
        w.sw.mapWidth = At<int32_t>(a::kMapSize)[0];
        w.sw.mapHeight = At<int32_t>(a::kMapSize)[1];
        std::memcpy(w.sw.teams.data(), ls.g + pf::kTeams, 8);
        std::memcpy(w.sw.heroOwner.data(), ls.g + pf::kHeroOwner, kHeroCount);
        TownsFromCells(w, body, r);
        RandomPlayers(w, r);
        TeleportsFromCells(w, body, r, const_cast<uint8_t*>(Ptr(ls.fm + 0xD0)));
        w.heroWorld.mapKind = I32At(ls.g + pf::kMapKind);
        FillHeroWorld(w, r);
        w.Link(&body, &w.objects);
        if (ai) RandomAi(w, r, nullptr);
        // The cells explored by every player (some not), monster zones around the monsters: on both sides.
        uint8_t* vision = const_cast<uint8_t*>(Ptr(At<const uint8_t>(a::kTileVision)));
        for (size_t i = 0; i < body.cells.size(); ++i) {
            body.tileVision[2 * i] = uint8_t(r() % 12 == 0 ? r() : 0xff);
            body.tileVision[2 * i + 1] = 0;
        }
        for (int32_t z = 0; z <= int32_t(body.underground); ++z)
            for (int32_t y = 0; y < body.size; ++y)
                for (int32_t x = 0; x < body.size; ++x) {
                    const MapCell& c = body.cells[size_t((z * body.size + y) * body.size + x)];
                    if (c.objectType != 0x36 || !(c.flags & 0x1000)) continue;
                    for (int32_t dy = -1; dy <= 1; ++dy)
                        for (int32_t dx = -1; dx <= 1; ++dx) {
                            const int32_t nx = x + dx, ny = y + dy;
                            if (nx < 0 || ny < 0 || nx >= body.size || ny >= body.size) continue;
                            body.tileVision[2 * size_t((z * body.size + ny) * body.size + nx) + 1] = 1;
                        }
                }
        std::memcpy(vision, body.tileVision.data(), body.tileVision.size());
        const int32_t size = body.size;
        for (int k = 0; k < 3 && bad < 8; ++k) {
            const int heroIndex = int(r() % kHeroCount);
            // A cell of the map that is not rock (the original's heroes stand on such cells).
            int32_t x = 0, y = 0, z = 0;
            for (int tries = 0; tries < 50; ++tries) {
                x = int32_t(r() % size);
                y = int32_t(r() % size);
                z = int32_t(r() % (body.underground + 1));
                if (body.cells[size_t((z * size + y) * size + x)].terrain != 9) break;
            }
            const bool water = body.cells[size_t((z * size + y) * size + x)].terrain == 8;
            RandomHero(w.heroes[size_t(heroIndex)], heroIndex, x, y, z, water, r);
            if (ai) RandomAiHero(w.heroes[size_t(heroIndex)], *w.tables.creatures, r);
            ImageWorld iw;
            iw.Install(ls.g, w, false);
            MapQuests(w, ls.fm, r, iw);
            if (RunWorld(ls.g, w, iw, is, heroIndex, r, n, bad, maps[mi].filename().string(), ai) != Run::Same) break;
            // Take the hero off again on both sides (the cells go back to the map's).
            HeroState& h = w.heroes[size_t(heroIndex)];
            if (h.isVisible) {
                if (adv::RestoreCell(h, w.sw) != 0) break;
                ref::CallThis<void>(pf::kRestore, static_cast<void*>(ls.g + pf::kHeroes + size_t(heroIndex) * kHeroSize));
            }
        }
    }
    MapStand::Use(st.gameObj.data());
    std::printf("  %d maps (%d skipped): ", loaded, skipped);
    PrintCounts(n);
    if (g_artifactValues)
        std::printf("  artifact values from our port: %d (above 10: %d)\n", g_artifactsValued, g_artifactsAbove10);
    g_artifactValues = nullptr;
    CHECK_EQ(bad, 0);
}

// seedPosition and buildPath on random small worlds: every terrain, roads, blocked and entrance cells, boats, monsters
// and their zones, unexplored cells, triggers with and without exitTop, garrisons, heroes, sanctuaries, border gates,
// monoliths, whirlpools, subterranean gates, castle gates, danger maps, limits, the hero in a boat, flying and water
// walking levels, Pathfinding, Nomads, new and resumed searches; types 0..3.
TEST(Diff_Pathfinder_Synthetic) { SyntheticTest(false, 90210, test::Cases(1500)); }

// The same on the test maps after loadMap (the cells, objects and boats of both sides equal): a synthetic hero on
// random cells, towns, players, teleports as in the synthetic test.
TEST(Diff_Pathfinder_Maps) { MapsTest(false, 4242); }

// The AI's own searches (types 4..6) on random clean worlds: the adventure spells (Dimension Door, Fly, Water Walk,
// Summon Boat with boats added, Town Portal), hostile objects and adjacent monsters valued by the image's aiValueOfEvent,
// boats boarded, summoned and bought (aiGetShipCost), quest guards, castle gates with the AI's budget.
TEST(Diff_Pathfinder_AiSynthetic) { SyntheticTest(true, 31337, test::Cases(1500)); }

// The AI's own searches on the test maps.
TEST(Diff_Pathfinder_AiMaps) { MapsTest(true, 2718); }

// The spell helpers and boats of the AI's search on random heroes and worlds: getSpellSchoolLevel, GetSpellExpertise,
// CalculateSpellCost (with and without an opponent), GetSpecialSpellTerrain, findSummonableBoat, canSummonBoat (the boat
// list compared after it: getNewBoatId may add one) and getNewBoatId.
TEST(Diff_Pathfinder_Magic) {
    const std::string game = test::OriginalDir();
    if (game.empty() || !std::filesystem::exists(game + "/Data")) SKIP("no game data");
    MapStand st(game);
    CHECK(st.Ready());
    HeroTablesStand hs(st);
    CHECK(hs.ok);
    ref::CallFast<void>(t::kInitObjTypes);
    uint8_t* g = NewGame();
    const std::vector<HeroState> defaults = DefaultHeroes(g);
    std::mt19937 r(60606);
    int bad = 0, levels = 0, expertise = 0, costs = 0, terrains = 0, magic = 0, finds = 0, summons = 0, canSummon = 0,
        added = 0, newIds = 0, skipped = 0, objectTypes = 0, noPosition = 0;
    int flies = 0, flyMinimum = 0, flyHacked = 0, flyOffMap = 0;
    std::array<int, 6> partials{};
    constexpr ref::Addr kHeroFly = {0x4e5c10, 0};        // thiscall hero::fly(int level) (GOG 0x4e59a0)
    constexpr ref::Addr kFlyAdvManager = {0x6992b8, 0};  // advManager* g_advManager
    std::vector<uint8_t> flyAdv(0x1000, 0);
    auto fail = [&](const std::string& what) {
        if (bad++ < 8) test::Fail(__FILE__, __LINE__, what);
    };
    for (int round = 0; round < 80 && bad < 8; ++round) {
        World w;
        w.types = ImageTypes();
        w.tables = hs.Tables();
        RandomWorld(w, r, defaults, true);
        RandomAi(w, r, &w.body);
        ImageWorld iw;
        iw.Install(g, w, true);
        std::vector<adv::HeroUnder> under(w.heroes.size());
        for (size_t i = 0; i < w.heroes.size(); ++i)
            under[i] = {w.heroes[i].isVisible, w.heroes[i].objectTypeUnder, w.heroes[i].objectBelowFlag};
        const int32_t size = w.body.size;
        for (int k = 0; k < 60 && bad < 8; ++k) {
            const int idx = int(r() % kHeroCount);
            HeroState& h = w.heroes[size_t(idx)];
            RandomHero(h, idx, int32_t(r() % size), int32_t(r() % size), int32_t(r() % (w.body.underground + 1)), false, r);
            RandomAiHero(h, *w.tables.creatures, r);
            if (r() % 4 == 0) {  // a hacked school level (custom editors): past expert, read unchecked
                static const int8_t kHacked[] = {4, 5, 7, 8, 21, 22, 26, 60, 127, -1, -128};
                h.secSkill[14 + r() % 4] = kHacked[r() % std::size(kHacked)];
            }
            if (r() % 10 == 0) {  // no position
                h.x = 0x3ff;
                h.y = 0x3ff;
                h.z = 0xf;
            }
            // ADV-F17 / OORR-Q7-11 (a stream of their own, so the cases above stay as they were): a hacked save's hero
            // with only part of the no-position triple, or x -1 (0x3ff in the 10-bit field) with a valid y and z:
            // getSpecialTerrainObjectType's partial arms (GOG 0x4e4f35 / 0x4e4f3f) and hero::fly's getManaCost
            // (0x4e59eb) read the cell at the wrapped linear index; ours refuses (CellAt) only where that index is
            // outside the cell array, and the image is then not called.
            static test::Stream partialStream(0x4e4f35u);
            const uint32_t partial = partialStream() % 8;
            if (partial == 1) h.x = 0x3ff;
            else if (partial == 2) h.x = 0x3ff, h.y = 0x3ff;
            else if (partial == 3) h.x = -1;
            else if (partial == 4) h.x = 0x3ff, h.z = 0xf;
            partials[size_t(std::min<uint32_t>(partial, 5))] += 1;
            h.isVisible = 0;
            uint8_t* he = g + pf::kHeroes + size_t(idx) * kHeroSize;
            WriteHero(he, h);
            under[size_t(idx)] = {h.isVisible, h.objectTypeUnder, h.objectBelowFlag};
            const std::string who = "round " + std::to_string(round) + " hero " + std::to_string(idx);
            const uint32_t schools = r() % 16;
            const int32_t terrain = int32_t(r() % 13) - 2;
            const int32_t level = adv::SpellSchoolLevel(h, schools, terrain);
            ++levels;
            if (level != ref::CallThis<int32_t>(pf::kSchoolLevel, static_cast<void*>(he), schools, terrain))
                fail(who + ": getSpellSchoolLevel");
            const int32_t spell = r() % 8 == 0 ? 26 : int32_t(r() % 70);
            if (const std::optional<int32_t> e = adv::SpellExpertise(h, spell, terrain, w.tables)) {
                ++expertise;
                if (*e != ref::CallThis<int32_t>(pf::kExpertise, static_cast<void*>(he), spell, terrain))
                    fail(who + ": GetSpellExpertise " + std::to_string(spell));
            }
            int32_t army[14];
            for (int j = 0; j < 7; ++j) {
                army[j] = r() % 3 == 0 ? int32_t(20 + r() % 2) : r() % 2 ? -1 : int32_t(r() % 145);
                army[7 + j] = int32_t(r() % 10);
            }
            const bool opponent = r() % 2;
            const std::optional<int32_t> cost = adv::SpellCost(h, spell, opponent ? army : nullptr, terrain, w.tables);
            if (cost) {
                ++costs;
                if (*cost != ref::CallThis<int32_t>(pf::kSpellCost, static_cast<void*>(he), spell,
                                                    static_cast<void*>(opponent ? army : nullptr), terrain))
                    fail(who + ": CalculateSpellCost " + std::to_string(spell));
            } else {
                ++skipped;
            }
            if (const std::optional<int32_t> t = adv::SpecialSpellTerrain(h, w.body, w.objects, under)) {
                ++terrains;
                magic += *t != -1;
                if (*t != ref::CallThis<int32_t>(pf::kSpellTerrain, static_cast<void*>(he)))
                    fail(who + ": GetSpecialSpellTerrain");
                // OORR-Q7-11 / OORR-Q7-12: hero::fly(level) on both sides (getManaCost(FLY): the special spell
                // terrain above, then CalculateSpellCost's minimum of 1; useSpell): the hacked Air Magic levels past
                // Expert drawn above read Fly's record past m_manaCost[3]. g_advManager is a zeroed (inactive) manager
                // for the call. The hero's mana and flight level compared; ours is put back after.
                static test::Stream flyStream(0x4e59ebu);
                if (flyStream() % 3 == 0) {
                    if (const std::optional<int32_t> fc = adv::SpellCost(h, 6, nullptr, *t, w.tables)) {
                        const int32_t flyLevel = int32_t(flyStream() % 4);
                        const int32_t left = std::max<int32_t>(h.spellPoints - *fc, 0);
                        const uint32_t advWas = *At<uint32_t>(kFlyAdvManager);
                        *At<uint32_t>(kFlyAdvManager) = uint32_t(uintptr_t(flyAdv.data()));
                        ref::CallThis<void>(kHeroFly, static_cast<void*>(he), flyLevel);
                        *At<uint32_t>(kFlyAdvManager) = advWas;
                        int16_t theirMana;
                        std::memcpy(&theirMana, he + 0x18, 2);
                        const int8_t theirLevel = int8_t(he[0x112]);
                        ++flies;
                        flyMinimum += *fc == 1;
                        flyHacked += h.secSkill[15] > 3 || h.secSkill[15] < 0;  // Air Magic
                        flyOffMap += (h.x & 0x3ff) == 0x3ff;
                        if (theirMana != int16_t(left) || theirLevel != int8_t(flyLevel))
                            fail(who + ": hero::fly mana " + std::to_string(theirMana) + "/" + std::to_string(left) +
                                 " level " + std::to_string(theirLevel) + "/" + std::to_string(flyLevel));
                        // Back to the hero ours holds.
                        WriteHero(he, h);
                    }
                }
            } else {
                ++skipped;
            }
            // hero::getSpecialTerrainObjectType (the oor recheck: a hacked save's hero without a position takes its
            // NOTHING arm, GOG 0x4e4f23).
            if (const std::optional<int32_t> o = adv::SpecialTerrainObjectType(h, w.body, w.objects, under)) {
                ++objectTypes;
                noPosition += h.x == 0x3ff && h.y == 0x3ff && h.z == 0xf;
                if (*o != ref::CallThis<int32_t>(pf::kSpecialObjectType, static_cast<void*>(he)))
                    fail(who + ": getSpecialTerrainObjectType");
            } else {
                ++skipped;
            }
            const int32_t found = adv::FindSummonableBoat(h, w.objects.boats, w.ai.playerId);
            ++finds;
            const uint8_t* fb = static_cast<const uint8_t*>(ref::CallThis<void*>(pf::kFindBoat, static_cast<void*>(he)));
            const ImageVec boats = Vec(g + pf::kBoats, 0x28);
            const int32_t theirs = fb ? int32_t((fb - boats.begin) / 0x28) : -1;
            if (found != theirs) fail(who + ": findSummonableBoat " + std::to_string(theirs) + "/" + std::to_string(found));
            const size_t before = w.objects.boats.size();
            const std::optional<bool> can = adv::CanSummonBoat(h, w.body, w.objects, under, w.tables, w.ai.playerId);
            if (!can) {
                ++skipped;
                break;  // our boats may have changed: the world is dropped
            }
            ++summons;
            canSummon += *can;
            added += int(w.objects.boats.size() - before);
            if (*can != (ref::CallThis<uint8_t>(pf::kCanSummonBoat, static_cast<void*>(he)) != 0)) fail(who + ": canSummonBoat");
            if (std::string d = CompareBoats(g, w.objects.boats); !d.empty()) fail(who + ": canSummonBoat " + d);
            if (r() % 10 == 0) {
                ++newIds;
                const int32_t id = adv::NewBoatId(w.objects.boats);
                if (id != ref::CallThis<int32_t>(pf::kNewBoatId, static_cast<void*>(g))) fail(who + ": getNewBoatId");
                if (std::string d = CompareBoats(g, w.objects.boats); !d.empty()) fail(who + ": getNewBoatId " + d);
            }
        }
    }
    MapStand::Use(st.gameObj.data());
    std::printf("  getSpellSchoolLevel %d, GetSpellExpertise %d, CalculateSpellCost %d, GetSpecialSpellTerrain %d (%d magic),"
                " findSummonableBoat %d, canSummonBoat %d (%d yes, %d boats added), getNewBoatId %d, %d not reproduced\n",
                levels, expertise, costs, terrains, magic, finds, summons, canSummon, added, newIds, skipped);
    std::printf("  getSpecialTerrainObjectType %d (%d heroes without a position)\n", objectTypes, noPosition);
    std::printf("  partial positions (ADV-F17): x 0x3ff %d, x and y %d, x -1 %d, x and z %d; hero::fly %d (%d at the "
                "minimum cost 1, %d with Air Magic past Expert, %d off the map)\n",
                partials[1], partials[2], partials[3], partials[4], flies, flyMinimum, flyHacked, flyOffMap);
    CHECK(noPosition > 0);
    NEED_AT_LEAST("hero::fly cases", flies, 20);
    CHECK_EQ(bad, 0);
}

// The AI's costs and quests on random inputs: aiResourceCost (both forms), aiGetShipCost, town::canBuild and
// town::getBuildCost, type_quest::hasExpired and the quests' isSatisfied and getAIPaymentValue (artifact values from the
// image's aiGetValueOfArtifact on both sides).
TEST(Diff_Pathfinder_AiCosts) {
    const std::string game = test::OriginalDir();
    if (game.empty() || !std::filesystem::exists(game + "/Data")) SKIP("no game data");
    MapStand st(game);
    CHECK(st.Ready());
    HeroTablesStand hs(st);
    CHECK(hs.ok);
    ref::CallFast<void>(t::kInitObjTypes);
    uint8_t* g = NewGame();
    const std::vector<HeroState> defaults = DefaultHeroes(g);
    std::mt19937 r(70707);
    int bad = 0, resourceCosts = 0, shipCosts = 0, priced = 0, canBuild = 0, buildable = 0, buildCosts = 0, quests = 0,
        satisfied = 0, payments = 0, expired = 0, skipped = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 8) test::Fail(__FILE__, __LINE__, what);
    };
    // aiGetValueOfArtifact: our port on the image's state (read before each payment).
    aitest::ArtifactValueStand av(hs.exe, hs.Tables());
    CHECK(av.ok);
    int artifacts = 0, artifactsAbove10 = 0;
    const adv::ArtifactValue artifactValue = [&](int32_t art, int32_t player) {
        const std::optional<int32_t> v = av.Value({art, -1}, player);
        ++artifacts;
        artifactsAbove10 += v && *v > 10;
        return v;
    };
    for (int round = 0; round < 60 && bad < 8; ++round) {
        World w;
        w.types = ImageTypes();
        w.tables = hs.Tables();
        w.ai.costs = &hs.db.buildingCosts;
        w.ai.townConstants = &hs.townConstants;
        RandomWorld(w, r, defaults, true);
        if (w.towns.empty()) {
            w.towns.resize(3);
            for (size_t i = 0; i < w.towns.size(); ++i) {
                w.towns[i].number = uint8_t(i);
                w.towns[i].type = uint8_t(r() % 9);
            }
        }
        RandomAi(w, r, &w.body);
        for (int k = 0; k < 12; ++k) {  // more quests than the guards have
            w.objects.quests.push_back(RandomQuest(r));
            adv::QuestState qs;
            qs.defeatedBy = r() % 2 ? r() : 0;
            qs.killer = int32_t(r() % 10) - 1;
            w.questStates.push_back(qs);
        }
        ImageWorld iw;
        iw.Install(g, w, true);
        const std::string where = "round " + std::to_string(round);
        // aiResourceCost.
        for (int k = 0; k < 40; ++k) {
            const int p = int(r() % 8);
            int32_t cost[7];
            for (int32_t& c : cost) c = r() % 4 == 0 ? 0 : int32_t(r() % 20000) - (r() % 10 == 0 ? 10000 : 0);
            const int32_t ours = adv::AiResourceCost(w.ai.players[size_t(p)], cost);
            ++resourceCosts;
            if (ours != ref::CallFast<int32_t>(pf::kResourceCost, static_cast<void*>(g + pf::kPlayers + size_t(p) * pf::kPlayerSize),
                                               static_cast<void*>(cost)) ||
                ours != ref::CallFast<int32_t>(pf::kResourceCostN, p, static_cast<void*>(cost)))
                fail(where + ": aiResourceCost");
        }
        // aiGetShipCost: points at towns' boat cells, at the cells shipyards name, anywhere.
        const int32_t size = w.body.size;
        for (int k = 0; k < 40; ++k) {
            const int idx = int(r() % kHeroCount);
            HeroState& h = w.heroes[size_t(idx)];
            h.owner = int8_t(r() % 10 == 0 ? int(r() % 10) - 1 : int(r() % 8));
            WriteHero(g + pf::kHeroes + size_t(idx) * kHeroSize, h);
            uint32_t p = adv::MakePoint(int32_t(r() % size), int32_t(r() % size), int32_t(r() % (w.body.underground + 1)));
            if (r() % 3 == 0 && !w.towns.empty()) {
                const TownState& t = w.towns[r() % w.towns.size()];
                p = adv::MakePoint(t.boatX, t.boatY, t.z);
            }
            p |= r() % 4 == 0 ? (r() & 0xc000fc00u) : 0;
            const std::optional<int32_t> ours = adv::AiShipCost(w.sw, h, p);
            if (!ours) {
                ++skipped;
                continue;
            }
            ++shipCosts;
            priced += *ours != -200000;
            const int32_t theirs = ref::CallFast<int32_t>(pf::kShipCost, static_cast<void*>(g + pf::kHeroes + size_t(idx) * kHeroSize), 0, p);
            if (*ours != theirs) fail(where + ": aiGetShipCost " + std::to_string(theirs) + "/" + std::to_string(*ours));
        }
        // town::canBuild, town::getBuildCost.
        for (size_t i = 0; i < w.towns.size(); ++i) {
            const TownState& t = w.towns[i];
            uint8_t* te = iw.towns.data() + i * pf::kTownSize;
            const bool owned = t.owner >= 0 && t.owner <= 7;
            const adv::SearchWorld::Player* pl = owned ? &w.sw.players[size_t(t.owner)] : nullptr;
            const h3::game::OwnerTowns ownerTowns{pl ? pl->townCount : int8_t(0), pl ? pl->towns.data() : nullptr};
            for (int k = 0; k < 12; ++k) {
                const int32_t b = r() % 6 == 0 ? (r() % 3 == 0 ? 13 : 6) : r() % 5 == 0 ? 32 : int32_t(r() % 44);
                const std::optional<bool> ours = h3::game::CanBuild(t, b, w.towns, hs.townConstants, w.ai.inTutorial, ownerTowns);
                if (!ours) {
                    ++skipped;
                } else {
                    ++canBuild;
                    buildable += *ours;
                    if (*ours != (ref::CallThis<uint8_t>(pf::kCanBuild, static_cast<void*>(te), int(int16_t(b))) != 0))
                        fail(where + ": canBuild " + std::to_string(b));
                }
                if (const std::optional<h3::game::ResourceCost> c = h3::game::BuildCost(t, b, hs.db.buildingCosts)) {
                    ++buildCosts;
                    int32_t theirs[7] = {};
                    ref::CallThis<void>(pf::kBuildCost, static_cast<void*>(te), b, static_cast<void*>(theirs));
                    if (std::memcmp(theirs, c->r, sizeof theirs) != 0) fail(where + ": getBuildCost " + std::to_string(b));
                }
            }
        }
        // Quests.
        for (size_t i = 0; i < w.objects.quests.size(); ++i) {
            const h3::map::Quest& q = w.objects.quests[i];
            uint8_t* blob = iw.questBlobs[i].data();
            const uint8_t* vt = Ptr(blob);
            for (int k = 0; k < 4; ++k) {
                const int idx = int(r() % kHeroCount);
                HeroState& h = w.heroes[size_t(idx)];
                RandomAiHero(h, *w.tables.creatures, r);
                if (r() % 6 == 0) h.owner = -1;
                for (int a = int(r() % 4); a > 0; --a)
                    (r() % 2 ? h.bodyArtifacts[r() % 19] : h.backpack[r() % 64]) =
                        {q.type == 5 && !q.artifacts.empty() ? q.artifacts[r() % q.artifacts.size()] : int32_t(r() % 144), -1};
                h.level = int16_t(r() % 40);
                for (int8_t& p : h.primarySkill) p = int8_t(r() % 6 == 0 ? r() : r() % 12);
                if (q.type == 6 && !q.creatureTypes.empty() && r() % 2)
                    for (int s = 0; s < 7; ++s)
                        if (r() % 2) {
                            const size_t j = r() % q.creatureTypes.size();
                            h.armyTypes[s] = q.creatureTypes[j];
                            h.armyCounts[s] = int32_t(r() % (q.creatureCounts[j] + 2));
                        }
                uint8_t* he = g + pf::kHeroes + size_t(idx) * kHeroSize;
                WriteHero(he, h);
                const bool owned = h.owner >= 0 && h.owner <= 7;
                const std::optional<bool> ours = adv::QuestIsSatisfied(q, w.questStates[i], h,
                                                                       owned ? &w.ai.players[size_t(h.owner)].resources : nullptr);
                if (!ours) {
                    ++skipped;
                    continue;
                }
                ++quests;
                satisfied += *ours;
                if (*ours != (ref::CallThis<uint8_t>(U32At(vt + 8), static_cast<void*>(blob), static_cast<void*>(he)) != 0))
                    fail(where + ": quest type " + std::to_string(q.type) + " isSatisfied");
            }
            const int32_t player = int32_t(r() % 8);
            av.Read(g);
            av.w.magicTerrain = [&w](const HeroState& hh) {
                return adv::SpecialSpellTerrain(hh, w.body, w.objects, HeroesUnder(w.heroes));
            };
            const std::optional<int32_t> pay =
                adv::QuestAiPaymentValue(q, player, *w.tables.creatures, &w.ai.players[size_t(player)], artifactValue);
            if (!pay) {
                ++skipped;
            } else {
                ++payments;
                if (*pay != ref::CallThis<int32_t>(U32At(vt + 4), static_cast<void*>(blob), player))
                    fail(where + ": quest type " + std::to_string(q.type) + " getAIPaymentValue");
            }
            adv::GameDate d{uint16_t(r() % 9), uint16_t(r() % 6), uint16_t(r() % 12)};
            Put16(g + pf::kDate, d.day);
            Put16(g + pf::kDate + 2, d.week);
            Put16(g + pf::kDate + 4, d.month);
            const bool ex = adv::QuestHasExpired(q, d);
            expired += ex;
            if (ex != (ref::CallThis<uint8_t>(pf::kHasExpired, static_cast<void*>(blob)) != 0)) fail(where + ": hasExpired");
        }
    }
    MapStand::Use(st.gameObj.data());
    std::printf("  aiResourceCost %d, aiGetShipCost %d (%d priced), canBuild %d (%d yes), getBuildCost %d, quests %d "
                "(%d satisfied, %d payments, %d expired; %d artifacts valued, %d above 10), %d not reproduced\n",
                resourceCosts, shipCosts, priced, canBuild, buildable, buildCosts, quests, satisfied, payments, expired, artifacts,
                artifactsAbove10, skipped);
    CHECK_EQ(bad, 0);
    CHECK(artifactsAbove10 > 0);
}
