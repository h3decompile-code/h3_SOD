// The whole random map generator (h3/rmg/generator.h; GOG only): TRandomMapRequest::generateToFile 0x54bf60 in the
// image (time() patched to return the seed, operator new zeroing its memory, a fake TAbstractFile recording the
// bytes writeMap writes) against GenerateToFile with the same request and seed. Every call of generate's body
// (initializeZones .. createRivers) is redirected through a thunk that snapshots the image's generator afterwards:
// every map cell, every object, the zones, the prototypes' reference counts, the generator's counters and the RNG;
// the port's checkpoints are compared with them in order, then the written .h3m streams byte for byte.
#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <exception>
#include <fstream>
#include <iterator>
#include <set>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/coverage.h"
#include "difftest/h3m_load_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "difftest/rng_trace.h"
#include "difftest/rmg_maps.h"
#include "h3/game/database.h"
#include "h3/map/h3m_library.h"
#include "h3/res/exe_image.h"
#include "h3/res/gzip.h"
#include "h3/res/loader.h"
#include "h3/res/lodset.h"
#include "h3/rmg/generator.h"
#include "h3/rmg/rmg_template.h"
#include "test.h"
#ifdef H3_HD_STAND
#include "difftest/hd_options.h"
#include "difftest/hd_stand.h"
#endif

using namespace h3::res;
using h3::rmg::Stage;

namespace {
// The addresses of this file are the GOG exe's; h3_hdstand (H3_HD_STAND) runs the exe HD Mod regenerates (ENG HD): the
// same code, moved by a constant in each stretch.
constexpr uint32_t At(uint32_t gog) {
#ifdef H3_HD_STAND
    struct Stretch {
        uint32_t from, to;
        int32_t move;
    };
    constexpr Stretch kStretches[] = {
        {0x4f9000, 0x4fa000, 0x690},  {0x530000, 0x535000, 0x4d0}, {0x535000, 0x54d000, 0x4f0}, {0x5b3780, 0x5b3800, 0x310},
        {0x5b3900, 0x5b3b00, 0x300},  {0x60a000, 0x617d00, 0x5c0}, {0x617d00, 0x61b000, 0x5d0}, {0x640000, 0x643000, 0x10},
        {0x69c000, 0x69e000, 0x50},   {0x69e5d0, 0x69e600, 0x58}, {0x69e650, 0x69e6a0, 0x40},  {0x6a4000, 0x6a4200, 0xc8},  {0x6a8000, 0x6a8200, 0x68},
    };
    for (const Stretch& s : kStretches)
        if (gog >= s.from && gog < s.to) return gog + uint32_t(s.move);
    throw "no such stretch";  // (at compile time: an error)
#else
    return gog;
#endif
}

namespace g {
constexpr uint32_t kSrand = At(0x617e4f), kRand = At(0x617e5c);
constexpr uint32_t kOperatorNew = At(0x616ed2), kNhMalloc = At(0x61a417), kOperatorDelete = At(0x60ab30);
// type_random_map: the cell array's operator new in the constructor 0x530fb0 (the only `new TRmgMapItem[]`); its
// delete[] (TRmgMapItem's destructor 0x530ee0 pushed for the eh vector destructor iterator 0x617cbc, then operator
// delete) is inlined in the destructors of the map and of the generators that hold one (11 sites).
constexpr uint32_t kCellsNewCall = At(0x531007), kCellDtor = At(0x530ee0), kVectorDtorIterator = At(0x617cbc);
constexpr uint32_t kBaseCtor = At(0x536070), kBaseCtorEnd = At(0x53616b);
constexpr uint32_t kGenerate = At(0x549930), kGenerateEnd = At(0x549cab);
constexpr uint32_t kGenerateRequest = At(0x54c090);  // thiscall(TRandomMapRequest*, const char* fileName, progress)
constexpr uint32_t kGenerateToFile = At(0x54bf60);  // thiscall(TRandomMapRequest*, TAbstractFile*, progress) -> result
constexpr uint32_t kRmgDirections = At(0x69cdc0), kShipyardOffsets = At(0x69ce00), kTileDirections = At(0x6a80a8);
constexpr uint32_t kPatternRuleCtor = At(0x5b3780), kTableRuleCtor = At(0x5b3a20), kPatternTableCtor = At(0x5b3940);
constexpr uint32_t kPatternTable = At(0x6a4158), kRules = At(0x642bd8);
constexpr uint32_t kRock = At(0x6424a8), kLand = At(0x642628), kDirt = At(0x6428a0), kSand = At(0x642a10), kWater = At(0x642ad0);
constexpr uint32_t kLineTableCtor = At(0x4f9be0), kRoadTable = At(0x69e650), kRoadPatterns = At(0x6411ac);
constexpr uint32_t kRiverTable = At(0x69e5d0), kRiverPatterns = At(0x641140);
}  // namespace g
namespace init {
constexpr ref::Addr kArtMasksCtor = {0x44c8d0, 0x44d180}, kArtCombosCtor = {0x44c630, 0x44cee0};
constexpr ref::Addr kInitCreatures = {0x47abc0, 0x47b240}, kInitArtifacts = {0x44ca20, 0x44d2d0};
constexpr ref::Addr kInitSpells = {0x59e390, 0x59e520}, kInitHeroes = {0x4e6850, 0x4e6530};
constexpr ref::Addr kInitObjTypes = {0x41b6b0, 0x41b5c0};
}  // namespace init

template <class T>
T Get(uint32_t base, uint32_t off) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(uintptr_t(base + off)), sizeof v);
    return v;
}
uint32_t VecBegin(uint32_t vec) { return Get<uint32_t>(vec, 4); }
uint32_t VecCount(uint32_t vec, uint32_t elem) {
    const uint32_t b = Get<uint32_t>(vec, 4);
    return b ? (Get<uint32_t>(vec, 8) - b) / elem : 0;
}

// operator new with zeroed memory and zeroed slack after it (the port's convention for the memory right after a map
// array, CellGrid::kPhantomCells cells of 0x30 bytes).
void* __cdecl ZeroingNew(uint32_t size) {
    void* p = ref::CallCdecl<void*>(g::kNhMalloc, size + 0x100, 1);
    if (p) std::memset(p, 0, size + 0x100);
    return p;
}

// RMG-23 measurement (H3_RMG_NOZERO=1 with H3_RMG_IMAGE_ONLY=1, Diff_RmgGenerate): the image's operator new and the
// stack below generate are left as they are, and TRmgZone's constructor 0x5329e0 called from buildZoneBoundaries
// (the stack test slot and the new'd water slots) logs the slot's m_allowedTowns (+0x41, 9 bytes) it reads.
bool NoZero() {
    static const bool on = std::getenv("H3_RMG_NOZERO") != nullptr;
    return on;
}
struct AllowedTownsLog {
    int calls[2] = {0, 0}, nonzero[2] = {0, 0}, randTaken[2] = {0, 0};
    uint32_t firstAt = 0;
} g_allowedLog;
constexpr uint32_t kZoneCtor = At(0x5329e0);
void* LogZoneCtor(int site, void* self, const uint8_t* slot) {
    int set = 0;
    for (int k = 0; k < 9; ++k) set += slot[0x41 + k] != 0;
    ++g_allowedLog.calls[site];
    if (set) ++g_allowedLog.nonzero[site], ++g_allowedLog.randTaken[site];
    if (set && g_allowedLog.nonzero[0] + g_allowedLog.nonzero[1] <= 8) {
        std::printf("    allowed towns read at %s: ", site ? "a water slot (new)" : "the stack test slot");
        for (int k = 0; k < 9; ++k) std::printf("%02x", slot[0x41 + k]);
        std::printf("\n");
    }
    return ref::CallThis<void*>(kZoneCtor, self, slot);
}
void* __fastcall LogZoneCtorStack(void* self, void*, const uint8_t* slot) { return LogZoneCtor(0, self, slot); }

// RMG-23a: the stack test slot's allowed towns hold the residue of the last heap call at that depth in the game (never
// all zero); the stand zeroes the stack, so the slot gets the residue the port models (free's return address
// 0x0061960a in bytes 3..6) right before the constructor reads it.
void* __fastcall ResidueZoneCtorStack(void* self, void*, uint8_t* slot) {
    static const uint8_t kResidue[9] = {0, 0, 0, 0x0a, 0x96, 0x61, 0, 0, 0};
    std::memcpy(slot + 0x41, kResidue, sizeof kResidue);
    return ref::CallThis<void*>(kZoneCtor, self, slot);
}
void* __fastcall LogZoneCtorWater(void* self, void*, const uint8_t* slot) { return LogZoneCtor(1, self, slot); }

__declspec(noinline) void ZeroStack() {
    if (NoZero()) return;
    volatile uint8_t buffer[0x20000];
    for (auto& b : buffer) b = 0;
}

int32_t g_seed = 0;
long __cdecl FakeTime(long* t) {
    if (t) *t = g_seed;
    return g_seed;
}

struct Patch {
    uint32_t va;
    uint8_t saved[5];
    void Jump(uint32_t at, const void* to) {
        va = at;
        uint8_t* p = reinterpret_cast<uint8_t*>(uintptr_t(at));
        std::memcpy(saved, p, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(to) - (at + 5));
        p[0] = 0xE9;
        std::memcpy(p + 1, &rel, 4);
    }
    void Call(uint32_t at, const void* to) {  // retarget the E8 rel32 at `at`
        va = at;
        uint8_t* p = reinterpret_cast<uint8_t*>(uintptr_t(at));
        std::memcpy(saved, p, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(to) - (at + 5));
        std::memcpy(p + 1, &rel, 4);
    }
    void Restore() const { std::memcpy(reinterpret_cast<uint8_t*>(uintptr_t(va)), saved, 5); }
};

uint32_t CallTarget(uint32_t at) { return at + 5 + Get<uint32_t>(at, 1); }

// ORDER-DEP2: the image's map cell arrays (type_random_map's `new TRmgMapItem[width * height * levels]`: the
// generator's map and each treasure group's) in a region of their own. The original indexes them without a check
// (getMapItem). Out of the heap, what lay around an array was other blocks: a road predecessor (-1,-1,-1), the cell
// (height+1)*width+1 cells before the array, was read and written in another block - harmless in a fresh process,
// but in a long chain an entry of the image's small-block heap or of a Windows heap (FULL-CRASH-16's second run: the
// freeze line's Diff_E2E_HumanCrashProbes died with 0xC0000374, a replay with an access violation inside the
// small-block heap; H3_SBH_CHECK found an entry broken right after Diff_RmgGenerate@0/10's request #1910, "predecessor
// off the map", and never with the test alone; with this region the image writes into the reserved pages there). Now
// the array has zeroed committed memory right before it and after it (kCellsMargin, with ZeroingNew's slack: the
// cells a row or a cell off the array read as zero, as the port's phantom cells and scratch cell take them, and what
// the image writes there stays there) and reserved pages (never committed) past that: an access farther off always
// faults (guarded: a fault alike or a refusal, as the test counts it), whatever the tests before left in the heap.
struct GuardedBlock {
    uint32_t block;
    void* base;
};
std::vector<GuardedBlock> g_guardedCells;
constexpr uint32_t kCellsMargin = 0x2000;  // 170 cells: a row of the widest map and a cell
void* __cdecl GuardedCellsNew(uint32_t size) {
    const uint32_t guard = (2 * size + 0x10000 + 0xffff) & ~0xffffu;  // past a whole level before and after
    const uint32_t commit = kCellsMargin + ((size + 0x100 + 0xfff) & ~0xfffu) + kCellsMargin;
    uint8_t* base = static_cast<uint8_t*>(VirtualAlloc(nullptr, 2 * guard + commit, MEM_RESERVE, PAGE_NOACCESS));
    if (!base) return ZeroingNew(size);
    if (!VirtualAlloc(base + guard - kCellsMargin, commit, MEM_COMMIT, PAGE_READWRITE)) {
        VirtualFree(base, 0, MEM_RELEASE);
        return ZeroingNew(size);
    }
    g_guardedCells.push_back({uint32_t(uintptr_t(base + guard)), base});
    return base + guard;
}
void __cdecl GuardedCellsDelete(void* p) {
    for (size_t i = 0; i < g_guardedCells.size(); ++i)
        if (g_guardedCells[i].block == uint32_t(uintptr_t(p))) {
            VirtualFree(g_guardedCells[i].base, 0, MEM_RELEASE);
            g_guardedCells.erase(g_guardedCells.begin() + ptrdiff_t(i));
            return;
        }
    ref::CallCdecl<void>(g::kOperatorDelete, p);
}
// The arrays of generators a fault left behind (never destroyed), given back with the patches.
void FreeGuardedCells() {
    for (const GuardedBlock& b : g_guardedCells) VirtualFree(b.base, 0, MEM_RELEASE);
    g_guardedCells.clear();
}

// The CRT RNG state of the image: _getptd()->_holdrand (+0x14); rand starts with the call to _getptd.
uint32_t ImageRandState() {
    if (rngtrace::On()) return rngtrace::ImageState();  // rand's entry is the trace's jump
#ifdef H3_HD_STAND
    constexpr uint32_t getptd = 0x61d8c3;  // rand's entry may be HD+'s jump
#else
    static const uint32_t getptd = CallTarget(g::kRand);
#endif
    return Get<uint32_t>(ref::CallCdecl<uint32_t>(getptd), 0x14);
}

// --- Snapshots ----------------------------------------------------------------------------------------------------

struct CellSnap {
    int32_t v[24];
    bool operator==(const CellSnap& o) const { return std::memcmp(v, o.v, sizeof v) == 0; }
};
const char* const kCellFields[24] = {"objects", "prevX", "prevY", "prevZ", "cost", "zonePathCost", "objectDistance",
                                     "zone", "connectionZone", "terrain", "frame", "riverType", "riverFrame",
                                     "roadType", "roadFrame", "blockedDirections", "connectionDirection", "flags",
                                     "present", "guardColor", "-", "-", "-", "-"};

struct Snapshot {
    int32_t stage = 0;
    uint32_t rng = 0;
    int32_t value = 0;  // light stages: the call's result
    std::vector<CellSnap> cells;
    std::vector<std::string> objects;
    std::vector<std::string> zones;
    std::string scalars;
    std::vector<int32_t> values;  // every definition's getValue in every zone
};

// Our kinds: Plain, Monster, Town, Flaggable, Artifact, ResourceLump, BlackBox, SeerHut, QuestArtifact, KeyTent,
// Scholar, Shrine, SpellScroll, WitchHut, Hero.
int KindOfVtable(uint32_t vt) {
    switch (vt) {
    case At(0x640a74): return 0;
    case At(0x640a84): return 1;
    case At(0x640a94): return 2;
    case At(0x640aa4): return 3;
    case At(0x640ab4): return 4;
    case At(0x640ac4): return 5;
    case At(0x640ad4): return 6;
    case At(0x640b04): return 7;
    case At(0x640af4): return 8;
    case At(0x640ae4): return 9;
    case At(0x640b24): return 10;
    case At(0x640b34): return 11;
    case At(0x640b44): return 12;
    case At(0x640b54): return 13;
    case At(0x640b14): return 14;
    default: return 100;
    }
}

std::string ObjectText(int kind, int32_t type, int32_t subtype, int32_t x, int32_t y, int32_t z,
                       const std::vector<int32_t>& fields) {
    std::string s = std::to_string(kind) + " " + std::to_string(type) + "/" + std::to_string(subtype) + " @" +
                    std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z) + " [";
    for (int32_t f : fields) s += std::to_string(f) + ",";
    return s + "]";
}

std::vector<int32_t> ImageObjectFields(uint32_t o, int kind) {
    switch (kind) {
    case 1: return {Get<int32_t>(o, 0x1c), Get<int32_t>(o, 0x20), Get<int32_t>(o, 0x24)};
    case 2: return {Get<int32_t>(o, 0x1c), Get<int32_t>(o, 0x20), Get<uint8_t>(o, 0x24)};
    case 6: {
        std::vector<int32_t> f{Get<int32_t>(o, 0x1c)};
        for (int r = 0; r < 7; ++r) f.push_back(Get<int32_t>(o, 0x20 + 4 * r));
        f.push_back(Get<int32_t>(o, 0x3c));
        f.push_back(Get<int32_t>(o, 0x40));
        const uint32_t sb = VecBegin(o + 0x44), n = VecCount(o + 0x44, 4);
        for (uint32_t i = 0; i < n; ++i) f.push_back(Get<int32_t>(sb, 4 * i));
        return f;
    }
    case 7:
        return {Get<int32_t>(o, 0x1c), Get<int32_t>(o, 0x20), Get<int32_t>(o, 0x24), Get<int32_t>(o, 0x28),
                Get<int32_t>(o, 0x2c), Get<int32_t>(o, 0x30)};
    case 8: return {Get<uint32_t>(o, 0x20) != 0};
    case 9: return {Get<int32_t>(o, 0x20)};
    case 12: return {Get<int32_t>(o, 0x1c)};
    case 14: return {Get<int32_t>(o, 0x20), Get<int32_t>(o, 0x24), Get<int32_t>(o, 0x28)};
    default: return {};
    }
}

