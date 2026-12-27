#include "difftest/hd_marks.h"
#ifdef H3_HD_STAND
#include "difftest/hd_options.h"
#endif
#include "difftest/throw_catch.h"
#include "difftest/newmap_stand.h"

#include "difftest/coverage.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "difftest/e2e_stand.h"
#include "difftest/save_stand.h"
#include "difftest/whole_compare.h"
#include "difftest/rng_trace.h"
#include "h3/mod/options.h"
#include "h3/play/game_state.h"
#include "h3/res/def.h"
#include "test.h"

using namespace h3::map;
using h3::game::HeroState;
using h3::game::TownState;
using h3mtest::At;
using h3mtest::I32At;
using h3mtest::Ptr;
using h3mtest::U32At;
using h3mtest::VcStr;

namespace nmtest {

bool g_ignoreDefRefs = false;

int g_movedBoatPointers = 0;

namespace {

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
constexpr ref::Addr kNameTable = {0x6a60b0, 0x6a50c8};       // char*[144]
constexpr ref::Addr kNameTablePtr = {0x6a7df4, 0x6a6e0c};    // H3TextTable* (townname.txt)
constexpr ref::Addr kShroudVtable = {0x63df7c, 0x63cf5c};
constexpr ref::Addr kShowHeroVtable = {0x63df4c, 0x63cf2c};
constexpr ref::Addr kHideHeroVtable = {0x63df34, 0};
constexpr ref::Addr kShowBoatVtable = {0x63df04, 0};
constexpr uint32_t kBoatVector = 0x4e3b8;  // game -> vector<boat> (0x28)
constexpr ref::Addr kClaimTownVtable = {0x63ded4, 0};
constexpr ref::Addr kClaimMineVtable = {0x63debc, 0};
constexpr uint32_t kShrines = 0x04, kDisabledSpells = 0x4a, kBannedSkills = 0x4e658, kRumours = 0x4e648;
constexpr uint32_t kHeroOwner = 0x4df18, kHiredBy = 0x4dfb4;
constexpr uint32_t kCampaignMapIndex = 0x1f45a, kBigCampaignIndex = 0x1f45c, kPlayerCountByte = 0x1f634;
constexpr uint32_t kIsDead = 0x1f636, kMerchant = 0x1f664, kGrail = 0x1f690, kMapKind = 0x1f698;
constexpr uint32_t kTutorial = 0x1f69d, kHandicap = 0x1f6a8, kTownType = 0x1f6b0, kDifficulty = 0x1f6d8;
constexpr uint32_t kHeroMaybe = 0x1f844, kBonus = 0x1f864, kRandomArts = 0x4e224;
constexpr uint32_t kRumourText = 0x4e419, kCannedUsed = 0x4e546, kRecords = 0x4e7ac, kObelisks = 0x4e3e8;
constexpr uint32_t kBlackMarkets = 0x1f680, kUniversities = 0x4e3c8, kBanks = 0x4e3d8;
constexpr uint32_t kTwoWay = 0x4e67c, kOneWay = 0x4e6fc, kWhirlpools = 0x4e77c, kGates = 0x4e78c, kGateIds = 0x4e79c;
constexpr uint32_t kPositionBits = 0x3fff03ffu;

void PutVcStr(uint8_t* s, const std::string& v) {
    if (VcStr(s) != v) ref::CallThis<void*>(h3mtest::o::kStrAssign, static_cast<void*>(s), v.c_str(), unsigned(v.size()));
}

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

// The call under SEH: false if the image faulted.
bool GuardedNewMap(uint8_t* g, MapFile* file, const int32_t* heroes, void* scenario, int32_t mapKind) {
    __try {
        ref::CallThis<void>(nm::kNewMap, static_cast<void*>(g), file, heroes, scenario, mapKind);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

TownState PatternTown(uint8_t v) {
    uint8_t raw[h3::game::kTownStateSize];
    std::memset(raw, v, sizeof raw);
    TownState t;
    h3::game::TownFromBytes(raw, t);
    return t;
}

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

std::string ComparePoints(const uint8_t* vec, const std::vector<uint32_t>& ours, const std::string& what) {
    const h3mtest::ImageVec v = h3mtest::Vec(vec, 4);
    if (v.count != ours.size()) return what + " count";
    for (size_t i = 0; i < v.count; ++i)
        if ((U32At(v.At(i, 4)) ^ ours[i]) & kPointMask) return what + " " + std::to_string(i);
    return {};
}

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
        if (g[kHeroOwner + size_t(i)] != s.heroOwner[size_t(i)])
            return "heroOwner " + std::to_string(i) + ": " + std::to_string(g[kHeroOwner + size_t(i)]) + "/" +
                   std::to_string(s.heroOwner[size_t(i)]);
    if (std::memcmp(g + kHiredBy, s.heroMayBeHiredBy.data(), 4 * s.heroMayBeHiredBy.size()) != 0) return "hiredBy";
    for (int p = 0; p < kPlayerCount; ++p) {
        if (I32At(g + kHeroMaybe + 4 * size_t(p)) != game.start.heroMaybe[size_t(p)]) return "heroMaybe " + std::to_string(p);
        if (I32At(g + kTownType + 4 * size_t(p)) != game.start.townType[size_t(p)]) return "townType " + std::to_string(p);
        if (At<int32_t>(nm::kLobbyHeroes)[p] != game.start.lobbyHeroes[size_t(p)]) return "lobby hero " + std::to_string(p);
    }
    return {};
}

// One shroud record ("" when equal).
std::string CompareShroud(const uint8_t* e, const ShroudRecord& o, size_t i) {
    auto u16 = [](const uint8_t* q) { return uint16_t(q[0] | q[1] << 8); };
    if (!e || U32At(e) != uint32_t(kShroudVtable) || e[4] != o.player) return "shroud record " + std::to_string(i);
    const h3mtest::ImageVec c = h3mtest::Vec(e + 8, 8);
    if (c.count != o.entries.size()) return "shroud record " + std::to_string(i) + " changes";
    for (size_t k = 0; k < c.count; ++k) {
        const uint8_t* ch = c.At(k, 8);
        const ShroudEntry& oc = o.entries[k];
        if (u16(ch) != oc.x || u16(ch + 2) != oc.yz || u16(ch + 4) != oc.before || u16(ch + 6) != oc.after)
            return "shroud record " + std::to_string(i) + " change " + std::to_string(k);
    }
    return {};
}

// A boat record keeps a pointer into the boat vector (type_record_hide_boat +0x08). A later createBoat that grows the
// vector leaves it in freed memory: the original's save then writes whatever byte lies there as the boat's id, and its
// replay writes into it (the heap breaks). No result to compare with: the stand moves such a pointer to the same boat
// in the vector as it is now, and the save and the replay are compared from there.
void FixBoatPointer(uint8_t* record, const h3mtest::ImageVec& boats, int32_t boat) {
    if (boat < 0 || size_t(boat) >= boats.count) return;
    const uint32_t at = uint32_t(uintptr_t(boats.begin)) + uint32_t(boat) * 0x28;
    std::memcpy(record + 8, &at, sizeof at);
    ++g_movedBoatPointers;
}

// The event records: the shroud records, then the show-hero records, then those added during play.
std::string CompareRecords(uint8_t* g, const NewMapGame& game) {
    const h3mtest::ImageVec v = h3mtest::Vec(g + kRecords, 4);
    const size_t ns = game.shroudRecords.size(), nh = game.showHeroRecords.size(), np = game.playRecords.size();
    if (v.count != ns + nh + np) return "record count " + std::to_string(v.count) + "/" + std::to_string(ns + nh + np);
    auto sameShow = [g](const uint8_t* r, const ShowHeroRecord& o) {
        return r && U32At(r) == uint32_t(kShowHeroVtable) && r[4] == o.currentPlayer &&
               U32At(r + 8) == uint32_t(uintptr_t(HeroAt(g, o.hero))) && r[0xc] == o.player &&
               int8_t(r[0xd]) == o.oldOwner && (U32At(r + 0x10) & kPositionBits) == (o.position & kPositionBits) &&
               (U32At(r + 0x14) & kPositionBits) == (o.oldPosition & kPositionBits) && r[0x18] == o.unk18 &&
               r[0x19] == o.inBoat;
    };
    for (size_t i = 0; i < ns; ++i) {
        const std::string d = CompareShroud(Ptr(v.At(i, 4)), game.shroudRecords[i], i);
        if (!d.empty()) return d;
    }
    for (size_t i = 0; i < np; ++i) {
        uint8_t* r = const_cast<uint8_t*>(static_cast<const uint8_t*>(Ptr(v.At(ns + nh + i, 4))));
        const PlayRecord& o = game.playRecords[i];
        const std::string at = "play record " + std::to_string(i);
        if (o.kind == PlayRecord::kShroud) {
            const std::string d = CompareShroud(r, o.shroud, ns + nh + i);
            if (!d.empty()) return at + ": " + d;
            continue;
        }
        if (o.kind == PlayRecord::kShowHero) {
            if (!sameShow(r, o.show)) return at + " (show hero)";
            continue;
        }
        if (o.kind == PlayRecord::kMove || o.kind == PlayRecord::kTeleport) {
            const MoveRecord& m = o.move;
            const uint32_t vtable = o.kind == PlayRecord::kMove ? 0x63de8cu : 0x63dea4u;
            if (!r || U32At(r) != uint32_t(ref::Addr{vtable, 0}) || r[4] != o.player ||
                U32At(r + 8) != uint32_t(uintptr_t(HeroAt(g, m.hero))) ||
                (U32At(r + 0xc) & kPositionBits) != (m.source & kPositionBits) || r[0x10] != m.restoreFacing ||
                r[0x11] != m.direction || (U32At(r + 0x12) & kPositionBits) != (m.destination & kPositionBits))
                return at + (o.kind == PlayRecord::kMove ? " (move)" : " (teleport)");
            continue;
        }
        if (o.kind == PlayRecord::kHideBoat) {
            const ShowBoatRecord& b = o.boat;
            const h3mtest::ImageVec boats = h3mtest::Vec(g + kBoatVector, 0x28);
            const uint32_t at0 = uint32_t(uintptr_t(boats.begin)), ptr = r ? U32At(r + 8) : 0;
            const bool inVector = ptr >= at0 && ptr < at0 + uint32_t(boats.count) * 0x28;
            if (!r || U32At(r) != uint32_t(ref::Addr{0x63deec, 0}) || r[4] != o.player ||
                (inVector && ptr != at0 + uint32_t(b.boat) * 0x28) || r[0xc] != b.occupied ||
                r[0xd] != b.previousOccupied || I32At(r + 0x10) != b.occupyingHero || I32At(r + 0x14) != b.previousHero)
                return at + " (hide boat)";
            if (!inVector) FixBoatPointer(r, boats, b.boat);
            continue;
        }
        if (o.kind == PlayRecord::kShowBoat) {
            const ShowBoatRecord& b = o.boat;
            const h3mtest::ImageVec boats = h3mtest::Vec(g + kBoatVector, 0x28);
            // The record keeps a pointer into the boat vector: a later createBoat that grows it leaves it dangling.
            const uint32_t at0 = uint32_t(uintptr_t(boats.begin)), ptr = r ? U32At(r + 8) : 0;
            const bool inVector = ptr >= at0 && ptr < at0 + uint32_t(boats.count) * 0x28;
            // A slot getNewBoatId appended and nothing placed since (its position still x = -1: e.g. the boat a
            // summon-boat search adds) keeps the stack bytes of that earlier caller in its occupied byte and hero.
            const bool unplaced = (b.previousLocation & 0x3ff) == 0x3ff;
            if (!r || U32At(r) != uint32_t(kShowBoatVtable) || r[4] != o.player ||
                (inVector && ptr != at0 + uint32_t(b.boat) * 0x28) || r[0xc] != b.occupied ||
                (!b.fresh && !unplaced &&
                 (r[0xd] != b.previousOccupied || I32At(r + 0x10) != b.occupyingHero ||
                  I32At(r + 0x14) != b.previousHero)) ||
                (U32At(r + 0x18) & kPositionBits) != (b.location & kPositionBits) ||
                (U32At(r + 0x1c) & kPositionBits) != (b.previousLocation & kPositionBits))
                return at + " (show boat)";
            if (!inVector) FixBoatPointer(r, boats, b.boat);
            continue;
        }
        if (o.kind == PlayRecord::kErase) {
            const EraseRecord& e = o.erase;
            if (!r || U32At(r) != uint32_t(ref::Addr{0x63df1c, 0}) || r[4] != o.player ||
                (U32At(r + 8) & kPositionBits) != (e.point & kPositionBits) || I32At(r + 0xc) != e.object ||
                U32At(r + 0x10) != e.setup || I32At(r + 0x14) != e.subtype)
                return at + " (erase)";
            continue;
        }
        if (o.kind == PlayRecord::kPlayerDeath) {  // type_record_player_death: the dead player at +8
            if (!r || r[4] != o.player || int8_t(r[8]) != o.target) return at + " (player death)";
            continue;
        }
        if (!r || r[4] != o.player || r[0xc] != o.owner || int8_t(r[0xd]) != o.oldOwner) return at;
        if (o.kind == PlayRecord::kHideHero) {
            if (U32At(r) != uint32_t(kHideHeroVtable) || U32At(r + 8) != uint32_t(uintptr_t(HeroAt(g, o.target))) ||
                r[0xe] != o.garrison)
                return at + " (hide hero)";
        } else if (o.kind == PlayRecord::kClaimMine) {
            if (U32At(r) != uint32_t(kClaimMineVtable) || I32At(r + 8) != o.target) return at + " (claim mine)";
        } else if (U32At(r) != uint32_t(kClaimTownVtable) || I32At(r + 8) != o.target) {
            return at + " (claim town)";
        }
    }
    for (size_t i = 0; i < nh; ++i) {
        const uint8_t* r = Ptr(v.At(ns + i, 4));
        if (!sameShow(r, game.showHeroRecords[i])) return "show-hero record " + std::to_string(i);
    }
    return {};
}

// randomizeEvents' object lists (the players' shipyards are compared with the players).
std::string CompareObjectLists(const uint8_t* g, const NewMapGame& game) {
    using h3mtest::ImageVec;
    using h3mtest::Vec;
    const ObjectLists& w = game.lists;
    const ImageVec bm = Vec(g + kBlackMarkets, 0x1c);
    if (bm.count != w.blackMarkets.size()) return "black market count";
    for (size_t i = 0; i < bm.count; ++i)
        for (size_t k = 0; k < 7; ++k)
            if (I32At(bm.At(i, 0x1c) + 4 * k) != w.blackMarkets[i].artifacts[k]) return "black market " + std::to_string(i);
    const ImageVec un = Vec(g + kUniversities, 0x10);
    if (un.count != w.universities.size()) return "university count";
    for (size_t i = 0; i < un.count; ++i)
        for (size_t k = 0; k < 4; ++k)
            if (I32At(un.At(i, 0x10) + 4 * k) != w.universities[i].skills[k]) return "university " + std::to_string(i);
    const ImageVec bk = Vec(g + kBanks, 0x6c);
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
        d = ComparePoints(g + kTwoWay + 0x10 * k, w.monolithsTwoWay[k], "two-way monoliths");
        if (d.empty()) d = ComparePoints(g + kOneWay + 0x10 * k, w.monolithsOneWay[k], "one-way monoliths");
    }
    if (d.empty()) d = ComparePoints(g + kWhirlpools, w.whirlpools, "whirlpools");
    if (d.empty()) d = ComparePoints(g + kGates, w.gates.positions, "gates");
    if (!d.empty()) return d;
    const ImageVec ids = Vec(g + kGateIds, 4);
    if (ids.count != w.gates.exits.size()) return "gate exit count";
    for (size_t i = 0; i < ids.count; ++i)
        if (I32At(ids.At(i, 4)) != w.gates.exits[i]) return "gate exits";
    if (int8_t(g[kObelisks]) != w.obeliskCount) return "obelisk count";
    return {};
}

std::string ComparePools(const std::array<h3::game::NameIndex, h3::game::kTownTypeCount>& ours) {
    for (int k = 0; k < h3::game::kTownTypeCount; ++k) {
        const uint8_t* v = At<const uint8_t>(nm::kNamePools) + 0x18 * k;
        const h3::game::NameIndex& o = ours[size_t(k)];
        const uint8_t* b = Ptr(v + 0xc);
        const size_t n = b ? size_t(Ptr(v + 0x10) - b) : 0;
        if (I32At(v) != o.minimum || I32At(v + 4) != o.available || n != o.unused.size() ||
            (n && std::memcmp(b, o.unused.data(), n) != 0))
            return "name pool " + std::to_string(k);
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
                   (!g_ignoreDefRefs && I32At(rr + 0x18) != m->Refs())))
            return "DEF " + std::to_string(i) + " (" + std::string(reinterpret_cast<const char*>(rr + 4), strnlen(reinterpret_cast<const char*>(rr + 4), 12)) +
                   " " + std::to_string(I32At(rr + 0x18)) + " / " + std::string(m->Name(), strnlen(m->Name(), 12)) + " " +
                   std::to_string(m->Refs()) + ")";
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

}  // namespace

bool Eng() { return ref::CurrentBuild() != ref::Build::Rus; }
void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
uint8_t* PlayerAt(uint8_t* g, int p) { return g + nm::kPlayers + nm::kPlayerSize * size_t(p); }
uint8_t* HeroAt(uint8_t* g, int i) { return g + h3::game::kGameHeroes + size_t(i) * h3::game::kHeroStateSize; }

// --- CallPatch ---

CallPatch::CallPatch(ref::Addr func, ref::Addr target, uint32_t from, uint32_t to, const void* thunk)
    : func_(uint32_t(func)) {
    const uint8_t* f = At<uint8_t>(func);
    for (uint32_t off = from; off + 5 <= to; ++off) {
        if (cov::Byte(func_ + off) != 0xE8) continue;
        int32_t rel;
        std::memcpy(&rel, f + off + 1, 4);
        if (func_ + off + 5 + uint32_t(rel) == uint32_t(target)) {
            off_ = off;
            break;
        }
    }
    if (!off_) return;
    uint8_t* p = At<uint8_t>(func) + off_;
    std::memcpy(saved_, p, 5);
    const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(thunk) - (func_ + off_ + 5));
    std::memcpy(p + 1, &rel, 4);
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
}

