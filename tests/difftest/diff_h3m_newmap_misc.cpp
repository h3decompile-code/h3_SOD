// Diff tests of three steps of game::newMap (h3/map/newmap_gates_grail.*, h3/map/newmap_victory.*; spec
// re/notes/h3m.md §13): game::matchUndergroundGates, game::randomizeHolyGrail with NewmapCell::isDiggable and
// game::validateVictoryLossConditions. On the test maps after game::loadMap on both sides (LoadMapStand: the cells,
// objects and boats are the same), each step from the same state on both sides; and on random states (random gates,
// random maps in memory, every victory and loss condition with random heroes, towns, teams and players).
//
// What newMap's earlier steps make and are not modelled yet is put on both sides by the test: the gate lists
// (randomizeEvents: from the cells, as it does), the obelisk count (randomizeEvents), the towns (processOnMapTowns:
// from the town objects), the heroes' positions and owners (processOnMapHeroes: from the hero objects) and the
// players.
#include <array>
#include <cstring>
#include <iterator>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/h3m_load_stand.h"
#include "difftest/h3m_objects_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/rng_trace.h"
#include "h3/map/newmap_gates_grail.h"
#include "h3/map/newmap_victory.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::map;
using namespace h3mtest;
using h3::game::HeroState;

namespace {

namespace n {
constexpr ref::Addr kMatchGates = {0x4c0820, 0x4c0920};      // thiscall game::matchUndergroundGates()
constexpr ref::Addr kRandomizeGrail = {0x4c0530, 0x4c0630};  // thiscall game::randomizeHolyGrail()
constexpr ref::Addr kIsDiggable = {0x4fd340, 0x4fd060};      // thiscall NewmapCell::isDiggable() -> bool
constexpr ref::Addr kValidate = {0x4bf440, 0x4bf540};        // thiscall game::validateVictoryLossConditions(bool)
constexpr uint32_t kGatePositions = 0x4e78c;  // game -> vector<u32>
constexpr uint32_t kGateExits = 0x4e79c;      // game -> vector<i32>
constexpr uint32_t kGrail = 0x1f690;          // game -> x i16, y i16, z, radius, present
constexpr uint32_t kObelisks = 0x4e3e8;       // game -> i8
constexpr uint32_t kTowns = 0x21610;          // game -> vector<H3Town> (0x168)
constexpr uint32_t kHeroes = 0x21620;         // game -> hero[156] (0x492)
constexpr uint32_t kPlayers = 0x20ad0;        // game -> playersInfo[8] (0x168): is_human2 at +0xE2
constexpr uint32_t kBoats = 0x4e3b8;          // game -> vector<H3Boat> (0x28)
constexpr uint32_t kIsDead = 0x1f636, kCampaignMapIndex = 0x1f45a, kBigCampaignIndex = 0x1f45c;
constexpr size_t kTownSize = 0x168, kPlayerSize = 0x168;
}  // namespace n

constexpr size_t kHeroSize = h3::game::kHeroStateSize;
constexpr int kHeroCount = h3::game::kHeroCount;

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

void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
void Put16(uint8_t* p, uint16_t v) { std::memcpy(p, &v, 2); }

// Points a VC6 vector of the image ({allocator, begin, end, capacity}) at our buffer (nullptr when empty).
void PointVec(uint8_t* vec, const void* begin, size_t bytes) {
    const uint32_t b = bytes ? uint32_t(uintptr_t(begin)) : 0, e = bytes ? b + uint32_t(bytes) : 0;
    Put32(vec + 4, b);
    Put32(vec + 8, e);
    Put32(vec + 12, e);
}

// The gates as randomizeEvents collects them (type 103 entrance cells, level by level, row by row), with the given
// stack bits in the unused bits of every position.
UndergroundGates CollectGates(const MapBody& m, uint32_t stackBits) {
    UndergroundGates g;
    const int32_t size = m.size;
    for (int32_t z = 0; z <= int32_t(m.underground); ++z)
        for (int32_t y = 0; y < size; ++y)
            for (int32_t x = 0; x < size; ++x) {
                const MapCell& c = m.cells[size_t((z * size + y) * size + x)];
                if (!(c.flags & 0x1000) || c.objectType != 103) continue;
                g.positions.push_back((stackBits & 0xc000fc00u) | uint32_t(x & 0x3ff) | uint32_t(y & 0x3ff) << 16 |
                                      uint32_t(z & 0xf) << 26);
                g.exits.push_back(-1);
            }
    return g;
}

// The image's matchUndergroundGates on our lists (the game's vectors point at a copy). The exits it leaves.
std::vector<int32_t> TheirGates(uint8_t* g, const UndergroundGates& in) {
    Saved sp(g + n::kGatePositions + 4, 12), se(g + n::kGateExits + 4, 12);
    std::vector<uint32_t> pos = in.positions;
    std::vector<int32_t> exits = in.exits;
    PointVec(g + n::kGatePositions, pos.data(), pos.size() * 4);
    PointVec(g + n::kGateExits, exits.data(), exits.size() * 4);
    ref::CallThis<void>(n::kMatchGates, static_cast<void*>(g));
    return exits;
}

std::string Hex(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "%x", v);
    return b;
}

