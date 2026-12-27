// Diff test of the whole game::newMap (h3/map/newmap.*, spec re/notes/h3m.md §13): on every user map the image runs
// its own game::newMap(file, heroes, NULL, mapKind) on a game object made by game::game, our NewMap runs from the same
// state, and everything the steps write is compared afterwards — the header, the scenario data and hero setups, the
// cells and visibility, the templates, DEFs and objects, the library index, every map and game list (quests with
// setDefaultText's targets), the timed events, the 156 heroes, the towns, the players, the event records, the object
// lists of randomizeEvents, the town name pools, the grail, date, isDead, bonuses, merchant, rumour, aiExamineMap's
// statistics, sRand's seed, the message boxes and the RNG.
//
// Each map starts from the same state on both sides: no template DEFs, the game lists emptied, fresh hero records,
// a fresh scenario, then game::setupOrigData on both sides, then what the lobby sets (town types, lobby heroes, human
// flags and names, difficulty, handicaps, bonuses, the chosen heroes, the header's "generate hero" bytes as the lobby
// read them, the map kind before newMap). Our side runs first; a map it does not reproduce is not run on the image.
// The image's processOnMapTowns is called through a thunk that fills the stack under it with a pattern first (the
// town prototype is a stack local: the fields town::town does not set come from there); ours gets the same pattern.
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "difftest/coverage.h"
#include "difftest/e2e_stand.h"
#include "difftest/save_stand.h"
#include "difftest/whole_compare.h"
#include "difftest/h3m_load_stand.h"
#include "difftest/h3m_objects_stand.h"
#include "difftest/h3m_stand.h"
#ifdef H3_HD_STAND
#include "difftest/hd_marks.h"
#endif
#include "difftest/rng_trace.h"
#include "h3/map/player_record.h"
#include "h3/game/database.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/map/game_setup.h"
#include "h3/adv/new_day.h"
#include "h3/map/newmap.h"
#include "h3/res/def.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::map;
using h3::game::HeroState;
using h3::game::TownState;
using h3mtest::At;
using h3mtest::I32At;
using h3mtest::Ptr;
using h3mtest::U32At;
using h3mtest::VcStr;

