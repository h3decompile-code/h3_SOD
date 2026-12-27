#pragma once
// The shared stand of the computer player's turn tests (diff_ai_start_turn.cpp, diff_ai_hire.cpp): on the test maps
// game::newMap runs on both sides (newmap_stand.h) and, when both hold the same game, rounds follow with a random
// computer player (Round: resources, income, recruits, garrisons, marketplaces, the local player); the image's dialogs
// go to no-op thunks (Patches), checkEndGame to a counter; the AI's bookkeeping is set on both sides (Round::Prepare)
// and the whole game compared afterwards (Round::Compare).
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "difftest/ai_artifact_stand.h"
#include "difftest/newmap_stand.h"
#include "h3/adv/ai_creatures.h"
#include "h3/adv/ai_event.h"
#include "h3/adv/ai_hire.h"
#include "h3/adv/ai_player.h"
#include "h3/adv/ai_start_turn.h"
#include "h3/adv/hero_magic.h"
#include "h3/adv/new_week.h"
#include "h3/adv/pathfinder.h"
#include "h3/adv/terrain_cost.h"
#include "h3/adv/ownership.h"
#include "h3/adv/town_buy.h"
#include "h3/combat/ai_spell_value.h"
#include "h3/res/gzip.h"
#include "difftest/combat_stand.h"
#include "test.h"