CallPatch::~CallPatch() {
    if (!off_) return;
    std::memcpy(reinterpret_cast<uint8_t*>(uintptr_t(func_)) + off_, saved_, 5);
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
}

// --- Stand ---

Stand::Stand() : st(test::OriginalDir()), adv(0x400, 0) {
    if (!st.Ready()) return;
    ls = std::make_unique<h3mtest::LoadMapStand>(st);
    if (!ls->Ready()) return;
    if (!exe.Open(ref::ExePath())) return;
    using namespace h3::game;
    if (!LoadEarlySetupData(st.rc, exe, ref::ExeFor<ExeLayout>(), db, false)) return;
    if (!LoadHeroConstants(exe, ref::ExeFor<HeroExeData>(), heroConsts)) return;
    if (!LoadHeroLevelConstants(exe, ref::ExeFor<HeroLevelExeData>(), levelConsts)) return;
    for (ref::Addr init : {kInitCreatures, kInitHeroes, kInitClasses, kInitSpecs, kInitBallistics})
        if (ref::CallFast<uint8_t>(init) != 1) return;
    for (ref::Addr init : kInitTexts)
        if (ref::CallFast<uint8_t>(init) != 1) return;
    if (ref::CallFast<uint8_t>(kBuildingCosts) != 1) return;
    ref::CallFast<void>(kGameData);
    if (!LoadTownConstants(exe, ref::ExeFor<TownExeData>(), db.buildingCosts, townConsts)) return;
    if (ref::CallFast<uint8_t>(kTownNames) != 1) return;
    townNames = db.texts.Table(TextTableId::TownNames).a;
    for (int k = 0; k < kTownTypeCount; ++k) {
        uint8_t* v = At<uint8_t>(nm::kNamePools) + 0x18 * k;
        if (U32At(v + 0xc) == 0) ref::CallThis<void*>(kNameCtor, static_cast<void*>(v), 0, 15);
    }
    banks = ref::CallFast<uint8_t>(kInitBanks) != 0;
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
    tables.heroes = &db.heroes;
    tables.classes = &db.heroClasses;
    tables.specialties = &db.heroSpecialties;
    tables.specialtiesPast = &db.heroSpecialtiesPast;
    tables.creatures = &db.creatures;
    tables.artifacts = &db.artifacts;
    tables.artifactSlots = &db.artifactSlots;
    tables.spells = &db.spells;
    tables.movement = &db.movement;
    tables.constants = &heroConsts;
    // The window after the creature table (coverage round 22): what the original reads for a type past it.
    {
        const CreatureWindowExeData cwd = ref::ExeFor<CreatureWindowExeData>();
        if (LoadCreatureWindow(exe, cwd, creatureWindow)) tables.creatureWindow = &creatureWindow;
        if (LoadCreatureWindowBelow(exe, cwd, creatureWindowBelow)) tables.creatureWindowBelow = &creatureWindowBelow;
        tables.exe = &exe;
        tables.creatureTraits = cwd.traits;
        tables.deathCreature = cwd.deathCreature;
        tables.creatureStatic = cwd.pointerSprites;  // uitest21: rows 555..603
        tables.creatureAdvNames = cwd.advNameTables;  // uitest22: row -596
        tables.generator1Types = cwd.generator1Types;  // ADV-F33: first-dwelling subtypes past the table
    }
    ok = true;
}