namespace {

namespace nm {
constexpr ref::Addr kNewMap = {0x4bfb30, 0x4bfc30};          // thiscall game::newMap(file, heroes, campaign, mapKind)
constexpr ref::Addr kTownProcess = {0x4ca730, 0x4ca830};     // thiscall game::processOnMapTowns()
constexpr ref::Addr kSetupOrigData = {0x4bee60, 0x4bef60};   // thiscall game::setupOrigData()
constexpr ref::Addr kInitBanks = {0x47a460, 0x47aae0};       // fastcall() -> u8: initializeCreatureBankTraits
constexpr ref::Addr kInitCreatures = {0x47abc0, 0x47b240};
constexpr ref::Addr kInitHeroes = {0x4e6850, 0x4e6530};
constexpr ref::Addr kInitClasses = {0x4e69d0, 0x4e66b0};
constexpr ref::Addr kInitSpecs = {0x4d7410, 0x4d7120};
constexpr ref::Addr kInitBallistics = {0x4d74b0, 0x4d71c0};
constexpr ref::Addr kInitTexts[] = {{0x5b9680, 0x5b9760}, {0x5b96e0, 0x5b97c0}, {0x5b9730, 0x5b9810},
                                    {0x5ba030, 0x5ba110}, {0x4b8110, 0x4b8220}};
const char* const kTextFiles[] = {"restypes.txt", "plcolors.txt", "priskill.txt", "Arraytxt.txt", "randtvrn.txt"};
constexpr ref::Addr kGameData = {0x4eb810, 0x4eb4f0};        // fastcall initializeGameData()
constexpr ref::Addr kTownNames = {0x5b9970, 0x5b9a50};       // fastcall initializeTownNameText() -> u8
constexpr ref::Addr kBuildingCosts = {0x5c18c0, 0x5c1ca0};   // fastcall town::initializeBuildingCostsTables() -> u8
constexpr ref::Addr kNameCtor = {0x50c8d0, 0x50c5a0};        // thiscall H3IndexVector::H3IndexVector(min, max)
constexpr ref::Addr kNamePools = {0x6971f0, 0x696210};       // H3IndexVector[9]
constexpr ref::Addr kNameTable = {0x6a60b0, 0x6a50c8};       // char*[144]
constexpr ref::Addr kNameTablePtr = {0x6a7df4, 0x6a6e0c};    // H3TextTable* (townname.txt)
constexpr ref::Addr kGeneralText = {0x6a5dc4, 0x6a4ddc};     // genrltxt resource: lines at +0x20
constexpr ref::Addr kAdvManager = {0x6992b8, 0x6982e0};
constexpr ref::Addr kLobbyHeroes = {0x69fb80, 0x69eb9c};     // i32[8]
constexpr ref::Addr kLobbyBonus = {0x69fc54, 0x69ec70};      // i32[8]
constexpr ref::Addr kActivePlayer = {0x69ccfc, 0x69bd20};    // playerData*
constexpr ref::Addr kCurrentPlayer = {0x69ccf4, 0x69bd18};   // i32
constexpr ref::Addr kReplaying = {0x696a54, 0x695a74};       // u8
constexpr ref::Addr kPerDay = {0x4c7ca0, 0x4c7da0};          // thiscall game::perDay()
constexpr ref::Addr kHoldWeekMonth = {0x697308, 0x696328};   // i32: perDay skips perWeek/perMonth when set
constexpr ref::Addr kWeekType = {0x6977a0, 0x6967c0}, kWeekCreature = {0x69844c, 0x69746c};
constexpr ref::Addr kMonthType = {0x698884, 0x6978a4}, kMonthCreature = {0x697798, 0x6967b8};
constexpr ref::Addr kNetwork1 = {0x6977d8, 0x6967f8};        // sendMapChange sends when both are set
constexpr ref::Addr kNetwork2 = {0x69959c, 0x6985c4};
constexpr ref::Addr kCampaignFlag = {0x69779c, 0x6967bc};
constexpr ref::Addr kNewMapFlag = {0x698450, 0x697470};
constexpr ref::Addr kLastSeed = {0x67fbe4, 0x67ebec};        // sRand's seed
constexpr ref::Addr kTerrainStats = {0x6818b0, 0x6808b8};    // aiExamineMap: double[4]
constexpr ref::Addr kShroudVtable = {0x63df7c, 0x63cf5c};
constexpr ref::Addr kShowHeroVtable = {0x63df4c, 0x63cf2c};
// Game object fields.
constexpr uint32_t kShrines = 0x04, kDisabledSpells = 0x4a, kBannedSkills = 0x4e658, kRumours = 0x4e648;
constexpr uint32_t kPlayers = 0x20ad0, kPlayerSize = 0x168, kHeroOwner = 0x4df18, kHiredBy = 0x4dfb4;
constexpr uint32_t kCampaignMapIndex = 0x1f45a, kBigCampaignIndex = 0x1f45c, kPlayerCountByte = 0x1f634;
constexpr uint32_t kIsDead = 0x1f636, kDate = 0x1f63e, kMerchant = 0x1f664, kGrail = 0x1f690, kMapKind = 0x1f698;
constexpr uint32_t kTutorial = 0x1f69d, kHandicap = 0x1f6a8, kTownType = 0x1f6b0, kDifficulty = 0x1f6d8;
constexpr uint32_t kHeroMaybe = 0x1f844, kBonus = 0x1f864, kTowns = 0x21610, kRandomArts = 0x4e224;
constexpr uint32_t kRumourText = 0x4e419, kCannedUsed = 0x4e546, kRecords = 0x4e7ac, kObelisks = 0x4e3e8;
constexpr uint32_t kBlackMarkets = 0x1f680, kUniversities = 0x4e3c8, kBanks = 0x4e3d8;
constexpr uint32_t kTwoWay = 0x4e67c, kOneWay = 0x4e6fc, kWhirlpools = 0x4e77c, kGates = 0x4e78c, kGateIds = 0x4e79c;
}  // namespace nm

bool Eng() { return ref::CurrentBuild() != ref::Build::Rus; }
void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
uint8_t* PlayerAt(uint8_t* g, int p) { return g + nm::kPlayers + nm::kPlayerSize * size_t(p); }
uint8_t* HeroAt(uint8_t* g, int i) { return g + h3::game::kGameHeroes + size_t(i) * h3::game::kHeroStateSize; }

template <class T>
struct Saved {
    T* p;
    T v;
    explicit Saved(ref::Addr a) : p(At<T>(a)), v(*p) {}
    ~Saved() { *p = v; }
};

void PutVcStr(uint8_t* s, const std::string& v) {
    if (VcStr(s) != v) ref::CallThis<void*>(h3mtest::o::kStrAssign, static_cast<void*>(s), v.c_str(), unsigned(v.size()));
}

// --- the image's newMap under SEH, with the town-prototype thunk ---

uint8_t g_pattern = 0;

// Fills the stack below the caller with v.
__declspec(noinline) void FillStack(uint8_t v) {
    volatile uint8_t buf[0x3000];
    for (size_t i = 0; i < sizeof buf; ++i) buf[i] = v;
}

// newMap's CALL processOnMapTowns goes here: the stack under it is filled with the pattern first.
void __fastcall TownsThunk(void* g, void*) {
    cov::Visit(uint32_t(nm::kTownProcess));  // before the pattern (coverage.h)
    FillStack(g_pattern);
    ref::CallThis<void>(nm::kTownProcess, g);
}

// The offset of newMap's CALL rel32 to `target` within [from, to); 0 if none.
uint32_t FindCall(uint32_t target, uint32_t from, uint32_t to) {
    const uint8_t* f = At<uint8_t>(nm::kNewMap);
    for (uint32_t off = from; off + 5 <= to; ++off) {
        if (cov::Byte(uint32_t(nm::kNewMap) + off) != 0xE8) continue;
        int32_t rel;
        std::memcpy(&rel, f + off + 1, 4);
        if (uint32_t(nm::kNewMap) + off + 5 + uint32_t(rel) == target) return off;
    }
    return 0;
}

class TownsCallPatch {
public:
    TownsCallPatch() {
        off_ = FindCall(nm::kTownProcess, 0x177, 0x1e2);
        if (!off_) return;
        uint8_t* p = At<uint8_t>(nm::kNewMap) + off_;
        std::memcpy(saved_, p, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&TownsThunk) - (uint32_t(nm::kNewMap) + off_ + 5));
        std::memcpy(p + 1, &rel, 4);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    ~TownsCallPatch() {
        if (!off_) return;
        std::memcpy(At<uint8_t>(nm::kNewMap) + off_, saved_, 5);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    bool Ok() const { return off_ != 0; }

private:
    uint32_t off_ = 0;
    uint8_t saved_[5] = {};
};

// The call under SEH: false if the image faulted.
bool GuardedNewMap(uint8_t* g, MapFile* file, const int32_t* heroes, int32_t mapKind) {
    __try {
        ref::CallThis<void>(nm::kNewMap, static_cast<void*>(g), file, heroes, static_cast<void*>(nullptr), mapKind);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The library (NewfullMap+0xDC: 232 VC6 vectors) keeps its old headers after the scope (see Diff_NewMapTail): the
// steps append templates to it and the next map's loadMap would see them.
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

TownState PatternTown(uint8_t v) {
    uint8_t raw[h3::game::kTownStateSize];
    std::memset(raw, v, sizeof raw);
    TownState t;
    h3::game::TownFromBytes(raw, t);
    return t;
}

// --- the stand ---

struct Stand {
    h3mtest::MapStand st;
    h3::res::ExeImage exe;
    h3::game::GameDatabase db;
    h3::game::HeroConstants heroConsts;
    h3::game::HeroLevelConstants levelConsts;
    h3::game::TownConstants townConsts;
    std::vector<const char*> townNames;
    std::unique_ptr<h3mtest::LoadMapStand> ls;
    std::vector<uint8_t> adv;
    uint32_t savedAdv = 0;
    QuestTexts questTexts;
    std::vector<std::string> canned, general;
    std::array<std::string, 10> terrains;
    bool banks = false;
    bool ok = false;

    Stand() : st(test::OriginalDir()), adv(0x400, 0) {
        if (!st.Ready()) return;
        ls = std::make_unique<h3mtest::LoadMapStand>(st);
        if (!ls->Ready()) return;
        if (!exe.Open(ref::ExePath())) return;
        using namespace h3::game;
        if (!LoadEarlySetupData(st.rc, exe, ref::ExeFor<ExeLayout>(), db, false)) return;
        if (!LoadHeroConstants(exe, ref::ExeFor<HeroExeData>(), heroConsts)) return;
        if (!LoadHeroLevelConstants(exe, ref::ExeFor<HeroLevelExeData>(), levelConsts)) return;
        for (ref::Addr init : {nm::kInitCreatures, nm::kInitHeroes, nm::kInitClasses, nm::kInitSpecs, nm::kInitBallistics})
            if (ref::CallFast<uint8_t>(init) != 1) return;
        for (ref::Addr init : nm::kInitTexts)
            if (ref::CallFast<uint8_t>(init) != 1) return;
        if (ref::CallFast<uint8_t>(nm::kBuildingCosts) != 1) return;
        ref::CallFast<void>(nm::kGameData);
        if (!LoadTownConstants(exe, ref::ExeFor<TownExeData>(), db.buildingCosts, townConsts)) return;
        if (ref::CallFast<uint8_t>(nm::kTownNames) != 1) return;
        townNames = db.texts.Table(TextTableId::TownNames).a;
        for (int k = 0; k < kTownTypeCount; ++k) {
            uint8_t* v = At<uint8_t>(nm::kNamePools) + 0x18 * k;
            if (U32At(v + 0xc) == 0) ref::CallThis<void*>(nm::kNameCtor, static_cast<void*>(v), 0, 15);
        }
        banks = ref::CallFast<uint8_t>(nm::kInitBanks) != 0;
        if (!banks) return;
        uint32_t* slot = At<uint32_t>(nm::kAdvManager);
        savedAdv = *slot;
        *slot = uint32_t(uintptr_t(adv.data()));
        Put32(adv.data() + 0x5c, uint32_t(uintptr_t(ls->fm)));
        // Our texts from our loaders.
        const GameTexts& t = db.texts;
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
        for (int b = 0; b < 11; ++b) at += size_t(kArrayTextBlocks[b].count);
        for (int k = 0; k < 9; ++k) questTexts.directions[size_t(k)] = arr[at + size_t(k)];
        at += 9;
        for (int k = 0; k < 10; ++k) terrains[size_t(k)] = arr[at + size_t(k)];
        ok = true;
    }
    ~Stand() {
        if (savedAdv) *At<uint32_t>(nm::kAdvManager) = savedAdv;
        ls.reset();
        h3mtest::PurgeRefCache("HeroSpec.txt");
        for (const char* f : nm::kTextFiles) h3mtest::PurgeRefCache(f);
        h3mtest::PurgeRefCache("townname.txt");
        if (banks) h3mtest::PurgeRefCache("crbanks.txt");
        std::memset(At<void>(nm::kNameTable), 0, 144 * 4);
        *At<uint32_t>(nm::kNameTablePtr) = 0;
    }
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
        t.constants = &heroConsts;
        return t;
    }
};

// Both sides without template DEFs: ours released, the image's released through their vtables.
void ResetDefs(Stand& s, MapObjects& ours) {
    for (h3::res::Def* d : ours.templateDefs)
        if (d) s.st.cache.Release(d);
    ours.templateDefs.clear();
    uint8_t* fm = s.ls->fm;
    const h3mtest::ImageVec dv = h3mtest::Vec(fm + 0x20, 4);
    for (size_t i = 0; i < dv.count; ++i)
        if (uint8_t* r = const_cast<uint8_t*>(Ptr(dv.At(i, 4))))
            ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(r))[1], static_cast<void*>(r));
    std::memcpy(fm + 0x28, fm + 0x24, 4);
}

// --- the image's state from ours, and the comparisons ---

void WriteHero(uint8_t* e, const HeroState& h) {
    using namespace h3::game;
    uint8_t buf[kHeroStateSize];
    std::memcpy(buf, e, sizeof buf);
    HeroToBytes(h, buf);
    std::memcpy(e, buf, kHeroBiographyOffset);
    std::memcpy(e + kHeroBiographyOffset + 16, buf + kHeroBiographyOffset + 16, kHeroStateSize - kHeroBiographyOffset - 16);
    PutVcStr(e + kHeroBiographyOffset, h.biography);
}

// The players' fields into the image: the modelled ones, the town lists and an empty shipyard list.
void WritePlayers(uint8_t* g, const NewMapGame& game) {
    for (int p = 0; p < kPlayerCount; ++p) {
        uint8_t* e = PlayerAt(g, p);
        const PlayerState& o = game.players[size_t(p)];
        e[0] = uint8_t(o.owner);
        e[1] = uint8_t(o.heroCount);
        Put32(e + 4, uint32_t(o.currentHero));
        for (int k = 0; k < 8; ++k) Put32(e + 8 + 4 * k, uint32_t(o.heroes[size_t(k)]));
        Put32(e + 0x28, uint32_t(o.tavernHeroes[0]));
        Put32(e + 0x2c, uint32_t(o.tavernHeroes[1]));
        Put32(e + 0x34, uint32_t(o.aiType));
        e[0x3e] = uint8_t(o.townCount);
        e[0x3f] = uint8_t(o.currentTown);
        std::memcpy(e + 0x40, game.playerTowns[size_t(p)].towns.data(), kPlayerTownCapacity);
        std::memset(e + 0x8c, 0, 16);
        for (int k = 0; k < 7; ++k) Put32(e + 0x9c + 4 * k, uint32_t(o.resources[size_t(k)]));
        for (int k = 0; k < 7; ++k) Put32(e + 0x108 + 4 * k, uint32_t(o.income[size_t(k)]));
        std::memcpy(e + 0xcc, o.name.data(), kPlayerNameSize);
        e[0xe2] = o.human;
        Put32(e + 0xe8, o.combinations);
    }
}

std::string ComparePoints(const uint8_t* vec, const std::vector<uint32_t>& ours, const std::string& what) {
    const h3mtest::ImageVec v = h3mtest::Vec(vec, 4);
    if (v.count != ours.size()) return what + " count";
    for (size_t i = 0; i < v.count; ++i)
        if ((U32At(v.At(i, 4)) ^ ours[i]) & kPointMask) return what + " " + std::to_string(i);
    return {};
}

std::string ComparePlayers(uint8_t* g, const NewMapGame& game) {
    for (int p = 0; p < kPlayerCount; ++p) {
        const uint8_t* e = PlayerAt(g, p);
        const PlayerState& b = game.players[size_t(p)];
        std::string w;
        if (int8_t(e[0]) != b.owner || int8_t(e[1]) != b.heroCount || I32At(e + 4) != b.currentHero) w += " id/heroes";
        for (int k = 0; k < 8; ++k)
            if (I32At(e + 8 + 4 * k) != b.heroes[size_t(k)]) w += " hero list";
        if (I32At(e + 0x28) != b.tavernHeroes[0] || I32At(e + 0x2c) != b.tavernHeroes[1]) w += " tavern";
        if (I32At(e + 0x34) != b.aiType) w += " aiType";
        if (int8_t(e[0x3e]) != b.townCount || int8_t(e[0x3f]) != b.currentTown) w += " towns";
        const PlayerTowns& pt = game.playerTowns[size_t(p)];
        if (pt.count != b.townCount) w += " town count mirror";
        for (int k = 0; k < pt.count && k < kPlayerTownCapacity; ++k)
            if (int8_t(e[0x40 + k]) != pt.towns[size_t(k)]) w += " town list";
        for (int k = 0; k < 7; ++k)
            if (I32At(e + 0x9c + 4 * k) != b.resources[size_t(k)]) w += " resources";
        if (std::memcmp(e + 0xcc, b.name.data(), kPlayerNameSize) != 0) w += " name";
        if (e[0xe2] != b.human) w += " human";
        if (U32At(e + 0xe8) != b.combinations) w += " combinations";
        const std::string sy = ComparePoints(e + 0x8c, b.shipyards, "shipyards");
        if (!sy.empty()) w += " " + sy;
        if (!w.empty()) return "player " + std::to_string(p) + ":" + w;
    }
    return {};
}

constexpr uint32_t kPositionBits = 0x3fff03ffu;

std::string DiffHero(const uint8_t* e, const HeroState& h) {
    using namespace h3::game;
    uint8_t buf[kHeroStateSize] = {};
    HeroState o = h;
    o.mixedPosition = (h.mixedPosition & kPositionBits) | (U32At(e + 0x07) & ~kPositionBits);
    HeroToBytes(o, buf);
    std::string out;
    for (const HeroField& f : HeroFields()) {
        if (std::memcmp(e + f.offset, buf + f.offset, f.size) == 0) continue;
        uint32_t k = 0;
        while (e[f.offset + k] == buf[f.offset + k]) ++k;
        char tmp[96];
        std::snprintf(tmp, sizeof tmp, "%s[+%u] %02x/%02x ", f.name, k, e[f.offset + k], buf[f.offset + k]);
        out += tmp;
    }
    if (VcStr(e + kHeroBiographyOffset) != h.biography) out += "biography ";
    return out;
}

std::string CompareHeroes(uint8_t* g, const std::vector<HeroState>& heroes) {
    for (int i = 0; i < h3::game::kHeroCount; ++i) {
        const std::string d = DiffHero(HeroAt(g, i), heroes[size_t(i)]);
        if (!d.empty()) return "hero " + std::to_string(i) + ": " + d;
    }
    return {};
}

std::string CompareTowns(const uint8_t* g, const std::vector<TownState>& ours) {
    using namespace h3::game;
    const uint8_t* b = Ptr(g + nm::kTowns + 4);
    const size_t n = b ? size_t(Ptr(g + nm::kTowns + 8) - b) / kTownStateSize : 0;
    if (n != ours.size()) return "town count " + std::to_string(n) + "/" + std::to_string(ours.size());
    for (size_t i = 0; i < n; ++i) {
        uint8_t buf[kTownStateSize] = {};
        TownToBytes(ours[i], buf);
        const uint8_t* e = b + i * kTownStateSize;
        for (const TownField& f : TownFields())
            if (std::memcmp(e + f.offset, buf + f.offset, f.size) != 0) {
                uint32_t k = 0;
                while (e[f.offset + k] == buf[f.offset + k]) ++k;
                char tmp[96];
                std::snprintf(tmp, sizeof tmp, "[+%u] %02x/%02x", k, e[f.offset + k], buf[f.offset + k]);
                return "town " + std::to_string(i) + " " + f.name + tmp;
            }
        if (VcStr(e + kTownNameOffset) != ours[i].name) return "town " + std::to_string(i) + " name";
    }
    return {};
}

// The hero setups (the biography strings apart; the position words without their stack bits where readHeroData wrote
// them), heroOwner, heroMayBeHiredBy, heroMaybe, the town types, the lobby heroes.
std::string CompareSetups(const uint8_t* g, const NewMapGame& game, const std::array<bool, h3::game::kHeroCount>& maskPos) {
    const ScenarioState& s = game.map.scenario;
    for (int i = 0; i < h3::game::kHeroCount; ++i) {
        const uint8_t* e = g + h3mtest::o::kSetups + size_t(i) * kHeroSetupSize;
        const uint8_t* m = s.Setup(i);
        for (size_t k = 0; k < kHeroSetupSize; ++k) {
            if (k >= kBiographyOffset && k < kBiographyOffset + 16) continue;
            uint8_t mask = 0xff;
            if (maskPos[size_t(i)] && k == 0x302) mask = 0x03;
            if (maskPos[size_t(i)] && k == 0x304) mask = 0x3f;
            if ((e[k] & mask) != (m[k] & mask)) return "setup " + std::to_string(i) + " +" + std::to_string(k);
        }
        if (VcStr(e + kBiographyOffset) != s.biographies[size_t(i)]) return "setup " + std::to_string(i) + " biography";
    }
    for (int i = 0; i < h3::game::kHeroCount; ++i)
        if (g[nm::kHeroOwner + size_t(i)] != s.heroOwner[size_t(i)])
            return "heroOwner " + std::to_string(i) + ": " + std::to_string(g[nm::kHeroOwner + size_t(i)]) + "/" +
                   std::to_string(s.heroOwner[size_t(i)]);
    if (std::memcmp(g + nm::kHiredBy, s.heroMayBeHiredBy.data(), 4 * s.heroMayBeHiredBy.size()) != 0) return "hiredBy";
    for (int p = 0; p < kPlayerCount; ++p) {
        if (I32At(g + nm::kHeroMaybe + 4 * size_t(p)) != game.start.heroMaybe[size_t(p)]) return "heroMaybe " + std::to_string(p);
        if (I32At(g + nm::kTownType + 4 * size_t(p)) != game.start.townType[size_t(p)]) return "townType " + std::to_string(p);
        if (At<int32_t>(nm::kLobbyHeroes)[p] != game.start.lobbyHeroes[size_t(p)]) return "lobby hero " + std::to_string(p);
    }
    return {};
}

// The event records: the shroud records, then the show-hero records.
std::string CompareRecords(uint8_t* g, const NewMapGame& game) {
    const h3mtest::ImageVec v = h3mtest::Vec(g + nm::kRecords, 4);
    const size_t ns = game.shroudRecords.size(), nh = game.showHeroRecords.size(), np = game.playRecords.size();
    if (std::getenv("H3_TRACE") && v.count != ns + nh + np)
        for (size_t i = 0; i < v.count; ++i) {
            const uint8_t* r = Ptr(v.At(i, 4));
            const h3mtest::ImageVec e = h3mtest::Vec(r + 8, 8);
            if (U32At(r) == uint32_t(nm::kShroudVtable))
                std::printf("    image %zu: shroud of player %d, %zu cells, the first %08x\n", i, r[4], e.count, e.count ? U32At(e.begin) : 0);
            else
                std::printf("    image %zu: %08x of player %d, hero %zd at %08x\n", i, U32At(r), r[4],
                            (ptrdiff_t(U32At(r + 8)) - ptrdiff_t(uintptr_t(HeroAt(g, 0)))) / 0x492, U32At(r + 0x10));
        }
    if (std::getenv("H3_TRACE") && v.count != ns + nh + np)
        for (size_t i = 0; i < np; ++i)
            std::printf("    ours play %zu: kind %d player %d, %zu cells, hero %d\n", i, int(game.playRecords[i].kind),
                        game.playRecords[i].player, game.playRecords[i].shroud.entries.size(), game.playRecords[i].show.hero);
    if (v.count != ns + nh + np) return "record count " + std::to_string(v.count) + "/" + std::to_string(ns + nh + np);
    auto u16 = [](const uint8_t* q) { return uint16_t(q[0] | q[1] << 8); };
    const auto sameShow = [g](const uint8_t* r, const ShowHeroRecord& o) {
        return r && U32At(r) == uint32_t(nm::kShowHeroVtable) && r[4] == o.currentPlayer &&
               U32At(r + 8) == uint32_t(uintptr_t(HeroAt(g, o.hero))) && r[0xc] == o.player &&
               int8_t(r[0xd]) == o.oldOwner && (U32At(r + 0x10) & kPositionBits) == (o.position & kPositionBits) &&
               (U32At(r + 0x14) & kPositionBits) == (o.oldPosition & kPositionBits) && r[0x18] == o.unk18 &&
               r[0x19] == o.inBoat;
    };
    // newMap's shroud records, then perDay's (play records: the cover of darkness, resetAllPlayerVisibility).
    for (size_t i = 0; i < ns + np; ++i) {
        const size_t at = i < ns ? i : i + nh;
        const uint8_t* e = Ptr(v.At(at, 4));
        if (i >= ns && game.playRecords[i - ns].kind == PlayRecord::kShowHero) {  // (HD+.MapRules: between the looks)
            if (!sameShow(e, game.playRecords[i - ns].show)) return "play record " + std::to_string(i - ns) + " (show hero)";
            continue;
        }
        if (i >= ns && game.playRecords[i - ns].kind != PlayRecord::kShroud) return "play record " + std::to_string(i - ns);
        const ShroudRecord& o = i < ns ? game.shroudRecords[i] : game.playRecords[i - ns].shroud;
        if (!e || U32At(e) != uint32_t(nm::kShroudVtable) || e[4] != o.player) return "shroud record " + std::to_string(i);
        const h3mtest::ImageVec c = h3mtest::Vec(e + 8, 8);
        if (c.count != o.entries.size()) return "shroud record " + std::to_string(i) + " changes";
        for (size_t k = 0; k < c.count; ++k) {
            const uint8_t* ch = c.At(k, 8);
            const ShroudEntry& oc = o.entries[k];
            if (u16(ch) != oc.x || u16(ch + 2) != oc.yz || u16(ch + 4) != oc.before || u16(ch + 6) != oc.after)
                return "shroud record " + std::to_string(i) + " change " + std::to_string(k);
        }
    }
    for (size_t i = 0; i < nh; ++i) {
        if (!sameShow(Ptr(v.At(ns + i, 4)), game.showHeroRecords[i])) return "show-hero record " + std::to_string(i);
    }
    return {};
}

// randomizeEvents' object lists (the players' shipyards are compared with the players).
std::string CompareObjectLists(const uint8_t* g, const NewMapGame& game) {
    using h3mtest::ImageVec;
    using h3mtest::Vec;
    const ObjectLists& w = game.lists;
    const ImageVec bm = Vec(g + nm::kBlackMarkets, 0x1c);
    if (bm.count != w.blackMarkets.size()) return "black market count";
    for (size_t i = 0; i < bm.count; ++i)
        for (size_t k = 0; k < 7; ++k)
            if (I32At(bm.At(i, 0x1c) + 4 * k) != w.blackMarkets[i].artifacts[k]) return "black market " + std::to_string(i);
    const ImageVec un = Vec(g + nm::kUniversities, 0x10);
    if (un.count != w.universities.size()) return "university count";
    for (size_t i = 0; i < un.count; ++i)
        for (size_t k = 0; k < 4; ++k)
            if (I32At(un.At(i, 0x10) + 4 * k) != w.universities[i].skills[k]) return "university " + std::to_string(i);
    const ImageVec bk = Vec(g + nm::kBanks, 0x6c);
    if (bk.count != w.creatureBanks.size()) return "bank count";
    for (size_t i = 0; i < bk.count; ++i) {
        const uint8_t* e = bk.At(i, 0x6c);
        const CreatureBank& b = w.creatureBanks[i];
        bool same = h3mtest::SameArmy(b.guards, e) && I32At(e + 0x54) == b.rewardType && e[0x58] == b.rewardCount;
        for (size_t k = 0; k < 7; ++k) same = same && I32At(e + 0x38 + 4 * k) == b.resources[k];
        const ImageVec a = Vec(e + 0x5c, 4);
        same = same && a.count == b.artifacts.size();
        for (size_t k = 0; same && k < a.count; ++k) same = I32At(a.At(k, 4)) == b.artifacts[k];
        if (!same) return "bank " + std::to_string(i);
    }
    std::string d;
    for (size_t k = 0; k < 8 && d.empty(); ++k) {
        d = ComparePoints(g + nm::kTwoWay + 0x10 * k, w.monolithsTwoWay[k], "two-way monoliths");
        if (d.empty()) d = ComparePoints(g + nm::kOneWay + 0x10 * k, w.monolithsOneWay[k], "one-way monoliths");
    }
    if (d.empty()) d = ComparePoints(g + nm::kWhirlpools, w.whirlpools, "whirlpools");
    if (d.empty()) d = ComparePoints(g + nm::kGates, w.gates.positions, "gates");
    if (!d.empty()) return d;
    const ImageVec ids = Vec(g + nm::kGateIds, 4);
    if (ids.count != w.gates.exits.size()) return "gate exit count";
    // A gate puts -1 here; a monolith of subtype 10 its packed point, which carries the stack bits of randomizeEvents
    // like the other point lists (as diff_h3m_random.cpp compares them; a user map in H3_FULL): compared without them.
    for (size_t i = 0; i < ids.count; ++i) {
        const uint32_t mask = w.gates.exits[i] == -1 ? ~0u : kPointMask;
        if ((uint32_t(I32At(ids.At(i, 4))) ^ uint32_t(w.gates.exits[i])) & mask) return "gate exits";
    }
    if (int8_t(g[nm::kObelisks]) != w.obeliskCount) return "obelisk count";
    return {};
}

std::string ComparePools(const std::array<h3::game::NameIndex, h3::game::kTownTypeCount>& ours) {
    for (int k = 0; k < h3::game::kTownTypeCount; ++k) {
        const uint8_t* v = At<const uint8_t>(nm::kNamePools) + 0x18 * k;
        const h3::game::NameIndex& o = ours[size_t(k)];
        const uint8_t* b = Ptr(v + 0xc);
        const size_t n = b ? size_t(Ptr(v + 0x10) - b) : 0;
        if (I32At(v) != o.minimum || I32At(v + 4) != o.available || n != o.unused.size() ||
            (n && std::memcmp(b, o.unused.data(), n) != 0)) {
            std::string u;
            for (size_t i = 0; i < n; ++i) u += char('0' + b[i]);
            u += "/";
            for (uint8_t x : o.unused) u += char('0' + x);
            return "name pool " + std::to_string(k) + ": min " + std::to_string(I32At(v)) + "/" +
                   std::to_string(o.minimum) + " available " + std::to_string(I32At(v + 4)) + "/" +
                   std::to_string(o.available) + " " + u;
        }
    }
    return {};
}

// Templates (+42 of the file's templates is stack garbage in the image), DEFs (name, references), objects, the library
// index and the no-mask list.
std::string CompareTemplates(const h3mtest::LoadMapStand& ls, const MapObjects& s) {
    using h3mtest::ImageVec;
    using h3mtest::Vec;
    const ImageVec tv = Vec(ls.fm, 0x44);
    if (tv.count != s.templates.size()) return "template count " + std::to_string(tv.count) + "/" + std::to_string(s.templates.size());
    for (size_t i = 0; i < tv.count; ++i) {
        ObjectTemplate tp = s.templates[i];
        const uint8_t* e = tv.At(i, 0x44);
        if (int16_t(tp.index) == 0) tp.index = uint16_t(e[0x42] | e[0x43] << 8);
        const std::string f = h3mtest::CompareTemplateFields(tp, e);
        if (!f.empty()) return "template " + std::to_string(i) + ": " + f;
    }
    const ImageVec dv = Vec(ls.fm + 0x20, 4);
    if (dv.count != s.templateDefs.size()) return "DEF count";
    for (size_t i = 0; i < dv.count; ++i) {
        const uint8_t* rr = Ptr(dv.At(i, 4));
        const h3::res::Def* m = s.templateDefs[i];
        if ((rr == nullptr) != (m == nullptr)) return "DEF " + std::to_string(i);
        if (rr && (std::string(reinterpret_cast<const char*>(rr + 4), strnlen(reinterpret_cast<const char*>(rr + 4), 12)) !=
                       std::string(m->Name(), strnlen(m->Name(), 12)) ||
                   I32At(rr + 0x18) != m->Refs()))
            return "DEF " + std::to_string(i);
    }
    const ImageVec ov = Vec(ls.fm + 0x10, 12);
    if (ov.count != s.objects.size()) return "object count";
    for (size_t i = 0; i < ov.count; ++i) {
        const uint8_t* co = ov.At(i, 12);
        const MapObject& ob = s.objects[i];
        if (U32At(co) != ob.setup || co[4] != ob.x || co[5] != ob.y || co[6] != ob.z ||
            uint16_t(co[8] | co[9] << 8) != ob.templateIndex || co[10] != ob.random)
            return "object " + std::to_string(i);
    }
    std::string d = h3mtest::CompareLibraryIndex(ls.library, ls.fm);
    if (!d.empty()) return d;
    const ImageVec nmv = Vec(At<const uint8_t>(h3mtest::o::kNoMaskList), 4);
    if (nmv.count != s.noMaskTemplates.size()) return "no-mask list";
    for (size_t i = 0; i < nmv.count; ++i)
        if (I32At(nmv.At(i, 4)) != s.noMaskTemplates[i]) return "no-mask list";
    return {};
}

// The scalar fields of the game object and the globals newMap writes.
std::string CompareScalars(uint8_t* g, const NewMapGame& game) {
    const uint8_t* gr = g + nm::kGrail;
    const GrailState& o = game.grail;
    if (int16_t(gr[0] | gr[1] << 8) != o.x || int16_t(gr[2] | gr[3] << 8) != o.y || gr[4] != o.z || gr[5] != o.radius ||
        gr[6] != o.present) {
        char b[160];
        std::snprintf(b, sizeof b, "grail %d,%d,%d r%d p%d / %d,%d,%d r%d p%d", int16_t(gr[0] | gr[1] << 8),
                      int16_t(gr[2] | gr[3] << 8), gr[4], gr[5], gr[6], o.x, o.y, o.z, o.radius, o.present);
        return b;
    }
    if (std::memcmp(g + nm::kDate, &game.date, 6) != 0) return "date";
    if (std::memcmp(g + nm::kIsDead, game.isDead.data(), 8) != 0) return "isDead";
    if (g[nm::kPlayerCountByte] != game.playerCount || g[nm::kPlayerCountByte + 1] != game.unk1f635) return "+0x1f634";
    if (I32At(g + nm::kMapKind) != game.mapKind) return "mapKind";
    if (std::memcmp(g + nm::kBonus, game.bonus.data(), 8) != 0) return "bonus bytes";
    if (std::memcmp(g + nm::kMerchant, game.merchant.data(), 28) != 0) return "merchant";
    if (std::memcmp(g + nm::kRandomArts, game.randomArtifacts.data(), game.randomArtifacts.size()) != 0)
        return "random artifacts";
    const char* text = reinterpret_cast<const char*>(g + nm::kRumourText);
    if (std::string(text, strnlen(text, kRumourTextSize)) != game.rumour.text)
        return "rumour \"" + std::string(text) + "\" / \"" + game.rumour.text + "\"";
    if (std::memcmp(g + nm::kCannedUsed, game.rumour.cannedUsed.data(), kCannedRumours) != 0) return "canned rumour flags";
    const h3mtest::ImageVec rv = h3mtest::Vec(g + nm::kRumours, 0x14);
    const std::vector<Rumor>& rs = game.map.scenario.rumors;
    if (rv.count != rs.size()) return "map rumour count";
    for (size_t i = 0; i < rv.count; ++i)
        if (VcStr(rv.At(i, 0x14)) != rs[i].text || rv.At(i, 0x14)[0x10] != rs[i].used) return "map rumour " + std::to_string(i);
    const double mine[4] = {game.terrain.rough[0], game.terrain.rough[1], game.terrain.rough[2], game.terrain.water};
    if (std::memcmp(At<void>(nm::kTerrainStats), mine, sizeof mine) != 0) return "aiExamineMap statistics";
    if (*At<uint32_t>(nm::kLastSeed) != game.lastSeed) return "sRand seed";
    if (*At<int32_t>(nm::kNewMapFlag) != (game.newMapFlag ? 1 : 0)) return "newMap flag";
    return {};
}

}  // namespace