namespace aiturn {

using namespace h3::map;
using h3::game::HeroState;
using h3::game::TownState;
using h3mtest::At;


constexpr ref::Addr kAiPlayers = {0x6929a0, 0};       // g_aiPlayers: type_AI_player[8] (0x98)
constexpr ref::Addr kCombatRetreated = {0x6985f3, 0};   // u8 g_combatRetreated
constexpr ref::Addr kCombatSurrendered = {0x697794, 0}; // u8 g_combatSurrendered
constexpr ref::Addr kReserve = {0x429ad0, 0};         // thiscall type_AI_player::calculateReserve()
constexpr ref::Addr kDemand = {0x428740, 0};          // thiscall type_AI_player::calculateDemand()
constexpr ref::Addr kMarkTown = {0x428580, 0};        // thiscall type_garrison_purchaser::markTown(town*)
constexpr ref::Addr kCheckTowns = {0x4280e0, 0};      // thiscall type_town_threat_checker::checkTowns()
constexpr ref::Addr kCanTakeTown = {0x428410, 0};     // fastcall canTakeTown(hero*, town*) -> bool
constexpr ref::Addr kThreatVtable = {0x63b670, 0};    // type_town_threat_checker
constexpr ref::Addr kGarrisonVtable = {0x63b67c, 0};  // type_garrison_purchaser
constexpr ref::Addr kBuildBuilding = {0x5bf1e0, 0};   // thiscall town::buildBuilding(b, setBuilt, applySpecial)
constexpr ref::Addr kSpecialEffect = {0x5bdce0, 0};   // thiscall town::applySpecialBuildingEffect(hero*)
constexpr ref::Addr kNormalDialog = {0x4f6c00, 0};    // fastcall normalDialog(text, 1, ...10)
constexpr ref::Addr kCheckEndGame = {0x4f3370, 0};    // fastcall checkEndGame(0)
constexpr ref::Addr kConvertObject = {0x4c9650, 0};   // thiscall game::convertObject(cell*)
constexpr ref::Addr kDefLoad = {0x55c9c0, 0};         // fastcall H3LoadedDef::Load(name) (GetSprite)
constexpr ref::Addr kStablesBonus = {0x698ae4, 0};    // i32
constexpr ref::Addr kTerrainStats = {0x6818b0, 0};    // aiExamineMap: double[4]
constexpr ref::Addr kSearchCtor = {0x4b10d0, 0};      // thiscall searchArray::searchArray()
constexpr ref::Addr kSearchInit = {0x4b11c0, 0};      // thiscall searchArray::init()
constexpr ref::Addr kSearchClose = {0x4b1260, 0};     // thiscall searchArray::close()
constexpr ref::Addr kSearchGlobal = {0x6992d4, 0};    // searchArray* g_searchArray
constexpr ref::Addr kPlayerBit = {0x69cd10, 0};       // u8
constexpr uint32_t kKeymasters = 0x4e364;

inline int g_imageEnds = 0, g_imageConverts = 0, g_imageDialogs = 0;
inline void __fastcall ImageEndGame(int) { ++g_imageEnds; }
inline void __fastcall ImageConvert(void*, void*, void*) { ++g_imageConverts; }
inline std::vector<std::string> g_imageDialogTexts;  // the texts of the dialogs ImageDialog took
inline void __fastcall ImageDialog(const char* text, int, int, int, int, int, int, int, int, int, int, int) {
    ++g_imageDialogs;
    g_imageDialogTexts.push_back(text ? text : "(null)");
}

// The exception filter of Guarded: the code and address of what faulted, to stderr.
inline int ReportException(const EXCEPTION_POINTERS* e) {
    std::fprintf(stderr, "  [image fault 0x%08lx at 0x%p]\n", e->ExceptionRecord->ExceptionCode,
                 e->ExceptionRecord->ExceptionAddress);
    std::fflush(stderr);
    return EXCEPTION_EXECUTE_HANDLER;
}

template <class F>
inline bool Guarded(F f) {
    __try {
        f();
        return true;
    } __except (ReportException(GetExceptionInformation())) {
        return false;
    }
}

// A jump to a thunk over the entry of an image function (its screen work), undone on destruction.
class EntryPatch {
public:
    EntryPatch(ref::Addr func, const void* thunk) : EntryPatch(At<uint8_t>(func), thunk) {}
    // A function outside the image (an HD module's; block B0 part 2): its page made writable first.
    EntryPatch(uint8_t* at, const void* thunk) : p_(at) {
        DWORD old = 0;
        VirtualProtect(p_, 5, PAGE_EXECUTE_READWRITE, &old);
        std::memcpy(saved_, p_, 5);
        p_[0] = 0xE9;
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(thunk) - (reinterpret_cast<uintptr_t>(p_) + 5));
        std::memcpy(p_ + 1, &rel, 4);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    ~EntryPatch() {
        std::memcpy(p_, saved_, 5);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    EntryPatch(const EntryPatch&) = delete;
    EntryPatch& operator=(const EntryPatch&) = delete;

private:
    uint8_t* p_;
    uint8_t saved_[5];
};

struct Patches {
    std::vector<std::unique_ptr<nmtest::CallPatch>> all;
    std::vector<std::unique_ptr<EntryPatch>> entries;
    Patches() = default;
    Patches(const Patches&) = delete;
    Patches& operator=(const Patches&) = delete;
    // Undone last first: a function patched twice (a shared entry set plus a test's own) gets its original bytes back,
    // not the first thunk's jump (std::vector destroys front to back).
    ~Patches() {
        while (!entries.empty()) entries.pop_back();
        while (!all.empty()) all.pop_back();
    }
    void Add(ref::Addr func, ref::Addr target, uint32_t from, uint32_t to, const void* thunk) {
        all.push_back(std::make_unique<nmtest::CallPatch>(func, target, from, to, thunk));
    }
    void Entry(ref::Addr func, const void* thunk) { entries.push_back(std::make_unique<EntryPatch>(func, thunk)); }
    void Entry(uint8_t* at, const void* thunk) { entries.push_back(std::make_unique<EntryPatch>(at, thunk)); }
    bool Ok() const {
        for (size_t i = 0; i < all.size(); ++i)
            if (!all[i]->Ok()) {
                std::printf("  patch %zu failed\n", i);
                return false;
            }
        return true;
    }
};

// convertObject's DEF in the image: a stand-in (vtable +4: dispose), so that the image's resource manager is not
// touched (a DEF it loads here breaks a later test's newMap after the font tests).
// Like the resource cache: a DEF the map's templates already hold is shared (its count +0x18 raised), a new name gets
// one stand-in (name +0x04) whose count rises with each request. g_fakeDefMap: the image's NewfullMap.
inline void __fastcall FakeDefDispose(void*, void*) {}
inline const void* g_fakeDefVtable[2] = {nullptr, reinterpret_cast<const void*>(&FakeDefDispose)};
inline std::map<std::string, std::vector<uint32_t>> g_fakeDefs;
inline uint8_t* g_fakeDefMap = nullptr;
inline void* __fastcall FakeDefLoad(const char* name, void*) {
    const std::string key(name, strnlen(name, 12));
    const h3mtest::ImageVec dv = h3mtest::Vec(g_fakeDefMap + 0x20, 4);
    for (size_t i = 0; i < dv.count; ++i) {
        uint8_t* d = const_cast<uint8_t*>(h3mtest::Ptr(dv.At(i, 4)));
        if (d && strnlen(reinterpret_cast<const char*>(d + 4), 12) == key.size() &&
            _strnicmp(reinterpret_cast<const char*>(d + 4), key.c_str(), key.size()) == 0) {
            nmtest::Put32(d + 0x18, uint32_t(h3mtest::I32At(d + 0x18) + 1));
            return d;
        }
    }
    std::vector<uint32_t>& o = g_fakeDefs[key];
    if (o.empty()) {
        o.assign(16, 0);
        o[0] = uint32_t(uintptr_t(g_fakeDefVtable));
        std::memcpy(reinterpret_cast<uint8_t*>(o.data()) + 4, key.data(), key.size());
    }
    ++o[0x18 / 4];
    return o.data();
}

// buildBuilding's checkEndGame and (unless the test runs it, with FakeDefLoad after newMap) convertObject,
// applySpecialBuildingEffect's seven dialogs.
inline void AddBuildPatches(Patches& p, bool patchConvert = true) {
    p.Add(kBuildBuilding, kCheckEndGame, 0, 0x427, reinterpret_cast<const void*>(&ImageEndGame));
    if (patchConvert)
        p.Add(kBuildBuilding, kConvertObject, 0, 0x427, reinterpret_cast<const void*>(&ImageConvert));
    const uint32_t bounds[] = {0, 0xc0, 0x160, 0x220, 0x2d0, 0x380, 0x440, 0x551};
    for (int k = 0; k < 7; ++k)
        p.Add(kSpecialEffect, kNormalDialog, bounds[k], bounds[k + 1], reinterpret_cast<const void*>(&ImageDialog));
}

inline void PutAi(uint8_t* e, const h3::adv::AiPlayerState& a) {
    std::memcpy(e, &a.team, 2);
    std::memcpy(e + 4, &a.magusHutValue, 4);
    std::memcpy(e + 8, a.reservedFunds.data(), 28);
    std::memcpy(e + 0x24, a.resourceSupply.data(), 28);
    std::memcpy(e + 0x40, a.resourceDemand.data(), 28);
    std::memcpy(e + 0x60, a.resourceValue.data(), 56);
}

inline std::string CompareAi(const uint8_t* e, const h3::adv::AiPlayerState& a) {
    if (std::memcmp(e + 8, a.reservedFunds.data(), 28) != 0) return "reserved funds";
    if (std::memcmp(e + 0x24, a.resourceSupply.data(), 28) != 0) return "supply";
    if (std::memcmp(e + 0x40, a.resourceDemand.data(), 28) != 0) return "demand";
    if (std::memcmp(e + 0x60, a.resourceValue.data(), 56) != 0) return "resource values";
    return {};
}

inline uint8_t* ImageTown(uint8_t* g, size_t i) {
    return const_cast<uint8_t*>(h3mtest::Ptr(g + nmtest::nm::kTowns + 4)) + i * h3::game::kTownStateSize;
}

inline int32_t SomeCreature(const std::vector<h3::combat::CreatureStats>& stats, std::mt19937& r) {
    for (;;) {
        const int32_t t = int32_t(r() % 145);
        if (stats[size_t(t)].speed > 0) return t;
    }
}

// The level world of the heroes (Dungeon's academy gives experience).
struct LevelWorld {
    h3::game::HeroWorld hw;
    h3::game::HeroLevelWorld lev;
    std::vector<h3::adv::HeroUnder> under;
    LevelWorld(nmtest::Stand& s, NewMapGame& game, uint8_t* g, const h3::combat::CombatContext& cc) {
        hw = HeroWorldOf(game, false);
        lev.tables = &s.tables;
        lev.constants = &s.levelConsts;
        lev.world = &hw;
        lev.bannedSkills = game.map.scenario.bannedSkills.data();
        lev.maxHeroLevel = game.map.header.U8(0x0b);
        std::memcpy(lev.terrain, At<void>(kTerrainStats), sizeof lev.terrain);
        lev.rng = &game.rng;
        lev.lastSeed = game.lastSeed;
        lev.inSetup = 0;
        const uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);
        for (int p = 0; p < 8; ++p) {
            const uint8_t* pe = nmtest::PlayerAt(g, p);
            lev.localHuman[size_t(p)] = uint8_t(pe[0xe2] && pe[0xe1]);
            std::memcpy(&lev.goldValue[size_t(p)], aiPlayers + 0x98 * p + 0x90, 8);
        }
        under.resize(game.heroes.size());
        for (size_t i = 0; i < under.size(); ++i)
            under[i] = {game.heroes[i].isVisible, game.heroes[i].objectTypeUnder, game.heroes[i].objectBelowFlag};
        lev.schoolValue = [this, &game, &cc](const HeroState& hh, int skill) -> std::optional<int32_t> {
            const std::optional<int32_t> t =
                h3::adv::SpecialSpellTerrain(hh, game.map.map.body, game.map.map.objects, under);
            if (!t) return std::nullopt;
            return h3::combat::SchoolValue(hh, skill, *t, cc);
        };
    }
};

// One round's random state of player p (both sides) and our worlds for it.
struct Round {
    nmtest::Stand& s;
    aitest::ArtifactValueStand& av;
    NewMapGame& game;
    uint8_t* g;
    int p = 0, local = 0;
    std::array<h3::adv::AiPlayerState, 8> ai{};
    h3::adv::GrowthWorld gw;
    h3::adv::AiTurnContext tc;
    std::unique_ptr<LevelWorld> lw;
    h3::adv::OwnershipContext oc;
    h3::adv::TownBuyContext buy;
    std::array<std::array<double, 7>, 8> values{};
    h3::adv::AiCreatureWorld cw;
    int tradesAsked = 0;
    h3::game::HeroLook look{h3::adv::LookInPlay(game, oc, &s.levelConsts)};  // (nothing without HD+.MapRules)

    Round(nmtest::Stand& stand, aitest::ArtifactValueStand& valuations, NewMapGame& gm, uint8_t* image)
        : s(stand), av(valuations), game(gm), g(image) {}
    Round(const Round&) = delete;
    Round& operator=(const Round&) = delete;

    uint8_t* AiEntry() const { return At<uint8_t>(kAiPlayers) + 0x98 * size_t(p); }