Stand::~Stand() {
    if (savedAdv) *At<uint32_t>(nm::kAdvManager) = savedAdv;
    ls.reset();
    h3mtest::PurgeRefCache("HeroSpec.txt");
    for (const char* f : kTextFiles) h3mtest::PurgeRefCache(f);
    h3mtest::PurgeRefCache("townname.txt");
    if (banks) h3mtest::PurgeRefCache("crbanks.txt");
    std::memset(At<void>(kNameTable), 0, 144 * 4);
    *At<uint32_t>(kNameTablePtr) = 0;
}

std::string Stand::CheckTables() const {
    const uint8_t* art = Ptr(At<uint8_t>(h3mtest::a::kArtifactsPtr));
    for (int i = 0; i < 144; ++i) {
        const uint8_t* e = art + 0x20 * i;
        const h3::game::ArtifactInfo& a = db.artifacts[size_t(i)];
        if (I32At(e + 8) != a.position || I32At(e + 0xc) != a.artClass || I32At(e + 0x14) != a.comboIndex ||
            I32At(e + 0x18) != a.partOfCombo || e[0x1c] != a.disabled || e[0x1d] != a.grantsSpells)
            return "artifact table " + std::to_string(i);
    }
    const uint8_t* cr = Ptr(At<uint8_t>(h3mtest::o::kCreaturesPtr));
    for (int i = 0; i < 150; ++i) {
        const uint8_t* e = cr + 0x74 * i;
        const h3::game::CreatureInfo& c = db.creatures[size_t(i)];
        if (I32At(e) != c.town || I32At(e + 4) != c.level || I32At(e + 0x40) != c.aiValue || I32At(e + 0x44) != c.grow ||
            I32At(e + 0x6c) != c.advMapLow || I32At(e + 0x70) != c.advMapHigh)
            return "creature table " + std::to_string(i);
    }
    return {};
}