// The whole game::newMap on the test maps (see the file comment).
namespace {
// checkEndGame(0) of the image's perDay (GOG 0x4f2ce0): not run (its end screens); the calls counted.
int g_perDayEndGames = 0;
int __fastcall NoEndGame(int) {
    ++g_perDayEndGames;
    return 0;
}
constexpr ref::Addr kCheckEndGame = {0x4f3370, 0};
// perDay's call of checkEndGame (GOG 0x4c8232) to NoEndGame while it lives.
class PerDayEndGamePatch {
public:
    PerDayEndGamePatch() {
        const uint32_t f = nm::kPerDay;
        for (uint32_t off = 0; off + 5 <= 1122 && !off_; ++off) {
            if (cov::Byte(f + off) != 0xE8) continue;
            int32_t rel;
            std::memcpy(&rel, At<uint8_t>(nm::kPerDay) + off + 1, 4);
            if (f + off + 5 + uint32_t(rel) == uint32_t(kCheckEndGame)) off_ = off;
        }
        if (!off_) return;
        uint8_t* p = At<uint8_t>(nm::kPerDay) + off_;
        std::memcpy(saved_, p, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&NoEndGame) - (f + off_ + 5));
        std::memcpy(p + 1, &rel, 4);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    ~PerDayEndGamePatch() {
        if (!off_) return;
        std::memcpy(At<uint8_t>(nm::kPerDay) + off_, saved_, 5);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    bool Ok() const { return off_ != 0; }

private:
    uint32_t off_ = 0;
    uint8_t saved_[5] = {};
};
}  // namespace

TEST(Diff_NewMap_UserMaps) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    Stand s;
    if (!s.ok) SKIP("no game data");
    h3mtest::LoadMapStand& ls = *s.ls;
    uint8_t* g = ls.g;
    const h3::game::HeroTables tables = s.Tables();
    TownsCallPatch townsPatch;
    if (!townsPatch.Ok()) {
        test::Fail(__FILE__, __LINE__, "newMap: the processOnMapTowns call");
        return;
    }
    // Our tables equal the image's for what the steps read.
    {
        const uint8_t* art = Ptr(At<uint8_t>(h3mtest::a::kArtifactsPtr));
        for (int i = 0; i < 144; ++i) {
            const uint8_t* e = art + 0x20 * i;
            const h3::game::ArtifactInfo& a = s.db.artifacts[size_t(i)];
            if (I32At(e + 8) != a.position || I32At(e + 0xc) != a.artClass || I32At(e + 0x14) != a.comboIndex ||
                I32At(e + 0x18) != a.partOfCombo || e[0x1c] != a.disabled || e[0x1d] != a.grantsSpells)
                test::Fail(__FILE__, __LINE__, "artifact table " + std::to_string(i));
        }
        const uint8_t* cr = Ptr(At<uint8_t>(h3mtest::o::kCreaturesPtr));
        for (int i = 0; i < 150; ++i) {
            const uint8_t* e = cr + 0x74 * i;
            const h3::game::CreatureInfo& c = s.db.creatures[size_t(i)];
            if (I32At(e) != c.town || I32At(e + 4) != c.level || I32At(e + 0x6c) != c.advMapLow || I32At(e + 0x70) != c.advMapHigh)
                test::Fail(__FILE__, __LINE__, "creature table " + std::to_string(i));
        }
    }
    Saved<int32_t> flag(nm::kNewMapFlag), current(nm::kCurrentPlayer);
    Saved<uint32_t> active(nm::kActivePlayer), net1(nm::kNetwork1), net2(nm::kNetwork2), seedGlobal(nm::kLastSeed);
    Saved<uint8_t> replaying(nm::kReplaying), campaignFlag(nm::kCampaignFlag);
    std::array<int32_t, 8> savedBonus;
    std::memcpy(savedBonus.data(), At<void>(nm::kLobbyBonus), 32);
    double savedStats[4];
    std::memcpy(savedStats, At<void>(nm::kTerrainStats), sizeof savedStats);
    *net1.p = 0;
    *net2.p = 0;
    *campaignFlag.p = 0;
    const std::string line12 = s.general.size() > 12 ? s.general[12] : std::string();
    Saved<int32_t> hold(nm::kHoldWeekMonth);
    *hold.p = 0;
    int daysCompared = 0, daysNotReproduced = 0;
    int garrisonKnowledge = 0;  // cov19: towns given a garrison hero with Knowledge <= 0
    std::map<std::string, int> manaHeroes;  // SP-08: the mana loop's crafted heroes and towns, by kind
    int resourceWins = 0;       // cov20: days ending with the "accumulate resources" victory met (ours)
    int oddResourceMaps = 0;    // QR-Q8-1: maps with the victory's resource type past 0..6
    PerDayEndGamePatch endGamePatch;
    CHECK(endGamePatch.Ok());
    g_perDayEndGames = 0;