std::vector<int32_t> OurObjectFields(const h3::rmg::Object& o) {
    using K = h3::rmg::ObjectKind;
    switch (o.kind) {
    case K::Monster: return {o.objectId, o.count, o.disposition};
    case K::Town: return {o.objectId, o.player, o.hasFort};
    case K::BlackBox: {
        std::vector<int32_t> f{o.experience};
        for (int32_t r : o.resources) f.push_back(r);
        f.push_back(o.creatureType);
        f.push_back(o.creatureCount);
        for (int32_t s : o.spells) f.push_back(s);
        return f;
    }
    case K::SeerHut:
        return {o.artifact, o.experience, o.resourceType, o.resourceCount, o.creatureType, o.creatureCount};
    case K::QuestArtifact: return {o.seerHut != nullptr};
    case K::KeyTent: return {o.value};
    case K::SpellScroll: return {o.spell};
    case K::Hero: return {o.objectId, o.heroIndex, o.experience};
    default: return {};
    }
}

constexpr uint32_t kMapItems = 0x14, kMapWidth = 0x18, kMapHeight = 0x1c, kMapLevels = 0x20;
constexpr uint32_t kPrototypes = 0x34, kObjects = 0xec4, kZones = 0x10e0, kDisabledKeyTents = 0x1100;
constexpr uint32_t kRoadTargets = 0x14b0;

CellSnap ImageCell(uint32_t item) {
    CellSnap c{};
    c.v[0] = int32_t(VecCount(item, 4));
    c.v[1] = Get<int32_t>(item, 0x10), c.v[2] = Get<int32_t>(item, 0x14), c.v[3] = Get<int32_t>(item, 0x18);
    const uint32_t movement = Get<uint32_t>(item, 0x1c), zs = Get<uint32_t>(item, 0x20);
    const uint32_t tile = Get<uint32_t>(item, 0x24), data = Get<uint32_t>(item, 0x28), conn = Get<uint32_t>(item, 0x2c);
    c.v[4] = int32_t(movement & 0xffff), c.v[5] = int32_t(movement >> 16);
    c.v[6] = int32_t(zs & 0xffff), c.v[7] = int32_t(zs << 8) >> 24, c.v[8] = int32_t(zs) >> 24;
    c.v[9] = int32_t(tile << 26) >> 26, c.v[10] = int32_t(tile << 18) >> 24, c.v[11] = int32_t(tile << 14) >> 28;
    c.v[12] = int32_t(tile << 6) >> 24, c.v[13] = int32_t(tile << 2) >> 28;
    c.v[14] = int32_t(data << 24) >> 24, c.v[15] = int32_t((data >> 8) & 15), c.v[16] = int32_t((data >> 12) & 7);
    c.v[17] = int32_t(data >> 15);
    c.v[18] = int32_t(conn & 1), c.v[19] = int32_t((conn >> 1) & 15);
    return c;
}

CellSnap OurCell(const h3::rmg::MapCell& m) {
    CellSnap c{};
    c.v[0] = int32_t(m.objects.size());
    c.v[1] = m.previousX, c.v[2] = m.previousY, c.v[3] = m.previousZ;
    c.v[4] = m.cost, c.v[5] = m.zonePathCost, c.v[6] = m.objectDistance, c.v[7] = m.zone, c.v[8] = m.connectionZone;
    c.v[9] = m.terrain, c.v[10] = m.frame, c.v[11] = m.riverType, c.v[12] = m.riverFrame, c.v[13] = m.roadType;
    c.v[14] = m.roadFrame, c.v[15] = m.blockedDirections, c.v[16] = m.connectionDirection;
    const bool bits[17] = {m.flipX,          m.flipY,           m.riverFlipX,       m.riverFlipY,     m.roadFlipX,
                           m.roadFlipY,      m.coastal,         m.objectEntrance,   m.placementOutline,
                           m.connectionVisited, m.passable,     m.obstacleFill,     m.pathClearance,
                           m.paintZoneTerrain, m.riverJoinTarget, m.riverOutletTarget, m.nearRiver};
    int32_t flags = 0;
    for (int i = 0; i < 17; ++i) flags |= int32_t(bits[i]) << i;
    c.v[17] = flags;
    c.v[18] = m.connectionPresent, c.v[19] = m.guardColor;
    return c;
}

std::string ImageScalars(uint32_t gen, bool definitions) {
    std::string s = "id " + std::to_string(Get<int32_t>(gen, 0xf44)) + " seer " + std::to_string(Get<int32_t>(gen, 0xf58)) +
                    " key " + std::to_string(Get<int32_t>(gen, 0xf5c)) + " towns " +
                    std::to_string(Get<int32_t>(gen, 0xf60)) + " [";
    for (int i = 0; i < 9; ++i) s += std::to_string(Get<int32_t>(gen, 0xf64 + 4 * i)) + ",";
    s += "] heroes ";
    for (int i = 0; i < 156; ++i) s += char('0' + Get<uint8_t>(gen, 0xf88 + i));
    s += " arts ";
    for (int i = 0; i < 144; ++i) s += char('0' + Get<uint8_t>(gen, 0x1024 + i));
    s += " low " + std::to_string(Get<uint8_t>(gen, 0x10b4)) + " tents ";
    for (uint32_t i = 0; i < VecCount(gen + kDisabledKeyTents, 1); ++i)
        s += char('0' + Get<uint8_t>(VecBegin(gen + kDisabledKeyTents), i));
    s += " counts ";
    for (int i = 0; i < 232; ++i) s += std::to_string(Get<int32_t>(gen, 0x1110 + 4 * i)) + ",";
    s += " roads ";
    for (uint32_t i = 0; i < VecCount(gen + kRoadTargets, 12); ++i) {
        const uint32_t p = VecBegin(gen + kRoadTargets) + 12 * i;
        s += std::to_string(Get<int32_t>(p, 0)) + ":" + std::to_string(Get<int32_t>(p, 4)) + ":" +
             std::to_string(Get<int32_t>(p, 8)) + ",";
    }
    s += " monoliths " + std::to_string(VecCount(gen + 0x14c0, 4)) + "/" + std::to_string(VecCount(gen + 0x14d0, 4));
    s += " defs ";
    for (uint32_t i = 0; definitions && i < VecCount(gen + 0x10f0, 4); ++i) {
        const uint32_t d = Get<uint32_t>(VecBegin(gen + 0x10f0), 4 * i);
        s += std::to_string(Get<int32_t>(d, 4)) + "/" + std::to_string(Get<int32_t>(d, 8)) + "/" +
             std::to_string(Get<int32_t>(d, 0xc)) + "/" + std::to_string(Get<int32_t>(d, 0x10)) + ",";
    }
    s += " refs ";
    for (uint32_t t = 0; t < 232; ++t)
        for (uint32_t i = 0; i < VecCount(gen + kPrototypes + 0x10 * t, 4); ++i)
            s += std::to_string(Get<uint32_t>(Get<uint32_t>(VecBegin(gen + kPrototypes + 0x10 * t), 4 * i), 8));
    return s;
}

std::string OurScalars(const h3::rmg::Generator& gen, bool definitions) {
    std::string s = "id " + std::to_string(gen.nextObjectId) + " seer " + std::to_string(gen.nextSeerHutPrototypeIndex) +
                    " key " + std::to_string(gen.nextKeyTentColor) + " towns " +
                    std::to_string(gen.primaryTownZoneCount) + " [";
    for (int i = 0; i < 9; ++i) s += std::to_string(gen.primaryTownZoneCountsByAlignment[i]) + ",";
    s += "] heroes ";
    for (int i = 0; i < 156; ++i) s += char('0' + gen.disabledHeroes[i]);
    s += " arts ";
    for (int i = 0; i < 144; ++i) s += char('0' + gen.usedQuestArtifacts[i]);
    s += " low " + std::to_string(int(gen.questArtifactPoolLow)) + " tents ";
    for (uint8_t t : gen.disabledKeyTents) s += char('0' + t);
    s += " counts ";
    for (int i = 0; i < 232; ++i) s += std::to_string(gen.objectCountByType[i]) + ",";
    s += " roads ";
    for (const auto& p : gen.roadTargets)
        s += std::to_string(p.x) + ":" + std::to_string(p.y) + ":" + std::to_string(p.z) + ",";
    s += " monoliths " + std::to_string(gen.monolithsOneWay.size()) + "/" + std::to_string(gen.monolithsTwoWay.size());
    s += " defs ";
    for (const auto* d : gen.objectGenerators)
        if (definitions) s += std::to_string(d->objectType) + "/" + std::to_string(d->subtype) + "/" + std::to_string(d->value) + "/" +
             std::to_string(d->density) + ",";
    s += " refs ";
    for (const auto& list : gen.prototypes)
        for (const auto* p : list) s += std::to_string(p->refCount);
    return s;
}

Snapshot ImageSnapshot(uint32_t gen, int32_t stage) {
    Snapshot s;
    s.stage = stage;
    s.rng = ImageRandState();
    const uint32_t items = Get<uint32_t>(gen, kMapItems);
    const uint32_t n = Get<uint32_t>(gen, kMapWidth) * Get<uint32_t>(gen, kMapHeight) * Get<uint32_t>(gen, kMapLevels);
    s.cells.reserve(n);
    for (uint32_t i = 0; i < n; ++i) s.cells.push_back(ImageCell(items + 0x30 * i));
    for (uint32_t i = 0; i < VecCount(gen + kObjects, 4); ++i) {
        const uint32_t o = Get<uint32_t>(VecBegin(gen + kObjects), 4 * i);
        const int kind = KindOfVtable(Get<uint32_t>(o, 0));
        const uint32_t type = Get<uint32_t>(Get<uint32_t>(o, 4), 0);
        s.objects.push_back(ObjectText(kind, Get<int32_t>(type, 0x1c), Get<int32_t>(type, 0x20), Get<int32_t>(o, 8),
                                       Get<int32_t>(o, 0xc), Get<int32_t>(o, 0x10), ImageObjectFields(o, kind)));
    }
    for (uint32_t i = 0; i < VecCount(gen + kZones, 4); ++i) {
        const uint32_t z = Get<uint32_t>(VecBegin(gen + kZones), 4 * i);
        std::string t = "align " + std::to_string(Get<int32_t>(z, 4)) + " primary " +
                        std::to_string(Get<uint8_t>(z, 0x3c)) + " @" + std::to_string(Get<int32_t>(z, 0x30)) + "," +
                        std::to_string(Get<int32_t>(z, 0x34)) + "," + std::to_string(Get<int32_t>(z, 0x38)) +
                        " quest " + std::to_string(Get<int32_t>(z, 0x40)) + " entrances ";
        for (uint32_t e = 0; e < VecCount(z + 0x404, 8); ++e)
            t += std::to_string(Get<int32_t>(VecBegin(z + 0x404), 8 * e)) + ":" +
                 std::to_string(Get<int32_t>(VecBegin(z + 0x404), 8 * e + 4)) + ",";
        t += " counts ";
        for (int c = 0; c < 232; ++c)
            if (Get<int32_t>(z, 0x44 + 4 * c)) t += std::to_string(c) + "=" + std::to_string(Get<int32_t>(z, 0x44 + 4 * c)) + ",";
        t += " connected ";
        const uint32_t tz = Get<uint32_t>(z, 0);
        for (uint32_t c = 0; c < VecCount(tz + 0xc4, 0x1c); ++c) t += char('0' + Get<uint8_t>(VecBegin(tz + 0xc4) + 0x1c * c, 0xa));
        s.zones.push_back(t);
    }
    s.scalars = ImageScalars(gen, stage == int32_t(Stage::InitializeZones));
    for (uint32_t zi = 0; stage == int32_t(Stage::PlaceMines) && zi < VecCount(gen + kZones, 4); ++zi) {
        const uint32_t z = Get<uint32_t>(VecBegin(gen + kZones), 4 * zi);
        for (uint32_t i = 0; i < VecCount(gen + 0x10f0, 4); ++i) {
            const uint32_t d = Get<uint32_t>(VecBegin(gen + 0x10f0), 4 * i);
            s.values.push_back(ref::CallThis<int32_t>(Get<uint32_t>(Get<uint32_t>(d, 0), 4), d, z, gen));
        }
    }
    return s;
}

Snapshot OurSnapshot(const h3::rmg::Generator& gen, int32_t stage, uint32_t rng) {
    Snapshot s;
    s.stage = stage;
    s.rng = rng;
    s.cells.reserve(gen.cells.size());
    for (const auto& c : gen.cells) s.cells.push_back(OurCell(c));
    for (const auto* o : gen.objects)
        s.objects.push_back(ObjectText(int(o->kind), o->properties->type->type, o->properties->type->subtype,
                                       o->position.x, o->position.y, o->position.z, OurObjectFields(*o)));
    for (const auto& z : gen.zones) {
        std::string t = "align " + std::to_string(z->alignment) + " primary " + std::to_string(int(z->hasPrimaryTown)) +
                        " @" + std::to_string(z->primaryTownEntrance.x) + "," + std::to_string(z->primaryTownEntrance.y) +
                        "," + std::to_string(z->primaryTownEntrance.z) + " quest " +
                        std::to_string(z->questPlacementScore) + " entrances ";
        for (const auto& e : z->entrances) t += std::to_string(e.x) + ":" + std::to_string(e.y) + ",";
        t += " counts ";
        for (int c = 0; c < 232; ++c)
            if (z->objectCountByType[c]) t += std::to_string(c) + "=" + std::to_string(z->objectCountByType[c]) + ",";
        t += " connected ";
        for (const auto& c : z->templateZone->connections) t += char('0' + c.connected);
        s.zones.push_back(t);
    }
    s.scalars = OurScalars(gen, stage == int32_t(Stage::InitializeZones));
    for (size_t zi = 0; stage == int32_t(Stage::PlaceMines) && zi < gen.zones.size(); ++zi)
        for (size_t i = 0; i < gen.objectGenerators.size(); ++i) s.values.push_back(gen.DefinitionValueAt(i, zi));
    return s;
}

std::string CompareSnapshots(const Snapshot& a, const Snapshot& b, int32_t width, int32_t height) {
    if (a.stage != b.stage) return "stage " + std::to_string(a.stage) + " vs " + std::to_string(b.stage);
    if (a.value != b.value)
        return "result " + std::to_string(a.value) + " vs " + std::to_string(b.value) + " (" + a.scalars + " / " +
               b.scalars + (a.rng != b.rng ? ", RNG differs)" : ")");
    if (a.cells.size() != b.cells.size()) return "cell count";
    std::string d;
    int cellDiffs = 0;
    for (size_t i = 0; i < a.cells.size(); ++i) {
        if (a.cells[i] == b.cells[i]) continue;
        if (cellDiffs++ >= 4) continue;
        d += "\n      cell " + std::to_string(int32_t(i) % width) + "," + std::to_string(int32_t(i) / width % height) +
             "," + std::to_string(int32_t(i) / width / height) + ":";
        for (int f = 0; f < 20; ++f)
            if (a.cells[i].v[f] != b.cells[i].v[f])
                d += std::string(" ") + kCellFields[f] + " " + std::to_string(a.cells[i].v[f]) + " vs " +
                     std::to_string(b.cells[i].v[f]);
    }
    if (cellDiffs) d += "\n      (" + std::to_string(cellDiffs) + " cells differ)";
    for (size_t i = 0; i < a.objects.size() || i < b.objects.size(); ++i) {
        const std::string x = i < a.objects.size() ? a.objects[i] : "-", y = i < b.objects.size() ? b.objects[i] : "-";
        if (x != y) {
            d += "\n      object " + std::to_string(i) + " of " + std::to_string(a.objects.size()) + "/" +
                 std::to_string(b.objects.size()) + ": " + x + " vs " + y;
            break;
        }
    }
    for (size_t i = 0; i < a.zones.size() && i < b.zones.size(); ++i)
        if (a.zones[i] != b.zones[i]) {
            d += "\n      zone " + std::to_string(i) + ": " + a.zones[i] + "\n        vs " + b.zones[i];
            break;
        }
    if (a.scalars != b.scalars) {
        size_t i = 0;
        while (i < a.scalars.size() && i < b.scalars.size() && a.scalars[i] == b.scalars[i]) ++i;
        const size_t from = i > 40 ? i - 40 : 0;
        d += "\n      scalars: ..." + a.scalars.substr(from, 80) + "\n        vs ..." + b.scalars.substr(from, 80);
    }
    if (a.values.size() != b.values.size()) d += "\n      value count";
    for (size_t i = 0; i < a.values.size() && i < b.values.size(); ++i)
        if (a.values[i] != b.values[i]) {
            d += "\n      definition value " + std::to_string(i) + ": " + std::to_string(a.values[i]) + " vs " +
                 std::to_string(b.values[i]);
            break;
        }
    if (a.rng != b.rng) d += "\n      RNG state";
    return d;
}

// --- The image's checkpoints ---------------------------------------------------------------------------------------

std::vector<Snapshot> g_imageSnaps;
uint32_t g_imageGen = 0;
uint32_t g_stageTarget[32], g_stageReturn[32];  // by stage call index

