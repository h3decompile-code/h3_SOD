// Diff tests of game::processOnMapHeroes and game::createTownHeroes with hero::initialize(HeroExtra), obscureCell,
// hero/town::placeInMap and town::giveSpells (h3/map/newmap_heroes.*), and of the experience, level-up, scouting and
// artifact helpers (h3/game/hero_level.*). The image runs its own functions with the tables its own loaders made; our
// side uses our loaders on the same files and exe. Every comparison covers the whole 0x492-byte hero record (the
// biography by content; the stack bits of the packed position +0x07 apart), plus everything else the functions write
// and the RNG state and sRand's seed global afterwards.
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "difftest/throw_catch.h"
#include "difftest/coverage.h"
#include "difftest/h3m_load_stand.h"
#include "difftest/h3m_objects_stand.h"
#include "difftest/h3m_stand.h"
#include "h3/adv/adv_spells.h"
#include "h3/content/ids.h"
#include "h3/adv/hero_context.h"
#include "difftest/rng_trace.h"
#include "difftest/ui_stand.h"
#include "h3/adv/terrain_cost.h"
#include "h3/game/database.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_state.h"
#include "h3/game/texts.h"
#include "h3/game/town_state.h"
#include "h3/map/game_setup.h"
#include "h3/map/newmap_heroes.h"
#include "h3/map/town_setup.h"
#include "h3/res/gzip.h"
#include "h3/mod/options.h"
#ifdef H3_HD_STAND
#include "difftest/hd_options.h"
#endif
#include "test.h"

using namespace h3::game;
using h3::map::kNotReproduced;
using h3::map::MapCell;
using h3::map::HeroPlacement;
using h3::map::PlayerState;
using h3::map::ShowHeroRecord;
using h3mtest::At;
using h3mtest::Ptr;
using h3mtest::U32At;
using h3mtest::VcStr;

namespace {
namespace nh {
constexpr ref::Addr kProcessHeroes = {0x4caad0, 0x4cabd0};     // thiscall game::processOnMapHeroes()
constexpr ref::Addr kCreateTownHeroes = {0x4c9d00, 0x4c9e00};  // thiscall game::createTownHeroes(HeroId*)
constexpr ref::Addr kInitializeExtra = {0x4d8da0, 0x4d8ab0};   // thiscall hero::initialize(HeroExtra const*)
constexpr ref::Addr kInitialize = {0x4d8990, 0x4d86a0};        // thiscall hero::initialize(short)
constexpr ref::Addr kScouting = {0x4e42e0, 0x4e3fc0};          // thiscall H3Hero::GetScoutingRadius() -> int
constexpr ref::Addr kGetExperience = {0x4da610, 0x4da320};     // fastcall hero::getExperience(level) -> int
constexpr ref::Addr kGiveExperience = {0x4e3620, 0x4e3300};    // thiscall hero::giveExperience(n, check, msg) -> int
constexpr ref::Addr kCheckLevel = {0x4da990, 0x4da6a0};        // thiscall hero::checkLevel()
constexpr ref::Addr kSkillAward = {0x4daf70, 0x4dac80};        // fastcall getSkillAward(hero, min, max, exclude)
constexpr ref::Addr kChooseSkill = {0x52c0b0, 0x52bf00};       // fastcall aiChooseSecondarySkill(hero, a, b, ai)
constexpr ref::Addr kSkillValue = {0x524b70, 0x5249c0};        // fastcall getSkillValue(hero, skill, ai)
constexpr ref::Addr kWantsSkill = {0x5252b0, 0x525100};        // fastcall wantsSkill(hero, skill, ai) -> u8
constexpr ref::Addr kRemoveArtifact = {0x4e2e40, 0x4e2b40};    // thiscall H3Hero::RemoveArtifact(slot)
constexpr ref::Addr kAddToBackpack = {0x4e3200, 0x4e2f00};     // thiscall hero::addToBackpack(art*, index)
constexpr ref::Addr kObscureCell = {0x4d7840, 0x4d7550};       // thiscall type_obscuring_object::obscureCell(type, id)
constexpr ref::Addr kHeroPlaceInMap = {0x4d7b70, 0x4d7880};    // thiscall hero::placeInMap(player, position, flag)
constexpr ref::Addr kGiveSpells = {0x5be430, 0x5be840};        // thiscall town::giveSpells(hero*)
constexpr ref::Addr kInitCreatures = {0x47abc0, 0x47b240};     // fastcall() -> u8 (crtraits.txt)
constexpr ref::Addr kInitHeroes = {0x4e6850, 0x4e6530};        // fastcall() -> u8 (hotraits.txt)
constexpr ref::Addr kInitClasses = {0x4e69d0, 0x4e66b0};       // fastcall() -> u8 (hctraits.txt)
constexpr ref::Addr kInitSpecs = {0x4d7410, 0x4d7120};         // fastcall() -> u8 (HeroSpec.txt, stays cached)
constexpr ref::Addr kInitBallistics = {0x4d74b0, 0x4d71c0};    // fastcall() -> u8 (ballist.txt, movement.txt)
constexpr ref::Addr kTownProcess = {0x4ca730, 0x4ca830};       // thiscall game::processOnMapTowns()
constexpr ref::Addr kNameCtor = {0x50c8d0, 0x50c5a0};          // thiscall H3IndexVector::H3IndexVector(min, max)
constexpr ref::Addr kGameData = {0x4eb810, 0x4eb4f0};          // fastcall initializeGameData()
constexpr ref::Addr kTownNames = {0x5b9970, 0x5b9a50};         // fastcall initializeTownNameText() -> u8
constexpr ref::Addr kBuildingCosts = {0x5c18c0, 0x5c1ca0};     // fastcall town::initializeBuildingCostsTables() -> u8
constexpr ref::Addr kRefresh = {0x4c9650, 0x4c9750};           // thiscall H3Main::RefreshMapItemAppearrance(cell)
constexpr ref::Addr kNamePools = {0x6971f0, 0x696210};         // H3IndexVector[9]
constexpr ref::Addr kNameTable = {0x6a60b0, 0x6a50c8};         // char*[144]
constexpr ref::Addr kNameTablePtr = {0x6a7df4, 0x6a6e0c};      // H3TextTable* (townname.txt)
constexpr ref::Addr kNewMapFlag = {0x698450, 0x697470};
constexpr ref::Addr kLastSeed = {0x67fbe4, 0x67ebec};          // sRand's seed
constexpr ref::Addr kTerrainStats = {0x6818b0, 0x6808b8};      // aiExamineMap: double[4]
constexpr ref::Addr kCurrentPlayer = {0x69ccf4, 0x69bd18};
constexpr ref::Addr kReplaying = {0x696a54, 0x695a74};
constexpr ref::Addr kNetwork = {0x6977d8, 0x6967f8};           // sendMapChange sends when this and the next are set
constexpr ref::Addr kNetworkGame = {0x69959c, 0x6985c4};
constexpr ref::Addr kShowHeroVtable = {0x63df4c, 0x63cf2c};
// Game object fields.
constexpr uint32_t kSetups = 0xa4, kCampaignMapIndex = 0x1f45a, kBigCampaignIndex = 0x1f45c, kMapKind = 0x1f698;
constexpr uint32_t kDifficulty = 0x1f6d8, kHeroMaybe = 0x1f844, kMapInfo = 0x1f86c, kPlayers = 0x20ad0;
constexpr uint32_t kTowns = 0x21614, kHeroOwner = 0x4df18, kHiredBy = 0x4dfb4, kMines = 0x4e38c, kBanned = 0x4e658;
constexpr uint32_t kRecords = 0x4e7ac;
}  // namespace nh

bool Eng() { return ref::CurrentBuild() != ref::Build::Rus; }
int32_t I32(const uint8_t* p) { return int32_t(U32At(p)); }
void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
uint8_t* HeroAt(uint8_t* g, int i) { return g + kGameHeroes + size_t(i) * kHeroStateSize; }
uint8_t* SetupAt(uint8_t* g, int i) { return g + nh::kSetups + size_t(i) * h3::map::kHeroSetupSize; }
void* ImageNew(size_t n) { return ref::CallCdecl<void*>(h3mtest::o::kNew, unsigned(n)); }

void PutVcStr(uint8_t* s, const std::string& v) {
    if (VcStr(s) != v) ref::CallThis<void*>(h3mtest::o::kStrAssign, static_cast<void*>(s), v.c_str(), unsigned(v.size()));
}

// Our hero into the image's record (every field, the biography through the image's string).
void WriteHero(uint8_t* e, const HeroState& h) {
    uint8_t buf[kHeroStateSize];
    std::memcpy(buf, e, sizeof buf);
    HeroToBytes(h, buf);
    std::memcpy(e, buf, kHeroBiographyOffset);
    std::memcpy(e + kHeroBiographyOffset + 16, buf + kHeroBiographyOffset + 16, kHeroStateSize - kHeroBiographyOffset - 16);
    PutVcStr(e + kHeroBiographyOffset, h.biography);
}

// The bits of a packed position the original takes from its stack (+0x07 of a hero, the records' positions).
constexpr uint32_t kPositionBits = 0x3fff03ffu;

// The fields where the image's record differs from ours ("name[+byte] image/ours"), empty if none. The stack bits of
// the packed position are taken from the image.
std::string DiffHero(const uint8_t* e, const HeroState& h) {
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

// All 156 heroes: the first difference, empty if none.
std::string CompareHeroes(uint8_t* g, const std::vector<HeroState>& heroes) {
    for (int i = 0; i < kHeroCount; ++i) {
        const std::string d = DiffHero(HeroAt(g, i), heroes[size_t(i)]);
        if (!d.empty()) return "hero " + std::to_string(i) + ": " + d;
    }
    return {};
}

// Our town into the image's record (the name through the image's string).
void WriteTown(uint8_t* e, const TownState& t) {
    uint8_t buf[kTownStateSize];
    std::memcpy(buf, e, sizeof buf);
    TownToBytes(t, buf);
    std::memcpy(e, buf, kTownNameOffset);
    std::memcpy(e + kTownNameOffset + 16, buf + kTownNameOffset + 16, kTownStateSize - kTownNameOffset - 16);
    PutVcStr(e + kTownNameOffset, t.name);
}

std::string CompareTowns(const uint8_t* g, const std::vector<TownState>& ours) {
    const uint8_t* b = Ptr(g + nh::kTowns);
    const size_t n = b ? size_t(Ptr(g + nh::kTowns + 4) - b) / kTownStateSize : 0;
    if (n != ours.size()) return "town count " + std::to_string(n) + "/" + std::to_string(ours.size());
    for (size_t i = 0; i < n; ++i) {
        uint8_t buf[kTownStateSize] = {};
        TownToBytes(ours[i], buf);
        const uint8_t* e = b + i * kTownStateSize;
        for (const TownField& f : TownFields())
            if (std::memcmp(e + f.offset, buf + f.offset, f.size) != 0) return "town " + std::to_string(i) + " " + f.name;
        if (VcStr(e + kTownNameOffset) != ours[i].name) return "town " + std::to_string(i) + " name";
    }
    return {};
}

bool SameRng(h3::Random& rng) { return rngtrace::SameRng(h3mtest::o::kRand, rng); }
void Seed(h3::Random& rng, uint32_t seed) {
    ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
    rng.Seed(seed);
}

template <class T>
struct SavedGlobal {
    T* p;
    T saved;
    explicit SavedGlobal(ref::Addr a) : p(At<T>(a)), saved(*p) {}
    ~SavedGlobal() { *p = saved; }
};

// The image's event records: show-hero records against ours (the hero pointer as an index, the stack bits of the
// positions apart).
void ClearRecords(uint8_t* g) { std::memcpy(g + nh::kRecords + 8, g + nh::kRecords + 4, 4); }
// `looks`: the shroud records made with them (HD+.MapRules: a hero put into a town looks around at once).
std::string CompareShowRecords(uint8_t* g, const std::vector<ShowHeroRecord>& ours,
                               const std::vector<h3::map::ShroudRecord>& looks = {}) {
    const std::vector<const uint8_t*> all =
        h3mtest::RecordsByKind(g + nh::kRecords, uint32_t(ref::Addr{0x63df7c, 0x63cf5c}), looks.size() + ours.size());
    const size_t n = all.size() - std::min(all.size(), looks.size());
    if (all.size() != ours.size() + looks.size())
        return "record count " + std::to_string(all.size()) + "/" + std::to_string(looks.size()) + "+" + std::to_string(ours.size());
    for (size_t i = 0; i < looks.size(); ++i) {
        const h3mtest::ImageVec c = h3mtest::Vec(all[i] + 8, 8);
        if (c.count != looks[i].entries.size() || std::memcmp(c.begin, looks[i].entries.data(), c.count * 8) != 0)
            return "look " + std::to_string(i);
    }
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* r = all[looks.size() + i];
        const ShowHeroRecord& o = ours[i];
        const bool same = U32At(r) == uint32_t(nh::kShowHeroVtable) && r[4] == o.currentPlayer &&
                          U32At(r + 8) == uint32_t(uintptr_t(HeroAt(g, o.hero))) && r[0xc] == o.player &&
                          int8_t(r[0xd]) == o.oldOwner && r[0xe] == 0 &&
                          (U32At(r + 0x10) & kPositionBits) == (o.position & kPositionBits) &&
                          (U32At(r + 0x14) & kPositionBits) == (o.oldPosition & kPositionBits) && r[0x18] == o.unk18 &&
                          r[0x19] == o.inBoat;
        if (!same) return "record " + std::to_string(i);
    }
    return {};
}

// The players' hero lists (count +0x01, heroes +0x08: 8 entries).
void ReadPlayers(const uint8_t* g, std::array<PlayerState, 8>& out) {
    for (int p = 0; p < 8; ++p) {
        const uint8_t* e = g + nh::kPlayers + 0x168 * size_t(p);
        out[size_t(p)].heroCount = int8_t(e[1]);
        for (int k = 0; k < 8; ++k) out[size_t(p)].heroes[size_t(k)] = I32(e + 8 + 4 * k);
    }
}
std::string ComparePlayers(const uint8_t* g, const std::array<PlayerState, 8>& ours) {
    std::array<PlayerState, 8> theirs;
    ReadPlayers(g, theirs);
    for (int p = 0; p < 8; ++p)
        if (theirs[size_t(p)].heroCount != ours[size_t(p)].heroCount || theirs[size_t(p)].heroes != ours[size_t(p)].heroes)
            return "player " + std::to_string(p) + " heroes";
    return {};
}

// heroOwner and heroMayBeHiredBy.
std::string CompareOwners(const uint8_t* g, const h3::map::ScenarioState& s);
// The hero setups (the biography strings and the position words' stack bits apart), heroOwner, heroMayBeHiredBy.
std::string CompareScenario(const uint8_t* g, const h3::map::ScenarioState& s) {
    using h3::map::kBiographyOffset;
    using h3::map::kHeroSetupSize;
    for (int i = 0; i < kHeroCount; ++i) {
        const uint8_t* e = g + nh::kSetups + size_t(i) * kHeroSetupSize;
        const uint8_t* m = s.Setup(i);
        for (size_t k = 0; k < kHeroSetupSize; ++k) {
            if (k >= kBiographyOffset && k < kBiographyOffset + 16) continue;
            uint8_t mask = 0xff;
            if (k == 0x302) mask = 0x03;
            if (k == 0x304) mask = 0x3f;
            if ((e[k] & mask) != (m[k] & mask)) return "setup " + std::to_string(i) + " +" + std::to_string(k);
        }
    }
    return CompareOwners(g, s);
}
std::string CompareOwners(const uint8_t* g, const h3::map::ScenarioState& s) {
    if (std::memcmp(g + nh::kHeroOwner, s.heroOwner.data(), s.heroOwner.size()) != 0) return "heroOwner";
    if (std::memcmp(g + nh::kHiredBy, s.heroMayBeHiredBy.data(), 4 * s.heroMayBeHiredBy.size()) != 0) return "hiredBy";
    return {};
}

// The campaign globals of the image from ours.
void PutCampaign(uint8_t* g, const HeroWorld& w) {
    *At<uint8_t>(h3mtest::a::kCampaignFlag) = w.campaign ? 1 : 0;
    g[nh::kCampaignMapIndex] = uint8_t(w.campaignMapIndex);
    Put32(g + nh::kBigCampaignIndex, uint32_t(w.bigCampaignIndex));
}

// The game state getMobility, canEquip and the campaign checks read, in the image's game object.
struct WorldBuffers {
    std::vector<uint8_t> mines, towns;
};
void PutWorld(uint8_t* g, const HeroWorld& w, WorldBuffers& b) {
    Put32(g + nh::kMapKind, uint32_t(w.mapKind));
    g[nh::kDifficulty] = uint8_t(w.difficulty);
    for (int p = 0; p < 8; ++p) {
        uint8_t* e = g + nh::kPlayers + 0x168 * size_t(p);
        e[0xe2] = w.players[size_t(p)].isHuman;
        Put32(e + 0x34, uint32_t(w.players[size_t(p)].aiType));
    }
    b.mines.assign(w.mines.size() * 0x40 + 0x40, 0);
    for (size_t i = 0; i < w.mines.size(); ++i) {
        b.mines[0x40 * i] = uint8_t(w.mines[i].owner);
        b.mines[0x40 * i + 1] = uint8_t(w.mines[i].type);
    }
    b.towns.assign(w.towns.size() * 0x168 + 0x168, 0);
    for (size_t i = 0; i < w.towns.size(); ++i) {
        b.towns[0x168 * i + 1] = uint8_t(w.towns[i].owner);  // SoD_SP's MovementBugs reads it in getMobility
        b.towns[0x168 * i + 4] = w.towns[i].type;
        std::memcpy(&b.towns[0x168 * i + 0x150], w.towns[i].built, 8);
    }
    auto vec = [&](uint32_t off, std::vector<uint8_t>& v, size_t used, bool null) {
        Put32(g + off, null ? 0 : uint32_t(uintptr_t(v.data())));
        Put32(g + off + 4, null ? 0 : uint32_t(uintptr_t(v.data() + used)));
    };
    vec(nh::kMines, b.mines, w.mines.size() * 0x40, w.mines.empty());
    vec(nh::kTowns, b.towns, w.towns.size() * 0x168, w.towns.empty());
    PutCampaign(g, w);
}
void ClearWorld(uint8_t* g) {
    for (uint32_t off : {nh::kMines, nh::kMines + 4, nh::kTowns, nh::kTowns + 4}) Put32(g + off, 0);
    *At<uint8_t>(h3mtest::a::kCampaignFlag) = 0;
}

HeroWorld RandomWorld(std::mt19937& r) {
    HeroWorld w;
    w.rus = !Eng();
    w.mapKind = int32_t(r() % 3);
    w.difficulty = int8_t(r() % 5);
    for (HeroWorld::Player& p : w.players) {
        p.isHuman = uint8_t(r() % 2);
        p.aiType = int32_t(r() % 4);
    }
    for (int i = int(r() % 6); i > 0; --i) w.mines.push_back({int8_t(int(r() % 9) - 1), int8_t(r() % 2 ? 100 : int(r() % 8))});
    for (int i = int(r() % 4); i > 0; --i) {
        HeroWorld::Town t;
        t.type = uint8_t(r() % 9);
        t.built[0] = uint32_t(r());
        w.towns.push_back(t);
    }
    if (r() % 3 == 0) {
        w.campaign = true;
        static const int32_t kBig[] = {8, 8, 14, 14, 3};
        w.bigCampaignIndex = kBig[r() % 5];
        w.campaignMapIndex = int8_t(r() % 2 ? 3 : r() % 4);
    }
    return w;
}

// The stand: the image's trait tables by its own loaders, ours by our early-setup chain from the same files; the town
// tables and name pools (as Diff_TownState); our level and hero constants from the exe.
struct Stand {
    h3mtest::MapStand& st;
    h3::res::ExeImage exe;
    GameDatabase db;
    HeroConstants heroConsts;
    HeroLevelConstants levelConsts;
    TownConstants townConsts;
    std::vector<const char*> townNames;
    bool ok = false;

