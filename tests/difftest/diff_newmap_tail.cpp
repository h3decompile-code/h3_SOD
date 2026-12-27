// Diff tests of game::newMap's own code after loadMap and its small callees (h3/map/newmap_tail.*, h3/map/quest_texts.*;
// spec re/notes/h3m.md §13): the players reset, the quests' default texts, the dead players and tavern heroes, the
// starting bonuses, setupAdjacentMons, the rumour, the artifact merchant, hero::removeArtifact and the owner branches
// of hero::giveArtifact.
//
// On the test maps the image runs game::newMap itself in fragments: a thunk with newMap's own prologue jumps to a
// fragment's first instruction, and the instruction after the fragment is patched to newMap's epilogue for the call.
// Between our fragments the image runs the steps ported elsewhere (processRandomObjects ... createTownHeroes,
// setWeeklyRecruits, validateVictoryLossConditions) on its own — without randomizeEvents and processOnMapHeroes (see
// NoCalls) and with RefreshMapItemAppearance as a no-op; before each fragment our side takes the image's state
// (players, heroes, cells, quests, ...) and both RNGs are seeded alike, then both sides run the fragment and
// everything it writes is compared. Synthetic tests cover the branches the maps do not reach (random heroes and
// artifacts, random cells with monsters, heroes and boats, random rumour states with the image's own getCategoryStats
// as the stats callback, random quests of every type).
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "difftest/coverage.h"
#include "difftest/e2e_stand.h"
#include "difftest/h3m_load_stand.h"
#include "difftest/h3m_objects_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/throw_catch.h"
#include "difftest/rng_trace.h"
#include "h3/game/database.h"
#include "h3/game/hero_state.h"
#include "h3/game/victory.h"
#include "h3/map/newmap_tail.h"
#include "h3/map/quest_texts.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::map;
using h3::game::HeroArtifact;
using h3::game::HeroState;
using h3mtest::At;
using h3mtest::I32At;
using h3mtest::Ptr;
using h3mtest::U32At;
using h3mtest::VcStr;