// ---- The image side of a synthetic world: cells, objects, templates, boats in our buffers.

struct ImageWorld {
    std::vector<uint8_t> cells, objects, templates, boats;
    std::vector<std::vector<uint8_t>> draws;

    void Build(const MapBody& m, const MapObjects& s) {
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
            std::vector<uint8_t>& d = draws[i];
            for (const ObjectDraw& od : c.draws) {
                d.push_back(uint8_t(od.object));
                d.push_back(uint8_t(od.object >> 8));
                d.push_back(od.tile);
                d.push_back(od.layer);
            }
            PointVec(e + 0xE, d.data(), d.size());
            Put32(e + 0x1E, uint32_t(c.objectType));
            Put16(e + 0x22, uint16_t(c.objectSubtype));
            Put16(e + 0x24, c.drawnObject);
        }
        objects.assign(s.objects.size() * 12 + 4, 0);
        for (size_t i = 0; i < s.objects.size(); ++i) {
            uint8_t* e = objects.data() + i * 12;
            const MapObject& o = s.objects[i];
            Put32(e, o.setup);
            e[4] = o.x;
            e[5] = o.y;
            e[6] = o.z;
            Put16(e + 8, o.templateIndex);
            e[10] = o.random;
        }
        templates.assign(s.templates.size() * 0x44 + 4, 0);
        for (size_t i = 0; i < s.templates.size(); ++i)
            Put32(templates.data() + i * 0x44 + 0x38, uint32_t(s.templates[i].type));
        boats.assign(s.boats.size() * 0x28 + 4, 0);
        for (size_t i = 0; i < s.boats.size(); ++i) {
            uint8_t* e = boats.data() + i * 0x28;
            e[6] = s.boats[i].obscuring;
            Put32(e + 0xC, uint32_t(s.boats[i].cellObjectType));
        }
    }

    // Points the game object's NewfullMap (cells, size, underground, objects, templates) and boats at the buffers.
    void Install(uint8_t* g, const MapBody& m, const MapObjects& s) {
        uint8_t* fm = g + o::kFullMap;
        Put32(fm + 0xD0, uint32_t(uintptr_t(cells.data())));
        Put32(fm + 0xD4, uint32_t(m.size));
        fm[0xD8] = m.underground;
        PointVec(fm + 0x00, templates.data(), s.templates.size() * 0x44);
        PointVec(fm + 0x10, objects.data(), s.objects.size() * 12);
        PointVec(g + n::kBoats, boats.data(), s.boats.size() * 0x28);
    }
};

// The heroes' fields the steps read, into the image's hero array.
void PutHeroes(uint8_t* g, const std::vector<HeroState>& heroes) {
    for (size_t i = 0; i < heroes.size(); ++i) {
        uint8_t* e = g + n::kHeroes + i * kHeroSize;
        const HeroState& h = heroes[i];
        Put16(e + 0x00, uint16_t(h.x));
        Put16(e + 0x02, uint16_t(h.y));
        Put16(e + 0x04, uint16_t(h.z));
        e[0x06] = h.isVisible;
        Put32(e + 0x0C, uint32_t(h.objectTypeUnder));
        e[0x22] = uint8_t(h.owner);
    }
}

// A random map in memory: terrain, flags (mostly with "can dig"), objects of the types isDiggable looks at, drawing
// lists, boats, heroes.
struct World {
    MapBody body;
    MapObjects s;
    std::vector<HeroState> heroes = std::vector<HeroState>(size_t(kHeroCount));
};

int32_t PickType(std::mt19937& r) {
    static const int32_t kTypes[] = {0, 0, 0, 0, 0, 36, 36, 3, 3, 8, 34, 54, 124, 26, 103};
    return r() % 8 == 0 ? int32_t(r() % 232) : kTypes[r() % std::size(kTypes)];
}