    explicit Stand(h3mtest::MapStand& stand) : st(stand) {
        if (!st.Ready()) return;
        if (!exe.Open(ref::ExePath())) return;
        if (!LoadEarlySetupData(st.rc, exe, ref::ExeFor<ExeLayout>(), db, false)) return;
        if (!LoadHeroConstants(exe, ref::ExeFor<HeroExeData>(), heroConsts)) return;
        if (!LoadHeroLevelConstants(exe, ref::ExeFor<HeroLevelExeData>(), levelConsts)) return;
        ref::CallCdecl<void>(h3mtest::a::kArtMasksCtor);
        ref::CallCdecl<void>(h3mtest::a::kArtCombosCtor);
        for (ref::Addr init : {nh::kInitCreatures, h3mtest::a::kInitArtifacts, h3mtest::a::kInitSpells, nh::kInitHeroes,
                               nh::kInitClasses, nh::kInitSpecs, nh::kInitBallistics})
            if (ref::CallFast<uint8_t>(init) != 1) return;
        if (ref::CallFast<uint8_t>(nh::kBuildingCosts) != 1) return;
        ref::CallFast<void>(nh::kGameData);
        if (!LoadTownConstants(exe, ref::ExeFor<TownExeData>(), db.buildingCosts, townConsts)) return;
        if (ref::CallFast<uint8_t>(nh::kTownNames) != 1) return;
        townNames = db.texts.Table(TextTableId::TownNames).a;
        for (int k = 0; k < kTownTypeCount; ++k) {
            uint8_t* v = At<uint8_t>(nh::kNamePools) + 0x18 * k;
            if (U32At(v + 0xc) == 0) ref::CallThis<void*>(nh::kNameCtor, static_cast<void*>(v), 0, 15);
        }
        ok = true;
    }
    ~Stand() {
        h3mtest::PurgeRefCache("HeroSpec.txt");
        h3mtest::PurgeRefCache("townname.txt");
        std::memset(At<void>(nh::kNameTable), 0, 144 * 4);
        *At<uint32_t>(nh::kNameTablePtr) = 0;
    }
    HeroTables Tables() const {
        HeroTables t;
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

// RefreshMapItemAppearrance (processOnMapTowns) patched to a no-op that pops the cell argument (RET 4).
struct RefreshPatch {
    uint8_t saved[3];
    RefreshPatch() {
        uint8_t* p = At<uint8_t>(nh::kRefresh);
        std::memcpy(saved, p, 3);
        p[0] = 0xC2;
        p[1] = 0x04;
        p[2] = 0x00;
    }
    ~RefreshPatch() { std::memcpy(At<uint8_t>(nh::kRefresh), saved, 3); }
};

// Fills the stack below the caller with v (processOnMapTowns' town prototype is a stack local).
__declspec(noinline) void FillStack(uint8_t v) {
    volatile uint8_t buf[0x3000];
    for (size_t i = 0; i < sizeof buf; ++i) buf[i] = v;
}

TownState PatternTown(uint8_t v) {
    uint8_t raw[kTownStateSize];
    std::memset(raw, v, sizeof raw);
    TownState t;
    TownFromBytes(raw, t);
    return t;
}

// A hero in a state the game reaches: hero::initialize of a random id, then random experience, level, skills, primary
// skills, counters and a few artifacts given the game's way (owner -1: no player branches).
HeroState GameHero(std::mt19937& r, int id, const HeroTables& t, const HeroWorld& w, h3::Random& rng) {
    HeroState h;
    InitializeHero(h, int16_t(id), t, rng);
    h.heroClass = r() % 8 == 0 ? int32_t(r() % kHeroClassCount) : h.heroClass;
    h.level = int16_t(r() % 4 == 0 ? 1 : 1 + r() % 40);
    h.experience = int32_t(r() % 4 == 0 ? r() % 2000 : r() % 200000);
    if (r() % 20 == 0) h.experience = int32_t(r());
    h.levelSeed = uint8_t(r());
    h.unk90 = uint8_t(r() % 4 == 0 ? r() : r() % 20);
    h.unk3f = int16_t(r() % 4 == 0 ? int(r() % 60) - 10 : int(r() % 20));
    for (int8_t& s : h.secSkill) s = int8_t(r() % 3 == 0 ? r() % 4 : 0);
    if (r() % 10 == 0) h.secSkill[r() % kSecondarySkillCount] = int8_t(int(r() % 8) - 2);
    int known = 0;
    for (int8_t s : h.secSkill) known += s != 0;
    h.secSkillCount = r() % 5 == 0 ? int32_t(r() % 10) : std::min(known, 8);
    for (int8_t& p : h.primarySkill) p = int8_t(r() % 10 == 0 ? r() : r() % 20);
    h.flags = uint32_t(r() % 3 == 0 ? r() : 0) & ~0x1000000u;
    h.owner = int8_t(r() % 3 == 0 ? int(r() % 8) : -1);
    for (int n = int(r() % 5); n > 0; --n) {
        static const int32_t kPicks[] = {52, 53, 0, 1, 4, 5, 6, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140};
        HeroArtifact a{r() % 2 ? kPicks[r() % 19] : int32_t(r() % kArtifactCount), -1};
        if (a.id == 1) a.extra = int32_t(r() % kHeroSpellCount);
        const int8_t owner = h.owner;
        h.owner = -1;
        GiveArtifact(h, a, t, w);
        h.owner = owner;
    }
    h.isVisible = uint8_t(r() % 6 == 0);
    return h;
}

}  // namespace

// Our constants against the image's memory: the experience words (levels 1..12), the growth factor, the scouting,
// Archery and First Aid windows, the divisors, the school list and campaign 14's banned skills.
TEST(Diff_NewMapHeroes_Constants) {
    h3::res::ExeImage exe;
    if (!exe.Open(ref::ExePath())) SKIP("no exe");
    const HeroLevelExeData d = ref::ExeFor<HeroLevelExeData>();
    HeroLevelConstants c;
    CHECK(LoadHeroLevelConstants(exe, d, c));
    CHECK(std::memcmp(At<void>(d.experience), c.experience, sizeof c.experience) == 0);
    CHECK(std::memcmp(At<void>(d.experienceGrowth), &c.experienceGrowth, 8) == 0);
    CHECK(std::memcmp(At<void>(d.scouting - 512), c.scouting, sizeof c.scouting) == 0);
    CHECK(std::memcmp(At<void>(d.archeryValue - 512), c.archeryValue, sizeof c.archeryValue) == 0);
    CHECK(std::memcmp(At<void>(d.estatesAiValue - 512), c.estatesAiValue, sizeof c.estatesAiValue) == 0);
    CHECK(std::memcmp(At<void>(d.pathfindingDivisor), &c.pathfindingDivisor, 8) == 0);
    CHECK(std::memcmp(At<void>(d.navigationDivisor), &c.navigationDivisor, 8) == 0);
    CHECK(std::memcmp(At<void>(d.schools), c.schools, sizeof c.schools) == 0);
    CHECK(std::memcmp(At<void>(d.campaignBanned), c.campaignBanned, sizeof c.campaignBanned) == 0);
    int bad = 0;
    for (int level = 1; level < 400; ++level) {
        const std::optional<int32_t> ours = ExperienceForLevel(level, c);
        const int32_t theirs = ref::CallFast<int32_t>(nh::kGetExperience, level);
        if ((!ours || *ours != theirs) && bad++ < 5)
            test::Fail(__FILE__, __LINE__, "getExperience(" + std::to_string(level) + ")");
    }
    std::printf("  levels 1..12: %d %d %d .. %d; level 13: %d, level 100: %d; growth %g; scouting %d %d %d %d\n",
                c.experience[0], c.experience[1], c.experience[2], c.experience[11], *ExperienceForLevel(13, c),
                *ExperienceForLevel(100, c), c.experienceGrowth, c.scouting[128], c.scouting[129], c.scouting[130],
                c.scouting[131]);
    CHECK_EQ(bad, 0);
}

// TH-A1: siegeArtifactToCreature GOG 0x550360 (fastcall engine): its jump table at 0x55038c reads 0x55036f, 0x550375,
// 0x550381, 0x55037b for the artifacts 3..6, i.e. catapult 0x91, ballista 0x92, ammo cart (5) 0x94, first aid tent (6)
// 0x93, and -1 outside 3..6 - the decompilation's mapping (no swapped entries in the GOG exe). Our two tables
// (ai_town_visit.cpp's and ai_event.cpp's kSiegeCreature) are the same; checked here against the image for -2..12.
TEST(Diff_SiegeArtifactToCreature) {
    h3mtest::MapStand st(test::OriginalDir());
    Stand s(st);
    if (!s.ok) SKIP("no game data");
    constexpr uistand::GogAddr kSiegeArtifactToCreature = 0x550360;
    using h3::content::CreatureId;
    const int32_t expected[4] = {h3::content::Raw(CreatureId::Catapult), h3::content::Raw(CreatureId::Ballista),
                                 h3::content::Raw(CreatureId::AmmoCart), h3::content::Raw(CreatureId::FirstAidTent)};
    CHECK_EQ(expected[2], 0x94);
    CHECK_EQ(expected[3], 0x93);
    for (int engine = -2; engine <= 12; ++engine) {
        const int32_t theirs = ref::CallFast<int32_t>(kSiegeArtifactToCreature, engine);
        const int32_t ours = engine >= 3 && engine <= 6 ? expected[engine - 3] : -1;
        if (theirs != ours)
            test::Fail(__FILE__, __LINE__, "engine " + std::to_string(engine) + ": " + std::to_string(theirs) + "/" +
                                               std::to_string(ours));
    }
}

// TH-A3: random(min, max) GOG 0x50b230 (fastcall): min == max returns max and max < min returns min with no rand()
// call (asm: the two compares before `call rand`); otherwise min + rand() % (max - min + 1) (idiv). Range(5, 5),
// Range(5, 4) and random bounds: the result and the generator's state after equal the image's.
TEST(Diff_RandomRangeBounds) {
    h3mtest::MapStand st(test::OriginalDir());
    Stand s(st);
    if (!s.ok) SKIP("no game data");
    constexpr uistand::GogAddr kRandom = 0x50b230;  // fastcall random(min, max)
    std::mt19937 r(0x50b230);
    h3::Random rng;
    int bad = 0, equalBounds = 0, reversed = 0;
    const int n = 2 + test::Cases(4000);
    for (int c = 0; c < n && bad < 8; ++c) {
        int lo = 5, hi = c == 0 ? 5 : 4;
        if (c >= 2) {
            const int kind = int(r() % 4);
            lo = int(r() % 200) - 100;
            hi = kind == 0 ? lo : kind == 1 ? lo - 1 - int(r() % 50) : lo + int(r() % 300);
        }
        equalBounds += lo == hi;
        reversed += hi < lo;
        Seed(rng, uint32_t(r()));
        const int theirs = ref::CallFast<int>(kRandom, lo, hi);
        const int ours = rng.Range(lo, hi);
        std::string d;
        if (theirs != ours) d = "the result " + std::to_string(theirs) + "/" + std::to_string(ours);
        else if (!SameRng(rng)) d = "the generator's state after";
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "random(" + std::to_string(lo) + ", " + std::to_string(hi) + "): " + d);
    }
    std::printf("  %d calls: %d with min == max, %d with max < min\n", n, equalBounds, reversed);
    CHECK(equalBounds > 0 && reversed > 0);
    CHECK_EQ(bad, 0);
}

// The level-up chain directly on random hero states: giveExperience (with and without checkLevel, level limits 0..255,
// huge amounts), checkLevel, getSkillAward (every range and exclusion), getSkillValue / wantsSkill /
// aiChooseSecondarySkill (without the army), GetScoutingRadius, RemoveArtifact and addToBackpack; random banned skills,
// aiExamineMap statistics (NaN too) and the campaign cases (campaign 14's hero 45, campaign 8).
TEST(Diff_NewMapHeroes_Levels) {
    h3mtest::MapStand st(test::OriginalDir());
    Stand s(st);
    if (!s.ok) SKIP("no game data");
    uint8_t* g = h3mtest::NewGame();
    h3mtest::MapStand::Use(g);
    const HeroTables t = s.Tables();
    SavedGlobal<int32_t> flag(nh::kNewMapFlag);
    SavedGlobal<uint32_t> seedGlobal(nh::kLastSeed);
    double savedStats[4];
    std::memcpy(savedStats, At<void>(nh::kTerrainStats), sizeof savedStats);
    *flag.p = 1;
    std::mt19937 r(61);
    h3::Random rng, heroRng;
    int bad = 0, runs[8] = {}, notReproduced = 0, levelUps = 0, capped = 0;
    // DI-Q7-2 (its own stream): getSkillValue with the army weighed (complexChoice 1), now and then a hacked creature
    // type in the army (past the table: its traits row read unchecked), for the skills that weigh only the army.
    std::mt19937 hack(0xd1072);
    int armyValues = 0, hackedTypes = 0;
    for (int round = 0; round < test::Cases(12000); ++round) {
        HeroWorld w = RandomWorld(r);
        WorldBuffers wb;
        PutWorld(g, w, wb);
        HeroLevelWorld lw;
        lw.tables = &t;
        lw.constants = &s.levelConsts;
        lw.world = &w;
        std::array<uint8_t, kSecondarySkillCount> banned{};
        for (uint8_t& b : banned) b = uint8_t(r() % 6 == 0 ? 1 + r() % 3 : 0);
        std::memcpy(g + nh::kBanned, banned.data(), banned.size());
        lw.bannedSkills = banned.data();
        lw.maxHeroLevel = uint8_t(r() % 3 == 0 ? (r() % 4 == 0 ? r() % 256 : 1 + r() % 30) : 0);
        g[nh::kMapInfo + 0x0b] = lw.maxHeroLevel;
        for (double& v : lw.terrain) v = r() % 10 == 0 ? std::numeric_limits<double>::quiet_NaN() : double(r() % 1001) / 1000.0;
        std::memcpy(At<void>(nh::kTerrainStats), lw.terrain, sizeof lw.terrain);
        lw.rng = &rng;
        lw.lastSeed = uint32_t(r());
        *seedGlobal.p = lw.lastSeed;
        const int id = w.campaign && w.bigCampaignIndex == 14 && r() % 2 ? 45 : int(r() % kHeroCount);
        HeroState h = GameHero(r, id, t, w, heroRng);
        uint8_t* e = HeroAt(g, id);
        WriteHero(e, h);
        Seed(rng, uint32_t(r()));
        const int op = int(r() % 8);
        std::string d;
        bool skip = false;
        switch (op) {
        case 0:
        case 1: {  // giveExperience
            int32_t amount = int32_t(r() % 5 == 0 ? r() : r() % 4 == 0 ? r() % 100 : r() % 60000);
            if (lw.maxHeroLevel != 0 && r() % 3 == 0) {  // exactly at the limit's threshold, or one off
                const std::optional<int32_t> cap = ExperienceForLevel(lw.maxHeroLevel, s.levelConsts);
                if (cap) amount = int32_t(uint32_t(*cap) - uint32_t(h.experience) + uint32_t(int(r() % 3) - 1));
            }
            const bool check = op == 0 || r() % 2;
            const int16_t before = h.level;
            const std::optional<int32_t> ours = GiveExperience(h, amount, check, lw);
            if (!ours) {
                skip = true;
                break;
            }
            const int32_t theirs = ref::CallThis<int32_t>(nh::kGiveExperience, static_cast<void*>(e), amount, int(check), 0);
            if (theirs != *ours) d = "giveExperience result " + std::to_string(theirs) + "/" + std::to_string(*ours);
            levelUps += h.level > before;
            capped += lw.maxHeroLevel != 0 && *ours == 0;
            break;
        }
        case 2: {  // checkLevel
            const int16_t before = h.level;
            if (!CheckLevel(h, lw)) {
                skip = true;
                break;
            }
            ref::CallThis<void>(nh::kCheckLevel, static_cast<void*>(e));
            levelUps += h.level > before;
            break;
        }
        case 3: {  // getSkillAward
            const int minLevel = int(r() % 4), maxLevel = int(r() % 5), exclude = r() % 3 ? -1 : int(r() % kSecondarySkillCount);
            const std::optional<int32_t> ours = SkillAward(h, minLevel, maxLevel, exclude, lw);
            if (!ours) {
                skip = true;
                break;
            }
            const int32_t theirs = ref::CallFast<int32_t>(nh::kSkillAward, static_cast<void*>(e), minLevel, maxLevel, exclude);
            if (theirs != *ours) d = "getSkillAward " + std::to_string(theirs) + "/" + std::to_string(*ours);
            break;
        }
        case 4: {  // getSkillValue, wantsSkill, aiChooseSecondarySkill
            for (int sk = 0; sk < kSecondarySkillCount && d.empty(); ++sk) {
                const std::optional<int32_t> v = SkillValue(h, sk, lw);
                if (v && *v != ref::CallFast<int32_t>(nh::kSkillValue, static_cast<void*>(e), sk, 0)) d = "getSkillValue " + std::to_string(sk);
                const std::optional<bool> want = WantsSkill(h, sk, lw);
                if (d.empty() && want && *want != (ref::CallFast<uint8_t>(nh::kWantsSkill, static_cast<void*>(e), sk, 0) != 0))
                    d = "wantsSkill " + std::to_string(sk);
            }
            {
                static const int kArmySkills[] = {0, 1, 2, 4, 5, 6, 9, 10, 19, 20, 22, 23, 26};
                HeroState hacked = h;
                bool past = false;
                if (hack() % 2) {
                    const int k = int(hack() % kArmySlotCount);
                    static const int32_t kTypes[] = {150, 160, 200, 255, 1000, -2};
                    hacked.armyTypes[k] = kTypes[hack() % (sizeof kTypes / sizeof kTypes[0])];
                    hacked.armyCounts[k] = int32_t(hack() % 100);
                    past = true;
                }
                WriteHero(e, hacked);
                for (int sk : kArmySkills) {
                    if (!d.empty()) break;
                    const std::optional<int32_t> v = SkillValue(hacked, sk, lw, true);
                    if (!v) continue;
                    ++armyValues;
                    hackedTypes += past;
                    if (*v != ref::CallFast<int32_t>(nh::kSkillValue, static_cast<void*>(e), sk, 1))
                        d = "getSkillValue (army) " + std::to_string(sk);
                }
                WriteHero(e, h);
            }
            const int a = int(r() % kSecondarySkillCount), b = int(r() % kSecondarySkillCount);
            const std::optional<int32_t> chosen = ChooseSecondarySkill(h, a, b, lw);
            if (d.empty() && chosen && *chosen != ref::CallFast<int32_t>(nh::kChooseSkill, static_cast<void*>(e), a, b, 0))
                d = "aiChooseSecondarySkill";
            break;
        }
        case 5: {  // GetScoutingRadius
            const std::optional<int32_t> ours = ScoutingRadius(h, t, s.levelConsts);
            if (!ours) {
                skip = true;
                break;
            }
            if (*ours != ref::CallThis<int32_t>(nh::kScouting, static_cast<void*>(e))) d = "GetScoutingRadius";
            break;
        }
        case 6: {  // RemoveArtifact
            const int slot = int(r() % kArtifactSlotCount);
            if (!RemoveArtifact(h, slot, t)) {
                skip = true;
                break;
            }
            ref::CallThis<void>(nh::kRemoveArtifact, static_cast<void*>(e), slot);
            break;
        }
        default: {  // addToBackpack
            HeroArtifact a{int32_t(r() % 3 == 0 ? 3 + r() % 4 : r() % kArtifactCount), int32_t(r() % 70)};
            if (r() % 4 == 0) {
                h.backpackCount = uint8_t(r() % 3 == 0 ? r() : 60 + r() % 8);
                for (int k = 0; k < kBackpackSize; ++k) h.backpack[k] = HeroArtifact{k < 50 + int(r() % 15) ? 7 : -1, -1};
                WriteHero(e, h);
            }
            if (AddToBackpack(h, a) < 0) {
                skip = true;
                break;
            }
            ref::CallThis<void>(nh::kAddToBackpack, static_cast<void*>(e), &a, -1);
            break;
        }
        }
        if (skip) {
            ++notReproduced;
            continue;
        }
        ++runs[op];
        if (d.empty()) d = DiffHero(e, h);
        if (d.empty() && !SameRng(rng)) d = "RNG state";
        if (d.empty() && *seedGlobal.p != lw.lastSeed) d = "sRand seed";
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "round " + std::to_string(round) + " op " + std::to_string(op) + ": " + d);
    }
    ClearWorld(g);
    std::memcpy(At<void>(nh::kTerrainStats), savedStats, sizeof savedStats);
    h3mtest::MapStand::Use(st.gameObj.data());
    std::printf("  runs: giveExperience %d, checkLevel %d, getSkillAward %d, values %d, scouting %d, RemoveArtifact %d, "
                "addToBackpack %d (%d not reproduced); %d level-ups, %d capped\n",
                runs[0] + runs[1], runs[2], runs[3], runs[4], runs[5], runs[6], runs[7], notReproduced, levelUps, capped);
    std::printf("  getSkillValue with the army: %d values, %d of them with a creature type past the table (DI-Q7-2)\n",
                armyValues, hackedTypes);
    CHECK(hackedTypes > 0);
    CHECK_EQ(bad, 0);
}