namespace {

namespace nt {
constexpr ref::Addr kNewMap = {0x4bfb30, 0x4bfc30};        // thiscall game::newMap(file, heroes, campaign, mapKind)
// Fragment boundaries: offsets in newMap (the same in both builds).
constexpr uint32_t kAfterLoad = 0x14e;   // the players loop after loadMap
constexpr uint32_t kSteps = 0x177;       // clearEventRecords ... createTownHeroes (ported elsewhere)
constexpr uint32_t kQuests = 0x1e2;      // the quest loop
constexpr uint32_t kDead = 0x20a;        // isDead, the week, the tavern heroes
constexpr uint32_t kRecruits = 0x2aa;    // setWeeklyRecruits, validateVictoryLossConditions(true)
constexpr uint32_t kCampaign14 = 0x2ce;  // campaign 14's hero 45
constexpr uint32_t kBonuses = 0x31e;     // the starting bonus loop
constexpr uint32_t kEnd = 0x5c4;         // giveCrossoverArtifacts ... the merchant, to the end
constexpr uint32_t kFunctionEnd = 0x683;   // after RET 0x10
constexpr ref::Addr kNewMapFlag = {0x698450, 0x697470};
constexpr ref::Addr kRefresh = {0x4c9650, 0x4c9750};       // thiscall H3Main::RefreshMapItemAppearrance(cell)
constexpr ref::Addr kAdvManager = {0x6992b8, 0x6982e0};
constexpr ref::Addr kLobbyHeroes = {0x69fb80, 0x69eb9c};
constexpr ref::Addr kLobbyBonus = {0x69fc54, 0x69ec70};     // i32[8]
constexpr ref::Addr kActivePlayer = {0x69ccfc, 0x69bd20};   // playerData*
constexpr ref::Addr kCurrentPlayer = {0x69ccf4, 0x69bd18};  // i32
constexpr ref::Addr kCampaignFlag = {0x69779c, 0x6967bc};
constexpr ref::Addr kGeneralText = {0x6a5dc4, 0x6a4ddc};    // genrltxt resource: lines at +0x20
constexpr ref::Addr kCannedTexts = {0x696dec, 0x695e0c};    // char*[256]
constexpr ref::Addr kDirections = {0x6a5cb0, 0x6a4cc8};     // char*[9]
constexpr ref::Addr kTerrainTexts = {0x6a5d8c, 0x6a4da4};   // char*[10]
constexpr ref::Addr kPlayerColors = {0x6a7e60, 0x6a6e78};   // char*[8]
constexpr ref::Addr kResourceNames = {0x6a5ecc, 0x6a4ee4};  // char*[8]
constexpr ref::Addr kPrimaryNames = {0x6a53f8, 0x6a4410};   // char*[4]
// The image's functions.
constexpr ref::Addr kSetupAdjacent = {0x4ca0d0, 0x4ca1d0};  // thiscall game::setupAdjacentMons()
constexpr ref::Addr kFindAdjacent = {0x41a3c0, 0x41a4f0};   // thiscall advManager::findAdjacentMonster(pos, &out, ignore)
constexpr ref::Addr kCanned = {0x4ccbe0, 0x4ccce0};         // thiscall game::setCannedRumour()
constexpr ref::Addr kMapRumour = {0x4ccc70, 0x4ccd70};      // thiscall game::setMapRumour()
constexpr ref::Addr kSpecial = {0x4cce30, 0x4ccf30};        // thiscall game::setSpecialRumour()
constexpr ref::Addr kCategoryStats = {0x5df270, 0x5df650};  // fastcall getCategoryStats(cat, i32* values, i8* order)
constexpr ref::Addr kRandomArtifact = {0x4c9190, 0x4c9290}; // thiscall H3Main::GetRandomArtifactOfLevel(level)
constexpr ref::Addr kRemoveArtifact = {0x4e2e40, 0x4e2b40}; // thiscall hero::removeArtifact(slot)
constexpr ref::Addr kGiveArtifact = {0x4e32e0, 0x4e2fe0};   // thiscall hero::giveArtifact(art*, bool, bool) -> u8
constexpr ref::Addr kCreateQuest = {0x573610, 0x573290};    // createQuest(type, seerHut) -> type_quest*
constexpr ref::Addr kQuestVtables = {0x641798, 0x640770};
constexpr ref::Addr kStrAssign = {0x404180, 0x404140};      // thiscall H3String::Assign(const char*, size_t)
constexpr ref::Addr kNew = {0x617492, 0x616532};
constexpr ref::Addr kInitCreatures = {0x47abc0, 0x47b240};
constexpr ref::Addr kInitHeroes = {0x4e6850, 0x4e6530};
constexpr ref::Addr kInitClasses = {0x4e69d0, 0x4e66b0};
constexpr ref::Addr kInitSpecs = {0x4d7410, 0x4d7120};
constexpr ref::Addr kInitBallistics = {0x4d74b0, 0x4d71c0};
constexpr ref::Addr kInitTexts[] = {{0x5b9680, 0x5b9760}, {0x5b96e0, 0x5b97c0}, {0x5b9730, 0x5b9810},
                                    {0x5ba030, 0x5ba110}, {0x4b8110, 0x4b8220}};
// processOnMapTowns needs the town tables and the name pools (as Diff_TownState_OnMapTowns sets them up).
constexpr ref::Addr kGameData = {0x4eb810, 0x4eb4f0};        // fastcall initializeGameData()
constexpr ref::Addr kTownNames = {0x5b9970, 0x5b9a50};       // fastcall initializeTownNameText() -> u8
constexpr ref::Addr kBuildingCosts = {0x5c18c0, 0x5c1ca0};   // fastcall town::initializeBuildingCostsTables() -> u8
constexpr ref::Addr kNameCtor = {0x50c8d0, 0x50c5a0};        // thiscall H3IndexVector::H3IndexVector(min, max)
constexpr ref::Addr kNamePools = {0x6971f0, 0x696210};       // H3IndexVector[9]
constexpr ref::Addr kNameTable = {0x6a60b0, 0x6a50c8};       // char*[144]
constexpr ref::Addr kNameTablePtr = {0x6a7df4, 0x6a6e0c};    // H3TextTable* (townname.txt)
const char* const kTextFiles[] = {"restypes.txt", "plcolors.txt", "priskill.txt", "Arraytxt.txt", "randtvrn.txt"};
// Exe data.
constexpr ref::Addr kResHuman = {0x678170, 0x677190}, kResComputer = {0x6781fc, 0x67721c}, kResTutorial = {0x6779c8, 0x6769e8};
constexpr ref::Addr kStrCountName = {0x6778a4, 0x6768c4}, kStrSkillValue = {0x683270, 0x682278};
constexpr ref::Addr kStrSeparator = {0x66032c, 0x65f35c}, kStrUnderground = {0x683278, 0x682280};
constexpr ref::Addr kStrPlayer = {0x677d30, 0x676d50};
constexpr ref::Addr kThird = {0x63e6a8, 0x63d688}, kTwoThirds = {0x63e6a0, 0x63d680};
// Game object fields.
constexpr uint32_t kPlayersOff = 0x20ad0, kPlayerSize = 0x168, kHeroes = 0x21620, kHeroOwner = 0x4df18;
constexpr uint32_t kIsDead = 0x1f636, kDate = 0x1f63e, kPlayerCountByte = 0x1f634, kMerchant = 0x1f664, kGrail = 0x1f690;
constexpr uint32_t kTutorial = 0x1f69d, kHandicap = 0x1f6a8, kTownType = 0x1f6b0, kDifficulty = 0x1f6d8;
constexpr uint32_t kStartingHero = 0x1f844, kBonus = 0x1f864, kMapSize = 0x1f884, kVictoryType = 0x1f89c;
constexpr uint32_t kRandomArts = 0x4e224, kAllowedArts = 0x4e2b4, kBoats = 0x4e3b8, kRumourText = 0x4e419;
constexpr uint32_t kCannedUsed = 0x4e546, kRumours = 0x4e648, kMonsterIds = 0x4e7bc, kMapKind = 0x1f698;
constexpr uint32_t kCampaignMapIndex = 0x1f45a, kBigCampaignIndex = 0x1f45c, kFullMap = 0x1fb70, kQuestList = 0xB0;
}  // namespace nt

bool Eng() { return ref::CurrentBuild() != ref::Build::Rus; }
void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
void Put16(uint8_t* p, uint16_t v) { std::memcpy(p, &v, 2); }
int16_t I16At(const uint8_t* p) { return int16_t(p[0] | p[1] << 8); }

// Saves a global of the image and puts it back at the end of the scope.
template <class T>
struct Saved {
    T* p;
    T v;
    explicit Saved(ref::Addr a) : p(At<T>(a)), v(*p) {}
    ~Saved() { *p = v; }
};

// --- running newMap in fragments ---

// The call of a fragment under SEH: some maps make the image's own steps (ported elsewhere) fault — e.g. randomizeEvents
// on a cell with data −1 (Diff_H3m_NewMapRandom does not reproduce those maps either). false: an exception; the map is
// then skipped.
bool GuardedCall(uint32_t code, void* g, void* heroes, uint32_t campaign) {
    __try {
        ref::CallThis<void>(code, g, static_cast<void*>(nullptr), heroes, campaign, -1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

class NewMapRunner {
public:
    NewMapRunner() {
        code_ = static_cast<uint8_t*>(VirtualAlloc(nullptr, 64, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    }
    ~NewMapRunner() {
        if (code_) VirtualFree(code_, 0, MEM_RELEASE);
    }
    NewMapRunner(const NewMapRunner&) = delete;
    NewMapRunner& operator=(const NewMapRunner&) = delete;

    // Runs newMap's instructions [from, to) on g: newMap's prologue (EBP frame, EBX = g), EDI = edi, the arguments
    // (file NULL, the lobby heroes, campaign, mapKind −1). to = kFunctionEnd runs to newMap's own epilogue.
    // false: the image faulted.
    bool Run(uint8_t* g, uint32_t from, uint32_t to, uint32_t edi = 0, uint32_t campaign = 0) {
        const uint32_t base = nt::kNewMap;
        static const uint8_t kPrologue[] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x20, 0x53, 0x8B, 0xD9, 0x56, 0x57};
        uint8_t* p = code_;
        std::memcpy(p, kPrologue, sizeof kPrologue);
        p += sizeof kPrologue;
        *p++ = 0xBF;  // MOV EDI, imm32
        Put32(p, edi);
        p += 4;
        *p++ = 0xB8;  // MOV EAX, imm32
        Put32(p, base + from);
        p += 4;
        *p++ = 0xFF;  // JMP EAX
        *p++ = 0xE0;
        static const uint8_t kReturn[9] = {0x5F, 0x5E, 0x5B, 0x8B, 0xE5, 0x5D, 0xC2, 0x10, 0x00};
        uint8_t saved[9];
        uint8_t* site = to == nt::kFunctionEnd ? nullptr : At<uint8_t>(base + to);
        if (site) {
            std::memcpy(saved, site, 9);
            std::memcpy(site, kReturn, 9);
        }
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
        Saved<int32_t> flag(nt::kNewMapFlag);
        *flag.p = 1;
        const bool ok = GuardedCall(uint32_t(uintptr_t(code_)), g, At<int32_t>(nt::kLobbyHeroes), campaign);
        if (site) std::memcpy(site, saved, 9);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
        return ok;
    }
    bool Ok() const { return code_ != nullptr; }

private:
    uint8_t* code_ = nullptr;
};

// H3Main::RefreshMapItemAppearrance (the cell's drawing after processRandomObjects/processOnMapTowns change an
// object) becomes RET 4 for the scope: the drawing state is not what these steps read.
struct NoRefresh {
    uint8_t saved[3];
    NoRefresh() {
        uint8_t* p = At<uint8_t>(nt::kRefresh);
        std::memcpy(saved, p, 3);
        static const uint8_t kRet4[3] = {0xC2, 0x04, 0x00};
        std::memcpy(p, kRet4, 3);
    }
    ~NoRefresh() { std::memcpy(At<uint8_t>(nt::kRefresh), saved, 3); }
};

// The library (NewfullMap+0xDC: 232 VC6 vectors of CObjectType, 0x44 each) after newMap's steps: they append templates
// to it, which the next map's loadMap would see, and on some maps the image's processOnMapHeroes writes zeros over
// headers of it (an out-of-bounds write of the original: "-AbSoLuTe WaR-.h3m" clears types 202..207). The headers are
// put back at the end of the scope: a vector still at its old buffer (or zeroed) gets its old header, one the image
// reallocated keeps its new buffer with the old count.
class KeepLibrary {
public:
    explicit KeepLibrary(uint8_t* fm) : lib_(fm + 0xDC), saved_(lib_, lib_ + 232 * 16) {}
    ~KeepLibrary() {
        for (size_t t = 0; t < 232; ++t) {
            uint8_t* v = lib_ + 16 * t;
            const uint8_t* old = saved_.data() + 16 * t;
            const uint32_t begin = U32At(v + 4), oldBegin = U32At(old + 4);
            if (begin == oldBegin || begin == 0)
                std::memcpy(v, old, 16);
            else
                Put32(v + 8, begin + (U32At(old + 8) - oldBegin));
        }
    }
    KeepLibrary(const KeepLibrary&) = delete;
    KeepLibrary& operator=(const KeepLibrary&) = delete;

private:
    uint8_t* lib_;
    std::vector<uint8_t> saved_;
};

// Two calls of newMap become NOPs for the scope (CALL rel32, both thiscall without arguments): game::randomizeEvents
// (0x4bfcbe) — on some maps the image ends the process there (Diff_H3m_NewMapRandom does not reproduce those maps) —
// and game::processOnMapHeroes (0x4bfcf7) — on some maps it writes past its arrays (zeros over the library headers of
// NewfullMap, "-AbSoLuTe WaR-.h3m") and later loads fail or crash. What they set up (mines, dwellings, banks, the
// gate lists; the map's own heroes) is input data for the code here: its players then have only the town heroes.
struct NoCalls {
    static constexpr uint32_t kCalls[2] = {0x18e, 0x1c7};
    uint8_t saved[2][5];
    bool calls = true;
    NoCalls() {
        for (int k = 0; k < 2; ++k) {
            uint8_t* p = At<uint8_t>(nt::kNewMap) + kCalls[k];
            calls = calls && cov::Byte(uint32_t(uintptr_t(p))) == 0xE8;
            std::memcpy(saved[k], p, 5);
            std::memset(p, 0x90, 5);
        }
    }
    ~NoCalls() {
        for (int k = 0; k < 2; ++k) std::memcpy(At<uint8_t>(nt::kNewMap) + kCalls[k], saved[k], 5);
    }
    bool Ok() const { return calls; }
};

// The first bytes of each fragment boundary (both builds), to be sure the offsets are newMap's instructions.
bool BoundariesMatch() {
    struct B {
        uint32_t off;
        uint8_t b0, b1;
    };
    static const B kB[] = {{nt::kAfterLoad, 0x8D, 0xBB}, {nt::kSteps, 0x8B, 0xCB},  {nt::kQuests, 0x33, 0xF6},
                           {nt::kDead, 0x8D, 0x93},      {nt::kRecruits, 0x33, 0xF6}, {nt::kCampaign14, 0xA0, 0},
                           {nt::kBonuses, 0xB8, 0},      {nt::kEnd, 0x8B, 0x4D}};
    uint8_t f[0x2000];
    cov::ReadCode(uint32_t(nt::kNewMap), f, sizeof f);
    for (const B& b : kB)
        if (f[b.off] != b.b0 || (b.b1 && f[b.off + 1] != b.b1)) {
            std::printf("  boundary %x: %02x %02x\n", b.off, f[b.off], f[b.off + 1]);
            return false;
        }
    return f[nt::kFunctionEnd - 1] == 0x00 && f[nt::kFunctionEnd - 3] == 0xC2;  // RET 0x10
}

// --- the image's state ---

uint8_t* PlayerAt(uint8_t* g, int p) { return g + nt::kPlayersOff + nt::kPlayerSize * size_t(p); }

NewMapPlayers ReadPlayers(uint8_t* g) {
    NewMapPlayers ps;
    for (int p = 0; p < kPlayerCount; ++p) {
        const uint8_t* e = PlayerAt(g, p);
        PlayerState& o = ps[size_t(p)];
        o.owner = int8_t(e[0]);
        o.heroCount = int8_t(e[1]);
        o.currentHero = I32At(e + 4);
        for (int k = 0; k < 8; ++k) o.heroes[size_t(k)] = I32At(e + 8 + 4 * k);
        o.tavernHeroes = {I32At(e + 0x28), I32At(e + 0x2c)};
        o.aiType = I32At(e + 0x34);
        o.townCount = int8_t(e[0x3e]);
        o.currentTown = int8_t(e[0x3f]);
        for (int k = 0; k < 7; ++k) o.resources[size_t(k)] = I32At(e + 0x9c + 4 * k);
        std::memcpy(o.name.data(), e + 0xcc, kPlayerNameSize);
        o.human = e[0xe2];
        o.combinations = U32At(e + 0xe8);
    }
    return ps;
}
void WritePlayers(uint8_t* g, const NewMapPlayers& ps) {
    for (int p = 0; p < kPlayerCount; ++p) {
        uint8_t* e = PlayerAt(g, p);
        const PlayerState& o = ps[size_t(p)];
        e[0] = uint8_t(o.owner);
        e[1] = uint8_t(o.heroCount);
        Put32(e + 4, uint32_t(o.currentHero));
        for (int k = 0; k < 8; ++k) Put32(e + 8 + 4 * k, uint32_t(o.heroes[size_t(k)]));
        Put32(e + 0x28, uint32_t(o.tavernHeroes[0]));
        Put32(e + 0x2c, uint32_t(o.tavernHeroes[1]));
        Put32(e + 0x34, uint32_t(o.aiType));
        e[0x3e] = uint8_t(o.townCount);
        e[0x3f] = uint8_t(o.currentTown);
        for (int k = 0; k < 7; ++k) Put32(e + 0x9c + 4 * k, uint32_t(o.resources[size_t(k)]));
        std::memcpy(e + 0xcc, o.name.data(), kPlayerNameSize);
        e[0xe2] = o.human;
        Put32(e + 0xe8, o.combinations);
    }
}
std::string ComparePlayers(uint8_t* g, const NewMapPlayers& ours) {
    const NewMapPlayers theirs = ReadPlayers(g);
    for (int p = 0; p < kPlayerCount; ++p) {
        const PlayerState& a = theirs[size_t(p)];
        const PlayerState& b = ours[size_t(p)];
        std::string w;
        if (a.owner != b.owner || a.heroCount != b.heroCount || a.currentHero != b.currentHero) w += " id/heroes";
        if (a.heroes != b.heroes) w += " hero list";
        if (a.tavernHeroes != b.tavernHeroes) w += " tavern";
        if (a.aiType != b.aiType) w += " aiType";
        if (a.townCount != b.townCount || a.currentTown != b.currentTown) w += " towns";
        if (a.resources != b.resources) w += " resources";
        if (a.name != b.name) w += " name";
        if (a.human != b.human) w += " human";
        if (a.combinations != b.combinations) w += " combinations";
        if (!w.empty()) return "player " + std::to_string(p) + ":" + w;
    }
    return {};
}

HeroState ReadHero(const uint8_t* e) {
    HeroState h;
    h3::game::HeroFromBytes(e, h);
    h.biography = VcStr(e + h3::game::kHeroBiographyOffset);
    return h;
}
std::vector<HeroState> ReadHeroes(uint8_t* g) {
    std::vector<HeroState> v;
    for (int i = 0; i < h3::game::kHeroCount; ++i) v.push_back(ReadHero(g + nt::kHeroes + h3::game::kHeroStateSize * size_t(i)));
    return v;
}
// Every field but the biography (setDefaultText and the bonuses do not touch it).
std::string DiffHero(const uint8_t* e, const HeroState& h) {
    uint8_t buf[h3::game::kHeroStateSize] = {};
    h3::game::HeroToBytes(h, buf);
    for (const h3::game::HeroField& f : h3::game::HeroFields())
        if (std::memcmp(e + f.offset, buf + f.offset, f.size) != 0) return f.name;
    return {};
}
std::string CompareHeroes(uint8_t* g, const std::vector<HeroState>& ours) {
    for (int i = 0; i < h3::game::kHeroCount; ++i) {
        const std::string d = DiffHero(g + nt::kHeroes + h3::game::kHeroStateSize * size_t(i), ours[size_t(i)]);
        if (!d.empty()) return "hero " + std::to_string(i) + " " + d;
    }
    return {};
}
void WriteHero(uint8_t* e, const HeroState& h) {
    uint8_t buf[h3::game::kHeroStateSize];
    std::memcpy(buf, e, sizeof buf);
    h3::game::HeroToBytes(h, buf);
    const uint32_t bio = h3::game::kHeroBiographyOffset;
    std::memcpy(e, buf, bio);
    std::memcpy(e + bio + 16, buf + bio + 16, h3::game::kHeroStateSize - bio - 16);
}

// Our map body from the image's NewfullMap: the cell fields the functions read, and the visibility words.
MapBody ReadBody(const uint8_t* fm) {
    MapBody m;
    m.size = I32At(fm + 0xD4);
    m.underground = fm[0xD8];
    const uint8_t* cells = Ptr(fm + 0xD0);
    const size_t n = size_t(m.size) * size_t(m.size) * (m.underground ? 2 : 1);
    m.cells.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* c = cells + i * 0x26;
        MapCell& o = m.cells[i];
        o.setup = U32At(c);
        o.terrain = c[4];
        o.flags = uint16_t(c[0xC] | c[0xD] << 8);
        o.objectType = I32At(c + 0x1E);
        o.objectSubtype = I16At(c + 0x22);
    }
    const uint8_t* vision = Ptr(At<const uint8_t>(h3mtest::a::kTileVision));
    m.tileVision.assign(vision, vision + 2 * n);
    return m;
}

std::vector<Boat> ReadBoats(uint8_t* g) {
    std::vector<Boat> v;
    const h3mtest::ImageVec bv = h3mtest::Vec(g + nt::kBoats, 0x28);
    for (size_t i = 0; i < bv.count; ++i) {
        const uint8_t* e = bv.At(i, 0x28);
        Boat b;
        b.obscuring = e[6];
        b.cellObjectType = I32At(e + 0xC);
        b.cellEntrance = e[0x10];
        b.cellSetup = U32At(e + 0x14);
        v.push_back(b);
    }
    return v;
}

std::vector<MonsterIdentifier> ReadMonsterIds(uint8_t* g) {
    std::vector<MonsterIdentifier> v;
    const h3mtest::ImageVec mv = h3mtest::Vec(g + nt::kMonsterIds, 8);
    for (size_t i = 0; i < mv.count; ++i) {
        const uint8_t* e = mv.At(i, 8);
        const uint32_t pos = U32At(e + 4);
        v.push_back(MonsterIdentifier{U32At(e), uint8_t(pos & 0x3ff), uint8_t((pos >> 16) & 0x3ff), uint8_t((pos >> 26) & 0xf)});
    }
    return v;
}

int QuestType(const uint8_t* q) { return int((U32At(q) - uint32_t(nt::kQuestVtables)) / 0x3C) + 1; }

Quest ReadQuest(const uint8_t* e) {
    Quest q;
    q.type = QuestType(e);
    q.seerHut = e[4];
    q.proposal = VcStr(e + 0x08);
    q.progress = VcStr(e + 0x18);
    q.completion = VcStr(e + 0x28);
    q.textVariant = I32At(e + 0x38);
    q.deadline = I32At(e + 0x3C);
    q.value = U32At(e + 0x40);
    std::memcpy(q.primary.data(), e + 0x40, 4);
    if (q.type == 5) {
        const h3mtest::ImageVec v = h3mtest::Vec(e + 0x40, 4);
        for (size_t k = 0; k < v.count; ++k) q.artifacts.push_back(I32At(v.At(k, 4)));
    }
    if (q.type == 6) {
        const h3mtest::ImageVec c = h3mtest::Vec(e + 0x40, 4), t = h3mtest::Vec(e + 0x50, 4);
        for (size_t k = 0; k < c.count; ++k) q.creatureCounts.push_back(I32At(c.At(k, 4)));
        for (size_t k = 0; k < t.count; ++k) q.creatureTypes.push_back(I32At(t.At(k, 4)));
    }
    if (q.type == 7)
        for (int k = 0; k < 7; ++k) q.resources[size_t(k)] = I32At(e + 0x40 + 4 * k);
    if (q.type == 3 || q.type == 4) q.target = U32At(e + 0x44);
    if (q.type == 4) q.monster = I32At(e + 0x48);
    return q;
}

// After setDefaultText: the texts, and +0x44/+0x48 of types 3 and 4 (a found monster's position: only the x, y, z
// bits; the others are the identifier list's stack bits).
std::string CompareQuest(const uint8_t* e, const Quest& q) {
    const Quest t = ReadQuest(e);
    if (t.proposal != q.proposal) return "proposal \"" + t.proposal + "\" / \"" + q.proposal + "\"";
    if (t.progress != q.progress) return "progress \"" + t.progress + "\" / \"" + q.progress + "\"";
    if (t.completion != q.completion) return "completion \"" + t.completion + "\" / \"" + q.completion + "\"";
    if (q.type == 3 && t.target != q.target) return "target hero";
    if (q.type == 4) {
        const bool found = (q.target & 0x200) == 0;  // x >= 0
        const uint32_t mask = found ? 0x3fff03ffu : ~0u;
        if ((t.target & mask) != (q.target & mask)) return "monster position";
        if (found && t.monster != q.monster) return "monster type";
    }
    return {};
}

std::vector<const uint8_t*> ImageQuests(uint8_t* g) {
    std::vector<const uint8_t*> v;
    const h3mtest::ImageVec qv = h3mtest::Vec(g + nt::kFullMap + nt::kQuestList, 4);
    for (size_t i = 0; i < qv.count; ++i) v.push_back(Ptr(qv.At(i, 4)));
    return v;
}

std::vector<Rumor> ReadRumours(uint8_t* g) {
    std::vector<Rumor> v;
    const h3mtest::ImageVec rv = h3mtest::Vec(g + nt::kRumours, 0x14);
    for (size_t i = 0; i < rv.count; ++i) v.push_back(Rumor{VcStr(rv.At(i, 0x14)), rv.At(i, 0x14)[0x10]});
    return v;
}

GrailState ReadGrail(uint8_t* g) {
    const uint8_t* e = g + nt::kGrail;
    GrailState s;
    s.x = I16At(e);
    s.y = I16At(e + 2);
    s.z = e[4];
    s.radius = e[5];
    s.present = e[6];
    return s;
}
GameDate ReadDate(uint8_t* g) {
    GameDate d;
    std::memcpy(&d, g + nt::kDate, 6);
    return d;
}

std::string ImageText(ref::Addr table, int i) {
    const char* p = reinterpret_cast<const char*>(Ptr(At<uint8_t>(table) + 4 * i));
    return p ? p : "";
}
std::string ImageGeneral(int line) {
    const uint8_t* res = Ptr(At<uint8_t>(nt::kGeneralText));
    const char* p = res ? reinterpret_cast<const char*>(Ptr(Ptr(res + 0x20) + 4 * line)) : nullptr;
    return p ? p : "";
}

// The stand: the map stand with the image's trait tables and texts, our database from the same files, the hero tables,
// a fake adventure manager whose map is the stand's NewfullMap.
struct TailStand {
    h3mtest::MapStand st;
    h3::res::ExeImage exe;
    h3::game::GameDatabase db;
    h3::game::HeroConstants constants;
    std::unique_ptr<h3mtest::LoadMapStand> ls;
    std::vector<uint8_t> adv;
    uint32_t savedAdv = 0;
    QuestTexts questTexts;
    std::vector<std::string> canned, general;
    std::array<std::string, 10> terrains;
    bool ok = false;

    TailStand() : st(test::OriginalDir()), adv(0x400, 0) {
        if (!st.Ready()) return;
        ls = std::make_unique<h3mtest::LoadMapStand>(st);
        if (!ls->Ready()) return;
        if (!exe.Open(ref::ExePath())) return;
        const h3::game::ExeLayout layout = ref::ExeFor<h3::game::ExeLayout>();
        if (!h3::game::LoadEarlySetupData(st.rc, exe, layout, db, false)) return;
        if (!h3::game::LoadHeroConstants(exe, ref::ExeFor<h3::game::HeroExeData>(), constants))
            return;
        for (ref::Addr init : {nt::kInitCreatures, nt::kInitHeroes, nt::kInitClasses, nt::kInitSpecs, nt::kInitBallistics})
            if (ref::CallFast<uint8_t>(init) != 1) return;
        for (ref::Addr init : nt::kInitTexts)
            if (ref::CallFast<uint8_t>(init) != 1) return;
        if (ref::CallFast<uint8_t>(nt::kBuildingCosts) != 1) return;
        ref::CallFast<void>(nt::kGameData);
        if (ref::CallFast<uint8_t>(nt::kTownNames) != 1) return;
        for (int k = 0; k < 9; ++k) {
            uint8_t* v = At<uint8_t>(nt::kNamePools) + 0x18 * k;
            if (U32At(v + 0xc) == 0) ref::CallThis<void*>(nt::kNameCtor, static_cast<void*>(v), 0, 15);
        }
        uint32_t* slot = At<uint32_t>(nt::kAdvManager);
        savedAdv = *slot;
        *slot = uint32_t(uintptr_t(adv.data()));
        Put32(adv.data() + 0x5c, uint32_t(uintptr_t(ls->fm)));
        // Our texts from our loaders.
        using h3::game::TextFileId;
        const h3::game::GameTexts& t = db.texts;
        // genrltxt.txt keeps no line pointers: the lines of its resource.
        const h3::res::TextFileResource* gen = t.File(TextFileId::General).res;
        if (!gen) return;
        for (size_t i = 0; i < gen->text.Count(); ++i) general.push_back(gen->text.Line(i));
        for (const char* l : t.File(TextFileId::RandomTavern).lines) canned.push_back(l ? l : "");
        questTexts.seerHut = &ls->texts.seerHut;
        questTexts.general = general;
        for (int k = 0; k < 4; ++k) questTexts.primarySkills[size_t(k)] = t.File(TextFileId::PrimaryStatNames).lines[size_t(k)];
        for (int k = 0; k < 7; ++k) questTexts.resources[size_t(k)] = t.File(TextFileId::ResourceNames).lines[size_t(k)];
        for (int k = 0; k < 8; ++k) questTexts.playerColors[size_t(k)] = t.File(TextFileId::PlayerColors).lines[size_t(k)];
        const std::vector<const char*>& arr = t.File(TextFileId::ArrayText).lines;
        size_t at = 0;
        for (int b = 0; b < 11; ++b) at += size_t(h3::game::kArrayTextBlocks[b].count);
        for (int k = 0; k < 9; ++k) questTexts.directions[size_t(k)] = arr[at + size_t(k)];
        at += 9;
        for (int k = 0; k < 10; ++k) terrains[size_t(k)] = arr[at + size_t(k)];
        ok = true;
    }
    ~TailStand() {
        if (savedAdv || ok) *At<uint32_t>(nt::kAdvManager) = savedAdv;
        ls.reset();
        h3mtest::PurgeRefCache("HeroSpec.txt");
        for (const char* f : nt::kTextFiles) h3mtest::PurgeRefCache(f);
        h3mtest::PurgeRefCache("townname.txt");
        std::memset(At<void>(nt::kNameTable), 0, 144 * 4);
        *At<uint32_t>(nt::kNameTablePtr) = 0;
    }
    uint8_t* g() const { return ls->g; }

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
    h3::game::HeroWorld World(int32_t mapKind) const {
        h3::game::HeroWorld w;
        w.rus = !Eng();
        w.mapKind = mapKind;
        return w;
    }
};

bool SameRng(h3::Random& rng) { return rngtrace::SameRng(h3mtest::o::kRand, rng); }
void Seed(h3::Random& rng, uint32_t seed) {
    ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
    rng.Seed(seed);
}

QuestTextContext QuestContext(const TailStand& s, const std::vector<HeroState>& heroes,
                              const std::vector<MonsterIdentifier>& ids, const MapBody& body) {
    QuestTextContext c;
    c.texts = &s.questTexts;
    c.heroes = &heroes;
    c.artifacts = &s.db.artifacts;
    c.creatures = &s.db.creatures;
    c.monsterIds = &ids;
    c.body = &body;
    c.mapWidth = At<int32_t>(h3mtest::a::kMapSize)[0];
    c.mapHeight = At<int32_t>(h3mtest::a::kMapSize)[1];
    return c;
}

}  // namespace

// The constants: the starting resource tables, the exe strings, the direction thresholds, the newMap boundaries.
TEST(Diff_NewMapTail_Constants) {
    h3mtest::MapStand st(test::OriginalDir());
    if (!st.Ready()) SKIP("no game data");
    CHECK(std::memcmp(At<void>(nt::kResHuman), kStartingResourcesHuman, sizeof kStartingResourcesHuman) == 0);
    CHECK(std::memcmp(At<void>(nt::kResComputer), kStartingResourcesComputer, sizeof kStartingResourcesComputer) == 0);
    CHECK(std::memcmp(At<void>(nt::kResTutorial), kStartingResourcesTutorial, sizeof kStartingResourcesTutorial) == 0);
    CHECK(std::strcmp(At<char>(nt::kStrCountName), kTextCountName) == 0);
    CHECK(std::strcmp(At<char>(nt::kStrSkillValue), kTextSkillValue) == 0);
    CHECK(std::strcmp(At<char>(nt::kStrSeparator), kTextListSeparator) == 0);
    CHECK(std::strcmp(At<char>(nt::kStrUnderground), kTextUnderground) == 0);
    CHECK(std::strcmp(At<char>(nt::kStrPlayer), Eng() ? kHumanPlayerNameEng : kHumanPlayerNameRus) == 0);
    CHECK(*At<double>(nt::kThird) == 0.33);
    CHECK(*At<double>(nt::kTwoThirds) == 0.66);
    CHECK(BoundariesMatch());
    // The handicap factors are immediates of the bonus loop (MOV [EBP-0x10], lo; MOV [EBP-0xc], hi; twice).
    const uint8_t* f = At<uint8_t>(nt::kNewMap);
    uint32_t w[4];
    std::memcpy(&w[0], f + 0x56a, 4);
    std::memcpy(&w[1], f + 0x571, 4);
    std::memcpy(&w[2], f + 0x57a, 4);
    std::memcpy(&w[3], f + 0x581, 4);
    double f1, f2;
    std::memcpy(&f1, w, 8);
    std::memcpy(&f2, w + 2, 8);
    CHECK(f1 == kHandicapFactor1);
    CHECK(f2 == kHandicapFactor2);
}

// newMap's own code and callees on the test maps, fragment by fragment (see the file comment).
TEST(Diff_NewMapTail_UserMaps) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    TailStand s;
    if (!s.ok) SKIP("no game data");
    NewMapRunner run;
    CHECK(run.Ok());
    if (!BoundariesMatch()) {
        test::Fail(__FILE__, __LINE__, "newMap's fragment boundaries");
        return;
    }
    h3mtest::LoadMapStand& ls = *s.ls;
    uint8_t* g = ls.g;
    const h3::game::HeroTables tables = s.Tables();
    // Our tables equal the image's for what the functions read.
    const uint8_t* artTable = Ptr(At<uint8_t>(h3mtest::a::kArtifactsPtr));
    for (int i = 0; i < 144; ++i) {
        const uint8_t* e = artTable + 0x20 * i;
        const h3::game::ArtifactInfo& a = s.db.artifacts[size_t(i)];
        if (I32At(e + 8) != a.position || I32At(e + 0xc) != a.artClass || I32At(e + 0x14) != a.comboIndex ||
            I32At(e + 0x18) != a.partOfCombo || e[0x1c] != a.disabled || e[0x1d] != a.grantsSpells)
            test::Fail(__FILE__, __LINE__, "artifact table " + std::to_string(i));
    }
    const uint8_t* settings = Ptr(At<const uint8_t>(h3mtest::t::kObjSettings));
    for (int i = 0; i < h3::game::kObjectTypeCount; ++i)
        if (settings[0x10 * i + 1] != s.db.objectTypes[size_t(i)].exitTop) test::Fail(__FILE__, __LINE__, "exitTop");
    for (int k = 0; k < 9; ++k) CHECK(ImageText(nt::kDirections, k) == s.questTexts.directions[size_t(k)]);
    for (int k = 0; k < 10; ++k) CHECK(ImageText(nt::kTerrainTexts, k) == s.terrains[size_t(k)]);
    for (int k = 0; k < 8; ++k) CHECK(ImageText(nt::kPlayerColors, k) == s.questTexts.playerColors[size_t(k)]);
    for (int k = 0; k < 7; ++k) CHECK(ImageText(nt::kResourceNames, k) == s.questTexts.resources[size_t(k)]);
    for (int k = 0; k < 4; ++k) CHECK(ImageText(nt::kPrimaryNames, k) == s.questTexts.primarySkills[size_t(k)]);
    for (int k = 0; k < 256; ++k) CHECK(ImageText(nt::kCannedTexts, k) == s.canned[size_t(k)]);
    for (int k : {142, 209, 210, 211, 212, 213, 264, 265, 469}) CHECK(ImageGeneral(k) == s.general[size_t(k)]);

    int bad = 0, loaded = 0, notLoaded = 0, notReproduced = 0, finished = 0, faulted = 0;
    std::array<int, 10> questTypes{};
    int questsTexted = 0, released = 0, dead = 0, bonusArtifacts = 0, bonusGold = 0, bonusResources = 0, flagged = 0;
    int cannedRumours = 0, mapRumours = 0, specialRumours = 0;
    auto fail = [&](const std::string& map, const std::string& what, const std::string& d) {
        if (!d.empty() && bad++ < 10) test::Fail(__FILE__, __LINE__, map + ": " + what + ": " + d);
        return !d.empty();
    };
    std::mt19937 r(77);
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        std::string diff;
        if (ls.Load(gz.Data(), mi, uint32_t(mi * 7717 + 11), &diff) != h3mtest::LoadMapStand::Result::Same) {
            ++notLoaded;
            continue;
        }
        ++loaded;
        KeepLibrary keepLibrary(ls.fm);
        // What the lobby and initNewGame leave: human flags, names, difficulty.
        for (int p = 0; p < kPlayerCount; ++p) {
            uint8_t* e = PlayerAt(g, p);
            e[0xe2] = uint8_t((mi + size_t(p)) % 3 == 0);
            std::memset(e + 0xcc, 0, kPlayerNameSize);
            const size_t v = (mi + size_t(p)) % 4;
            const std::string human = Eng() ? kHumanPlayerNameEng : kHumanPlayerNameRus;
            const std::string nm = v == 0 ? human : v == 1 ? s.general[469] : v == 2 ? (Eng() ? "pLaYeR" : human + "x") : "Somebody";
            std::memcpy(e + 0xcc, nm.c_str(), std::min(nm.size(), kPlayerNameSize - 1));
        }
        g[nt::kDifficulty] = uint8_t(mi % 5);
        g[nt::kTutorial] = 0;
        std::memset(g + nt::kHandicap, 0, 8);
        std::memset(g + nt::kCannedUsed, 0, kCannedRumours);
        Put16(g + nt::kDate, 0);
        Put16(g + nt::kDate + 4, 0);

        // 1. The players after loadMap.
        NewMapPlayers players = ReadPlayers(g);
        ResetPlayers(players);
        run.Run(g, nt::kAfterLoad, nt::kSteps);
        if (fail(name, "after loadMap", ComparePlayers(g, players))) continue;

        // The steps ported elsewhere, on the image.
        bool stepsRan;
        {
            NoRefresh noRefresh;
            NoCalls noCalls;
            stepsRan = noCalls.Ok() && run.Run(g, nt::kSteps, nt::kQuests);
        }
        if (!stepsRan) {
            ++faulted;
            std::printf("  the image's own steps fault: %s\n", name.c_str());
            continue;
        }

        // Without processOnMapHeroes the map's hero cells (34) keep the data the map gave them; those that name no
        // hero (−1) would be a NULL hero for cellIsTrigger: they become empty cells (type 0) on the image, so both sides
        // see the same plausible map.
        {
            uint8_t* cells = const_cast<uint8_t*>(Ptr(ls.fm + 0xD0));
            const size_t n = size_t(I32At(ls.fm + 0xD4)) * size_t(I32At(ls.fm + 0xD4)) * (ls.fm[0xD8] ? 2 : 1);
            for (size_t i = 0; i < n; ++i) {
                uint8_t* c = cells + i * 0x26;
                if (I32At(c + 0x1E) == 34 && U32At(c) >= uint32_t(h3::game::kHeroCount)) Put32(c + 0x1E, 0);
            }
        }

        // 2. The quests' default texts.
        std::vector<HeroState> heroes = ReadHeroes(g);
        const std::vector<MonsterIdentifier> ids = ReadMonsterIds(g);
        MapBody body = ReadBody(ls.fm);
        const std::vector<const uint8_t*> iq = ImageQuests(g);
        std::vector<Quest> quests;
        for (const uint8_t* q : iq) quests.push_back(ReadQuest(q));
        const QuestTextContext qc = QuestContext(s, heroes, ids, body);
        if (SetQuestDefaultTexts(quests, qc) == kNotReproduced) {
            ++notReproduced;
            std::printf("  quests not reproduced: %s\n", name.c_str());
            continue;
        }
        run.Run(g, nt::kQuests, nt::kDead);
        std::string d;
        for (size_t i = 0; i < iq.size() && d.empty(); ++i) {
            d = CompareQuest(iq[i], quests[i]);
            if (!d.empty()) d = "quest " + std::to_string(i) + " (type " + std::to_string(quests[i].type) + "): " + d;
            ++questTypes[size_t(quests[i].type)];
            questsTexted += !quests[i].completion.empty();
        }
        if (fail(name, "quests", d)) continue;

        // 3. Dead players, the week, the tavern heroes.
        players = ReadPlayers(g);
        heroes = ReadHeroes(g);
        std::array<uint8_t, kPlayerCount> isDead;
        std::memcpy(isDead.data(), g + nt::kIsDead, 8);
        GameDate date = ReadDate(g);
        std::array<uint8_t, h3::game::kHeroCount> owner;
        std::memcpy(owner.data(), g + nt::kHeroOwner, owner.size());
        const NewMapPlayers before = players;
        if (ReleaseTavernHeroes(players, isDead, date, owner, heroes) == kNotReproduced) {
            ++notReproduced;
            continue;
        }
        run.Run(g, nt::kDead, nt::kRecruits, uint32_t(uintptr_t(g + 0x20b0e)));
        d = ComparePlayers(g, players);
        if (d.empty() && std::memcmp(isDead.data(), g + nt::kIsDead, 8) != 0) d = "isDead";
        if (d.empty() && std::memcmp(&date, g + nt::kDate, 6) != 0) d = "date";
        if (d.empty() && std::memcmp(owner.data(), g + nt::kHeroOwner, owner.size()) != 0) d = "heroOwner";
        if (fail(name, "tavern heroes", d)) continue;
        for (int p = 0; p < kPlayerCount; ++p) {
            dead += isDead[size_t(p)];
            for (int k = 0; k < 2; ++k)
                released += before[size_t(p)].tavernHeroes[size_t(k)] != players[size_t(p)].tavernHeroes[size_t(k)];
        }

        // setWeeklyRecruits and validateVictoryLossConditions(true) on the image.
        run.Run(g, nt::kRecruits, nt::kCampaign14);

        // 4. The starting bonuses, with the lobby's bonuses, handicaps and the tutorial varied.
        for (int p = 0; p < kPlayerCount; ++p) {
            At<int32_t>(nt::kLobbyBonus)[p] = int32_t(r() % 9 == 0 ? r() % 7 : r() % 4) - (r() % 13 == 0 ? 2 : 0);
            g[nt::kHandicap + size_t(p)] = uint8_t(r() % 4 == 0 ? r() % 3 : 0);
        }
        g[nt::kTutorial] = uint8_t(r() % 9 == 0);
        StartingBonusContext bc;
        players = ReadPlayers(g);
        heroes = ReadHeroes(g);
        std::array<uint8_t, kPlayerCount> bonus;
        std::memcpy(bonus.data(), g + nt::kBonus, 8);
        ArtifactFlags taken, allowed;
        std::memcpy(taken.data(), g + nt::kRandomArts, 144);
        std::memcpy(allowed.data(), g + nt::kAllowedArts, 144);
        MapHeader header = ls.ours.header;
        header.SetU8(0x30, g[nt::kVictoryType]);
        const h3::game::HeroWorld world = s.World(I32At(g + nt::kMapKind));
        bc.players = &players;
        bc.isDead = &isDead;
        bc.heroes = &heroes;
        bc.difficulty = int8_t(g[nt::kDifficulty]);
        bc.tutorial = g[nt::kTutorial] != 0;
        bc.campaign = *At<uint8_t>(nt::kCampaignFlag) != 0;
        for (int p = 0; p < kPlayerCount; ++p) {
            bc.lobbyBonus[size_t(p)] = At<int32_t>(nt::kLobbyBonus)[p];
            bc.startingHero[size_t(p)] = I32At(g + nt::kStartingHero + 4 * size_t(p));
            bc.townType[size_t(p)] = I32At(g + nt::kTownType + 4 * size_t(p));
            bc.handicap[size_t(p)] = int8_t(g[nt::kHandicap + size_t(p)]);
        }
        bc.bonus = &bonus;
        RandomObjectsContext random;
        random.artifacts = &s.db.artifacts;
        random.artifactBanned = &allowed;
        random.randomArtifacts = &taken;
        random.rng = &ls.rng;
        bc.random = &random;
        bc.give.tables = &tables;
        bc.give.world = &world;
        bc.give.players = &players;
        bc.give.header = &header;
        bc.give.isDead = &isDead;
        bc.give.activePlayerSet = *At<uint32_t>(nt::kActivePlayer) != 0;
        bc.give.currentPlayer = *At<int32_t>(nt::kCurrentPlayer);
        bc.give.bigCampaignIndex = I32At(g + nt::kBigCampaignIndex);
        bc.give.campaignMapIndex = int8_t(g[nt::kCampaignMapIndex]);
        // checkForArtifactWin on a game made of the step's parts (as newMap wires it).
        bc.give.checkArtifactWin = [&]() {
            NewMapGame ng;
            ng.map.header = header;
            ng.players = players;
            ng.heroes = heroes;
            ng.isDead = isDead;
            ng.bigCampaignIndex = bc.give.bigCampaignIndex;
            ng.campaignMapIndex = bc.give.campaignMapIndex;
            h3::adv::OwnershipContext own;
            own.tables = &tables;
            own.localPlayer = bc.give.currentPlayer;
            own.activePlayer = bc.give.activePlayerSet;
            h3::game::VictoryContext vc;
            vc.own = &own;
            const int won = h3::game::CheckForArtifactWin(ng, vc);
            header = ng.map.header;
            return won;
        };
        bc.rng = &ls.rng;
        const uint32_t seed = uint32_t(r());
        Seed(ls.rng, seed);
        if (GiveStartingBonuses(bc) == kNotReproduced) {
            ++notReproduced;
            std::printf("  bonuses not reproduced: %s\n", name.c_str());
            continue;
        }
        ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
        run.Run(g, nt::kBonuses, nt::kEnd);
        d = ComparePlayers(g, players);
        if (d.empty() && std::memcmp(bonus.data(), g + nt::kBonus, 8) != 0) d = "bonus bytes";
        if (d.empty()) d = CompareHeroes(g, heroes);
        if (d.empty() && std::memcmp(taken.data(), g + nt::kRandomArts, 144) != 0) d = "random artifacts";
        if (d.empty() && !SameRng(ls.rng)) d = "RNG state";
        if (fail(name, "starting bonuses", d)) continue;
        for (int p = 0; p < kPlayerCount; ++p) {
            if (isDead[size_t(p)] || bc.campaign) continue;
            bonusArtifacts += bonus[size_t(p)] == 0;
            bonusGold += bonus[size_t(p)] == 1;
            bonusResources += bonus[size_t(p)] == 2;
        }

        // 5. The end: setupAdjacentMons, the rumour, the merchant's artifacts.
        NewMapEndContext ec;
        body = ReadBody(ls.fm);
        heroes = ReadHeroes(g);
        const std::vector<Boat> boats = ReadBoats(g);
        players = ReadPlayers(g);
        std::vector<Rumor> rumours = ReadRumours(g);
        RumourState rs;
        const char* text = reinterpret_cast<const char*>(g + nt::kRumourText);
        rs.text.assign(text, strnlen(text, kRumourTextSize));
        std::memcpy(rs.cannedUsed.data(), g + nt::kCannedUsed, kCannedRumours);
        std::memcpy(taken.data(), g + nt::kRandomArts, 144);
        std::array<int32_t, 7> merchant{};
        ec.campaign = false;
        ec.adjacent.body = &body;
        ec.adjacent.mapWidth = At<int32_t>(h3mtest::a::kMapSize)[0];
        ec.adjacent.mapHeight = At<int32_t>(h3mtest::a::kMapSize)[1];
        ec.adjacent.heroes = &heroes;
        ec.adjacent.boats = &boats;
        ec.adjacent.types = &s.db.objectTypes;
        RumourContext& rc = ec.rumour;
        rc.state = &rs;
        rc.mapRumours = &rumours;
        rc.canned = &s.canned;
        rc.rng = &ls.rng;
        rc.date = ReadDate(g);
        rc.grail = ReadGrail(g);
        rc.mapSize = I32At(g + nt::kMapSize);
        rc.mapWidth = ec.adjacent.mapWidth;
        rc.mapHeight = ec.adjacent.mapHeight;
        rc.body = &body;
        rc.players = &players;
        std::memcpy(rc.isDead.data(), g + nt::kIsDead, 8);
        rc.playerCount = int8_t(g[nt::kPlayerCountByte]);
        rc.categoryStat = [](int32_t, int32_t) -> std::optional<int32_t> { return std::nullopt; };
        rc.general = &s.general;
        rc.humanPlayerName = Eng() ? kHumanPlayerNameEng : kHumanPlayerNameRus;
        rc.directions = s.questTexts.directions;
        rc.terrains = s.terrains;
        rc.playerColors = s.questTexts.playerColors;
        ec.random = &random;
        ec.merchant = &merchant;
        const uint32_t seed2 = uint32_t(r());
        Seed(ls.rng, seed2);
        if (NewMapEnd(ec) == kNotReproduced) {
            ++notReproduced;
            std::printf("  end not reproduced: %s\n", name.c_str());
            continue;
        }
        ref::CallCdecl<void>(h3mtest::o::kSrand, seed2);
        run.Run(g, nt::kEnd, nt::kFunctionEnd);
        const uint8_t* vision = Ptr(At<const uint8_t>(h3mtest::a::kTileVision));
        d.clear();
        if (std::memcmp(vision, body.tileVision.data(), body.tileVision.size()) != 0) d = "adjacent monster bits";
        if (d.empty() && std::string(text) != rs.text) d = "rumour \"" + std::string(text) + "\" / \"" + rs.text + "\"";
        if (d.empty() && std::memcmp(rs.cannedUsed.data(), g + nt::kCannedUsed, kCannedRumours) != 0) d = "canned flags";
        if (d.empty()) {
            const std::vector<Rumor> theirs = ReadRumours(g);
            for (size_t i = 0; i < theirs.size() && d.empty(); ++i)
                if (theirs[i].used != rumours[i].used) d = "map rumour flags";
        }
        if (d.empty()) d = ComparePlayers(g, players);
        if (d.empty() && std::memcmp(merchant.data(), g + nt::kMerchant, 28) != 0) d = "merchant";
        if (d.empty() && std::memcmp(taken.data(), g + nt::kRandomArts, 144) != 0) d = "random artifacts";
        if (d.empty() && !SameRng(ls.rng)) d = "RNG state";
        if (fail(name, "end", d)) continue;
        for (size_t i = 0; i < body.cells.size(); ++i) flagged += body.tileVision[2 * i + 1] & 1;
        if (std::find(s.canned.begin(), s.canned.end(), rs.text) != s.canned.end())
            ++cannedRumours;
        else if (std::any_of(rumours.begin(), rumours.end(), [&](const Rumor& x) { return x.text == rs.text; }))
            ++mapRumours;
        else
            ++specialRumours;
        ++finished;
    }
    std::printf("  %d maps loaded alike (%d not), %d through the end (%d not reproduced, %d where the image's own "
                "steps fault); quests by type 1..9:",
                loaded, notLoaded, finished, notReproduced, faulted);
    for (int t = 1; t <= 9; ++t) std::printf(" %d", questTypes[size_t(t)]);
    std::printf(" (%d with a completion text); %d dead players, %d tavern heroes released; bonuses: %d artifact, %d "
                "gold, %d resources; %d cells next to monsters; rumours: %d canned, %d map, %d special\n",
                questsTexted, dead, released, bonusArtifacts, bonusGold, bonusResources, flagged, cannedRumours,
                mapRumours, specialRumours);
    CHECK_EQ(bad, 0);
}

namespace {

// Points a VC6 vector of the image ({allocator, begin, end, capacity}) at our buffer (NULL when empty).
void PointVec(uint8_t* vec, const void* begin, size_t bytes) {
    const uint32_t b = bytes ? uint32_t(uintptr_t(begin)) : 0, e = bytes ? b + uint32_t(bytes) : 0;
    Put32(vec + 4, b);
    Put32(vec + 8, e);
    Put32(vec + 12, e);
}

// Saves bytes of the image and puts them back at the end of the scope.
class SavedBytes {
public:
    SavedBytes(void* p, size_t n) : p_(static_cast<uint8_t*>(p)), b_(p_, p_ + n) {}
    ~SavedBytes() { std::memcpy(p_, b_.data(), b_.size()); }
    SavedBytes(const SavedBytes&) = delete;
    SavedBytes& operator=(const SavedBytes&) = delete;

private:
    uint8_t* p_;
    std::vector<uint8_t> b_;
};

// The first user map both sides load alike (the cells, the quests' and monsters' state then come from it).
bool LoadFirstMap(TailStand& s, std::string* name) {
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(test::OriginalDir());
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        std::string diff;
        if (s.ls->Load(gz.Data(), mi, uint32_t(mi * 7717 + 11), &diff) == h3mtest::LoadMapStand::Result::Same) {
            *name = maps[mi].filename().string();
            return true;
        }
    }
    return false;
}

// A hero the artifact functions can work on: the image's record (as the game constructor made it) with random body
// artifacts (some combinations), blocked positions, primary skills, a backpack filled from the start, spells, owner.
HeroState RandomArtifactHero(std::mt19937& r, const HeroState& base) {
    HeroState h = base;
    for (int k = 0; k < h3::game::kArtifactSlotCount; ++k) {
        HeroArtifact& a = h.bodyArtifacts[k];
        a.id = r() % 3 == 0 ? -1 : int32_t(r() % h3::game::kArtifactCount);
        a.extra = a.id == 1 ? int32_t(r() % h3::game::kHeroSpellCount) : -1;
    }
    for (uint8_t& b : h.blockedSlots) b = uint8_t(r() % 6 == 0 ? 1 + r() % 3 : 0);
    for (int8_t& p : h.primarySkill) p = int8_t(r());
    const int n = r() % 20 == 0 ? h3::game::kBackpackSize : int(r() % 12);
    for (int k = 0; k < h3::game::kBackpackSize; ++k) {
        h.backpack[k].id = k < n ? int32_t(r() % h3::game::kArtifactCount) : -1;
        h.backpack[k].extra = h.backpack[k].id == 1 ? int32_t(r() % h3::game::kHeroSpellCount) : -1;
    }
    h.backpackCount = uint8_t(n);
    for (uint8_t& sp : h.learnedSpells) sp = uint8_t(r() % 5 == 0);
    static const int8_t kOwners[] = {-1, -1, 8, 100, -2};
    h.owner = r() % 3 ? int8_t(r() % 8) : kOwners[r() % 5];
    return h;
}

// One combination's parts but one in the body (equipped by GiveArtifact with no owner), the last part to give.
HeroState NearlyCombined(std::mt19937& r, const HeroState& base, const h3::game::HeroTables& t,
                         const h3::game::HeroWorld& w, HeroArtifact* last) {
    HeroState h = base;
    for (HeroArtifact& a : h.bodyArtifacts) a = HeroArtifact{};
    for (uint8_t& b : h.blockedSlots) b = 0;
    h.backpackCount = 0;
    for (HeroArtifact& a : h.backpack) a = HeroArtifact{};
    const h3::game::CombinationArtifact& c = h3::game::kCombinationArtifacts[r() % h3::game::kCombinationArtifactCount];
    std::vector<int32_t> parts;
    for (int a = 0; a < h3::game::kArtifactCount; ++a)
        if ((c.parts[a >> 5] >> (a & 31)) & 1) parts.push_back(a);
    const size_t skip = r() % parts.size();
    h.owner = -1;
    for (size_t k = 0; k < parts.size(); ++k)
        if (k != skip) h3::game::GiveArtifact(h, HeroArtifact{parts[k], -1}, t, w);
    *last = HeroArtifact{parts[skip], -1};
    h.owner = int8_t(r() % 8);
    return h;
}

// The assembly question of giveArtifact in the image: normalDialog's entry jumps here; the answer goes to the window
// manager's dialog return (0x7805 accepts).
uint8_t g_windowManager[0x100];
bool g_accept = false;
int g_imageAsked = 0;
void __fastcall AnswerDialog(const char*, int, int, int, int, int, int, int, int, int, int, int) {
    ++g_imageAsked;
    const uint32_t v = g_accept ? 0x7805u : 0x7806u;
    std::memcpy(g_windowManager + 0x38, &v, 4);
}
class DialogJump {
public:
    explicit DialogJump(ref::Addr func) : at_(At<uint8_t>(func)) {
        std::memcpy(saved_, at_, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&AnswerDialog) - (uintptr_t(at_) + 5));
        at_[0] = 0xE9;
        std::memcpy(at_ + 1, &rel, 4);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    ~DialogJump() {
        std::memcpy(at_, saved_, 5);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    DialogJump(const DialogJump&) = delete;
    DialogJump& operator=(const DialogJump&) = delete;

private:
    uint8_t* at_;
    uint8_t saved_[5] = {};
};

}  // namespace

// hero::removeArtifact and hero::giveArtifact(art, notify, checkWin) on random heroes with owners, combination bits,
// map kinds, victory types and active players; also the last part of a combination given to a hero wearing the rest
// (with notify: the AI's assembly, or the local player's question answered either way).
TEST(Diff_NewMapTail_HeroArtifacts) {
    TailStand s;
    if (!s.ok) SKIP("no game data");
    uint8_t* g = s.g();
    const h3::game::HeroTables tables = s.Tables();
    uint8_t* e = g + nt::kHeroes;  // hero 0's record
    SavedBytes sh(e, h3::game::kHeroStateSize), sp(g + nt::kPlayersOff, 8 * nt::kPlayerSize), sd(g + nt::kIsDead, 8),
        sv(g + nt::kVictoryType, 1), sk(g + nt::kMapKind, 4), sc(g + nt::kCampaignMapIndex, 1),
        sb(g + nt::kBigCampaignIndex, 4);
    Saved<uint32_t> active(nt::kActivePlayer);
    Saved<int32_t> current(nt::kCurrentPlayer);
    Saved<uint32_t> netMode(ref::Addr{0x698a40, 0}), localPos(ref::Addr{0x6995a4, 0}), wm(ref::Addr{0x6992d0, 0});
    *netMode.p = 0;  // not hot-seat: getLocalPlayerGamePos is g_netLocalGamePos
    *wm.p = uint32_t(uintptr_t(g_windowManager));
    DialogJump dialog(ref::Addr{0x4f6c00, 0});
    const HeroState base = ReadHero(e);
    std::mt19937 r(5150);
    int bad = 0, removes = 0, gives = 0, skipped = 0, bits = 0, combined = 0, asked = 0;
    static const int32_t kBig[] = {0, 0, 0, 7, 18, 3};
    for (int it = 0; it < test::Cases(30000); ++it) {
        const h3::game::HeroWorld world = s.World(int32_t(r() % 3));
        HeroArtifact art{int32_t(r() % h3::game::kArtifactCount), -1};
        if (art.id == 1) art.extra = int32_t(r() % h3::game::kHeroSpellCount);
        const bool nearly = it % 7 == 0;
        HeroState h = nearly ? NearlyCombined(r, base, tables, world, &art) : RandomArtifactHero(r, base);
        NewMapPlayers players = ReadPlayers(g);
        for (PlayerState& p : players) p.combinations = r() % 2 ? 0 : uint32_t(r()) & 0xfff;
        std::array<uint8_t, kPlayerCount> isDead{};
        for (uint8_t& d : isDead) d = uint8_t(r() % 3 == 0);
        MapHeader header;
        header.SetU8(0x30, uint8_t(r() % 3 == 0 ? 0 : r() % 2 ? 0xFF : r() % 12));
        const int32_t big = kBig[r() % 6];
        const int8_t map = int8_t(r() % 10);
        const bool activeSet = r() % 2;
        const int32_t cur = int32_t(r() % 8);
        WriteHero(e, h);
        WritePlayers(g, players);
        std::memcpy(g + nt::kIsDead, isDead.data(), 8);
        g[nt::kVictoryType] = header.U8(0x30);
        Put32(g + nt::kMapKind, uint32_t(world.mapKind));
        g[nt::kCampaignMapIndex] = uint8_t(map);
        Put32(g + nt::kBigCampaignIndex, uint32_t(big));
        *active.p = activeSet ? uint32_t(uintptr_t(PlayerAt(g, cur))) : 0;
        *current.p = cur;
        std::string d;
        if (!nearly && it % 2 == 0) {
            const int slot = int(r() % h3::game::kArtifactSlotCount);
            h3::map::RemoveArtifact(h, slot, tables);
            ref::CallThis<void>(nt::kRemoveArtifact, static_cast<void*>(e), slot);
            ++removes;
        } else {
            OwnedArtifactContext c;
            c.tables = &tables;
            c.world = &world;
            c.players = &players;
            c.header = &header;
            c.isDead = &isDead;
            c.activePlayerSet = activeSet;
            c.currentPlayer = cur;
            c.bigCampaignIndex = big;
            c.campaignMapIndex = map;
            const bool notify = r() % 2, checkWin = r() % 2;
            c.localPlayer = r() % 2 ? int32_t(h.owner) : int32_t(r() % 8);
            *localPos.p = uint32_t(c.localPlayer);
            g_accept = r() % 2;
            int ourAsked = 0;
            c.askAssembly = [&](int32_t) {
                ++ourAsked;
                return g_accept;
            };
            g_imageAsked = 0;
            const uint32_t before = h.owner >= 0 && h.owner < 8 ? players[size_t(h.owner)].combinations : 0;
            if (GiveArtifactToHero(h, art, notify, checkWin, c) == kNotReproduced) {
                ++skipped;
                continue;
            }
            uint32_t a[2] = {uint32_t(art.id), uint32_t(art.extra)};
            ref::CallThis<uint8_t>(nt::kGiveArtifact, static_cast<void*>(e), static_cast<void*>(a), uint32_t(notify),
                                   uint32_t(checkWin));
            d = ComparePlayers(g, players);
            if (d.empty() && ourAsked != g_imageAsked) d = "the assembly question";
            asked += ourAsked;
            ++gives;
            bits += h.owner >= 0 && h.owner < 8 && players[size_t(h.owner)].combinations != before;
            combined += nearly;
        }
        if (d.empty()) d = DiffHero(e, h);
        if (!d.empty() && bad++ < 5) test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ": " + d);
    }
    std::printf("  %d removes, %d gives (%d of them the last part of a combination; %d set a combination bit; %d "
                "questions), %d not reproduced\n",
                removes, gives, combined, bits, asked, skipped);
    CHECK_EQ(bad, 0);
}