void RandomWorld(std::mt19937& r, World& w, int32_t size, uint8_t underground, bool validRefs) {
    w.s = MapObjects{};
    const size_t nt = 1 + r() % 8, no = 1 + r() % 24, nb = r() % 6;
    for (size_t i = 0; i < nt; ++i) {
        ObjectTemplate t;
        t.type = r() % 3 == 0 ? 124 : PickType(r);
        w.s.templates.push_back(t);
    }
    for (size_t i = 0; i < no; ++i) {
        MapObject o;
        o.templateIndex = uint16_t(r() % nt);
        if (!validRefs && r() % 40 == 0) o.templateIndex = uint16_t(nt + r() % 3);
        w.s.objects.push_back(o);
    }
    for (size_t i = 0; i < nb; ++i) {
        Boat b;
        b.obscuring = uint8_t(r() % 2);
        b.cellObjectType = PickType(r);
        w.s.boats.push_back(b);
    }
    for (HeroState& h : w.heroes) {
        h.isVisible = uint8_t(r() % 3 == 0 ? r() % 256 : r() % 2);
        h.objectTypeUnder = PickType(r);
    }
    w.body = MapBody{};
    w.body.size = size;
    w.body.underground = underground;
    w.body.cells.resize(size_t(size) * size_t(size) * (underground ? 2 : 1));
    for (MapCell& c : w.body.cells) {
        const uint32_t t = r() % 16;
        c.terrain = t < 2 ? 8 : t < 3 ? 9 : t < 4 ? uint8_t(r()) : uint8_t(r() % 8);
        c.flags = uint16_t((r() & 0xffbf) | (r() % 4 ? 0x40 : 0));
        c.objectType = PickType(r);
        c.objectSubtype = int16_t(r() % 3 == 0 ? r() : r() % 150);
        c.setup = r();
        if (c.objectType == 8 && (validRefs || r() % 20)) c.setup = nb ? uint32_t(r() % nb) : uint32_t(-1);
        if (c.objectType == 34 && (validRefs || r() % 20)) c.setup = uint32_t(r() % kHeroCount);
        const size_t nd = r() % 4;
        for (size_t k = 0; k < nd; ++k) {
            ObjectDraw d;
            d.object = uint16_t(r() % no);
            if (!validRefs && r() % 40 == 0) d.object = uint16_t(no + r() % 3);
            d.tile = uint8_t(r());
            d.layer = uint8_t(r());
            c.draws.push_back(d);
        }
    }
    if (validRefs) {  // boats need an index in range: with no boats there is no boat cell
        for (MapCell& c : w.body.cells)
            if (c.objectType == 8 && nb == 0) c.objectType = 0;
    }
}

// The grail fields of the image's game object.
void PutGrail(uint8_t* g, const GrailState& s) {
    Put16(g + n::kGrail, uint16_t(s.x));
    Put16(g + n::kGrail + 2, uint16_t(s.y));
    g[n::kGrail + 4] = s.z;
    g[n::kGrail + 5] = s.radius;
    g[n::kGrail + 6] = s.present;
}

std::string CompareGrail(const uint8_t* g, const GrailState& s) {
    GrailState t;
    std::memcpy(&t.x, g + n::kGrail, 2);
    std::memcpy(&t.y, g + n::kGrail + 2, 2);
    t.z = g[n::kGrail + 4];
    t.radius = g[n::kGrail + 5];
    t.present = g[n::kGrail + 6];
    if (t.x != s.x || t.y != s.y || t.z != s.z || t.radius != s.radius || t.present != s.present)
        return "grail theirs " + std::to_string(t.x) + "," + std::to_string(t.y) + "," + std::to_string(t.z) + " r" +
               std::to_string(t.radius) + " p" + std::to_string(t.present) + " ours " + std::to_string(s.x) + "," +
               std::to_string(s.y) + "," + std::to_string(s.z) + " r" + std::to_string(s.radius) + " p" +
               std::to_string(s.present);
    return {};
}

// Our grail step and the image's from the same state and seed. Returns an empty string when they agree; *skipped when
// ours does not reproduce the case (the image is not run then).
std::string RunGrail(uint8_t* g, const GrailState& start, int8_t obelisks, const GrailContext& base, uint32_t seed,
                     h3::Random& rng, bool* skipped, GrailState* out = nullptr) {
    *skipped = false;
    GrailContext ctx = base;
    ctx.obeliskCount = obelisks;
    GrailState ours = start;
    rng.Seed(seed);
    if (RandomizeHolyGrail(ours, ctx, rng) == kNotReproduced) {
        *skipped = true;
        return {};
    }
    PutGrail(g, start);
    g[n::kObelisks] = uint8_t(obelisks);
    ref::CallCdecl<void>(o::kSrand, seed);
    ref::CallThis<void>(n::kRandomizeGrail, static_cast<void*>(g));
    if (out) *out = ours;
    std::string d = CompareGrail(g, ours);
    if (d.empty() && !rngtrace::SameRng(o::kRand, rng)) d = "RNG state";
    return d;
}

// The towns the check reads, into the game's town vector (our buffer of H3Town records).
std::vector<uint8_t> TownRecords(const std::vector<VictoryTown>& towns) {
    std::vector<uint8_t> b(towns.size() * n::kTownSize + 4, 0);
    for (size_t i = 0; i < towns.size(); ++i) {
        uint8_t* e = b.data() + i * n::kTownSize;
        e[1] = uint8_t(towns[i].owner);
        e[5] = towns[i].x;
        e[6] = towns[i].y;
        e[7] = towns[i].z;
    }
    return b;
}

