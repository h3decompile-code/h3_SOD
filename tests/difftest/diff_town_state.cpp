// Diff tests of the in-game town (h3/game/town_state.*) and of game::processOnMapTowns with town::initialize,
// game::claimTown and game::setVisibility (h3/map/town_setup.*). The image runs its own functions with the tables its
// own loaders and initializeGameData made; our side uses our loaders and LoadTownConstants on the same files and exe.
// Every comparison is field by field over the whole 0x168-byte town record (the name by content), plus everything else
// the functions write (cells, visibility, the players' town lists, the shroud records, the name pools, hero armies) and
// the RNG state afterwards (one more rand on each side). H3Main::RefreshMapItemAppearrance is not ported here: the
// image's is patched to a recorder of its cell argument, ours records the cell index, and the calls are compared.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/coverage.h"
#include "difftest/h3m_load_stand.h"
#include "difftest/h3m_objects_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/rng_trace.h"
#include "h3/game/hero_skills.h"
#include "h3/game/texts.h"
#include "h3/game/town_state.h"
#include "h3/map/town_setup.h"
#include "h3/mod/options.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::game;
using h3::map::Dwelling;
using h3::map::MapBody;
using h3::map::MapCell;
using h3::map::MapHeader;
using h3::map::OnMapTowns;
using h3::map::PlayerTowns;
using h3::map::ShroudRecord;
using h3::map::TownSetup;
using h3mtest::At;
using h3mtest::Ptr;
using h3mtest::U32At;
using h3mtest::VcStr;

namespace {
namespace ts {
constexpr ref::Addr kTownCtor = {0x5be280, 0x5be690};        // thiscall town::town()
constexpr ref::Addr kProcess = {0x4ca730, 0x4ca830};         // thiscall game::processOnMapTowns()
constexpr ref::Addr kCreateBuilding = {0x5bed30, 0x5bf110};  // thiscall town::createBuilding(b) -> b
constexpr ref::Addr kInitSpells = {0x5bea00, 0x5bede0};      // thiscall town::initializeSpells(setup*)
constexpr ref::Addr kIsBuilt = {0x4305a0, 0x430470};         // thiscall H3Town::IsBuildingBuilt(id, bool) -> int
constexpr ref::Addr kChangeBonus = {0x5c0250, 0x5c0630};     // thiscall town::changeGeneratorBonus(creature, delta)
constexpr ref::Addr kAddStack = {0x44a9b0, 0x44b240};        // thiscall H3Army::AddStack(type, amount, slot) -> int
constexpr ref::Addr kChooseRandom = {0x50c930, 0x50c600};    // thiscall H3IndexVector::ChooseRandom() -> int
constexpr ref::Addr kNameCtor = {0x50c8d0, 0x50c5a0};        // thiscall H3IndexVector::H3IndexVector(min, max)
constexpr ref::Addr kSetVisibility = {0x49cdd0, 0x49cf00};   // thiscall game::setVisibility(x, y, z, player, r, drop)
constexpr ref::Addr kGameData = {0x4eb810, 0x4eb4f0};        // fastcall initializeGameData()
constexpr ref::Addr kTownNames = {0x5b9970, 0x5b9a50};       // fastcall initializeTownNameText() -> u8
constexpr ref::Addr kBuildingCosts = {0x5c18c0, 0x5c1ca0};   // fastcall town::initializeBuildingCostsTables() -> u8
constexpr ref::Addr kRefresh = {0x4c9650, 0x4c9750};         // thiscall H3Main::RefreshMapItemAppearrance(cell)
constexpr ref::Addr kNamePools = {0x6971f0, 0x696210};       // H3IndexVector[9]
constexpr ref::Addr kNameTable = {0x6a60b0, 0x6a50c8};       // char*[144]
constexpr ref::Addr kNameTablePtr = {0x6a7df4, 0x6a6e0c};    // H3TextTable* (townname.txt)
constexpr ref::Addr kAllowed = {0x697740, 0x696760};
constexpr ref::Addr kRequirements = {0x6977e8, 0x696808};
constexpr ref::Addr kIncluded = {0x6a8c20, 0x6a7c60};
constexpr ref::Addr kHordes = {0x6887f0, 0x687810};
constexpr ref::Addr kHordeBuildings = {0x642e30, 0x641e08};
constexpr ref::Addr kMapBuildings = {0x688910, 0x687930};
constexpr ref::Addr kNeutral = {0x688ed4, 0x687ef4};
constexpr ref::Addr kGuild = {0x6782a3, 0x6772c3};
constexpr ref::Addr kMargin = {0x63ac70, 0x639c50};
constexpr ref::Addr kNewMapFlag = {0x698450, 0x697470};
constexpr ref::Addr kCurrentPlayer = {0x69ccf4, 0x69bd18};
constexpr ref::Addr kReplaying = {0x696a54, 0x695a74};
constexpr ref::Addr kTileVision = {0x698a48, 0x697a68};
constexpr ref::Addr kMapSize = {0x6783c8, 0x6773e8};
constexpr ref::Addr kShroudVtable = {0x63df7c, 0x63cf5c};
constexpr ref::Addr kSpellsPtr = {0x687fa8, 0x686fc8};
// Game object fields.
constexpr uint32_t kSetups = 0x94, kDisabledSpells = 0x4a, kMapKind = 0x1f698, kMapInfo = 0x1f86c, kFullMap = 0x1fb70;
constexpr uint32_t kPlayers = 0x20ad0, kHeroes = 0x21620, kDwellings = 0x4e398, kRecords = 0x4e7ac;
}  // namespace ts

bool Eng() { return ref::CurrentBuild() != ref::Build::Rus; }
int32_t I32(const uint8_t* p) { return int32_t(U32At(p)); }
void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
void* ImageNew(size_t n) { return ref::CallCdecl<void*>(h3mtest::o::kNew, unsigned(n)); }

// A VC6 string of the image gets our content through the image's own H3String::Assign.
void PutVcStr(uint8_t* s, const std::string& v) {
    if (VcStr(s) != v) ref::CallThis<void*>(h3mtest::o::kStrAssign, static_cast<void*>(s), v.c_str(), unsigned(v.size()));
}

// Our town into the image's record (every field, the name through the image's string).
void WriteTown(uint8_t* e, const TownState& t) {
    uint8_t buf[kTownStateSize];
    std::memcpy(buf, e, sizeof buf);
    TownToBytes(t, buf);
    std::memcpy(e, buf, kTownNameOffset);
    std::memcpy(e + kTownNameOffset + 16, buf + kTownNameOffset + 16, kTownStateSize - kTownNameOffset - 16);
    PutVcStr(e + kTownNameOffset, t.name);
}

// The fields where the image's record differs from ours: "name[+first byte] image/ours ...", empty if none.
std::string DiffTown(const uint8_t* e, const TownState& t) {
    uint8_t buf[kTownStateSize] = {};
    TownToBytes(t, buf);
    std::string out;
    for (const TownField& f : TownFields()) {
        if (std::memcmp(e + f.offset, buf + f.offset, f.size) == 0) continue;
        uint32_t k = 0;
        while (e[f.offset + k] == buf[f.offset + k]) ++k;
        char tmp[96];
        std::snprintf(tmp, sizeof tmp, "%s[+%u] %02x/%02x ", f.name, k, e[f.offset + k], buf[f.offset + k]);
        out += tmp;
    }
    if (VcStr(e + kTownNameOffset) != t.name) out += "name '" + VcStr(e + kTownNameOffset) + "'/'" + t.name + "' ";
    return out;
}

TownState PatternTown(uint8_t v) {
    uint8_t raw[kTownStateSize];
    std::memset(raw, v, sizeof raw);
    TownState t;
    TownFromBytes(raw, t);
    return t;
}

// A town record of random bytes in a state the functions can take: a type 0..8, built masks mostly of buildings
// 0..43, a garrison of creatures or -1, sometimes a garrison hero.
TownState RandomTown(std::mt19937& r, bool heroes) {
    uint8_t raw[kTownStateSize];
    for (uint8_t& b : raw) b = uint8_t(r());
    TownState t;
    TownFromBytes(raw, t);
    t.type = uint8_t(r() % kTownTypeCount);
    auto mask = [&](int density) {
        uint64_t m = 0;
        for (int k = 0; k < kBuildingCount; ++k)
            if (int(r() % 100) < density) m |= BuildingBit(k);
        if (r() % 10 == 0) m |= uint64_t(r()) << 44;
        return m;
    };
    t.built = mask(int(r() % 60));
    t.builtIncluded = t.built | mask(10);
    t.buildable = mask(70);
    for (int k = 0; k < 7; ++k) {
        t.garrisonTypes[k] = r() % 3 == 0 ? -1 : int32_t(r() % kCreatureCount);
        t.garrisonCounts[k] = int32_t(r() % 4 == 0 ? r() : r() % 50);
    }
    t.garrisonHero = heroes && r() % 6 == 0 ? int32_t(r() % kHeroCount) : -1;
    static const char* kNames[] = {"", "Old Town", "Xyz", "A long town name of more than thirty-one chars"};
    t.name = kNames[r() % 4];
    return t;
}

// Points one of the image's table pointers at our buffer for the scope; restores it.
struct TablePointer {
    uint32_t* slot;
    uint32_t saved;
    TablePointer(ref::Addr ptr, const void* table) : slot(At<uint32_t>(ptr)), saved(*slot) { *slot = uint32_t(uintptr_t(table)); }
    ~TablePointer() { *slot = saved; }
};
// Saves a global of the image for the scope.
template <class T>
struct SavedGlobal {
    T* p;
    T saved;
    explicit SavedGlobal(ref::Addr a) : p(At<T>(a)), saved(*p) {}
    ~SavedGlobal() { *p = saved; }
};

// The town tables on both sides: the image's loaders (artifacts and spells, creatures, building costs, town names),
// initializeGameData and the name pools (a C++ initializer the stand does not run); ours: our loaders and
// LoadTownConstants on the same files and exe.
struct TownTables {
    h3mtest::MapStand& st;
    h3::res::ExeImage exe;
    BuildingCosts costs;
    TownConstants consts;
    GameTexts texts;
    std::vector<const char*> names;
    std::vector<CreatureInfo> creatures;
    std::vector<SpellInfo> spells;
    bool ok = false;

