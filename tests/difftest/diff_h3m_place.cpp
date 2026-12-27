// Diff test of the object placement (h3/map/h3m_place.*, spec re/notes/h3m.md §4.4): NewfullMap::placeObject(i, flag)
// for every object, then initializeShipyardBoatPositions, on the test maps and on synthetic maps.
//
// Maps: the input is the image's own state after reading — cells from NewfullMap::init + readMapLayer, the objects from
// its readObject (guarded as in Diff_H3m_Events: template index inside the list, fewer seer huts than names), the boats
// —, copied into ours; the template DEFs come from both resource managers (H3LoadedDef::Load in the image, LoadDef
// here). Both sides then place the same objects, and every cell (drawing list in order, flags, object type and subtype,
// data, drawn object), every object and every boat are compared. resolveRandomDwellings (which runs before the
// placement in NewfullMap::read; h3m_resolve.*) is not run here: random dwellings are placed as read.
#include <array>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/h3m_stand.h"
#include "difftest/throw_catch.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_objects.h"
#include "h3/map/h3m_place.h"
#include "h3/map/h3m_scenario.h"
#include "h3/res/def.h"
#include "h3/res/gzip.h"
#include "h3/res/loader.h"
#include "test.h"
#include "difftest/leak_trace.h"

using namespace h3::map;
using namespace h3mtest;