// The image's validateVictoryLossConditions(full) with the given state on game object g (pH3Main must be g): isDead,
// campaign, players, heroes and towns are put into g (and the campaign flag) and restored afterwards.
void TheirValidate(uint8_t* g, bool full, const VictoryLossContext& ctx, const std::vector<HeroState>& heroes,
                   const std::vector<VictoryTown>& towns) {
    Saved sd(g + n::kIsDead, 8), scm(g + n::kCampaignMapIndex, 1), sbc(g + n::kBigCampaignIndex, 4),
        sc(At<uint8_t>(a::kCampaignFlag), 1), sp(g + n::kPlayers, 8 * n::kPlayerSize),
        sh(g + n::kHeroes, kHeroCount * kHeroSize), st(g + n::kTowns + 4, 12);
    std::memcpy(g + n::kIsDead, ctx.isDead.data(), 8);
    g[n::kCampaignMapIndex] = uint8_t(ctx.campaignMapIndex);
    Put32(g + n::kBigCampaignIndex, uint32_t(ctx.bigCampaignIndex));
    *At<uint8_t>(a::kCampaignFlag) = ctx.campaign ? 1 : 0;
    for (size_t p = 0; p < 8; ++p) g[n::kPlayers + p * n::kPlayerSize + 0xE2] = ctx.human[p];
    PutHeroes(g, heroes);
    std::vector<uint8_t> tb = TownRecords(towns);
    PointVec(g + n::kTowns, tb.data(), towns.size() * n::kTownSize);
    ref::CallThis<void>(n::kValidate, static_cast<void*>(g), uint32_t(full ? 1 : 0));
}

// The header bytes the check reads or writes: mapInfo +0x00..+0x9F.
std::string CompareConditions(const MapHeader& h, const uint8_t* hdr) {
    for (size_t off = 0; off < 0xA0; ++off)
        if ((off < 0x20 || off >= 0x30) && h.raw[off] != hdr[off])
            return "byte +" + Hex(uint32_t(off)) + " theirs " + Hex(hdr[off]) + " ours " + Hex(h.raw[off]);
    return {};
}

}  // namespace

