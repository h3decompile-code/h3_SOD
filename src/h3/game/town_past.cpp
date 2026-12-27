#include "h3/game/town_past.h"

#include <cstdint>
#include <cstring>

#include "h3/game/town_data.h"
#include "h3/res/exe_image.h"

namespace h3::game {

namespace {
const res::ExeImage* g_exe = nullptr;
TownPastTables g_tables;

constexpr int32_t kTypeLimit = 128;          // the signed byte's 0..127
constexpr uint32_t kHordeRowBytes = 0x20;    // 4 entries of 8 bytes
constexpr uint32_t kHordeEntryBytes = 8;
constexpr uint32_t kHordeBonus = 4, kHordeDwelling = 6;
constexpr uint32_t kSiloRowBytes = 7 * 4;    // 7 resources

std::optional<uint32_t> Dword(uint32_t va) {
    if (!g_exe) return std::nullopt;
    const uint8_t* p = g_exe->At(va, 4);
    if (!p) return std::nullopt;
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
}  // namespace

ScopedTownPastTables::ScopedTownPastTables(const res::ExeImage& exe, const TownPastTables& tables)
    : previousExe_(g_exe), previous_(g_tables) {
    g_exe = &exe;
    g_tables = tables;
}

ScopedTownPastTables::~ScopedTownPastTables() {
    g_exe = previousExe_;
    g_tables = previous_;
}

const res::ExeImage* RegisteredTownPastExe() { return g_exe; }

std::optional<int32_t> TownCreatureAt(int32_t type, int32_t index) {
    const int64_t flat = int64_t(type) * kTownCreatureCount + index;
    if (flat < 0 || flat >= int64_t(kTypeLimit) * kTownCreatureCount) return std::nullopt;
    if (flat < int64_t(kTownTypeCount) * kTownCreatureCount)
        return kTownCreatures[size_t(flat / kTownCreatureCount)][size_t(flat % kTownCreatureCount)];
    const std::optional<uint32_t> v = Dword(g_tables.dwellingType + uint32_t(flat) * 4);
    if (!v) return std::nullopt;
    return int32_t(*v);
}

std::optional<HordeEffectWords> PastHordeEffect(int32_t type, int32_t slot) {
    if (type < kTownTypeCount || type >= kTypeLimit || slot < 0 || slot > 3) return std::nullopt;
    const std::optional<uint32_t> v =
        Dword(g_tables.hordes + uint32_t(type) * kHordeRowBytes + uint32_t(slot) * kHordeEntryBytes + kHordeBonus);
    if (!v) return std::nullopt;
    static_assert(kHordeDwelling == kHordeBonus + 2, "the two words are adjacent");
    return HordeEffectWords{int16_t(uint16_t(*v)), int16_t(uint16_t(*v >> 16))};
}

std::optional<int32_t> NativeTerrainAt(int32_t town) {
    if (!g_exe) return std::nullopt;
    const int64_t va = int64_t(g_tables.nativeTerrain) + (int64_t(town) + 1) * 4;
    if (va < 0 || va > int64_t(UINT32_MAX) - 4) return std::nullopt;
    const uint8_t* p = g_exe->AtConstant(uint32_t(va), 4);
    if (!p) return std::nullopt;
    int32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

std::optional<uint8_t> HeroClassTailByte(int64_t offset) {
    if (!g_exe || offset < kHeroClassTailFirst || offset >= kHeroClassTailEnd) return std::nullopt;
    const uint8_t* p = g_exe->At(g_tables.heroClasses + uint32_t(offset), 1);
    if (!p) return std::nullopt;
    return *p;
}

std::optional<uint8_t> TerrainMusicPastByte(int32_t index) {
    constexpr int32_t kFirst = -0x44, kEnd = 0x100, kTableBytes = 12;
    if (!g_exe || index < kFirst || index >= kEnd || (index >= 0 && index < kTableBytes)) return std::nullopt;
    struct Span {
        int32_t from, to;  // [from, to) from the table's start
    };
    // The run-time globals (written by the game: their bytes are state, not data).
    constexpr Span kWritten[] = {
        {-0x04, 0x00},  // g_pendingTownBuild
        {0x0c, 0x14},   // g_deferObjDrawX, g_deferObjDrawY
        {0x98, 0xa1},   // g_mapWidth, g_mapHeight, g_foregroundApp
        {0xa8, 0xac},   // g_screenScroll
        {0xbc, 0xc0},   // the RTTI type descriptors' spare words (the undecorated name cache)
        {0xcc, 0xd0},
    };
    for (const Span& s : kWritten)
        if (index >= s.from && index < s.to) return std::nullopt;
    const uint8_t* p = g_exe->At(uint32_t(int64_t(g_tables.terrainMusic) + index), 1);
    if (!p) return std::nullopt;
    return *p;
}

std::optional<std::array<int32_t, 4>> Generator4CreaturesPast(int32_t subtype) {
    constexpr int32_t kRow = 16, kRows = 2, kFirst = -128, kEnd = 123;
    if (!g_exe || subtype < kFirst || subtype >= kEnd || (subtype >= 0 && subtype < kRows)) return std::nullopt;
    // Rows holding a word written at run time: lastMouseGridIndex, the two RTTI spare words.
    if (subtype == -102 || subtype == -8 || subtype == 65) return std::nullopt;
    const uint8_t* p = g_exe->At(uint32_t(int64_t(g_tables.generator4) + int64_t(subtype) * kRow), kRow);
    if (!p) return std::nullopt;
    std::array<int32_t, 4> out;
    std::memcpy(out.data(), p, sizeof out);
    return out;
}

std::optional<int32_t> PastSiloIncome(int32_t type, int32_t resource) {
    if (type < kTownTypeCount || type >= kTypeLimit || resource < 0 || resource > 6) return std::nullopt;
    const std::optional<uint32_t> v = Dword(g_tables.siloIncome + uint32_t(type) * kSiloRowBytes + uint32_t(resource) * 4);
    if (!v) return std::nullopt;
    return int32_t(*v);
}

}  // namespace h3::game