// Campaign 14's code in newMap (the image runs it as a fragment): hero 45 with and without a spellbook, owners, every
// map index, the campaign flag and other campaigns.
TEST(Diff_NewMapTail_Campaign14) {
    TailStand s;
    if (!s.ok) SKIP("no game data");
    NewMapRunner run;
    if (!run.Ok() || !BoundariesMatch()) SKIP("no runner");
    uint8_t* g = s.g();
    const h3::game::HeroTables tables = s.Tables();
    uint8_t* e = g + nt::kHeroes + 45 * h3::game::kHeroStateSize;
    SavedBytes sh(e, h3::game::kHeroStateSize), sp(g + nt::kPlayersOff, 8 * nt::kPlayerSize),
        sc(g + nt::kCampaignMapIndex, 1), sb(g + nt::kBigCampaignIndex, 4), sk(g + nt::kMapKind, 4);
    Saved<uint8_t> flag(nt::kCampaignFlag);
    const HeroState base = ReadHero(e);
    std::mt19937 r(1414);
    int bad = 0, runs = 0, removed = 0, given = 0, skipped = 0;
    for (int it = 0; it < test::Cases(4000); ++it) {
        HeroState h = RandomArtifactHero(r, base);
        if (r() % 2) h.bodyArtifacts[17] = HeroArtifact{0, -1};
        const bool campaign = r() % 4 != 0;
        const int32_t big = r() % 4 ? 14 : int32_t(r() % 20);
        const int8_t map = int8_t(r() % 5);
        const h3::game::HeroWorld world = s.World(int32_t(r() % 3));
        NewMapPlayers players = ReadPlayers(g);
        for (PlayerState& p : players) p.combinations = r() % 2 ? 0 : uint32_t(r()) & 0xfff;
        WriteHero(e, h);
        WritePlayers(g, players);
        *flag.p = campaign ? 1 : 0;
        g[nt::kCampaignMapIndex] = uint8_t(map);
        Put32(g + nt::kBigCampaignIndex, uint32_t(big));
        Put32(g + nt::kMapKind, uint32_t(world.mapKind));
        std::vector<HeroState> heroes(h3::game::kHeroCount, base);
        heroes[45] = h;
        OwnedArtifactContext c;
        c.tables = &tables;
        c.world = &world;
        c.players = &players;
        const bool hadBook = h.bodyArtifacts[17].id != -1;
        if (Campaign14Artifacts(campaign, big, map, heroes, c) == kNotReproduced) {
            ++skipped;
            continue;
        }
        run.Run(g, nt::kCampaign14, nt::kBonuses);
        std::string d = DiffHero(e, heroes[45]);
        if (d.empty()) d = ComparePlayers(g, players);
        if (!d.empty() && bad++ < 5) test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ": " + d);
        ++runs;
        removed += campaign && big == 14 && hadBook;
        given += campaign && big == 14 && map == 2;
    }
    std::printf("  %d runs (%d not reproduced), %d spellbooks removed, %d artifacts given\n", runs, skipped, removed, given);
    CHECK_EQ(bad, 0);
}