// The three steps on the test maps, each map loaded on both sides by game::loadMap (LoadMapStand).
TEST(Diff_H3m_NewMapGatesGrailVictory) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    MapStand st(game);
    LoadMapStand ls(st);
    CHECK(ls.Ready());
    uint8_t* g = ls.g;

    int bad = 0, compared = 0;
    size_t gateMaps = 0, gates = 0, paired = 0;
    size_t grailRuns = 0, grailSkips = 0, grailDrawn = 0, grailKept = 0, grailObjects = 0;
    size_t victoryRuns = 0, victorySkips = 0;
    std::map<std::string, size_t> conditions;
    auto fail = [&](const std::string& what) {
        if (bad++ < 8) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        std::string diff;
        if (ls.Load(gz.Data(), mi, uint32_t(mi * 7717 + 11), &diff) != LoadMapStand::Result::Same) continue;
        ++compared;
        const LoadedMap& m = ls.ours;
        const MapObjects& s = m.map.objects;
        const int32_t size = m.header.Size();
        std::mt19937 r(uint32_t(mi * 31 + 7));

        // matchUndergroundGates on the gates of the map's cells.
        {
            const UndergroundGates in = CollectGates(m.map.body, r());
            UndergroundGates ours = in;
            if (MatchUndergroundGates(ours) != 0) {
                fail(name + ": gates not reproduced");
            } else {
                const std::vector<int32_t> theirs = TheirGates(g, in);
                if (theirs != ours.exits) fail(name + ": gate exits");
            }
            gateMaps += !in.positions.empty();
            gates += in.positions.size();
            for (int32_t e : ours.exits) paired += e >= 0;
        }

        // randomizeHolyGrail: the state after loadMap with 0, 1 or −1 obelisks, then grails of random radius at random
        // places of this map.
        {
            Saved sg(g + n::kGrail, 7), so(g + n::kObelisks, 1);
            GrailContext ctx;
            ctx.body = &m.map.body;
            ctx.mapWidth = ctx.mapHeight = size;
            ctx.dig.objects = &s;
            const GrailState after = GrailAfterLoad(s.grail);
            grailObjects += s.grail.set;
            static const int8_t kObelisks[] = {1, 0, 3, -1};
            for (int v = 0; v < 6; ++v) {
                GrailState start = after;
                int8_t obelisks = kObelisks[(mi + size_t(v)) % 4];
                if (v >= 2) {
                    start.x = int16_t(r() % uint32_t(size));
                    start.y = int16_t(r() % uint32_t(size));
                    start.z = uint8_t(m.header.HasUnderground() ? r() % 2 : 0);
                    static const uint8_t kRadius[] = {0, 1, 2, 3, 5, 8, 12, 20, 40, 127, 255};
                    start.radius = kRadius[r() % std::size(kRadius)];
                    obelisks = int8_t(r() % 3);
                }
                bool skipped = false;
                GrailState out;
                const std::string d = RunGrail(g, start, obelisks, ctx, r(), ls.rng, &skipped, &out);
                if (skipped) {
                    // Seen: random places on maps without underground with no diggable cell near, where the level
                    // flips to 1, past the cells.
                    ++grailSkips;
                    continue;
                }
                ++grailRuns;
                if (!d.empty()) fail(name + ": grail variant " + std::to_string(v) + ": " + d);
                const bool keep = start.x != -1 && start.radius == 0;
                grailKept += keep;
                grailDrawn += !keep && out.present;
            }
        }

        // validateVictoryLossConditions(true): the towns and heroes from the map's objects, random players.
        {
            std::vector<VictoryTown> towns;
            std::vector<HeroState> heroes(static_cast<size_t>(kHeroCount));
            for (const MapObject& o : s.objects) {
                if (o.templateIndex >= s.templates.size()) continue;
                const int32_t type = s.templates[o.templateIndex].type;
                if ((type == 98 || type == 77) && o.setup < s.townSetups.size()) {
                    // The town's position is its entrance, two columns left of the object's: the maps' town
                    // conditions point there.
                    towns.push_back({int8_t(s.townSetups[o.setup].owner), uint8_t(o.x - 2), o.y, o.z});
                }
                if (type == 34 && o.setup < uint32_t(kHeroCount)) {
                    HeroState& h = heroes[o.setup];
                    h.x = int16_t(o.x - 1);  // one column left of the object's (the hero conditions point there)
                    h.y = o.y;
                    h.z = o.z;
                    h.owner = int8_t(m.scenario.Setup(int(o.setup))[0]);
                }
            }
            size_t firstHuman = 8;  // a single-player game: the first slot a human may play
            for (size_t p = 0; p < 8 && firstHuman == 8; ++p)
                if (m.header.U8(kSlotOffset + kSlotSize * p) != 0) firstHuman = p;
            for (int v = 0; v < 2; ++v) {
                VictoryLossContext ctx;
                for (size_t p = 0; p < 8; ++p) {
                    ctx.human[p] = uint8_t(v == 0 ? p == firstHuman : r() % 2);
                    ctx.isDead[p] = uint8_t(r() % 4 == 0);
                }
                ctx.heroes = &heroes;
                ctx.towns = &towns;
                ctx.body = &m.map.body;
                const bool full = v == 0 || r() % 4 != 0;
                MapHeader ours = m.header;
                if (ValidateVictoryLossConditions(ours, full, ctx) == kNotReproduced) {
                    ++victorySkips;
                    continue;
                }
                ++victoryRuns;
                ++conditions["victory " + std::to_string(m.header.VictoryType()) + " -> " +
                             std::to_string(ours.VictoryType()) + ", loss " + std::to_string(m.header.LossType()) +
                             " -> " + std::to_string(ours.LossType())];
                // The conditions as loaded on the image side too (the variants start from the same header).
                Saved loaded(g + a::kMapInfo + 0x30, 0x70);
                TheirValidate(g, full, ctx, heroes, towns);
                const std::string d = CompareHeader(ours, g + a::kMapInfo);
                if (!d.empty()) fail(name + ": victory/loss variant " + std::to_string(v) + ": " + d);
            }
        }
    }
    std::printf("  %d maps compared\n  gates: %zu maps with gates, %zu gates, %zu paired\n"
                "  grail: %zu runs (%zu not reproduced), %zu maps with a grail object, %zu placed by the draw, "
                "%zu kept (radius 0)\n"
                "  victory/loss: %zu runs (%zu not reproduced)\n",
                compared, gateMaps, gates, paired, grailRuns, grailSkips, grailObjects, grailDrawn, grailKept,
                victoryRuns, victorySkips);
    for (const auto& c : conditions) std::printf("    %s: %zu\n", c.first.c_str(), c.second);
    CHECK_EQ(bad, 0);
}