namespace {
namespace p {
constexpr ref::Addr kPlaceObject = {0x506170, 0x505e60};    // thiscall NewfullMap::placeObject(int index, int flag)
constexpr ref::Addr kCalculateCellExtra = {0x506060, 0x505d50};  // thiscall NewfullMap::calculateCellExtra(cell, flag)
constexpr ref::Addr kShipyardBoats = {0x501430, 0x501150};  // thiscall NewfullMap::initializeShipyardBoatPositions()
constexpr ref::Addr kReadObject = {0x503450, 0x503140};     // thiscall NewfullMap::readObject(file, CObject*, version)
constexpr ref::Addr kGameCtor = {0x4cdbe0, 0x4cdce0};       // thiscall game::game()
constexpr ref::Addr kNew = {0x617492, 0x616532};            // cdecl operator new(size)
constexpr ref::Addr kSrand = {0x61841f, 0x6174af};          // cdecl srand(seed)
constexpr ref::Addr kDefLoad = {0x55c9c0, 0x55c7a0};        // H3LoadedDef::Load: ECX = name
constexpr ref::Addr kInitSeerHut = {0x56c6b0, 0x56c3e0};    // fastcall() -> u8: seerhut.txt
constexpr ref::Addr kSeerNamesPtr = {0x69e780, 0x69eb30};   // vector<string>* of seer names
constexpr ref::Addr kSeerNames = {0x69fb08, 0x69eb20};      // the vector itself
constexpr ref::Addr kLobbyHeroes = {0x69fb80, 0x69eb9c};    // i32[8]: heroes chosen in the lobby
constexpr uint32_t kTownType = 0x1f6b0;                     // game -> playersInfo.townType[8]
constexpr uint32_t kHeroMaybe = 0x1f844;                    // game -> playersInfo.heroMaybe[8]
constexpr uint32_t kFullMap = 0x1fb70;                      // game -> NewfullMap
constexpr uint32_t kVersion = 0x1f86c;                      // game -> mapInfo.version
constexpr uint32_t kBoats = 0x4e3b8;                        // game -> vector<type_obscuring_object> (0x28)
}  // namespace p

int32_t I32At(const uint8_t* q) { return int32_t(U32At(q)); }
uint16_t U16At(const uint8_t* q) { return uint16_t(q[0] | q[1] << 8); }
void PutU32(uint8_t* q, uint32_t v) { std::memcpy(q, &v, 4); }

struct ImageVec {
    const uint8_t* begin = nullptr;
    size_t count = 0;
    const uint8_t* At(size_t i, size_t elem) const { return begin + i * elem; }
};
ImageVec Vec(const uint8_t* v, size_t elem) {
    const uint8_t* b = Ptr(v + 4);
    const uint8_t* e = Ptr(v + 8);
    return {b, b ? size_t(e - b) / elem : 0};
}

// A new block of n zeroed elements in the image's heap as the VC6 vector at v (begin, end, capacity).
uint8_t* NewImageVector(uint8_t* v, size_t n, size_t elem) {
    uint8_t* b = static_cast<uint8_t*>(ref::CallCdecl<void*>(p::kNew, unsigned(n * elem + 4)));
    leaktrace::Track(b);
    std::memset(b, 0, n * elem + 4);
    PutU32(v + 4, uint32_t(uintptr_t(b)));
    PutU32(v + 8, uint32_t(uintptr_t(b + n * elem)));
    PutU32(v + 12, uint32_t(uintptr_t(b + n * elem)));
    return b;
}

uint8_t* NewGame() {
    uint8_t* g = static_cast<uint8_t*>(ref::CallCdecl<void*>(p::kNew, unsigned(a::kGameSize)));
    std::memset(g, 0, a::kGameSize);
    ref::CallThis<void*>(p::kGameCtor, static_cast<void*>(g));
    leaktrace::TrackObject(g, leaktrace::kGameDtor);  // destroyed after the test (leak_trace.h)
    return g;
}

// The image's template list (+0x00) from ours (the fields the readers and the placement use).
void SetTemplates(uint8_t* fm, const std::vector<ObjectTemplate>& templates) {
    uint8_t* templ = NewImageVector(fm, templates.size(), 0x44);
    for (size_t i = 0; i < templates.size(); ++i) {
        uint8_t* e = templ + i * 0x44;
        const ObjectTemplate& tp = templates[i];
        e[0x10] = tp.width;
        e[0x11] = tp.height;
        std::memcpy(e + 0x14, &tp.colors, 8);
        std::memcpy(e + 0x1C, &tp.passability, 8);
        std::memcpy(e + 0x24, &tp.shadow, 8);
        std::memcpy(e + 0x2C, &tp.entrances, 8);
        std::memcpy(e + 0x38, &tp.type, 4);
        std::memcpy(e + 0x3C, &tp.subtype, 4);
        e[0x40] = tp.flat;
    }
}

// What NewfullMap::read clears before reading objects: end := begin (the elements are leaked).
void ClearLists(uint8_t* game, uint8_t* fm) {
    auto clear = [](uint8_t* v) { std::memcpy(v + 8, v + 4, 4); };
    for (uint32_t off : {0x30u, 0x40u, 0x50u, 0x60u, 0x70u, 0x80u, 0x90u, 0xA0u, 0xB0u, 0xC0u}) clear(fm + off);
    for (uint32_t off : {0x21610u, 0x94u, 0x4e378u, 0x4e388u, 0x4e398u, 0x4e3a8u, 0x4e3b8u, 0x1f680u, 0x4e3c8u, 0x4e3d8u,
                         0x4e7bcu})
        clear(game + off);
}

// initializeSeerHutText appends the names to the global vector on every call, and TSeerHut::read corrupts the heap
// with more than 128 names (as in Diff_H3m_Events): while this object lives the vector starts empty, afterwards the
// previous one is back.
struct OwnSeerNames {
    OwnSeerNames() : vec(At<uint8_t>(p::kSeerNames)) {
        std::memcpy(saved, vec + 4, 12);
        std::memset(vec + 4, 0, 12);
    }
    ~OwnSeerNames() { std::memcpy(vec + 4, saved, 12); }
    uint8_t* vec;
    uint8_t saved[12];
};

// Image state -> ours.
MapCell FromImageCell(const uint8_t* c) {
    MapCell m;
    m.setup = U32At(c);
    m.terrain = c[4];
    m.terrainSprite = c[5];
    m.river = c[6];
    m.riverSprite = c[7];
    m.road = c[8];
    m.roadSprite = c[9];
    m.flags = U16At(c + 0xC);
    const ImageVec d = Vec(c + 0xE, 4);
    for (size_t k = 0; k < d.count; ++k) {
        const uint8_t* e = d.At(k, 4);
        m.draws.push_back({U16At(e), e[2], e[3]});
    }
    m.objectType = I32At(c + 0x1E);
    m.objectSubtype = int16_t(U16At(c + 0x22));
    m.drawnObject = U16At(c + 0x24);
    return m;
}
void PullCells(const uint8_t* fm, MapBody& m) {
    const uint8_t* cells = Ptr(fm + 0xD0);
    m.size = I32At(fm + 0xD4);
    m.underground = fm[0xD8];
    m.cells.resize(U32At(cells - 4));
    for (size_t i = 0; i < m.cells.size(); ++i) m.cells[i] = FromImageCell(cells + i * kCellSize);
}
Boat FromImageBoat(const uint8_t* e) {
    Boat b;
    b.x = U16At(e);
    b.y = U16At(e + 2);
    b.z = U16At(e + 4);
    b.obscuring = e[6];
    const uint32_t packed = U32At(e + 7);
    b.px = uint16_t(packed & 0x3FF);
    b.py = uint16_t((packed >> 16) & 0x3FF);
    b.pz = uint8_t((packed >> 26) & 0xF);
    b.cellObjectType = I32At(e + 0xC);
    b.cellEntrance = e[0x10];
    b.cellSetup = U32At(e + 0x14);
    b.active = e[0x18];
    b.index = e[0x19];
    b.subtype = e[0x1A];
    b.unknown1b = e[0x1B];
    b.owner = e[0x1C];
    b.hero = I32At(e + 0x20);
    b.unknown24 = e[0x24];
    return b;
}
void PullBoats(const uint8_t* game, std::vector<Boat>& boats) {
    const ImageVec v = Vec(game + p::kBoats, 0x28);
    boats.clear();
    for (size_t i = 0; i < v.count; ++i) boats.push_back(FromImageBoat(v.At(i, 0x28)));
}
MapObject FromImageObject(const uint8_t* co) {
    MapObject o;
    o.setup = U32At(co);
    o.x = co[4];
    o.y = co[5];
    o.z = co[6];
    o.templateIndex = U16At(co + 8);
    o.random = co[0xA];
    return o;
}

std::string Draws(const std::vector<ObjectDraw>& d) {
    std::string s;
    for (const ObjectDraw& e : d) s += " " + std::to_string(e.object) + "/" + std::to_string(e.tile) + "/" + std::to_string(e.layer);
    return s;
}

// Everything the placement writes: the cells, the objects' data, the boats.
std::string CompareState(const MapBody& m, const MapObjects& s, const uint8_t* game, const uint8_t* fm) {
    const uint8_t* cells = Ptr(fm + 0xD0);
    if (!cells || U32At(cells - 4) != m.cells.size()) return "cell count";
    for (size_t i = 0; i < m.cells.size(); ++i) {
        const MapCell theirs = FromImageCell(cells + i * kCellSize);
        const MapCell& ours = m.cells[i];
        std::string what;
        if (theirs.setup != ours.setup) what += " setup " + std::to_string(theirs.setup) + "/" + std::to_string(ours.setup);
        if (theirs.flags != ours.flags) what += " flags " + std::to_string(theirs.flags) + "/" + std::to_string(ours.flags);
        if (theirs.objectType != ours.objectType)
            what += " type " + std::to_string(theirs.objectType) + "/" + std::to_string(ours.objectType);
        if (theirs.objectSubtype != ours.objectSubtype) what += " subtype";
        if (theirs.drawnObject != ours.drawnObject)
            what += " drawn " + std::to_string(theirs.drawnObject) + "/" + std::to_string(ours.drawnObject);
        if (!(theirs.draws == ours.draws)) what += " draws [" + Draws(theirs.draws) + " ] vs [" + Draws(ours.draws) + " ]";
        if (std::memcmp(&theirs.terrain, &ours.terrain, 6) != 0) what += " terrain";
        if (!what.empty()) {
            const size_t n = size_t(m.size) * size_t(m.size);
            return "cell " + std::to_string(i % size_t(m.size)) + "," + std::to_string((i % n) / size_t(m.size)) + "," +
                   std::to_string(i / n) + ":" + what;
        }
    }
    const ImageVec objs = Vec(fm + 0x10, 12);
    if (objs.count != s.objects.size()) return "object count";
    for (size_t i = 0; i < s.objects.size(); ++i) {
        const MapObject o = FromImageObject(objs.At(i, 12));
        const MapObject& q = s.objects[i];
        if (o.setup != q.setup || o.x != q.x || o.y != q.y || o.z != q.z || o.templateIndex != q.templateIndex)
            return "object " + std::to_string(i);
    }
    const ImageVec boats = Vec(game + p::kBoats, 0x28);
    if (boats.count != s.boats.size()) return "boat count";
    for (size_t i = 0; i < s.boats.size(); ++i) {
        const Boat t = FromImageBoat(boats.At(i, 0x28));
        const Boat& b = s.boats[i];
        // The position bitfields only matter while the boat obscures a cell (bits 10..15 and 30..31 are stack garbage).
        if (t.x != b.x || t.y != b.y || t.z != b.z || t.obscuring != b.obscuring ||
            (b.obscuring && (t.px != b.px || t.py != b.py || t.pz != b.pz)) || t.cellObjectType != b.cellObjectType ||
            t.cellEntrance != b.cellEntrance || t.cellSetup != b.cellSetup || t.active != b.active || t.index != b.index ||
            t.subtype != b.subtype || t.owner != b.owner || t.hero != b.hero)
            return "boat " + std::to_string(i);
    }
    return {};
}

// Statistics of the placed cells.
struct Stats {
    long long cells = 0, draws = 0, entrances = 0, blocked = 0, animated = 0, holes = 0, events = 0, shipyards = 0,
              boatCells = 0, multi = 0, boatsOverObjects = 0, rockDig = 0, shipyardObjects = 0, shipyardObjectsUnset = 0;
    void Add(const MapBody& m, const MapObjects& s) {
        for (const Boat& b : s.boats)  // lifted and put back by calculateCellExtra
            if (b.obscuring && b.cellObjectType != 0 && b.cellObjectType != 3) ++boatsOverObjects;
        for (const MapObject& o : s.objects)
            if (o.templateIndex < s.templates.size() && s.templates[o.templateIndex].type == 87) {
                ++shipyardObjects;
                shipyardObjectsUnset += (o.setup & 0xFFFF00) == 0xFFFF00;
            }
        for (const MapCell& c : m.cells) {
            ++cells;
            draws += static_cast<long long>(c.draws.size());
            multi += c.draws.size() > 1;
            if (c.flags & 0x1000) ++entrances;
            if (c.drawnObject != 0xFFFF && (c.flags & 0x100)) ++blocked;
            if (c.objectType == 124) ++holes;
            if (c.objectType == 26) ++events;
            if (c.objectType == 8) ++boatCells;
            if (c.objectType == 87 && (c.setup & 0xFFFF00) != 0xFFFF00) ++shipyards;
            if (!c.draws.empty() && (c.flags & 0x80)) ++animated;
            if (c.terrain == 9 && (c.flags & 0x40)) ++rockDig;  // recalculated rock: "can dig" set again
        }
    }
    void Print() const {
        std::printf("  cells %lld: draw records %lld (%lld cells with several), entrances %lld, blocked by an object %lld, "
                    "animated %lld, holes %lld, events %lld, boats %lld (%lld over an object), rock with can-dig %lld; "
                    "shipyard cells with a boat position %lld, shipyard objects %lld (%lld without one)\n",
                    cells, draws, multi, entrances, blocked, animated, holes, events, boatCells, boatsOverObjects, rockDig,
                    shipyards, shipyardObjects, shipyardObjectsUnset);
    }
};

// The template DEFs of both sides, loaded once per name and released at the end.
struct Sprites {
    explicit Sprites(h3::res::ResourceContext& rc) : rc(rc) {}
    ~Sprites() {
        for (auto& kv : loaded) {
            if (kv.second.first) {
                uint8_t* r = static_cast<uint8_t*>(kv.second.first);
                ref::CallThis<void>(U32At(Ptr(r) + 4), static_cast<void*>(r));  // vftable slot 1: release
            }
            if (kv.second.second) rc.cache->Release(kv.second.second);
        }
    }
    // Ours first: a DEF ours does not load (missing or corrupt) is NULL on both sides.
    std::pair<void*, h3::res::Def*> Get(const std::string& name) {
        auto it = loaded.find(name);
        if (it == loaded.end()) {
            h3::res::Def* ours = h3::res::LoadDef(rc, name.c_str());
            void* theirs = ours ? ref::CallThis<void*>(p::kDefLoad, name.c_str()) : nullptr;
            if (ours && !theirs) {
                rc.cache->Release(ours);
                ours = nullptr;
            }
            it = loaded.emplace(name, std::make_pair(theirs, ours)).first;
        }
        return it->second;
    }
    h3::res::ResourceContext& rc;
    std::map<std::string, std::pair<void*, h3::res::Def*>> loaded;
};

// Our reading up to the first object: header and loadMap data, cells, templates, object count.
struct Parsed {
    MapHeader h;
    ScenarioState scenario;
    MapBody body;
    std::vector<ObjectTemplate> templates;
    uint32_t objectCount = 0;
    size_t bodyAt = 0, objectsAt = 0;
};
bool ParseToObjects(const std::vector<uint8_t>& bytes, const TraitTables& t, const TemplateContext& tctx, Parsed& q) {
    MemoryMapFile f(bytes);
    ScenarioReadContext c;
    c.artifacts = &t.arts;
    c.spells = &t.spells;
    q.scenario.heroMayBeHiredBy.fill(0xFF);
    if (ReadScenario(f, q.h, q.scenario, c) != ScenarioResult::Ok) return false;
    q.bodyAt = f.Position();
    if (!InitMapBody(q.body, q.h.Size(), q.h.U8(0x1C))) return false;
    if (ReadMapLayer(f, q.body, 0) < 0) return false;
    if (q.body.underground && ReadMapLayer(f, q.body, 1) < 0) return false;
    uint32_t n = 0;
    if (f.Read(&n, 4) != 4) return false;
    q.templates.resize(n);
    for (uint32_t i = 0; i < n; ++i) {
        const int r = ReadObjectTemplate(f, q.templates[i], tctx);
        if (r != 1 && r != kTemplateNoMask) return false;
    }
    if (f.Read(&q.objectCount, 4) != 4) return false;
    q.objectsAt = f.Position();
    return true;
}
}  // namespace