// --- Session ---

Session::Session(Stand& s)
    : flag(nm::kNewMapFlag),
      current(nm::kCurrentPlayer),
      active(nm::kActivePlayer),
      net1(nm::kNetwork1),
      net2(nm::kNetwork2),
      seedGlobal(nm::kLastSeed),
      replaying(nm::kReplaying),
      campaignFlag(nm::kCampaignFlag),
      s_(s),
      townsPatch_(nm::kNewMap, nm::kTownProcess, 0x177, 0x1e2, reinterpret_cast<const void*>(&TownsThunk)) {
    std::memcpy(savedBonus_.data(), At<void>(nm::kLobbyBonus), 32);
    std::memcpy(savedStats_, At<void>(nm::kTerrainStats), sizeof savedStats_);
    *net1.p = 0;
    *net2.p = 0;
    *campaignFlag.p = 0;
}

Session::~Session() {
    std::memcpy(At<void>(nm::kLobbyBonus), savedBonus_.data(), 32);
    std::memcpy(At<void>(nm::kTerrainStats), savedStats_, sizeof savedStats_);
    for (int k = 0; k < kPlayerCount; ++k) At<int32_t>(nm::kLobbyHeroes)[k] = -1;
}

// --- MapRun ---

// The library (NewfullMap+0xDC: 232 VC6 vectors) keeps its old headers after the run (see Diff_NewMapTail): the steps
// append templates to it and the next map's loadMap would see them.
struct MapRun::KeepLibrary {
    explicit KeepLibrary(uint8_t* fm) : lib(fm + 0xDC), saved(lib, lib + 232 * 16) {}
    ~KeepLibrary() {
        for (size_t t = 0; t < 232; ++t) {
            uint8_t* v = lib + 16 * t;
            const uint8_t* old = saved.data() + 16 * t;
            const uint32_t begin = U32At(v + 4), oldBegin = U32At(old + 4);
            if (begin == oldBegin || begin == 0)
                std::memcpy(v, old, 16);
            else
                Put32(v + 8, begin + (U32At(old + 8) - oldBegin));
        }
    }
    uint8_t* lib;
    std::vector<uint8_t> saved;
};