// Stages from 16 on are light: the RNG and the call's result only.
constexpr int32_t kFirstLightStage = 16;

int32_t LightValue(int32_t stage, uint32_t eax) {
    if (stage == int32_t(Stage::CreateTreasureObject) || stage == int32_t(Stage::CreateGuard)) {
        if (!eax) return -1;
        const uint32_t type = Get<uint32_t>(Get<uint32_t>(eax, 4), 0);
        return Get<int32_t>(type, 0x1c) << 16 | (Get<int32_t>(type, 0x20) & 0xffff);
    }
    return int32_t(eax & 0xff);
}

bool g_recording = false;

// Round 26's injected states (Diff_RmgGenerate only):
// - g_preallocCells: after initializeZones every image cell whose objects vector was never allocated gets an empty
//   allocated one (begin == end, room for 4): the state of a cell that held an object which was then removed (VC6's
//   erase never frees). The original tests `begin && size > 0` where ours tests `!empty()` (createShipyardConnection
//   0x542028, createSubterraneanGate 0x54285f / 0x5428d2, prepareZoneConnections 0x544994, tryPlaceMine 0x545c0a):
//   the request must come out the same.
// - g_removeProbe: after createRivers (the last stage, both generators compared equal there) one cell of an object O
//   gets a second object P before and after O ([P, O, P]: overlapping footprints), then removeObject(O) runs on both
//   sides (the image's 0x54bc50, ours RemoveObject) and the generators are compared again: the find loop's next step
//   (0x54be66) and the erase's tail move (0x54be78 / 0x54be7a). The cell keeps P (writeMap reads m_objects).
bool g_preallocCells = false, g_removeProbe = false;
struct RemoveProbe {
    bool done = false;
    uint32_t cell = 0, removed = 0, other = 0;  // the cell's index, O's and P's indices in m_objects
};
RemoveProbe g_probe;
Snapshot ImageSnapshot(uint32_t gen, int32_t stage);
Snapshot g_probeSnap;

void SetVector(uint32_t vec, uint32_t begin, uint32_t end, uint32_t cap) {
    std::memcpy(reinterpret_cast<void*>(uintptr_t(vec + 4)), &begin, 4);
    std::memcpy(reinterpret_cast<void*>(uintptr_t(vec + 8)), &end, 4);
    std::memcpy(reinterpret_cast<void*>(uintptr_t(vec + 0xc)), &cap, 4);
}

void ImagePreallocCells(uint32_t gen) {
    const uint32_t items = Get<uint32_t>(gen, kMapItems);
    const uint32_t n = Get<uint32_t>(gen, kMapWidth) * Get<uint32_t>(gen, kMapHeight) * Get<uint32_t>(gen, kMapLevels);
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t item = items + 0x30 * i;
        if (VecBegin(item)) continue;
        const uint32_t p = uint32_t(uintptr_t(ZeroingNew(16)));
        if (!p) return;
        SetVector(item, p, p, p + 16);
    }
}

void ImageRemoveProbe(uint32_t gen) {
    g_probe = RemoveProbe{};
    const uint32_t objs = gen + kObjects, count = VecCount(objs, 4);
    if (count < 2) return;
    const uint32_t items = Get<uint32_t>(gen, kMapItems);
    const uint32_t n = Get<uint32_t>(gen, kMapWidth) * Get<uint32_t>(gen, kMapHeight) * Get<uint32_t>(gen, kMapLevels);
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t item = items + 0x30 * i;
        if (VecCount(item, 4) != 1) continue;
        const uint32_t o = Get<uint32_t>(VecBegin(item), 0);
        // Only an object with a trigger cell on the map (the key tents and quest artifacts the generator removes
        // have one): removeObject decrements its trigger cell's zone count where addObject counted only objects with
        // a trigger; for one without (the cell 8, 6 back) it reads off the array when the object is near the corner.
        const uint32_t type = Get<uint32_t>(Get<uint32_t>(o, 4), 0);
        if (!Get<uint8_t>(type, 0x29)) continue;
        const int32_t tx = Get<int32_t>(o, 8) - Get<int32_t>(type, 0x2c), ty = Get<int32_t>(o, 0xc) - Get<int32_t>(type, 0x30);
        if (tx < 0 || ty < 0 || tx >= Get<int32_t>(gen, kMapWidth) || ty >= Get<int32_t>(gen, kMapHeight)) continue;
        uint32_t oi = count;
        for (uint32_t k = 0; k < count && oi == count; ++k)
            if (Get<uint32_t>(VecBegin(objs), 4 * k) == o) oi = k;
        if (oi == count) continue;
        const uint32_t pi = oi == 0 ? 1 : 0, p = Get<uint32_t>(VecBegin(objs), 4 * pi);
        const uint32_t buf = uint32_t(uintptr_t(ZeroingNew(16)));
        if (!buf) return;
        const uint32_t list[3] = {p, o, p};
        std::memcpy(reinterpret_cast<void*>(uintptr_t(buf)), list, 12);
        SetVector(item, buf, buf + 12, buf + 16);  // the old buffer leaks (a test)
        ref::CallThis<void>(At(0x54bc50), gen, o);     // removeObject
        g_probe = RemoveProbe{true, i, oi, pi};
        g_probeSnap = ImageSnapshot(gen, int32_t(Stage::CreateRivers));
        // The cell keeps [P, P]: emptied (as removing O alone leaves it) before writeMap and the destructor.
        SetVector(item, buf, buf, buf + 16);
        return;
    }
}

void __cdecl ImageCheckpoint(int32_t stage, uint32_t eax) {
    if (!g_imageGen || !g_recording) return;
    if (stage >= kFirstLightStage) {
        Snapshot s;
        s.stage = stage;
        s.rng = ImageRandState();
        s.value = LightValue(stage, eax);
        const uint32_t gen = g_imageGen;
        s.scalars = "key " + std::to_string(Get<int32_t>(gen, 0xf5c)) + " seer " + std::to_string(Get<int32_t>(gen, 0xf58)) +
                    " low " + std::to_string(Get<uint8_t>(gen, 0x10b4)) + " objects " +
                    std::to_string(VecCount(gen + kObjects, 4)) + " id " + std::to_string(Get<int32_t>(gen, 0xf44));
        g_imageSnaps.push_back(std::move(s));
        return;
    }
    if (stage == 1 && g_preallocCells) ImagePreallocCells(g_imageGen);
    g_imageSnaps.push_back(ImageSnapshot(g_imageGen, stage));
    if (stage == int32_t(Stage::CreateRivers) && g_removeProbe) ImageRemoveProbe(g_imageGen);
}

#define STAGE_THUNK(n)                                                                                               \
    __declspec(naked) void StageThunk##n() {                                                                         \
        __asm pop eax __asm mov dword ptr g_stageReturn[4 * n], eax __asm call dword ptr g_stageTarget[4 * n]        \
        __asm push eax __asm push eax __asm push n __asm call ImageCheckpoint __asm add esp, 8 __asm pop eax         \
        __asm jmp dword ptr g_stageReturn[4 * n]                                                                     \
    }
__declspec(naked) void StageThunk1() {  // initializeZones: its ECX is the generator
    __asm {
        mov g_imageGen, ecx
        pop eax
        mov dword ptr g_stageReturn[4], eax
        call dword ptr g_stageTarget[4]
        push eax
        push eax
        push 1
        call ImageCheckpoint
        add esp, 8
        pop eax
        jmp dword ptr g_stageReturn[4]
    }
}
__declspec(naked) void StageThunk2() {  // buildZoneBoundaries reads a stack test zone it never initializes
    __asm {
        pop eax
        mov dword ptr g_stageReturn[8], eax
        push ecx
        call ZeroStack
        pop ecx
        call dword ptr g_stageTarget[8]
        push eax
        push eax
        push 2
        call ImageCheckpoint
        add esp, 8
        pop eax
        jmp dword ptr g_stageReturn[8]
    }
}
STAGE_THUNK(3)
STAGE_THUNK(4)
STAGE_THUNK(5)
STAGE_THUNK(6)
STAGE_THUNK(7)
STAGE_THUNK(8)
STAGE_THUNK(9)
STAGE_THUNK(10)
STAGE_THUNK(11)
STAGE_THUNK(12)
STAGE_THUNK(13)
STAGE_THUNK(14)
STAGE_THUNK(15)
STAGE_THUNK(16)
STAGE_THUNK(17)
STAGE_THUNK(18)
STAGE_THUNK(19)
STAGE_THUNK(20)
STAGE_THUNK(21)
STAGE_THUNK(22)
STAGE_THUNK(23)
STAGE_THUNK(24)
STAGE_THUNK(25)
STAGE_THUNK(26)

// generate 0x54c090 calls generateToFile after gzopen, whose frames leave residue where the generator then lives
// (m_nextKeyTentColor is never initialized): zero the stack first, the port's convention.
__declspec(naked) void ZeroThenGenerateToFile() {
    __asm {
        pop eax
        mov dword ptr g_stageReturn[4 * 27], eax
        push ecx
        call ZeroStack
        pop ecx
        call dword ptr g_stageTarget[4 * 27]
        jmp dword ptr g_stageReturn[4 * 27]
    }
}

// Call sites redirected through the thunks: calls of `target` inside [from, to).
struct StageCall {
    uint32_t target, from, to;
    void (*thunk)();
};
constexpr int kStageCallCount = 28;
const StageCall kStageCalls[kStageCallCount] = {
    {0, 0, 0, nullptr},
    {At(0x53bcb0), g::kGenerate, g::kGenerateEnd, StageThunk1},
    {At(0x53e050), g::kGenerate, g::kGenerateEnd, StageThunk2},
    {At(0x53e6a0), g::kGenerate, g::kGenerateEnd, StageThunk3},
    {At(0x544a50), g::kGenerate, g::kGenerateEnd, StageThunk4},
    {At(0x544ae0), g::kGenerate, g::kGenerateEnd, StageThunk5},
    {At(0x544920), g::kGenerate, g::kGenerateEnd, StageThunk6},
    {At(0x5446a0), g::kGenerate, g::kGenerateEnd, StageThunk7},
    {At(0x545f60), g::kGenerate, g::kGenerateEnd, StageThunk8},
    {At(0x5405d0), g::kGenerate, g::kGenerateEnd, StageThunk9},
    {At(0x547360), g::kGenerate, g::kGenerateEnd, StageThunk10},
    {At(0x5439e0), g::kGenerate, g::kGenerateEnd, StageThunk11},
    {At(0x531310), g::kGenerate, g::kGenerateEnd, StageThunk12},
    {At(0x537970), g::kGenerate, g::kGenerateEnd, StageThunk13},
    {At(0x548290), g::kGenerate, g::kGenerateEnd, StageThunk14},
    {At(0x549870), g::kGenerate, g::kGenerateEnd, StageThunk15},
    {At(0x5466e0), At(0x547360), At(0x5477c0), StageThunk16},  // assembleTreasureGroup in placeZoneTreasures
    {At(0x5470d0), At(0x547360), At(0x5477c0), StageThunk17},  // placeTreasureGroup in placeZoneTreasures
    {At(0x546190), At(0x546520), At(0x5466d6), StageThunk18},  // createTreasureObject in fillTreasureGroup
    {At(0x535970), At(0x546520), At(0x5466d6), StageThunk19},  // tryAddObject in fillTreasureGroup
    {At(0x535110), At(0x5466e0), At(0x546933), StageThunk20},  // addGuard in assembleTreasureGroup
    {At(0x54b8c0), At(0x5338e0), At(0x5339b4), StageThunk21},  // placeKeyTentGuard in type_key_tent::completePlacement
    {At(0x54b490), At(0x533a50), At(0x533a83), StageThunk22},  // placeSeerHutForArtifact in t_quest_artifact::completePlacement
    {At(0x54b300), At(0x54b490), At(0x54b8be), StageThunk23},  // placeQuestGroup in placeSeerHutForArtifact
    {At(0x540b20), At(0x5466e0), At(0x546933), StageThunk24},  // createGuard in assembleTreasureGroup
    {At(0x535110), At(0x54b8c0), At(0x54bc45), StageThunk25},  // addGuard in placeKeyTentGuard
    {At(0x54b300), At(0x54b8c0), At(0x54bc45), StageThunk26},  // placeQuestGroup in placeKeyTentGuard
    {g::kGenerateToFile, g::kGenerateRequest, g::kGenerateRequest + 0x8c, ZeroThenGenerateToFile},
};

// --- The image's globals and data -----------------------------------------------------------------------------------

void InitImageGlobals() {
    static bool done = false;
    if (done) return;
    done = true;
    uint32_t rules[10];
    std::memcpy(rules, reinterpret_cast<const void*>(uintptr_t(g::kRules)), sizeof rules);
    const struct {
        int blends, separated, chance, count;
        uint32_t entries;
    } kArgs[9] = {{1, 1, 50, 46, g::kDirt},  {0, 1, 70, 24, g::kSand}, {1, 1, 50, 79, g::kLand},
                  {1, 1, 80, 79, g::kLand},  {1, 1, 80, 79, g::kLand}, {1, 1, 80, 79, g::kLand},
                  {1, 1, 60, 79, g::kLand},  {1, 1, 80, 79, g::kLand}, {0, 0, 0, 33, g::kWater}};
    for (int i = 0; i < 9; ++i)
        ref::CallThis<void>(g::kPatternRuleCtor, rules[i], kArgs[i].blends, kArgs[i].separated, kArgs[i].chance,
                            kArgs[i].count, kArgs[i].entries);
    ref::CallThis<void>(g::kTableRuleCtor, rules[9]);
    ref::CallThis<void>(g::kPatternTableCtor, g::kPatternTable);
    ref::CallThis<void>(g::kLineTableCtor, g::kRoadTable, 17, g::kRoadPatterns);
    ref::CallThis<void>(g::kLineTableCtor, g::kRiverTable, 13, g::kRiverPatterns);
    std::memcpy(reinterpret_cast<void*>(uintptr_t(g::kTileDirections)), h3::rmg::kTileDirections,
                sizeof h3::rmg::kTileDirections);
    std::memcpy(reinterpret_cast<void*>(uintptr_t(g::kRmgDirections)), h3::rmg::kRmgDirections,
                sizeof h3::rmg::kRmgDirections);
    const int32_t shipyard[4][2] = {{-3, 0}, {1, 0}, {-3, 1}, {1, 1}};
    std::memcpy(reinterpret_cast<void*>(uintptr_t(g::kShipyardOffsets)), shipyard, sizeof shipyard);
}

struct Stand {
    LodSet set;
    ResourceCache cache;
    ResourceContext ctx;
    ExeImage exe;
    h3::game::GameDatabase db;
    TextTableResource* rmg = nullptr;
    TextTableResource* randTrn = nullptr;
    std::vector<h3::map::ObjectTypeRecord> objects;
    h3::map::ObjectImageRegistry images;
    h3::rmg::GeneratorData data;
    std::string error;
    bool ready = false;

    bool Init() {
        const std::string dataDir = test::OriginalDir() + "/Data";
        set.Open(dataDir);
        if (!set.Lod(0).IsOpen()) return error = "no game data", false;
        ref::InitRefLods(dataDir);
        ref::InitRefResourceManager();
        ref::SetRefMode(3);
        ctx.cache = &cache;
        ctx.lods = &set;
        ctx.mode = 3;
        if (!exe.Open(ref::ExePath())) return error = "no exe", false;
        if (!h3::game::LoadEarlySetupData(ctx, exe, ref::ExeFor<h3::game::ExeLayout>(), db, false))
            return error = "early setup", false;
        rmg = LoadTextTable(ctx, "rmg.txt");
        randTrn = LoadTextTable(ctx, "rand_trn.txt");
        TextFileResource* text = LoadTextFileCached(ctx, "objects.txt");
        if (!rmg || !randTrn || !text) return error = "no rmg.txt/rand_trn.txt/objects.txt", false;
        if (h3::map::ParseObjectTypeTable(text->text, objects, images, set, 3) != 0) return error = "objects.txt", false;
        data.rmgTxt = &rmg->table;
        data.randTrnTxt = &randTrn->table;
        data.objectsTxt = &objects;
        data.images = &images;
        data.objectTypes = &db.objectTypes;
        data.creatures = &db.creatures;
        data.spells = &db.spells;
        data.heroes = &db.heroes;
        data.artifacts = &db.artifacts;
        ref::CallCdecl<void>(init::kArtMasksCtor);
        ref::CallCdecl<void>(init::kArtCombosCtor);
        for (ref::Addr a : {init::kInitCreatures, init::kInitArtifacts, init::kInitSpells, init::kInitHeroes})
            if (ref::CallFast<uint8_t>(a) != 1) return error = "image trait tables", false;
        ref::CallFast<void>(init::kInitObjTypes);
        InitImageGlobals();
        return true;
    }
};

struct Recorder {
    std::vector<uint8_t> data;
};
struct FakeFile {
    const void* const* vptr;
    Recorder* rec;
};
int __fastcall FakeWrite(FakeFile* self, int, const void* p, int32_t len) {
    if (p && len > 0) self->rec->data.insert(self->rec->data.end(), static_cast<const uint8_t*>(p),
                                             static_cast<const uint8_t*>(p) + len);
    return len;
}
const void* const g_fakeVtable[3] = {nullptr, nullptr, reinterpret_cast<const void*>(&FakeWrite)};