    // The random state; false: no player with towns.
    bool Randomize(std::mt19937& r, int& garrisonHeroes) {
        std::vector<int> withTowns;
        for (int q = 0; q < 8; ++q)
            if (game.playerTowns[size_t(q)].count > 0) withTowns.push_back(q);
        if (withTowns.empty()) return false;
        p = withTowns[r() % withTowns.size()];
        PlayerState& ps = game.players[size_t(p)];
        ps.human = 0;
        for (int k = 0; k < 7; ++k) {
            const int scale = k == 6 ? 30000 : 40;
            ps.resources[size_t(k)] = r() % 4 == 0 ? 0 : int32_t(r() % uint32_t(scale));
            ps.income[size_t(k)] = r() % 3 == 0 ? 0 : int32_t(r() % (k == 6 ? 3000u : 4u));
#ifdef H3_HD_STAND
            // SoD_SP's FixResourcesOverflow with H3_HD_RES_BIAS: now and then a resource near 2^31 - 1 (the GOG run's
            // stream unchanged).
            static const bool bias = std::getenv("H3_HD_RES_BIAS") != nullptr;
            if (bias && r() % 4 == 0) ps.resources[size_t(k)] = 0x7fffffff - int32_t(r() % 3000);
#endif
        }
        local = int(r() % 8);
        if (local != p && r() % 2) {
            PlayerState& lp = game.players[size_t(local)];
            for (int k = 0; k < 7; ++k) lp.resources[size_t(k)] = int32_t(r() % (k == 6 ? 50000u : 60u));
        }
        const PlayerTowns& pt = game.playerTowns[size_t(p)];
        std::vector<int32_t> ownHeroes;
        for (int k = 0; k < ps.heroCount && k < 8; ++k)
            if (ps.heroes[size_t(k)] >= 0) ownHeroes.push_back(ps.heroes[size_t(k)]);
        for (int i = 0; i < pt.count; ++i) {
            const int32_t ti = pt.towns[size_t(i)];
            if (ti < 0 || size_t(ti) >= game.towns.size()) continue;
            TownState& t = game.towns[size_t(ti)];
            for (int16_t& n : t.recruits) n = int16_t(r() % 3 == 0 ? 0 : r() % 25);
            t.builtThisTurn = r() % 6 == 0 ? 1 : 0;
            if (r() % 3 == 0) t.built &= ~h3::game::BuildingBit(14);
            if (r() % 2 && t.type < h3::game::kTownTypeCount) t.buildable |= h3::game::BuildingBit(14);
            t.builtIncluded = t.built;
            for (int b = 0; b < h3::game::kBuildingCount; ++b)
                if (t.built & h3::game::BuildingBit(b))
                    t.builtIncluded |= s.townConsts.included[t.type * h3::game::kBuildingCount + b];
            if (t.garrisonHero < 0 && !ownHeroes.empty() && r() % 4 == 0) {
                const int32_t hid = ownHeroes[r() % ownHeroes.size()];
                HeroState& h = game.heroes[size_t(hid)];
                bool used = false;
                for (const TownState& o : game.towns) used |= o.garrisonHero == hid || o.visitingHero == hid;
                if (!used) {
                    // Off the map on both sides first (type_obscuring_object::restoreCell), as a hero in a garrison is.
                    if (h.isVisible) {
                        constexpr ref::Addr kRestoreCell = {0x4d7950, 0};
                        ref::CallThis<void>(kRestoreCell, static_cast<void*>(nmtest::HeroAt(g, hid)));
                        h.isVisible = 0;
                        MapBody& b = game.map.map.body;
                        const int32_t mx = int32_t(int16_t(uint16_t(h.mixedPosition << 6))) >> 6;
                        const int32_t my = int32_t(int16_t(uint16_t((h.mixedPosition >> 16) << 6))) >> 6;
                        const int32_t mz = int32_t(int16_t(uint16_t((h.mixedPosition >> 16) << 2))) >> 12;
                        const int64_t ci = (int64_t(mz) * b.size + my) * b.size + mx;
                        if (ci >= 0 && ci < int64_t(b.cells.size())) {
                            MapCell& c = b.cells[size_t(ci)];
                            c.objectType = h.objectTypeUnder;
                            c.flags = uint16_t((c.flags & 0xefff) | (h.objectBelowFlag & 1) << 12);
                            c.setup = h.objectBelowSetup;
                            if (h.objectTypeUnder == 0x62 && h.objectBelowFlag && h.objectBelowSetup < game.towns.size()) {
                                game.towns[h.objectBelowSetup].visitingHero = -1;
                                nmtest::WriteTown(g, h.objectBelowSetup, game.towns[h.objectBelowSetup]);
                            }
                        }
                    }
                    t.garrisonHero = hid;
                    h.x = t.x;
                    h.y = t.y;
                    h.z = t.z;
                    nmtest::WriteHero(nmtest::HeroAt(g, hid), h);
                }
            }
            garrisonHeroes += t.garrisonHero >= 0;
            if (t.garrisonHero < 0)
                for (int k = 0; k < 7; ++k) {
                    t.garrisonTypes[k] = r() % 2 ? -1 : SomeCreature(av.stats, r);
                    t.garrisonCounts[k] = t.garrisonTypes[k] == -1 ? 0 : int32_t(1 + r() % 50);
                }
            nmtest::WriteTown(g, size_t(ti), t);
        }
        // The players' resources, the player's income and human flag (WritePlayers would empty the shipyards).
        for (int q = 0; q < 8; ++q)
            for (int k = 0; k < 7; ++k)
                nmtest::Put32(nmtest::PlayerAt(g, q) + 0x9c + 4 * k, uint32_t(game.players[size_t(q)].resources[size_t(k)]));
        for (int k = 0; k < 7; ++k) std::memcpy(nmtest::PlayerAt(g, p) + 0x108 + 4 * k, &ps.income[size_t(k)], 4);
        nmtest::PlayerAt(g, p)[0xe2] = 0;
        *At<int32_t>(nmtest::nm::kCurrentPlayer) = local;
        *At<uint32_t>(nmtest::nm::kActivePlayer) = uint32_t(uintptr_t(nmtest::PlayerAt(g, local)));
        *At<uint8_t>(nmtest::nm::kReplaying) = 0;
        game.newMapFlag = false;
        *At<uint8_t>(nmtest::nm::kNewMapFlag) = 0;
        return true;
    }