// The starting bonus loop (the image runs it as a fragment) on random players, heroes, difficulties, bonuses, town
// types, handicaps, the tutorial and campaigns, with combination bits and random artifact pools.
TEST(Diff_NewMapTail_StartingBonuses) {
    TailStand s;
    if (!s.ok) SKIP("no game data");
    NewMapRunner run;
    if (!run.Ok() || !BoundariesMatch()) SKIP("no runner");
    uint8_t* g = s.g();
    const h3::game::HeroTables tables = s.Tables();
    SavedBytes sh(g + nt::kHeroes, h3::game::kHeroCount * h3::game::kHeroStateSize),
        sp(g + nt::kPlayersOff, 8 * nt::kPlayerSize), sd(g + nt::kIsDead, 8), sv(g + nt::kVictoryType, 1),
        sk(g + nt::kMapKind, 4), sm(g + nt::kDifficulty, 1), st(g + nt::kTutorial, 1), shc(g + nt::kHandicap, 8),
        stt(g + nt::kTownType, 32), shero(g + nt::kStartingHero, 32), sbo(g + nt::kBonus, 8), sra(g + nt::kRandomArts, 144),
        sal(g + nt::kAllowedArts, 144), slb(At<uint8_t>(nt::kLobbyBonus), 32);
    Saved<uint8_t> flag(nt::kCampaignFlag);
    Saved<uint32_t> active(nt::kActivePlayer);
    *active.p = 0;
    const std::vector<HeroState> base = ReadHeroes(g);
    std::mt19937 r(808);
    h3::Random rng;
    int bad = 0, runs = 0, skipped = 0, artifacts = 0, gold = 0, resources = 0, handicapped = 0;
    for (int it = 0; it < test::Cases(6000); ++it) {
        NewMapPlayers players = ReadPlayers(g);
        std::vector<HeroState> heroes = base;
        for (int p = 0; p < kPlayerCount; ++p) {
            PlayerState& pl = players[size_t(p)];
            pl.human = uint8_t(r() % 2);
            pl.heroes.fill(-1);
            if (r() % 4) pl.heroes[0] = int32_t(r() % h3::game::kHeroCount);
            pl.aiType = int32_t(r() % 5);
            for (int32_t& v : pl.resources) v = int32_t(r() % 100);
            pl.combinations = r() % 2 ? 0 : uint32_t(r()) & 0xfff;
            if (pl.heroes[0] >= 0) {
                heroes[size_t(pl.heroes[0])] = RandomArtifactHero(r, base[size_t(pl.heroes[0])]);
                heroes[size_t(pl.heroes[0])].owner = int8_t(p);
            }
        }
        StartingBonusContext bc;
        std::array<uint8_t, kPlayerCount> isDead{}, bonus{};
        for (uint8_t& d : isDead) d = uint8_t(r() % 6 == 0);
        for (uint8_t& b : bonus) b = uint8_t(r());
        bc.difficulty = int8_t(r() % 12 == 0 ? int(r() % 10) - 2 : int(r() % 5));
        bc.tutorial = r() % 5 == 0;
        bc.campaign = r() % 6 == 0;
        for (int p = 0; p < kPlayerCount; ++p) {
            bc.lobbyBonus[size_t(p)] = int32_t(r() % 7) - 1;
            const uint32_t k = r() % 8;
            bc.startingHero[size_t(p)] = k < 4 ? -1 : k < 7 ? int32_t(r() % h3::game::kHeroCount) : int32_t(r() % 300) - 50;
            if (bc.startingHero[size_t(p)] >= 0 && bc.startingHero[size_t(p)] < h3::game::kHeroCount)
                heroes[size_t(bc.startingHero[size_t(p)])].owner = int8_t(r() % 10 - 1);
            bc.townType[size_t(p)] = int32_t(r() % 12) - 1;
            bc.handicap[size_t(p)] = int8_t(r() % 3 == 0 ? r() % 4 : 0);
        }
        ArtifactFlags taken{}, allowed{};
        for (uint8_t& a : allowed) a = uint8_t(r() % 10 == 0);
        for (uint8_t& a : taken) a = uint8_t(r() % 2);
        if (r() % 50 == 0) allowed.fill(1);
        MapHeader header;
        header.SetU8(0x30, uint8_t(r() % 2 ? 0 : 0xFF));
        const h3::game::HeroWorld world = s.World(int32_t(r() % 3));
        // The image's state.
        WritePlayers(g, players);
        for (int i = 0; i < h3::game::kHeroCount; ++i)
            WriteHero(g + nt::kHeroes + h3::game::kHeroStateSize * size_t(i), heroes[size_t(i)]);
        std::memcpy(g + nt::kIsDead, isDead.data(), 8);
        std::memcpy(g + nt::kBonus, bonus.data(), 8);
        g[nt::kDifficulty] = uint8_t(bc.difficulty);
        g[nt::kTutorial] = uint8_t(bc.tutorial);
        *flag.p = uint8_t(bc.campaign);
        for (int p = 0; p < kPlayerCount; ++p) {
            At<int32_t>(nt::kLobbyBonus)[p] = bc.lobbyBonus[size_t(p)];
            Put32(g + nt::kStartingHero + 4 * size_t(p), uint32_t(bc.startingHero[size_t(p)]));
            Put32(g + nt::kTownType + 4 * size_t(p), uint32_t(bc.townType[size_t(p)]));
            g[nt::kHandicap + size_t(p)] = uint8_t(bc.handicap[size_t(p)]);
        }
        std::memcpy(g + nt::kRandomArts, taken.data(), 144);
        std::memcpy(g + nt::kAllowedArts, allowed.data(), 144);
        g[nt::kVictoryType] = header.U8(0x30);
        Put32(g + nt::kMapKind, uint32_t(world.mapKind));
        // Ours.
        RandomObjectsContext random;
        random.artifacts = &s.db.artifacts;
        random.artifactBanned = &allowed;
        random.randomArtifacts = &taken;
        random.rng = &rng;
        bc.players = &players;
        bc.isDead = &isDead;
        bc.heroes = &heroes;
        bc.bonus = &bonus;
        bc.random = &random;
        bc.give.tables = &tables;
        bc.give.world = &world;
        bc.give.players = &players;
        bc.give.header = &header;
        bc.give.isDead = &isDead;
        bc.give.currentPlayer = *At<int32_t>(nt::kCurrentPlayer);
        bc.give.bigCampaignIndex = I32At(g + nt::kBigCampaignIndex);
        bc.give.campaignMapIndex = int8_t(g[nt::kCampaignMapIndex]);
        bc.rng = &rng;
        const uint32_t seed = uint32_t(r());
        Seed(rng, seed);
        if (GiveStartingBonuses(bc) == kNotReproduced) {
            ++skipped;
            continue;
        }
        ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
        run.Run(g, nt::kBonuses, nt::kEnd);
        std::string d = ComparePlayers(g, players);
        if (d.empty() && std::memcmp(bonus.data(), g + nt::kBonus, 8) != 0) d = "bonus bytes";
        if (d.empty()) d = CompareHeroes(g, heroes);
        if (d.empty() && std::memcmp(taken.data(), g + nt::kRandomArts, 144) != 0) d = "random artifacts";
        if (d.empty() && !SameRng(rng)) d = "RNG state";
        if (!d.empty() && bad++ < 5) test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ": " + d);
        ++runs;
        for (int p = 0; p < kPlayerCount; ++p) {
            if (isDead[size_t(p)]) continue;
            handicapped += bc.handicap[size_t(p)] != 0;
            if (bc.campaign) continue;
            artifacts += bonus[size_t(p)] == 0;
            gold += bonus[size_t(p)] == 1;
            resources += bonus[size_t(p)] == 2;
        }
    }
    std::printf("  %d runs (%d not reproduced): bonuses %d artifact, %d gold, %d resources; %d handicapped players\n", runs,
                skipped, artifacts, gold, resources, handicapped);
    CHECK_EQ(bad, 0);
}