// A type_progress_bar for the image (+4 steps, +8 done; vtable slot 1 setTotal, slot 2 advance) and ours, each
// recording what the generator reports: 't' with the new total, 'a' with the steps advanced.
using ProgressEvents = std::vector<std::pair<char, int32_t>>;
struct FakeProgress {
    const void* const* vptr;
    int32_t steps, done;
    ProgressEvents* events;
};
void __fastcall FakeSetTotal(FakeProgress* self, int, int32_t total) {
    self->steps = total;
    self->events->push_back({'t', total});
}
void __fastcall FakeAdvance(FakeProgress* self, int, int32_t steps) { self->events->push_back({'a', steps}); }
const void* const g_fakeProgressVtable[3] = {nullptr, reinterpret_cast<const void*>(&FakeSetTotal),
                                             reinterpret_cast<const void*>(&FakeAdvance)};
struct RecordingBar : h3::rmg::ProgressBar {
    ProgressEvents events;
    explicit RecordingBar(int32_t total) : ProgressBar(total) {}
    void SetTotal(int32_t total) override {
        ProgressBar::SetTotal(total);
        events.push_back({'t', total});
    }
    void Advance(int32_t n) override { events.push_back({'a', n}); }
};

// TRandomMapRequest (0x50 bytes).
std::vector<uint8_t> ImageRequest(const h3::rmg::GeneratorRequest& r) {
    std::vector<uint8_t> b(0x50, 0);
    for (int i = 0; i < 8; ++i) b[size_t(i)] = r.humanSeats[i];
    std::memcpy(&b[8], r.townChoices, 32);
    const int32_t v[10] = {r.width,          r.height,        r.levels,       r.humanPlayers,    r.humanTeams,
                           r.computerPlayers, r.computerTeams, r.waterContent, r.monsterStrength, r.mapVersion};
    std::memcpy(&b[0x28], v, 40);
    return b;
}

struct AbortCompare {};

// The image's patches for one test: time() returns g_seed, operator new zeroes, generate's calls (and those inside
// the treasure passes) go through the stage thunks.
struct ImagePatches {
    std::vector<Patch> patches;
    uint32_t timeVa = 0;
    int stageSites = 0;
    ImagePatches() {
        // time() of the generator's base constructor: the call right before srand.
        for (uint32_t at = g::kBaseCtor; at < g::kBaseCtorEnd; ++at)
            if (cov::Byte(at) == 0xE8 && CallTarget(at) == g::kSrand) break;
            else if (cov::Byte(at) == 0xE8) timeVa = CallTarget(at);
        if (!timeVa) return;
        patches.emplace_back().Jump(timeVa, reinterpret_cast<const void*>(&FakeTime));
        if (!NoZero()) {
            patches.emplace_back().Jump(g::kOperatorNew, reinterpret_cast<const void*>(&ZeroingNew));
            if (cov::Byte(g::kCellsNewCall) == 0xE8 && CallTarget(g::kCellsNewCall) == g::kOperatorNew) {
                patches.emplace_back().Call(g::kCellsNewCall, reinterpret_cast<const void*>(&GuardedCellsNew));
                for (uint32_t at = At(0x530000); at + 5 <= At(0x54c100); ++at) {
                    if (cov::Byte(at) != 0x68 || Get<uint32_t>(at, 1) != g::kCellDtor) continue;
                    uint32_t k = at + 5;
                    while (k < at + 32 && !(cov::Byte(k) == 0xE8 && CallTarget(k) == g::kVectorDtorIterator)) ++k;
                    if (k == at + 32) continue;  // the constructor's push (the vector constructor iterator)
                    for (uint32_t del = k + 5; del < k + 24; ++del)
                        if (cov::Byte(del) == 0xE8 && CallTarget(del) == g::kOperatorDelete) {
                            patches.emplace_back().Call(del, reinterpret_cast<const void*>(&GuardedCellsDelete));
                            break;
                        }
                }
            }
            for (uint32_t at = At(0x53e050); at + 5 <= At(0x53e69d); ++at)
                if (cov::Byte(at) == 0xE8 && CallTarget(at) == kZoneCtor) {
                    patches.emplace_back().Call(at, reinterpret_cast<const void*>(&ResidueZoneCtorStack));
                    break;  // the first is the stack slot's (0x53e149); the water slots' stays (fresh zero memory)
                }
        } else {
            int sites = 0;
            for (uint32_t at = At(0x53e050); at + 5 <= At(0x53e69d); ++at)
                if (cov::Byte(at) == 0xE8 && CallTarget(at) == kZoneCtor)
                    patches.emplace_back().Call(at, reinterpret_cast<const void*>(
                                                        sites++ ? &LogZoneCtorWater : &LogZoneCtorStack));
            std::printf("  H3_RMG_NOZERO: no zeroing; %d TRmgZone constructor sites in buildZoneBoundaries logged\n",
                        sites);
        }
        for (uint32_t at = At(0x530000); at + 5 <= At(0x54c100); ++at) {
            if (cov::Byte(at) != 0xE8) continue;
            const uint32_t target = CallTarget(at);
            for (int k = 1; k < kStageCallCount; ++k)
                if (kStageCalls[k].target == target && at >= kStageCalls[k].from && at < kStageCalls[k].to) {
                    g_stageTarget[k] = target;
                    patches.emplace_back().Call(at, reinterpret_cast<const void*>(kStageCalls[k].thunk));
                    ++stageSites;
                }
        }
    }
    ~ImagePatches() {
        for (auto it = patches.rbegin(); it != patches.rend(); ++it) it->Restore();
        FreeGuardedCells();
    }
};

Stand& TheStand() {
    static Stand st;
    static bool once = (st.ready = st.Init(), true);
    (void)once;
    return st;
}

// A random lobby request (sizes, levels, water, versions, players, teams, strength, fixed human seats, towns).
h3::rmg::GeneratorRequest RandomRequest(std::mt19937& rng) {
    h3::rmg::GeneratorRequest r;
    const int sizes[] = {36, 72, 108, 144};
    r.width = r.height = sizes[rng() % 4];
    r.levels = 1 + int(rng() % 2);
    r.waterContent = int(rng() % 4);
    r.mapVersion = int(rng() % 3);
    r.humanPlayers = int(rng() % 9);
    r.computerPlayers = int(rng() % (9 - r.humanPlayers));
    r.humanTeams = int(rng() % 9);
    r.computerTeams = int(rng() % 9);
    r.monsterStrength = int(rng() % 5) - 2;
    for (int s = 0, fixed = 0; s < 8; ++s)
        if (fixed < r.humanPlayers && rng() % 4 == 0) r.humanSeats[s] = true, ++fixed;
    for (int s = 0; s < 8; ++s) r.townChoices[s] = rng() % 3 ? -1 : int(rng() % (r.mapVersion >= 1 ? 9 : 8));
    return r;
}

// The watch list of a situation search (H3_RMG_WATCH: a file of block addresses, under H3_COVERAGE): a block start
// still armed reads 0xCC in the image; after each request the ones that no longer do were reached by that request.
std::vector<uint32_t>& WatchList() {
    static std::vector<uint32_t> list;
    static bool once = false;
    if (!once) {
        once = true;
        if (const char* path = std::getenv("H3_RMG_WATCH"))
            if (FILE* f = std::fopen(path, "r")) {
                unsigned a;
                while (std::fscanf(f, "%x", &a) == 1)
                    if (*reinterpret_cast<const uint8_t*>(uintptr_t(a)) == 0xCC) list.push_back(a);
                std::fclose(f);
            }
    }
    return list;
}
std::string RequestText(const h3::rmg::GeneratorRequest& r, int32_t seed) {
    int seats = 0;
    for (int i = 0; i < 8; ++i) seats |= (r.humanSeats[i] ? 1 : 0) << i;
    std::string s = "{" + std::to_string(r.width) + ", " + std::to_string(r.levels) + ", " + std::to_string(r.waterContent) +
                    ", " + std::to_string(r.mapVersion) + ", " + std::to_string(r.humanPlayers) + ", " +
                    std::to_string(r.computerPlayers) + ", " + std::to_string(r.humanTeams) + ", " +
                    std::to_string(r.computerTeams) + ", " + std::to_string(r.monsterStrength) + ", " +
                    std::to_string(seats) + ", {";
    for (int i = 0; i < 8; ++i) s += std::to_string(int(r.townChoices[i])) + (i < 7 ? ", " : "}, ");
    return s + std::to_string(seed) + "},";
}
void WatchReport(const h3::rmg::GeneratorRequest& r, int32_t seed) {
    std::vector<uint32_t>& list = WatchList();
    std::string hit;
    size_t kept = 0;
    for (uint32_t a : list)
        if (*reinterpret_cast<const uint8_t*>(uintptr_t(a)) == 0xCC) list[kept++] = a;
        else {
            char text[16];
            std::snprintf(text, sizeof text, " %x", a);
            hit += text;
        }
    list.resize(kept);
    if (!hit.empty()) {
        std::printf("  WATCH %s //%s\n", RequestText(r, seed).c_str(), hit.c_str());
        std::fflush(stdout);
    }
}

// A request written out (RequestText's form): the plain requests a situation search found.
struct ChosenRequest {
    int32_t size, levels, water, version, humans, computers, humanTeams, computerTeams, strength, seats;
    int8_t towns[8];
    int32_t seed;
};
h3::rmg::GeneratorRequest RequestOf(const ChosenRequest& c) {
    h3::rmg::GeneratorRequest r;
    r.width = r.height = c.size;
    r.levels = c.levels;
    r.waterContent = c.water;
    r.mapVersion = c.version;
    r.humanPlayers = c.humans;
    r.computerPlayers = c.computers;
    r.humanTeams = c.humanTeams;
    r.computerTeams = c.computerTeams;
    r.monsterStrength = c.strength;
    for (int i = 0; i < 8; ++i) r.humanSeats[i] = (c.seats >> i) & 1, r.townChoices[i] = c.towns[i];
    return r;
}
// Each reaches blocks of the generator none of the sample's requests does (the blocks in the comments).
const ChosenRequest kChosenRequests[] = {
    {72, 2, 2, 2, 3, 4, 0, 6, 1, 7, {-1, -1, -1, -1, 3, -1, -1, -1}, 961365597},     // 5430a3
    {144, 1, 1, 1, 1, 0, 0, 3, 0, 4, {-1, -1, -1, 0, -1, -1, 4, -1}, 871538727},     // 53de52 53df0f
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}, 0},  // (the list's end)
};

// OORR-Q7-18: a fault on both sides must leave the same RNG state too (one rand() taken before positionZone's % 0).
bool g_rngAtFault = false;

struct Tally {
    int bad = 0, maps = 0, failedAlike = 0, faultsAlike = 0, notReproduced = 0, stray = 0, progressReports = 0;
    int removeProbes = 0, preallocated = 0;
    size_t bytes = 0;
};

// One request through the image's generateToFile and ours: the stage checkpoints, the result, the stream, the RNG and
// the progress reports.
void RunRequest(Stand& st, const h3::rmg::GeneratorRequest& r, int32_t seed, bool withBar, const std::string& tag,
                Tally& t, bool imageOnly = false) {
    g_seed = seed;

    // The image.
    std::vector<uint8_t> request = ImageRequest(r);
    Recorder theirs;
    FakeFile file{g_fakeVtable, &theirs};
    g_imageSnaps.clear();
    g_imageGen = 0;
    g_probe = RemoveProbe{};
    int32_t theirResult = -1;
    const int32_t barSteps = int32_t(uint32_t(seed) % 5000);  // not from rng: the requests stay as they were
    ProgressEvents theirEvents;
    FakeProgress theirBar{g_fakeProgressVtable, barSteps, 0, &theirEvents};
    ZeroStack();
    const uint32_t theirFault = throwcatch::CallGuarded([&] {
        theirResult = ref::CallThis<int32_t>(g::kGenerateToFile, request.data(), &file, withBar ? &theirBar : nullptr);
    });

    if (imageOnly) return;

    // Ours.
    h3::rmg::GeneratorRequest ours = r;
    std::vector<uint8_t> mine;
    h3::Random random;
    size_t snap = 0;
    std::string diff;
    int32_t ourResult = -1;
    bool notRepro = false;
    const char* notReproWhat = "";
    int32_t strays = 0;
    std::string strayWhere;
    RecordingBar ourBar(barSteps);
    const h3::rmg::Checkpoint checkpoint = [&](const h3::rmg::Generator& gen, Stage stage, int32_t value) {
        strays = gen.strayWrites;
        if (strays && strayWhere.empty())
            strayWhere = "stage " + std::to_string(int(stage)) + " at " + std::to_string(gen.firstStray.x) + "," +
                         std::to_string(gen.firstStray.y) + "," + std::to_string(gen.firstStray.z);
        if (!diff.empty()) return;
        if (snap >= g_imageSnaps.size()) {
            diff = "the port has more stages (stage " + std::to_string(int(stage)) + ")";
        } else {
            Snapshot o;
            if (int32_t(stage) >= kFirstLightStage) {
                o.stage = int32_t(stage);
                o.rng = random.State();
                o.value = value;
                o.scalars = "key " + std::to_string(gen.nextKeyTentColor) + " seer " +
                            std::to_string(gen.nextSeerHutPrototypeIndex) + " low " +
                            std::to_string(int(gen.questArtifactPoolLow)) + " objects " +
                            std::to_string(gen.objects.size()) + " id " + std::to_string(gen.nextObjectId);
            } else {
                o = OurSnapshot(gen, int32_t(stage), random.State());
            }
            diff = CompareSnapshots(g_imageSnaps[snap], o, gen.width, gen.height);
            if (!diff.empty())
                diff = "checkpoint " + std::to_string(snap) + " (stage " + std::to_string(int(stage)) + "): " + diff;
            ++snap;
            if (diff.empty() && stage == Stage::CreateRivers && g_probe.done) {
                // The image's removeObject probe repeated on ours (see g_removeProbe).
                auto& g = const_cast<h3::rmg::Generator&>(gen);
                h3::rmg::Object* removed = g.objects.at(g_probe.removed);
                h3::rmg::Object* other = g.objects.at(g_probe.other);
                auto& list = g.cells.at(g_probe.cell).objects;
                if (list.size() != 1 || list[0] != removed) {
                    diff = "remove probe: the cell's objects differ";
                } else {
                    list = {other, removed, other};
                    g.ProbeRemoveObject(removed);
                    diff = CompareSnapshots(g_probeSnap, OurSnapshot(gen, int32_t(stage), random.State()), gen.width,
                                            gen.height);
                    if (!diff.empty()) diff = "after the remove probe: " + diff;
                    list.clear();  // as the image's (see ImageRemoveProbe)
                    ++t.removeProbes;
                }
            }
        }
        if (!diff.empty()) throw AbortCompare{};
    };
    const uint32_t ourFault = throwcatch::CallGuarded([&] {
        try {
            ourResult = int32_t(h3::rmg::GenerateToFile(ours, st.data, seed, random, mine, &checkpoint,
                                                        withBar ? &ourBar : nullptr));
        } catch (const h3::rmg::NotReproduced& e) {
            notRepro = true;
            notReproWhat = e.what;
        } catch (const AbortCompare&) {
        } catch (const std::exception& e) {
            diff = std::string("the port threw ") + e.what();
        }
    });
    const std::string what = tag + " " + std::to_string(r.width) + "x" + std::to_string(r.levels) + " water " +
                             std::to_string(r.waterContent) + " v" + std::to_string(r.mapVersion) + " humans " +
                             std::to_string(r.humanPlayers) + " computers " + std::to_string(r.computerPlayers) +
                             " seed " + std::to_string(seed);
    ++t.maps;
    if (notRepro && theirFault && snap == g_imageSnaps.size()) {
        // Ours refused where the image faulted after the same checkpoints (an off-map predecessor read before the
        // cell array, ...): a crash alike.
        ++t.faultsAlike;
        return;
    }
    if (notRepro) {
        if (++t.notReproduced <= 5)
            std::printf("  not reproduced: %s (%s); the image: result %d, fault %08x, checkpoint %d of %d\n",
                        what.c_str(), notReproWhat, theirResult, theirFault, int(snap), int(g_imageSnaps.size()));
        return;
    }
    if (strays) {
        if (++t.stray <= 3) std::printf("  off the map: %s (%s)\n", what.c_str(), strayWhere.c_str());
        return;
    }
    if (diff.empty() && (theirFault || ourFault)) {
        if (theirFault && ourFault && snap == g_imageSnaps.size() &&
            (!g_rngAtFault || rngtrace::SameRng(g::kRand, random))) {
            ++t.faultsAlike;
            return;
        }
        diff = "fault " + std::to_string(theirFault) + " vs " + std::to_string(ourFault) + " after checkpoint " +
               std::to_string(snap) + " of " + std::to_string(g_imageSnaps.size());
    }
    if (diff.empty() && snap != g_imageSnaps.size())
        diff = "checkpoints " + std::to_string(g_imageSnaps.size()) + " vs " + std::to_string(snap);
    if (diff.empty() && theirResult != ourResult)
        diff = "result " + std::to_string(theirResult) + " vs " + std::to_string(ourResult);
    if (diff.empty() && theirResult == 3) {
        ++t.failedAlike;
        return;
    }
    if (diff.empty() && theirs.data != mine) {
        size_t i = 0;
        while (i < theirs.data.size() && i < mine.size() && theirs.data[i] == mine[i]) ++i;
        diff = "stream differs at byte " + std::to_string(i) + " of " + std::to_string(theirs.data.size()) + "/" +
               std::to_string(mine.size());
    }
    if (diff.empty() && !rngtrace::SameRng(g::kRand, random)) diff = "RNG state at the end";
    if (diff.empty() && withBar && theirEvents != ourBar.events) {
        size_t i = 0;
        while (i < theirEvents.size() && i < ourBar.events.size() && theirEvents[i] == ourBar.events[i]) ++i;
        diff = "progress report " + std::to_string(i) + " of " + std::to_string(theirEvents.size()) + "/" +
               std::to_string(ourBar.events.size()) + " differs:";
        for (size_t k = i >= 3 ? i - 3 : 0; k < i + 3; ++k) {
            diff += " [" + std::to_string(k) + "] ";
            if (k < theirEvents.size()) diff += theirEvents[k].first + std::to_string(theirEvents[k].second);
            diff += "/";
            if (k < ourBar.events.size()) diff += ourBar.events[k].first + std::to_string(ourBar.events[k].second);
        }
    }
    t.progressReports += withBar ? int(theirEvents.size()) : 0;
    t.bytes += mine.size();
    if (!diff.empty() && t.bad++ < 3) test::Fail(__FILE__, __LINE__, what + ": " + diff);
}

}  // namespace