// RNG-G1 (re/tasks/rng.md): hero::checkLevel's draws on a grid - every hero class 0..17 x the level gained 2..74 x the
// secondary-skill states (none, 1, 3 and 7 skills, all 8 slots, all 8 at expert, banned skills on the map's list, Wisdom
// and the magic schools banned) x 3 seeds; an AI hero (owner -1) one experience point past the level's threshold.
// Compared: the hero, the RNG (state and the trace of draws, rng_trace.h) and sRand's seed. Every 8th case unless H3_FULL.
TEST(Diff_RngLevelUps) {
    h3mtest::MapStand st(test::OriginalDir());
    Stand s(st);
    if (!s.ok) SKIP("no game data");
    uint8_t* g = h3mtest::NewGame();
    h3mtest::MapStand::Use(g);
    const HeroTables t = s.Tables();
    SavedGlobal<int32_t> flag(nh::kNewMapFlag);
    SavedGlobal<uint32_t> seedGlobal(nh::kLastSeed);
    double savedStats[4];
    std::memcpy(savedStats, At<void>(nh::kTerrainStats), sizeof savedStats);
    *flag.p = 1;
    HeroWorld w;
    w.rus = !Eng();
    WorldBuffers wb;
    PutWorld(g, w, wb);
    constexpr int kLevels = 73, kStates = 8, kSeeds = 3;
    std::vector<int> all(size_t(kHeroClassCount * kLevels * kStates * kSeeds));
    for (size_t i = 0; i < all.size(); ++i) all[i] = int(i);
    const std::vector<int> cases = test::Sample(all, 8);
    h3::Random rng, heroRng;
    int bad = 0, compared = 0, notReproduced = 0, levelUps = 0;
    // TH-G4 (a stream of its own, the grid unchanged otherwise): one case in three with the levels of the last Wisdom
    // (+0x90) and the last magic school (+0x3f) at random in 0..level, one in four (from level 7) gaining 2..6 levels
    // at once, one banned-skills case in four with every skill banned but one.
    std::mt19937 g4(0x4da9a0u);
    int sweptLast = 0, multiLevel = 0, allButOne = 0;
    for (int c : cases) {
        const int seedIndex = c % kSeeds, state = c / kSeeds % kStates, level = 2 + c / (kSeeds * kStates) % kLevels,
                  cls = c / (kSeeds * kStates * kLevels);
        std::mt19937 r(uint32_t(c) * 2654435761u + 7);
        HeroLevelWorld lw;
        lw.tables = &t;
        lw.constants = &s.levelConsts;
        lw.world = &w;
        std::array<uint8_t, kSecondarySkillCount> banned{};
        if (state == 6)
            for (uint8_t& b : banned) b = uint8_t(r() % 2);
        // (the default sample, every 8th case, meets only states 0, 2 and 5: c = 8k gives c / 3 % 8 in {0, 2, 5})
        if ((state == 6 && g4() % 4 == 0) || (state < 6 && g4() % 16 == 0)) {
            const size_t keep = g4() % banned.size();
            for (size_t k = 0; k < banned.size(); ++k) banned[k] = k != keep;
            ++allButOne;
        }
        if (state == 7)
            for (int k : {7 /* Wisdom */, 14, 15, 16, 17 /* the schools */}) banned[size_t(k)] = 1;
        std::memcpy(g + nh::kBanned, banned.data(), banned.size());
        lw.bannedSkills = banned.data();
        lw.maxHeroLevel = 0;
        g[nh::kMapInfo + 0x0b] = 0;
        for (double& v : lw.terrain) v = 0.5;
        std::memcpy(At<void>(nh::kTerrainStats), lw.terrain, sizeof lw.terrain);
        lw.rng = &rng;
        lw.lastSeed = uint32_t(r());
        *seedGlobal.p = lw.lastSeed;
        const int id = cls * 8 + int(r() % 8);
        HeroState h;
        InitializeHero(h, int16_t(id), t, heroRng);
        h.heroClass = cls;
        h.owner = -1;
        h.level = int16_t(level - 1);
        const std::optional<int32_t> need = ExperienceForLevel(level, s.levelConsts);
        if (!need) {
            ++notReproduced;
            continue;
        }
        h.experience = *need;
        h.levelSeed = uint8_t(r());
        std::memset(h.secSkill, 0, sizeof h.secSkill);
        std::memset(h.secSkillPosition, 0, sizeof h.secSkillPosition);
        h.secSkillCount = 0;
        static const int kKnown[kStates] = {0, 1, 3, 7, 8, 8, 2, 4};
        for (int n = 0, guard = 0; n < kKnown[state] && guard < 200; ++guard) {
            const int sk = int(r() % kSecondarySkillCount);
            if (h.secSkill[sk] || (state == 7 && banned[size_t(sk)])) continue;
            LearnSecondarySkill(h, sk, state == 5 ? 3 : 1 + int(r() % 3));
            ++n;
        }
        if (g4() % 3 == 0) {
            h.unk90 = uint8_t(g4() % uint32_t(level + 1));
            h.unk3f = int16_t(g4() % uint32_t(level + 1));
            ++sweptLast;
        }
        if (level >= 7 && g4() % 4 == 0) {
            h.level = int16_t(h.level - int16_t(1 + g4() % 5));
            ++multiLevel;
        }
        uint8_t* e = HeroAt(g, id);
        WriteHero(e, h);
        Seed(rng, uint32_t(r()) ^ uint32_t(seedIndex * 0x9e3779b9u));
        const int16_t before = h.level;
        if (!CheckLevel(h, lw)) {
            ++notReproduced;
            continue;
        }
        ref::CallThis<void>(nh::kCheckLevel, static_cast<void*>(e));
        ++compared;
        levelUps += h.level > before;
        std::string d = DiffHero(e, h);
        if (d.empty() && !SameRng(rng)) d = "RNG state (" + rngtrace::LastReport() + ")";
        if (d.empty() && *seedGlobal.p != lw.lastSeed) d = "sRand seed";
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "class " + std::to_string(cls) + " level " + std::to_string(level) + " state " +
                                               std::to_string(state) + " seed " + std::to_string(seedIndex) + ": " + d);
    }
    ClearWorld(g);
    std::memcpy(At<void>(nh::kTerrainStats), savedStats, sizeof savedStats);
    h3mtest::MapStand::Use(st.gameObj.data());
    std::printf("  %d of %zu cases compared (%d not reproduced), %d level-ups; TH-G4: %d with the last Wisdom / school "
                "levels swept, %d gaining several levels, %d with all skills but one banned\n",
                compared, cases.size(), notReproduced, levelUps, sweptLast, multiLevel, allButOne);
    CHECK(sweptLast > 0 && multiLevel > 0 && allButOne > 0);
    CHECK_EQ(notReproduced, 0);
    CHECK_EQ(bad, 0);
}