    // For the building purchases (after Randomize): rich resources, a part of the towns' buildings taken away, every
    // building of the type allowed, threat marks, now and then the upgraded-town victory on a town, the day (mostly
    // 5..7: the castle upgrades' and dwellings' growth), now and then a poor local player.
    void RandomBuildings(std::mt19937& r) {
        PlayerState& ps = game.players[size_t(p)];
        for (int k = 0; k < 7; ++k) {
            ps.resources[size_t(k)] = r() % 6 == 0 ? int32_t(r() % 10) : int32_t(r() % (k == 6 ? 60000u : 80u));
            nmtest::Put32(nmtest::PlayerAt(g, p) + 0x9c + 4 * k, uint32_t(ps.resources[size_t(k)]));
        }
        const PlayerTowns& pt = game.playerTowns[size_t(p)];
        for (int i = 0; i < pt.count; ++i) {
            const int32_t ti = pt.towns[size_t(i)];
            if (ti < 0 || size_t(ti) >= game.towns.size()) continue;
            TownState& t = game.towns[size_t(ti)];
            if (t.type >= h3::game::kTownTypeCount) continue;
            if (r() % 2) t.built &= ~((uint64_t(r()) << 32 | r()) & ~h3::game::BuildingBit(10));
            // One town in twelve without its village hall (a map town whose built set leaves it out: valueOfHall's
            // building 10).
            const bool noHall = r() % 12 == 0;
            if (noHall) {
                t.built &= ~h3::game::BuildingBit(10);
                for (int b = 0; b < h3::game::kBuildingCount; ++b)  // and every building that includes it
                    if (s.townConsts.included[t.type * h3::game::kBuildingCount + b] & h3::game::BuildingBit(10))
                        t.built &= ~h3::game::BuildingBit(b);
            }
            if (r() % 2) t.buildable = s.townConsts.allowed[t.type];
            if (noHall) t.buildable |= h3::game::BuildingBit(10);
            t.builtIncluded = t.built;
            for (int b = 0; b < h3::game::kBuildingCount; ++b)
                if (t.built & h3::game::BuildingBit(b))
                    t.builtIncluded |= s.townConsts.included[t.type * h3::game::kBuildingCount + b];
            t.unk03 = uint8_t(r() % 4 == 0 ? 1 + r() % 2 : 0);
            nmtest::WriteTown(g, size_t(ti), t);
            if (r() % 8 == 0) {  // the upgraded-town victory here
                const uint8_t type = 3, hall = uint8_t(r() % 3), fort = uint8_t(r() % 3);
                const int32_t xyz[3] = {t.x, t.y, t.z};
                uint8_t* hdr = g + h3mtest::a::kMapInfo;
                auto set = [&](size_t off, const void* v, size_t len) {
                    std::memcpy(game.map.header.raw.data() + off, v, len);
                    std::memcpy(hdr + off, v, len);
                };
                set(0x30, &type, 1);
                set(0x48, &xyz[0], 4);
                set(0x4c, &xyz[1], 4);
                set(0x50, &xyz[2], 4);
                set(0x54, &hall, 1);
                set(0x55, &fort, 1);
            }
        }
        game.date.day = uint16_t(r() % 3 ? 5 + r() % 3 : 1 + r() % 4);
        std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
        if (local != p && r() % 2) {  // a poor local player (canBuy; buildMarkets' recursion)
            PlayerState& lp = game.players[size_t(local)];
            for (int k = 0; k < 7; ++k) {
                lp.resources[size_t(k)] = 0;
                nmtest::Put32(nmtest::PlayerAt(g, local) + 0x9c + 4 * k, 0);
            }
        }
    }

    // The AI's bookkeeping on both sides (Diff_AiPlayerReserveDemand checks it) and our worlds. "" or a failure.
    std::string Prepare(std::mt19937& r) {
        // Every entry whole on both sides (resetMagusHutValue reads the local player's team; town::buyBuilding of
        // another computer player's town trades with that player's reserve, supply and demand): the image's entries
        // otherwise keep what earlier rounds and tests left there.
        for (int k = 0; k < 8; ++k) {
            ai[size_t(k)].team = int16_t(k);
            PutAi(At<uint8_t>(kAiPlayers) + 0x98 * size_t(k), ai[size_t(k)]);
        }
        PutAi(AiEntry(), ai[size_t(p)]);
        gw.creatures = &s.db.creatures;
        gw.townConstants = &s.townConsts;
        gw.tables = &s.tables;
        gw.game = h3::model::GameOf(game);
        gw.body = &game.map.map.body;
        tc.ai = &ai;
        tc.world.game = &game;
        tc.world.townConstants = &s.townConsts;
        tc.world.costs = &s.db.buildingCosts;
        tc.world.creatures = &s.db.creatures;
        tc.world.growth = &gw;
        tc.localPlayer = local;
        if (!h3::adv::CalculateReserve(ai[size_t(p)], tc.world) || !h3::adv::CalculateDemand(ai[size_t(p)], tc.world))
            return "-reserve or demand not reproduced";
        if (!Guarded([&] {
                ref::CallThis<void>(kReserve, static_cast<void*>(AiEntry()));
                ref::CallThis<void>(kDemand, static_cast<void*>(AiEntry()));
            }))
            return "the image's reserve faulted";
        if (r() % 2)  // a smaller reserve: more to trade
            for (int k = 0; k < 7; ++k) ai[size_t(p)].reservedFunds[size_t(k)] /= int32_t(1 + r() % 4);
        PutAi(AiEntry(), ai[size_t(p)]);
        // The other players' resource values (an allied hero's artifacts are valued with its owner's: the meeting's
        // aiSwapArtifacts) are the current player's on both sides; the image's entries kept earlier rounds' values.
        for (int k = 0; k < 8; ++k) {
            if (k == p) continue;
            ai[size_t(k)].resourceValue = ai[size_t(p)].resourceValue;
            std::memcpy(At<uint8_t>(kAiPlayers) + 0x98 * size_t(k) + 0x60, ai[size_t(k)].resourceValue.data(), 56);
        }

        av.Read(g);
        av.w.heroes = &game.heroes;
        const h3::combat::CombatContext& cc = av.w.c;
        lw = std::make_unique<LevelWorld>(s, game, g, cc);
        oc.tables = &s.tables;
        oc.townConstants = &s.townConsts;
        oc.localPlayer = local;
        oc.activePlayer = true;
        oc.checkEndGame = [] { return 0; };
        buy.own = &oc;
        buy.costs = &s.db.buildingCosts;
        buy.combat = &cc;
        buy.level = &lw->lev;
        buy.stablesBonus = *At<int32_t>(kStablesBonus);
        buy.tradeResources = [this](int32_t owner, const int32_t cost[7]) {
            return h3::adv::TradeResources(tc, owner, cost, 1);
        };
        tc.buy = &buy;
        cw.c = &cc;
        cw.towns = &av.towns;
        cw.movement = cc.tables->movement;
        cw.mapKind = game.mapKind;
        cw.resourceValues = &values;
        cw.tradeResources = [this](int32_t player, const int32_t cost[7], int32_t number) {
            ++tradesAsked;
            return h3::adv::TradeResources(tc, player, cost, number);
        };
        for (int k = 0; k < 8; ++k) values[size_t(k)] = game.players[size_t(k)].aiResourceValue;
        return {};
    }

    // After a step: the end-game calls, g_aiPlayers, the player's AI block and the whole game. "" when equal.
    std::string Compare(nmtest::MapRun& run, int imageEnds) {
        std::string d;
        if (imageEnds != oc.checkEndGameCalls)
            d = "checkEndGame (the image " + std::to_string(imageEnds) + ", ours " + std::to_string(oc.checkEndGameCalls) + ")";
        oc.checkEndGameCalls = 0;
        for (int k = 0; k < 8 && d.empty(); ++k) {
            d = CompareAi(At<uint8_t>(kAiPlayers) + 0x98 * size_t(k), ai[size_t(k)]);
            if (!d.empty()) d = "g_aiPlayers[" + std::to_string(k) + "]: " + d;
        }
        const uint8_t* pe = nmtest::PlayerAt(g, p);
        const PlayerState& ps = game.players[size_t(p)];
        if (d.empty() && std::memcmp(pe + 0x128, ps.aiResourceValue.data(), 56) != 0) d = "player's resource values";
        if (d.empty() && std::memcmp(pe + 0x160, &ps.aiAverageResourceValue, 4) != 0) d = "player's average value";
        if (d.empty()) d = run.Compare(false);
        return d;
    }