namespace {
// Whether a VC6 std::string of the image looks like one its own code made: empty (no buffer, length and capacity 0),
// or a buffer one byte past an 8-aligned heap block (the reference count before it), readable through its capacity,
// the length within the capacity and the text ending there. Stray writes into one (an unchecked index of the image)
// fail this as a rule.
bool VcStrIntact(const uint8_t* s) {
    const uint32_t p = U32At(s + 4), len = U32At(s + 8), cap = U32At(s + 12);
    if (p == 0) return len == 0 && cap == 0;
    if (p % 8 != 1 || len > cap || cap > 0x100000) return false;
    const char* c = reinterpret_cast<const char*>(uintptr_t(p));
    return !IsBadReadPtr(c - 1, size_t(cap) + 2) && c[len] == 0;
}
}  // namespace

MapRun::MapRun(Stand& stand, Session& session, NewMapGame& g0, size_t mapIndex, std::string mapName,
               const std::vector<uint8_t>& bytes)
    : s(stand), game(g0), mi(mapIndex), name(std::move(mapName)), r(uint32_t(mapIndex * 2654435761u + 99)), bytes_(bytes) {
    h3mtest::LoadMapStand& ls = *s.ls;
    uint8_t* g = ls.g;
    const std::string line12 = s.general.size() > 12 ? s.general[12] : std::string();
    {
        MemoryMapFile f(bytes);
        if (ReadMapHeader(f, lobbyHeader_, s.st.ctx) != 0) return;
    }
    loaded_ = true;

    // 1. The same fresh state on both sides.
    ResetDefs(s, game.map.map.objects);
    h3mtest::ClearLists(g, ls.fm);
    ls.lists.Mark();
    game.map.map.objects.mines.clear();
    game.towns.clear();
    for (int i = 0; i < h3::game::kHeroCount; ++i) {
        // FULL-CRASH-14: an image hero's biography std::string an earlier map's refused case left broken is emptied
        // first (a scroll of spell -82..-71 picked up: hero::updateSpellList GOG 0x4d95d0 sets the byte at +0x430 +
        // spell, inside the string's pointer, length or capacity - ours refuses the case, ScrollSpellModelled). The
        // image's next setupOrigData (hero::initialize) would release the string through that pointer.
        uint8_t* bio = HeroAt(g, i) + h3::game::kHeroBiographyOffset;
        if (!VcStrIntact(bio)) std::memset(bio, 0, 16);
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
        if (mi % 7 == 3 && r() % 2) game.start.heroMaybe[size_t(k)] = int32_t(r() % h3::game::kHeroCount);
    }
    h3mtest::PutHeroState(g, sc, game.start);
    std::memcpy(g + kShrines, sc.disabledShrines.data(), sc.disabledShrines.size());
    std::memcpy(g + kDisabledSpells, sc.disabledSpells.data(), sc.disabledSpells.size());
    std::memcpy(g + h3mtest::o::kArtifactBanned, sc.artifactBanned.data(), sc.artifactBanned.size());
    std::memcpy(g + kBannedSkills, sc.bannedSkills.data(), sc.bannedSkills.size());
    std::memcpy(g + kRumours + 8, g + kRumours + 4, 4);
    // The image's records of the last map deleted (game::clearEventRecords GOG 0x49d630) and its header destroyed
    // (~NewSMapHeader GOG 0x45ad00), guarded: emptying and zeroing them leaked them with every map (megabytes per map
    // test with H3_FULL; the one-process full run ran out of address space).
    throwcatch::CallGuarded([&] { ref::CallThis<void>(ref::Addr{0x49d2a0, 0}, static_cast<void*>(g)); });
    std::memcpy(g + kRecords + 8, g + kRecords + 4, 4);
    game.shroudRecords.clear();
    game.showHeroRecords.clear();
    uint8_t* hdr = g + h3mtest::a::kMapInfo;
    throwcatch::CallGuarded([&] { ref::CallThis<void>(ref::Addr{0x45a9e0, 0}, static_cast<void*>(hdr)); });
    std::memset(hdr, 0, kHeaderSize);
    ref::CallThis<void>(h3mtest::a::kHeaderCtor, static_cast<void*>(hdr));
    game.map.header = MapHeader{};
    for (int p = 0; p < kPlayerCount; ++p) {
        const size_t at = kSlotOffset + kSlotSize * size_t(p) + 0x0b;
        hdr[at] = lobbyHeader_.U8(at);
        game.map.header.SetU8(at, lobbyHeader_.U8(at));
    }
    game.mapKind = int32_t((mi / 3) % 3);
    Put32(g + kMapKind, uint32_t(game.mapKind));
    static const int32_t kCampaigns[] = {8, 14, 3, 12, 18, 7, 13};
    game.campaign = mi % 11 == 4;
    game.bigCampaignIndex = game.campaign ? kCampaigns[(mi / 11) % 7] : 0;
    game.campaignMapIndex = int8_t(game.campaign ? (mi / 7) % 4 : 0);
    *session.campaignFlag.p = uint8_t(game.campaign);
    g[kCampaignMapIndex] = uint8_t(game.campaignMapIndex);
    Put32(g + kBigCampaignIndex, uint32_t(game.bigCampaignIndex));
    ref::SetRefMode(3);

    // setupOrigData on both sides.
    const uint32_t seed = uint32_t(mi * 7717 + 11);
    ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
    game.rng.Seed(seed);
    ref::CallThis<void>(nm::kSetupOrigData, static_cast<void*>(g));
    {
        OrigData d;
        SetupOrigData(sc, game.heroes, d, line12, s.tables, game.rng);
        ApplyOrigData(d, game);
    }

    // 2. The lobby.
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
    game.difficulty = int8_t(mi % 5);
    {
        int slots = 0;
        for (int p = 0; p < kPlayerCount; ++p) {
            const size_t at = kSlotOffset + kSlotSize * size_t(p);
            slots += lobbyHeader_.U8(at) || lobbyHeader_.U8(at + 1);
        }
        game.tutorial = slots <= 4 && mi % 5 == 1;
    }
    tutorialMap = game.tutorial;
    g[kDifficulty] = uint8_t(game.difficulty);
    g[kTutorial] = uint8_t(game.tutorial);
    std::memcpy(g + kHandicap, game.handicap.data(), 8);
    std::memcpy(At<void>(nm::kLobbyBonus), game.lobbyBonus.data(), 32);
    std::memset(g + kBonus, 0, 8);
    game.merchant.fill(0);
    std::memset(g + kMerchant, 0, 28);
    game.randomArtifacts.fill(0);
    std::memset(g + kRandomArts, 0, 144);
    game.rumour = RumourState{};
    std::memset(g + kRumourText, 0, kRumourTextSize);
    std::memset(g + kCannedUsed, 0, kCannedRumours);
    game.townNamePools = {};
    for (h3::game::NameIndex& v : game.townNamePools) v = h3::game::MakeNameIndex(0, 15);
    for (int k = 0; k < h3::game::kTownTypeCount; ++k) {
        uint8_t* v = At<uint8_t>(nm::kNamePools) + 0x18 * k;
        uint8_t* b = const_cast<uint8_t*>(Ptr(v + 0xc));
        Put32(v + 4, 16);
        if (b) std::memset(b, 1, 16);
    }
    game.terrain = {};
    std::memset(At<void>(nm::kTerrainStats), 0, 32);
    game.lastSeed = 0x5eed0000u + uint32_t(mi);
    *session.seedGlobal.p = game.lastSeed;
    game.newMapFlag = false;
    *session.flag.p = 0;
    for (int32_t& h : chosen_) h = r() % 3 == 0 ? -1 : int32_t(r() % h3::game::kHeroCount);
    withChosen = mi % 2 == 1;
    static const int32_t kKinds[] = {-1, 0, 1, 2};
    mapKindArg_ = kKinds[mi % 4];

    ctx.tables = &s.tables;
    ctx.levelConstants = &s.levelConsts;
    ctx.townConstants = &s.townConsts;
    ctx.banks = &s.db.creatureBanks;
    ctx.objectTypes = &s.db.objectTypes;
    ctx.townNames = &s.townNames;
    theirsFile_ = std::make_unique<MemoryMapFile>(bytes);
    oursFile_ = std::make_unique<MemoryMapFile>(bytes);
    const uint32_t filePointer = uint32_t(uintptr_t(static_cast<MapFile*>(theirsFile_.get())));
    ctx.load.scenario.header = s.st.ctx;
    ctx.load.scenario.header.filePointer = filePointer;
    MapObjectsReadContext& mo = ctx.load.map.objects;
    mo.templates.lods = &s.st.set;
    mo.templates.types = &ls.types;
    mo.templates.objectNames = &ls.objNames;
    mo.templates.messages = &ourMessages_;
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
    ctx.messages = &boxMessages_;
    ctx.categoryStat = [](int32_t, int32_t) -> std::optional<int32_t> { return std::nullopt; };
    *session.current.p = ctx.currentPlayer;
    *session.active.p = ctx.activePlayer ? uint32_t(uintptr_t(PlayerAt(g, ctx.currentPlayer))) : 0;
    *session.replaying.p = 0;
    savedLibrary_ = ls.library;
    libraryScope_ = std::make_unique<h3::map::ScopedGameObjectLibrary>(&ls.library);
}