TEST(Diff_RmgGenerate) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    Stand& st = TheStand();
    if (!st.ready) SKIP(st.error.c_str());
    ImagePatches patches;
    CHECK(patches.timeVa != 0);
    const int stageSites = patches.stageSites;
    throwcatch::ThrowCatcher catcher;
    g_recording = true;

    // H3_RMG_SEED / H3_RMG_COUNT / H3_RMG_IMAGE_ONLY: a situation search (another stream of requests, the image
    // alone, with H3_RMG_WATCH naming the blocks to look for).
    const char* seedEnv = std::getenv("H3_RMG_SEED");
    const char* countEnv = std::getenv("H3_RMG_COUNT");
    const bool imageOnly = std::getenv("H3_RMG_IMAGE_ONLY") != nullptr;
    std::mt19937 rng(seedEnv ? unsigned(std::atoi(seedEnv)) : 20261024u);
    Tally t;
    // RMG-20: 100 random requests sampled, 2000 under H3_FULL (sizes, levels, water, versions, players, teams, monster
    // strength, seats and town choices drawn by RandomRequest; every template is Diff_RngRmgTemplates').
    const int requests = countEnv ? std::atoi(countEnv) : test::Full() ? 2000 : test::Cases(400);
    const char* fromEnv = std::getenv("H3_RMG_FROM");
    const int from = fromEnv ? std::atoi(fromEnv) : 0;
    WatchList();
    for (int n = 0; n < requests && t.bad < 3; ++n) {
        h3::rmg::GeneratorRequest r = RandomRequest(rng);
        const int32_t seed = int32_t(rng() & 0x7fffffff);
        if (n < from) continue;  // H3_RMG_FROM: start at a given request (debugging)
        if (!test::InPart(size_t(n))) continue;  // the suite runner's split (the stream is drawn in full above)
        // Every other request reports its progress (the lobby's TRandomMapProgress), on both sides. Every third has
        // the image's cells preallocated, the one after it the remove probe (round 26, see g_preallocCells).
        g_preallocCells = n % 3 == 0;
        g_removeProbe = n % 3 == 1;
        t.preallocated += g_preallocCells;
        RunRequest(st, r, seed, n % 2 == 1, "#" + std::to_string(n), t, imageOnly);
        g_preallocCells = g_removeProbe = false;
        if (!WatchList().empty()) WatchReport(r, seed);
    }
    if (!seedEnv && !countEnv && !fromEnv) {
        size_t k = size_t(requests);
        for (const ChosenRequest& c : kChosenRequests)
            if (test::InPart(k++) && c.size != 0 && t.bad < 3) RunRequest(st, RequestOf(c), c.seed, c.seed % 2 == 1, "chosen", t);
    }
    g_recording = false;
    if (NoZero())
        std::printf("  H3_RMG_NOZERO: the stack test slot read %d times (%d with allowed towns set: a rand() taken), "
                    "the water slots %d times (%d with allowed towns set)\n",
                    g_allowedLog.calls[0], g_allowedLog.nonzero[0], g_allowedLog.calls[1], g_allowedLog.nonzero[1]);
    std::printf("  %d requests (%d stage sites): %d failed alike, %d faulted alike, %d not reproduced, %d off the map; %zu bytes; "
                "%d progress reports; %d preallocated, %d remove probes\n",
                t.maps, stageSites, t.failedAlike, t.faultsAlike, t.notReproduced, t.stray, t.bytes, t.progressReports,
                t.preallocated, t.removeProbes);
    CHECK_EQ(t.bad, 0);
}

// The generator over modified templates (rmg.txt is a text the game reads from its data directory before the LODs, and
// template mods replace it): one template of the shipped file at a time, made to fit every map size (so a template for
// small maps runs on a large one and the other way), its zone and connection cells redrawn - zone kinds, sizes, town
// counts and kinds, mines, terrains, monster strength and kinds, treasure bands with their boundaries, connection
// values, wide and border-guard flags, extra connections between the template's zones. The image reads the file from
// g_resourcePath (ResourceManager::SetPath), ours parses the same bytes. Every case is self-contained (its own
// stream from its number), so the cases a situation search found (kCustomCases) run in every sample.
namespace {
constexpr ref::Addr kSetPath = {0x55a800, 0x55ad60}, kResourcePath = {0x69e528, 0x69d558};

void PurgeImageResource(const char* key) {
    for (int guard = 0; guard < 100; ++guard) {
        void* item = nullptr;
        for (const ref::RefCacheEntry& e : ref::RefCacheItems())
            if (_stricmp(e.key.c_str(), key) == 0) item = e.item;
        if (!item) return;
        ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(item))[1], item);
    }
}

// g_resourcePath set to a directory of ours while the object lives (put back as Diff_Texts_Damaged does: an empty
// path gets its bytes back, a set one goes back through SetPath).
struct ResourceDir {
    std::string dir, oldPath;
    uint8_t saved[16];
    bool hadPath = false;
    ResourceDir() {
        const uint8_t* path = reinterpret_cast<const uint8_t*>(uintptr_t(uint32_t(kResourcePath)));
        std::memcpy(saved, path, 16);
        uint32_t ptr, len;
        std::memcpy(&ptr, path + 4, 4);
        std::memcpy(&len, path + 8, 4);
        hadPath = ptr != 0;
        if (hadPath) oldPath.assign(reinterpret_cast<const char*>(uintptr_t(ptr)), len);
        char tmp[MAX_PATH];
        GetTempPathA(MAX_PATH, tmp);
        dir = std::string(tmp) + "h3_rmg_custom_" + std::to_string(GetCurrentProcessId()) + "\\";
        CreateDirectoryA(dir.c_str(), nullptr);
        ref::CallFast<void>(kSetPath, dir.c_str());
    }
    ~ResourceDir() {
        if (hadPath) ref::CallFast<void>(kSetPath, oldPath.c_str());
        else std::memcpy(reinterpret_cast<void*>(uintptr_t(uint32_t(kResourcePath))), saved, 16);
        RemoveDirectoryA(dir.c_str());
    }
};

using Rows = std::vector<std::vector<std::string>>;
Rows SplitTable(const std::vector<uint8_t>& bytes) {
    Rows rows;
    std::vector<std::string> row(1);
    for (size_t i = 0; i < bytes.size(); ++i) {
        const char ch = char(bytes[i]);
        if (ch == '\r' && i + 1 < bytes.size() && bytes[i + 1] == '\n') {
            rows.push_back(row);
            row.assign(1, "");
            ++i;
        } else if (ch == '\t') {
            row.emplace_back();
        } else {
            row.back() += ch;
        }
    }
    if (row.size() > 1 || !row[0].empty()) rows.push_back(row);
    return rows;
}
std::string JoinTable(const Rows& rows) {
    std::string text;
    for (const auto& row : rows) {
        for (size_t i = 0; i < row.size(); ++i) text += (i ? "\t" : "") + row[i];
        text += "\r\n";
    }
    return text;
}

// rmg.txt's columns.
enum : size_t {
    kColName = 0, kColMin = 1, kColMax = 2, kColId = 3, kColHuman = 4, kColComputer = 5, kColTreasure = 6,
    kColJunction = 7, kColSize = 8, kColTowns = 14, kColSameTowns = 22, kColTownKinds = 23, kColMines = 32,
    kColMineDensity = 39, kColNative = 46, kColTerrain = 47, kColStrength = 55, kColMatch = 56, kColMonsters = 57,
    kColTreasureBands = 67, kColZone1 = 76, kColZone2 = 77, kColValue = 78, kColWide = 79, kColBorder = 80,
    kColConnLimits = 81, kColCount = 85
};

// One template of the file (the rows from its name row to the next name row), fitted to every size and redrawn.
// `level`: 0 the template as shipped, 1 its cells redrawn within the shipped ranges, 2 with boundary values too.
std::string CustomTemplates(const Rows& all, std::mt19937& rng, int level, std::string* name, bool wide,
                            bool targeted = false, int forcedKind = -1) {
    std::vector<size_t> starts;
    for (size_t i = 3; i < all.size(); ++i)
        if (!all[i][0].empty() && all[i][0][0] != ' ') starts.push_back(i);
    const size_t pick = rng() % starts.size();
    const size_t first = starts[pick], end = pick + 1 < starts.size() ? starts[pick + 1] : all.size();
    Rows rows(all.begin(), all.begin() + 3);
    rows.insert(rows.end(), all.begin() + ptrdiff_t(first), all.begin() + ptrdiff_t(end));
    *name = rows[3][0];
    for (char& ch : *name)
        if (ch == '\n' || ch == '"') ch = ' ';
    rows[3][kColMin] = "1";
    rows[3][kColMax] = "32";
    std::vector<std::string> ids;
    for (size_t i = 3; i < rows.size(); ++i)
        if (rows[i].size() >= kColCount && !rows[i][kColId].empty()) ids.push_back(rows[i][kColId]);
    auto flag = [&](std::string& cell) { cell = rng() % 2 ? "x" : ""; };
    auto oneOf = [&](std::initializer_list<int> values) {
        return std::to_string(*(values.begin() + ptrdiff_t(rng() % values.size())));
    };
    for (size_t i = 3; level > 0 && i < rows.size(); ++i) {
        std::vector<std::string>& r = rows[i];
        if (r.size() < kColCount) continue;
        if (!r[kColId].empty()) {
            const bool start = !r[kColHuman].empty() || !r[kColComputer].empty();
            if (!start && rng() % 6 == 0) {
                const bool junction = rng() % 2 != 0;
                r[kColTreasure] = junction ? "" : "x";
                r[kColJunction] = junction ? "x" : "";
            }
            if (rng() % 4 == 0) r[kColSize] = level > 1 ? oneOf({1, 2, 3, 5, 8, 11, 20, 40, 100}) : oneOf({5, 8, 11, 20, 30});
            if (rng() % 3 == 0) r[kColTowns + rng() % 8] = level > 1 ? oneOf({0, 1, 2, 3, 5, 9}) : oneOf({0, 1, 2});
            if (rng() % 6 == 0) flag(r[kColSameTowns]);
            if (rng() % 5 == 0)
                for (size_t k = 0; k < 9; ++k)
                    if (rng() % 3 == 0) flag(r[kColTownKinds + k]);
            if (level > 1 && rng() % 20 == 0)
                for (size_t k = 0; k < 9; ++k) r[kColTownKinds + k].clear();
            if (rng() % 3 == 0) r[kColMines + rng() % 7] = level > 1 ? oneOf({0, 1, 2, 4, 8}) : oneOf({0, 1, 2});
            if (rng() % 3 == 0) r[kColMineDensity + rng() % 7] = level > 1 ? oneOf({0, 1, 3, 6, 12}) : oneOf({0, 1, 2});
            if (rng() % 6 == 0) flag(r[kColNative]);
            if (rng() % 5 == 0)
                for (size_t k = 0; k < 8; ++k)
                    if (rng() % 3 == 0) flag(r[kColTerrain + k]);
            if (rng() % 5 == 0) {
                const char* const strengths[6] = {"none", "weak", "avg", "strong", "", "x"};
                r[kColStrength] = strengths[rng() % 6];
            }
            if (rng() % 6 == 0) flag(r[kColMatch]);
            if (rng() % 5 == 0)
                for (size_t k = 0; k < 10; ++k)
                    if (rng() % 3 == 0) flag(r[kColMonsters + k]);
            if (level > 1 && rng() % 20 == 0)
                for (size_t k = 0; k < 10; ++k) r[kColMonsters + k].clear();
            for (size_t band = 0; band < 3; ++band) {
                if (rng() % 4) continue;
                std::string& low = r[kColTreasureBands + 3 * band];
                std::string& high = r[kColTreasureBands + 3 * band + 1];
                if (level > 1) {
                    low = oneOf({0, 1, 100, 500, 1999, 2000, 3000, 6000, 10000, 20000, 30000, 100000});
                    high = oneOf({0, 1, 100, 500, 1999, 2000, 3000, 6000, 10000, 20000, 30000, 100000});
                    r[kColTreasureBands + 3 * band + 2] = oneOf({0, 1, 3, 6, 9, 12, 30});
                } else {
                    low = oneOf({100, 500, 1000, 3000, 6000, 10000, 15000, 20000});
                    high = std::to_string(std::atoi(low.c_str()) + std::atoi(oneOf({0, 500, 2000, 5000, 10000}).c_str()));
                    r[kColTreasureBands + 3 * band + 2] = oneOf({1, 3, 6, 9});
                }
            }
        }
        if (!r[kColZone1].empty()) {
            if (rng() % 3 == 0)
                r[kColValue] = level > 1 ? oneOf({0, 1, 499, 500, 1500, 3000, 4500, 6000, 12000, 30000, 100000})
                                         : oneOf({0, 1500, 3000, 4500, 6000, 9000, 12000});
            if (rng() % 4 == 0) flag(r[kColWide]);
            if (rng() % 3 == 0) flag(r[kColBorder]);
        } else if (ids.size() > 1 && rng() % 4 == 0) {
            // An extra connection between two zones of the template (not always neighbours: monoliths).
            const size_t a = rng() % ids.size(), b = (a + 1 + rng() % (ids.size() - 1)) % ids.size();
            r[kColZone1] = ids[a];
            r[kColZone2] = ids[b];
            r[kColValue] = oneOf({0, 1500, 3000, 6000, 12000});
            flag(r[kColWide]);
            flag(r[kColBorder]);
            r[kColConnLimits] = "1", r[kColConnLimits + 1] = "8", r[kColConnLimits + 2] = "1", r[kColConnLimits + 3] = "8";
        }
    }
    // The wide cases: one whole-template change now and then (every zone or connection alike).
    // The targeted cases (round 18, from 800000 on): 10 no town in any zone (no road targets without water: the
    // original reads m_roadTargets[0] through NULL), 11 every zone rich (three 20000..30000 bands, density 20, no
    // monsters: prisons until the heroes run out), 12 nine towns of each column, 13 eight of each mine.
    // DI2-Q7 (cases 1200000 + k, forcedKind): 14 a zone's first two treasure densities 2147483647 (their sum wraps
    // to -2: placeZoneTreasures' sqrt of -800 is NaN, _ftol's 0 the spacing), 15 a zone's ownership column (13) past
    // the eight players (writeMapHeader, initializeZones and the town placement read m_playerIndexMap past its nine
    // entries: m_opaque0f04, m_townChoices, m_nextObjectId).
    if (forcedKind == 14 || forcedKind == 15) {
        bool any = false;
        for (size_t i = 3; i < rows.size(); ++i) {
            std::vector<std::string>& r = rows[i];
            if (r.size() < kColCount || r[kColId].empty()) continue;
            if (rng() % 2 && !(i + 1 == rows.size() && !any)) continue;
            any = true;
            if (forcedKind == 14) {
                for (size_t band = 0; band < 3; ++band) {
                    r[kColTreasureBands + 3 * band] = "500";
                    r[kColTreasureBands + 3 * band + 1] = "3000";
                    r[kColTreasureBands + 3 * band + 2] = band < 2 ? "2147483647" : "0";
                }
            } else {
                r[13] = oneOf({9, 9, 10, 12, 18, 19, 21, 25, 26});
            }
        }
        *name += forcedKind == 14 ? " overflowing densities" : " ownership past the players";
    }
    // OORR-Q7-2 (cases 1300000 + k, forcedKind 16): the template's first row with an empty column 0 (an edited
    // rmg.txt). loadTemplates keeps it (its size and zone cells are set), m_name stays an empty VC6 string with a NULL
    // buffer, and writeMapHeader's sprintf takes c_str's "" arm: "Template was , Random seed was ...".
    if (forcedKind == 16) {
        rows[3][0].clear();
        *name += " empty name";
    }
    // OORR-Q7-18 (cases 1400000 + k, forcedKinds 17 and 18): the first zone of size 1, every other 268435454 (sum
    // 0x0FFFFFFF: canPlaceZone's 8 * sum wraps, getRmgDistance's squares overflow), so no sample around the first zone
    // is accepted: positionZone's candidate vector stays empty (filterZonePositions' NULL arms 0x53b50a / 0x53b819)
    // and rand() % 0 faults at 0x53bb69 on both sides with one rand() taken. 18: two levels with every human zone
    // Castle-only (the underground start is refused, 0x53b371 is reached too).
    if (forcedKind == 17 || forcedKind == 18) {
        bool first = true;
        for (size_t i = 3; i < rows.size(); ++i) {
            std::vector<std::string>& r = rows[i];
            if (r.size() < kColCount || r[kColId].empty()) continue;
            r[kColSize] = first ? "1" : "268435454";
            first = false;
            if (forcedKind == 18 && !r[kColHuman].empty())
                for (size_t k = 0; k < 9; ++k) r[kColTownKinds + k] = k == 0 ? "x" : "";
        }
        *name += forcedKind == 17 ? " huge zones" : " huge zones castle humans";
    }
    if (wide) {
        const uint32_t kind = targeted ? 10 + rng() % 4 : rng() % 10;
        for (size_t i = 3; i < rows.size(); ++i) {
            std::vector<std::string>& r = rows[i];
            if (r.size() < kColCount) continue;
            const bool zone = !r[kColId].empty();
            const bool start = zone && (!r[kColHuman].empty() || !r[kColComputer].empty());
            if (kind == 0 && zone) r[kColStrength] = "none";
            if (kind == 1 && zone)
                for (size_t k = 0; k < 10; ++k) r[kColMonsters + k].clear();
            if (kind == 2 && zone)
                for (size_t k = 0; k < 9; ++k) r[kColTreasureBands + k] = "0";
            if (kind == 3 && zone)
                for (size_t k = 0; k < 7; ++k) r[kColMines + k] = "3", r[kColMineDensity + k] = "3";
            if (kind == 4 && !r[kColZone1].empty()) r[kColBorder] = "x", r[kColValue] = "0";
            if (kind == 5 && zone && !start) r[kColTreasure] = "", r[kColJunction] = "x";
            if (kind == 6 && zone) r[kColSize] = "1";
            if (kind == 7 && zone)
                for (size_t k = 0; k < 8; ++k) r[kColTowns + k] = k % 2 ? "2" : "3";
            if (kind == 8 && zone) r[kColStrength] = "strong", r[kColTreasureBands] = "30000", r[kColTreasureBands + 1] = "30000";
            if (kind == 10 && zone)
                for (size_t k = 0; k < 8; ++k) r[kColTowns + k] = "0";
            if (kind == 11 && zone) {
                for (size_t band = 0; band < 3; ++band)
                    r[kColTreasureBands + 3 * band] = "20000", r[kColTreasureBands + 3 * band + 1] = "30000",
                                                r[kColTreasureBands + 3 * band + 2] = "20";
                r[kColStrength] = "none";
            }
            if (kind == 12 && zone)
                for (size_t k = 0; k < 8; ++k) r[kColTowns + k] = "9";
            if (kind == 13 && zone)
                for (size_t k = 0; k < 7; ++k) r[kColMines + k] = "8", r[kColMineDensity + k] = "12";
        }
    }
    return JoinTable(rows);
}