    void Seed(std::mt19937& r) {
        const uint32_t seed = uint32_t(r());
        ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
        game.rng.Seed(seed);
    }
};

// The loop over the test maps after newMap with the local flags cleared: step(run, r) returns "" (on), "-..." (stop
// this map silently: our state is partly changed) or a failure.
// The sample's first map (h3mtest::MapFiles' offset) for the next ForEachMap loops; 0 the usual eighth.
inline size_t& MapSampleOffset() {
    static size_t offset = 0;
    return offset;
}
// Another eighth of the maps appended to the sample for the next ForEachMap loops (h3mtest::MapFiles' extra; 0 none).
inline size_t& MapSampleExtra() {
    static size_t extra = 0;
    return extra;
}
// Maps held in memory (inflated .h3m streams, e.g. the random map generator's: AI-13, AI-19) for the next ForEachMap
// loops instead of the test maps; empty: the test maps.
struct MemoryMap {
    std::string name;
    std::vector<uint8_t> bytes;
    // The lobby's chosen heroes for newMap on both sides (MapRun::SetChosen); unset: the stand's own draw.
    std::optional<std::array<int32_t, 8>> chosen;
};
inline std::vector<MemoryMap>& MapSampleMemory() {
    static std::vector<MemoryMap> maps;
    return maps;
}
// ForEachMap compares the count of HD+'s random numbers at each map's end: for the whole games (E2eGames), whose maps end
// at the first step ours refuses. The visits' tests go on after a refused battle and compare after each visit instead.
inline bool& SecondStreamByMap() {
    static bool on = false;
    return on;
}
template <class Step>
inline void ForEachMap(nmtest::Stand& s, nmtest::Session& session, NewMapGame& game, uint32_t seed, int& bad, int& maps0,
                std::map<std::string, int>& skipped, Step step) {
    const std::vector<MemoryMap>& memory = MapSampleMemory();
    const std::vector<std::filesystem::path> maps = memory.empty()
                                                        ? h3mtest::MapFiles(test::OriginalDir(), MapSampleOffset(), MapSampleExtra())
                                                        : std::vector<std::filesystem::path>(memory.size());
    uint8_t* g = s.ls->g;
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        if (!test::InPart(mi)) continue;  // a split test (test::PartSpec): this part's maps only
        h3::res::GzReader gz;
        if (memory.empty() && !gz.Open(maps[mi].string())) continue;
        const std::vector<uint8_t>& mapBytes = memory.empty() ? gz.Data() : memory[mi].bytes;
        const std::string name = memory.empty() ? maps[mi].filename().string() : memory[mi].name;
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        if (std::getenv("H3_MAP_TRACE")) std::printf("[map %zu] %s\n", mi, name.c_str());
        // Diagnostics: run only maps from..to by index (the seeds stay per index), to bisect state carried between maps.
        if (const char* from = std::getenv("H3_NEWMAP_FROM"); from && mi < size_t(std::atoi(from))) continue;
        if (const char* to = std::getenv("H3_NEWMAP_TO"); to && mi > size_t(std::atoi(to))) break;
        if (const char* list = std::getenv("H3_NEWMAP_LIST")) {  // comma-separated indices or ranges a-b
            bool listed = false;
            for (const char* q = list; *q;) {
                const size_t a = size_t(std::atoi(q));
                while (*q && *q != ',' && *q != '-') ++q;
                const size_t b = *q == '-' ? size_t(std::atoi(++q)) : a;
                if (mi >= a && mi <= b) listed = true;
                while (*q && *q != ',') ++q;
                if (*q == ',') ++q;
            }
            if (!listed) continue;
        }
        nmtest::MapRun run(s, session, game, mi, name, mapBytes);
        if (!memory.empty() && memory[mi].chosen) run.SetChosen(*memory[mi].chosen);
        if (run.Run() != nmtest::MapRun::kRan) {
            ++skipped["newMap not run"];
            continue;
        }
        if (!run.Compare(true).empty()) {
            ++skipped["newMap differs"];
            continue;
        }
        ++maps0;
        // No local human: the image's level-up and limit windows stay closed.
        std::array<uint8_t, 8> savedLocal{};
        for (int p = 0; p < 8; ++p) {
            savedLocal[size_t(p)] = nmtest::PlayerAt(g, p)[0xe1];
            nmtest::PlayerAt(g, p)[0xe1] = 0;
        }
        // A fresh game's battle results (zero at the exe's start): hero::deallocate after an AI quick combat reads
        // g_combatRetreated / g_combatSurrendered as the last battle left them, which would be an earlier test's.
        *At<uint8_t>(kCombatRetreated) = 0;
        *At<uint8_t>(kCombatSurrendered) = 0;
        std::mt19937 r(uint32_t(mi * 4111 + seed));
        if (std::getenv("H3_MAP_TRACE")) std::fprintf(stderr, "[map] %s\n", name.c_str());
        // HD+'s own random numbers (the HD stand): a start of each map's, and as many drawn on both sides at its end
        // (SecondStreamByMap). A game broken off at a step ours refuses is not compared (a refused battle has seeded
        // ours, the image not).
        combat_stand::SecondStream& second = combat_stand::TheSecondStream();
        if (second.seed) second.seed(uint32_t(mi));
        std::string where = step(run, r);
        if (SecondStreamByMap() && where.empty() && second.same && !second.same())
            where = "HD+'s random numbers: another count drawn";
        if (!where.empty() && second.seed) second.seed(uint32_t(mi));
        for (int p = 0; p < 8; ++p) nmtest::PlayerAt(g, p)[0xe1] = savedLocal[size_t(p)];
        if (!where.empty() && where[0] == '-') ++skipped[where.substr(1)];
        if (!where.empty() && where[0] != '-' && bad++ < 10) test::Fail(__FILE__, __LINE__, name + ": " + where);
    }
}


constexpr ref::Addr kVisibilityValues = {0x6925fc, 0};  // g_aiEventVisibilityValues: i32[232]

// g_aiEventVisibilityValues as the game's startup leaves it (the stand does not run the static initializers).
inline void SetVisibilityValues() {
    static const int32_t pairs[] = {2,   1,   4,   100, 5,  200, 6,   400, 8,   100, 10,  500, 11,  1,   12,  10,
                                    13,  1000, 14, 1,   15, 1,   16,  10,  17,  10,  20,  10,  22,  1,   23,  100,
                                    24,  10,  25,  10,  28, 1,   29,  5,   30,  1,   31,  1,   32,  100, 35,  1,
                                    36,  1000, 37, 200, 38, 1,   39,  1,   41,  400, 42,  10,  43,  50,  45,  100,
                                    47,  50,  48,  10,  49, 10,  51,  100, 52,  1,   53,  20,  55,  10,  56,  1,
                                    57,  10,  58,  100, 60, 100, 61,  100, 62,  200, 63,  10,  64,  1,   78,  10,
                                    79,  10,  81,  20,  82, 10,  83,  10,  84,  10,  85,  10,  86,  10,  88,  10,
                                    89,  10,  90,  10,  93, 10,  94,  10,  96,  1,   98,  200, 100, 50,  101, 20,
                                    102, 100, 104, 50,  105, 1,  106, 1,   107, 50,  108, 10,  109, 10,  110, 1,
                                    111, 50,  112, 10,  113, 50};
    int32_t* v = At<int32_t>(kVisibilityValues);
    std::fill(v, v + 232, 0);
    for (size_t i = 0; i + 1 < std::size(pairs); i += 2) v[pairs[i]] = pairs[i + 1];
}

// aiValueOfEvent's world (AiEventWorld) and the AI search's (SearchAi) for a round: what the game does not model is
// read from the image (the players' puzzle guesses and visit flags, the magus hut values, the quests' run-time
// fields, the keymasters, the obelisks, the victory and loss conditions, the attack bonuses); Sync() copies what the
// game models (the players' heroes, towns, resources and AI resource values) into the worlds' copies.
struct EventStand {
    h3::adv::AiEventWorld w;
    h3::combat::AiCombatWorld cw;
    h3::adv::GrowthWorld gw;
    std::vector<h3::adv::QuestState> questStates;
    h3::adv::SearchAi ai;
    NewMapGame* game = nullptr;
    aitest::ArtifactValueStand* av = nullptr;