// matchUndergroundGates on random lists: coordinates over the whole 10 bits (signed), few levels or many, stack bits,
// gates already paired, ties.
TEST(Diff_H3m_UndergroundGatesRandom) {
    std::vector<uint8_t> game(a::kGameSize, 0);
    std::mt19937 r(103);
    int bad = 0, cases = 0;
    size_t total = 0, paired = 0;
    for (int it = 0; it < test::Cases(4000); ++it) {
        UndergroundGates in;
        const size_t count = r() % 4 == 0 ? r() % 4 : r() % 40;
        const uint32_t span = r() % 3 == 0 ? 1024 : r() % 2 ? 8 : 64;
        const uint32_t levels = r() % 3 == 0 ? 16 : 2;
        for (size_t i = 0; i < count; ++i) {
            const uint32_t x = r() % span, y = r() % span, z = r() % levels;
            in.positions.push_back((r() & 0xc000fc00u) | x | y << 16 | z << 26);
            in.exits.push_back(r() % 5 == 0 ? int32_t(r() % (count + 2)) - 1 : r() % 7 == 0 ? int32_t(r()) : -1);
        }
        UndergroundGates ours = in;
        if (MatchUndergroundGates(ours) != 0) {
            if (bad++ < 5) test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ": not reproduced");
            continue;
        }
        ++cases;
        const std::vector<int32_t> theirs = TheirGates(game.data(), in);
        if (theirs != ours.exits && bad++ < 5) test::Fail(__FILE__, __LINE__, "case " + std::to_string(it));
        total += count;
        for (size_t i = 0; i < count; ++i) paired += in.exits[i] < 0 && ours.exits[i] >= 0;
    }
    // A shorter exit list is not reproduced (the original reads past it).
    UndergroundGates shorter;
    shorter.positions = {1, 2};
    shorter.exits = {-1};
    CHECK_EQ(MatchUndergroundGates(shorter), kNotReproduced);
    std::printf("  %d cases, %zu gates, %zu newly paired\n", cases, total, paired);
    CHECK_EQ(bad, 0);
}

// isDiggable on every cell of random maps (terrain, flags, objects, heroes and boats over the cell, holes drawn in it).
TEST(Diff_H3m_IsDiggableRandom) {
    std::vector<uint8_t> game(a::kGameSize, 0);
    uint8_t* g = game.data();
    const uint32_t savedMain = *At<uint32_t>(a::kMain);
    MapStand::Use(g);
    std::mt19937 r(124);
    int bad = 0;
    size_t cells = 0, yes = 0, skips = 0;
    for (int it = 0; it < 60; ++it) {
        World w;
        const bool valid = it % 2 == 0;
        RandomWorld(r, w, 6 + int32_t(r() % 12), uint8_t(r() % 2), valid);
        ImageWorld iw;
        iw.Build(w.body, w.s);
        iw.Install(g, w.body, w.s);
        PutHeroes(g, w.heroes);
        DigContext ctx;
        ctx.objects = &w.s;
        ctx.heroes = &w.heroes;
        for (size_t i = 0; i < w.body.cells.size(); ++i) {
            const int ours = IsDiggable(w.body.cells[i], ctx);
            if (ours == kNotReproduced) {
                ++skips;
                continue;
            }
            ++cells;
            void* cell = iw.cells.data() + i * kCellSize;
            const int theirs = ref::CallThis<uint8_t>(n::kIsDiggable, cell);
            yes += ours == 1;
            if (theirs != ours && bad++ < 5)
                test::Fail(__FILE__, __LINE__, "world " + std::to_string(it) + " cell " + std::to_string(i));
        }
    }
    // Hero cells with data −1 dereference NULL in the original.
    MapCell c;
    c.terrain = 1;
    c.flags = 0x40;
    c.objectType = 34;
    c.setup = 0xFFFFFFFF;
    std::vector<HeroState> heroes(static_cast<size_t>(kHeroCount));
    DigContext ctx;
    ctx.heroes = &heroes;
    CHECK_EQ(IsDiggable(c, ctx), kNotReproduced);
    std::memcpy(At<uint32_t>(a::kMain), &savedMain, 4);
    std::printf("  %zu cells compared (%zu diggable), %zu not reproduced\n", cells, yes, skips);
    CHECK_EQ(bad, 0);
}