namespace {
namespace lu {
constexpr ref::Addr kWindowCtor = {0x4f8f10, 0};    // thiscall TLevelUpWindow(hero*, primary, icon1, icon2)
constexpr ref::Addr kDoModal = {0x5ffa20, 0};       // thiscall TDialogBox::doModal(int)
constexpr ref::Addr kWindowDtor = {0x4f9dc0, 0};    // thiscall TLevelUpWindow::~TLevelUpWindow()
constexpr ref::Addr kLaunchSample = {0x59a890, 0};  // fastcall launchSample(name, -1, 3)
constexpr ref::Addr kWindowManager = {0x6992d0, 0};  // windowManager*: +0x38 the dialog's return
}  // namespace lu

// A jump over the entry of an image function to a thunk, undone on destruction.
class EntryJump {
public:
    EntryJump(ref::Addr func, const void* thunk) : at_(At<uint8_t>(func)) {
        std::memcpy(saved_, at_, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(thunk) - (uintptr_t(at_) + 5));
        at_[0] = 0xE9;
        std::memcpy(at_ + 1, &rel, 4);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    ~EntryJump() {
        std::memcpy(at_, saved_, 5);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    EntryJump(const EntryJump&) = delete;
    EntryJump& operator=(const EntryJump&) = delete;

private:
    uint8_t* at_;
    uint8_t saved_[5] = {};
};

// The image's level-up windows: their arguments recorded, doModal answering with the next of g_answers.
struct LevelUpCall {
    int32_t primary, icon1, icon2;
    bool operator==(const LevelUpCall& o) const { return primary == o.primary && icon1 == o.icon1 && icon2 == o.icon2; }
};
std::vector<LevelUpCall> g_imageWindows;
std::vector<int32_t> g_answers;
size_t g_answerAt = 0;
uint8_t g_windowManager[0x100];
// OORD-4 rows 74-75 (hero::checkLevel GOG 0x4dac67 / 0x4dac76): checkLevel tests `!g_inSetup && m_owner >= 0` again
// after the window for the timeout's AI choice. g_dropOwner: the modal loop takes the hero from its owner (m_owner -1)
// before a timeout answer, as a message handled while the window is up could; ours' window does the same.
uint8_t* g_levelUpHero = nullptr;
bool g_dropOwner = false;
void* __fastcall FakeWindowCtor(void* self, void*, void* hero, int32_t primary, int32_t icon1, int32_t icon2) {
    g_imageWindows.push_back({primary, icon1, icon2});
    g_levelUpHero = static_cast<uint8_t*>(hero);
    return self;
}
void __fastcall FakeDoModal(void*, void*, int) {
    const int32_t v = g_answerAt < g_answers.size() ? g_answers[g_answerAt++] : 0;
    std::memcpy(g_windowManager + 0x38, &v, 4);
    if (g_dropOwner && v == h3::game::kDialogTimeout && g_levelUpHero) g_levelUpHero[0x22] = 0xff;  // HeroState::owner (+0x22)
}
void __fastcall FakeWindowDtor(void*, void*) {}
void __fastcall FakeLaunchSample(const char*, int, int) {}
}  // namespace

namespace {
namespace xl {
constexpr ref::Addr kNormalDialog = {0x4f6c00, 0};  // fastcall normalDialog(text, type, 10 more)
constexpr ref::Addr kGeneralText = {0x6a5dc4, 0};   // genrltxt.txt resource: line pointers at +0x20
}  // namespace xl
struct LimitDialog {
    std::string text;
    std::array<int32_t, 11> args{};
    bool operator==(const LimitDialog& o) const { return text == o.text && args == o.args; }
};
std::vector<LimitDialog> g_limitDialogs;
void __fastcall ImageLimitDialog(const char* text, int type, int x, int y, int rt1, int re1, int rt2, int re2, int special,
                                 int timeout, int rt3, int re3) {
    g_limitDialogs.push_back({text ? text : "", {type, x, y, rt1, re1, rt2, re2, special, timeout, rt3, re3}});
}
// genrltxt.txt for the image, replaced for the test: line i is "<i:%s>" (the same lines go to our side).
struct LimitTexts {
    uint32_t* slot;
    uint32_t saved;
    uint8_t res[0x40] = {};
    std::vector<std::string> text;
    std::vector<const char*> lines;
    LimitTexts() : slot(At<uint32_t>(xl::kGeneralText)), saved(*slot) {
        for (int i = 0; i < 1000; ++i) text.push_back("<" + std::to_string(i) + ":%s>");
        for (const std::string& l : text) lines.push_back(l.c_str());
        const uint32_t p = uint32_t(uintptr_t(lines.data()));
        std::memcpy(res + 0x20, &p, 4);
        *slot = uint32_t(uintptr_t(res));
    }
    ~LimitTexts() { *slot = saved; }
    LimitTexts(const LimitTexts&) = delete;
    LimitTexts& operator=(const LimitTexts&) = delete;
};
// The image's secondary skill names (the records behind the pointer at GOG 0x67dcf0: 0x10 each, the name first) and
// level names (g_secondarySkillLevels GOG 0x6a7570, 3 entries), replaced for the test with short strings and put back.
// hero::checkLevel sprintf's them into a 0x200-byte stack buffer; left as other tests leave them (pointers into texts
// they freed) a long string overruns the buffer and the image faults (the Diff_HeroLevelUpWindow crash of the sampled
// suite, 2026-12-05).
struct LevelUpSkillTexts {
    static constexpr ref::Addr kSkillTraits = {0x67dcf0, 0};  // TSSkillTraits*
    static constexpr ref::Addr kLevelNames = {0x6a75d8, 0};   // const char* [3]
    uint8_t* table = nullptr;
    std::vector<uint32_t> savedNames;
    uint32_t savedLevels[3] = {};
    std::vector<std::string> names{std::string("<skill>")};
    const char* levels[3] = {"<basic>", "<advanced>", "<expert>"};
    LevelUpSkillTexts() {
        table = reinterpret_cast<uint8_t*>(uintptr_t(*At<uint32_t>(kSkillTraits)));
        const uint32_t name = uint32_t(uintptr_t(names[0].c_str()));
        if (table)
            for (size_t k = 0; k < kSecondarySkillCount; ++k) {
                uint32_t old;
                std::memcpy(&old, table + 0x10 * k, 4);
                savedNames.push_back(old);
                std::memcpy(table + 0x10 * k, &name, 4);
            }
        uint32_t* l = At<uint32_t>(kLevelNames);
        for (int k = 0; k < 3; ++k) {
            savedLevels[k] = l[k];
            l[k] = uint32_t(uintptr_t(levels[k]));
        }
    }
    ~LevelUpSkillTexts() {
        for (size_t k = 0; k < savedNames.size(); ++k) std::memcpy(table + 0x10 * k, &savedNames[k], 4);
        uint32_t* l = At<uint32_t>(kLevelNames);
        for (int k = 0; k < 3; ++k) l[k] = savedLevels[k];
    }
    LevelUpSkillTexts(const LevelUpSkillTexts&) = delete;
    LevelUpSkillTexts& operator=(const LevelUpSkillTexts&) = delete;
};
}  // namespace

// hero::checkLevel outside game::newMap for a hero of a local human: the level-up window's arguments and the skill the
// answer picks (the first, the second, or neither; the timeout's AI choice is Diff_CombatVictory's), on random heroes
// gaining several levels at once.
TEST(Diff_HeroLevelUpWindow) {
    h3mtest::MapStand st(test::OriginalDir());
    Stand s(st);
    if (!s.ok) SKIP("no game data");
    uint8_t* g = h3mtest::NewGame();
    h3mtest::MapStand::Use(g);
    const HeroTables t = s.Tables();
    SavedGlobal<int32_t> flag(nh::kNewMapFlag);
    SavedGlobal<uint32_t> seedGlobal(nh::kLastSeed);
    SavedGlobal<uint32_t> wm(lu::kWindowManager);
    LimitTexts texts;
    LevelUpSkillTexts skillTexts;
    *wm.p = uint32_t(uintptr_t(g_windowManager));
    *flag.p = 0;
    EntryJump j1(lu::kWindowCtor, reinterpret_cast<const void*>(&FakeWindowCtor)),
        j2(lu::kDoModal, reinterpret_cast<const void*>(&FakeDoModal)),
        j3(lu::kWindowDtor, reinterpret_cast<const void*>(&FakeWindowDtor)),
        j4(lu::kLaunchSample, reinterpret_cast<const void*>(&FakeLaunchSample));
    std::mt19937 r(707);
    h3::Random rng, heroRng;
    int bad = 0, runs = 0, windows = 0, notReproduced = 0, droppedOwners = 0;
    for (int round = 0; round < test::Cases(6000); ++round) {
        HeroWorld w = RandomWorld(r);
        w.campaign = false;
        WorldBuffers wb;
        PutWorld(g, w, wb);
        HeroLevelWorld lw;
        lw.tables = &t;
        lw.constants = &s.levelConsts;
        lw.world = &w;
        lw.inSetup = 0;
        std::array<uint8_t, kSecondarySkillCount> banned{};
        for (uint8_t& b : banned) b = uint8_t(r() % 6 == 0 ? 1 + r() % 3 : 0);
        std::memcpy(g + nh::kBanned, banned.data(), banned.size());
        lw.bannedSkills = banned.data();
        lw.maxHeroLevel = 0;
        g[nh::kMapInfo + 0x0b] = 0;
        lw.rng = &rng;
        lw.lastSeed = uint32_t(r());
        *seedGlobal.p = lw.lastSeed;
        const int id = int(r() % kHeroCount);
        HeroState h = GameHero(r, id, t, w, heroRng);
        h.owner = int8_t(r() % 8);
        h.heroClass = int32_t(r() % kHeroClassCount);
        h.level = int16_t(1 + r() % 20);
        const std::optional<int32_t> base = ExperienceForLevel(h.level, s.levelConsts);
        const std::optional<int32_t> top = ExperienceForLevel(h.level + 1 + int(r() % 4), s.levelConsts);
        if (!base || !top) continue;
        h.experience = *top + int32_t(r() % 50);
        for (int p = 0; p < 8; ++p) {
            uint8_t* pl = g + nh::kPlayers + 0x168 * size_t(p);
            pl[0xe2] = 1;
            pl[0xe1] = uint8_t(p == h.owner);
            lw.localHuman[size_t(p)] = uint8_t(p == h.owner);
        }
        uint8_t* e = HeroAt(g, id);
        WriteHero(e, h);
        Seed(rng, uint32_t(r()));
        g_answers.clear();
        for (int k = 0; k < 8; ++k) {
            static const int32_t kAnswers[] = {kLevelUpFirstSkill, kLevelUpSecondSkill, 0, 30721};
            g_answers.push_back(kAnswers[r() % 4]);
        }
        std::vector<LevelUpCall> ours;
        size_t at = 0;
        g_dropOwner = r() % 4 == 0;
        // aiChooseSecondarySkill's simple arm (after a dropped owner) values Pathfinding / Navigation by aiExamineMap's
        // terrain statistics: the image's as they are.
        std::memcpy(lw.terrain, At<void>(nh::kTerrainStats), sizeof lw.terrain);
        if (g_dropOwner)  // the timeout's answer (the turn timer's 15 s) in half of the windows
            for (int32_t& a : g_answers)
                if (r() % 2) a = h3::game::kDialogTimeout;
        lw.levelUpWindow = [&](const HeroState&, int32_t primary, int32_t icon1, int32_t icon2) {
            ours.push_back({primary, icon1, icon2});
            const int32_t v = at < g_answers.size() ? g_answers[at++] : 0;
            if (g_dropOwner && v == h3::game::kDialogTimeout) h.owner = -1;  // as FakeDoModal does to the image's hero
            return v;
        };
        if (!CheckLevel(h, lw)) {
            ++notReproduced;
            g_dropOwner = false;
            continue;
        }
        g_imageWindows.clear();
        g_answerAt = 0;
        ref::CallThis<void>(nh::kCheckLevel, static_cast<void*>(e));
        droppedOwners += g_dropOwner && h.owner == -1;
        g_dropOwner = false;
        ++runs;
        windows += int(ours.size());
        std::string d = DiffHero(e, h);
        if (d.empty() && !(g_imageWindows == ours)) d = "the windows";
        if (d.empty() && !SameRng(rng)) d = "RNG state";
        if (d.empty() && *seedGlobal.p != lw.lastSeed) d = "sRand seed";
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "round " + std::to_string(round) + ": " + d);
    }
    ClearWorld(g);
    h3mtest::MapStand::Use(st.gameObj.data());
    std::printf("  %d runs, %d windows, %d not reproduced; the owner taken in the window before a timeout: %d\n", runs,
                windows, notReproduced, droppedOwners);
    CHECK(windows > 100);
    CHECK_EQ(bad, 0);
}


// TH-F3: hero::giveExperience GOG 0x4e33b0 with showCapWindow as its callers pass it - the battle's winner (a local
// human: check 0 after the results window; another: check 1), the Battle Scholar Academy (1, 1), a map pickup through
// the visits (check 0 or 1, the window shown by Visit with the same text and arguments) - x the experience below the
// level limit, crossing it, already at it x the owner a local human or not (18 cases), then random ones. The limit's
// window (normalDialog(genrltxt 2 with the name, 1, -1, -1, 0x11, 0, ...)), the hero and the level-up windows equal.
TEST(Diff_HeroExperienceLimit) {
    h3mtest::MapStand st(test::OriginalDir());
    Stand s(st);
    if (!s.ok) SKIP("no game data");
    uint8_t* g = h3mtest::NewGame();
    h3mtest::MapStand::Use(g);
    const HeroTables t = s.Tables();
    SavedGlobal<int32_t> flag(nh::kNewMapFlag);
    SavedGlobal<uint32_t> seedGlobal(nh::kLastSeed);
    SavedGlobal<uint32_t> wm(lu::kWindowManager);
    *wm.p = uint32_t(uintptr_t(g_windowManager));
    *flag.p = 0;
    LevelUpSkillTexts skillTexts;
    LimitTexts texts;
    EntryJump j1(lu::kWindowCtor, reinterpret_cast<const void*>(&FakeWindowCtor)),
        j2(lu::kDoModal, reinterpret_cast<const void*>(&FakeDoModal)),
        j3(lu::kWindowDtor, reinterpret_cast<const void*>(&FakeWindowDtor)),
        j4(lu::kLaunchSample, reinterpret_cast<const void*>(&FakeLaunchSample)),
        j5(xl::kNormalDialog, reinterpret_cast<const void*>(&ImageLimitDialog));
    std::mt19937 r(0x4e33b0);
    h3::Random rng, heroRng;
    int bad = 0, runs = 0, limitWindows = 0, levelUps = 0, overflowRuns = 0, guarded = 0;
    const int fixed = 18, n = fixed + test::Cases(600);
    for (int c = 0; c < n && bad < 8; ++c) {
        // The fixed cases: caller (battle, academy, pickup) x position (below, crossing, at) x local human or not.
        const int caller = c < fixed ? c / 6 : int(r() % 3);
        const int position = c < fixed ? (c / 2) % 3 : int(r() % 3);
        const bool human = c < fixed ? c % 2 == 0 : r() % 2 == 0;
        HeroWorld w = RandomWorld(r);
        w.campaign = false;
        WorldBuffers wb;
        PutWorld(g, w, wb);
        HeroLevelWorld lw;
        lw.tables = &t;
        lw.constants = &s.levelConsts;
        lw.world = &w;
        // A computer's level-up outside newMap weighs its army (the combat AI's school values, not this stand's):
        // the computer's cases run as in setup (g_inSetup 1, aiChooseSecondarySkill without the army) on both sides.
        lw.inSetup = human ? 0 : 1;
        *flag.p = lw.inSetup;
        // With SoD_SP loaded (an HD stand option run, task A2) a third of the random cases run without a level limit
        // near the 32-bit experience limit: SoD_SP's guard (LoHook 0x4e37b5), with its cheat / Tree markers.
        const bool overflow = h3::mod::SodSpLoaded() && c >= fixed && c % 3 == 0;
        std::array<uint8_t, kSecondarySkillCount> banned{};
        if (overflow)
            for (uint8_t& b : banned) b = uint8_t(r() % 3 == 0);
        std::memcpy(g + nh::kBanned, banned.data(), banned.size());
        lw.bannedSkills = banned.data();
        lw.maxHeroLevel = overflow ? 0 : uint8_t(2 + r() % 20);
        g[nh::kMapInfo + 0x0b] = lw.maxHeroLevel;
        for (double& v : lw.terrain) v = double(r() % 1001) / 1000.0;  // aiExamineMap's statistics on both sides
        std::memcpy(At<void>(nh::kTerrainStats), lw.terrain, sizeof lw.terrain);
        lw.rng = &rng;
        lw.lastSeed = uint32_t(r());
        *seedGlobal.p = lw.lastSeed;
        const std::optional<int32_t> cap = ExperienceForLevel(overflow ? 2 : lw.maxHeroLevel, s.levelConsts);
        if (!cap) continue;
        const int id = int(r() % kHeroCount);
        HeroState h = GameHero(r, id, t, w, heroRng);
        h.owner = int8_t(r() % 8);
        h.heroClass = int32_t(r() % kHeroClassCount);
        int32_t amount = 0;
        if (position == 0) {  // below: experience + amount <= cap
            h.experience = int32_t(r() % uint32_t(*cap / 2 + 1));
            amount = int32_t(1 + r() % uint32_t(*cap - h.experience));
        } else if (position == 1) {  // crossing
            h.experience = int32_t(r() % uint32_t(*cap));
            amount = *cap - h.experience + int32_t(1 + r() % 5000);
        } else {  // at the cap (or past it: a save from another limit)
            h.experience = *cap + (r() % 4 == 0 ? int32_t(r() % 1000) : 0);
            amount = int32_t(1 + r() % 5000);
        }
        int markers = 0;
        if (overflow) {
            static const int32_t kNear[] = {0x7fd4a34b, 0x7ff1cf4f, 0x7ff3a2a1, 0x7ffd17e4, 0x7ffebbd1, 0x6be2ee1f};
            h.experience = kNear[r() % 6] - int32_t(r() % 20000);
            amount = int32_t(1 + r() % 30000);
            markers = int(r() % 4);  // bit 0 the cheat, bit 1 the Tree
            for (int k = 0; k < kSecondarySkillCount; ++k) h.secSkill[k] = int8_t(r() % 5 == 0 ? r() % 4 : 0);
        }
        const std::optional<int32_t> lv = LevelForExperience(h.experience, s.levelConsts);
        if (!lv) continue;
        h.level = int16_t(*lv);
        if (overflow && markers && r() % 2) {
            static const int16_t kSpecial[] = {0, 0x4a, 0x58, 100, 0x6c, 0x364, 0xe94, 0x1720, 0x1918, 7};
            h.level = kSpecial[r() % 10];
        }
        h3::mod::CheatExperience() = (markers & 1) != 0;
        h3::mod::TreeExperience() = (markers & 2) != 0;
#ifdef H3_HD_STAND
        if (uint8_t* m = hdopt::SodSpGameState::At(hdopt::SodSpGameState::kMarkers)) *m = uint8_t(markers << 1);
#endif
        for (int p = 0; p < 8; ++p) {
            uint8_t* pl = g + nh::kPlayers + 0x168 * size_t(p);
            pl[0xe2] = 1;
            pl[0xe1] = uint8_t(human && p == h.owner);
            lw.localHuman[size_t(p)] = uint8_t(human && p == h.owner);
        }
        // The callers' arguments: battle (check = !localHuman), academy (1), pickup (0 or 1).
        const bool check = caller == 0 ? !human : caller == 1 ? true : r() % 2 == 0;
        uint8_t* e = HeroAt(g, id);
        WriteHero(e, h);
        Seed(rng, uint32_t(r()));
        g_answers.clear();
        for (int k = 0; k < 40; ++k) g_answers.push_back(r() % 2 ? kLevelUpFirstSkill : kLevelUpSecondSkill);
        std::vector<LevelUpCall> ours;
        size_t at = 0;
        lw.levelUpWindow = [&](const HeroState&, int32_t primary, int32_t icon1, int32_t icon2) {
            ours.push_back({primary, icon1, icon2});
            return at < g_answers.size() ? g_answers[at++] : 0;
        };
        std::vector<LimitDialog> ourDialogs;
        lw.limitWindow = [&](const HeroState& hh) {
            ourDialogs.push_back({ExperienceLimitText(hh, texts.text), {1, -1, -1, 0x11, 0, -1, 0, -1, 0, -1, 0}});
        };
        const int32_t plainSum = int32_t(uint32_t(h.experience) + uint32_t(amount));
        std::optional<int32_t> mine;
        if (caller == 2) {  // the visits' way (Visit::GiveExperience): capped, then the visit's own Message
            bool capped = false;
            mine = GiveExperience(h, amount, check, lw, false, &capped);
            if (mine && capped && lw.localHuman[size_t(h.owner)])
                ourDialogs.push_back({ExperienceLimitText(h, texts.text), {1, -1, -1, 0x11, 0, -1, 0, -1, 0, -1, 0}});
        } else {
            mine = GiveExperience(h, amount, check, lw, true);
        }
        if (!mine) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": not reproduced");
            continue;
        }
        g_imageWindows.clear();
        g_answerAt = 0;
        g_limitDialogs.clear();
        const int32_t theirs = ref::CallThis<int32_t>(nh::kGiveExperience, static_cast<void*>(e), amount, int(check), 1);
        h3::mod::CheatExperience() = h3::mod::TreeExperience() = false;
#ifdef H3_HD_STAND
        if (uint8_t* m = hdopt::SodSpGameState::At(hdopt::SodSpGameState::kMarkers)) *m = 0;
#endif
        ++runs;
        overflowRuns += int(overflow);
        guarded += int(overflow && h.experience != plainSum);
        limitWindows += int(ourDialogs.size());
        levelUps += int(ours.size());
        std::string d = DiffHero(e, h);
        if (d.empty() && theirs != *mine) d = "the result " + std::to_string(theirs) + "/" + std::to_string(*mine);
        if (d.empty() && !(g_imageWindows == ours)) d = "the level-up windows";
        if (d.empty() && !(g_limitDialogs == ourDialogs)) d = "the limit's window";
        if (d.empty() && !SameRng(rng)) d = "RNG state";
        if (d.empty() && c < fixed && (position != 0 && human) != (ourDialogs.size() == 1)) d = "the window expected";
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " (caller " + std::to_string(caller) +
                                               ", position " + std::to_string(position) + "): " + d);
    }
    ClearWorld(g);
    h3mtest::MapStand::Use(st.gameObj.data());
    std::printf("  %d runs, %d limit windows, %d level-up windows\n", runs, limitWindows, levelUps);
    if (overflowRuns)
        std::printf("  SoD_SP's experience guard: %d cases near the limit, %d with the experience changed\n",
                    overflowRuns, guarded);
    CHECK(limitWindows >= 6);
    CHECK_EQ(bad, 0);
}