    // After Round::Prepare (av read, the level world built). current: g_currentPlayer's number.
    void Build(nmtest::Stand& s, aitest::ArtifactValueStand& valuations, NewMapGame& gm, uint8_t* g, Round& rd,
               int32_t current) {
        game = &gm;
        av = &valuations;
        MapBody& body = gm.map.map.body;
        MapObjects& objects = gm.map.map.objects;
        av->w.magicTerrain = [&body, &objects, &gm](const HeroState& hh) {
            std::vector<h3::adv::HeroUnder> under(gm.heroes.size());
            for (size_t i = 0; i < under.size(); ++i)
                under[i] = {gm.heroes[i].isVisible, gm.heroes[i].objectTypeUnder, gm.heroes[i].objectBelowFlag};
            return h3::adv::SpecialSpellTerrain(hh, body, objects, under);
        };
        questStates.assign(objects.quests.size(), h3::adv::QuestState{});
        {
            const uint8_t* fm = g + h3mtest::o::kFullMap;
            const uint32_t* quests = reinterpret_cast<const uint32_t*>(uintptr_t(h3mtest::I32At(fm + 0xB4)));
            const size_t count = size_t(h3mtest::I32At(fm + 0xB8) - h3mtest::I32At(fm + 0xB4)) / 4;
            for (size_t i = 0; i < objects.quests.size() && i < count && quests; ++i) {
                uint8_t* q = reinterpret_cast<uint8_t*>(uintptr_t(quests[i]));
                // The three bytes after type_quest's seer-hut byte (+0x05..+0x07: the constructor and type_quest::load
                // write only the byte) are operator new's heap garbage; SoD_SP's Development progress dialog
                // (handler 0x100107e0) tests the whole dword +0x04 for the column. Ours takes them as zero: the
                // image's are zeroed here.
                if (q) std::memset(q + 5, 0, 3);
                if (objects.quests[i].type == 3) questStates[i].defeatedBy = h3mtest::U32At(q + 0x48);
                if (objects.quests[i].type == 4) questStates[i].killer = h3mtest::I32At(q + 0x4c);
            }
        }
        const uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);
        w.body = &body;
        w.objects = &objects;
        w.lists = &gm.lists;
        w.header = &gm.map.header;
        w.mapWidth = gm.map.scenario.mapWidth;
        w.mapHeight = gm.map.scenario.mapHeight;
        w.heroes = &gm.heroes;
        w.towns = &gm.towns;
        for (int p = 0; p < 8; ++p) {
            const uint8_t* pe = nmtest::PlayerAt(g, p);
            h3::adv::AiEventWorld::Player& wp = w.players[size_t(p)];
            std::memcpy(&wp.puzzleGuess, pe + 0x39, 4);
            std::memcpy(&wp.gardenFlags, pe + 0xb8, 4);
            std::memcpy(&wp.springFlags, pe + 0xbc, 4);
            std::memcpy(&wp.deadGuyFlags, pe + 0xc0, 4);
            std::memcpy(&wp.leanToFlags, pe + 0xc4, 4);
            // The shared model holds the same (VisitState), as play::AiTurn's worlds read them from it.
            h3::adv::VisitState::Player& vp = gm.visits.players[size_t(p)];
            vp.puzzleGuess = wp.puzzleGuess;
            vp.gardens = wp.gardenFlags;
            vp.springs = wp.springFlags;
            vp.corpses = wp.deadGuyFlags;
            vp.leanTos = wp.leanToFlags;
            vp.extraPieces = int8_t(pe[0x38]);
            std::memcpy(&wp.turnValueOfAvgArtifact, pe + 0x164, 4);
            // The AI block of the players whose demand the round did not calculate: the image's.
            std::memcpy(gm.players[size_t(p)].aiResourceValue.data(), pe + 0x128, 56);
            std::memcpy(&gm.players[size_t(p)].aiAverageResourceValue, pe + 0x160, 4);
            std::memcpy(&w.magusHutValue[size_t(p)], aiPlayers + 0x98 * p + 4, 4);
            w.teams[size_t(p)] = int8_t(g[0x1f879 + p]);
            w.keymasters[size_t(p)] = g[kKeymasters + p];
        }
        for (int k = 0; k < 48; ++k) w.obeliskVisits[size_t(k)] = int8_t(g[0x4e3e9 + k]);
        std::memcpy(gm.visits.obelisks.data(), g + 0x4e3e9, 48);
        w.obeliskCount = int8_t(g[0x4e3e8]);
        w.grailPresent = gm.grail.present;
        w.grailX = gm.grail.x;
        w.grailY = gm.grail.y;
        w.grailZ = gm.grail.z;
        w.day = gm.date.day;
        w.date = {gm.date.day, gm.date.week, gm.date.month};
        w.questStates = &questStates;
        w.creatureInfos = &s.db.creatures;
        w.stablesBonus = s.tables.movement->bonus[4];
        w.difficulty = gm.difficulty;
        w.mapKind = gm.mapKind;
        w.inCampaign = uint8_t(gm.campaign);
        w.bigCampaignIndex = gm.bigCampaignIndex;
        w.localPlayer = rd.local;
        w.currentPlayer = current;
        w.playerBit = uint8_t(1u << current);
        w.artifacts = &av->w;
        cw.victoryType = int8_t(g[0x1f89c]);
        cw.victoryForComputer = int8_t(g[0x1f89e]);
        cw.victoryHeroId = h3mtest::I32At(g + 0x1f8d0);
        cw.lossType = int8_t(g[0x1f8e8]);
        cw.lossHeroId = h3mtest::I32At(g + 0x1f904);
        for (int p = 0; p < 8; ++p) {
            cw.teams[size_t(p)] = int8_t(g[0x1f879 + p]);
            cw.isHuman[size_t(p)] = nmtest::PlayerAt(g, p)[0xe2];
        }
        cw.localPlayer = rd.local;
        cw.difficulty = gm.difficulty;
        cw.heroGoldCost = *At<int32_t>(ref::Addr{0x67814c, 0});
        cw.levels = &s.levelConsts;
        cw.towns = av->w.towns;
        cw.attackComputerBonus = *At<float>(ref::Addr{0x6604f8, 0});
        cw.attackHumanBonus = *At<float>(ref::Addr{0x6604fc, 0});
        w.combat = &cw;
        w.levels = &s.levelConsts;
        w.level = &rd.lw->lev;
        gw.creatures = &s.db.creatures;
        gw.townConstants = &s.townConsts;
        gw.tables = &s.tables;
        gw.game = h3::model::GameOf(gm);
        gw.body = &body;
        w.growth = &gw;
        // The AI search's valuations: our ports.
        ai.valueOfEvent = [this](const HeroState& hh, uint32_t pos) -> std::optional<int32_t> {
            int32_t cost = 0;
            return h3::adv::AiValueOfEvent(hh, pos, cost, w);
        };
        ai.valueOfArtifact = [this](int32_t art, int32_t player) {
            return h3::adv::AiValueOfArtifactForPlayer({art, -1}, player, av->w);
        };
        ai.playerId = rd.local;
        ai.date = w.date;
        ai.questGuards = &objects.questGuards;
        ai.quests = &objects.quests;
        ai.questStates = &questStates;
        ai.costs = &s.db.buildingCosts;
        ai.townConstants = &s.townConsts;
        ai.inTutorial = uint8_t(gm.tutorial);
        Sync();
    }

    // The players' modelled fields into the copies of aiValueOfEvent, the search and aiGetValueOfArtifact.
    void Sync() {
        for (int p = 0; p < 8; ++p) {
            const PlayerState& ps = game->players[size_t(p)];
            h3::adv::AiEventWorld::Player& wp = w.players[size_t(p)];
            wp.heroCount = ps.heroCount;
            wp.heroes = ps.heroes;
            wp.townCount = game->playerTowns[size_t(p)].count;
            for (int k = 0; k < 48; ++k) wp.towns[size_t(k)] = game->playerTowns[size_t(p)].towns[size_t(k)];
            wp.resources = ps.resources;
            wp.resourceValue = ps.aiResourceValue;
            wp.averageResourceValue = ps.aiAverageResourceValue;
            h3::adv::AiPlayer& ap = ai.players[size_t(p)];
            ap.resources = ps.resources;
            ap.resourceValue = ps.aiResourceValue;
            ap.shipyards = ps.shipyards;
            av->w.players[size_t(p)].heroCount = ps.heroCount;
            av->w.players[size_t(p)].heroes = ps.heroes;
        }
    }
};