    NewMapGame game;
    int bad = 0, compared = 0, notLoaded = 0, faulted = 0;
    std::map<std::string, int> notReproduced;
    size_t towns = 0, heroesOnMap = 0, townHeroes = 0, shroud = 0, levelUps = 0, banks = 0, markets = 0;
    size_t gates = 0, grails = 0, recruits = 0, quests = 0, dead = 0, chosenUsed = 0, bonusArts = 0, tutorials = 0, campaigns = 0;
    std::map<std::string, int> rumourKinds;
    std::vector<std::string> notReproducedMaps;
    // GF-GAME-03: with H3_FULL every map runs 5 times (pass p: difficulty (map + p) % 5 and the other options drawn
    // from the case index: human / AI seats, bonuses, handicaps, the chosen heroes, the map kind argument, the
    // tutorial and campaign states); the sample runs every 8th map once.
    const size_t passes = test::Full() ? 5 : 1;
    for (size_t mi = 0; mi < maps.size() * passes; ++mi) {
        const size_t mapIndex = mi % maps.size(), pass = mi / maps.size();
        h3::res::GzReader gz;
        if (!gz.Open(maps[mapIndex].string())) continue;
        const std::string name = maps[mapIndex].filename().string() + (pass ? " pass " + std::to_string(pass) : "");
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        const std::vector<uint8_t>& bytes = gz.Data();
        std::mt19937 r(uint32_t(mi * 2654435761u + 99));

        // The header as the lobby read it: its "generate hero" bytes.
        MapHeader lobbyHeader;
        {
            MemoryMapFile f(bytes);
            if (ReadMapHeader(f, lobbyHeader, s.st.ctx) != 0) {
                ++notLoaded;
                continue;
            }
        }

        // 1. The same fresh state on both sides.
        ResetDefs(s, game.map.map.objects);
        h3mtest::ClearLists(g, ls.fm);
        ls.lists.Mark();
        game.map.map.objects.mines.clear();
        game.towns.clear();
        for (int i = 0; i < h3::game::kHeroCount; ++i) {
            game.heroes[size_t(i)] = HeroState{};
            WriteHero(HeroAt(g, i), game.heroes[size_t(i)]);
        }
        ScenarioState& sc = game.map.scenario;
        sc = ScenarioState{};
        sc.heroMayBeHiredBy.fill(0xFF);
        game.start = GameStart{};
        h3mtest::TableHeroClasses(game.start);
        for (int k = 0; k < kPlayerCount; ++k) {
            game.start.townType[size_t(k)] = int32_t((mi + 3 * size_t(k)) % 9);
            // Every 7th map: the first heroes a previous game left (nothing in newMap resets them).
            if (mi % 7 == 3 && r() % 2) game.start.heroMaybe[size_t(k)] = int32_t(r() % h3::game::kHeroCount);
        }
        h3mtest::PutHeroState(g, sc, game.start);
        std::memcpy(g + nm::kShrines, sc.disabledShrines.data(), sc.disabledShrines.size());
        std::memcpy(g + nm::kDisabledSpells, sc.disabledSpells.data(), sc.disabledSpells.size());
        std::memcpy(g + h3mtest::o::kArtifactBanned, sc.artifactBanned.data(), sc.artifactBanned.size());
        std::memcpy(g + nm::kBannedSkills, sc.bannedSkills.data(), sc.bannedSkills.size());
        std::memcpy(g + nm::kRumours + 8, g + nm::kRumours + 4, 4);
        std::memcpy(g + nm::kRecords + 8, g + nm::kRecords + 4, 4);  // the image's records of the last map (leaked)
        game.shroudRecords.clear();
        game.showHeroRecords.clear();
        uint8_t* hdr = g + h3mtest::a::kMapInfo;
        std::memset(hdr, 0, kHeaderSize);
        ref::CallThis<void>(h3mtest::a::kHeaderCtor, static_cast<void*>(hdr));
        game.map.header = MapHeader{};
        for (int p = 0; p < kPlayerCount; ++p) {
            const size_t at = kSlotOffset + kSlotSize * size_t(p) + 0x0b;
            hdr[at] = lobbyHeader.U8(at);
            game.map.header.SetU8(at, lobbyHeader.U8(at));
        }
        game.mapKind = int32_t((mi / 3) % 3);  // what the previous game left
        Put32(g + nm::kMapKind, uint32_t(game.mapKind));
        // Every 11th map in a campaign state (the campaign flag without a ScenarioStruct: the campaign functions do
        // not run): the map kind by the campaign, the campaign monsters, hero 45 of campaign 14, campaign 8 map 3,
        // no starting bonus.
        static const int32_t kCampaigns[] = {8, 14, 3, 12, 18, 7, 13};
        game.campaign = mi % 11 == 4;
        game.bigCampaignIndex = game.campaign ? kCampaigns[(mi / 11) % 7] : 0;
        game.campaignMapIndex = int8_t(game.campaign ? (mi / 7) % 4 : 0);
        *campaignFlag.p = uint8_t(game.campaign);
        g[nm::kCampaignMapIndex] = uint8_t(game.campaignMapIndex);
        Put32(g + nm::kBigCampaignIndex, uint32_t(game.bigCampaignIndex));        ref::SetRefMode(3);

        // setupOrigData on both sides.
        const uint32_t seed = uint32_t(mi * 7717 + 11);
        ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
        game.rng.Seed(seed);
        ref::CallThis<void>(nm::kSetupOrigData, static_cast<void*>(g));
        {
            OrigData d;
            SetupOrigData(sc, game.heroes, d, line12, tables, game.rng);
            ApplyOrigData(d, game);
        }

        // 2. The lobby: lobby heroes, players, difficulty, handicaps, bonuses, the chosen heroes, the globals.
        if (mi % 3 == 0)
            for (int k = 0; k < 4; ++k) game.start.lobbyHeroes[size_t(k)] = int32_t((mi * 7 + size_t(k) * 13) % 156);
        std::memcpy(At<void>(nm::kLobbyHeroes), game.start.lobbyHeroes.data(), 32);
        for (int p = 0; p < kPlayerCount; ++p) {
            PlayerState& pl = game.players[size_t(p)];
            pl = PlayerState{};
            pl.owner = int8_t(p);
            pl.currentHero = -1;
            pl.heroes.fill(-1);
            pl.tavernHeroes = {-1, -1};
            pl.currentTown = -1;
            pl.aiType = int32_t(r() % 3);
            pl.human = uint8_t((mi + size_t(p)) % 3 == 0);
            const size_t v = (mi + size_t(p)) % 4;
            const std::string human = Eng() ? kHumanPlayerNameEng : kHumanPlayerNameRus;
            const std::string nmText = v == 0 ? human : v == 1 ? s.general[469] : v == 2 ? "Somebody" : "";
            pl.name.fill(0);
            std::memcpy(pl.name.data(), nmText.c_str(), std::min(nmText.size(), kPlayerNameSize - 1));
            game.playerTowns[size_t(p)] = PlayerTowns{};
            game.lobbyBonus[size_t(p)] = int32_t(r() % 4);
            game.handicap[size_t(p)] = int8_t(r() % 4 == 0 ? r() % 3 : 0);
            game.bonus[size_t(p)] = 0;
        }
        WritePlayers(g, game);
        game.difficulty = int8_t((mapIndex + pass) % 5);
        {  // the tutorial (both tavern slots take class 1 on day 1: 8 heroes, so at most 4 players) on some small games
            int slots = 0;
            for (int p = 0; p < kPlayerCount; ++p) {
                const size_t at = kSlotOffset + kSlotSize * size_t(p);
                slots += lobbyHeader.U8(at) || lobbyHeader.U8(at + 1);  // a human or a computer may play
            }
            game.tutorial = slots <= 4 && mi % 5 == 1;
        }
        g[nm::kDifficulty] = uint8_t(game.difficulty);
        g[nm::kTutorial] = uint8_t(game.tutorial);
        std::memcpy(g + nm::kHandicap, game.handicap.data(), 8);
        std::memcpy(At<void>(nm::kLobbyBonus), game.lobbyBonus.data(), 32);
        std::memset(g + nm::kBonus, 0, 8);
        game.merchant.fill(0);
        std::memset(g + nm::kMerchant, 0, 28);
        game.randomArtifacts.fill(0);
        std::memset(g + nm::kRandomArts, 0, 144);
        game.rumour = RumourState{};
        std::memset(g + nm::kRumourText, 0, kRumourTextSize);
        std::memset(g + nm::kCannedUsed, 0, kCannedRumours);
        game.townNamePools = {};
        for (h3::game::NameIndex& v : game.townNamePools) v = h3::game::MakeNameIndex(0, 15);
        for (int k = 0; k < h3::game::kTownTypeCount; ++k) {  // the image's pools as ours: full
            uint8_t* v = At<uint8_t>(nm::kNamePools) + 0x18 * k;
            uint8_t* b = const_cast<uint8_t*>(Ptr(v + 0xc));
            Put32(v + 4, 16);
            if (b) std::memset(b, 1, 16);
        }
        game.terrain = {};
        std::memset(At<void>(nm::kTerrainStats), 0, 32);
        game.lastSeed = 0x5eed0000u + uint32_t(mi);
        *seedGlobal.p = game.lastSeed;
        game.newMapFlag = false;
        *flag.p = 0;
        std::array<int32_t, kPlayerCount> chosen{};
        for (int32_t& h : chosen) h = r() % 3 == 0 ? -1 : int32_t(r() % h3::game::kHeroCount);
        const bool withChosen = mi % 2 == 1;
        static const int32_t kKinds[] = {-1, 0, 1, 2};
        const int32_t mapKindArg = kKinds[mi % 4];

        NewMapContext ctx;
        ctx.tables = &tables;
        ctx.levelConstants = &s.levelConsts;
        ctx.townConstants = &s.townConsts;
        ctx.banks = &s.db.creatureBanks;
        ctx.objectTypes = &s.db.objectTypes;
        ctx.townNames = &s.townNames;
        MemoryMapFile theirsFile(bytes), oursFile(bytes);
        const uint32_t filePointer = uint32_t(uintptr_t(static_cast<MapFile*>(&theirsFile)));
        ctx.load.scenario.header = s.st.ctx;
        ctx.load.scenario.header.filePointer = filePointer;
        std::vector<std::string> ourMessages, boxMessages;
        MapObjectsReadContext& mo = ctx.load.map.objects;
        mo.templates.lods = &s.st.set;
        mo.templates.types = &ls.types;
        mo.templates.objectNames = &ls.objNames;
        mo.templates.messages = &ourMessages;
        mo.resources = &s.st.rc;
        mo.objects.resourceMode = 3;
        mo.objects.seerHut = &ls.texts.seerHut;
        mo.objects.filePointer = filePointer;
        ctx.load.map.library = &ls.library;
        ctx.questTexts = &s.questTexts;
        ctx.cannedRumours = &s.canned;
        ctx.general = &s.general;
        ctx.terrainTexts = s.terrains;
        ctx.humanPlayerName = Eng() ? kHumanPlayerNameEng : kHumanPlayerNameRus;
        ctx.rus = !Eng();
        ctx.currentPlayer = int32_t(mi % 8);
        ctx.activePlayer = mi % 5 == 2;
        ctx.replaying = false;
        g_pattern = uint8_t(0x11 * (mi % 15) + 3);
        ctx.townPrototype = PatternTown(g_pattern);
        ctx.messages = &boxMessages;
        ctx.categoryStat = [](int32_t, int32_t) -> std::optional<int32_t> { return std::nullopt; };
        *current.p = ctx.currentPlayer;
        *active.p = ctx.activePlayer ? uint32_t(uintptr_t(PlayerAt(g, ctx.currentPlayer))) : 0;
        *replaying.p = 0;

        // 3. Ours first.
        const h3::map::ObjectLibrary savedLibrary = ls.library;
        h3mtest::g_messages.clear();
        h3mtest::g_resErrors.clear();
        std::vector<std::string> ourResErrors;
        s.st.rc.onMissing = [&](const char* func, int type, const char* n) {
            if (type == 0x40)
                ourMessages.push_back(std::string("\x01ResourceManager|ResourceManager::") + (func ? func : "") +
                                      " could not find the \"sprite\" resource \"" + (n ? n : "") + "\".");
            else
                ourResErrors.push_back(std::string(func ? func : "") + "|" + std::to_string(type) + "|" + (n ? n : ""));
        };
        {  // the visits' state newMap does not touch: both sides keep the image's from before (the previous game's)
            h3::save::SaveGameState before;
            savetest::ReadImageGame(g, before);
            e2etest::AdoptVisits(before, game);
        }
        game.visits.universities = {1, uint8_t(1 + mi % 255), 3};  // HD+'s marks of the last game
        const std::vector<uint8_t> lastMarks = game.visits.universities;
        const int result = NewMap(oursFile, withChosen ? &chosen : nullptr, mapKindArg, game, ctx);
        s.st.rc.onMissing = nullptr;
        if (result != 0) {
            const std::string step = ctx.failedStep ? ctx.failedStep : "?";
            ++notReproduced[step];
            notReproducedMaps.push_back(name + " (" + step + (game.tutorial ? ", tutorial" : "") +
                                        (ctx.activePlayer ? ", active player" : "") + ")");
            ResetDefs(s, game.map.map.objects);
            ls.library = savedLibrary;
            continue;
        }

        // 4. The image. Both libraries get their state before the map back at the end of the iteration.
        struct RestoreLibrary {
            h3::map::ObjectLibrary& lib;
            const h3::map::ObjectLibrary& saved;
            ~RestoreLibrary() { lib = saved; }
        } restoreLibrary{ls.library, savedLibrary};
        KeepLibrary keepLibrary(ls.fm);
        // The week/month globals are not newMap's: the image's start from ours (the previous map's days changed them).
        *At<int32_t>(nm::kWeekType) = game.weekType;
        *At<int32_t>(nm::kWeekCreature) = game.weekCreature;
        *At<int32_t>(nm::kMonthType) = game.monthType;
        *At<int32_t>(nm::kMonthCreature) = game.monthCreature;
#ifdef H3_HD_STAND
        hdmarks::Give(lastMarks);
#endif
        const bool ran = GuardedNewMap(g, &theirsFile, withChosen ? chosen.data() : nullptr, mapKindArg);
#ifdef H3_HD_STAND
        if (const std::string d = hdmarks::Compare(game.visits.universities); ran && !d.empty())
            test::Fail(__FILE__, __LINE__, name + ": " + d);
#endif
        if (!ran) {
            ++faulted;
            std::printf("  the image faulted: %s\n", name.c_str());
            if (bad++ < 10) test::Fail(__FILE__, __LINE__, name + ": the image faulted");
            ResetDefs(s, game.map.map.objects);
            continue;
        }

        // 5. Everything compared.
        const MapObjects& mobj = game.map.map.objects;
        std::array<bool, h3::game::kHeroCount> maskPos{};
        for (const MapObject& ob : mobj.objects)
            if (ob.templateIndex < mobj.templates.size() && h3mtest::IsHero(mobj.templates[ob.templateIndex].type) &&
                ob.setup < uint32_t(h3::game::kHeroCount))
                maskPos[ob.setup] = true;
        // Every category; the first difference of each is reported.
        std::string d;
        auto add = [&d](const char* what, const std::string& diff) {
            if (!diff.empty()) d += std::string(d.empty() ? "" : "; ") + what + ": " + diff;
        };
        add("header", h3mtest::CompareHeader(game.map.header, hdr));
        add("scenario", h3mtest::CompareScenario(sc, g, false));
        add("setups", CompareSetups(g, game, maskPos));
        add("cells", h3mtest::ComparePlacedCells(game.map.map.body, ls.fm));
        add("templates", CompareTemplates(ls, mobj));
        add("lists", h3mtest::CompareLists(mobj, ls.lists, h3mtest::Vec(ls.fm + 0x10, 12).begin, true));
        add("events", h3mtest::CompareEvents(game.map.map.events, ls.fm));
        add("heroes", CompareHeroes(g, game.heroes));
        add("towns", CompareTowns(g, game.towns));
        add("players", ComparePlayers(g, game));
        add("records", CompareRecords(g, game));
        add("object lists", CompareObjectLists(g, game));
        add("name pools", ComparePools(game.townNamePools));
        add("game", CompareScalars(g, game));
        {
            std::vector<std::string> mine, theirsBoxes, theirsOther;
            for (const std::string& m : ourMessages) mine.push_back(m[0] == '\x01' ? m.substr(1) : "Error!|" + m);
            for (const std::string& m : h3mtest::g_messages)
                (m.rfind("Invalid Generator|", 0) == 0 ? theirsBoxes : theirsOther).push_back(m);
            add("messages", mine != theirsOther                     ? "message boxes"
                            : boxMessages != theirsBoxes            ? "randomizeEvents' boxes"
                            : ourResErrors != h3mtest::g_resErrors ? "resource errors"
                                                                    : "");
        }
        add("RNG", !rngtrace::SameRng(h3mtest::o::kRand, game.rng) ? "state" : "");
        if (d.empty()) {  // the whole game object and the globals (the categories above name a difference better)
            e2etest::AdoptGarbage(g, game, nullptr);
            add("whole", wholecmp::CompareGame(g, game, ctx.currentPlayer, *At<uint8_t>(ref::Addr{0x69955c, 0x698584})));
        }
        if (!d.empty()) {
            if (bad++ < 10) test::Fail(__FILE__, __LINE__, name + ": " + d);
            ResetDefs(s, game.map.map.objects);
            continue;
        }
        ++compared;
        // Then nine days on both sides (from day 1: the week changes once, perWeek runs).
        if (game.date.day >= 1 && game.date.day <= 4) {
            h3::adv::WeekContext wc;
            wc.game = &ctx;
            // The week/month globals are not set by newMap: both sides start from ours.
            *At<int32_t>(nm::kWeekType) = game.weekType;
            *At<int32_t>(nm::kWeekCreature) = game.weekCreature;
            *At<int32_t>(nm::kMonthType) = game.monthType;
            *At<int32_t>(nm::kMonthCreature) = game.monthCreature;
            h3::adv::NewDayContext dc;
            dc.tables = &tables;
            dc.levelConstants = &s.levelConsts;
            dc.townConstants = &s.townConsts;
            dc.currentPlayer = ctx.currentPlayer;
            dc.activePlayer = ctx.activePlayer;
            dc.replaying = false;
            dc.week = &wc;
#ifdef H3_HD_STAND
            // SoD_SP's FixResourcesOverflow in perDay: some resources near 2^31 - 1 on both sides (HD stand only).
            {
                std::mt19937 rr(uint32_t(compared) * 7919u + 13u);
                for (int q = 0; q < 8; ++q)
                    for (int k = 0; k < 7; ++k)
                        if (rr() % 3 == 0) {
                            game.players[size_t(q)].resources[size_t(k)] = 0x7fffffff - int32_t(rr() % 20000);
                            Put32(PlayerAt(g, q) + 0x9c + 4 * k, uint32_t(game.players[size_t(q)].resources[size_t(k)]));
                        }
            }
#endif
            // Every third map: a hex-edited Knowledge (<= 0 or > 99) on a third of the heroes: perDay's inlined
            // getMaxMana clamps it (GOG 0x4c83fd). (Round 3 saw the image throw here with a probe that wrote the field
            // by hand; with WriteHero it runs alike on all 398 maps under H3_FULL.)
            if (mi % 3 == 1) {
                std::mt19937 rk(uint32_t(mi * 131 + 7));
                for (size_t i = 0; i < game.heroes.size(); ++i) {
                    HeroState& h = game.heroes[i];
                    if (rk() % 3) continue;
                    h.primarySkill[3] = int8_t(rk() % 2 ? -int(rk() % 129) : 100 + int(rk() % 28));
                    WriteHero(HeroAt(g, int(i)), h);
                }
                // cov19: one of those heroes (Knowledge <= 0) as the garrison hero of a town with a mage guild (a
                // hacked save's town record, +0x0c): perDay's garrison arm of the inlined getMaxMana (GOG 0x4c83fd).
                int32_t lowKnowledge = -1;
                for (size_t i = 0; i < game.heroes.size() && lowKnowledge < 0; ++i)
                    if (game.heroes[i].primarySkill[3] <= 0 && game.heroes[i].owner < 0) lowKnowledge = int32_t(i);
                uint8_t* tb = const_cast<uint8_t*>(Ptr(g + nm::kTowns + 4));
                for (size_t t = 0; t < game.towns.size() && lowKnowledge >= 0 && tb; ++t) {
                    h3::game::TownState& town = game.towns[t];
                    if (town.garrisonHero != -1) continue;
                    town.garrisonHero = lowKnowledge;
                    town.built |= h3::game::BuildingBit(0);
                    town.builtIncluded |= h3::game::BuildingBit(0);
                    uint8_t* rec = tb + t * h3::game::kTownStateSize;
                    Put32(rec + 0x0c, uint32_t(lowKnowledge));
                    for (const auto& [off, bits] : {std::pair<uint32_t, uint64_t>{0x150, town.built}, {0x158, town.builtIncluded}})
                        std::memcpy(rec + off, &bits, 8);
                    ++garrisonKnowledge;
                    break;
                }
            }
            // cov20: every tenth map (half the maps with an active player) gets the "accumulate resources" victory (any player, gold, a small amount) on
            // both sides: perDay's inlined checkForTotalResources is met at the day's income and calls checkEndGame
            // (GOG 0x4c8230; the image's is a counting stub here, ours a counting callback).
            if (mi % 10 == 2 && ctx.activePlayer) {
                const int32_t amount = int32_t(1 + mi % 3000);
                game.map.header.SetU8(0x30, 2);
                game.map.header.SetU8(0x32, 1);
                game.map.header.SetI32(0x40, 6);
                game.map.header.SetI32(0x44, amount);
                uint8_t* info = g + h3mtest::a::kMapInfo;
                info[0x30] = 2;
                info[0x32] = 1;
                Put32(info + 0x40, 6);
                Put32(info + 0x44, uint32_t(amount));
            }
            // QR-Q8-1: the other active-player maps (mi % 10 == 7) get the victory with a resource type past 0..6 and an amount
            // of 0 / 1 / 0x7fffffff by turns: m_resources[type] reads the player record's other fields (7, 8: the visit
            // flags; 60: the next player's record), ours through map::PlayerRecordDword from the image's records.
            if (mi % 10 == 7 && ctx.activePlayer) {
                static const int32_t kTypes[] = {7, 8, 60};
                static const int32_t kAmounts[] = {0, 1, 0x7fffffff};
                // (player 7's record has no next one: 60 there is refused, so player 7 takes 8)
                const int32_t type = ctx.currentPlayer == 7 && (mi / 10) % 3 == 2 ? 8 : kTypes[(mi / 10) % 3];
                const int32_t amount = kAmounts[(mi / 30) % 3];
                game.map.header.SetU8(0x30, 2);
                game.map.header.SetU8(0x32, 1);
                game.map.header.SetI32(0x40, type);
                game.map.header.SetI32(0x44, amount);
                uint8_t* info = g + h3mtest::a::kMapInfo;
                info[0x30] = 2;
                info[0x32] = 1;
                Put32(info + 0x40, uint32_t(type));
                Put32(info + 0x44, uint32_t(amount));
                ++oddResourceMaps;
            }
            // SP-08: perDay's mana loop (GetSpellPointsRestored, the Wizard's Well, the mage guilds' refill) on every
            // other map: a third of the heroes get Mysticism 0..3, the level 1 / 20 / 74 / 75 / 100, the Charm /
            // Talisman / Mystic Orb of Mana or the Wizard's Well (a combination: its parts count too) in the misc
            // slots, the mana 0 / below / at / above the maximum / twice it; some towns get one of them as the
            // visiting or garrison hero (a hacked save's record) with the mage guild built or not. Both sides.
            if (mi % 2 == 0) {
                std::mt19937 rm(uint32_t(mi * 977 + 31));
                static const int16_t kLevels[] = {1, 20, 74, 75, 100};
                static const int32_t kManaArts[] = {73, 74, 75, 138};  // Charm, Talisman, Mystic Orb of Mana; Wizard's Well
                std::vector<int32_t> crafted;
                for (size_t i = 0; i < game.heroes.size(); ++i) {
                    HeroState& h = game.heroes[i];
                    if (rm() % 3) continue;
                    h.secSkill[8] = int8_t(rm() % 4);
                    h.level = kLevels[rm() % 5];
                    for (int slot = 9; slot <= 12; ++slot) h.bodyArtifacts[slot] = {-1, -1};
                    const uint32_t arts = rm() % 5;
                    for (uint32_t k = 0; k < arts && k < 4; ++k) h.bodyArtifacts[9 + k] = {kManaArts[rm() % 4], -1};
                    const std::optional<int32_t> max = h3::adv::MaxSpellPoints(h, tables);
                    if (!max) continue;
                    const uint32_t m = rm() % 5;
                    const int32_t mana = m == 0 ? 0 : m == 1 ? *max - 1 : m == 2 ? *max : m == 3 ? *max + 1 : *max * 2;
                    h.spellPoints = int16_t(mana);
                    WriteHero(HeroAt(g, int(i)), h);
                    crafted.push_back(int32_t(i));
                    ++manaHeroes[std::string("mysticism ") + char('0' + h.secSkill[8])];
                    ++manaHeroes[std::string("mana ") + char('0' + m)];
                    if (arts) ++manaHeroes["mana artifacts"];
                    if (h3::game::WearsArtifact(h, 138, tables)) ++manaHeroes["wizard's well"];
                }
                uint8_t* tb = const_cast<uint8_t*>(Ptr(g + nm::kTowns + 4));
                for (size_t t = 0; t < game.towns.size() && tb && !crafted.empty(); ++t) {
                    h3::game::TownState& town = game.towns[t];
                    if (rm() % 2) continue;
                    const int32_t id = crafted[rm() % crafted.size()];
                    bool used = false;
                    for (const h3::game::TownState& o : game.towns) used |= o.visitingHero == id || o.garrisonHero == id;
                    if (used) continue;
                    const bool garrison = rm() % 2 == 0;
                    int32_t& slot = garrison ? town.garrisonHero : town.visitingHero;
                    if (slot != -1) continue;
                    slot = id;
                    const bool guild = rm() % 2 == 0;
                    if (guild) {
                        town.built |= h3::game::BuildingBit(0);
                        town.builtIncluded |= h3::game::BuildingBit(0);
                    } else {
                        town.built &= ~h3::game::BuildingBit(0);
                        town.builtIncluded &= ~h3::game::BuildingBit(0);
                    }
                    uint8_t* rec = tb + t * h3::game::kTownStateSize;
                    Put32(rec + (garrison ? 0x0c : 0x10), uint32_t(id));
                    for (const auto& [off, bits] : {std::pair<uint32_t, uint64_t>{0x150, town.built}, {0x158, town.builtIncluded}})
                        std::memcpy(rec + off, &bits, 8);
                    ++manaHeroes[std::string(garrison ? "garrison" : "visiting") + (guild ? ", mage guild" : ", no guild")];
                }
            }
            h3::map::ScopedPlayerRecordSource recordSource([g](int p, h3::map::PlayerRecordBytes& rec) {
                std::memcpy(rec.data(), PlayerAt(g, p), rec.size());
                return true;
            });
            dc.checkEndGame = [&resourceWins] {
                ++resourceWins;
                return 0;
            };
            std::string dd;
            for (int day = 0; day < 9 && dd.empty(); ++day) {
                if (h3::adv::PerDay(game, dc) != 0) {
                    ++daysNotReproduced;
                    break;
                }
                ref::CallThis<void>(nm::kPerDay, static_cast<void*>(g));
                auto addDay = [&dd](const char* what, const std::string& diff) {
                    if (!diff.empty() && dd.empty()) dd = std::string(what) + ": " + diff;
                };
                addDay("heroes", CompareHeroes(g, game.heroes));
                addDay("towns", CompareTowns(g, game.towns));
                addDay("players", ComparePlayers(g, game));
                for (int p = 0; p < kPlayerCount && dd.empty(); ++p)
                    for (int k = 0; k < 7; ++k)
                        if (I32At(PlayerAt(g, p) + 0x108 + 4 * k) != game.players[size_t(p)].income[size_t(k)])
                            dd = "income of player " + std::to_string(p);
                addDay("cells", h3mtest::ComparePlacedCells(game.map.map.body, ls.fm));
                addDay("records", CompareRecords(g, game));
                addDay("game", CompareScalars(g, game));
                addDay("header", h3mtest::CompareHeader(game.map.header, hdr));
                if (g[0x90] != game.flag90 && dd.empty()) dd = "game+0x90";
                if (dd.empty() && (*At<int32_t>(nm::kWeekType) != game.weekType || *At<int32_t>(nm::kWeekCreature) != game.weekCreature ||
                                   *At<int32_t>(nm::kMonthType) != game.monthType || *At<int32_t>(nm::kMonthCreature) != game.monthCreature))
                    dd = "week/month globals";
                addDay("lists", h3mtest::CompareLists(game.map.map.objects, ls.lists, h3mtest::Vec(ls.fm + 0x10, 12).begin, true));
                addDay("RNG", !rngtrace::SameRng(h3mtest::o::kRand, game.rng) ? "state" : "");
                if (dd.empty()) ++daysCompared;
                else dd = "day " + std::to_string(day + 1) + " " + dd;
            }
            if (!dd.empty() && bad++ < 10) test::Fail(__FILE__, __LINE__, name + " (perDay): " + dd);
        }
        towns += game.towns.size();
        for (const PlayerState& p : game.players) heroesOnMap += size_t(std::max<int8_t>(p.heroCount, 0));
        townHeroes += game.showHeroRecords.size();
        shroud += game.shroudRecords.size();
        banks += game.lists.creatureBanks.size();
        markets += game.lists.blackMarkets.size();
        gates += game.lists.gates.positions.size();
        grails += game.grail.present;
        quests += mobj.quests.size();
        for (const PlayerState& p : game.players)
            for (int32_t t : p.tavernHeroes) recruits += t >= 0;
        for (uint8_t x : game.isDead) dead += x;
        chosenUsed += withChosen;
        tutorials += game.tutorial;
        campaigns += game.campaign;
        for (int p = 0; p < kPlayerCount; ++p) bonusArts += !game.isDead[size_t(p)] && game.bonus[size_t(p)] == 0;
        for (const HeroState& h : game.heroes) levelUps += h.level > 1;
        const std::string& text = game.rumour.text;
        if (std::find(s.canned.begin(), s.canned.end(), text) != s.canned.end())
            ++rumourKinds["canned"];
        else if (std::any_of(sc.rumors.begin(), sc.rumors.end(), [&](const Rumor& x) { return x.text == text; }))
            ++rumourKinds["map"];
        else
            ++rumourKinds["special"];
        ResetDefs(s, game.map.map.objects);
    }
    std::memcpy(At<void>(nm::kLobbyBonus), savedBonus.data(), 32);
    std::memcpy(At<void>(nm::kTerrainStats), savedStats, sizeof savedStats);
    for (int k = 0; k < kPlayerCount; ++k) At<int32_t>(nm::kLobbyHeroes)[k] = -1;
    int nr = 0;
    for (const auto& e : notReproduced) nr += e.second;
    std::printf("  %d maps compared whole (%d not loaded, %d not reproduced by our side, %d faulted in the image); "
                "%zu towns, %zu heroes in the players' lists (%zu by createTownHeroes), %zu heroes above level 1, %zu "
                "shroud records, %zu creature banks, %zu black markets, %zu gates, %zu grails placed, %zu quests, %zu "
                "tavern heroes, %zu dead players, %zu bonus artifacts; %zu maps with chosen heroes, %zu tutorials, %zu "
                "in a campaign state; rumours:",
                compared, notLoaded, nr, faulted, towns, heroesOnMap, townHeroes, levelUps, shroud, banks, markets, gates,
                grails, quests, recruits, dead, bonusArts, chosenUsed, tutorials, campaigns);
    for (const auto& e : rumourKinds) std::printf(" %s %d", e.first.c_str(), e.second);
    std::printf("\n  GF-GAME-03: %zu maps x %zu passes (difficulties and options by pass)", maps.size(), passes);
    std::printf("\n  perDay: %d days compared, %d maps where a day is not reproduced\n", daysCompared, daysNotReproduced);
    std::printf("  %d towns with a garrison hero of Knowledge <= 0%c", garrisonKnowledge, 10);
    std::printf("  \"accumulate resources\" met at the day's income: ours %d, the image's checkEndGame %d%c", resourceWins,
                g_perDayEndGames, 10);
    std::printf("  QR-Q8-1: %d maps with the resource type past 0..6%c", oddResourceMaps, 10);
    CHECK_EQ(resourceWins, g_perDayEndGames);
    std::printf("  SP-08 mana:");
    for (const auto& e : manaHeroes) std::printf(" %s %d,", e.first.c_str(), e.second);
    std::printf("%c", 10);
    for (const char* a : {"mysticism 0", "mysticism 3", "mana 0", "mana 1", "mana 2", "mana 3", "mana 4", "mana artifacts",
                          "wizard's well", "garrison, mage guild", "garrison, no guild", "visiting, mage guild",
                          "visiting, no guild"})
        NEED_REACHED(std::string("SP-08 arm not reached: ") + a, manaHeroes.count(a) != 0);
    for (const auto& e : notReproduced) std::printf("  not reproduced at %s: %d\n", e.first.c_str(), e.second);
    for (const std::string& n : notReproducedMaps) std::printf("    %s\n", n.c_str());
    CHECK_EQ(bad, 0);
}