// randomizeHolyGrail on random maps in memory: with and without underground, grails at random places (also near and
// past the edges and on the other level), every radius, obelisks or not, a map height that differs from the width.
TEST(Diff_H3m_HolyGrailRandom) {
    std::vector<uint8_t> game(a::kGameSize, 0);
    uint8_t* g = game.data();
    const uint32_t savedMain = *At<uint32_t>(a::kMain);
    Saved sizes(At<uint8_t>(a::kMapSize), 8);
    MapStand::Use(g);
    std::mt19937 r(36);
    h3::Random rng;
    int bad = 0, runs = 0, skips = 0, kept = 0, drawn = 0, none = 0, flipped = 0;
    for (int it = 0; it < test::Cases(3000); ++it) {
        World w;
        const int32_t size = r() % 10 == 0 ? int32_t(r() % 24) : 18 + int32_t(r() % 30);
        RandomWorld(r, w, size, uint8_t(r() % 2), true);
        PutHeroes(g, w.heroes);
        GrailContext ctx;
        ctx.body = &w.body;
        ctx.mapWidth = size;
        ctx.mapHeight = r() % 4 == 0 ? int32_t(r() % 80) : size;
        ctx.dig.objects = &w.s;
        ctx.dig.heroes = &w.heroes;
        const int32_t sz[2] = {ctx.mapWidth, ctx.mapHeight};
        std::memcpy(At<uint8_t>(a::kMapSize), sz, 8);
        // Mostly the map's diggable land: fewer obstacles in a part of the runs.
        if (r() % 2)
            for (MapCell& c : w.body.cells)
                if (r() % 3) c.objectType = 0, c.terrain = uint8_t(r() % 8), c.flags |= 0x40;
        ImageWorld iw;
        iw.Build(w.body, w.s);
        iw.Install(g, w.body, w.s);
        GrailState start;
        switch (r() % 4) {
        case 0: break;  // no grail object
        case 1: start.radius = 0; [[fallthrough]];
        default:
            start.x = int16_t(int32_t(r() % uint32_t(size + 20)) - (r() % 4 == 0 ? 10 : 0));
            if (start.x == -1) start.x = 0;
            start.y = int16_t(int32_t(r() % uint32_t(size + 20)) - (r() % 4 == 0 ? 10 : 0));
            start.z = uint8_t(r() % 8 == 0 ? r() % 3 : w.body.underground ? r() % 2 : 0);
            if (r() % 2) start.radius = uint8_t(r() % 3 == 0 ? r() : r() % 16);
        }
        if (r() % 10 == 0) start.present = uint8_t(r());
        const int8_t obelisks = int8_t(r() % 5 == 0 ? r() : r() % 3);
        bool skipped = false;
        GrailState out;
        const std::string d = RunGrail(g, start, obelisks, ctx, r(), rng, &skipped, &out);
        if (skipped) {
            ++skips;
            continue;
        }
        ++runs;
        if (!d.empty() && bad++ < 5) test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ": " + d);
        const bool keep = start.x != -1 && start.radius == 0;
        kept += keep;
        drawn += !keep && out.present != start.present;
        none += !keep && out.present == start.present;
        flipped += !keep && out.z != start.z && start.x != -1;
    }
    std::memcpy(At<uint32_t>(a::kMain), &savedMain, 4);
    std::printf("  %d runs (%d not reproduced): %d kept (radius 0), %d placed by the draw, %d not placed (%d with the "
                "level flipped)\n",
                runs, skips, kept, drawn, none, flipped);
    CHECK_EQ(bad, 0);
}