    explicit TownTables(h3mtest::MapStand& stand) : st(stand) {
        if (!st.Ready()) return;
        if (!exe.Open(ref::ExePath())) return;
        ref::CallCdecl<void>(h3mtest::a::kArtMasksCtor);
        ref::CallCdecl<void>(h3mtest::a::kArtCombosCtor);
        if (ref::CallFast<uint8_t>(h3mtest::a::kInitArtifacts) != 1 || ref::CallFast<uint8_t>(h3mtest::a::kInitSpells) != 1) return;
        creatures = h3mtest::ImageCreatures();
        spells = ImageSpells();
        if (ref::CallFast<uint8_t>(ts::kBuildingCosts) != 1) return;
        h3::res::TextTableResource* building = h3::res::LoadTextTable(st.rc, "building.txt");
        if (!building) return;
        const bool loaded = LoadBuildingCosts(building->table, costs);
        st.rc.cache->Release(building);
        if (!loaded) return;
        ref::CallFast<void>(ts::kGameData);
        if (!LoadTownConstants(exe, ref::ExeFor<TownExeData>(), costs, consts)) return;
        if (ref::CallFast<uint8_t>(ts::kTownNames) != 1) return;
        if (!RunTextInit(TextInit::TownNames, st.rc, exe, TextExeData{}, texts)) return;
        names = texts.Table(TextTableId::TownNames).a;
        for (int k = 0; k < kTownTypeCount; ++k) {
            uint8_t* v = At<uint8_t>(ts::kNamePools) + 0x18 * k;
            if (U32At(v + 0xc) == 0) ref::CallThis<void*>(ts::kNameCtor, static_cast<void*>(v), 0, 15);
        }
        ok = true;
    }
    ~TownTables() {
        if (TextTableSlot& s = texts.Table(TextTableId::TownNames); s.res) st.rc.cache->Release(s.res);
        h3mtest::PurgeRefCache("townname.txt");
        std::memset(At<void>(ts::kNameTable), 0, 144 * 4);
        *At<uint32_t>(ts::kNameTablePtr) = 0;
    }
    // The image's spell table: level and chance per town type.
    static std::vector<SpellInfo> ImageSpells() {
        const uint8_t* t = Ptr(At<const uint8_t>(ts::kSpellsPtr));
        std::vector<SpellInfo> out(kSpellCount);
        for (size_t i = 0; i < out.size(); ++i) {
            out[i].level = I32(t + 0x88 * i + 0x18);
            for (int k = 0; k < 9; ++k) out[i].chance[k] = I32(t + 0x88 * i + 0x44 + 4 * k);
        }
        return out;
    }
    std::array<NameIndex, kTownTypeCount> Pools() const {
        std::array<NameIndex, kTownTypeCount> p;
        for (NameIndex& v : p) v = MakeNameIndex(0, 15);
        return p;
    }
};

// The image's name pools against ours.
std::string ComparePools(const std::array<NameIndex, kTownTypeCount>& ours) {
    for (int k = 0; k < kTownTypeCount; ++k) {
        const uint8_t* v = At<const uint8_t>(ts::kNamePools) + 0x18 * k;
        const NameIndex& o = ours[size_t(k)];
        const uint8_t* b = Ptr(v + 0xc);
        const size_t n = b ? size_t(Ptr(v + 0x10) - b) : 0;
        if (I32(v) != o.minimum || I32(v + 4) != o.available || n != o.unused.size() ||
            (n && std::memcmp(b, o.unused.data(), n) != 0))
            return "name pool " + std::to_string(k);
    }
    return {};
}

// RefreshMapItemAppearrance patched to a recorder of the cell index (JMP to a fastcall function that pops the cell
// argument, as the thiscall original does with RET 4).
std::vector<size_t> g_refreshed;
const uint8_t* g_cellBase = nullptr;
void __fastcall RecordRefresh(void*, void*, const uint8_t* cell) { g_refreshed.push_back(size_t(cell - g_cellBase) / h3::map::kCellSize); }
struct RefreshPatch {
    uint8_t saved[5];
    RefreshPatch() {
        uint8_t* p = At<uint8_t>(ts::kRefresh);
        std::memcpy(saved, p, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&RecordRefresh) - (uint32_t(ts::kRefresh) + 5));
        p[0] = 0xE9;
        std::memcpy(p + 1, &rel, 4);
    }
    ~RefreshPatch() { std::memcpy(At<uint8_t>(ts::kRefresh), saved, 5); }
};

// Fills the stack below the caller with v: the image's processOnMapTowns then finds v in its town prototype (a stack
// local) where town::town does not write.
__declspec(noinline) void FillStack(uint8_t v) {
    volatile uint8_t buf[0x3000];
    for (size_t i = 0; i < sizeof buf; ++i) buf[i] = v;
}

