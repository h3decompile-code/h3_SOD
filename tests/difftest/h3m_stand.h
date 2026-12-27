#pragma once
// Shared pieces of the .h3m diff tests: image addresses, VC6 container access, the test map list, the image state for
// reading maps (MapStand) and the trait tables both sides read (TraitTables).
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

#include "difftest/mod_files.h"
#include "difftest/ref_image.h"
#include "test.h"
#include "h3/game/artifacts.h"
#include "h3/game/spells.h"
#include "h3/map/h3m_header.h"
#include "h3/map/h3m_io.h"
#include "h3/map/h3m_scenario.h"
#include "h3/mod/options.h"
#include "h3/res/loader.h"

namespace h3mtest {

using namespace h3::map;

namespace a {
constexpr ref::Addr kReadString = {0x4c5cd0, 0x4c5dd0};      // fastcall(file, std::string*) -> int
constexpr ref::Addr kReadLenString = {0x4858b0, 0x485f00};   // fastcall(out std::string*, file) -> std::string*
constexpr ref::Addr kHeaderCtor = {0x45a480, 0x45a890};      // thiscall NewSMapHeader()
constexpr ref::Addr kHeaderRead = {0x4c4050, 0x4c4150};      // thiscall(file, int campaignMapIndex) -> int
constexpr ref::Addr kContextFeatures = {0x699290, 0x6982b8}; // 4 x bitset<4>
constexpr ref::Addr kCampaignFlag = {0x69779c, 0x6967bc};    // u8
constexpr ref::Addr kMain = {0x699538, 0x698560};            // game* pH3Main
constexpr ref::Addr kInitGeneralText = {0x5b9460, 0x5b9540}; // fastcall() -> u8: genrltxt.txt
constexpr ref::Addr kLoadMap = {0x4c2110, 0x4c2210};         // thiscall game::loadMap(file) -> bool
constexpr ref::Addr kArtifactSpells = {0x4d95c0, 0x4d92d0};  // fastcall(bitset<70>* out, int artifact) -> out
constexpr ref::Addr kFullMapRead = {0x4fdce0, 0x4fda00};     // thiscall NewfullMap::read(file, size, under, version)
constexpr ref::Addr kPathfinder = {0x6992d4, 0x6982fc};      // searchArray* (closed by loadMap)
constexpr ref::Addr kArtifactsPtr = {0x660b68, 0x65fb98};    // H3ArtifactSetup* (144 x 0x20)
constexpr ref::Addr kSpellsPtr = {0x687fa8, 0x686fc8};       // H3Spell* (81 x 0x88)
constexpr ref::Addr kMapSize = {0x6783c8, 0x6773e8};         // 2 x i32
constexpr ref::Addr kArtMasksCtor = {0x44c8d0, 0x44d180};    // cdecl(): static ctor g_artifactSlotMasks
constexpr ref::Addr kArtCombosCtor = {0x44c630, 0x44cee0};   // cdecl(): static ctor g_combinationArtifactTable
constexpr ref::Addr kInitArtifacts = {0x44ca20, 0x44d2d0};   // fastcall() -> u8: InitializeArtifactTraitsTable
constexpr ref::Addr kInitSpells = {0x59e390, 0x59e520};      // fastcall() -> u8: InitializeSpellTraitsTable
constexpr ref::Addr kMapInit = {0x4fdb40, 0x4fd860};         // thiscall NewfullMap::init(int size, u8 underground)
constexpr ref::Addr kReadMapLayer = {0x4fe870, 0x4fe590};    // thiscall NewfullMap::readMapLayer(file, size, level)
constexpr ref::Addr kTileVision = {0x698a48, 0x697a68};      // u8* pH3TileVision
constexpr size_t kFullMapSize = 0xF5C;                       // NewfullMap
constexpr uint32_t kMapInfo = 0x1f86c;                       // pH3Main->mapInfo
constexpr uint32_t kMapKind = 0x1f698;                       // i32: 0 RoE, 1 AB, 2 SoD
constexpr size_t kGameSize = 0x4E7D0;
}  // namespace a

inline uint32_t U32At(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
inline const uint8_t* Ptr(const uint8_t* p) { return reinterpret_cast<const uint8_t*>(uintptr_t(U32At(p))); }
inline std::string VcStr(const uint8_t* s) {  // VC6 std::string: +4 ptr, +8 length
    const char* p = reinterpret_cast<const char*>(Ptr(s + 4));
    return p ? std::string(p, U32At(s + 8)) : std::string();
}

// offset: the sample's first map (another eighth of the maps; Diff_ObjectVisits_Quests).
// extra (sampled run only, 1..7): another eighth (the maps from that index on, every 8th) appended after the usual
// ones, so the usual maps keep their indices (and their per-map seeds).
inline std::vector<std::filesystem::path> MapFiles(const std::string& game, size_t offset = 0, size_t extra = 0) {
    std::vector<std::filesystem::path> maps;
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(game + "/Maps", ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
        if (it->is_regular_file() && _stricmp(it->path().extension().string().c_str(), ".h3m") == 0) maps.push_back(it->path());
    if (test::Full()) return maps;
    std::vector<std::filesystem::path> out;
    for (size_t i = offset; i < maps.size(); i += 8) out.push_back(maps[i]);  // every 8th map unless H3_FULL
    if (extra && extra != offset % 8)
        for (size_t i = extra; i < maps.size(); i += 8) out.push_back(maps[i]);
    return out;
}

template <class T>
inline T* At(uint32_t va) { return reinterpret_cast<T*>(uintptr_t(va)); }

// Image state for reading maps: LODs and the resource manager (genrltxt for "Old map format"), resource mode 3, context
// features {1,3,5,0xF}, no campaign; pH3Main points at a zeroed game object (Use switches it). Our side gets genrltxt
// line 431 in ctx.
struct MapStand {
    explicit MapStand(const std::string& game) : gameObj(a::kGameSize, 0) {
        ref::InitRefLods(game + "/Data");
        ref::InitRefResourceManager();
        ref::SetRefMode(3);
        generalText = ref::CallFast<uint8_t>(a::kInitGeneralText) == 1;
        const uint32_t features[4] = {1, 3, 5, 0xF};
        std::memcpy(At<void>(a::kContextFeatures), features, 16);
        *At<uint8_t>(a::kCampaignFlag) = 0;
        Use(gameObj.data());
        set.Open(game + "/Data");
        rc.cache = &cache;
        rc.lods = &set;
        rc.mode = 3;
        modfiles::Use(hdFiles, rc);
        gen = h3::res::LoadTextFileCached(rc, "genrltxt.txt");
        if (gen && gen->text.Count() > 431) ctx.oldFormatText = gen->text.Line(431);
    }
    ~MapStand() {
        if (gen) cache.Release(gen);
        // initializeGeneralText keeps genrltxt.txt cached (ref 1): release it so later tests start with a clean image
        // cache.
        for (int guard = 0; guard < 100; ++guard) {
            void* item = nullptr;
            for (const ref::RefCacheEntry& e : ref::RefCacheItems())
                if (_stricmp(e.key.c_str(), "genrltxt.txt") == 0) item = e.item;
            if (!item) break;
            ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(item))[1], item);
        }
        Use(nullptr);
    }
    static void Use(uint8_t* game) {
        const uint32_t p = uint32_t(uintptr_t(game));
        std::memcpy(At<void>(a::kMain), &p, 4);
    }
    bool Ready() const { return generalText && gen != nullptr; }

    std::vector<uint8_t> gameObj;
    bool generalText = false;
    h3::res::LodSet set;
    h3::res::ResourceCache cache;
    h3::res::ResourceContext rc;
    h3::res::FileOverlay hdFiles;  // an option run with CommonFiles
    h3::res::TextFileResource* gen = nullptr;
    HeaderReadContext ctx;
};

// The image's trait tables (through the pointers loadMap uses) and our copies of the fields loadMap reads.
struct TraitTables {
    TraitTables() : arts(h3::game::kArtifactCount), spells(h3::game::kSpellCount) {
        artTable = Ptr(reinterpret_cast<const uint8_t*>(uintptr_t(uint32_t(a::kArtifactsPtr))));
        spellTable = Ptr(reinterpret_cast<const uint8_t*>(uintptr_t(uint32_t(a::kSpellsPtr))));
        artSaved.assign(artTable, artTable + h3::game::kArtifactCount * 0x20);
        spellSaved.assign(spellTable, spellTable + h3::game::kSpellCount * 0x88);
        Pull();
    }
    ~TraitTables() {
        std::memcpy(const_cast<uint8_t*>(artTable), artSaved.data(), artSaved.size());
        std::memcpy(const_cast<uint8_t*>(spellTable), spellSaved.data(), spellSaved.size());
    }
    void Pull() {
        for (size_t i = 0; i < arts.size(); ++i) {
            const uint8_t* e = artTable + i * 0x20;
            arts[i].comboIndex = int32_t(U32At(e + 0x14));
            arts[i].disabled = e[0x1c];
            arts[i].grantsSpells = e[0x1d];
        }
        for (size_t i = 0; i < spells.size(); ++i) {
            const uint8_t* e = spellTable + i * 0x88;
            spells[i].flags = U32At(e + 0x0c);
            spells[i].level = int32_t(U32At(e + 0x18));
            spells[i].school = U32At(e + 0x1c);
        }
    }
    // Random values of the fields loadMap and markArtifactSpells read, in the image and in ours.
    void Randomize(std::mt19937& rng) {
        uint8_t* at = const_cast<uint8_t*>(artTable);
        uint8_t* st = const_cast<uint8_t*>(spellTable);
        for (size_t i = 0; i < arts.size(); ++i) {
            uint8_t* e = at + i * 0x20;
            const int32_t combo = rng() % 3 == 0 ? int32_t(rng() % 12) : -1;
            std::memcpy(e + 0x14, &combo, 4);
            e[0x1c] = uint8_t(rng() % 8 == 0);
            e[0x1d] = uint8_t(rng() % 4 == 0);
        }
        for (size_t i = 0; i < spells.size(); ++i) {
            uint8_t* e = st + i * 0x88;
            const uint32_t flags = (U32At(e + 0x0c) & ~0x2000u) | (rng() % 5 == 0 ? 0x2000u : 0);
            const int32_t level = int32_t(rng() % 6);
            const uint32_t school = rng() % 16;
            std::memcpy(e + 0x0c, &flags, 4);
            std::memcpy(e + 0x18, &level, 4);
            std::memcpy(e + 0x1c, &school, 4);
        }
        Pull();
    }