// g_oneUseEvents (0x693718, ENG 0x693768) as the startup leaves it: the type_AI_initializer marks the indices 0..36 (one
// per entry of its list of one-use object types), not the types.
constexpr ref::Addr kOneUseEvents = {0x693768, 0};
inline std::array<uint8_t, 232> OneUseEvents() {
    std::array<uint8_t, 232> a{};
    for (int i = 0; i < 37; ++i) a[size_t(i)] = 1;
    return a;
}

constexpr ref::Addr kFindAll = {0x42edd0, 0};      // fastcall findAllDestinations(hero, search; vector*, max, hiring,
                                                   // allowSpells, explore) -> long
constexpr ref::Addr kMarkDest = {0x42f570, 0};     // fastcall markDestinations
constexpr ref::Addr kAnimate = {0x402b90, 0};      // thiscall advWindow::animateBottomView(int)
constexpr ref::Addr kCheckDoMain = {0x5247c0, 0};  // fastcall checkDoMain(int, int)

inline int g_animations = 0, g_mainChecks = 0;
inline void __fastcall NoAnimate(void*, void*, int) { ++g_animations; }
inline void __fastcall NoMain(int, int) { ++g_mainChecks; }

inline void AddWindowPatches(Patches& p) {
    p.Add(kFindAll, kAnimate, 0, 0x79b, reinterpret_cast<const void*>(&NoAnimate));
    p.Add(kFindAll, kCheckDoMain, 0, 0x79b, reinterpret_cast<const void*>(&NoMain));
    // A CallPatch takes the first call in its range: markDestinations calls it at +0xd9 and +0x2fd.
    p.Add(kMarkDest, kAnimate, 0, 0x100, reinterpret_cast<const void*>(&NoAnimate));
    p.Add(kMarkDest, kAnimate, 0x100, 0x40e, reinterpret_cast<const void*>(&NoAnimate));
}

// What the turn tests set besides the round: the one-use events, the visibility values, the current player.
struct Globals {
    std::vector<uint8_t> savedAi, savedOneUse;
    std::vector<int32_t> savedVisibility;
    nmtest::Saved<uint8_t> bit{kPlayerBit};
    nmtest::Saved<uint32_t> active{nmtest::nm::kActivePlayer};
    std::array<uint8_t, 232> oneUse = OneUseEvents();
    Globals() {
        uint8_t* ai = At<uint8_t>(kAiPlayers);
        savedAi.assign(ai, ai + 8 * 0x98);
        uint8_t* ou = At<uint8_t>(kOneUseEvents);
        savedOneUse.assign(ou, ou + 232);
        std::memcpy(ou, oneUse.data(), 232);
        int32_t* v = At<int32_t>(kVisibilityValues);
        savedVisibility.assign(v, v + 232);
        SetVisibilityValues();
    }
    ~Globals() {
        std::memcpy(At<uint8_t>(kAiPlayers), savedAi.data(), savedAi.size());
        std::memcpy(At<uint8_t>(kOneUseEvents), savedOneUse.data(), savedOneUse.size());
        std::copy(savedVisibility.begin(), savedVisibility.end(), At<int32_t>(kVisibilityValues));
    }
};

// g_currentPlayer on the image's side.
inline void SetCurrent(uint8_t* g, int32_t current) {
    *At<uint32_t>(nmtest::nm::kActivePlayer) = uint32_t(uintptr_t(nmtest::PlayerAt(g, current)));
    *At<uint8_t>(kPlayerBit) = uint8_t(1u << current);
}

constexpr ref::Addr kObscure = {0x4d7840, 0};  // thiscall type_obscuring_object::obscureCell(type, id)
constexpr ref::Addr kRestore = {0x4d7950, 0};  // thiscall type_obscuring_object::restoreCell()

// The heroes visiting the player's towns step out onto a free neighbouring cell now and then (on both sides: restoreCell,
// the position, obscureCell), so that the towns can hire. false: not reproduced on our side.
inline bool StepOutOfTowns(NewMapGame& game, uint8_t* g, int32_t player, const nmtest::Stand& s, nmtest::MapRun& run,
                    std::mt19937& r) {
    const h3::game::HeroWorld hw = HeroWorldOf(game, false);
    std::array<uint8_t, 8> keymasters{};
    h3::adv::SearchWorld sw = h3::adv::PlaySearchWorld(game, *run.ctx.objectTypes, s.tables, hw, keymasters, 1, 0);
    const MapBody& b = game.map.map.body;
    for (size_t i = 0; i < game.towns.size(); ++i) {
        const TownState& t = game.towns[i];
        if (t.owner != player || t.visitingHero < 0 || size_t(t.visitingHero) >= game.heroes.size() || r() % 4 == 0)
            continue;
        const int id = t.visitingHero;
        HeroState& h = game.heroes[size_t(id)];
        for (const h3::adv::Direction d : h3::adv::kDirections) {
            const int32_t x = h.x + d.dx, y = h.y + d.dy;
            if (x < 0 || y < 0 || x >= b.size || y >= b.size) continue;
            const MapCell& c = b.cells[size_t((int64_t(h.z) * b.size + y) * b.size + x)];
            if (c.objectType != 0 || (c.flags & 0x1000) || c.terrain >= 8) continue;
            if (h3::adv::RestoreCell(h, sw) != 0) return false;
            h.x = int16_t(x);
            h.y = int16_t(y);
            if (h3::adv::ObscureCell(h, sw) != 0) return false;
            uint8_t* he = nmtest::HeroAt(g, id);
            ref::CallThis<void>(kRestore, static_cast<void*>(he));
            std::memcpy(he, &h.x, 2);
            std::memcpy(he + 2, &h.y, 2);
            ref::CallThis<void>(kObscure, static_cast<void*>(he), 0x22, id);
            break;
        }
    }
    return true;
}

struct World {
    EventStand es;
    h3::game::HeroWorld hw;
    h3::adv::SearchWorld sw;
    h3::adv::DestinationWorld dw;
};