// The image's playersInfo town lists, shroud records and heroes' armies against ours.
std::string ComparePlayers(const uint8_t* g, const std::array<PlayerTowns, 8>& ours) {
    for (int p = 0; p < 8; ++p) {
        const uint8_t* e = g + ts::kPlayers + 0x168 * p;
        const PlayerTowns& o = ours[size_t(p)];
        if (int8_t(e[0x3e]) != o.count) return "player " + std::to_string(p) + " town count";
        for (int i = 0; i < o.count; ++i)
            if (int8_t(e[0x40 + i]) != o.towns[size_t(i)]) return "player " + std::to_string(p) + " town list";
    }
    return {};
}
std::string CompareRecords(const uint8_t* g, const std::vector<ShroudRecord>& ours) {
    const uint8_t* b = Ptr(g + ts::kRecords + 4);
    const size_t n = b ? size_t(Ptr(g + ts::kRecords + 8) - b) / 4 : 0;
    if (n != ours.size()) return "record count " + std::to_string(n) + "/" + std::to_string(ours.size());
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* rec = Ptr(b + 4 * i);
        const ShroudRecord& o = ours[i];
        if (U32At(rec) != uint32_t(ts::kShroudVtable) || rec[4] != o.player) return "record " + std::to_string(i);
        const uint8_t* eb = Ptr(rec + 0xc);
        const size_t m = eb ? size_t(Ptr(rec + 0x10) - eb) / 8 : 0;
        if (m != o.entries.size()) return "record " + std::to_string(i) + " entry count";
        for (size_t k = 0; k < m; ++k) {
            const uint8_t* e = eb + 8 * k;
            const h3::map::ShroudEntry& x = o.entries[k];
            const uint16_t v[4] = {x.x, x.yz, x.before, x.after};
            if (std::memcmp(e, v, 8) != 0) return "record " + std::to_string(i) + " entry " + std::to_string(k);
        }
    }
    return {};
}
std::string CompareArmies(const uint8_t* g, const std::vector<HeroState>& heroes) {
    for (int i = 0; i < kHeroCount; ++i) {
        const uint8_t* e = g + ts::kHeroes + size_t(i) * kHeroStateSize;
        const HeroState& h = heroes[size_t(i)];
        if (std::memcmp(e + 0x91, h.armyTypes, 28) != 0 || std::memcmp(e + 0xad, h.armyCounts, 28) != 0)
            return "hero " + std::to_string(i) + " army";
    }
    return {};
}
void ClearRecords(uint8_t* g) { std::memcpy(g + ts::kRecords + 8, g + ts::kRecords + 4, 4); }

// The image's towns against ours.
std::string CompareTowns(const uint8_t* g, const std::vector<TownState>& ours) {
    const uint8_t* b = Ptr(g + kGameTowns + 4);
    const size_t n = b ? size_t(Ptr(g + kGameTowns + 8) - b) / kTownStateSize : 0;
    if (n != ours.size()) return "town count " + std::to_string(n) + "/" + std::to_string(ours.size());
    for (size_t i = 0; i < n; ++i) {
        const std::string d = DiffTown(b + i * kTownStateSize, ours[i]);
        if (!d.empty()) return "town " + std::to_string(i) + ": " + d;
    }
    return {};
}

bool SameRng(h3::Random& rng) { return rngtrace::SameRng(h3mtest::o::kRand, rng); }
void Seed(h3::Random& rng, uint32_t seed) {
    ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
    rng.Seed(seed);
}

// Runs the image's processOnMapTowns on g as game::newMap would (its flag set, the player's town counts and the event
// records cleared before), with the given current player, replay flag and stack pattern.
void ImageProcess(uint8_t* g, uint8_t currentPlayer, bool replaying, uint8_t pattern) {
    SavedGlobal<int32_t> flag(ts::kNewMapFlag);
    SavedGlobal<uint8_t> player(ts::kCurrentPlayer), replay(ts::kReplaying);
    *flag.p = 1;
    *player.p = currentPlayer;
    *replay.p = replaying ? 1 : 0;
    const uint32_t fn = ts::kProcess;
    cov::Visit(fn);  // before the pattern (coverage.h)
    FillStack(pattern);
    ref::CallThis<void>(fn, static_cast<void*>(g));
}
void ResetPlayerTowns(uint8_t* g) {
    for (int p = 0; p < 8; ++p) g[ts::kPlayers + 0x168 * p + 0x3e] = 0;
}

}  // namespace

// The field table covers the record (padding and the name apart); the tables of LoadTownConstants equal what the
// image's initializeGameData and town::initializeHordes made and its static data; town::town on two memory patterns
// gives ConstructTown of them.
TEST(Diff_TownState_Layout) {
    static const uint32_t kPadding[] = {0x0a, 0x0b, 0x15, 0x35, 0x36, 0x37, 0x42, 0x43, 0xc1, 0xc2, 0xc3};
    std::vector<bool> covered(kTownStateSize, false);
    for (uint32_t k = 0; k < 16; ++k) covered[kTownNameOffset + k] = true;
    for (uint32_t p : kPadding) covered[p] = true;
    for (const TownField& f : TownFields())
        for (uint32_t k = 0; k < f.size; ++k) {
            if (covered[f.offset + k]) test::Fail(__FILE__, __LINE__, std::string("overlap at ") + f.name);
            covered[f.offset + k] = true;
        }
    CHECK(std::all_of(covered.begin(), covered.end(), [](bool b) { return b; }));
    h3mtest::MapStand st(test::OriginalDir());
    TownTables tt(st);
    if (!tt.ok) SKIP("no game data");
    const TownConstants& c = tt.consts;
    CHECK(std::memcmp(At<void>(ts::kAllowed), c.allowed, sizeof c.allowed) == 0);
    CHECK(std::memcmp(At<void>(ts::kRequirements), c.requirements, sizeof c.requirements) == 0);
    CHECK(std::memcmp(At<void>(ts::kIncluded), c.included, sizeof c.included) == 0);
    CHECK(std::memcmp(At<void>(ts::kHordes), c.hordes, sizeof c.hordes) == 0);
    CHECK(std::memcmp(At<void>(ts::kHordeBuildings), c.hordeBuildings, sizeof c.hordeBuildings) == 0);
    CHECK(std::memcmp(At<void>(ts::kMapBuildings), c.mapBuildings, sizeof c.mapBuildings) == 0);
    CHECK(std::memcmp(At<void>(ts::kNeutral), c.neutralChance, 16) == 0);
    CHECK(std::memcmp(At<uint8_t>(ts::kNeutral) + 16, c.neutralLow, 16) == 0);
    CHECK(std::memcmp(At<uint8_t>(ts::kNeutral) + 32, c.neutralHigh, 16) == 0);
    CHECK(std::memcmp(At<void>(ts::kGuild), c.guildSpells, sizeof c.guildSpells) == 0);
    CHECK(std::memcmp(At<void>(ts::kMargin), &c.visionMargin, 8) == 0);
    for (size_t i = 0; i < 144; ++i)
        CHECK(std::strcmp(reinterpret_cast<const char*>(Ptr(At<uint8_t>(ts::kNameTable) + 4 * i)), tt.names[i]) == 0);
    int fieldsSet = 0;
    for (uint8_t pattern : {uint8_t(0x5a), uint8_t(0xc3)}) {
        alignas(4) uint8_t raw[kTownStateSize];
        std::memset(raw, pattern, sizeof raw);
        std::memset(raw + kTownNameOffset, 0, 16);
        ref::CallThis<void*>(ts::kTownCtor, static_cast<void*>(raw));
        const TownState ours = ConstructTown(PatternTown(pattern));
        const std::string d = DiffTown(raw, ours);
        if (!d.empty()) test::Fail(__FILE__, __LINE__, "town::town: " + d);
        for (const TownField& f : TownFields()) fieldsSet += raw[f.offset] != pattern;
    }
    std::printf("  %zu fields (%d set by town::town); allowed Castle %llx; included Castle capitol %llx, past the end "
                "%llx; horde levels %d/%d %d/%d; guild %d %d %d %d %d\n",
                TownFields().size(), fieldsSet / 2, static_cast<unsigned long long>(c.allowed[0]),
                static_cast<unsigned long long>(c.included[13]),
                static_cast<unsigned long long>(c.included[kTownTypeCount * kBuildingCount]), c.hordes[1][0].level, c.hordes[1][0].upgradedLevel,
                c.hordes[1][1].level, c.hordes[1][1].upgradedLevel, c.guildSpells[1], c.guildSpells[2], c.guildSpells[3],
                c.guildSpells[4], c.guildSpells[5]);
}