// The cases a situation search found (each reaches blocks of the generator no plain request does).
// From 300000 on (round 12): the cases over a modified objects.txt a situation search found.
// Round 18: 600060 (a shipyard without a trigger: canPlaceObject's early accept, buildOutline's passable corner),
// 600147 (a treasure group whose guard fits no outline cell: assembleTreasureGroup's discard), 800001 (every hero
// taken by prisons: selectPrisonHero -1, type_prison_def::generate's NULL), 800002 (no town anywhere and no water:
// createRoads without road targets - the image reads m_roadTargets[0] through NULL, ours refuses), 601732 (a guard
// for a treasure group whose outline vector was never allocated: TRmgTreasureGroup::addGuard's NULL arm), 900074
// (fillZoneArea's early arm at 0x53d497, three decorations thinned). Round 21: 603387 (two mask thinnings: tryPlaceMine's
// guard cell with an allocated objects vector, 0x545c0a; both sides then fault alike).
// RMG-04a (cases 1100000 + k): a template renamed so that writeMapHeader's description is kLongDescriptions[k]
// characters long - past the original's 500-byte buffer, up to the longest it survives (691); 692 and 800 reach
// mapName's string pointer in its frame, which ours refuses (the image is not run: its destructor would write through
// the description's text).
constexpr int kLongDescriptions[] = {501, 600, 690, 691, 692, 800};
constexpr int kLongDescriptionCount = int(sizeof kLongDescriptions / sizeof kLongDescriptions[0]);
constexpr int kLongestHarmlessDescription = 691;

const int kCustomCases[] = {1,      8,      13,     28,     38,     75,     85,     494,    764,    869,    946,
                            1147,   100507, 200046, 300012, 300024, 300027, 300055, 300056, 300076, 300100, 300103,
                            300136, 300179, 300249, 300271, 300319, 300483, 300732, 301015, 400231, 600060, 600147,
                            601732, 800001, 800002, 900074, 603387};
}  // namespace