TEST(Diff_H3m_Place) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    MapStand st(game);
    CHECK(st.Ready());
    ref::CallCdecl<void>(a::kArtMasksCtor);
    ref::CallCdecl<void>(a::kArtCombosCtor);
    CHECK_EQ(int(ref::CallFast<uint8_t>(a::kInitArtifacts)), 1);
    CHECK_EQ(int(ref::CallFast<uint8_t>(a::kInitSpells)), 1);
    ref::CallFast<void>(t::kInitObjTypes);
    CHECK_EQ(int(ref::CallFast<uint8_t>(t::kInitAdvObjNames)), 1);
    const OwnSeerNames seer;
    CHECK_EQ(int(ref::CallFast<uint8_t>(p::kInitSeerHut)), 1);
    *At<uint32_t>(p::kSeerNamesPtr) = uint32_t(p::kSeerNames);
    const size_t seerNames = Vec(seer.vec, 0x10).count;
    CHECK(ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&RecordMessageBox)));
    TraitTables traits;
    std::vector<h3::game::ObjectTypeTraits> types(h3::game::kObjectTypeCount);
    const uint8_t* settings = Ptr(At<const uint8_t>(t::kObjSettings));
    for (int i = 0; i < h3::game::kObjectTypeCount; ++i) types[size_t(i)].id = I32At(settings + 0x10 * i + 8);
    TemplateContext tctx;
    tctx.lods = &st.set;
    tctx.types = &types;

    uint8_t* g = NewGame();
    MapStand::Use(g);
    uint8_t* fm = g + p::kFullMap;
    Sprites sprites(st.rc);
    Stats stats;
    int bad = 0, read = 0, placedMaps = 0, prefixMaps = 0, skippedMaps = 0, placeStops = 0;
    long long placed = 0;
    std::vector<std::string> notes;
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::vector<uint8_t> bytes = gz.Data();
        Parsed q;
        if (!ParseToObjects(bytes, traits, tctx, q)) continue;
        ++read;
        const std::string name = maps[mi].filename().string();
        const int32_t version = q.h.Version();
        const int32_t size = q.h.Size();

        // Image state for this map (as in Diff_H3m_Events).
        std::memcpy(g + p::kVersion, &version, 4);
        const int32_t mapKind = 2;
        std::memcpy(g + a::kMapKind, &mapKind, 4);
        At<int32_t>(a::kMapSize)[0] = At<int32_t>(a::kMapSize)[1] = size;
        std::memcpy(g + 0x4a, q.scenario.disabledSpells.data(), q.scenario.disabledSpells.size());
        std::memcpy(g + 0x4e658, q.scenario.bannedSkills.data(), q.scenario.bannedSkills.size());
        for (int k = 0; k < 8; ++k) {
            At<int32_t>(p::kLobbyHeroes)[k] = -1;
            const int32_t town = 0, none = -1;
            std::memcpy(g + p::kTownType + 4 * k, &town, 4);
            std::memcpy(g + p::kHeroMaybe + 4 * k, &none, 4);
        }
        std::memcpy(g + 0x4df18, q.scenario.heroOwner.data(), q.scenario.heroOwner.size());
        std::memcpy(g + 0x4dfb4, q.scenario.heroMayBeHiredBy.data(), 4 * q.scenario.heroMayBeHiredBy.size());
        const size_t nt = q.templates.size();
        SetTemplates(fm, q.templates);
        ClearLists(g, fm);
        {
            MemoryMapFile cells(std::vector<uint8_t>(bytes.begin() + ptrdiff_t(q.bodyAt), bytes.end()));
            ref::CallThis<void>(a::kMapInit, static_cast<void*>(fm), size, uint32_t(q.h.U8(0x1C)));
            for (int level = 0; level < (q.body.underground ? 2 : 1); ++level)
                ref::CallThis<int>(a::kReadMapLayer, static_cast<void*>(fm), static_cast<MapFile*>(&cells), size, level);
        }

        // The image reads the objects into its own list. A map that runs out of seer names is placed up to that hut; a
        // failed read or a template index past the list (the two Chinese maps desynchronize) skips the map.
        const std::vector<uint8_t> rest(bytes.begin() + ptrdiff_t(q.objectsAt), bytes.end());
        MemoryMapFile objFile(rest);
        uint8_t* cobj = NewImageVector(fm + 0x10, q.objectCount, 12);
        uint32_t n = 0;
        std::string stop;
        bool skip = false;
        for (; n < q.objectCount; ++n) {
            const size_t pos = objFile.Position();
            if (pos + 7 > rest.size()) {
                stop = "cut in the objects";
                skip = true;
                break;
            }
            const uint32_t ti = U32At(rest.data() + pos + 3) & 0xFFFF;
            if (ti >= nt) {
                stop = "template index past the list";
                skip = true;
                break;
            }
            if (q.templates[ti].type == 83 && Vec(fm + 0x60, 0x13).count >= seerNames) {
                stop = "more seer huts than names";  // rand() % 0 in TSeerHut::read
                break;
            }
            uint8_t* co = cobj + 12 * n;
            std::memset(co, 0xFF, 7);
            co[8] = co[9] = 0xFF;
            ref::CallCdecl<void>(p::kSrand, uint32_t(mi * 1000003u + n));
            if (ref::CallThis<int>(p::kReadObject, static_cast<void*>(fm), static_cast<MapFile*>(&objFile),
                                   static_cast<void*>(co), version) < 0) {
                stop = "read failed";
                skip = true;
                break;
            }
        }
        if (!stop.empty()) notes.push_back(name + " object " + std::to_string(n) + ": " + stop + (skip ? " (skipped)" : ""));
        if (skip) {
            ++skippedMaps;
            continue;
        }
        prefixMaps += n < q.objectCount;
        PutU32(fm + 0x18, uint32_t(uintptr_t(cobj + 12 * n)));  // the objects read

        // Ours := the image's state; the template DEFs on both sides.
        MapObjects s;
        s.templates = q.templates;
        for (uint32_t i = 0; i < n; ++i) s.objects.push_back(FromImageObject(cobj + 12 * i));
        PullBoats(g, s.boats);
        MapBody body;
        PullCells(fm, body);
        uint8_t* imageDefs = NewImageVector(fm + 0x20, nt, 4);
        for (size_t i = 0; i < nt; ++i) {
            const auto d = sprites.Get(q.templates[i].defName);
            s.templateDefs.push_back(d.second);
            PutU32(imageDefs + 4 * i, uint32_t(uintptr_t(d.first)));
        }

        PlaceContext pc;
        pc.body = &body;
        pc.mapWidth = pc.mapHeight = size;
        bool stopped = false;
        for (uint32_t i = 0; i < n; ++i) {
            if (PlaceObject(i, 1, s, pc) != 0) {
                notes.push_back(name + " object " + std::to_string(i) + ": placement not reproduced");
                stopped = true;
                break;
            }
            ref::CallThis<int>(p::kPlaceObject, static_cast<void*>(fm), i, 1);
            ++placed;
        }
        std::memcpy(fm + 0x28, fm + 0x24, 4);  // the DEF pointers belong to Sprites
        if (stopped) {
            ++placeStops;
            continue;
        }
        CHECK_EQ(InitializeShipyardBoatPositions(body, size, size), 0);
        ref::CallThis<void>(p::kShipyardBoats, static_cast<void*>(fm));
        ++placedMaps;
        const std::string diff = CompareState(body, s, g, fm);
        if (!diff.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": " + diff);
        stats.Add(body, s);
    }
    PurgeRefCache("objnames.txt");
    PurgeRefCache("seerhut.txt");
    MapStand::Use(st.gameObj.data());
    size_t missingDefs = 0;
    for (const auto& kv : sprites.loaded) missingDefs += kv.second.second == nullptr;
    std::printf("  %d maps read, %d placed and compared (%d up to a seer hut without a name; %lld objects), %d skipped, "
                "%d with placement not reproduced; %zu template DEF names (%zu not loaded)\n",
                read, placedMaps, prefixMaps, placed, skippedMaps, placeStops, sprites.loaded.size(), missingDefs);
    stats.Print();
    for (const std::string& x : notes) std::printf("  %s\n", x.c_str());
    CHECK_EQ(bad, 0);
    CHECK_EQ(placeStops, 0);
}