// createBuilding for every building on random towns of every type, IsBuildingBuilt, changeGeneratorBonus and
// H3Army::AddStack on random state.
TEST(Diff_TownState_Buildings) {
    h3mtest::MapStand st(test::OriginalDir());
    TownTables tt(st);
    if (!tt.ok) SKIP("no game data");
    std::mt19937 r(71);
    alignas(4) uint8_t raw[kTownStateSize] = {};
    int bad = 0, runs = 0, notReproduced = 0, hordes = 0;
    auto check = [&](const TownState& ours, const std::string& what) {
        const std::string d = DiffTown(raw, ours);
        if (!d.empty() && bad++ < 5) test::Fail(__FILE__, __LINE__, what + ": " + d);
    };
    for (int it = 0; it < test::Cases(60000); ++it) {
        TownState t = RandomTown(r, false);
        t.name.clear();
        WriteTown(raw, t);
        const int b = it < kTownTypeCount * kBuildingCount ? it % kBuildingCount : int(r() % kBuildingCount);
        if (it < kTownTypeCount * kBuildingCount) t.type = uint8_t(it / kBuildingCount), raw[4] = t.type;
        ++runs;
        switch (it < kTownTypeCount * kBuildingCount ? 0 : it % 4) {
        case 0:
        case 1: {
            TownState ours = t;
            if (!CreateBuilding(ours, b, tt.consts, tt.creatures)) {
                ++notReproduced;
                continue;
            }
            if (b == 18 || b == 19 || b == 24 || b == 25 || (b >= 37 && (t.built & 0x3000000ull))) ++hordes;
            ref::CallThis<int>(ts::kCreateBuilding, static_cast<void*>(raw), b);
            check(ours, "createBuilding " + std::to_string(b) + " type " + std::to_string(t.type));
            break;
        }
        case 2: {
            const int id = int(r() % 64);
            const bool with = r() % 2 != 0;
            const bool theirs = ref::CallThis<int>(ts::kIsBuilt, static_cast<void*>(raw), id, int(with)) != 0;
            if (theirs != IsBuildingBuilt(t, id, with) && bad++ < 5) test::Fail(__FILE__, __LINE__, "IsBuildingBuilt");
            const int32_t creature = r() % 2 ? kTownCreatures[t.type][r() % 14] : int32_t(r() % kCreatureCount);
            const int32_t delta = int32_t(r() % 5) - 2;
            ref::CallThis<void>(ts::kChangeBonus, static_cast<void*>(raw), creature, delta);
            ChangeGeneratorBonus(t, creature, delta);
            check(t, "changeGeneratorBonus " + std::to_string(creature));
            break;
        }
        default: {
            const int32_t type = r() % 3 ? t.garrisonTypes[r() % 7] : int32_t(r() % kCreatureCount);
            const int32_t amount = int32_t(r() % 100) - 10;
            const int slot = r() % 3 ? -1 : int(r() % 7);
            const int theirs = ref::CallThis<int>(ts::kAddStack, static_cast<void*>(raw + 0xe0), type, amount, slot);
            if (theirs != AddStack(t.garrisonTypes, t.garrisonCounts, type, amount, slot) && bad++ < 5)
                test::Fail(__FILE__, __LINE__, "AddStack result");
            check(t, "AddStack");
            break;
        }
        }
    }
    std::printf("  %d runs (%d not reproduced, %d horde cases)\n", runs, notReproduced, hordes);
    CHECK_EQ(bad, 0);
}

// TH-T5: townManager::buildObj's newBuilding (game::CreatedBuildingId: createBuilding's return from the built mask,
// the horde slots read only where createBuilding reads them) against the image's town::createBuilding return: every
// town type x every building 0..43 x {the building not built and the rest random, the upgraded dwellings and the
// hordes built} (792 cases), then random towns. 0 refusals; the image is not run where ours says it faults (the horde
// chain past its fourth building).
TEST(Diff_TownState_CreatedBuilding) {
    h3mtest::MapStand st(test::OriginalDir());
    TownTables tt(st);
    if (!tt.ok) SKIP("no game data");
    std::mt19937 r(0x5d6a80);
    alignas(4) uint8_t raw[kTownStateSize] = {};
    int bad = 0, runs = 0, refused = 0, crashes = 0, upgraded = 0;
    const int fixed = kTownTypeCount * kBuildingCount * 2;
    for (int it = 0; it < fixed + test::Cases(4000); ++it) {
        TownState t = RandomTown(r, false);
        t.name.clear();
        int b = int(r() % kBuildingCount);
        if (it < fixed) {
            t.type = uint8_t(it / (kBuildingCount * 2));
            b = (it / 2) % kBuildingCount;
            if (it % 2) {  // the upgraded dwellings and the hordes built (the horde chain's arms)
                for (int k = 37; k <= 43; ++k)
                    if (r() % 2) t.built |= BuildingBit(k);
                for (int k : {18, 19, 24, 25})
                    if (r() % 2) t.built |= BuildingBit(k);
            }
            t.built &= ~BuildingBit(b);
        }
        WriteTown(raw, t);
        ++runs;
        bool crash = false;
        const std::optional<int> ours = CreatedBuildingId(t, b, tt.consts, crash);
        if (!ours) {
            if (crash) {
                ++crashes;
                continue;
            }
            ++refused;
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, "not reproduced: building " + std::to_string(b) + " type " + std::to_string(t.type));
            continue;
        }
        const int theirs = ref::CallThis<int>(ts::kCreateBuilding, static_cast<void*>(raw), b);
        upgraded += *ours != b;
        if (theirs != *ours && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "building " + std::to_string(b) + " type " + std::to_string(t.type) + ": " +
                                               std::to_string(theirs) + "/" + std::to_string(*ours));
    }
    std::printf("  %d buildObj results (%d not reproduced, %d where the original faults, %d upgraded hordes)\n", runs,
                refused, crashes, upgraded);
    CHECK(upgraded > 0);
    CHECK_EQ(refused, 0);
    CHECK_EQ(bad, 0);
}

// town::initializeSpells on random towns (types, mage guild levels, the Tower's library, excluded, forced and disabled
// spells) with the installed spell table and with synthetic ones (levels 0..6, chances with zeros).
TEST(Diff_TownState_Spells) {
    h3mtest::MapStand st(test::OriginalDir());
    TownTables tt(st);
    if (!tt.ok) SKIP("no game data");
    uint8_t* g = h3mtest::NewGame();
    h3mtest::MapStand::Use(g);
    std::mt19937 r(81);
    h3::Random rng;
    alignas(4) uint8_t raw[kTownStateSize] = {};
    alignas(4) uint8_t setup[0x88] = {};
    int bad = 0, runs = 0, notReproduced = 0, empty = 0, levelBans = 0;
    auto run = [&](const std::vector<SpellInfo>& spells, int count) {
        for (int it = 0; it < count; ++it) {
            TownState t = RandomTown(r, false);
            t.name.clear();
            t.built = (t.built & ~0x1full) | (uint64_t(1) << (r() % 6)) - 1;
            if (r() % 3 == 0) t.builtIncluded |= BuildingBit(22);
            for (uint32_t& w : t.excludedSpells) w = r() % 2 ? 0 : uint32_t(r()) & uint32_t(r()) & uint32_t(r());
            std::bitset<70> forced;
            uint32_t forcedWords[3] = {};
            for (int i = 0; i < 70; ++i)
                if (r() % 12 == 0) forced[size_t(i)] = true, forcedWords[i >> 5] |= 1u << (i & 31);
            std::memcpy(setup + 0x7c, forcedWords, 12);
            uint8_t disabled[70];
            for (uint8_t& d : disabled) d = r() % 10 == 0 ? uint8_t(1 + r() % 3) : 0;
            // TH-G7 (its own stream): one town in eight with every spell of one level banned by the map (the guild's
            // draw for that level finds nothing; spells of another level are not taken instead).
            static std::mt19937 levelBan(0x5be600u);
            if (levelBan() % 8 == 0) {
                const int32_t level = int32_t(1 + levelBan() % 5);
                for (size_t i = 0; i < 70 && i < spells.size(); ++i)
                    if (spells[i].level == level) disabled[i] = uint8_t(1 + levelBan() % 3);
                ++levelBans;
            }
            std::memcpy(g + ts::kDisabledSpells, disabled, 70);
            WriteTown(raw, t);
            const uint32_t seed = uint32_t(r());
            Seed(rng, seed);
            TownState ours = t;
            if (!InitializeSpells(ours, forced, spells, disabled, tt.consts, rng)) {
                ++notReproduced;
                continue;
            }
            ref::CallThis<void>(ts::kInitSpells, static_cast<void*>(raw), static_cast<void*>(setup));
            ++runs;
            for (int i = 0; i < kGuildLevelCount * kGuildSlotCount; ++i) empty += ours.spells[i / 6][i % 6] == -1;
            const std::string d = DiffTown(raw, ours);
            if (!d.empty() && bad++ < 5) test::Fail(__FILE__, __LINE__, "initializeSpells: " + d);
            if (!SameRng(rng) && bad++ < 5) test::Fail(__FILE__, __LINE__, "initializeSpells: RNG state");
        }
    };
    run(tt.spells, 6000);
    std::vector<uint8_t> table(kSpellCount * 0x88);
    std::memcpy(table.data(), Ptr(At<const uint8_t>(ts::kSpellsPtr)), table.size());
    for (int round = 0; round < 8; ++round) {
        std::vector<SpellInfo> spells = tt.spells;
        for (size_t i = 0; i < spells.size(); ++i) {
            spells[i].level = int32_t(r() % 7);
            for (int32_t& ch : spells[i].chance) ch = r() % 4 == 0 ? 0 : int32_t(r() % 30);
            Put32(&table[0x88 * i + 0x18], uint32_t(spells[i].level));
            std::memcpy(&table[0x88 * i + 0x44], spells[i].chance, 36);
        }
        TablePointer tp(ts::kSpellsPtr, table.data());
        run(spells, 1500);
    }
    h3mtest::MapStand::Use(st.gameObj.data());
    std::printf("  %d runs (%d not reproduced), %d empty slots; TH-G7: %d towns with a whole level banned\n", runs,
                notReproduced, empty, levelBans);
    CHECK(levelBans > 0);
    CHECK_EQ(bad, 0);
}