TEST(Diff_RmgCustomTemplates) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    Stand& st = TheStand();
    if (!st.ready) SKIP(st.error.c_str());
    ImagePatches patches;
    CHECK(patches.timeVa != 0);
    throwcatch::ThrowCatcher catcher;
    std::vector<uint8_t> shipped;
    for (int l = 0; l < LodSet::kLodCount && shipped.empty(); ++l) {
        const LodArchive& lod = st.set.Lod(l);
        if (!lod.IsOpen()) continue;
        for (size_t e = 0; e < lod.Entries().size(); ++e)
            if (_stricmp(lod.Entries()[e].name, "rmg.txt") == 0) {
                lod.Read(int(e), shipped);
                break;
            }
    }
    std::vector<uint8_t> shippedRules;
    for (int l = 0; l < LodSet::kLodCount && shippedRules.empty(); ++l) {
        const LodArchive& lod = st.set.Lod(l);
        if (!lod.IsOpen()) continue;
        for (size_t e = 0; e < lod.Entries().size(); ++e)
            if (_stricmp(lod.Entries()[e].name, "rand_trn.txt") == 0) {
                lod.Read(int(e), shippedRules);
                break;
            }
    }
    std::vector<uint8_t> shippedObjects;
    for (int l = 0; l < LodSet::kLodCount && shippedObjects.empty(); ++l) {
        const LodArchive& lod = st.set.Lod(l);
        if (!lod.IsOpen()) continue;
        for (size_t e = 0; e < lod.Entries().size(); ++e)
            if (_stricmp(lod.Entries()[e].name, "objects.txt") == 0) {
                lod.Read(int(e), shippedObjects);
                break;
            }
    }
    CHECK(!shipped.empty() && !shippedRules.empty() && !shippedObjects.empty());
    if (shipped.empty() || shippedRules.empty()) return;
    const Rows all = SplitTable(shipped);
    ResourceDir resources;
    const std::string file = resources.dir + "rmg.txt";
    g_recording = true;

    // H3_RMG_FROM / H3_RMG_COUNT / H3_RMG_IMAGE_ONLY / H3_RMG_WATCH: a situation search over case numbers.
    const char* countEnv = std::getenv("H3_RMG_COUNT");
    const char* fromEnv = std::getenv("H3_RMG_FROM");
    const bool imageOnly = std::getenv("H3_RMG_IMAGE_ONLY") != nullptr;
    const bool trace = std::getenv("H3_RMG_TRACE") != nullptr;
    std::vector<int> cases;
    if (!countEnv)
        for (int c : kCustomCases)
            if (c >= 0) cases.push_back(c);
    const int from = fromEnv ? std::atoi(fromEnv) : 0;
    for (int n = 0, count = countEnv ? std::atoi(countEnv) : test::Cases(120); n < count; ++n) cases.push_back(from + n);
    if (!countEnv) {  // the wide cases and the damaged texts; round 21: the disabled treasure artifacts
        for (int n = 0; n < test::Cases(56); ++n) cases.push_back(100000 + n), cases.push_back(200000 + n);
        for (int n = 0; n < test::Cases(16); ++n) cases.push_back(1000000 + n);
        for (int k = 0; k < kLongDescriptionCount; ++k) cases.push_back(1100000 + k);
        for (int k = 0; k < test::Cases(48); ++k) cases.push_back(1200000 + k);
        for (int k = 0; k < test::Cases(24); ++k) cases.push_back(1300000 + k);
        for (int k = 0; k < test::Cases(16); ++k) cases.push_back(1400000 + k);
    }
    int longCompared = 0, longRefused = 0;
    int di2Compared[2] = {0, 0}, di2Refused[2] = {0, 0}, emptyNameCompared = 0, emptyNameOther = 0;
    int hugeFaults = 0, hugeAlike = 0, hugeOther = 0;
    Tally t;
    WatchList();
    for (size_t ci = 0; ci < cases.size(); ++ci) {
        const int n = cases[ci];
        if (!test::InPart(ci)) continue;  // the suite runner's split (every case is self-contained)
        if (t.bad >= 3) break;
        std::mt19937 rng(uint32_t(977 * n + 31));
        std::string name;
        // Cases from 100000 on are "wide": whole-template changes and request values the lobby never sends.
        const int longDescription = n >= 1100000 && n < 1100000 + kLongDescriptionCount ? kLongDescriptions[n - 1100000] : 0;
        const bool di2 = n >= 1200000 && n < 1300000;  // DI2-Q7-1 / DI2-Q7-2 (CustomTemplates' kinds 14, 15)
        const bool emptyName = n >= 1300000 && n < 1400000;  // OORR-Q7-2 (CustomTemplates' kind 16)
        const bool hugeZones = n >= 1400000 && n < 1500000;  // OORR-Q7-18 (CustomTemplates' kinds 17, 18)
        const bool disabledArts = n >= 1000000 && !longDescription && !di2 && !emptyName && !hugeZones;  // round 21: shipped templates, artifacts disabled (below)
        const bool wide = n >= 100000 && !disabledArts && !longDescription;
        std::string text = CustomTemplates(all, rng,
                                           disabledArts || longDescription || di2 || emptyName || hugeZones ? 0 : n % 3,
                                           &name, wide, n >= 800000 && n < 900000,
                                           di2 ? 14 + n % 2 : emptyName ? 16 : hugeZones ? 17 + n % 2 : -1);
        // Cases from 200000 on are damaged texts (the readers' arms for a sheet without rows, rows without cells and a
        // rule list that ends early): 0 an empty rmg.txt, 1 its three header rows alone, 2 rows of one cell before
        // and between the template's rows, 3 an empty rand_trn.txt, 4 its header rows alone, 5 a rule list cut by a
        // row whose first cell starts with a space, 6 a rule row without cells in the middle.
        std::string rules;  // rand_trn.txt for this case (empty: the shipped one)
        bool damagedRules = false;
        if (n >= 200000 && n < 300000) {
            const int kind = (n - 200000) % 7;
            auto lines = [](const std::string& s) {
                std::vector<std::string> out;
                for (size_t at = 0; at < s.size();) {
                    const size_t end = s.find("\r\n", at);
                    out.push_back(s.substr(at, end == std::string::npos ? std::string::npos : end + 2 - at));
                    at = end == std::string::npos ? s.size() : end + 2;
                }
                return out;
            };
            const std::vector<std::string> tl = lines(text);
            const std::vector<std::string> rl = lines(std::string(shippedRules.begin(), shippedRules.end()));
            if (kind == 0) text.clear();
            if (kind == 1) text = tl[0] + tl[1] + tl[2];
            if (kind == 2) {
                text = tl[0] + tl[1] + tl[2] + "\r\n" + "lonely\r\n";
                for (size_t i = 3; i < tl.size(); ++i) text += tl[i] + (i % 2 ? "\r\n" : "");
            }
            damagedRules = kind >= 3;
            if (kind == 4) rules = rl[0] + rl[1] + rl[2];
            if (kind == 5 || kind == 6)
                for (size_t i = 0; i < rl.size(); ++i)
                    rules += i == 3 + rl.size() / 2 ? (kind == 5 ? " " + rl[i] : std::string("\r\n")) : rl[i];
            name += " damaged " + std::to_string(kind);
        }
        h3::res::TextTable table;
        table.Parse(reinterpret_cast<const uint8_t*>(text.data()), text.size());
        // A request the template takes (its player slots), when a few redraws of the player counts find one.
        h3::rmg::GeneratorRequest r = RandomRequest(rng);
        for (int tries = 0; tries < 30; ++tries) {
            h3::rmg::TemplateRequest tr;
            tr.width = r.width, tr.height = r.height, tr.levels = r.levels, tr.waterContent = r.waterContent;
            tr.humanPlayers = r.humanPlayers, tr.computerPlayers = r.computerPlayers, tr.mapVersion = r.mapVersion;
            if (!h3::rmg::LoadTemplates(table, tr).empty()) break;
            r.humanPlayers = int(rng() % 9);
            r.computerPlayers = int(rng() % (9 - r.humanPlayers));
            for (int s = 0, fixed = 0; s < 8; ++s) r.humanSeats[s] = fixed < r.humanPlayers && rng() % 4 == 0 && ++fixed;
        }
        // A monster strength outside the lobby's -2..2 (the guards' strength clamps). A map version past 2 or a
        // water content past 3 is refused by ours (NotReproduced: the original indexes its tables with them).
        if (wide && rng() % 3 == 0) r.monsterStrength = int(rng() % 2 ? 3 + rng() % 2 : -3 - int(rng() % 2));
        if (hugeZones) r.levels = 1 + n % 2;  // (the templates are sized 1..32 here, any level count fits)
        int32_t seed = int32_t(rng() & 0x7fffffff);
        if (longDescription) {
            // Ours alone over the template named "x" gives the description's length without the name; the name then
            // takes the rest (every other part of the description is the request's and the generation's, not the
            // name's). -2: ours refused, -3: ours faulted (guarded as in RunRequest).
            auto descriptionLength = [&](const std::string& tableText) {
                h3::res::TextTable lt;
                lt.Parse(reinterpret_cast<const uint8_t*>(tableText.data()), tableText.size());
                const h3::res::TextTable* kept = st.data.rmgTxt;
                st.data.rmgTxt = &lt;
                h3::rmg::GeneratorRequest q = r;
                std::vector<uint8_t> out;
                h3::Random rnd;
                int32_t length = -1;
                const uint32_t fault = throwcatch::CallGuarded([&] {
                    try {
                        // (the header: version, a byte, the width, the levels' byte, "Random Map" with its length)
                        constexpr size_t kDescriptionLength = 4 + 1 + 4 + 1 + 4 + 10;
                        if (h3::rmg::GenerateToFile(q, st.data, seed, rnd, out) == h3::rmg::GenerateResult::Ok &&
                            out.size() >= kDescriptionLength + 4)
                            std::memcpy(&length, out.data() + kDescriptionLength, 4);
                    } catch (const h3::rmg::NotReproduced&) {
                        length = -2;
                    } catch (const std::exception&) {
                    }
                });
                if (fault) length = -3;
                st.data.rmgTxt = kept;
                return length;
            };
            Rows named = SplitTable(std::vector<uint8_t>(text.begin(), text.end()));
            named[3][0] = "x";
            // (a request this template generates a map for: redrawn a few times)
            int32_t base = -1;
            for (int attempt = 0; attempt < 20 && base < 0; ++attempt) {
                if (attempt) {
                    r = RandomRequest(rng);
                    for (int tries = 0; tries < 30; ++tries) {
                        h3::rmg::TemplateRequest tr;
                        tr.width = r.width, tr.height = r.height, tr.levels = r.levels, tr.waterContent = r.waterContent;
                        tr.humanPlayers = r.humanPlayers, tr.computerPlayers = r.computerPlayers, tr.mapVersion = r.mapVersion;
                        if (!h3::rmg::LoadTemplates(table, tr).empty()) break;
                        r.humanPlayers = int(rng() % 9);
                        r.computerPlayers = int(rng() % (9 - r.humanPlayers));
                        for (int seat = 0, fixed = 0; seat < 8; ++seat)
                            r.humanSeats[seat] = fixed < r.humanPlayers && rng() % 4 == 0 && ++fixed;
                    }
                    seed = int32_t(rng() & 0x7fffffff);
                }
                base = descriptionLength(JoinTable(named)) - 1;
            }
            if (base < 0 || base >= longDescription) {
                std::printf("  case %d: no generation to rename (%d)\n", n, int(base));
                continue;
            }
            named[3][0] = std::string(size_t(longDescription - base), 'x');
            text = JoinTable(named);
            table = h3::res::TextTable();
            table.Parse(reinterpret_cast<const uint8_t*>(text.data()), text.size());
            name += " description " + std::to_string(longDescription);
            if (longDescription > kLongestHarmlessDescription) {
                const int32_t got = descriptionLength(text);
                if (got != -2) {
                    std::printf("  case %d: a description of %d characters not refused (%d)\n", n, longDescription,
                                int(got));
                    ++t.bad;
                }
                ++longRefused;
                continue;
            }
            ++longCompared;
        }
        FILE* fp = std::fopen(file.c_str(), "wb");
        CHECK(fp != nullptr);
        if (!fp) break;
        std::fwrite(text.data(), 1, text.size(), fp);
        std::fclose(fp);
        PurgeImageResource("rmg.txt");
        const h3::res::TextTable* shippedTable = st.data.rmgTxt;
        st.data.rmgTxt = &table;
        const h3::res::TextTable* shippedRulesTable = st.data.randTrnTxt;
        h3::res::TextTable rulesTable;
        const std::string rulesFile = resources.dir + "rand_trn.txt";
        if (damagedRules) {
            if (FILE* rf = std::fopen(rulesFile.c_str(), "wb")) {
                std::fwrite(rules.data(), 1, rules.size(), rf);
                std::fclose(rf);
            }
            PurgeImageResource("rand_trn.txt");
            rulesTable.Parse(reinterpret_cast<const uint8_t*>(rules.data()), rules.size());
            st.data.randTrnTxt = &rulesTable;
        }
        // Cases from 300000 on: a modified objects.txt (loadObjectPrototypes loads it for every map through the
        // resource manager, the data directory first): 0 the lines of one object type left out, 1 that type's terrain
        // masks redrawn, 2 its lines doubled, 3 two of those on two types.
        const std::vector<h3::map::ObjectTypeRecord>* shippedObjectsTable = st.data.objectsTxt;
        std::vector<h3::map::ObjectTypeRecord> objectsTable;
        const std::string objectsFile = resources.dir + "objects.txt";
        const bool modifiedObjects = n >= 300000 && (n < 800000 || n >= 900000) && !disabledArts && !longDescription;
        if (modifiedObjects) {
            const std::string whole(shippedObjects.begin(), shippedObjects.end());
            std::vector<std::string> lines;
            for (size_t at = 0; at < whole.size();) {
                const size_t end = whole.find("\r\n", at);
                lines.push_back(whole.substr(at, end == std::string::npos ? std::string::npos : end - at));
                at = end == std::string::npos ? whole.size() : end + 2;
            }
            static const int kTypes[] = {53, 9, 10, 43, 44, 45, 87, 103, 79, 5, 83, 62, 212, 220, 17, 20, 216, 101,
                                         88, 89, 90, 113, 7, 98, 54, 33, 215, 22, 12, 29, 82, 86};
            // From 500000 on: three to five changes at once, each of a random kind.
            // From 600000 on (round 18): the object masks redrawn (kinds 3 and 4, one or two changes); from 700000
            // on the first change is on the monsters (type 54: the guards of the treasure groups); from 900000 on
            // three to five decorations thinned (kind 4: obstacles with passable placed cells, the overlaps of
            // scoreObjectPlacement).
            const bool masks = n >= 600000;
            const bool decorations = n >= 900000;
            const bool many = n >= 500000 && !masks;
            const int kinds = decorations ? 3 + int(rng() % 3)
                              : masks     ? 1 + int(rng() % 2)
                              : many      ? 3 + int(rng() % 3)
                                          : (n - 300000) % 4 == 3 ? 2 : 1;
            for (int k = 0; k < kinds; ++k) {
                const int kind = decorations ? 4
                                 : masks     ? 3 + int(rng() % 2)
                                             : many || (n - 300000) % 4 == 3 ? int(rng() % 3) : (n - 300000) % 4;
                // From 400000 on: any type the shipped text has (river deltas, lakes, decorations...).
                std::vector<int> present;
                if (n >= 400000)
                    for (size_t i = 1; i < lines.size(); ++i) {
                        char def[64];
                        unsigned t = 0;
                        if (std::sscanf(lines[i].c_str(), "%63s %*s %*s %*s %*s %u", def, &t) == 2 &&
                            std::find(present.begin(), present.end(), int(t)) == present.end())
                            present.push_back(int(t));
                    }
                if (decorations) {  // the generator's decoration types (g_rmgDecorationTypes) the text has
                    std::vector<int> kept;
                    for (int d : present)
                        if ((d >= 114 && d <= 138) || (d >= 147 && d <= 161) || (d >= 206 && d <= 211)) kept.push_back(d);
                    present.swap(kept);
                }
                const int type = n >= 700000 && !decorations && k == 0 ? 54
                                 : !present.empty()                    ? present[rng() % present.size()]
                                                                       : kTypes[rng() % (sizeof kTypes / sizeof kTypes[0])];
                name += " objects " + std::to_string(kind) + " type " + std::to_string(type);
                std::vector<std::string> out;
                for (size_t i = 0; i < lines.size(); ++i) {
                    char def[64];
                    unsigned t = 0;
                    const bool record = i > 0 && std::sscanf(lines[i].c_str(), "%63s %*s %*s %*s %*s %u", def, &t) == 2;
                    if (!record || int(t) != type) {
                        out.push_back(lines[i]);
                        continue;
                    }
                    if (kind == 0) continue;
                    if (kind == 2) {
                        out.push_back(lines[i]);
                        out.push_back(lines[i]);
                        continue;
                    }
                    if (kind >= 3) {
                        // The two 48-cell masks (8 columns by 6 rows, cell 0 the object's bottom-right corner): 3 a
                        // blocked rectangle of 1..3 by 1..3 cells added at the corner (a larger footprint), 4 every
                        // blocked cell made passable but one in two (thinner objects, cells shared with neighbours).
                        std::string line = lines[i];
                        const size_t pass = line.find(' ') + 1;
                        const int w = 1 + int(rng() % 3), h = 1 + int(rng() % 3);
                        for (int c = 0; c < 48 && pass + c < line.size(); ++c) {
                            char& cell = line[pass + c];
                            if (kind == 3 && c % 8 < w && c / 8 < h) cell = '0';
                            if (kind == 4 && cell == '0' && rng() % 2) cell = '1';
                        }
                        out.push_back(line);
                        continue;
                    }
                    // The two terrain masks: the 4th and 5th fields.
                    std::string line = lines[i];
                    size_t field = 0, at = 0;
                    while (field < 3 && at < line.size()) field += line[at++] == ' ';
                    for (; at < line.size() && line[at] != ' '; ++at) line[at] = rng() % 2 ? '1' : '0';
                    while (field < 4 && at < line.size()) field += line[at++] == ' ';
                    for (; at < line.size() && line[at] != ' '; ++at) line[at] = rng() % 3 ? '1' : '0';
                    out.push_back(line);
                }
                size_t records = 0;
                for (size_t i = 1; i < out.size(); ++i) records += !out[i].empty();
                out[0] = std::to_string(records);
                lines = out;
            }
            std::string objectsText;
            for (const std::string& line : lines) objectsText += line + "\r\n";
            if (FILE* of = std::fopen(objectsFile.c_str(), "wb")) {
                std::fwrite(objectsText.data(), 1, objectsText.size(), of);
                std::fclose(of);
            }
            PurgeImageResource("objects.txt");
            h3::res::TextFile tf;
            tf.Parse(reinterpret_cast<const uint8_t*>(objectsText.data()), objectsText.size());
            if (h3::map::ParseObjectTypeTable(tf, objectsTable, st.images, st.set, 3) != 0) {
                test::Fail(__FILE__, __LINE__, "case " + std::to_string(n) + ": the modified objects.txt (" +
                                                   std::to_string(tf.Count()) + " lines, " +
                                                   std::to_string(objectsText.size()) + " bytes, line 0 '" +
                                                   (tf.Count() ? tf.Line(0) : "") + "')");
                std::remove(objectsFile.c_str());
                PurgeImageResource("objects.txt");
                break;
            }
            st.data.objectsTxt = &objectsTable;
        }
        if (trace) {
            std::printf("    case %d (%s, level %d) %s\n", n, name.c_str(), n % 3, RequestText(r, seed).c_str());
            std::fflush(stdout);
        }
        // Cases from 1000000 on (round 21): the treasure-class artifacts (class 2, the seer huts' quest artifacts)
        // disabled in the traits table of both sides, as a map that disables them leaves it for the lobby's next
        // random map (the flag lives in the global table until another map loads): 0 every one of them (the first seer
        // hut finds none: placeSeerHutForArtifact's early 0, GOG 0x54b4fc), 1 all but 3..19 of them (the low pool).
        uint8_t* const artTable = reinterpret_cast<uint8_t*>(uintptr_t(*reinterpret_cast<const uint32_t*>(
            uintptr_t(uint32_t(h3mtest::a::kArtifactsPtr)))));
        std::vector<uint8_t> savedDisabled, savedOurs;
        if (disabledArts) {
            const int kind = n % 2;
            std::vector<int> treasure;
            for (int a = 0; a < 144; ++a)
                if ((*st.data.artifacts)[size_t(a)].artClass & 2) treasure.push_back(a);
            std::shuffle(treasure.begin(), treasure.end(), rng);
            const size_t keep = kind == 0 ? 0 : 3 + rng() % 17;
            for (int a = 0; a < 144; ++a) {
                savedDisabled.push_back(artTable[a * 0x20 + 0x1c]);
                savedOurs.push_back(st.db.artifacts[size_t(a)].disabled);
            }
            for (size_t k = keep; k < treasure.size(); ++k) {
                artTable[treasure[k] * 0x20 + 0x1c] = 1;
                st.db.artifacts[size_t(treasure[k])].disabled = 1;
            }
            name += " disabled " + std::to_string(treasure.size() - std::min(keep, treasure.size()));
        }
        const int badBefore = t.bad, mapsBefore = t.maps, refusedBefore = t.notReproduced, faultsBefore = t.faultsAlike;
        g_rngAtFault = hugeZones;
        RunRequest(st, r, seed, n % 2 == 1, "case " + std::to_string(n) + " (" + name + ")", t, imageOnly);
        if (di2) di2Compared[n % 2] += t.maps - mapsBefore - (t.notReproduced - refusedBefore);
        if (di2) di2Refused[n % 2] += t.notReproduced - refusedBefore;
        if (emptyName) (t.maps - mapsBefore == 1 && t.notReproduced == refusedBefore ? emptyNameCompared : emptyNameOther)++;
        g_rngAtFault = false;
        // (a layout whose request fails before positionZone - too many players for the template - ends alike)
        if (hugeZones)
            (t.bad != badBefore || t.notReproduced != refusedBefore ? hugeOther
             : t.faultsAlike != faultsBefore                       ? hugeFaults
                                                                   : hugeAlike)++;
        if (disabledArts)
            for (int a = 0; a < 144; ++a) {
                artTable[a * 0x20 + 0x1c] = savedDisabled[size_t(a)];
                st.db.artifacts[size_t(a)].disabled = savedOurs[size_t(a)];
            }
        st.data.rmgTxt = shippedTable;
        if (modifiedObjects) {
            st.data.objectsTxt = shippedObjectsTable;
            std::remove(objectsFile.c_str());
            PurgeImageResource("objects.txt");
        }
        if (damagedRules) {
            st.data.randTrnTxt = shippedRulesTable;
            std::remove(rulesFile.c_str());
            PurgeImageResource("rand_trn.txt");
        }
        if (t.bad != badBefore) std::printf("  case %d: %s\n", n, RequestText(r, seed).c_str());
        if (!WatchList().empty()) {
            const size_t before = WatchList().size();
            WatchReport(r, seed);
            if (WatchList().size() != before) std::printf("  WATCH case %d (%s)\n", n, name.c_str());
        }
    }
    g_recording = false;
    PurgeImageResource("rmg.txt");
    std::remove(file.c_str());
    std::printf("  %d cases: %d failed alike, %d faulted alike, %d not reproduced, %d off the map; %zu bytes\n", t.maps,
                t.failedAlike, t.faultsAlike, t.notReproduced, t.stray, t.bytes);
    std::printf("  long descriptions: %d compared, %d refused by ours\n", longCompared, longRefused);
    std::printf("  DI2-Q7: overflowing densities %d compared, %d refused; ownership past the players %d compared, "
                "%d refused\n", di2Compared[0], di2Refused[0], di2Compared[1], di2Refused[1]);
    std::printf("  OORR-Q7-2 empty template name: %d compared, %d refused\n", emptyNameCompared, emptyNameOther);
    std::printf("  OORR-Q7-18 huge zone sizes: %d faulted alike (RNG equal), %d ended alike before it, %d other\n",
                hugeFaults, hugeAlike, hugeOther);
    CHECK_EQ(hugeOther, 0);  // no such layout differs or is refused
    CHECK_EQ(t.bad, 0);
}

// TRandomMapRequest::generate 0x54c090 (TGzFile "wb6" over generateToFile) against GenerateRandomMap: the .rmg file
// the lobby then starts, byte for byte.
TEST(Diff_RmgGenerateFile) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    Stand& st = TheStand();
    if (!st.ready) SKIP(st.error.c_str());
    ImagePatches patches;
    CHECK(patches.timeVa != 0);
    throwcatch::ThrowCatcher catcher;
    char dir[MAX_PATH];
    GetTempPathA(MAX_PATH, dir);
    // One file per process: other worktrees run the same test at the same time (a shared name made it fail).
    const std::string path = std::string(dir) + "h3_rmg_difftest_" + std::to_string(GetCurrentProcessId()) + ".rmg";
    std::mt19937 rng(4242);
    int bad = 0, files = 0, failed = 0, skipped = 0;
    size_t bytes = 0;
    for (int n = 0; n < test::Cases(24) && bad < 3; ++n) {
        h3::rmg::GeneratorRequest r = RandomRequest(rng);
        const int32_t seed = int32_t(rng() & 0x7fffffff);
        g_seed = seed;
        std::remove(path.c_str());
        std::vector<uint8_t> request = ImageRequest(r);
        int32_t theirResult = -1;
        g_imageSnaps.clear();
        g_imageGen = 0;
        g_recording = true;
        ZeroStack();
        const uint32_t theirFault = throwcatch::CallGuarded([&] {
            theirResult = ref::CallThis<int32_t>(g::kGenerateRequest, request.data(), path.c_str(), nullptr);
        });
        g_recording = false;
        std::vector<uint8_t> theirs;
        if (FILE* f = std::fopen(path.c_str(), "rb")) {
            uint8_t buffer[65536];
            for (size_t k; (k = std::fread(buffer, 1, sizeof buffer, f)) > 0;) theirs.insert(theirs.end(), buffer, buffer + k);
            std::fclose(f);
        }
        std::remove(path.c_str());
        h3::rmg::GeneratorRequest ours = r;
        h3::Random random;
        std::vector<uint8_t> mine;
        int32_t ourResult = -1;
        bool notRepro = false;
        const uint32_t ourFault = throwcatch::CallGuarded([&] {
            try {
                ourResult = int32_t(h3::rmg::GenerateRandomMap(ours, st.data, seed, random, path, &mine));
            } catch (const h3::rmg::NotReproduced&) {
                notRepro = true;
            }
        });
        if (notRepro || theirFault || ourFault) {
            ++skipped;
            if (!notRepro && theirFault != ourFault && bad++ < 3)
                test::Fail(__FILE__, __LINE__, "#" + std::to_string(n) + ": fault " + std::to_string(theirFault) +
                                                   " vs " + std::to_string(ourFault));
            continue;
        }
        std::string diff;
        if (theirResult != ourResult) diff = "result " + std::to_string(theirResult) + " vs " + std::to_string(ourResult);
        else if (theirs != mine) {
            size_t i = 0;
            while (i < theirs.size() && i < mine.size() && theirs[i] == mine[i]) ++i;
            diff = "file differs at byte " + std::to_string(i) + " of " + std::to_string(theirs.size()) + "/" +
                   std::to_string(mine.size());
            h3::res::GzReader a, b;
            a.OpenMemory(theirs.data(), theirs.size());
            b.OpenMemory(mine.data(), mine.size());
            const auto &x = a.Data(), &y = b.Data();
            size_t j = 0;
            while (j < x.size() && j < y.size() && x[j] == y[j]) ++j;
            diff += "; inflated " + std::to_string(x.size()) + "/" + std::to_string(y.size()) + " differ at " +
                    std::to_string(j);
        }
        if (!diff.empty()) {  // where the image's run went another way
            h3::rmg::GeneratorRequest again = r;
            h3::Random random2;
            std::vector<uint8_t> stream;
            size_t snap = 0;
            std::string where;
            const h3::rmg::Checkpoint checkpoint = [&](const h3::rmg::Generator& gen, Stage stage, int32_t value) {
                if (!where.empty() || snap >= g_imageSnaps.size()) return;
                Snapshot o;
                if (int32_t(stage) >= kFirstLightStage) o.stage = int32_t(stage), o.rng = random2.State(), o.value = value;
                else o = OurSnapshot(gen, int32_t(stage), random2.State());
                where = CompareSnapshots(g_imageSnaps[snap], o, gen.width, gen.height);
                if (!where.empty()) where = " checkpoint " + std::to_string(snap) + ": " + where;
                ++snap;
            };
            try {
                h3::rmg::GenerateToFile(again, st.data, seed, random2, stream, &checkpoint);
            } catch (...) {
            }
            diff += where;
        }
        if (theirResult == 3) ++failed;
        else ++files, bytes += mine.size();
        if (!diff.empty() && bad++ < 3) test::Fail(__FILE__, __LINE__, "#" + std::to_string(n) + ": " + diff);
    }
    std::printf("  %d .rmg files (%zu bytes) the same, %d failed alike, %d faulted or not reproduced\n", files, bytes,
                failed, skipped);
    CHECK_EQ(bad, 0);
}