// setupAdjacentMons and findAdjacentMonster on random maps in memory: monsters on land and water, heroes and boats over
// triggers or not, every object type's exitTop, underground, map sizes smaller than the cell array; random positions
// and ignored positions for findAdjacentMonster.
TEST(Diff_NewMapTail_AdjacentMonsters) {
    TailStand s;
    if (!s.ok) SKIP("no game data");
    std::vector<uint8_t> game(h3mtest::a::kGameSize, 0);
    uint8_t* g = game.data();
    Saved<uint32_t> mainPtr(h3mtest::a::kMain), vision(h3mtest::a::kTileVision), adv(nt::kAdvManager);
    SavedBytes sizes(At<uint8_t>(h3mtest::a::kMapSize), 8);
    h3mtest::MapStand::Use(g);
    std::vector<uint8_t> advBuf(0x400, 0);
    Put32(advBuf.data() + 0x5c, uint32_t(uintptr_t(g + nt::kFullMap)));
    *adv.p = uint32_t(uintptr_t(advBuf.data()));
    std::mt19937 r(54);
    int bad = 0, worlds = 0, skipped = 0, calls = 0, found = 0, flagged = 0;
    static const int32_t kTypes[] = {0, 0, 0, 54, 54, 54, 34, 8, 5, 26, 63, 98, 103, 33};
    for (int it = 0; it < test::Cases(1500); ++it) {
        const int32_t size = 3 + int32_t(r() % 30);
        MapBody body;
        body.size = size;
        body.underground = uint8_t(r() % 2);
        body.cells.resize(size_t(size) * size_t(size) * (body.underground ? 2 : 1));
        const size_t nb = r() % 5;
        std::vector<Boat> boats(nb);
        for (Boat& b : boats) {
            b.obscuring = uint8_t(r() % 2);
            b.cellObjectType = r() % 5 == 0 ? int32_t(r() % 232) : kTypes[r() % std::size(kTypes)];
            b.cellEntrance = uint8_t(r() % 2);
        }
        std::vector<HeroState> heroes(h3::game::kHeroCount);
        for (HeroState& h : heroes) {
            h.isVisible = uint8_t(r() % 2);
            h.objectBelowFlag = uint8_t(r() % 2);
            h.objectTypeUnder = r() % 5 == 0 ? int32_t(r() % 232) : kTypes[r() % std::size(kTypes)];
        }
        for (MapCell& c : body.cells) {
            const uint32_t t = r() % 8;
            c.terrain = uint8_t(t < 2 ? 8 : t < 3 ? 9 : r() % 8);
            c.flags = uint16_t(r() & ~0x1000u) | (r() % 2 ? 0x1000 : 0);
            c.objectType = r() % 6 == 0 ? int32_t(r() % 232) : kTypes[r() % std::size(kTypes)];
            c.setup = r();
            if (c.objectType == 34) c.setup = r() % 1500 == 0 ? 0xFFFFFFFFu : uint32_t(r() % h3::game::kHeroCount);
            if (c.objectType == 8) {
                if (nb == 0) c.objectType = 0;
                else c.setup = uint32_t(r() % nb);
            }
        }
        body.tileVision.resize(body.cells.size() * 2);
        for (uint8_t& v : body.tileVision) v = uint8_t(r());
        const int32_t w = r() % 5 == 0 ? 1 + int32_t(r() % uint32_t(size)) : size;
        const int32_t h = r() % 5 == 0 ? 1 + int32_t(r() % uint32_t(size)) : size;
        // The image's world: cells, NewfullMap fields, heroes, boats, visibility, map size.
        std::vector<uint8_t> cells(body.cells.size() * 0x26 + 4, 0), boatBuf(nb * 0x28 + 4, 0);
        for (size_t i = 0; i < body.cells.size(); ++i) {
            uint8_t* e = cells.data() + i * 0x26;
            const MapCell& c = body.cells[i];
            Put32(e, c.setup);
            e[4] = c.terrain;
            Put16(e + 0xC, c.flags);
            Put32(e + 0x1E, uint32_t(c.objectType));
        }
        for (size_t i = 0; i < nb; ++i) {
            uint8_t* e = boatBuf.data() + i * 0x28;
            e[6] = boats[i].obscuring;
            Put32(e + 0xC, uint32_t(boats[i].cellObjectType));
            e[0x10] = boats[i].cellEntrance;
        }
        for (size_t i = 0; i < heroes.size(); ++i) {
            uint8_t* e = g + nt::kHeroes + i * h3::game::kHeroStateSize;
            e[6] = heroes[i].isVisible;
            Put32(e + 0xC, uint32_t(heroes[i].objectTypeUnder));
            e[0x10] = heroes[i].objectBelowFlag;
        }
        uint8_t* fm = g + nt::kFullMap;
        Put32(fm + 0xD0, uint32_t(uintptr_t(cells.data())));
        Put32(fm + 0xD4, uint32_t(size));
        fm[0xD8] = body.underground;
        PointVec(g + nt::kBoats, boatBuf.data(), nb * 0x28);
        std::vector<uint8_t> theirVision = body.tileVision;
        *vision.p = uint32_t(uintptr_t(theirVision.data()));
        const int32_t sz[2] = {w, h};
        std::memcpy(At<uint8_t>(h3mtest::a::kMapSize), sz, 8);
        AdjacentMonsterContext c;
        c.body = &body;
        c.mapWidth = w;
        c.mapHeight = h;
        c.heroes = &heroes;
        c.boats = &boats;
        c.types = &s.db.objectTypes;
        // Single calls with random positions and ignored positions.
        for (int k = 0; k < 40; ++k) {
            CellPoint pos{int32_t(r() % uint32_t(w)), int32_t(r() % uint32_t(h)), int32_t(r() % (body.underground + 1u))};
            CellPoint ign{int32_t(r() % uint32_t(w + 1)), int32_t(r() % uint32_t(h + 1)), int32_t(r() % 3)};
            if (r() % 2) ign = CellPoint{pos.x + int32_t(r() % 3) - 1, pos.y + int32_t(r() % 3) - 1, pos.z};
            CellPoint out{-5, -5, -5};
            const int ours = FindAdjacentMonster(pos, ign, c, &out);
            if (ours == kNotReproduced) continue;
            auto pack = [](const CellPoint& p) {
                return (uint32_t(p.x) & 0x3ff) | (uint32_t(p.y) & 0x3ff) << 16 | (uint32_t(p.z) & 0xf) << 26;
            };
            uint32_t theirOut = 0;
            const uint8_t theirs = ref::CallThis<uint8_t>(nt::kFindAdjacent, static_cast<void*>(advBuf.data()), pack(pos),
                                                          static_cast<void*>(&theirOut), pack(ign));
            ++calls;
            std::string d;
            if ((theirs != 0) != (ours == 1)) d = "result";
            else if (ours == 1 && (theirOut & 0x3fff03ffu) != pack(out)) d = "found position";
            found += ours == 1;
            if (!d.empty() && bad++ < 5) test::Fail(__FILE__, __LINE__, "world " + std::to_string(it) + " call: " + d);
        }
        if (SetupAdjacentMonsters(c) == kNotReproduced) {
            ++skipped;
            continue;
        }
        ref::CallThis<void>(nt::kSetupAdjacent, static_cast<void*>(g));
        ++worlds;
        if (theirVision != body.tileVision && bad++ < 5)
            test::Fail(__FILE__, __LINE__, "world " + std::to_string(it) + ": the adjacent monster bits");
        for (size_t i = 0; i < body.cells.size(); ++i) flagged += body.tileVision[2 * i + 1] & 1;
    }
    PointVec(g + nt::kBoats, nullptr, 0);
    std::printf("  %d worlds (%d not reproduced), %d cells flagged; %d single calls (%d found)\n", worlds, skipped, flagged,
                calls, found);
    CHECK_EQ(bad, 0);
}

