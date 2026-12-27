// The static town tables a hacked town type reads past their 9 rows (QR-F-5, TH-Q1).
//
// A town's type is a signed byte (town+0x04, read with movsx everywhere). A save or map can hold 9..127, and the
// original indexes its type tables with it unchecked: g_dwellingType (int32[9][14]), s_constHordeEffects
// ({int32 creature, int16 bonus, int16 dwelling}[9][4]) and g_siloIncome (int32[9][7]) all lie in .data, followed by
// more initialised .data (the map buildings' table, the neutral town chances, strings), which nothing writes at run
// time in the reached range. The original then reads those bytes: deterministic, ported 1:1 from the exe file (the
// diff tests compare the results with the running image). A negative type reads before the tables (s_constHordeEffects'
// own rows, which town::initializeHordes rewrites at start-up, and run-time globals): refused here.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace h3::res {
class ExeImage;
}

namespace h3::game {

struct TownPastTables {
    // ENG addresses (the stands translate them with ref::ExeFor, the app with its Address()); Rus() for RUS.
    static constexpr uint32_t kEngDwellingType = 0x6747b4;  // g_dwellingType (GOG the same)
    static constexpr uint32_t kEngHordes = 0x6887f0;        // town::s_constHordeEffects (GOG 0x6887a0)
    static constexpr uint32_t kEngSiloIncome = 0x688f04;    // g_siloIncome (GOG 0x688eb4)
    static constexpr uint32_t kEngNativeTerrain = 0x6436a4; // s_townNativeTerrains (GOG 0x643694, .rdata), int32[10]
    static constexpr uint32_t kEngHeroClasses = 0x67d868;   // g_heroClassTraits (GOG the same), 18 rows of 0x40
    static constexpr uint32_t kEngTerrainMusic = 0x678330;  // g_terrainMusicIds (GOG the same), 9 bytes + 3 padding
    static constexpr uint32_t kEngGenerator4 = 0x677938;    // g_creatureGenerator4Types (GOG the same), int32[2][4]
    uint32_t dwellingType = kEngDwellingType;
    uint32_t hordes = kEngHordes;
    uint32_t siloIncome = kEngSiloIncome;
    uint32_t nativeTerrain = kEngNativeTerrain;
    uint32_t heroClasses = kEngHeroClasses;
    uint32_t terrainMusic = kEngTerrainMusic;
    uint32_t generator4 = kEngGenerator4;
    static TownPastTables Rus() {
        return TownPastTables{0x6737d4, 0x687810, 0x687f24, 0x64267c, 0x67c888, 0x677350, 0x676958};
    }
};

// The exe and the tables' addresses the readers below use; registered by the app and the stands for their lifetime.
class ScopedTownPastTables {
public:
    ScopedTownPastTables(const res::ExeImage& exe, const TownPastTables& tables);
    ~ScopedTownPastTables();
    ScopedTownPastTables(const ScopedTownPastTables&) = delete;
    ScopedTownPastTables& operator=(const ScopedTownPastTables&) = delete;

private:
    const res::ExeImage* previousExe_;
    TownPastTables previous_;
};

// The exe the readers below use now (nullptr: none registered); the diff stand checks it after each test.
const res::ExeImage* RegisteredTownPastExe();

// g_dwellingType[type][index] read flat (type * 14 + index) as the original does: the static table for a flat index in
// its 9 rows, else the exe's .data after it (type 9..127, any index that stays in the file's data). nullopt: before the
// table, or nothing registered / outside the file.
std::optional<int32_t> TownCreatureAt(int32_t type, int32_t index);

// s_constHordeEffects[type][slot] (8 bytes each, flat): the bonus word (+4) and the dwelling word (+6), for a type
// past the 9 rows (9..127: the .data after them). nullopt: a type 0..8 (use TownConstants::hordes), a negative type,
// nothing registered.
struct HordeEffectWords {
    int16_t bonus = 0;
    int16_t dwelling = 0;
};
std::optional<HordeEffectWords> PastHordeEffect(int32_t type, int32_t slot);

// g_siloIncome[type][resource] past the 9 rows (type 9..127): the .data after them. nullopt: a type 0..8 (use
// adv::kSiloIncome), a negative type, nothing registered.
std::optional<int32_t> PastSiloIncome(int32_t type, int32_t resource);

// townManager::getNativeTerrain's s_townNativeTerrains[town + 1] for any town (-1 none, 0..8; ADV-F33): the table,
// else the exe's constant data around it (.rdata, read only). nullopt: outside the constant data, or nothing
// registered.
std::optional<int32_t> NativeTerrainAt(int32_t town);

// The bytes right after g_heroClassTraits' 18 rows (QR-F-8: a class chance byte read past the table): the static
// reference pointers akHeroTraits / akHeroClassTraits / akSSkillTraits (0x67dce8..) and what follows, file-backed .data
// nothing writes (Diff_MapUniversityWindow compares them with the running image). `offset` counts from the table's
// start: kHeroClassTailFirst..kHeroClassTailEnd - 1 (what class 17 with a skill up to 71 reaches). nullopt: outside
// that, or nothing registered.
constexpr int64_t kHeroClassTailFirst = 18 * 0x40, kHeroClassTailEnd = kHeroClassTailFirst + 0x20;
std::optional<uint8_t> HeroClassTailByte(int64_t offset);

// g_terrainMusicIds[index] for an index past its 12 bytes or before it (ADV-F33: soundManager::setMusicVolume GOG
// 0x5994b0 reads m_lastTerrain unchecked, movzx byte). The .data there (GOG offsets from the table): g_deferObjDrawX /
// Y (+0x0c..+0x13), the trading post's three float[11] tables (+0x14..+0x97), g_mapWidth / g_mapHeight (+0x98..+0x9f),
// g_foregroundApp (+0xa0) and its padding, g_screenScroll (+0xa8), g_mapSizes (+0xac), the zlib version "1.1.3"
// (+0xb0), two RTTI type descriptors (+0xb8 bool's, +0xc8 TGzInflateBuf::TDataError's: the type_info vtable, the
// spare word +4 the runtime's name() caches into, the name), then g_heroSpecificAbilitiesImp (+0xf0); before it
// g_pendingTownBuild (-0x04) and the secondary skill float tables (-0x44..-0x05). The same layout in ENG, RUS and GOG.
// The file's byte where nothing writes (constants, padding, the descriptors' vtables and names); nullopt for the
// run-time globals (the draw deferral, the map size, the foreground flag, the scroll, the spare words, the pending
// build), outside -0x44..0xff, for 0..11 (the table: av::kTerrainMusicIds), or nothing registered.
// Diff_NewWeek_UserMaps measures the image's bytes there against the file after start-up and after the maps.
std::optional<uint8_t> TerrainMusicPastByte(int32_t index);

// g_creatureGenerator4Types[subtype]'s four creatures for a subtype past the 2 rows (ADV-F33: generator::initialize
// GOG 0x4b8860 indexes it with the subtype's signed byte, rows of 16 bytes). The .data around it (offsets from the
// table, the same in ENG, RUS and GOG): before it strings, g_recordCreators' function pointers, constant doubles and
// g_masteryTerrainCost; after it the object DEF name pointers and strings, the resource and town tables; the run-time
// words there are drawing's lastMouseGridIndex (-0x660, subtype -102) and the spare words of two RTTI type descriptors
// (-0x74 subtype -8, +0x414 subtype 65); from +0x7b0 (subtype 123: g_lastImHoverId) on, run-time globals. The file's
// four int32 for -128..-1 and 2..122 but those three; nullopt otherwise, or nothing registered. Diff_NewWeek_UserMaps
// compares the modelled rows with the running image.
std::optional<std::array<int32_t, 4>> Generator4CreaturesPast(int32_t subtype);

}  // namespace h3::game