namespace {
// A stand-in for an H3LoadedDef with the fields calcCellExtra reads (groups +0x1C, groupCount +0x28, activeGroups
// +0x2C, groups[0]->count), and ours with the same group 0.
struct FakeDef {
    void* theirs = nullptr;
    std::unique_ptr<h3::res::Def> ours;
};
FakeDef MakeFakeDef(std::mt19937& rng) {
    static const uint32_t kTypes[] = {0x43, 0x43, 0x43, 0x49, 0x48};  // 1, 1, 1, 5 and 0 groups
    FakeDef f;
    f.ours = std::make_unique<h3::res::Def>("fake", kTypes[rng() % 5], 32, 32);
    const int32_t groups = int32_t(f.ours->groups.size());
    const bool active = rng() % 5 != 0;
    const uint32_t frames = std::array<uint32_t, 5>{0, 1, 1, 2, 7}[rng() % 5];
    if (groups > 0) {
        f.ours->groups[0].active = active;
        f.ours->groups[0].capacity = frames;
        f.ours->groups[0].frames.assign(frames, nullptr);
    }
    auto block = [](unsigned size) {
        uint8_t* b = static_cast<uint8_t*>(ref::CallCdecl<void*>(p::kNew, size));
        std::memset(b, 0, size);
        return b;
    };
    uint8_t* d = block(0x40);
    uint8_t* grp = block(0x10);
    uint8_t* groupPtrs = block(0x20);
    uint8_t* activeArr = block(0x20);
    PutU32(grp, frames);
    PutU32(groupPtrs, uint32_t(uintptr_t(grp)));
    PutU32(activeArr, active ? 1u : 0u);
    PutU32(d + 0x1C, uint32_t(uintptr_t(groupPtrs)));
    PutU32(d + 0x28, uint32_t(groups));
    PutU32(d + 0x2C, uint32_t(uintptr_t(activeArr)));
    f.theirs = d;
    return f;
}
}  // namespace