// H3IndexVector::ChooseRandom on random pools (minimum, availability, used entries) and the constructor.
TEST(Diff_TownState_NamePools) {
    std::mt19937 r(91);
    h3::Random rng;
    int bad = 0, runs = 0, skipped = 0;
    for (int it = 0; it < test::Cases(20000); ++it) {
        NameIndex ours = MakeNameIndex(int32_t(r() % 5) - 2, int32_t(r() % 20));
        alignas(4) uint8_t v[0x18] = {};
        if (it % 50 == 0) {  // the constructor
            const int32_t lo = int32_t(r() % 10) - 5, hi = lo - 1 + int32_t(r() % 20);  // max < min - 1 overruns
            ref::CallThis<void*>(ts::kNameCtor, static_cast<void*>(v), lo, hi);
            const NameIndex made = MakeNameIndex(lo, hi);
            const uint8_t* b = Ptr(v + 0xc);
            const size_t n = b ? size_t(Ptr(v + 0x10) - b) : 0;
            if ((I32(v) != made.minimum || I32(v + 4) != made.available || n != made.unused.size() ||
                 (n && std::memcmp(b, made.unused.data(), n) != 0)) && bad++ < 5)
                test::Fail(__FILE__, __LINE__, "H3IndexVector(" + std::to_string(lo) + ", " + std::to_string(hi) + ")");
            continue;
        }
        int set = 0;
        for (uint8_t& u : ours.unused) set += (u = uint8_t(r() % 3 != 0));
        ours.available = r() % 8 == 0 ? int32_t(r() % 4) - 2 : int32_t(r() % (set + 1));
        Put32(v, uint32_t(ours.minimum));
        Put32(v + 4, uint32_t(ours.available));
        std::vector<uint8_t> bytes = ours.unused;
        Put32(v + 0xc, uint32_t(uintptr_t(bytes.data())));
        Put32(v + 0x10, uint32_t(uintptr_t(bytes.data() + bytes.size())));
        Seed(rng, uint32_t(it * 31 + 7));
        const std::optional<int32_t> mine = ChooseRandom(ours, rng);
        if (!mine) {
            ++skipped;
            continue;
        }
        const int32_t theirs = ref::CallThis<int32_t>(ts::kChooseRandom, static_cast<void*>(v));
        ++runs;
        if ((theirs != *mine || I32(v + 4) != ours.available || bytes != ours.unused || !SameRng(rng)) && bad++ < 5)
            test::Fail(__FILE__, __LINE__, "ChooseRandom " + std::to_string(theirs) + "/" + std::to_string(*mine));
    }
    std::printf("  %d runs (%d not reproduced)\n", runs, skipped);
    CHECK_EQ(bad, 0);
}

namespace {

// A synthetic world in a game object made by the game constructor: the cells and the visibility array in our memory,
// the setup and town vectors allocated by the image, the dwellings, map info, players and heroes.
struct SyntheticWorld {
    uint8_t* g;
    MapHeader header;
    MapBody body;
    std::vector<uint8_t> cells, vision;  // the image's copies
    std::vector<TownSetup> setups;
    std::vector<Dwelling> dwellings;
    std::vector<uint8_t> dwellingBytes;
    std::vector<TownState> towns;
    std::vector<HeroState> heroes;
    std::array<uint8_t, 70> disabled{};
    int32_t mapKind = 2;
    bool nullSetups = false;  // no setups and the image's vector never allocated (begin NULL: GOG 0x4caaf0)