namespace {

std::string RandomAscii(std::mt19937& r, size_t maxLen) {
    std::string t(r() % (maxLen + 1), ' ');
    for (char& c : t) c = char(0x20 + r() % 0x5f);
    return t;
}

// The image's map rumours: TRumour records (0x14: VC6 string, used +0x10) pointing at our text buffers.
struct ImageRumours {
    std::vector<uint8_t> records;
    std::vector<std::vector<char>> texts;
    void Build(const std::vector<Rumor>& rs) {
        records.assign(rs.size() * 0x14 + 4, 0);
        texts.assign(rs.size(), {});
        for (size_t i = 0; i < rs.size(); ++i) {
            uint8_t* e = records.data() + i * 0x14;
            if (!rs[i].text.empty()) {
                texts[i].assign(rs[i].text.size() + 2, 0);
                std::memcpy(texts[i].data() + 1, rs[i].text.c_str(), rs[i].text.size());
                Put32(e + 4, uint32_t(uintptr_t(texts[i].data() + 1)));
                Put32(e + 8, uint32_t(rs[i].text.size()));
                Put32(e + 12, uint32_t(rs[i].text.size()));
            }
            e[0x10] = rs[i].used;
        }
    }
};

}  // namespace

// setCannedRumour, setMapRumour and setSpecialRumour on random states: used flags (none, some, all), map rumours,
// dates that let the stats branch run (the stats callback is the image's own getCategoryStats on the same state),
// player names (the computer's and the human's default names in any case, colors, others), grails on both levels,
// inside and outside the map.
TEST(Diff_NewMapTail_Rumours) {
    TailStand s;
    if (!s.ok) SKIP("no game data");
    std::string mapName;
    if (!LoadFirstMap(s, &mapName)) SKIP("no map");
    uint8_t* g = s.g();
    SavedBytes sp(g + nt::kPlayersOff, 8 * nt::kPlayerSize), sd(g + nt::kIsDead, 8), sdt(g + nt::kDate, 6),
        sgr(g + nt::kGrail, 8), sc(g + nt::kCannedUsed, kCannedRumours), sr(g + nt::kRumours, 16),
        st(g + nt::kRumourText, kRumourTextSize), spc(g + nt::kPlayerCountByte, 1);
    const MapBody body = ReadBody(s.ls->fm);
    const int32_t w = At<int32_t>(h3mtest::a::kMapSize)[0], h = At<int32_t>(h3mtest::a::kMapSize)[1];
    const std::string human = Eng() ? kHumanPlayerNameEng : kHumanPlayerNameRus;
    std::mt19937 r(2024);
    // Heroes with artifacts, skills and armies: the stats of categories 6 and 7 then differ between players.
    SavedBytes sh(g + nt::kHeroes, h3::game::kHeroCount * h3::game::kHeroStateSize);
    for (int i = 0; i < h3::game::kHeroCount; ++i) {
        uint8_t* e = g + nt::kHeroes + h3::game::kHeroStateSize * size_t(i);
        HeroState hero = RandomArtifactHero(r, ReadHero(e));
        for (int8_t& p : hero.primarySkill) p = int8_t(r() % 12);
        for (int k = 0; k < 7; ++k) {
            hero.armyTypes[k] = r() % 3 ? int32_t(r() % 150) : -1;
            hero.armyCounts[k] = hero.armyTypes[k] < 0 ? 0 : int32_t(1 + r() % 60);
        }
        WriteHero(e, hero);
    }
    h3::Random rng;
    int bad = 0, runs = 0, skipped = 0, stats = 0, grails = 0, frames = 0, tenPlayers = 0;
    std::array<int, 3> kinds{};
    // Category 9 on the first attempt sorts the frame's uninitialized value[8]: ours gets chosen values and the same
    // are written into the image's frame (its address learnt from the first call through the hooked
    // getCategoryStats; the call below is always made from the same stack depth) right before its call.
    e2etest::RumourFrame frame;
    int32_t* frameArray = nullptr;
    for (int it = 0; it < test::Cases(12000); ++it) {
        RumourState rs;
        rs.text = RandomAscii(r, 40);
        const uint32_t usedMode = r() % 4;
        for (uint8_t& u : rs.cannedUsed)
            u = uint8_t(usedMode == 0 ? 0 : usedMode == 1 ? r() % 2 : usedMode == 2 ? r() % 50 != 0 : 1);
        std::vector<Rumor> rumours(r() % 6);
        // One in eight longer than the current rumour's buffer: strcpy runs on over the canned rumours' flags (their
        // NUL still lands inside the flags).
        for (Rumor& x : rumours) x = Rumor{RandomAscii(r, r() % 8 == 0 ? kRumourTextSize + 200 : 60), uint8_t(r() % 2)};
        GameDate date;
        if (r() % 2) date = GameDate{uint16_t(r() % 8), uint16_t(1 + r() % 4), uint16_t(r() % 6)};
        else date.week = 1;
        GrailState grail;
        grail.present = uint8_t(r() % 3 != 0);
        grail.x = int16_t(int32_t(r() % uint32_t(w + 10)) - 5);
        grail.y = int16_t(int32_t(r() % uint32_t(h + 10)) - 5);
        grail.z = uint8_t(r() % (body.underground ? 2 : 1));
        NewMapPlayers players = ReadPlayers(g);
        std::array<uint8_t, kPlayerCount> isDead{};
        for (int p = 0; p < kPlayerCount; ++p) {
            PlayerState& pl = players[size_t(p)];
            pl.owner = int8_t(r() % 40 == 0 ? 9 : p);
            pl.human = uint8_t(r() % 2);
            // Heroes (the stats of categories 6 and 7 read them): ties at the top are then rarer.
            pl.heroCount = int8_t(r() % 4);
            pl.heroes.fill(-1);
            for (int k = 0; k < pl.heroCount; ++k) pl.heroes[size_t(k)] = int32_t(r() % h3::game::kHeroCount);
            const uint32_t k = r() % 6;
            std::string nm = k == 0 ? human : k == 1 ? s.general[469] : k == 2 ? s.questTexts.playerColors[size_t(p)]
                             : k == 3 ? RandomAscii(r, 12) : k == 4 ? std::string("pLAYER") : std::string();
            if (k == 4 && !Eng()) nm = human;
            pl.name.fill(char(r() % 2 ? 0 : 'z'));
            std::memcpy(pl.name.data(), nm.c_str(), std::min(nm.size() + 1, pl.name.size()));
            if (r() % 60 == 0) pl.name.fill('q');  // no terminator
            isDead[size_t(p)] = uint8_t(r() % 4 == 0);
        }
        // OORR-Q7-5: m_numPlayers 9 or 10 (a save's raw byte) sorts value[8..9] in the frame's unused bytes; their
        // m_playerDisabled bytes are the day word's, both made nonzero here (players 8 and 9 alive would read m_towns'
        // heap words and hero 0 in this stand: Diff_CategoryStatsTenPlayers covers their stats).
        const int8_t count = int8_t(r() % 30 == 0 ? r() % 3 : r() % 10 == 0 ? 9 + r() % 2 : 8);
        if (count > 8) date.day = uint16_t(0x100 * (1 + r() % 3) + 1 + r() % 7);
        tenPlayers += count > 8;
        // The image's state first: the stats callback reads it.
        ImageRumours ir;
        ir.Build(rumours);
        WritePlayers(g, players);
        std::memcpy(g + nt::kIsDead, isDead.data(), 8);
        std::memcpy(g + nt::kDate, &date, 6);
        Put16(g + nt::kGrail, uint16_t(grail.x));
        Put16(g + nt::kGrail + 2, uint16_t(grail.y));
        g[nt::kGrail + 4] = grail.z;
        g[nt::kGrail + 6] = grail.present;
        std::memcpy(g + nt::kCannedUsed, rs.cannedUsed.data(), kCannedRumours);
        PointVec(g + nt::kRumours, ir.records.data(), rumours.size() * 0x14);
        std::memset(g + nt::kRumourText, 0, kRumourTextSize);
        std::memcpy(g + nt::kRumourText, rs.text.c_str(), rs.text.size());
        g[nt::kPlayerCountByte] = uint8_t(count);
        RumourContext c;
        MapBody b = body;
        c.state = &rs;
        c.mapRumours = &rumours;
        c.canned = &s.canned;
        c.rng = &rng;
        c.date = date;
        c.grail = grail;
        c.mapSize = I32At(g + nt::kMapSize);
        c.mapWidth = w;
        c.mapHeight = h;
        c.body = &b;
        c.players = &players;
        c.isDead = isDead;
        c.playerCount = count;
        bool statsUsed = false;
        c.categoryStat = [&](int32_t category, int32_t player) -> std::optional<int32_t> {
            int32_t values[10] = {};
            int8_t order[10] = {};
            ref::CallFast<void>(nt::kCategoryStats, category, static_cast<void*>(values), static_cast<void*>(order));
            statsUsed = true;
            return values[player];
        };
        // The frame: small values (ties at the top), negatives, -1 (a dead player's), large ones.
        std::array<int32_t, kPlayerCount> fv{};
        for (int32_t& v : fv) {
            const uint32_t k = r() % 5;
            v = k == 0 ? int32_t(r() % 3) : k == 1 ? -int32_t(r() % 1000) : k == 2 ? -1 : k == 3 ? int32_t(r()) : int32_t(r() % 100);
        }
        bool frameUsed = false;
        c.uninitializedStats = [&]() -> std::optional<std::array<int32_t, kPlayerCount>> {
            if (!frameArray) return std::nullopt;
            frameUsed = true;
            return fv;
        };
        c.general = &s.general;
        c.humanPlayerName = human.c_str();
        c.directions = s.questTexts.directions;
        c.terrains = s.terrains;
        c.playerColors = s.questTexts.playerColors;
        const int kind = int(r() % 3);
        const uint32_t seed = uint32_t(r());
        Seed(rng, seed);
        const int ours = kind == 0 ? SetCannedRumour(c) : kind == 1 ? SetMapRumour(c) : SetSpecialRumour(c);
        if (ours == kNotReproduced) {
            ++skipped;
            continue;
        }
        // The address first: its conversion (a call) would write over the frame below.
        const uint32_t imageFunc = kind == 0 ? nt::kCanned : kind == 1 ? nt::kMapRumour : nt::kSpecial;
        ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
        frame.Reset();
        if (frameUsed) std::memcpy(frameArray, fv.data(), sizeof fv);
        ref::CallThis<void>(imageFunc, static_cast<void*>(g));
        if (kind == 2 && frame.Called() && !frameArray) frameArray = frame.LastArray();
        frames += frameUsed;
        std::string d;
        const std::string theirs(reinterpret_cast<const char*>(g + nt::kRumourText));
        if (frameUsed && frame.Values() != std::optional<std::array<int32_t, kPlayerCount>>(fv)) {
            d = "the frame was not placed:";
            const std::optional<std::array<int32_t, kPlayerCount>> v = frame.Values();
            for (int k = 0; k < kPlayerCount; ++k)
                d += " " + std::to_string(fv[size_t(k)]) + "/" + (v ? std::to_string((*v)[size_t(k)]) : std::string("-"));
        }
        const std::string ourText = RumourCString(rs).value_or("(no NUL)");
        if (d.empty() && theirs != ourText) d = "text \"" + theirs + "\" / \"" + ourText + "\"";
        if (d.empty() && std::memcmp(g + nt::kCannedUsed, rs.cannedUsed.data(), kCannedRumours) != 0) d = "canned flags";
        for (size_t i = 0; i < rumours.size() && d.empty(); ++i)
            if (ir.records[i * 0x14 + 0x10] != rumours[i].used) d = "map rumour flags";
        if (d.empty()) d = ComparePlayers(g, players);
        if (d.empty() && !SameRng(rng)) d = "RNG state";
        if (!d.empty() && bad++ < 5) test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ": " + d);
        ++runs;
        ++kinds[size_t(kind)];
        stats += statsUsed;
        grails += kind == 2 && grail.present && !statsUsed;
    }
    PointVec(g + nt::kRumours, nullptr, 0);
    std::printf("  %d runs on %s (%d not reproduced): %d canned, %d map, %d special (%d with stats, %d grail cases, %d "
                "with category 9 on the first attempt), %d with 9 or 10 players\n",
                runs, mapName.c_str(), skipped, kinds[0], kinds[1], kinds[2], stats, grails, frames, tenPlayers);
    CHECK_EQ(bad, 0);
}