MapRun::~MapRun() {
    if (!loaded_) return;
    ResetDefs(s, game.map.map.objects);
    keepLibrary_.reset();
    s.ls->library = savedLibrary_;
    libraryScope_.reset();
}

uint32_t MapRun::RunImageFaulting() {
    h3mtest::LoadMapStand& ls = *s.ls;
    keepLibrary_ = std::make_unique<KeepLibrary>(ls.fm);
    imageRan_ = true;
    void* file = theirsFile_.get();
    const int32_t* heroes = withChosen ? chosen_.data() : nullptr;
    return throwcatch::CallGuarded([&] {
        ref::CallThis<void>(nm::kNewMap, static_cast<void*>(ls.g), file, heroes, imageScenario, mapKindArg_);
    });
}

MapRun::Status MapRun::Run() {
    if (!loaded_) return kNotLoaded;
    h3mtest::LoadMapStand& ls = *s.ls;
    h3mtest::g_messages.clear();
    h3mtest::g_resErrors.clear();
    s.st.rc.onMissing = [this](const char* func, int type, const char* n) {
        if (type == 0x40)
            ourMessages_.push_back(std::string("\x01ResourceManager|ResourceManager::") + (func ? func : "") +
                                   " could not find the \"sprite\" resource \"" + (n ? n : "") + "\".");
        else
            ourResErrors_.push_back(std::string(func ? func : "") + "|" + std::to_string(type) + "|" + (n ? n : ""));
    };
    {  // What newMap does not touch starts equal: the visits' state and the week and month globals are the image's (a
       // previous game's in the original).
        h3::save::SaveGameState before;
        savetest::ReadImageGame(ls.g, before);
        e2etest::AdoptVisits(before, game);
        game.weekType = *At<int32_t>(ref::Addr{0x6977a0, 0x6967c0});
        game.weekCreature = *At<int32_t>(ref::Addr{0x69844c, 0x69746c});
        game.monthType = *At<int32_t>(ref::Addr{0x698884, 0x6978a4});
        game.monthCreature = *At<int32_t>(ref::Addr{0x697798, 0x6967b8});
    }
#ifdef H3_HD_STAND
    // The run's options and an empty SoD_SP session on both sides: a map with the map maker's blob (0x4ffbdd) locks
    // options and sets features, which SoD_SP's LoHook on newMap (0x4bfb30, a chain the option runs leave out) clears;
    // the locked options themselves stay changed for the process, so a later map would run under others than asked.
    hdopt::BeginSodSpCase();
    hdopt::ForgetDefaultDef();
    // SkipMapMsgs writes the players' names (their colours, g_colors) to the chat where the original has a box: the
    // image's table is filled by the game's start only.
    if (h3::mod::Current().hd.skipMapMessages && !*At<uint32_t>(ref::Addr{0x6a7e60, 0})) {
        static std::array<std::string, 8> names;
        names = s.questTexts.playerColors;
        for (uint32_t k = 0; k < 8; ++k)
            *At<const char*>(ref::Addr{0x6a7e60 + 4 * k, 0}) = names[k].c_str();
    }
    hdmarks::Give({});  // (HD+'s own HiHook on newMap, a chain the option runs leave out, does it)
#endif
    // ADV-F10a: the records' bytes the model does not hold, as the image has them before its newMap.
    for (int p = 0; p < kPlayerCount; ++p) std::memcpy(records[size_t(p)].data(), PlayerAt(ls.g, p), records[size_t(p)].size());
    recordWrites = 0;
    int result = 0;
    {
        h3::map::ScopedPlayerRecordSource source([this](int p, h3::map::PlayerRecordBytes& out) {
            if (p < 0 || p >= kPlayerCount) return false;
            out = records[size_t(p)];
            h3::play::PutPlayerRecord(game.players[size_t(p)], game.playerTowns[size_t(p)], game.visits.players[size_t(p)], out);
            return true;
        });
        h3::map::ScopedPlayerRecordSink sink([this](int p, const h3::map::PlayerRecordBytes& in) {
            if (p < 0 || p >= kPlayerCount) return false;
            records[size_t(p)] = in;
            h3::play::GetPlayerRecord(in, game.players[size_t(p)], game.playerTowns[size_t(p)], game.visits.players[size_t(p)]);
            ++recordWrites;
            return true;
        });
        result = NewMap(*oursFile_, withChosen ? &chosen_ : nullptr, mapKindArg_, game, ctx);
    }
    s.st.rc.onMissing = nullptr;
    if (result != 0) return kNotReproduced;
    keepLibrary_ = std::make_unique<KeepLibrary>(ls.fm);
    imageRan_ = true;
    if (!GuardedNewMap(ls.g, theirsFile_.get(), withChosen ? chosen_.data() : nullptr, imageScenario, mapKindArg_))
        return kFaulted;
    // HD.SoD's LoHook 0x4c02aa sits in newMap(path, name) +0xca, right after its newMap(stream) returned; the stand
    // calls newMap(stream) itself, so with the option it runs the hook's handler (HD_SOD +0x3bd00:
    // game::clearEventRecords) on the image after it, as newMap(path) would (HD-A7b).
    if (h3::mod::Current().hd.sodNewMapClearRecords) {
        constexpr uintptr_t kHdNewMapClearHandler = 0x3bd00;
        const HMODULE hdsod = GetModuleHandleA("HD_SOD.dll");
        if (!hdsod) return kNotReproduced;
        struct Context {
            uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi, ret;
        } c{};
        reinterpret_cast<int(__stdcall*)(void*, void*)>(reinterpret_cast<uintptr_t>(hdsod) + kHdNewMapClearHandler)(
            nullptr, &c);
        h3::map::ClearNewMapRecords(game);
    }
    return kRan;
}