    void Put() const;
    void Clear() const;
};

void SyntheticWorld::Put() const {
    uint8_t* info = g + ts::kMapInfo;
    for (size_t off : {size_t(0x0d), size_t(0x0e), size_t(0x0f), size_t(0x10), size_t(0x11), size_t(0x12), size_t(0x13),
                       size_t(0x14), size_t(0x1c), size_t(0x30)})
        info[off] = header.raw[off];
    std::memcpy(info + 0x48, &header.raw[0x48], 12);
    uint8_t* fm = g + ts::kFullMap;
    Put32(fm + 0xd0, uint32_t(uintptr_t(cells.data())));
    Put32(fm + 0xd4, uint32_t(body.size));
    fm[0xd8] = body.underground;
    *At<uint32_t>(ts::kTileVision) = uint32_t(uintptr_t(vision.data()));
    At<int32_t>(ts::kMapSize)[0] = body.size;
    At<int32_t>(ts::kMapSize)[1] = body.size;
    // Setups and towns in the image's heap (processOnMapTowns may reallocate the town vector).
    uint8_t* sb = static_cast<uint8_t*>(ImageNew(setups.size() * 0x88 + 4));
    std::memset(sb, 0, setups.size() * 0x88);
    for (size_t i = 0; i < setups.size(); ++i) {
        const TownSetup& s = setups[i];
        uint8_t* e = sb + i * 0x88;
        Put32(e, s.id);
        e[4] = s.owner;
        e[5] = s.customBuildings;
        std::memcpy(e + 8, &s.built, 8);
        std::memcpy(e + 0x10, &s.disabled, 8);
        e[0x18] = s.fort;
        e[0x19] = s.customGarrison;
        std::memcpy(e + 0x1c, s.garrison.types, 28);
        std::memcpy(e + 0x38, s.garrison.counts, 28);
        e[0x54] = s.customName;
        PutVcStr(e + 0x58, s.name);
        Put32(e + 0x68, uint32_t(s.type));
        e[0x6c] = s.formation;
        for (int k = 0; k < 70; ++k) {
            if (s.possibleSpells[size_t(k)]) e[0x70 + (k >> 3)] |= uint8_t(1 << (k & 7));
            if (s.forcedSpells[size_t(k)]) e[0x7c + (k >> 3)] |= uint8_t(1 << (k & 7));
        }
    }
    Put32(g + ts::kSetups + 4, nullSetups ? 0 : uint32_t(uintptr_t(sb)));
    Put32(g + ts::kSetups + 8, nullSetups ? 0 : uint32_t(uintptr_t(sb + setups.size() * 0x88)));
    Put32(g + ts::kSetups + 12, nullSetups ? 0 : uint32_t(uintptr_t(sb + setups.size() * 0x88)));
    const size_t capacity = towns.size() + size_t(towns.size() % 3);
    uint8_t* tb = static_cast<uint8_t*>(ImageNew(capacity * kTownStateSize + 4));
    std::memset(tb, 0, capacity * kTownStateSize);
    for (size_t i = 0; i < towns.size(); ++i) WriteTown(tb + i * kTownStateSize, towns[i]);
    Put32(g + kGameTowns + 4, uint32_t(uintptr_t(tb)));
    Put32(g + kGameTowns + 8, uint32_t(uintptr_t(tb + towns.size() * kTownStateSize)));
    Put32(g + kGameTowns + 12, uint32_t(uintptr_t(tb + capacity * kTownStateSize)));
    Put32(g + ts::kDwellings + 4, uint32_t(uintptr_t(dwellingBytes.data())));
    Put32(g + ts::kDwellings + 8, uint32_t(uintptr_t(dwellingBytes.data() + dwellingBytes.size())));
    for (int i = 0; i < kHeroCount; ++i) {
        uint8_t* e = g + ts::kHeroes + size_t(i) * kHeroStateSize;
        std::memcpy(e + 0x91, heroes[size_t(i)].armyTypes, 28);
        std::memcpy(e + 0xad, heroes[size_t(i)].armyCounts, 28);
    }
    std::memcpy(g + ts::kDisabledSpells, disabled.data(), 70);
    Put32(g + ts::kMapKind, uint32_t(mapKind));
    ResetPlayerTowns(g);
    ClearRecords(g);
}

void SyntheticWorld::Clear() const {
    uint8_t* fm = g + ts::kFullMap;
    Put32(fm + 0xd0, 0);
    Put32(fm + 0xd4, 0);
    *At<uint32_t>(ts::kTileVision) = 0;
    At<int32_t>(ts::kMapSize)[0] = At<int32_t>(ts::kMapSize)[1] = 0;
    for (uint32_t off : {ts::kSetups, uint32_t(kGameTowns), ts::kDwellings})  // the elements are leaked
        for (uint32_t k = 4; k < 16; k += 4) Put32(g + off + k, 0);
    ClearRecords(g);
}

// Our cell fields into the image's 0x26-byte cell.
void PutCell(uint8_t* c, const MapCell& m) {
    std::memset(c, 0, h3::map::kCellSize);
    Put32(c, m.setup);
    c[4] = m.terrain;
    std::memcpy(c + 0xc, &m.flags, 2);
    std::memcpy(c + 0x1e, &m.objectType, 4);
    std::memcpy(c + 0x22, &m.objectSubtype, 2);
}

TownSetup RandomSetup(std::mt19937& r, int sameType) {
    TownSetup s;
    s.id = uint32_t(r());
    s.owner = r() % 3 == 0 ? 0xff : uint8_t(r() % 8);
    s.type = sameType >= 0 ? sameType : int32_t(r() % kTownTypeCount);
    s.customName = r() % 4 == 0 ? uint8_t(1 + r() % 2) : 0;
    if (s.customName) s.name = r() % 5 == 0 ? std::string() : "Town " + std::to_string(r() % 1000);
    s.customGarrison = r() % 3 == 0 ? 1 : 0;
    for (int k = 0; k < 7; ++k) {
        const uint32_t pick = r() % 6;
        s.garrison.types[k] = pick == 0 ? -1 : pick == 1 ? -2 - int32_t(r() % 14) : int32_t(r() % kCreatureCount);
        s.garrison.counts[k] = r() % 4 == 0 ? int32_t(r() % 5) - 2 : int32_t(r() % 60);
    }
    s.customBuildings = r() % 2 ? uint8_t(1 + r() % 3) : 0;
    for (int k = 0; k < 48; ++k) {
        if (r() % 3 == 0) s.built |= uint64_t(1) << k;
        if (r() % 6 == 0) s.disabled |= uint64_t(1) << k;
    }
    s.fort = r() % 2 ? uint8_t(1 + r() % 2) : 0;
    s.formation = uint8_t(r() % 2);
    for (int k = 0; k < 70; ++k) {
        s.possibleSpells[size_t(k)] = r() % 10 == 0;
        s.forcedSpells[size_t(k)] = r() % 25 == 0;
    }
    return s;
}

SyntheticWorld RandomWorld(std::mt19937& r, uint8_t* g) {
    SyntheticWorld w;
    w.g = g;
    const int32_t size = int32_t(6 + r() % 36);
    const bool under = r() % 2 != 0;
    for (int p = 0; p < 8; ++p) w.header.raw[0x0d + size_t(p)] = r() % 8 == 0 ? 0xff : uint8_t(r() % 4);
    w.header.raw[0x1c] = under ? 1 : 0;
    w.header.raw[0x30] = r() % 3 == 0 ? 4 : uint8_t(r() % 11);
    if (r() % 4 == 0) {  // any town
        w.header.SetU16(0x48, r() % 2 ? 0xffff : 0x3ff);
        w.header.SetU16(0x4c, r() % 2 ? 0xffff : 0x3ff);
        w.header.raw[0x50] = r() % 2 ? 0xff : 0x0f;
    } else {
        w.header.SetU16(0x48, uint16_t(r() % size));
        w.header.SetU16(0x4c, uint16_t(r() % size));
        w.header.raw[0x50] = uint8_t(r() % 2);
    }
    w.mapKind = int32_t(r() % 3);
    h3::map::InitMapBody(w.body, size, under ? 1 : 0);
    const size_t n = w.body.cells.size();
    // Setups: usually a handful; sometimes many of one type without names to empty its pool.
    const bool crowd = r() % 5 == 0;
    const int count = crowd ? int(20 + r() % 40) : int(r() % 14);
    const int crowdType = crowd ? int(r() % kTownTypeCount) : -1;
    for (int i = 0; i < count; ++i) {
        TownSetup s = RandomSetup(r, crowd && r() % 4 ? crowdType : -1);
        if (crowd) s.customName = 0;
        w.setups.push_back(s);
    }
    // A map without towns read by the game leaves the setup vector unallocated (coverage round 20).
    if (count == 0) w.nullSetups = r() % 2 == 0;
    for (size_t i = 0; i < n; ++i) {
        MapCell& c = w.body.cells[i];
        c.terrain = r() % 3 == 0 ? 8 : uint8_t(r() % 10);
        c.flags = uint16_t(r() % 4 == 0 ? (r() & 0x1100) : 0);
        const uint32_t pick = r() % 40;
        c.objectType = pick == 0 ? 8 : pick == 1 ? int32_t(r() % 232) : 0;
        if (c.objectType == 77 || c.objectType == 98) c.objectType = 0;  // town cells come below
        c.setup = uint32_t(r());
    }
    // Town entrances: each setup on one or two cells (98 or 77), some setups on none.
    for (int i = 0; i < count; ++i) {
        const int cellsOf = r() % 8 == 0 ? 0 : r() % 10 == 0 ? 2 : 1;
        for (int k = 0; k < cellsOf; ++k) {
            MapCell& c = w.body.cells[r() % n];
            c.objectType = r() % 3 == 0 ? 77 : 98;
            c.objectSubtype = int16_t(r() % 9);
            c.flags = uint16_t(c.flags | 0x1000);
            c.setup = uint32_t(i);
        }
    }
    for (size_t i = 0; i < n; ++i)  // town cells without the entrance flag
        if (r() % 50 == 0) {
            w.body.cells[i].objectType = r() % 2 ? 98 : 77;
            w.body.cells[i].flags = uint16_t(w.body.cells[i].flags & ~0x1000);
        }
    for (uint8_t& v : w.body.tileVision) v = r() % 4 == 0 ? uint8_t(r()) : 0;
    w.cells.assign(n * h3::map::kCellSize, 0);
    for (size_t i = 0; i < n; ++i) PutCell(&w.cells[i * h3::map::kCellSize], w.body.cells[i]);
    w.vision = w.body.tileVision;
    // Dwellings with owners and first creatures (elementals for the RoE rule).
    for (int i = int(r() % 14); i > 0; --i) {
        Dwelling d;
        d.owner = r() % 3 == 0 ? 0xff : uint8_t(r() % 8);
        d.creatures[0] = r() % 4 == 0 ? int32_t(0x70 + r() % 4) : int32_t(r() % kCreatureCount);
        if (r() % 3 == 0) {  // a creature of a town the setups have
            const TownSetup* s = count ? &w.setups[r() % size_t(count)] : nullptr;
            if (s) d.creatures[0] = kTownCreatures[s->type][r() % 14];
        }
        w.dwellings.push_back(d);
    }
    w.dwellingBytes.assign(w.dwellings.size() * 0x5c, 0);
    for (size_t i = 0; i < w.dwellings.size(); ++i) {
        Put32(&w.dwellingBytes[i * 0x5c + 4], uint32_t(w.dwellings[i].creatures[0]));
        w.dwellingBytes[i * 0x5c + 0x57] = w.dwellings[i].owner;
    }
    // Towns of a previous game: fewer, as many or more than the setups.
    const int old = r() % 3 == 0 ? 0 : int(r() % (count + 6));
    for (int i = 0; i < old; ++i) w.towns.push_back(RandomTown(r, true));
    w.heroes.resize(kHeroCount);
    for (HeroState& h : w.heroes)
        for (int k = 0; k < 7; ++k) {
            h.armyTypes[k] = r() % 3 == 0 ? -1 : int32_t(r() % kCreatureCount);
            h.armyCounts[k] = int32_t(r() % 30);
        }
    for (uint8_t& d : w.disabled) d = r() % 15 == 0 ? 1 : 0;
    return w;
}

}  // namespace