namespace {
namespace us {
constexpr ref::Addr kUseSpell = {0x4d9540, 0};        // thiscall hero::useSpell(cost)
constexpr ref::Addr kHeroLocator = {0x403560, 0};     // thiscall advWindow::updateHeroLocator(which, draw, update)
constexpr ref::Addr kAdvManager = {0x6992b8, 0};      // advManager*: +0x34 m_status, +0x44 m_advWindow
constexpr ref::Addr kCurrentPlayer = {0x69ccfc, 0};   // playerData* g_currentPlayer
int g_locators = 0, g_locatorArgs = 0;
void __fastcall RecHeroLocator(void*, void*, int which, int draw, int update) {
    ++g_locators;
    g_locatorArgs += which == -1 && draw == 1 && update == 1;
}
alignas(4) uint8_t g_adv[0x100];
}  // namespace us
}  // namespace

// TH-F9: hero::useSpell GOG 0x4d92d0 (the mana less the cost, at least 0, then updateHeroLocator(-1, 1, 1) with the
// adventure manager active and g_currentPlayer a local human) against adv::UseSpellCost: the costs of View Air, Fly,
// Water Walk and random ones, mana above and below the cost, the manager active or not, the current player a local
// human or not (or another player's hero). Compared: the mana and the redraws.
TEST(Diff_HeroUseSpell) {
    h3mtest::MapStand st(test::OriginalDir());
    Stand s(st);
    if (!s.ok) SKIP("no game data");
    uint8_t* g = h3mtest::NewGame();
    h3mtest::MapStand::Use(g);
    const HeroTables t = s.Tables();
    SavedGlobal<uint32_t> adv(us::kAdvManager), current(us::kCurrentPlayer);
    *adv.p = uint32_t(uintptr_t(us::g_adv));
    EntryJump j(us::kHeroLocator, reinterpret_cast<const void*>(&us::RecHeroLocator));
    std::mt19937 r(0x4d92d0);
    h3::Random heroRng;
    h3::map::NewMapGame game;
    int bad = 0, runs = 0, redraws = 0;
    const int n = 12 + test::Cases(400);
    for (int c = 0; c < n && bad < 8; ++c) {
        // The fixed cases: View Air (5), Fly (6), Water Walk (7) cast by a local human current player with the manager
        // active, then the same with a computer player and with the manager not active; then random ones.
        static const int kSpells[] = {5, 6, 7};
        const int fixedKind = c < 9 ? c / 3 : -1;
        HeroWorld w = RandomWorld(r);
        WorldBuffers wb;
        PutWorld(g, w, wb);
        const int id = int(r() % kHeroCount);
        HeroState h = GameHero(r, id, t, w, heroRng);
        h.owner = int8_t(r() % 8);
        const int32_t cp = fixedKind >= 0 ? h.owner : int32_t(r() % 8);
        const bool human = fixedKind == 0 || fixedKind == 2 || (fixedKind < 0 && r() % 2);
        const bool active = fixedKind != 2 && (fixedKind >= 0 || r() % 4 != 0);
        int32_t cost = int32_t(r() % 40);
        if (fixedKind >= 0) {
            const auto& sp = (*t.spells)[size_t(kSpells[c % 3])];
            cost = sp.cost[r() % 4];
        }
        h.spellPoints = int16_t(r() % 3 == 0 ? r() % 10 : r() % 120);
        uint8_t* e = HeroAt(g, id);
        WriteHero(e, h);
        h3::adv::HeroContextWorld cw;
        cw.game = &game;
        cw.currentPlayer = cp;
        cw.advActive = uint8_t(active);
        for (int p = 0; p < 8; ++p) {
            uint8_t* pl = g + nh::kPlayers + 0x168 * size_t(p);
            const bool localHuman = human && p == cp;
            pl[0xe2] = uint8_t(localHuman || r() % 2);  // human
            pl[0xe1] = uint8_t(localHuman);             // local
            if (localHuman) pl[0xe2] = 1;
            game.players[size_t(p)].human = pl[0xe2];
            cw.isLocal[size_t(p)] = pl[0xe1];
        }
        *current.p = uint32_t(uintptr_t(g + nh::kPlayers + 0x168 * size_t(cp)));
        const int32_t status = active ? 1 : int32_t(r() % 2 ? 0 : 2);
        std::memcpy(us::g_adv + 0x34, &status, 4);
        h3::adv::UseSpellCost(h, cost, cw);
        us::g_locators = us::g_locatorArgs = 0;
        ref::CallThis<void>(us::kUseSpell, static_cast<void*>(e), cost);
        ++runs;
        redraws += cw.heroLocatorRedraws;
        std::string d = DiffHero(e, h);
        if (d.empty() && (us::g_locators != cw.heroLocatorRedraws || us::g_locatorArgs != cw.heroLocatorRedraws))
            d = "updateHeroLocator " + std::to_string(us::g_locators) + "/" + std::to_string(cw.heroLocatorRedraws);
        if (d.empty() && fixedKind >= 0 && (fixedKind == 0) != (cw.heroLocatorRedraws == 1)) d = "the redraw expected";
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    ClearWorld(g);
    h3mtest::MapStand::Use(st.gameObj.data());
    std::printf("  %d useSpell calls, %d hero list redraws\n", runs, redraws);
    CHECK(redraws > 3);
    CHECK_EQ(bad, 0);
}

namespace {

// A random hero setup (H3SetupHero bytes) of hero `id`: every customization flag, names up to 15 bytes, skill lists
// longer than 8 (they read the level bytes and the army flag), armies, spells, body artifacts (combinations, Titan's
// Thunder, scrolls, war machines, -1) and backpacks, gender, biography, experience; random position and patrol.
void RandomSetup(std::mt19937& r, int id, uint8_t* e, std::string& bio) {
    for (size_t k = 0; k < h3::map::kHeroSetupSize; ++k) e[k] = uint8_t(r() % 4 == 0 ? r() : 0);
    e[0] = uint8_t(r() % 3 == 0 ? 0xff : r() % 8);
    Put32(e + 4, uint32_t(id));
    Put32(e + 8, uint32_t(r()));
    e[0x0c] = uint8_t(r() % 2);
    for (int k = 0; k < 16; ++k) e[0x0d + k] = uint8_t(k < int(r() % 17) ? 'A' + r() % 26 : 0);
    e[0x1a] = uint8_t(r() % 2);
    Put32(e + 0x1c, uint32_t(r() % 6 == 0 ? r() : r() % 80000));
    e[0x20] = uint8_t(r() % 2);
    e[0x22] = uint8_t(r() % 2);
    const int32_t n = r() % 8 == 0 ? int32_t(r() % 13) : int32_t(r() % 9);
    Put32(e + 0x24, uint32_t(n));
    for (int k = 0; k < 8; ++k) {
        e[0x28 + k] = uint8_t(r() % kSecondarySkillCount);
        e[0x30 + k] = uint8_t(r() % 6 == 0 ? r() % 8 : 1 + r() % 3);
    }
    e[0x38] = uint8_t(r() % 2);
    for (int k = 0; k < 7; ++k) {
        Put32(e + 0x3c + 4 * k, uint32_t(r() % kCreatureCount));
#ifdef H3_HD_STAND
        // The HD stand with HD.Fix.Crit.RandHeroRandCreatures: random creature codes (-2 - 2·level - upgraded), which
        // the fix resolves (the original reads past the creature table with them).
        if (h3::mod::Current().hd.fixRandHeroRandCreatures && r() % 4 == 0)
            Put32(e + 0x3c + 4 * k, uint32_t(-2 - int32_t(r() % 14)));
#endif
        const int16_t c = int16_t(r() % 4 == 0 ? int(r() % 5) - 2 : int(r() % 100));
        std::memcpy(e + 0x58 + 2 * k, &c, 2);
    }
    e[0x67] = uint8_t(r() % 2);
    static const int32_t kPicks[] = {0, 1, 3, 4, 5, 6, 52, 53, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140};
    for (int k = 0; k < kArtifactSlotCount; ++k) {
        const int32_t a = r() % 2 ? -1 : r() % 3 == 0 ? kPicks[r() % 20] : int32_t(r() % kArtifactCount);
        Put32(e + 0x68 + 8 * k, uint32_t(a));
        Put32(e + 0x6c + 8 * k, uint32_t(a == 1 ? r() % kHeroSpellCount : r() % 2 ? 0xffffffffu : r() % 70));
    }
    const int pack = r() % 6 == 0 ? 64 : int(r() % 10);
    for (int k = 0; k < kBackpackSize; ++k) {
        const int32_t a = k < pack ? int32_t(r() % kArtifactCount) : -1;
        Put32(e + 0x100 + 8 * k, uint32_t(a));
        Put32(e + 0x104 + 8 * k, uint32_t(r() % 70));
    }
    const uint16_t xw = uint16_t(r()), yw = uint16_t(r());
    std::memcpy(e + 0x301, &xw, 2);
    std::memcpy(e + 0x303, &yw, 2);
    e[0x305] = uint8_t(r() % 2 ? 0xff : r() % 10);
    e[0x306] = uint8_t(r() % 3 == 0);
    bio = r() % 2 ? std::string() : "Bio " + std::to_string(r() % 1000);
    Put32(e + 0x318, uint32_t(r() % 2 ? 0xffffffffu : r() % 2));
    e[0x31c] = uint8_t(r() % 2);
    e[0x32c] = uint8_t(r() % 2);
    for (int k = 0; k < 4; ++k) e[0x32d + k] = uint8_t(r() % 5 == 0 ? r() : r() % 15);
}

}  // namespace

// hero::initialize(HeroExtra) on random setups and hero states, random worlds (map kind and build for canEquip, mines,
// towns, players and difficulty for getMobility, the campaign cases), level limits and banned skills.
TEST(Diff_NewMapHeroes_Initialize) {
    h3mtest::MapStand st(test::OriginalDir());
    Stand s(st);
    if (!s.ok) SKIP("no game data");
    uint8_t* g = h3mtest::NewGame();
    h3mtest::MapStand::Use(g);
    const HeroTables t = s.Tables();
    SavedGlobal<int32_t> flag(nh::kNewMapFlag);
    SavedGlobal<uint32_t> seedGlobal(nh::kLastSeed);
    *flag.p = 1;
    std::mt19937 r(71);
    h3::Random rng, heroRng;
    std::vector<HeroState> heroes(kHeroCount);
    for (int i = 0; i < kHeroCount; ++i) {
        InitializeHero(heroes[size_t(i)], int16_t(i), t, heroRng);
        WriteHero(HeroAt(g, i), heroes[size_t(i)]);
    }
    int bad = 0, runs = 0, notReproduced = 0, customExp = 0, artifacts = 0, sp24Cases = 0, sp24Runs = 0, sp24Refused = 0;
    for (int round = 0; round < test::Cases(6000); ++round) {
        HeroWorld w = RandomWorld(r);
        WorldBuffers wb;
        PutWorld(g, w, wb);
        h3::map::ScenarioState sc;
        for (uint8_t& b : sc.bannedSkills) b = uint8_t(r() % 8 == 0);
        std::memcpy(g + nh::kBanned, sc.bannedSkills.data(), sc.bannedSkills.size());
        const int id = int(r() % kHeroCount);
        heroes[size_t(id)] = GameHero(r, id, t, w, heroRng);
        WriteHero(HeroAt(g, id), heroes[size_t(id)]);
        heroes[151].level = int16_t(r() % 3 == 0 ? r() % 60 : 1 + r() % 20);
        WriteHero(HeroAt(g, 151), heroes[151]);
        RandomSetup(r, id, sc.Setup(id), sc.biographies[size_t(id)]);
        // SP-24 (its own RNG, the stream above unchanged): one setup in six gets a Spell Scroll in misc slot 1 whose
        // spell is past 0..69: updateSpellList writes the byte at +0x430 + spell of this record (70..97, -1..-1072
        // but the biography), of the next records (98..) or of the previous ones (below -1072).
        std::mt19937 sp24(uint32_t(round) * 2654435761u + 24);
        const bool scrollPast = sp24() % 6 == 0;
        if (scrollPast) {
            static const int32_t kSpells[] = {70, 75, 97, -1, -40, -86, 98, 120, 0x500, -1100, -0x900, 30000};
            constexpr size_t kMisc1 = 0x68 + 8 * 9;
            sc.Setup(id)[0x67] = 1;
            Put32(sc.Setup(id) + kMisc1, 1);
            Put32(sc.Setup(id) + kMisc1 + 4, uint32_t(kSpells[sp24() % 12]));
            ++sp24Cases;
        }
        uint8_t* e = SetupAt(g, id);
        std::memcpy(e, sc.Setup(id), h3::map::kBiographyOffset);
        std::memcpy(e + h3::map::kBiographyOffset + 16, sc.Setup(id) + h3::map::kBiographyOffset + 16,
                    h3::map::kHeroSetupSize - h3::map::kBiographyOffset - 16);
        PutVcStr(e + h3::map::kBiographyOffset, sc.biographies[size_t(id)]);
        HeroPlacement c;
        c.level.tables = &t;
        c.level.constants = &s.levelConsts;
        c.level.world = &w;
        c.level.bannedSkills = sc.bannedSkills.data();
        c.level.maxHeroLevel = uint8_t(r() % 4 == 0 ? 1 + r() % 30 : 0);
        g[nh::kMapInfo + 0x0b] = c.level.maxHeroLevel;
        for (double& v : c.level.terrain) v = double(r() % 1001) / 1000.0;
        std::memcpy(At<void>(nh::kTerrainStats), c.level.terrain, sizeof c.level.terrain);
        c.level.rng = &rng;
        c.level.lastSeed = uint32_t(r());
        *seedGlobal.p = c.level.lastSeed;
        c.world = &w;
        c.scenario = &sc;
        c.heroes = &heroes;
        c.rus = !Eng();
        Seed(rng, uint32_t(r()));
        HeroState& h = heroes[size_t(id)];
        if (h3::map::InitializeHeroFromSetup(h, id, c) == kNotReproduced) {
            ++notReproduced;
            sp24Refused += scrollPast;
            WriteHero(HeroAt(g, id), h);
            continue;
        }
        ref::CallThis<void>(nh::kInitializeExtra, static_cast<void*>(HeroAt(g, id)), static_cast<void*>(e));
        ++runs;
        customExp += sc.Setup(id)[0x1a] != 0;
        artifacts += sc.Setup(id)[0x67] != 0;
        std::string d = DiffHero(HeroAt(g, id), h);
        if (scrollPast) {  // the scroll's byte may land in any record: compare them all
            ++sp24Runs;
            for (int k = 0; k < kHeroCount && d.empty(); ++k)
                if (k != id) {
                    d = DiffHero(HeroAt(g, k), heroes[size_t(k)]);
                    if (!d.empty()) d = "SP-24 record " + std::to_string(k) + ": " + d;
                }
        }
        if (d.empty() && !SameRng(rng)) d = "RNG state";
        if (d.empty() && *seedGlobal.p != c.level.lastSeed) d = "sRand seed";
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "round " + std::to_string(round) + ", hero " + std::to_string(id) + ": " + d);
        if (!d.empty()) WriteHero(HeroAt(g, id), h);
        if (!d.empty() && scrollPast)
            for (int k = 0; k < kHeroCount; ++k) WriteHero(HeroAt(g, k), heroes[size_t(k)]);
    }
    ClearWorld(g);
    h3mtest::MapStand::Use(st.gameObj.data());
    std::printf("  %d runs (%d not reproduced): %d with custom experience, %d with custom artifacts\n", runs, notReproduced,
                customExp, artifacts);
    std::printf("  SP-24: %d setups with a scroll spell past 0..69: %d compared (all records), %d refused\n", sp24Cases,
                sp24Runs, sp24Refused);
    CHECK_EQ(bad, 0);
    CHECK(sp24Runs > 0);
}