// Everything the valuation worlds copied from the game, again (the steps before hiring buy creatures and buildings,
// trade and recalculate the AI's resource values): the players' fields (EventStand::Sync), the towns' types, buildings
// and garrisons of aiGetValueOfArtifact's world and the luck and morale world, g_aiPlayers' resource values (the
// artifact values, the swapper's and purchaser's costs, getSkillValue's gold value) and their magus hut values.
inline void RefreshCopies(Round& rd, EventStand& es) {
    es.Sync();
    aitest::ArtifactValueStand& av = rd.av;
    for (size_t i = 0; i < rd.game.towns.size() && i < av.towns.towns.size(); ++i) {
        const TownState& t = rd.game.towns[i];
        h3::combat::TownBuildings& b = av.towns.towns[i];
        b.type = t.type;
        std::memcpy(b.built, &t.built, 8);
        std::memcpy(b.built2, &t.builtIncluded, 8);
        if (i < av.w.places.size()) {
            h3::adv::AiTownPlace& q = av.w.places[i];
            q.garrisonHero = t.garrisonHero;
            for (int k = 0; k < 7; ++k) {
                q.types[size_t(k)] = t.garrisonTypes[k];
                q.counts[size_t(k)] = t.garrisonCounts[k];
            }
        }
    }
    for (int p = 0; p < 8; ++p) {
        av.towns.players[size_t(p)].townsCount = rd.game.playerTowns[size_t(p)].count;
        for (int k = 0; k < 48; ++k) av.towns.players[size_t(p)].towns[k] = rd.game.playerTowns[size_t(p)].towns[size_t(k)];
        av.w.resourceValue[size_t(p)] = rd.ai[size_t(p)].resourceValue;
        es.w.magusHutValue[size_t(p)] = rd.ai[size_t(p)].magusHutValue;
        rd.values[size_t(p)] = rd.game.players[size_t(p)].aiResourceValue;
        rd.lw->lev.goldValue[size_t(p)] = rd.ai[size_t(p)].resourceValue[6];
    }
}

// A boat game::getNewBoatId appends (hero::canSummonBoat in a type-4 search) keeps the caller's stack garbage in the
// fields the type_obscuring_object constructor leaves: ours take the image's for the boats appended since `before`.
inline void AdoptNewBoats(NewMapGame& game, const uint8_t* g, size_t before) {
    const h3mtest::ImageVec v = h3mtest::Vec(g + 0x4e3b8, 0x28);
    std::vector<h3::map::Boat>& boats = game.map.map.objects.boats;
    for (size_t i = before; i < boats.size() && i < v.count; ++i) {
        const uint8_t* e = v.At(i, 0x28);
        h3::map::Boat& b = boats[i];
        const uint32_t packed = h3mtest::U32At(e + 7);
        b.px = uint16_t(packed & 0x3ff);
        b.py = uint16_t((packed >> 16) & 0x3ff);
        b.pz = uint8_t((packed >> 26) & 0xf);
        b.index = e[0x19];
        b.subtype = e[0x1a];
        b.unknown1b = e[0x1b];
        b.owner = e[0x1c];
        b.hero = h3mtest::I32At(e + 0x20);
        b.unknown24 = e[0x24];
    }
}

inline void MakeWorld(World& w, nmtest::Stand& s, aitest::ArtifactValueStand& av, nmtest::MapRun& run, NewMapGame& game,
               uint8_t* g, Round& rd, int32_t current, const std::array<uint8_t, 232>& oneUse) {
    w.es.Build(s, av, game, g, rd, current);
    w.hw = HeroWorldOf(game, false);
    std::array<uint8_t, 8> keymasters{};
    std::memcpy(keymasters.data(), g + kKeymasters, 8);
    w.sw = h3::adv::PlaySearchWorld(game, *run.ctx.objectTypes, s.tables, w.hw, keymasters, uint8_t(1u << current),
                                    current);
    w.sw.ai = &w.es.ai;
    w.dw.game = &game;
    w.dw.sw = &w.sw;
    w.dw.events = &w.es.w;
    w.dw.artifacts = &av.w;
    w.dw.tables = &s.tables;
    w.dw.heroWorld = &w.hw;
    w.dw.oneUseEvents = &oneUse;
}

// The search world's and the hero world's copies of the game, again (startTurn and endTurn buy buildings — the
// lighthouse changes the heroes' mobility at sea — and hire heroes; the pointers into the world stay valid).
inline void RefreshSearchCopies(World& w, NewMapGame& game) {
    w.hw = HeroWorldOf(game, false);
    for (int p = 0; p < 8; ++p) {
        h3::adv::SearchWorld::Player& sp = w.sw.players[size_t(p)];
        sp.townCount = game.playerTowns[size_t(p)].count;
        sp.towns = game.playerTowns[size_t(p)].towns;
        sp.isHuman = game.players[size_t(p)].human;
    }
    for (size_t i = 0; i < w.sw.heroOwner.size(); ++i) w.sw.heroOwner[i] = int8_t(game.map.scenario.heroOwner[i]);
}

// The heroes' AI fields findAllDestinations reads, at random on both sides: destinations (+0x35..) with their distance
// (+0x41), patrols, now and then threats on the towns and puzzle guesses.
inline void RandomDestinations(NewMapGame& game, uint8_t* g, std::mt19937& r) {
    const int32_t size = game.map.map.body.size;
    for (size_t i = 0; i < game.heroes.size(); ++i) {
        HeroState& h = game.heroes[i];
        if (!h.isVisible) continue;
        if (r() % 2) {
            h.destX = int32_t(r() % uint32_t(size));
            h.destY = int32_t(r() % uint32_t(size));
            h.destZ = int16_t(game.map.map.body.underground ? r() % 2 : 0);
        } else {
            h.destX = h.destY = -1;
        }
        h.unk41 = int16_t(r() % 3000);
        // +0x43 (netValueOfLocation's critical mark of a destination that is the hero's own target): one hero in
        // two, from the drawn target rather than the stream (net-leftovers).
        h.unk43 = uint8_t((h.destX + h.destY + int32_t(i)) & 1);
        // Coverage round 24: a marked hero of an even index aims at the nearest pickup or mine within 8 cells (no
        // draw from the stream): a destination the search meets, so netValueOfLocation's own-target arm with the
        // critical mark (GOG 0x42fbcf) is taken.
        if (h.unk43 && i % 2 == 0) {
            const auto& body = game.map.map.body;
            int best = 1 << 30;
            for (int dy = -8; dy <= 8; ++dy)
                for (int dx = -8; dx <= 8; ++dx) {
                    const int x = h.x + dx, y = h.y + dy;
                    if ((dx == 0 && dy == 0) || x < 0 || y < 0 || x >= body.size || y >= body.size) continue;
                    const auto& c = body.cells[size_t((int64_t(h.z) * body.size + y) * body.size + x)];
                    const int32_t t = c.objectType;
                    if (t != 79 && t != 101 && t != 5 && t != 53 && t != 12 && t != 93) continue;  // resource, chest,
                    const int d = dx * dx + dy * dy;                                         // artifact, mine,
                    if (d < best) {                                                          // campfire, scroll
                        best = d;
                        h.destX = x;
                        h.destY = y;
                        h.destZ = int16_t(h.z);
                    }
                }
        }
        if (r() % 5 == 0) {
            h.patrolX = uint8_t(h.x);
            h.patrolY = uint8_t(h.y);
            h.patrolRadius = int8_t(r() % 12);
        } else {
            h.patrolRadius = -1;
        }
        nmtest::WriteHero(nmtest::HeroAt(g, int(i)), h);
    }
    for (size_t i = 0; i < game.towns.size(); ++i) {
        game.towns[i].unk03 = uint8_t(r() % 6 == 0 ? 1 + r() % 2 : 0);
        nmtest::WriteTown(g, i, game.towns[i]);
    }
    for (int p = 0; p < 8; ++p) {
        const uint32_t guess = r() % 3 == 0 ? h3::adv::MakePoint(int32_t(r() % uint32_t(size)),
                                                                 int32_t(r() % uint32_t(size)), 0)
                                            : h3::adv::MakePoint(-1, -1, -1);
        std::memcpy(nmtest::PlayerAt(g, p) + 0x39, &guess, 4);
        game.visits.players[size_t(p)].puzzleGuess = guess;  // the shared model's copy
    }
}

}  // namespace aiturn