// Synthetic maps: small maps (many overlaps), templates of every special type with random masks (some larger than the
// 8×6 mask, some with a zero or negative width), objects partly outside the map, boats (read by the image's readObject
// and taken over), flag 0 and 1, shipyards near water, DEF stand-ins with 0..7 frames in group 0.
TEST(Diff_H3m_PlaceSynthetic) {
    const std::string game = test::OriginalDir();
    if (game.empty() || !std::filesystem::exists(game + "/Data")) SKIP("no game data");
    MapStand st(game);
    CHECK(st.Ready());
    uint8_t* g = NewGame();
    MapStand::Use(g);
    uint8_t* fm = g + p::kFullMap;
    std::mt19937 rng(4242);
    const int32_t kTypes[] = {26, 26, 87, 87, 87, 124, 124, 17, 20, 33, 42, 53, 77, 98, 5, 6, 54, 79, 101, 113,
                              36, 34, 70, 214, 8, 62, 0, 3, 116, 118};
    std::vector<FakeDef> fakes;
    for (int i = 0; i < 200; ++i) fakes.push_back(MakeFakeDef(rng));
    Stats stats;
    int bad = 0, runs = 0, compared = 0, bigStops = 0, townStops = 0, otherStops = 0;
    int f08Cases = 0, f08Throws = 0, f08Bad = 0;
    long long placed = 0;
    for (int iter = 0; iter < test::Cases(20000); ++iter) {
        const int32_t size = int32_t(2 + rng() % 14);
        const uint8_t underground = uint8_t(rng() % 2);
        const int levels = underground ? 2 : 1;
        At<int32_t>(a::kMapSize)[0] = At<int32_t>(a::kMapSize)[1] = size;
        const int32_t version = kVersionSoD;
        std::memcpy(g + p::kVersion, &version, 4);

        // Cells through the image's readers: much water (shipyards, boats), some rock, coast flags.
        std::vector<uint8_t> layer;
        for (int k = 0; k < levels * size * size; ++k) {
            const uint32_t r = rng() % 10;
            layer.push_back(uint8_t(r < 4 ? 8 : r == 4 ? 9 : rng() % 8));
            layer.push_back(uint8_t(rng() % 40));
            layer.push_back(uint8_t(rng() % 6 == 0 ? 1 + rng() % 4 : 0));
            layer.push_back(uint8_t(rng()));
            layer.push_back(uint8_t(rng() % 6 == 0 ? 1 + rng() % 3 : 0));
            layer.push_back(uint8_t(rng()));
            layer.push_back(uint8_t(rng()));
        }
        ClearLists(g, fm);
        {
            MemoryMapFile cells(layer);
            ref::CallThis<void>(a::kMapInit, static_cast<void*>(fm), size, uint32_t(underground));
            for (int level = 0; level < levels; ++level)
                ref::CallThis<int>(a::kReadMapLayer, static_cast<void*>(fm), static_cast<MapFile*>(&cells), size, level);
        }

        // Templates and their DEF stand-ins.
        MapObjects s;
        const int nt = 1 + int(rng() % 12);
        for (int i = 0; i < nt; ++i) {
            ObjectTemplate t;
            t.type = kTypes[rng() % (sizeof kTypes / sizeof kTypes[0])];
            t.subtype = int32_t(rng() % 9);
            t.width = uint8_t(1 + rng() % 8);
            t.height = uint8_t(1 + rng() % 6);
            const uint32_t big = rng() % 150;
            if (big == 0) t.width = uint8_t(9 + rng() % 3);  // larger than the mask: not reproduced
            else if (big == 1) t.height = 7;
            else if (big == 2) t.width = 0;
            else if (big == 3) t.width = 0x90;  // negative: nothing to place
            t.flat = uint8_t(rng() % 8 == 0);
            uint64_t pass = 0;
            for (int bit = 0; bit < 48; ++bit)
                if (rng() % 3 != 0) pass |= 1ull << bit;
            if (rng() % 4 == 0) pass = 0xFFFFFFFFFFFFull;
            if (rng() % 6 == 0) pass = 0;
            t.passability = pass;
            uint64_t ent = 0;
            const uint32_t k = rng() % 4;
            if (k == 1) ent = 1ull << (47 - (rng() % 3));
            else if (k == 2) ent = 1ull << (rng() % 48);
            else if (k == 3) ent = (uint64_t(rng()) << 32 | rng()) & 0xFFFFFFFFFFFFull & (uint64_t(rng()) << 32 | rng());
            t.entrances = ent;
            if (t.type == 8) {  // boats: an entrance at the bottom right, so findTrigger finds a cell inside the map
                t.width = uint8_t(1 + rng() % 2);
                t.height = uint8_t(1 + rng() % 2);
                t.entrances = 1ull << 47;
            }
            s.templates.push_back(t);
        }
        SetTemplates(fm, s.templates);
        uint8_t* imageDefs = NewImageVector(fm + 0x20, s.templates.size(), 4);
        for (size_t i = 0; i < s.templates.size(); ++i) {
            const FakeDef& f = fakes[rng() % fakes.size()];
            s.templateDefs.push_back(f.ours.get());
            PutU32(imageDefs + 4 * i, uint32_t(uintptr_t(f.theirs)));
        }

        // Objects: boats are read by the image (findTrigger, createBoat, obscureCell), the others written directly.
        const uint32_t n = 1 + rng() % 40;
        uint8_t* cobj = NewImageVector(fm + 0x10, n, 12);
        for (uint32_t i = 0; i < n; ++i) {
            uint8_t* co = cobj + 12 * i;
            const uint32_t ti = rng() % uint32_t(s.templates.size());
            const bool inside = rng() % 3 != 0;
            const uint8_t x = uint8_t(inside ? rng() % uint32_t(size) : rng() % uint32_t(size + 8));
            const uint8_t y = uint8_t(inside ? rng() % uint32_t(size) : rng() % uint32_t(size + 8));
            const uint8_t z = uint8_t(rng() % uint32_t(levels));
            if (s.templates[ti].type == 8 && x < size && y < size) {
                std::vector<uint8_t> b = {x, y, z, uint8_t(ti), uint8_t(ti >> 8), 0, 0, 0, 0, 0, 0, 0};
                MemoryMapFile f(b);
                std::memset(co, 0xFF, 7);
                co[8] = co[9] = 0xFF;
                ref::CallThis<int>(p::kReadObject, static_cast<void*>(fm), static_cast<MapFile*>(&f), static_cast<void*>(co),
                                   version);
                continue;
            }
            PutU32(co, rng() % 3 == 0 ? 0xFFFFFFFFu : uint32_t(rng()));
            co[4] = x;
            co[5] = y;
            co[6] = z;
            co[8] = uint8_t(ti);
            co[9] = uint8_t(ti >> 8);
        }

        for (uint32_t i = 0; i < n; ++i) s.objects.push_back(FromImageObject(cobj + 12 * i));
        PullBoats(g, s.boats);
        MapBody body;
        PullCells(fm, body);
        PlaceContext pc;
        pc.body = &body;
        pc.mapWidth = pc.mapHeight = size;
        ++runs;
        bool stopped = false;
        for (uint32_t i = 0; i < n; ++i) {
            const uint8_t flag = uint8_t(rng() % 4 != 0);
            if (PlaceObject(i, flag, s, pc) != 0) {
                const ObjectTemplate& t = s.templates[s.objects[i].templateIndex];
                stopped = true;
                // A boat put back over a town entrance (obscureCell writes into the town) has just saved it.
                bool town = false;
                for (const Boat& b : s.boats) town = town || (b.obscuring && b.cellObjectType == 98 && b.cellEntrance);
                if (int8_t(t.width) > 8 || int8_t(t.height) > 6) ++bigStops;
                else if (town) ++townStops;
                else if (otherStops++ < 8)
                    test::Fail(__FILE__, __LINE__, "iteration " + std::to_string(iter) + " object " + std::to_string(i) +
                                                       ": not reproduced for an unexpected reason");
                break;
            }
            ref::CallThis<int>(p::kPlaceObject, static_cast<void*>(fm), i, uint32_t(flag));
            ++placed;
        }
        if (stopped) continue;
        CHECK_EQ(InitializeShipyardBoatPositions(body, size, size), 0);
        ref::CallThis<void>(p::kShipyardBoats, static_cast<void*>(fm));
        ++compared;
        const std::string diff = CompareState(body, s, g, fm);
        if (!diff.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "iteration " + std::to_string(iter) + ": " + diff);
        stats.Add(body, s);

        // ADV-F08 (its own stream): a save's draw record with a tile byte whose bit index 47 - (8 dy + dx) leaves 0..47
        // (or a valid one), then calculateCellExtra on its cell. The image's bitset<48>::test throws out_of_range at the
        // first record it tests with such an index (the game dies): ours must refuse exactly then, else equal state.
        static std::mt19937 f08(0xadf08);
        if (diff.empty() && f08() % 3 == 0) {
            std::vector<size_t> drawn;
            for (size_t i = 0; i < body.cells.size(); ++i)
                if (!body.cells[i].draws.empty()) drawn.push_back(i);
            if (!drawn.empty()) {
                static const uint8_t kTiles[] = {0x08, 0x0f, 0x09, 0x70, 0x7f, 0x80, 0xf8, 0x60, 0x57, 0x00, 0x06, 0x37};
                const size_t ci = drawn[f08() % drawn.size()];
                MapCell& oc = body.cells[ci];
                const size_t k = f08() % oc.draws.size();
                const uint8_t tile = kTiles[f08() % (sizeof kTiles)];
                const uint8_t flag = uint8_t(f08() % 2);
                uint8_t* cell = const_cast<uint8_t*>(Ptr(fm + 0xD0)) + ci * kCellSize;
                const_cast<uint8_t*>(Vec(cell + 0xE, 4).At(k, 4))[2] = tile;
                oc.draws[k].tile = tile;
                const int ours = CalculateCellExtra(oc, flag, s, pc);
                throwcatch::ThrowCatcher tc;
                throwcatch::g_throwFrom = 0;
                const uint32_t fault = throwcatch::CallGuarded(
                    [&] { ref::CallThis<void>(p::kCalculateCellExtra, static_cast<void*>(fm), static_cast<void*>(cell), uint32_t(flag)); });
                const bool threw = throwcatch::g_throwFrom != 0;
                ++f08Cases;
                if (threw) ++f08Throws;
                if (fault || threw != (ours == kNotReproduced)) {
                    if (f08Bad++ < 8)
                        test::Fail(__FILE__, __LINE__, "iteration " + std::to_string(iter) + " ADV-F08 tile " +
                                                           std::to_string(tile) + ": image " +
                                                           (fault ? "faulted" : threw ? "threw" : "ran") + ", ours " +
                                                           std::to_string(ours));
                } else if (!threw) {
                    const std::string d8 = CompareState(body, s, g, fm);
                    if (!d8.empty() && f08Bad++ < 8)
                        test::Fail(__FILE__, __LINE__, "iteration " + std::to_string(iter) + " ADV-F08: " + d8);
                }
            }
        }
    }
    std::memcpy(fm + 0x28, fm + 0x24, 4);
    MapStand::Use(st.gameObj.data());
    std::printf("  %d synthetic maps: %d compared (%lld objects placed); not reproduced: %d at a template larger than "
                "8x6, %d at a boat over a town entrance\n",
                runs, compared, placed, bigStops, townStops);
    std::printf("  ADV-F08: %d recalculated cells with a crafted tile byte, %d of them thrown by the image (ours refused)\n",
                f08Cases, f08Throws);
    stats.Print();
    CHECK_EQ(bad, 0);
    CHECK_EQ(otherStops, 0);
    CHECK_EQ(f08Bad, 0);
    CHECK(f08Throws > 0);
}