    const uint8_t* artTable;
    const uint8_t* spellTable;
    std::vector<uint8_t> artSaved, spellSaved;
    std::vector<h3::game::ArtifactInfo> arts;
    std::vector<h3::game::SpellInfo> spells;
};

// File offset of the map body (after the data of game::loadMap) by our reader; the trait tables do not change it.
inline bool BodyOffset(const std::vector<uint8_t>& bytes, MapHeader& h, size_t& offset) {
    static const std::vector<h3::game::ArtifactInfo> arts(h3::game::kArtifactCount);
    static const std::vector<h3::game::SpellInfo> spells(h3::game::kSpellCount);
    MemoryMapFile f(bytes);
    ScenarioState s;
    ScenarioReadContext c;
    c.artifacts = &arts;
    c.spells = &spells;
    if (ReadScenario(f, h, s, c) != ScenarioResult::Ok) return false;
    offset = f.Position();
    return true;
}

namespace t {
constexpr ref::Addr kReadObjectType = {0x503dd0, 0x503ac0};  // thiscall NewfullMap::readObjectType(file, CObjectType*)
constexpr ref::Addr kInitObjTypes = {0x41b6b0, 0x41b5c0};    // fastcall() -> void: InitializeAdvObjectTypeTraitsTable
constexpr ref::Addr kInitAdvObjNames = {0x5b9640, 0x5b9720}; // fastcall() -> u8: objnames.txt -> 232 char*
constexpr ref::Addr kObjSettings = {0x660428, 0x65f458};     // GlobalObjectSettings* (232 x 0x10, objectID at +8)
constexpr ref::Addr kObjNames = {0x6a7a54, 0x6a6a6c};        // char* [232]
}  // namespace t

inline std::vector<std::string> g_messages;
inline int __stdcall RecordMessageBox(void*, const char* text, const char* caption, unsigned) {
    g_messages.push_back(std::string(caption ? caption : "") + "|" + (text ? text : ""));
    return 1;
}

// Releases a text the image keeps in its resource cache (vtable slot 1 until the key is gone).
inline void PurgeRefCache(const char* key) {
    for (int guard = 0; guard < 100; ++guard) {
        void* item = nullptr;
        for (const ref::RefCacheEntry& e : ref::RefCacheItems())
            if (_stricmp(e.key.c_str(), key) == 0) item = e.item;
        if (!item) return;
        ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(item))[1], item);
    }
}

inline uint64_t U64At(const uint8_t* p) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}

}  // namespace h3mtest