// game::setVisibility directly: positions inside and outside the map, both levels, players -1..8, radii up to 40,
// teams, the drop flag and the replay flag.
TEST(Diff_TownState_Visibility) {
    h3mtest::MapStand st(test::OriginalDir());
    TownTables tt(st);
    if (!tt.ok) SKIP("no game data");
    uint8_t* g = h3mtest::NewGame();
    h3mtest::MapStand::Use(g);
    std::mt19937 r(101);
    int bad = 0, runs = 0, records = 0;
    for (int it = 0; it < test::Cases(3000); ++it) {
        SyntheticWorld w = RandomWorld(r, g);
        w.Put();
        std::vector<ShroudRecord> ours;
        std::array<PlayerTowns, 8> players{};
        h3::map::TownWorld tw;
        tw.constants = &tt.consts;
        tw.header = &w.header;
        tw.body = &w.body;
        tw.mapWidth = tw.mapHeight = w.body.size;
        tw.records = &ours;
        tw.players = &players;
        tw.currentPlayer = uint8_t(r() % 10);
        tw.replaying = r() % 6 == 0;
        for (int k = int(1 + r() % 3); k > 0; --k) {
            const int32_t x = int32_t(r() % (w.body.size + 20)) - 10, y = int32_t(r() % (w.body.size + 20)) - 10;
            const int32_t z = w.body.underground ? int32_t(r() % 2) : 0;
            const int32_t player = int32_t(r() % 10) - 1, radius = int32_t(r() % 4 == 0 ? r() % 41 : r() % 8);
            const bool drop = r() % 5 == 0;
            if (!h3::map::SetVisibility(x, y, z, player, radius, drop, tw)) continue;
            SavedGlobal<uint8_t> cp(ts::kCurrentPlayer), rp(ts::kReplaying);
            *cp.p = tw.currentPlayer;
            *rp.p = tw.replaying ? 1 : 0;
            ref::CallThis<void>(ts::kSetVisibility, static_cast<void*>(g), x, y, z, player, radius, int(drop));
            ++runs;
        }
        records += int(ours.size());
        std::string d = w.vision == w.body.tileVision ? CompareRecords(g, ours) : "visibility";
        if (!d.empty() && bad++ < 5) test::Fail(__FILE__, __LINE__, "setVisibility: " + d);
        w.Clear();
    }
    h3mtest::MapStand::Use(st.gameObj.data());
    std::printf("  %d calls, %d records kept\n", runs, records);
    CHECK_EQ(bad, 0);
}

// processOnMapTowns (with town::initialize, claimTown, setVisibility) on synthetic worlds: towns of a previous game
// (the vector grows, shrinks or stays, garrison heroes), random and real towns, custom names, garrisons (random levels)
// and buildings (.h3m bits that map to building 44), forts, owners, shipyards on water with boats and blocked cells,
// dwellings of the owners (the RoE elementals), teams, the grail victory, Towers whose old buildings reveal the map,
// empty name pools, disabled spells, map kinds, the current player and the replay flag.
TEST(Diff_TownState_Synthetic) {
    h3mtest::MapStand st(test::OriginalDir());
    TownTables tt(st);
    if (!tt.ok) SKIP("no game data");
    uint8_t* g = h3mtest::NewGame();
    h3mtest::MapStand::Use(g);
    RefreshPatch patch;
    // The word after the included table (a building cost; read for Conflux's .h3m building 44) varies per round.
    uint64_t* pastEnd = At<uint64_t>(ts::kIncluded) + kTownTypeCount * kBuildingCount;
    const uint64_t savedPastEnd = *pastEnd;
    TownConstants consts = tt.consts;
    std::mt19937 r(111);
    h3::Random rng;
    int bad = 0, rounds = 0, notReproduced = 0;
    size_t towns = 0, records = 0, refreshes = 0, grown = 0, shrunk = 0;
    for (int round = 0; round < test::Cases(1500); ++round) {
        SyntheticWorld w = RandomWorld(r, g);
        if (w.towns.size() < w.setups.size()) ++grown;
        if (w.towns.size() > w.setups.size()) ++shrunk;
        std::array<NameIndex, kTownTypeCount> pools = tt.Pools();
        std::array<PlayerTowns, 8> players{};
        std::vector<ShroudRecord> ours;
        OnMapTowns c;
        h3::map::TownWorld& tw = c.world;
        *pastEnd = consts.included[kTownTypeCount * kBuildingCount] = r() % 2 ? savedPastEnd : uint64_t(r()) << (r() % 40);
        tw.constants = &consts;
        tw.creatures = &tt.creatures;
        tw.spells = &tt.spells;
        tw.disabledSpells = w.disabled.data();
        tw.mapKind = w.mapKind;
        tw.header = &w.header;
        tw.body = &w.body;
        tw.mapWidth = tw.mapHeight = w.body.size;
        tw.dwellings = &w.dwellings;
        tw.players = &players;
        tw.records = &ours;
        tw.currentPlayer = uint8_t(r() % 8);
        tw.replaying = r() % 8 == 0;
        std::vector<HeroState> heroes = w.heroes;
        tw.heroes = &heroes;
        std::vector<TownState> mine = w.towns;
        tw.towns = &mine;
        c.setups = &w.setups;
        c.names = &pools;
        c.townNames = &tt.names;
        c.rng = &rng;
        std::vector<size_t> refreshed;
        c.refresh = [&](size_t cell) { refreshed.push_back(cell); };
        const uint8_t pattern = uint8_t(r());
        c.prototypeMemory = PatternTown(pattern);
        const uint32_t seed = uint32_t(r());
        Seed(rng, seed);
        if (h3::map::ProcessOnMapTowns(c) == h3::map::kNotReproduced) {
            ++notReproduced;
            continue;
        }
        w.Put();
        g_cellBase = w.cells.data();
        g_refreshed.clear();
        ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
        ImageProcess(g, tw.currentPlayer, tw.replaying, pattern);
        ++rounds;
        towns += mine.size();
        records += ours.size();
        refreshes += refreshed.size();
        std::string d = CompareTowns(g, mine);
        for (size_t i = 0; d.empty() && i < w.body.cells.size(); ++i) {
            const uint8_t* e = &w.cells[i * h3::map::kCellSize];
            if (I32(e + 0x1e) != w.body.cells[i].objectType || int16_t(e[0x22] | e[0x23] << 8) != w.body.cells[i].objectSubtype)
                d = "cell " + std::to_string(i);
        }
        if (d.empty() && w.vision != w.body.tileVision) d = "visibility";
        if (d.empty()) d = ComparePools(pools);
        if (d.empty()) d = ComparePlayers(g, players);
        if (d.empty()) d = CompareRecords(g, ours);
        if (d.empty()) d = CompareArmies(g, heroes);
        if (d.empty() && g_refreshed != refreshed) d = "refresh calls";
        if (d.empty() && !SameRng(rng)) d = "RNG state";
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "round " + std::to_string(round) + ": " + d);
        w.Clear();
    }
    *pastEnd = savedPastEnd;
    h3mtest::MapStand::Use(st.gameObj.data());
    std::printf("  %d rounds (%d not reproduced): %zu towns (vector grown %zu, shrunk %zu times), %zu shroud records, "
                "%zu refresh calls\n",
                rounds, notReproduced, towns, grown, shrunk, records, refreshes);
    CHECK_EQ(bad, 0);
}