std::string MapRun::Compare(bool messages) {
    h3mtest::LoadMapStand& ls = *s.ls;
    uint8_t* g = ls.g;
    const MapObjects& mobj = game.map.map.objects;
    std::array<bool, h3::game::kHeroCount> maskPos{};
    for (const MapObject& ob : mobj.objects)
        if (ob.templateIndex < mobj.templates.size() && h3mtest::IsHero(mobj.templates[ob.templateIndex].type) &&
            ob.setup < uint32_t(h3::game::kHeroCount))
            maskPos[ob.setup] = true;
    std::string d;
    auto add = [&d](const char* what, const std::string& diff) {
        if (!diff.empty()) d += std::string(d.empty() ? "" : "; ") + what + ": " + diff;
    };
    add("header", h3mtest::CompareHeader(game.map.header, g + h3mtest::a::kMapInfo));
    add("scenario", h3mtest::CompareScenario(game.map.scenario, g, false));
    add("setups", CompareSetups(g, game, maskPos));
    add("cells", h3mtest::ComparePlacedCells(game.map.map.body, ls.fm));
    add("templates", CompareTemplates(ls, mobj));
    // The random dwellings keep CObject pointers into the object array of newMap's time: a later step that appends
    // objects (perMonth's PlaceObjectOnMap) may move the array and leave them dangling (they are not read again).
    if (!cobjBase_) cobjBase_ = h3mtest::Vec(ls.fm + 0x10, 12).begin;
    add("lists", h3mtest::CompareLists(mobj, ls.lists, cobjBase_, true));
    add("events", h3mtest::CompareEvents(game.map.map.events, ls.fm));
    add("heroes", CompareHeroes(g, game.heroes));
    add("towns", CompareTowns(g, game.towns));
    add("players", ComparePlayers(g, game));
    add("records", CompareRecords(g, game));
    if (recordWrites > 0)  // ADV-F10a: the record bytes past the lists (up to the shipyards' vector)
        for (int p = 0; p < kPlayerCount; ++p) {
            h3::map::PlayerRecordBytes ours = records[size_t(p)];
            h3::play::PutPlayerRecord(game.players[size_t(p)], game.playerTowns[size_t(p)], game.visits.players[size_t(p)], ours);
            for (uint32_t k = 0; k < h3::map::kRecordShipyards; ++k)
                if (ours[k] != PlayerAt(g, p)[k]) {
                    char at[64];
                    std::snprintf(at, sizeof at, "player %d +0x%x: %u vs %u", p, k, ours[k], PlayerAt(g, p)[k]);
                    add("player record", at);
                    break;
                }
        }
    add("object lists", CompareObjectLists(g, game));
    add("name pools", ComparePools(game.townNamePools));
    add("game", CompareScalars(g, game));
    if (messages) {
        std::vector<std::string> mine, theirsBoxes, theirsOther;
        for (const std::string& m : ourMessages_) mine.push_back(m[0] == '\x01' ? m.substr(1) : "Error!|" + m);
        for (const std::string& m : h3mtest::g_messages)
            (m.rfind("Invalid Generator|", 0) == 0 ? theirsBoxes : theirsOther).push_back(m);
        add("messages", mine != theirsOther                     ? "message boxes"
                        : boxMessages_ != theirsBoxes           ? "randomizeEvents' boxes"
                        : ourResErrors_ != h3mtest::g_resErrors ? "resource errors"
                                                                : "");
    }
    add("RNG", !rngtrace::SameRng(h3mtest::o::kRand, game.rng) ? "state" : "");
    const char* whole = std::getenv("H3_WHOLE");
    if (d.empty() && !(whole && whole[0] == '0')) {
        if (!adopted_ && !state) e2etest::AdoptGarbage(g, game, nullptr);
        adopted_ = true;
        if (!state && !game.playRecords.empty()) {  // the records a step appended keep their callers' stack bits (a
                                                    // fresh boat's "before" fields)
            h3::save::SaveGameState img;
            savetest::ReadImageGame(g, img);
            e2etest::AdoptRecordBits(img, game);
        }
        wholecmp::Options o;
        o.imageObjects = cobjBase_;
        add("whole", state ? wholecmp::CompareGame(g, *state, o)
                           : wholecmp::CompareGame(g, game, *At<int32_t>(nm::kCurrentPlayer),
                                                   *At<uint8_t>(ref::Addr{0x69955c, 0x698584}), o));
    }
    return d;
}