// town::giveSpells on random towns (types, mage guilds, built masks with the guild and Conflux's grail, guild levels
// and spell counts, excluded spells) and heroes (spellbooks, Wisdom levels), with a hero or with the visiting and
// garrison heroes; obscureCell and hero::placeInMap on random cells of a small map (towns underneath, visible heroes,
// owners, the boat flags).
TEST(Diff_NewMapHeroes_TownSpellsAndPlacement) {
    h3mtest::MapStand st(test::OriginalDir());
    Stand s(st);
    if (!s.ok) SKIP("no game data");
    uint8_t* g = h3mtest::NewGame();
    h3mtest::MapStand::Use(g);
    const HeroTables t = s.Tables();
    SavedGlobal<uint8_t> currentPlayer(nh::kCurrentPlayer);
    SavedGlobal<int32_t> net1(nh::kNetwork), net2(nh::kNetworkGame);
    *net1.p = 0;
    *net2.p = 0;
    std::mt19937 r(81);
    h3::Random heroRng;
    std::vector<HeroState> heroes(kHeroCount);
    for (int i = 0; i < kHeroCount; ++i) {
        InitializeHero(heroes[size_t(i)], int16_t(i), t, heroRng);
        WriteHero(HeroAt(g, i), heroes[size_t(i)]);
    }
    HeroWorld w;
    w.rus = !Eng();
    int bad = 0, spellRuns = 0, placeRuns = 0, notReproduced = 0, learned = 0, townsUnder = 0;
    for (int round = 0; round < test::Cases(8000); ++round) {
        // A town.
        TownState town;
        town.type = uint8_t(r() % kTownTypeCount);
        town.builtIncluded = (uint64_t(r()) << 32 | r()) & ((uint64_t(1) << 44) - 1);
        if (r() % 2) town.builtIncluded |= BuildingBit(0);
        if (r() % 3 == 0) town.builtIncluded |= BuildingBit(26);
        town.mageLevel = int8_t(r() % 8 == 0 ? int(r() % 9) - 2 : int(r() % 6));
        for (int l = 0; l < kGuildLevelCount; ++l) {
            town.guildSpells[l] = uint8_t(r() % 10 == 0 ? r() % 9 : r() % 7);
            for (int k = 0; k < kGuildSlotCount; ++k) town.spells[l][k] = r() % 12 == 0 ? -1 : int32_t(r() % kHeroSpellCount);
        }
        for (uint32_t& m : town.excludedSpells) m = uint32_t(r()) & uint32_t(r());
        town.visitingHero = r() % 3 == 0 ? -1 : int32_t(r() % kHeroCount);
        town.garrisonHero = r() % 2 ? -1 : int32_t(r() % kHeroCount);
        const int hero = r() % 2 ? -1 : int(r() % kHeroCount);
        for (int id : {hero, int(town.visitingHero), int(town.garrisonHero)}) {
            if (id < 0) continue;
            HeroState& h = heroes[size_t(id)];
            h.bodyArtifacts[17].id = r() % 4 ? 0 : -1;
            h.secSkill[7] = int8_t(r() % 6 == 0 ? int(r() % 7) - 3 : int(r() % 4));
            for (int k = 0; k < kHeroSpellCount; ++k) {
                h.learnedSpells[k] = uint8_t(r() % 9 == 0);
                h.availableSpells[k] = uint8_t(r() % 9 == 0);
            }
            WriteHero(HeroAt(g, id), h);
        }
        h3::map::TownWorld tw;
        tw.spells = &s.db.spells;
        HeroPlacement c;
        c.towns = &tw;
        c.heroes = &heroes;
        c.rus = !Eng();
        if (h3::map::GiveTownSpells(town, hero, c) == kNotReproduced) {
            ++notReproduced;
            for (int id : {hero, int(town.visitingHero), int(town.garrisonHero)})
                if (id >= 0) WriteHero(HeroAt(g, id), heroes[size_t(id)]);
            continue;
        }
        uint8_t buf[kTownStateSize] = {};
        TownToBytes(town, buf);
        ref::CallThis<void>(nh::kGiveSpells, static_cast<void*>(buf), hero >= 0 ? static_cast<void*>(HeroAt(g, hero)) : nullptr);
        ++spellRuns;
        std::string d;
        for (int id : {hero, int(town.visitingHero), int(town.garrisonHero)}) {
            if (id < 0 || !d.empty()) continue;
            d = DiffHero(HeroAt(g, id), heroes[size_t(id)]);
            if (!d.empty()) d = "giveSpells, hero " + std::to_string(id) + ": " + d;
            for (int k = 0; k < kHeroSpellCount; ++k) learned += heroes[size_t(id)].learnedSpells[k];
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "round " + std::to_string(round) + ": " + d);
    }

    // Placement on a small map: cells in our memory (the image's copy), towns in the image's heap.
    for (int round = 0; round < test::Cases(3000); ++round) {
        h3::map::MapBody body;
        const int32_t size = int32_t(4 + r() % 12);
        h3::map::InitMapBody(body, size, uint8_t(r() % 2));
        std::vector<TownState> towns(r() % 4);
        for (TownState& tn : towns) tn.visitingHero = r() % 2 ? -1 : int32_t(r() % kHeroCount);
        for (MapCell& cell : body.cells) {
            cell.setup = uint32_t(r() % 8 == 0 ? r() : r() % (towns.size() + 1));
            cell.flags = uint16_t(r() % 3 == 0 ? r() : 0);
            cell.objectType = r() % 3 == 0 ? 98 : int32_t(r() % 232);
            if (cell.objectType == 98 && (cell.flags & 0x1000) && r() % 4 == 0) cell.setup = 0xffffffffu;
        }
        std::vector<uint8_t> cells(body.cells.size() * h3::map::kCellSize, 0);
        auto putCells = [&]() {
            for (size_t i = 0; i < body.cells.size(); ++i) {
                uint8_t* ce = &cells[i * h3::map::kCellSize];
                Put32(ce, body.cells[i].setup);
                std::memcpy(ce + 0xc, &body.cells[i].flags, 2);
                std::memcpy(ce + 0x1e, &body.cells[i].objectType, 4);
            }
        };
        putCells();
        uint8_t* fm = g + h3mtest::o::kFullMap;
        Put32(fm + 0xd0, uint32_t(uintptr_t(cells.data())));
        Put32(fm + 0xd4, uint32_t(size));
        fm[0xd8] = uint8_t(body.underground);
        uint8_t* tb = static_cast<uint8_t*>(ImageNew(towns.size() * kTownStateSize + 4));
        std::memset(tb, 0, towns.size() * kTownStateSize);
        for (size_t i = 0; i < towns.size(); ++i) WriteTown(tb + i * kTownStateSize, towns[i]);
        Put32(g + nh::kTowns, uint32_t(uintptr_t(tb)));
        Put32(g + nh::kTowns + 4, uint32_t(uintptr_t(tb + towns.size() * kTownStateSize)));
        h3::map::ScenarioState sc;
        for (int i = 0; i < kHeroCount; ++i) {
            sc.heroOwner[size_t(i)] = uint8_t(r() % 4 ? 0xff : r() % 8);
            sc.heroMayBeHiredBy[size_t(i)] = int32_t(r() % 2 ? 0xff : r() % 256);
        }
        std::memcpy(g + nh::kHeroOwner, sc.heroOwner.data(), sc.heroOwner.size());
        std::memcpy(g + nh::kHiredBy, sc.heroMayBeHiredBy.data(), 4 * sc.heroMayBeHiredBy.size());
        std::array<PlayerState, 8> players;
        for (int p = 0; p < 8; ++p) {
            uint8_t* pe = g + nh::kPlayers + 0x168 * size_t(p);
            pe[1] = uint8_t(r() % 9);
        }
        ReadPlayers(g, players);
        std::vector<ShowHeroRecord> records;
        ClearRecords(g);
        h3::map::TownWorld tw;
        tw.body = &body;
        tw.towns = &towns;
        tw.currentPlayer = uint8_t(r() % 8);
        *currentPlayer.p = tw.currentPlayer;
        HeroPlacement c;
        c.towns = &tw;
        c.heroes = &heroes;
        c.scenario = &sc;
        c.players = &players;
        c.records = &records;
        const int id = int(r() % kHeroCount);
        HeroState& h = heroes[size_t(id)];
        h.x = int16_t(r() % 10 == 0 ? int(r() % (size + 4)) - 2 : int(r() % size));
        h.y = int16_t(r() % 10 == 0 ? int(r() % (size + 4)) - 2 : int(r() % size));
        h.z = int16_t(r() % 2);
        h.isVisible = uint8_t(r() % 5 == 0);
        h.flags = uint32_t(r());
        h.owner = int8_t(r() % 3 == 0 ? -1 : int(r() % 8));
        WriteHero(HeroAt(g, id), h);
        const bool place = r() % 2 != 0;
        if (place && h3::mod::HdMapRules()) continue;  // the placed hero looks around: this game has no map for it (Maps)
        const int32_t player = int32_t(r() % 8);
        const uint32_t position = uint32_t(r() % size) | uint32_t(r() % size) << 16 | uint32_t(r() % 2) << 26;
        const bool flagArg = r() % 2 != 0;
        const int result = place ? h3::map::PlaceHero(id, player, position, flagArg, c)
                                 : h3::map::ObscureHeroCell(h, 34, h.id, c);
        if (result == kNotReproduced) {
            ++notReproduced;
            WriteHero(HeroAt(g, id), h);
        } else {
            if (place)
                ref::CallThis<void>(nh::kHeroPlaceInMap, static_cast<void*>(HeroAt(g, id)), player, position, int(flagArg));
            else
                ref::CallThis<void>(nh::kObscureCell, static_cast<void*>(HeroAt(g, id)), 34, h.id);
            ++placeRuns;
            townsUnder += h.objectTypeUnder == 98 && h.objectBelowFlag;
            std::string d = DiffHero(HeroAt(g, id), h);
            for (size_t i = 0; d.empty() && i < body.cells.size(); ++i) {
                const uint8_t* ce = &cells[i * h3::map::kCellSize];
                if (U32At(ce) != body.cells[i].setup || uint16_t(ce[0xc] | ce[0xd] << 8) != body.cells[i].flags ||
                    I32(ce + 0x1e) != body.cells[i].objectType)
                    d = "cell " + std::to_string(i);
            }
            if (d.empty()) d = CompareTowns(g, towns);
            if (d.empty() && place) d = CompareOwners(g, sc);
            if (d.empty() && place) d = ComparePlayers(g, players);
            if (d.empty() && place) d = CompareShowRecords(g, records);
            if (!d.empty() && bad++ < 8)
                test::Fail(__FILE__, __LINE__, std::string(place ? "placeInMap" : "obscureCell") + " round " + std::to_string(round) + ": " + d);
        }
        Put32(fm + 0xd0, 0);
        Put32(fm + 0xd4, 0);
        Put32(g + nh::kTowns, 0);
        Put32(g + nh::kTowns + 4, 0);
        ClearRecords(g);
    }
    h3mtest::MapStand::Use(st.gameObj.data());
    std::printf("  giveSpells: %d runs (%d spells known after), placement: %d runs (%d with a town under the hero), %d not "
                "reproduced\n",
                spellRuns, learned, placeRuns, townsUnder, notReproduced);
    CHECK_EQ(bad, 0);
}