// processOnMapTowns on the test maps: each map is read by both sides from the same state (LoadMapStand), then the
// state game::newMap leaves before processOnMapTowns (the players' town counts, no event records), then both sides run
// processOnMapTowns and everything it writes is compared.
TEST(Diff_TownState_OnMapTowns) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    h3mtest::MapStand st(game);
    TownTables tt(st);  // before LoadMapStand: it loads the trait tables again and keeps their copies
    if (!tt.ok) SKIP("no game data");
    h3mtest::LoadMapStand ls(st);
    CHECK(ls.Ready());
    RefreshPatch patch;
    int bad = 0, compared = 0, notLoaded = 0, notReproduced = 0, withTowns = 0;
    size_t towns = 0, randomTowns = 0, records = 0, owned = 0, customNames = 0;
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        std::string diff;
        if (ls.Load(gz.Data(), mi, uint32_t(mi * 7717 + 11), &diff) != h3mtest::LoadMapStand::Result::Same) {
            ++notLoaded;
            continue;
        }
        h3::map::LoadedMap& m = ls.ours;
        std::array<NameIndex, kTownTypeCount> pools = tt.Pools();
        std::array<PlayerTowns, 8> players{};
        std::vector<ShroudRecord> ours;
        std::vector<TownState> mine;  // loadMap cleared the image's town vector (end := begin)
        OnMapTowns c;
        h3::map::TownWorld& tw = c.world;
        tw.constants = &tt.consts;
        tw.creatures = &tt.creatures;
        tw.spells = &tt.spells;
        tw.disabledSpells = m.scenario.disabledSpells.data();
        tw.mapKind = ls.mapKind;
        tw.header = &m.header;
        tw.body = &m.map.body;
        tw.mapWidth = m.scenario.mapWidth;
        tw.mapHeight = m.scenario.mapHeight;
        tw.dwellings = &m.map.objects.dwellings;
        tw.players = &players;
        tw.records = &ours;
        tw.currentPlayer = uint8_t(mi % 8);
        tw.replaying = mi % 17 == 5;
        tw.towns = &mine;
        c.setups = &m.map.objects.townSetups;
        c.names = &pools;
        c.townNames = &tt.names;
        c.rng = &ls.rng;
        std::vector<size_t> refreshed;
        c.refresh = [&](size_t cell) { refreshed.push_back(cell); };
        const uint8_t pattern = uint8_t(0x11 * (mi % 15) + 3);
        c.prototypeMemory = PatternTown(pattern);
        for (const MapCell& cell : m.map.body.cells) randomTowns += cell.objectType == 77 && (cell.flags & 0x1000);
        if (h3::map::ProcessOnMapTowns(c) == h3::map::kNotReproduced) {
            ++notReproduced;
            std::printf("  not reproduced: %s\n", name.c_str());
            continue;
        }
        ResetPlayerTowns(ls.g);
        ClearRecords(ls.g);
        g_cellBase = Ptr(ls.fm + 0xd0);
        g_refreshed.clear();
        ImageProcess(ls.g, tw.currentPlayer, tw.replaying, pattern);
        ++compared;
        withTowns += !mine.empty();
        towns += mine.size();
        records += ours.size();
        for (const TownState& t : mine) owned += t.owner >= 0;
        for (const TownSetup& s : m.map.objects.townSetups) customNames += s.customName != 0;
        std::string d = CompareTowns(ls.g, mine);
        if (d.empty()) d = h3mtest::ComparePlacedCells(m.map.body, ls.fm);
        if (d.empty()) d = ComparePools(pools);
        if (d.empty()) d = ComparePlayers(ls.g, players);
        if (d.empty()) d = CompareRecords(ls.g, ours);
        if (d.empty() && g_refreshed != refreshed) d = "refresh calls";
        if (d.empty() && !SameRng(ls.rng)) d = "RNG state";
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": " + d);
        ClearRecords(ls.g);
    }
    std::printf("  %d maps compared (%d with towns; %d not loaded alike, %d not reproduced): %zu towns (%zu random, %zu "
                "owned, %zu custom names), %zu shroud records\n",
                compared, withTowns, notLoaded, notReproduced, towns, randomTowns, owned, customNames, records);
    CHECK_EQ(bad, 0);
}

// armyGroup::swap (the town's and the hero screens' army strips) with counts near 32767 and 65535 and random ones: the
// moved count passes through 16 bits (SoD_SP's FixCreaturesOverflow off, the original; its other state is
// HdSodSp_FixCreaturesOverflow_Swap on the HD stand). No game data needed.
TEST(Diff_ArmyGroupSwap_Counts) {
    constexpr ref::Addr kArmySwap = {0x44aa30, 0x44b2c0};  // thiscall armyGroup::swap(srcIndex, dest*, destIndex)
    // The run's options that read the whole count: HD.TE's (HD+.AiRules) and SoD_SP's FixCreaturesOverflow.
    const h3::mod::Options run = h3::mod::Current();
    h3::mod::Current() = h3::mod::Options{};
    h3::mod::Current().hd.aiRules = run.hd.aiRules;
    h3::mod::Current().sodsp.loaded = run.sodsp.loaded;
    h3::mod::Current().sodsp.fixCreaturesOverflow = run.sodsp.fixCreaturesOverflow;
    std::mt19937 r(0x44ad60);
    auto count = [&]() -> int32_t {
        switch (r() % 6) {
        case 0: return int32_t(32760 + r() % 16);
        case 1: return int32_t(65528 + r() % 16);
        case 2: return int32_t(r());
        case 3: return -int32_t(r() % 70000);
        default: return int32_t(r() % 200000);
        }
    };
    int differ = 0, narrowed = 0;
    const int cases = test::Cases(20000);
    for (int i = 0; i < cases && differ < 5; ++i) {
        int32_t theirs[2][14], ours[2][14];  // armyGroup: types[7], counts[7]
        for (int a = 0; a < 2; ++a)
            for (int k = 0; k < 7; ++k) {
                theirs[a][k] = int32_t(r() % 5) - 1;
                theirs[a][7 + k] = count();
            }
        std::memcpy(ours, theirs, sizeof ours);
        const bool same = r() % 4 == 0;
        const int src = int(r() % 7), dest = int(r() % 7);
        narrowed += int16_t(theirs[0][7 + src]) != theirs[0][7 + src];
        int32_t* d = same ? theirs[0] : theirs[1];
        ref::CallThis<void>(kArmySwap, static_cast<void*>(theirs[0]), src, static_cast<void*>(d), dest);
        int32_t* od = same ? ours[0] : ours[1];
        h3::game::ArmyGroupSwap(ours[0], ours[0] + 7, src, od, od + 7, dest);
        if (std::memcmp(theirs, ours, sizeof ours) != 0) {
            ++differ;
            std::printf("    case %d: %d -> %d%s: theirs %d / %d, ours %d / %d\n", i, src, dest, same ? " (one army)" : "",
                        theirs[0][7 + src], d[7 + dest], ours[0][7 + src], od[7 + dest]);
        }
    }
    std::printf("    %d cases, %d moved counts outside 16 bits\n", cases, narrowed);
    CHECK_EQ(differ, 0);
    CHECK(narrowed > 0);
}