// validateVictoryLossConditions on random states: every victory type (0..12, none, others) with every loss type (0, 1,
// 2, none, others), full or not; random teams, players, isDead, campaigns; heroes and towns put at the conditions'
// positions or not; monsters at the "defeat monster" position or not.
TEST(Diff_H3m_VictoryLossRandom) {
    std::vector<uint8_t> game(a::kGameSize, 0);
    uint8_t* g = game.data();
    const uint32_t savedMain = *At<uint32_t>(a::kMain);
    MapStand::Use(g);
    std::mt19937 r(5);
    int bad = 0, runs = 0, skips = 0;
    std::map<std::string, int> outcomes;
    static const uint8_t kVictory[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 0xFF, 13, 0x80};
    static const uint8_t kLoss[] = {0, 1, 2, 0xFF, 3};
    static const int32_t kCampaigns[] = {0, 2, 3, 5, 7, 8, 14, 15, 16, 18, 1, 10};
    for (int it = 0; it < test::Cases(24000); ++it) {
        World w;
        const int32_t size = 6 + int32_t(r() % 10);
        RandomWorld(r, w, size, uint8_t(r() % 2), true);
        const int32_t levels = w.body.underground ? 2 : 1;
        auto coord = [&](bool wide) { return int32_t(wide ? r() % 256 : r() % uint32_t(size)); };

        MapHeader h;
        for (size_t off = 0; off < kHeaderSize; ++off) h.raw[off] = uint8_t(r());
        h.SetU8(0x30, kVictory[(it / 5) % std::size(kVictory)]);
        h.SetU8(0x7C, kLoss[it % std::size(kLoss)]);
        for (size_t p = 0; p < 8; ++p)
            h.SetU8(0x0D + p, uint8_t(r() % 8 == 0 ? r() : r() % 6 == 0 ? 0xFF : r() % 4));
        // The conditions' coordinates (i32 from bytes in the file).
        for (size_t off : {0x48u, 0x58u, 0x68u, 0x80u, 0x8Cu}) {
            h.SetI32(off, coord(r() % 10 == 0));
            h.SetI32(off + 4, coord(r() % 10 == 0));
            h.SetI32(off + 8, int32_t(r() % 10 == 0 ? r() % 256 : r() % uint32_t(levels)));
        }

        // Heroes on a small grid (some at the same place), some at the conditions' positions.
        for (HeroState& e : w.heroes) {
            e.x = int16_t(r() % 3 == 0 ? r() % 1100 : r() % uint32_t(size));
            e.y = int16_t(r() % 3 == 0 ? r() % 1100 : r() % uint32_t(size));
            e.z = int16_t(r() % 4 == 0 ? int32_t(r() % 40) - 1 : int32_t(r() % uint32_t(levels)));
            e.owner = int8_t(r() % 4 == 0 ? r() : r() % 9 - 1);
            if (r() % 2) e.x = e.y = 0, e.z = -1;  // not on the map
        }
        for (size_t off : {0x58u, 0x8Cu})
            if (r() % 3) {
                HeroState& e = w.heroes[r() % size_t(kHeroCount)];
                e.x = int16_t(h.I32(off) + (r() % 4 == 0 ? 1024 : 0));
                e.y = int16_t(h.I32(off + 4));
                e.z = int16_t(h.U8(off + 8) + (r() % 4 == 0 ? 16 : 0));
            }
        std::vector<VictoryTown> towns(r() % 6);
        for (VictoryTown& t : towns) {
            t.owner = int8_t(r() % 4 == 0 ? r() : r() % 9 - 1);
            t.x = uint8_t(coord(false));
            t.y = uint8_t(coord(false));
            t.z = uint8_t(r() % uint32_t(levels));
        }
        for (size_t off : {0x48u, 0x80u})
            if (r() % 4) {
                VictoryTown t;
                t.owner = int8_t(r() % 4 == 0 ? r() : r() % 9 - 1);
                t.x = uint8_t(h.I32(off));
                t.y = uint8_t(h.I32(off + 4));
                t.z = uint8_t(h.I32(off + 8));
                towns.insert(towns.begin() + ptrdiff_t(r() % (towns.size() + 1)), t);
            }
        // A monster at the "defeat monster" position, entrance or not.
        if (r() % 2) {
            const int64_t idx = (int64_t(h.I32(0x70)) * size + h.I32(0x6C)) * size + h.I32(0x68);
            if (idx >= 0 && idx < int64_t(w.body.cells.size())) {
                MapCell& c = w.body.cells[size_t(idx)];
                c.objectType = 54;
                c.flags = uint16_t((c.flags & ~0x1000) | (r() % 4 ? 0x1000 : 0));
            }
        }

        VictoryLossContext ctx;
        for (size_t p = 0; p < 8; ++p) {
            ctx.human[p] = uint8_t(r() % 8 == 0 ? r() : r() % 2);
            ctx.isDead[p] = uint8_t(r() % 6 == 0 ? r() : r() % 2);
        }
        if (r() % 3 == 0) {  // exactly one player alive
            ctx.isDead.fill(1);
            ctx.isDead[r() % 8] = 0;
        }
        ctx.campaign = r() % 3 == 0;
        ctx.bigCampaignIndex = r() % 8 == 0 ? int32_t(r()) : kCampaigns[r() % std::size(kCampaigns)];
        ctx.campaignMapIndex = int8_t(r() % 8 == 0 ? r() : r() % 11);
        ctx.heroes = &w.heroes;
        ctx.towns = &towns;
        ctx.body = &w.body;
        const bool full = r() % 5 != 0;

        MapHeader ours = h;
        if (ValidateVictoryLossConditions(ours, full, ctx) == kNotReproduced) {
            ++skips;
            continue;
        }
        ++runs;
        const bool victoryDropped = ours.VictoryType() != h.VictoryType();
        const bool lossDropped = ours.LossType() != h.LossType();
        ++outcomes["victory " + std::to_string(h.VictoryType()) + (victoryDropped ? " dropped" : "")];
        ++outcomes["loss " + std::to_string(h.LossType()) + (lossDropped ? " dropped" : "")];
        ImageWorld iw;
        iw.Build(w.body, w.s);
        iw.Install(g, w.body, w.s);
        std::memcpy(g + a::kMapInfo, h.raw.data(), kHeaderSize);
        TheirValidate(g, full, ctx, w.heroes, towns);
        const std::string d = CompareConditions(ours, g + a::kMapInfo);
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + " victory " +
                                               std::to_string(h.VictoryType()) + " loss " +
                                               std::to_string(h.LossType()) + ": " + d);
    }
    std::memcpy(At<uint32_t>(a::kMain), &savedMain, 4);
    std::printf("  %d runs (%d not reproduced)\n", runs, skips);
    for (const auto& o : outcomes) std::printf("    %s: %d\n", o.first.c_str(), o.second);
    CHECK_EQ(bad, 0);
}