// Every quest class's setDefaultText on random quests: texts empty or set, both column kinds and variants, levels,
// skills (negative, zero), heroes found or not (numbers shared by several heroes), monsters by identifier (found or
// not, on both levels, in every third of the map), artifact, creature and resource lists of 0..4 items, the be-hero
// hero, players' colors.
TEST(Diff_NewMapTail_Quests) {
    TailStand s;
    if (!s.ok) SKIP("no game data");
    std::string mapName;
    if (!LoadFirstMap(s, &mapName)) SKIP("no map");
    uint8_t* g = s.g();
    SavedBytes sh(g + nt::kHeroes, h3::game::kHeroCount * h3::game::kHeroStateSize), si(g + nt::kMonsterIds, 16);
    const MapBody body = ReadBody(s.ls->fm);
    std::mt19937 r(99);
    // Heroes: some share a number, some names fill all 13 bytes.
    for (int i = 0; i < h3::game::kHeroCount; ++i) {
        uint8_t* e = g + nt::kHeroes + h3::game::kHeroStateSize * size_t(i);
        Put32(e + 0x1e, uint32_t(r() % 200));
        const std::string nm = RandomAscii(r, 12);
        std::memset(e + 0x23, 0, 13);
        std::memcpy(e + 0x23, nm.c_str(), nm.size());
        if (r() % 30 == 0) std::memset(e + 0x23, 'n', 13);
    }
    const std::vector<HeroState> heroes = ReadHeroes(g);
    // Monster identifiers over the map's monster cells and elsewhere, with stack bits in the unused position bits.
    std::vector<MonsterIdentifier> ids;
    std::vector<uint8_t> idBuf;
    for (int k = 0; k < 60; ++k) {
        size_t cell = r() % body.cells.size();
        for (size_t tries = 0; tries < body.cells.size() && body.cells[cell].objectType != 54 && r() % 4; ++tries)
            cell = (cell + 1) % body.cells.size();
        const uint32_t n = uint32_t(body.size) * uint32_t(body.size);
        const MonsterIdentifier m{uint32_t(r() % 40), uint8_t(cell % n % body.size), uint8_t(cell % n / body.size),
                                  uint8_t(cell / n)};
        ids.push_back(m);
        const uint32_t pos = uint32_t(m.x) | uint32_t(m.y) << 16 | uint32_t(m.z) << 26 | (uint32_t(r()) & 0xc000fc00u);
        for (uint32_t v : {m.id, pos})
            for (int b = 0; b < 4; ++b) idBuf.push_back(uint8_t(v >> (8 * b)));
    }
    // And at the thirds' borders (x and y at size/3 and 2·size/3 and next to them), on both levels.
    const int32_t mw = At<int32_t>(h3mtest::a::kMapSize)[0], mh = At<int32_t>(h3mtest::a::kMapSize)[1];
    uint32_t nextId = 40;
    for (int32_t x : {mw / 3 - 1, mw / 3, mw / 3 + 1, 2 * mw / 3 - 1, 2 * mw / 3, 2 * mw / 3 + 1})
        for (int32_t y : {mh / 3 - 1, mh / 3, mh / 3 + 1, 2 * mh / 3 - 1, 2 * mh / 3, 2 * mh / 3 + 1})
            for (int32_t z = 0; z <= body.underground; ++z) {
                const MonsterIdentifier m{nextId++, uint8_t(x), uint8_t(y), uint8_t(z)};
                ids.push_back(m);
                const uint32_t pos = uint32_t(m.x) | uint32_t(m.y) << 16 | uint32_t(m.z) << 26;
                for (uint32_t v : {m.id, pos})
                    for (int b = 0; b < 4; ++b) idBuf.push_back(uint8_t(v >> (8 * b)));
            }
    PointVec(g + nt::kMonsterIds, idBuf.data(), idBuf.size());
    const QuestTextContext qc = QuestContext(s, heroes, ids, body);
    int bad = 0, runs = 0, skipped = 0;
    std::array<int, 10> types{};
    std::vector<std::vector<uint8_t>> keep;
    // ADV-F22 (its own stream): one quest in six with SeerHut.txt's seer and guard columns emptied on both sides (an
    // edited LOD: never-assigned strings in the image, "" in ours), put back after the quest: the formats' empty
    // arms (the monster quest's _Grow(0) path, GOG 0x56f40b, and the other classes' c_str "" arms).
    std::mt19937 blankRng(0x56f40bu);
    h3::game::SeerHutTexts blankTexts;
    if (s.questTexts.seerHut) blankTexts.names = s.questTexts.seerHut->names;
    QuestTexts blankQuestTexts = s.questTexts;
    blankQuestTexts.seerHut = &blankTexts;
    QuestTextContext qcBlank = qc;
    qcBlank.texts = &blankQuestTexts;
    static constexpr ref::Addr kColumns[2] = {{0x69f148, 0}, {0x69e788, 0}};  // ENG: seer, guard (3 x 0x340 each)
    int blankRuns = 0;
    for (int it = 0; it < test::Cases(9000); ++it) {
        const bool blank = blankRng() % 6 == 0;
        Quest q;
        q.type = 1 + it % 9;
        q.seerHut = uint8_t(r() % 2);
        q.textVariant = int32_t(r() % 3);
        for (std::string* t : {&q.proposal, &q.progress, &q.completion})
            if (r() % 5 == 0) *t = RandomAscii(r, 20) + "x";
        q.value = uint32_t(r());
        switch (q.type) {
        case 1: q.value = uint32_t(r() % 100); break;
        case 3: q.value = uint32_t(r() % 220); break;
        case 4: q.value = uint32_t(r() % (nextId + 5)); break;
        case 8: q.value = r() % 40 == 0 ? 0xFFFFFFFFu : uint32_t(r() % h3::game::kHeroCount); break;
        case 9: q.value = uint32_t(r() % 40 == 0 ? 8 : r() % 8); break;
        default: break;
        }
        for (uint8_t& p : q.primary) p = uint8_t(r() % 3 == 0 ? r() : r() % 5);
        for (int k = int(r() % 5); k > 0; --k) q.artifacts.push_back(int32_t(r() % h3::game::kArtifactCount));
        for (int k = int(r() % 5); k > 0; --k) {
            q.creatureTypes.push_back(int32_t(r() % 10 == 0 ? 140 + r() % 13 : r() % 150));
            q.creatureCounts.push_back(int32_t(r() % 3 == 0 ? 1 : r() % 100));
        }
        for (int32_t& v : q.resources) v = int32_t(r() % 3 == 0 ? 0 : int32_t(r() % 2000) - 200);
        Quest ours = q;
        if (SetQuestDefaultText(ours, blank ? qcBlank : qc) == kNotReproduced) {
            ++skipped;
            continue;
        }
        // The image's quest: our buffer with the class's vtable; texts set through the image's H3String::Assign.
        keep.emplace_back(size_t(0x60), uint8_t(0));
        uint8_t* e = keep.back().data();
        Put32(e, uint32_t(nt::kQuestVtables) + 0x3Cu * uint32_t(q.type - 1));
        e[4] = q.seerHut;
        const std::string* texts[3] = {&q.proposal, &q.progress, &q.completion};
        for (int k = 0; k < 3; ++k)
            if (!texts[k]->empty())
                ref::CallThis<void*>(nt::kStrAssign, static_cast<void*>(e + 8 + 0x10 * k), texts[k]->c_str(),
                                     unsigned(texts[k]->size()));
        Put32(e + 0x38, uint32_t(q.textVariant));
        Put32(e + 0x3c, uint32_t(q.deadline));
        Put32(e + 0x40, q.value);
        std::vector<uint8_t> v1, v2;
        if (q.type == 2) std::memcpy(e + 0x40, q.primary.data(), 4);
        if (q.type == 3) Put32(e + 0x44, 0xFFFFFFFFu);
        if (q.type == 4) Put32(e + 0x44, 0x3ff), Put32(e + 0x48, 0xFFFFFFFFu), Put32(e + 0x4c, 0xFFFFFFFFu);
        if (q.type == 5) {
            for (int32_t a : q.artifacts)
                for (int b = 0; b < 4; ++b) v1.push_back(uint8_t(uint32_t(a) >> (8 * b)));
            PointVec(e + 0x40, v1.data(), v1.size());
        }
        if (q.type == 6) {
            for (size_t k = 0; k < q.creatureTypes.size(); ++k)
                for (int b = 0; b < 4; ++b) {
                    v1.push_back(uint8_t(uint32_t(q.creatureCounts[k]) >> (8 * b)));
                    v2.push_back(uint8_t(uint32_t(q.creatureTypes[k]) >> (8 * b)));
                }
            PointVec(e + 0x40, v1.data(), v1.size());
            PointVec(e + 0x50, v2.data(), v2.size());
        }
        if (q.type == 7) std::memcpy(e + 0x40, q.resources.data(), 28);
        std::vector<uint8_t> savedColumns;
        if (blank)
            for (const ref::Addr at : kColumns) {
                uint8_t* c = At<uint8_t>(at);
                savedColumns.insert(savedColumns.end(), c, c + 3 * 0x340);
                for (uint32_t k = 0; k < 3 * 52; ++k) std::memset(c + 16 * k + 4, 0, 12);
            }
        ref::CallThis<void>(U32At(Ptr(e) + 0x38), static_cast<void*>(e));
        if (blank) {
            size_t o = 0;
            for (const ref::Addr at : kColumns) {
                std::memcpy(At<uint8_t>(at), savedColumns.data() + o, 3 * 0x340);
                o += 3 * 0x340;
            }
            ++blankRuns;
        }
        const std::string d = CompareQuest(e, ours);
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + " (type " + std::to_string(q.type) + "): " + d);
        ++runs;
        ++types[size_t(q.type)];
    }
    PointVec(g + nt::kMonsterIds, nullptr, 0);
    std::printf("  %d quests on %s (%d not reproduced), by type 1..9:", runs, mapName.c_str(), skipped);
    for (int t = 1; t <= 9; ++t) std::printf(" %d", types[size_t(t)]);
    std::printf("\n  ADV-F22: %d quests with the text columns emptied\n", blankRuns);
    CHECK_EQ(bad, 0);
    CHECK(blankRuns > 0);
}