// The hand-off: game::loadMap (the first step of game::newMap) on generated maps, the image's loader against ours
// (LoadMapStand: the header, the data before the map body, cells, templates, objects, events, the RNG).
TEST(Diff_RmgLoadGenerated) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    Stand& st = TheStand();
    if (!st.ready) SKIP(st.error.c_str());
    std::vector<std::vector<uint8_t>> maps;
    std::mt19937 rng(777);
    for (int n = 0; n < test::Cases(40); ++n) {
        h3::rmg::GeneratorRequest r = RandomRequest(rng);
        const int32_t seed = int32_t(rng() & 0x7fffffff);
        h3::Random random;
        std::vector<uint8_t> bytes;
        h3::rmg::GenerateResult result = h3::rmg::GenerateResult::GenerationFailed;
        const uint32_t fault = throwcatch::CallGuarded([&] {
            try {
                result = h3::rmg::GenerateToFile(r, st.data, seed, random, bytes);
            } catch (const h3::rmg::NotReproduced&) {
            }
        });
        if (!fault && result == h3::rmg::GenerateResult::Ok) maps.push_back(std::move(bytes));
    }
    h3mtest::MapStand ms(test::OriginalDir());
    h3mtest::LoadMapStand ls(ms);
    CHECK(ls.Ready());
    int bad = 0, same = 0, failed = 0, skipped = 0;
    for (size_t i = 0; i < maps.size() && bad < 3; ++i) {
        std::string diff;
        const auto result = ls.Load(maps[i], i, uint32_t(i * 7717 + 11), &diff);
        if (result == h3mtest::LoadMapStand::Result::Same) ++same;
        else if (result == h3mtest::LoadMapStand::Result::Failed) ++failed;
        else if (result == h3mtest::LoadMapStand::Result::NotReproduced) ++skipped;
        else if (bad++ < 3) test::Fail(__FILE__, __LINE__, "map " + std::to_string(i) + ": " + diff);
    }
    std::printf("  %zu generated maps: %d loaded the same, %d failed alike, %d not reproduced\n", maps.size(), same,
                failed, skipped);
    CHECK_EQ(bad, 0);
    CHECK(same > 0);
}

// RNG-G6 (re/tasks/rng.md): the generator over every template of the shipped rmg.txt, one at a time (CustomTemplates
// level 0: the template as shipped, its size range widened to fit every size) x sizes S/M/L/XL x one or two levels x
// 4 seeds. Each map through RunRequest: the stage checkpoints, the written .h3m bytes and the RNG (its state and the
// trace of draws since the last comparison, rngtrace::SameRng). The grid is walked template by template with a stride
// (every 28th case by default: about one map per template; every 6th under H3_FULL: about 5 per template, ~290 maps);
// the stride's offset moves the sizes, levels and seeds from template to template.
TEST(Diff_RngRmgTemplates) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    Stand& st = TheStand();
    if (!st.ready) SKIP(st.error.c_str());
    ImagePatches patches;
    CHECK(patches.timeVa != 0);
    throwcatch::ThrowCatcher catcher;
    std::vector<uint8_t> shipped;
    for (int l = 0; l < LodSet::kLodCount && shipped.empty(); ++l) {
        const LodArchive& lod = st.set.Lod(l);
        if (!lod.IsOpen()) continue;
        for (size_t e = 0; e < lod.Entries().size(); ++e)
            if (_stricmp(lod.Entries()[e].name, "rmg.txt") == 0) {
                lod.Read(int(e), shipped);
                break;
            }
    }
    CHECK(!shipped.empty());
    if (shipped.empty()) return;
    const Rows all = SplitTable(shipped);
    // The templates' first rows (as CustomTemplates finds them).
    std::vector<size_t> starts;
    for (size_t i = 3; i < all.size(); ++i)
        if (!all[i][0].empty() && all[i][0][0] != ' ') starts.push_back(i);
    ResourceDir resources;
    const std::string file = resources.dir + "rmg.txt";
    g_recording = true;
    constexpr int kCombos = 4 * 2 * 4;  // sizes x levels x seeds
    const int stride = test::Full() ? 6 : 28;
    const int sizes[] = {36, 72, 108, 144};
    Tally t;
    int noRequest = 0;
    std::map<std::string, int> perTemplate;
    const char* only = std::getenv("H3_RNG_CASE");  // one case (by its number) to diagnose
    for (int c = only ? std::atoi(only) : 0; c < int(starts.size()) * kCombos && t.bad < 3; c += stride) {
        if (only && c != std::atoi(only)) break;
        const int tpl = c / kCombos, combo = c % kCombos;
        const int size = sizes[combo % 4], levels = 1 + combo / 4 % 2, seedIndex = combo / 8;
        std::mt19937 rng(uint32_t(c * 131 + 7));
        std::string name;
        std::string text;
        {
            // CustomTemplates picks rng() % templates and (level 0) draws nothing more: a stream whose first value
            // picks template tpl.
            uint32_t s = 0;
            for (;; ++s) {
                std::mt19937 probe(s);
                if (probe() % starts.size() == size_t(tpl)) break;
            }
            std::mt19937 chooser(s);
            text = CustomTemplates(all, chooser, 0, &name, false);
        }
        h3::res::TextTable table;
        table.Parse(reinterpret_cast<const uint8_t*>(text.data()), text.size());
        h3::rmg::GeneratorRequest r = RandomRequest(rng);
        r.width = r.height = size;
        r.levels = levels;
        bool takes = false;
        for (int tries = 0; tries < 60 && !takes; ++tries) {
            h3::rmg::TemplateRequest tr;
            tr.width = r.width, tr.height = r.height, tr.levels = r.levels, tr.waterContent = r.waterContent;
            tr.humanPlayers = r.humanPlayers, tr.computerPlayers = r.computerPlayers, tr.mapVersion = r.mapVersion;
            takes = !h3::rmg::LoadTemplates(table, tr).empty();
            if (takes) break;
            r.humanPlayers = int(rng() % 9);
            r.computerPlayers = int(rng() % (9 - r.humanPlayers));
            r.waterContent = int(rng() % 4);
            r.mapVersion = int(rng() % 3);
            for (int s = 0, fixed = 0; s < 8; ++s) r.humanSeats[s] = fixed < r.humanPlayers && rng() % 4 == 0 && ++fixed;
        }
        if (!takes) {  // no lobby request the template takes at this size (its player slots): counted
            ++noRequest;
            continue;
        }
        const int32_t seed = int32_t(rng() & 0x7fffffff);
        FILE* fp = std::fopen(file.c_str(), "wb");
        CHECK(fp != nullptr);
        if (!fp) break;
        std::fwrite(text.data(), 1, text.size(), fp);
        std::fclose(fp);
        PurgeImageResource("rmg.txt");
        const h3::res::TextTable* shippedTable = st.data.rmgTxt;
        st.data.rmgTxt = &table;
        const int badBefore = t.bad;
        RunRequest(st, r, seed, seedIndex % 2 == 1,
                   "template " + std::to_string(tpl) + " (" + name + ") size " + std::to_string(size) + " levels " +
                       std::to_string(levels) + " seed " + std::to_string(seedIndex),
                   t);
        st.data.rmgTxt = shippedTable;
        ++perTemplate[name];
        if (t.bad != badBefore) std::printf("  case %d: %s\n", c, RequestText(r, seed).c_str());
    }
    g_recording = false;
    PurgeImageResource("rmg.txt");
    std::remove(file.c_str());
    std::printf("  %zu templates, %zu of them run; %d maps: %d failed alike, %d faulted alike, %d not reproduced, %d "
                "off the map; %zu bytes; %d cases without a request the template takes\n",
                starts.size(), perTemplate.size(), t.maps, t.failedAlike, t.faultsAlike, t.notReproduced, t.stray,
                t.bytes, noRequest);
    CHECK(t.maps > 0);
    CHECK_EQ(t.notReproduced, 0);  // a refusal is a failure
    CHECK_EQ(t.bad, 0);
}

// Split across the suite runner's workers: RmgGenerate by request number (the request stream is drawn in full in
// every part), RmgCustomTemplates by case (each its own stream).
TEST_PARTS(Diff_RmgGenerate);
TEST_PARTS(Diff_RmgCustomTemplates);

// AI-13 / AI-19: the generated maps the E2E stands play (rmg_maps.h).
bool rmgtest::GenerateMapBytes(h3::rmg::GeneratorRequest request, int32_t seed, std::vector<uint8_t>& inflated,
                               std::string& error) {
    Stand& st = TheStand();
    if (!st.ready) return error = st.error, false;
    h3::Random random;
    std::vector<uint8_t> stream;
    h3::rmg::GenerateResult result = h3::rmg::GenerateResult::GenerationFailed;
    bool refused = false;
    const uint32_t fault = throwcatch::CallGuarded([&] {
        try {
            result = h3::rmg::GenerateToFile(request, st.data, seed, random, stream);
        } catch (const h3::rmg::NotReproduced&) {
            refused = true;
        }
    });
    if (fault || refused) return error = fault ? "the generator faulted" : "the generator refused", false;
    if (result != h3::rmg::GenerateResult::Ok) return error = "generation failed", false;
    h3::res::GzReader gz;
    gz.OpenMemory(stream.data(), stream.size());
    inflated = gz.Data();
    if (inflated.empty()) return error = "the stream does not inflate", false;
    return true;
}

#ifdef H3_HD_STAND
// HD's part of the generator (h3/rmg/hd_setup.h) with HD's own hooks in the image: whole maps with the scenario window's
// template, teams, roads and title (HD.UI.Ext.ScenarioMgr, HD.Misc.RenameRandMap) and with HD+'s rules, each switched on
// or off by case. The seed of time() is the case's (HD+'s own one: HdRandomMap_Seed).
TEST(HdRandomMap_WholeMaps) {
    Stand& st = TheStand();
    if (!st.ready) SKIP(st.error.c_str());
    // 0x619691: fopen, which reads HD.File.RMG for rmg.txt.
    // HD_SOD.dll's globals (offsets): the kind of roads - 1 past the draw, the teams, the title of the header.
    constexpr uint32_t kRoads = 0x114928, kTeams = 0x11494c, kTitle = 0x119fc8;
    const std::vector<uint32_t> windowHooks = {0x54878b, 0x54a8b3, 0x619691}, titlePatches = {0x54a24d, 0x54a25d},
                                rulesHooks = {0x53c47f, 0x53c4b0, 0x54a1a0, 0x54a50c, 0x54a52c, 0x54a49f, 0x50c7c0};
    uint8_t* hdsod = reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll"));
    int32_t* templateFile = hdopt::HdVariable("HD.File.RMG");
    if (!hdsod || !templateFile || !*templateFile) SKIP("no HD_SOD.dll");
    char* const theirFile = reinterpret_cast<char*>(uintptr_t(*templateFile));
    const std::string savedFile = theirFile;
    // The folders of templates, each run in turn; the empty name is the game's own rmg.txt.
    std::vector<std::string> templates{""};
    const std::string folder = hd::HdDir() + "\\_HD3_Data\\Templates\\";
    WIN32_FIND_DATAA found;
    if (const HANDLE h = FindFirstFileA((folder + "*").c_str(), &found); h != INVALID_HANDLE_VALUE) {
        do {
            const std::string file = folder + found.cFileName + "\\rmg.txt";
            if (found.cFileName[0] != '.' && GetFileAttributesA(file.c_str()) != INVALID_FILE_ATTRIBUTES) templates.push_back(file);
        } while (FindNextFileA(h, &found));
        FindClose(h);
    }
    const h3::mod::Options savedOptions = h3::mod::Current();
    const h3::res::TextTable* shipped = st.data.rmgTxt;
    throwcatch::ThrowCatcher catcher;
    g_recording = true;
    std::mt19937 rng(20261225);
    Tally t;
    int withWindow = 0, withRules = 0, withTemplate = 0, cases = test::Cases(320);
    std::set<std::string> taken;
    for (int n = 0; n < cases && t.bad < 5; ++n) {
        h3::rmg::GeneratorRequest r = RandomRequest(rng);
        const int32_t seed = int32_t(rng() & 0x7fffffff);
        const bool window = n % 4 != 0, rules = rng() % 2 != 0;
        std::vector<uint32_t> keep;
        h3::res::TextTable table;
        st.data.rmgTxt = shipped;
        theirFile[0] = '\0';
        if (window) {
            keep.insert(keep.end(), windowHooks.begin(), windowHooks.end());
            keep.insert(keep.end(), titlePatches.begin(), titlePatches.end());
            r.hd.roadType = int32_t(rng() % 4);
            const int32_t road = r.hd.roadType;
            std::memcpy(hdsod + kRoads, &road, 4);
            r.hd.teams.emplace();
            for (int8_t& team : *r.hd.teams) team = int8_t(rng() % 8);
            std::memcpy(hdsod + kTeams, r.hd.teams->data(), 8);
            r.hd.title = "\x12\x01Player " + std::to_string(rng() % 1000) + "\x02" "2026.12.25 10;30\x02" "A template";
            std::strcpy(reinterpret_cast<char*>(hdsod + kTitle), r.hd.title.c_str());
            const std::string& file = templates[size_t(n) % templates.size()];
            if (!file.empty()) {
                std::strcpy(theirFile, file.c_str());
                std::ifstream in(file, std::ios::binary);
                const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                table.Parse(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
                st.data.rmgTxt = &table;
                ++withTemplate;
                // A size and players the template takes.
                const int sizes[] = {36, 72, 108, 144};
                for (int tries = 0; tries < 400; ++tries) {
                    h3::rmg::TemplateRequest tr;
                    tr.width = r.width, tr.height = r.height, tr.levels = r.levels, tr.waterContent = r.waterContent;
                    tr.humanPlayers = r.humanPlayers, tr.computerPlayers = r.computerPlayers, tr.mapVersion = r.mapVersion;
                    if (!h3::rmg::LoadTemplates(table, tr).empty()) {
                        taken.insert(file);
                        break;
                    }
                    r.width = r.height = sizes[rng() % 4], r.levels = 1 + int(rng() % 2);
                    r.humanPlayers = int(rng() % 9), r.computerPlayers = int(rng() % (9 - r.humanPlayers));
                    r.waterContent = int(rng() % 4), r.mapVersion = tries < 200 ? 2 : int(rng() % 3);
                    for (int seat = 0, fixed = 0; seat < 8; ++seat)
                        r.humanSeats[seat] = fixed < r.humanPlayers && rng() % 4 == 0 && ++fixed;
                }
            }
            ++withWindow;
        }
        if (rules) keep.insert(keep.end(), rulesHooks.begin(), rulesHooks.end()), ++withRules;
        h3::mod::Current() = savedOptions;
        h3::mod::Current().hd.randomMapRules = rules;
        PurgeImageResource("rmg.txt");
        hd::OriginalWith mode(keep);
        if (size_t(mode.Found()) != keep.size()) test::Fail(__FILE__, __LINE__, "hooks missing: " + std::to_string(mode.Found()));
        ImagePatches patches;
        CHECK(patches.timeVa != 0);
        const std::string tag = "#" + std::to_string(n) + (window ? " window" : "") + (rules ? " rules" : "") + " '" +
                                (window ? templates[size_t(n) % templates.size()].substr(theirFile[0] ? folder.size() : 0) : "") + "'";
        RunRequest(st, r, seed, false, tag, t);
    }
    g_recording = false;
    PurgeImageResource("rmg.txt");
    std::strcpy(theirFile, savedFile.c_str());
    st.data.rmgTxt = shipped;
    h3::mod::Current() = savedOptions;
    std::printf("  %d maps (%d with the window's setup, %d of them with a template of %zu, %zu of those taken, %d with HD+'s rules): %d failed "
                "alike, %d faulted alike, %d not reproduced, %d off the map; %zu bytes\n",
                t.maps, withWindow, withTemplate, templates.size() - 1, taken.size(), withRules, t.failedAlike, t.faultsAlike, t.notReproduced,
                t.stray, t.bytes);
    CHECK(t.maps - t.failedAlike - t.faultsAlike - t.stray > cases / 4);
    CHECK_EQ(t.bad, 0);
    CHECK_EQ(t.notReproduced, 0);
}
#endif