// --- writing and comparing ---

void WriteHero(uint8_t* e, const HeroState& h) {
    using namespace h3::game;
    uint8_t buf[kHeroStateSize];
    std::memcpy(buf, e, sizeof buf);
    HeroToBytes(h, buf);
    std::memcpy(e, buf, kHeroBiographyOffset);
    std::memcpy(e + kHeroBiographyOffset + 16, buf + kHeroBiographyOffset + 16, kHeroStateSize - kHeroBiographyOffset - 16);
    PutVcStr(e + kHeroBiographyOffset, h.biography);
}

void WriteTown(uint8_t* g, size_t i, const TownState& t) {
    using namespace h3::game;
    uint8_t* e = const_cast<uint8_t*>(Ptr(g + nm::kTowns + 4)) + i * kTownStateSize;
    uint8_t buf[kTownStateSize];
    std::memcpy(buf, e, sizeof buf);
    TownToBytes(t, buf);
    std::memcpy(e, buf, kTownNameOffset);
    std::memcpy(e + kTownNameOffset + 16, buf + kTownNameOffset + 16, kTownStateSize - kTownNameOffset - 16);
}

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
        std::memcpy(e + 0xcc, o.name.data(), kPlayerNameSize);
        e[0xe2] = o.human;
        Put32(e + 0xe8, o.combinations);
    }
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
            if (I32At(e + 0x9c + 4 * k) != b.resources[size_t(k)])
                w += " resources[" + std::to_string(k) + "] " + std::to_string(I32At(e + 0x9c + 4 * k)) + " vs " +
                     std::to_string(b.resources[size_t(k)]);
        if (std::memcmp(e + 0xcc, b.name.data(), kPlayerNameSize) != 0) w += " name";
        if (e[0xe2] != b.human) w += " human";
        if (U32At(e + 0xe8) != b.combinations) w += " combinations";
        const std::string sy = ComparePoints(e + 0x8c, b.shipyards, "shipyards");
        if (!sy.empty()) w += " " + sy;
        if (!w.empty()) return "player " + std::to_string(p) + ":" + w;
    }
    return {};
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

std::string CompareScalars(uint8_t* g, const NewMapGame& game) {
    const uint8_t* gr = g + kGrail;
    const GrailState& o = game.grail;
    if (int16_t(gr[0] | gr[1] << 8) != o.x || int16_t(gr[2] | gr[3] << 8) != o.y || gr[4] != o.z || gr[5] != o.radius ||
        gr[6] != o.present)
        return "grail";
    if (std::memcmp(g + nm::kDate, &game.date, 6) != 0) return "date";
    if (std::memcmp(g + kIsDead, game.isDead.data(), 8) != 0) return "isDead";
    if (g[kPlayerCountByte] != game.playerCount || g[kPlayerCountByte + 1] != game.unk1f635) return "+0x1f634";
    if (I32At(g + kMapKind) != game.mapKind) return "mapKind";
    if (std::memcmp(g + kBonus, game.bonus.data(), 8) != 0) return "bonus bytes";
    if (std::memcmp(g + kMerchant, game.merchant.data(), 28) != 0) return "merchant";
    if (std::memcmp(g + kRandomArts, game.randomArtifacts.data(), game.randomArtifacts.size()) != 0)
        return "random artifacts";
    const char* text = reinterpret_cast<const char*>(g + kRumourText);
    if (std::string(text, strnlen(text, kRumourTextSize)) != game.rumour.text)
        return "rumour \"" + std::string(text) + "\" / \"" + game.rumour.text + "\"";
    if (std::memcmp(g + kCannedUsed, game.rumour.cannedUsed.data(), kCannedRumours) != 0) return "canned rumour flags";
    const h3mtest::ImageVec rv = h3mtest::Vec(g + kRumours, 0x14);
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

}  // namespace nmtest