// Crash probes of the quest texts (re/notes/cov16-logic.md): the defeat-hero quest whose map hero was not found
// (m_defeatedHero -1, setDefaultText leaves it so) and the be-hero quest with hero -1: getRequirementText (0x56e254,
// 0x572074) and the defeat quest's getQuestDescription (0x56e355) take getHero(-1) = NULL and read the name at NULL+0x23:
// an access violation is required (ours, QuestDescription / SetQuestDefaultText, refuses a hero outside the table).
// And the belong-to-player quest's owner byte 8..255 (a hacked map): setDefaultText reads g_colors[owner] past the eight
// colour names (GOG 0x6a7df8 + 4 * owner, the exe's own globals): the probe counts the owners where the image faults
// and where it runs through (a divergence to settle: ours refuses every owner > 7) and prints them.
TEST(Diff_CrashProbe_QuestTexts) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    TailStand s;
    if (!s.ok) SKIP("no game data");
    std::string mapName;
    if (!LoadFirstMap(s, &mapName)) SKIP("no map");
    constexpr uint32_t kAccessViolation = 0xC0000005u;
    std::vector<std::vector<uint8_t>> keep;
    auto quest = [&](int type, uint32_t value, uint32_t value44) {
        keep.emplace_back(size_t(0x60), uint8_t(0));
        uint8_t* e = keep.back().data();
        Put32(e, uint32_t(nt::kQuestVtables) + 0x3Cu * uint32_t(type - 1));
        e[4] = 1;
        Put32(e + 0x40, value);
        Put32(e + 0x44, value44);
        return e;
    };
    struct Probe {
        const char* what;
        uint32_t fn;
        int type;
        uint32_t v40, v44;
    };
    const Probe probes[] = {
        {"defeat hero getRequirementText", 0x56e240, 3, 7, 0xffffffffu},
        {"defeat hero getQuestDescription", 0x56e340, 3, 7, 0xffffffffu},
        {"be hero getRequirementText", 0x572060, 8, 0xffffffffu, 0},
    };
    for (const Probe& p : probes) {
        uint8_t* e = quest(p.type, p.v40, p.v44);
        uint8_t ret[16] = {};  // the returned std::string (hidden return pointer)
        const uint32_t code = throwcatch::CallGuarded(
            [&] { ref::CallThis<void*>(p.fn, static_cast<void*>(e), static_cast<void*>(ret)); });
        std::printf("  %s: exception %08x at %08x\n", p.what, code, throwcatch::g_faultAt);
        CHECK_EQ(code, kAccessViolation);
    }
    // Ours: the be-hero / defeat-hero descriptions of hero -1 are refused (not an empty name).
    {
        Quest q;
        q.type = 8;
        q.value = 0xFFFFFFFFu;
        const std::vector<HeroState> heroes = ReadHeroes(s.g());
        const std::vector<MonsterIdentifier> ids;
        const MapBody body = ReadBody(s.ls->fm);
        const QuestTextContext qc = QuestContext(s, heroes, ids, body);
        CHECK(SetQuestDefaultText(q, qc) == kNotReproduced);
        Quest b;
        b.type = 9;
        b.value = 8;
        CHECK(SetQuestDefaultText(b, qc) == kNotReproduced);
    }
    // The belong-to-player owners past the colours. g_colors[owner] reads the exe's globals after the table
    // (g_humanCpu 0x6a7e18, g_buildingInfoNeutral, help and overview texts, ... up to 0x6a81f4): text pointers that
    // earlier tests' text loads and frees leave dangling. A dangling one that reaches a long run of garbage makes
    // setDefaultText's formatString write past its 512-byte static buffer (GOG 0x6996cc, L2B-B04), corrupting the
    // monsters' animation table and the globals after it: the process then faulted in a later test (eax/ecx
    // 0x31313131) or a later probe did not fault where it should. Such an owner is not run (ours refuses every owner
    // past 7, and the image's overflow is not reproduced anywhere): its name's length is read first under the guard
    // (an unreadable name runs: the image faults in its strlen), and a name of 256 bytes or more, or with no end
    // within 512, is counted as skipped. The run is the same in any order up to which owners are skipped.
    constexpr size_t kLongName = 256, kFormatBuffer = 512;
    int faults = 0, ran = 0, empty = 0, skippedLong = 0;
    std::string ranList, emptyList;
    for (uint32_t owner = 8; owner < 256; ++owner) {
        const uint32_t name = *At<uint32_t>(0x6a7df8u + 4u * owner);
        size_t nameLength = 0;
        const uint32_t readCode = throwcatch::CallGuarded(
            [&] { nameLength = strnlen(reinterpret_cast<const char*>(uintptr_t(name)), kFormatBuffer); });
        if (readCode == 0 && nameLength >= kLongName) {
            ++skippedLong;
            continue;
        }
        uint8_t* e = quest(9, owner, 0);
        const uint32_t code =
            throwcatch::CallGuarded([&] { ref::CallThis<void>(U32At(Ptr(e) + 0x38), static_cast<void*>(e)); });
        if (code == kAccessViolation) {
            ++faults;
        } else if (code == 0) {
            ++ran;
            const bool isEmpty = name != 0 && *reinterpret_cast<const char*>(uintptr_t(name)) == 0;
            empty += isEmpty;
            (isEmpty ? emptyList : ranList) += " " + std::to_string(owner);
        } else {
            test::Fail(__FILE__, __LINE__, "owner " + std::to_string(owner) + ": exception " + std::to_string(code));
        }
    }
    std::printf("  belong to player, owners 8..255: %d faults, %d ran through (%d with an empty colour), %d skipped (a name"
                " of %zu bytes or more: formatString's buffer would overflow)\n",
                faults, ran, empty, skippedLong, kLongName);
    if (!ranList.empty()) std::printf("  ran through:%s\n", ranList.c_str());
    if (!emptyList.empty()) std::printf("  empty colour:%s\n", emptyList.c_str());
}

// The dead players, the week and the tavern heroes (the image runs the fragment) on random players: hero and town
// counts, tavern heroes −1, valid or other negatives, heroes with random flags, random hero owners.
TEST(Diff_NewMapTail_DeadAndTavern) {
    TailStand s;
    if (!s.ok) SKIP("no game data");
    NewMapRunner run;
    if (!run.Ok() || !BoundariesMatch()) SKIP("no runner");
    uint8_t* g = s.g();
    SavedBytes sh(g + nt::kHeroes, h3::game::kHeroCount * h3::game::kHeroStateSize),
        sp(g + nt::kPlayersOff, 8 * nt::kPlayerSize), sd(g + nt::kIsDead, 8), sdt(g + nt::kDate, 6),
        so(g + nt::kHeroOwner, h3::game::kHeroCount);
    std::vector<HeroState> heroes = ReadHeroes(g);
    std::mt19937 r(31337);
    int bad = 0, runs = 0, skipped = 0, released = 0, kept = 0, dead = 0;
    for (int it = 0; it < test::Cases(3000); ++it) {
        for (int i = 0; i < h3::game::kHeroCount; ++i) {
            heroes[size_t(i)].flags = uint32_t(r()) & (r() % 2 ? 0x20000u : 0xffffffffu);
            WriteHero(g + nt::kHeroes + h3::game::kHeroStateSize * size_t(i), heroes[size_t(i)]);
        }
        NewMapPlayers players = ReadPlayers(g);
        for (PlayerState& p : players) {
            p.heroCount = int8_t(r() % 3 == 0 ? 0 : r() % 9);
            p.townCount = int8_t(r() % 3 == 0 ? 0 : r() % 5);
            for (int32_t& t : p.tavernHeroes)
                t = r() % 4 == 0 ? -1 : r() % 20 == 0 ? -int32_t(2 + r() % 5) : r() % 40 == 0 ? 200 : int32_t(r() % 156);
        }
        std::array<uint8_t, kPlayerCount> isDead;
        for (uint8_t& d : isDead) d = uint8_t(r());
        std::array<uint8_t, h3::game::kHeroCount> owner;
        for (uint8_t& o : owner) o = uint8_t(r());
        GameDate date{uint16_t(r()), uint16_t(r()), uint16_t(r())};
        WritePlayers(g, players);
        std::memcpy(g + nt::kIsDead, isDead.data(), 8);
        std::memcpy(g + nt::kDate, &date, 6);
        std::memcpy(g + nt::kHeroOwner, owner.data(), owner.size());
        const NewMapPlayers before = players;
        if (ReleaseTavernHeroes(players, isDead, date, owner, heroes) == kNotReproduced) {
            ++skipped;
            continue;
        }
        run.Run(g, nt::kDead, nt::kRecruits, uint32_t(uintptr_t(g + 0x20b0e)));
        std::string d = ComparePlayers(g, players);
        if (d.empty() && std::memcmp(isDead.data(), g + nt::kIsDead, 8) != 0) d = "isDead";
        if (d.empty() && std::memcmp(&date, g + nt::kDate, 6) != 0) d = "date";
        if (d.empty() && std::memcmp(owner.data(), g + nt::kHeroOwner, owner.size()) != 0) d = "heroOwner";
        if (!d.empty() && bad++ < 5) test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ": " + d);
        ++runs;
        for (int p = 0; p < kPlayerCount; ++p) {
            dead += isDead[size_t(p)];
            for (int k = 0; k < 2; ++k) {
                const int32_t t = before[size_t(p)].tavernHeroes[size_t(k)];
                if (t < 0) continue;
                released += players[size_t(p)].tavernHeroes[size_t(k)] == -1;
                kept += players[size_t(p)].tavernHeroes[size_t(k)] == t;
            }
        }
    }
    std::printf("  %d runs (%d not reproduced): %d dead players, %d tavern heroes released, %d kept\n", runs, skipped,
                dead, released, kept);
    CHECK_EQ(bad, 0);
}