// processOnMapHeroes and createTownHeroes on the test maps: each map is read by both sides from the same state
// (LoadMapStand), processOnMapTowns runs on both sides as newMap runs it, the heroes are set up as setupOrigData and
// newMap's first loop leave them (ours, copied into the image), aiExamineMap's statistics are ours; then both steps
// run on both sides and everything they write is compared. The random-object steps of newMap (processRandomObjects,
// randomizeEvents) are not run. Variants per map: chosen heroes for human players with random boat/flag bits and
// visible heroes, campaign 8 map 3, campaign 14, a level limit with banned skills, mage guilds in every town (Conflux
// with the grail).
TEST(Diff_NewMapHeroes_Maps) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    h3mtest::MapStand st(game);
    Stand s(st);  // before LoadMapStand: it loads the trait tables again and keeps their copies
    if (!s.ok) SKIP("no game data");
    h3mtest::LoadMapStand ls(st);
    CHECK(ls.Ready());
    ls.resetHeroSetups = true;  // the setups as setupOrigData leaves them before loadMap
    RefreshPatch patch;
    const HeroTables t = s.Tables();
    SavedGlobal<int32_t> flag(nh::kNewMapFlag), net1(nh::kNetwork), net2(nh::kNetworkGame);
    SavedGlobal<uint32_t> seedGlobal(nh::kLastSeed);
    SavedGlobal<uint8_t> currentPlayer(nh::kCurrentPlayer), replaying(nh::kReplaying);
    SavedGlobal<uint8_t> campaignFlag(h3mtest::a::kCampaignFlag);
    double savedStats[4];
    std::memcpy(savedStats, At<void>(nh::kTerrainStats), sizeof savedStats);
    // hero::checkLevel formats the primary skill's name (its level-up message) whoever levels up: the image's table
    // (char*[4], ENG 0x6a53f8) points into the texts of the resource manager, which the Def_Load tests build anew —
    // a later test's allocations may turn those strings into kilobytes of garbage. Stable names for the run.
    static const char* const kPrimaryNames[4] = {"Attack", "Defense", "Power", "Knowledge"};
    uint32_t* primaryNames = At<uint32_t>(ref::Addr{0x6a53f8, 0x6a4410});
    uint32_t savedPrimaryNames[4];
    std::memcpy(savedPrimaryNames, primaryNames, sizeof savedPrimaryNames);
    for (int k = 0; k < 4; ++k) primaryNames[k] = uint32_t(uintptr_t(kPrimaryNames[k]));
    struct RestoreNames {
        uint32_t* p;
        const uint32_t* v;
        ~RestoreNames() { std::memcpy(p, v, 16); }
    } restoreNames{primaryNames, savedPrimaryNames};
    *net1.p = 0;
    *net2.p = 0;
    int bad = 0, compared = 0, notLoaded = 0, townsDiffer = 0, notReproduced[3] = {}, created = 0, nullSetups[2] = {};
    size_t onMap = 0, prisons = 0, inTowns = 0, customExp = 0, levelUps = 0, spellsGiven = 0, prisonsByTowns = 0;
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        std::string diff;
        if (ls.Load(gz.Data(), mi, uint32_t(mi * 6271 + 17), &diff) != h3mtest::LoadMapStand::Result::Same) {
            ++notLoaded;
            continue;
        }
        h3::map::LoadedMap& m = ls.ours;
        uint8_t* g = ls.g;
        std::mt19937 r(uint32_t(mi * 7919 + 3));
        const int variant = int(mi % 6);
        // The game state the steps read, the same on both sides.
        HeroWorld w;
        w.rus = !Eng();
        w.mapKind = ls.mapKind;
        w.difficulty = int8_t(g[nh::kDifficulty]);
        for (int p = 0; p < 8; ++p) {
            uint8_t* pe = g + nh::kPlayers + 0x168 * size_t(p);
            if (variant == 1) pe[0xe2] = uint8_t(r() % 2);
            w.players[size_t(p)].isHuman = pe[0xe2];
            w.players[size_t(p)].aiType = I32(pe + 0x34);
        }
        if (variant == 2 || variant == 3) {
            w.campaign = true;
            w.bigCampaignIndex = variant == 2 ? 8 : 14;
            w.campaignMapIndex = int8_t(variant == 2 ? 3 : r() % 3);
        }
        PutCampaign(g, w);
        if (variant == 4) {
            const uint8_t limit = uint8_t(2 + r() % 20);
            m.header.raw[0x0b] = limit;
            g[nh::kMapInfo + 0x0b] = limit;
            for (int k = 0; k < 4; ++k) m.scenario.bannedSkills[r() % kSecondarySkillCount] = 1;
            std::memcpy(g + nh::kBanned, m.scenario.bannedSkills.data(), m.scenario.bannedSkills.size());
        }
        // processOnMapTowns on both sides (as Diff_TownState_OnMapTowns).
        std::array<NameIndex, kTownTypeCount> pools;
        for (NameIndex& v : pools) v = MakeNameIndex(0, 15);
        std::array<h3::map::PlayerTowns, 8> playerTowns{};
        std::vector<h3::map::ShroudRecord> shroud;
        std::vector<TownState> towns;
        h3::map::OnMapTowns oc;
        h3::map::TownWorld& tw = oc.world;
        tw.constants = &s.townConsts;
        tw.creatures = &s.db.creatures;
        tw.spells = &s.db.spells;
        tw.disabledSpells = m.scenario.disabledSpells.data();
        tw.mapKind = ls.mapKind;
        tw.header = &m.header;
        tw.body = &m.map.body;
        tw.mapWidth = m.scenario.mapWidth;
        tw.mapHeight = m.scenario.mapHeight;
        tw.dwellings = &m.map.objects.dwellings;
        tw.players = &playerTowns;
        tw.records = &shroud;
        tw.currentPlayer = uint8_t(mi % 8);
        tw.replaying = false;
        tw.towns = &towns;
        oc.setups = &m.map.objects.townSetups;
        oc.names = &pools;
        oc.townNames = &s.townNames;
        oc.rng = &ls.rng;
        const uint8_t pattern = uint8_t(0x11 * (mi % 15) + 3);
        oc.prototypeMemory = PatternTown(pattern);
        if (h3::map::ProcessOnMapTowns(oc) == kNotReproduced) {
            ++notReproduced[0];
            continue;
        }
        for (int p = 0; p < 8; ++p) g[nh::kPlayers + 0x168 * size_t(p) + 0x3e] = 0;
        ClearRecords(g);
        *flag.p = 1;
        *currentPlayer.p = tw.currentPlayer;
        *replaying.p = 0;
        cov::Visit(uint32_t(nh::kTownProcess));  // before the pattern (coverage.h)
        FillStack(pattern);
        ref::CallThis<void>(nh::kTownProcess, static_cast<void*>(g));
        std::string d = CompareTowns(g, towns);
        if (d.empty()) d = h3mtest::ComparePlacedCells(m.map.body, ls.fm);
        if (!d.empty()) {
            ++townsDiffer;
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": processOnMapTowns: " + d);
            continue;
        }
        if (variant == 5)
            for (size_t i = 0; i < towns.size(); ++i) {
                TownState& tn = towns[i];
                tn.builtIncluded |= BuildingBit(0);
                if (tn.mageLevel < 1) tn.mageLevel = int8_t(1 + r() % 5);
                if (tn.type == 8 && r() % 2) tn.builtIncluded |= BuildingBit(26);
                WriteTown(const_cast<uint8_t*>(Ptr(g + nh::kTowns)) + i * kTownStateSize, tn);
            }
        if (variant == 3) {  // a town entrance to the left of each prison on an empty cell (prisons are not moved)
            uint8_t* cells = const_cast<uint8_t*>(Ptr(ls.fm + 0xd0));
            for (int i = 0; i < kHeroCount; ++i) {
                const uint8_t* e = m.scenario.Setup(i);
                const uint16_t xw = uint16_t(e[0x301] | e[0x302] << 8), yw = uint16_t(e[0x303] | e[0x304] << 8);
                const int x = int16_t(uint16_t(xw << 6)) >> 6, y = int16_t(uint16_t(yw << 6)) >> 6;
                const int z = int16_t(uint16_t(yw << 2)) >> 12;
                if (x < 1 || y < 0 || z < 0 || m.scenario.heroOwner[size_t(i)] != h3::map::kPrisonOwner) continue;
                const int64_t at = (int64_t(z) * m.map.body.size + y) * m.map.body.size + x - 1;
                if (at >= int64_t(m.map.body.cells.size())) continue;
                MapCell& cell = m.map.body.cells[size_t(at)];
                if (cell.objectType != 0) continue;
                cell.objectType = 98;
                cell.flags = uint16_t(cell.flags | 0x1000);
                uint8_t* ce = cells + size_t(at) * h3::map::kCellSize;
                Put32(ce + 0x1e, 98);
                std::memcpy(ce + 0xc, &cell.flags, 2);
                ++prisonsByTowns;
            }
        }
        // The heroes (ours, then copied into the image).
        for (const h3::map::Mine& mine : m.map.objects.mines) w.mines.push_back({int8_t(mine.owner), int8_t(mine.type)});
        for (const TownState& tn : towns) {
            HeroWorld::Town wt;
            wt.type = tn.type;
            wt.owner = tn.owner;
            std::memcpy(wt.built, &tn.built, 8);
            w.towns.push_back(wt);
        }
        std::vector<HeroState> heroes(kHeroCount);
        h3::Random heroRng;
        heroRng.Seed(uint32_t(mi * 31 + 7));
        for (int i = 0; i < kHeroCount; ++i) InitializeHero(heroes[size_t(i)], int16_t(i), t, heroRng);
        if (!h3::map::NewMapHeroes(heroes, t, w, heroRng)) {
            ++notReproduced[0];
            continue;
        }
        if (variant == 1 || variant == 3)
            for (HeroState& h : heroes) {
                if (r() % 4 == 0) h.flags |= uint32_t(r() % 4) << 17;
                if (variant == 3 && r() % 10 == 0) h.isVisible = 1;
            }
        for (int i = 0; i < kHeroCount; ++i) WriteHero(HeroAt(g, i), heroes[size_t(i)]);
        std::vector<h3::adv::HeroUnder> under(kHeroCount);
        for (int i = 0; i < kHeroCount; ++i)
            under[size_t(i)] = {heroes[size_t(i)].isVisible, heroes[size_t(i)].objectTypeUnder, heroes[size_t(i)].objectBelowFlag};
        const std::optional<h3::adv::AiTerrainStats> stats =
            h3::adv::AiExamineMap(m.map.body, m.scenario.mapWidth, m.scenario.mapHeight, m.map.objects, under);
        if (!stats) {
            ++notReproduced[0];
            continue;
        }
        std::array<PlayerState, 8> players;
        for (int p = 0; p < 8; ++p) g[nh::kPlayers + 0x168 * size_t(p) + 1] = 0;
        ReadPlayers(g, players);
        ClearRecords(g);
        std::vector<ShowHeroRecord> showRecords;
        HeroPlacement c;
        c.level.tables = &t;
        c.level.constants = &s.levelConsts;
        c.level.world = &w;
        c.level.bannedSkills = m.scenario.bannedSkills.data();
        c.level.maxHeroLevel = m.header.U8(0x0b);
        const double terrain[4] = {stats->rough[0], stats->rough[1], stats->rough[2], stats->water};
        std::memcpy(c.level.terrain, terrain, sizeof terrain);
        std::memcpy(At<void>(nh::kTerrainStats), terrain, sizeof terrain);
        c.level.rng = &ls.rng;
        c.level.lastSeed = uint32_t(0x5eed0000u + mi);
        *seedGlobal.p = c.level.lastSeed;
        c.world = &w;
        c.towns = &tw;
        c.scenario = &m.scenario;
        c.start = &ls.start;
        c.header = &m.header;
        c.heroes = &heroes;
        c.players = &players;
        c.records = &showRecords;
        c.rus = !Eng();
        Seed(ls.rng, uint32_t(mi * 104729 + 1));
        for (int i = 0; i < kHeroCount; ++i) {
            const uint8_t* e = m.scenario.Setup(i);
            const bool on = int16_t(uint16_t((e[0x301] | e[0x302] << 8) << 6)) >= 0;
            onMap += on;
            prisons += on && m.scenario.heroOwner[size_t(i)] == h3::map::kPrisonOwner;
            customExp += e[0x1a] != 0;
        }
        std::vector<int16_t> levels(kHeroCount);
        for (int i = 0; i < kHeroCount; ++i) levels[size_t(i)] = heroes[size_t(i)].level;
        // One map in five (its own stream): a hacked map's hero setup whose id is -1, on the map or off it.
        // processOnMapHeroes' getHero(-1) is NULL and hero::initialize runs on it: the image must fault, ours must
        // refuse; the map ends there.
        {
            std::mt19937 rn(uint32_t(mi) * 2654435761u + 17u);
            if (rn() % 5 == 0) {
                const bool wantOn = rn() % 2 == 0;
                int pick = -1;
                for (int i = 0; i < kHeroCount && pick < 0; ++i) {
                    const uint8_t* e = m.scenario.Setup(i);
                    const bool on = int16_t(uint16_t((e[0x301] | e[0x302] << 8) << 6)) >= 0;
                    if (on == wantOn) pick = i;
                }
                if (pick >= 0) {
                    const int32_t minus = -1;
                    std::memcpy(m.scenario.Setup(pick) + 4, &minus, 4);
                    std::memcpy(SetupAt(g, pick) + 4, &minus, 4);
                    const int ours = h3::map::ProcessOnMapHeroes(c);
                    const uint32_t fault =
                        throwcatch::CallGuarded([&] { ref::CallThis<void>(nh::kProcessHeroes, static_cast<void*>(g)); });
                    if (ours != kNotReproduced && bad++ < 8)
                        test::Fail(__FILE__, __LINE__, name + ": processOnMapHeroes with a setup id -1: ours runs");
                    if (!fault && bad++ < 8)
                        test::Fail(__FILE__, __LINE__, name + ": processOnMapHeroes with a setup id -1: the image runs");
                    ++nullSetups[wantOn ? 0 : 1];
                    continue;
                }
            }
        }
        // processOnMapHeroes.
        const size_t shroudBefore = shroud.size();
        if (h3::map::ProcessOnMapHeroes(c) == kNotReproduced) {
            ++notReproduced[1];
            std::printf("  not reproduced (processOnMapHeroes): %s\n", name.c_str());
            continue;
        }
        ref::CallThis<void>(nh::kProcessHeroes, static_cast<void*>(g));
        d = CompareHeroes(g, heroes);
        if (d.empty()) d = CompareScenario(g, m.scenario);
        if (d.empty()) d = h3mtest::ComparePlacedCells(m.map.body, ls.fm);
        if (d.empty()) d = CompareTowns(g, towns);
        if (d.empty()) d = ComparePlayers(g, players);
        if (d.empty() && !SameRng(ls.rng)) d = "RNG state";
        if (d.empty() && *seedGlobal.p != c.level.lastSeed) d = "sRand seed";
        if (!d.empty()) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": processOnMapHeroes: " + d);
            continue;
        }
        for (int i = 0; i < kHeroCount; ++i) levelUps += heroes[size_t(i)].level > levels[size_t(i)];
        for (const TownState& tn : towns) inTowns += tn.visitingHero != -1;
        // createTownHeroes.
        std::array<int32_t, 8> chosen{};
        for (int32_t& h : chosen) h = r() % 3 == 0 ? -1 : int32_t(r() % kHeroCount);
        c.chosenHeroes = variant == 1 ? &chosen : nullptr;
        size_t spellsBefore = 0;
        for (const HeroState& h : heroes)
            for (uint8_t sp : h.learnedSpells) spellsBefore += sp;
        if (h3::map::CreateTownHeroes(c) == kNotReproduced) {
            ++notReproduced[2];
            continue;
        }
        ref::CallThis<void>(nh::kCreateTownHeroes, static_cast<void*>(g), variant == 1 ? static_cast<void*>(chosen.data()) : nullptr);
        d = CompareHeroes(g, heroes);
        if (d.empty()) d = CompareScenario(g, m.scenario);
        if (d.empty())
            for (int p = 0; p < 8; ++p)
                if (I32(g + nh::kHeroMaybe + 4 * p) != ls.start.heroMaybe[size_t(p)]) d = "heroMaybe " + std::to_string(p);
        if (d.empty()) d = h3mtest::ComparePlacedCells(m.map.body, ls.fm);
        if (d.empty()) d = CompareTowns(g, towns);
        if (d.empty()) d = ComparePlayers(g, players);
        if (d.empty()) d = CompareShowRecords(g, showRecords, {shroud.begin() + ptrdiff_t(shroudBefore), shroud.end()});
        if (d.empty() && !SameRng(ls.rng)) d = "RNG state";
        if (d.empty() && *seedGlobal.p != c.level.lastSeed) d = "sRand seed";
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": createTownHeroes: " + d);
        ++compared;
        created += int(showRecords.size());
        size_t spellsAfter = 0;
        for (const HeroState& h : heroes)
            for (uint8_t sp : h.learnedSpells) spellsAfter += sp;
        spellsGiven += spellsAfter - spellsBefore;
        ClearRecords(g);
    }
    PutCampaign(ls.g, HeroWorld{});
    std::memcpy(At<void>(nh::kTerrainStats), savedStats, sizeof savedStats);
    std::printf("  %d maps compared (%d not loaded alike, %d with different towns; not reproduced: %d setup, %d "
                "processOnMapHeroes, %d createTownHeroes): %zu setups on the map (%zu prisons), %zu custom experience, "
                "%zu level-ups, %zu heroes visiting towns, %d town heroes created, %zu spells given; %zu prisons put right "
                "of a town entrance\n",
                compared, notLoaded, townsDiffer, notReproduced[0], notReproduced[1], notReproduced[2], onMap, prisons,
                customExp, levelUps, inTowns, created, spellsGiven, prisonsByTowns);
    std::printf("  setup id -1 (the image faulted, ours refused): %d on the map, %d off it\n", nullSetups[0],
                nullSetups[1]);
    CHECK_EQ(bad, 0);
}
