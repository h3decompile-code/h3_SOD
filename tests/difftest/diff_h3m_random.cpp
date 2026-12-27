// Diff tests of game::newMap after game::loadMap (h3/map/h3m_random.*, h3/map/h3m_randomize.*, spec re/notes/h3m.md
// §13.4, §13.5): the players loop, clearEventRecords, initRandomArtifacts, processRandomObjects and randomizeEvents
// on the test maps (LoadMapStand: the image's own loadMap and ours from the same state, then each step on both
// sides in newMap's order, compared after each), RefreshMapItemAppearance on every object cell it handles with
// synthetic town data, the random picks (GetRandomArtifactOfLevel, getRandomMonster) on random tables and states, and
// the callees of randomizeEvents on their own from random states.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/coverage.h"
#include "difftest/h3m_load_stand.h"
#include "difftest/h3m_objects_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/rng_trace.h"
#include "difftest/throw_catch.h"
#include "h3/game/hero_level.h"
#include "h3/map/h3m_random.h"
#include "h3/map/h3m_randomize.h"
#include "h3/map/map_ids.h"
#include "h3/res/def.h"
#include "h3/res/exe_image.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::map;
using namespace h3mtest;

namespace {
namespace r {
constexpr ref::Addr kNewMap = {0x4bfb30, 0x4bfc30};          // thiscall game::newMap(file, heroes, campaign, mapKind)
constexpr uint32_t kNewMapFlagSet = 0x0b;                     // MOV [0x698450], 1 (after the prologue; both builds)
constexpr uint32_t kNewMapPlayers = 0x14e;                    // the players loop, right after CALL loadMap
constexpr uint32_t kNewMapPlayersEnd = 0x177;                 // MOV ECX,EBX; CALL clearEventRecords
constexpr ref::Addr kClearRecords = {0x49d2a0, 0x49d3d0};     // thiscall game::clearEventRecords()
constexpr ref::Addr kInitRandomArts = {0x4c0760, 0x4c0860};   // thiscall game::initRandomArtifacts()
constexpr ref::Addr kProcessRandom = {0x4c9a90, 0x4c9b90};    // thiscall game::processRandomObjects()
constexpr ref::Addr kRandomArtifact = {0x4c9190, 0x4c9290};   // thiscall H3Main::GetRandomArtifactOfLevel(level)
constexpr ref::Addr kRandomMonster = {0x4c8f80, 0x4c9080};    // thiscall game::getRandomMonster(min, max)
constexpr ref::Addr kRefresh = {0x4c9650, 0x4c9750};          // thiscall H3Main::RefreshMapItemAppearance(cell*)
constexpr ref::Addr kArtifactsPtr = {0x660b68, 0x65fb98};     // H3ArtifactSetup* (144 x 0x20)
constexpr ref::Addr kCampaign = {0x69779c, 0x6967bc};         // u8
constexpr uint32_t kPlayers = 0x20ad0;                        // game -> playersInfo (8 x 0x168)
constexpr uint32_t kPlayerSize = 0x168;
constexpr uint32_t kRecords = 0x4e7ac;                        // game -> vector<event record*> (begin at 0x4e7b0)
constexpr uint32_t kRandomArtifacts = 0x4e224;                // game -> u8[144]
constexpr uint32_t kTowns = 0x21610;                          // game -> vector<H3Town> (0x168)
constexpr uint32_t kBigCampaignIndex = 0x1f45c;
constexpr uint32_t kMapKind = 0x1f698;
// randomizeEvents and its callees.
constexpr ref::Addr kRandomizeEvents = {0x4c0980, 0x4c0a80};  // thiscall game::randomizeEvents()
constexpr ref::Addr kRandomSpell = {0x4c9260, 0x4c9360};      // thiscall game::getRandomSpell(bitset<5>) -> int
constexpr ref::Addr kUniversity = {0x4c03b0, 0x4c04b0};       // thiscall game::randomizeUniversity(cell*)
constexpr ref::Addr kSetVisibility = {0x49cdd0, 0x49cf00};    // thiscall game::setVisibility(x, y, z, player, r, flag)
constexpr ref::Addr kInitBank = {0x47a6c0, 0x47ad40};         // fastcall initializeCreatureBank(bank*, type)
constexpr ref::Addr kClaimMine = {0x4c63a0, 0x4c64a0};        // thiscall game::claimMine(index, owner, action)
constexpr ref::Addr kClaimGenerator = {0x4c6470, 0x4c6570};   // thiscall game::claimGenerator(index, owner)
constexpr ref::Addr kClaimShipyard = {0x4c66f0, 0x4c67f0};    // thiscall game::claimShipyard(point, owner)
constexpr ref::Addr kInitBanks = {0x47a460, 0x47aae0};        // fastcall() -> u8: initializeCreatureBankTraits
constexpr ref::Addr kBankTable = {0x695088, 0x6940a8};        // 11 x 0x190
constexpr ref::Addr kCurrentPlayer = {0x69ccf4, 0x69bd18};    // i32
constexpr ref::Addr kActivePlayer = {0x69ccfc, 0x69bd20};     // H3Player*
constexpr ref::Addr kReplaying = {0x696a54, 0x695a74};        // u8
constexpr ref::Addr kNetwork1 = {0x6977d8, 0x6967f8};         // sendMapChange sends when both are set
constexpr ref::Addr kNetwork2 = {0x69959c, 0x6985c4};
constexpr ref::Addr kShroudVtable = {0x63df7c, 0x63cf5c};     // type_record_shroud
constexpr ref::Addr kVisionMargin = {0x63ac70, 0x639c50};     // double 0.5 (setVisibility)
constexpr uint32_t kShrines = 0x04, kDisabledSpells = 0x4a, kBannedSkills = 0x4e658, kIsDead = 0x1f636;
constexpr uint32_t kTutorial = 0x1f69d, kObelisks = 0x4e3e8;
constexpr uint32_t kBlackMarkets = 0x1f680, kUniversities = 0x4e3c8, kBanks = 0x4e3d8;
constexpr uint32_t kTwoWay = 0x4e67c, kOneWay = 0x4e6fc, kWhirlpools = 0x4e77c, kGates = 0x4e78c, kGateIds = 0x4e79c;
constexpr uint32_t kShipyards = 0x8c, kHuman = 0xE2;          // player -> vector<type_point>, u8
}  // namespace r

// Our artifact table from the image's: class (+0x0C) and disabled (+0x1C).
std::vector<h3::game::ArtifactInfo> ImageArtifacts() {
    const uint8_t* t = Ptr(At<const uint8_t>(r::kArtifactsPtr));
    std::vector<h3::game::ArtifactInfo> out(h3::game::kArtifactCount);
    for (size_t i = 0; i < out.size(); ++i) {
        out[i].artClass = I32At(t + 0x20 * i + 0x0C);
        out[i].disabled = t[0x20 * i + 0x1C];
    }
    return out;
}

// Runs the image's players loop of game::newMap on its own: the instruction after the prologue jumps to the loop
// (EBX = this as there), and the instruction after the loop is replaced by the epilogue. false: the code is not what
// the patches expect.
bool ImagePlayersLoop(uint8_t* g) {
    uint8_t* fn = At<uint8_t>(uint32_t(r::kNewMap));
    uint8_t* site = fn + r::kNewMapFlagSet;
    uint8_t* end = fn + r::kNewMapPlayersEnd;
    static const uint8_t kLoop[6] = {0x8D, 0xBB, 0x0E, 0x0B, 0x02, 0x00};  // LEA EDI,[EBX+0x20b0e]
    uint8_t s0[2], loop[6], e0[9];  // the exe's bytes (coverage int3s read back)
    cov::ReadCode(uint32_t(uintptr_t(site)), s0, 2);
    cov::ReadCode(uint32_t(uintptr_t(fn + r::kNewMapPlayers)), loop, 6);
    cov::ReadCode(uint32_t(uintptr_t(end)), e0, 9);
    if (s0[0] != 0xC7 || s0[1] != 0x05 || std::memcmp(loop, kLoop, 6) != 0 || e0[0] != 0x8B ||
        e0[1] != 0xCB || e0[2] != 0xE8 || e0[7] != 0x8B || e0[8] != 0xCB)
        return false;
    uint8_t savedSite[5], savedEnd[9];
    std::memcpy(savedSite, site, 5);
    std::memcpy(savedEnd, end, 9);
    const int32_t rel = int32_t(r::kNewMapPlayers - (r::kNewMapFlagSet + 5));
    site[0] = 0xE9;
    std::memcpy(site + 1, &rel, 4);
    static const uint8_t kReturn[9] = {0x5F, 0x5E, 0x5B, 0x8B, 0xE5, 0x5D, 0xC2, 0x10, 0x00};
    std::memcpy(end, kReturn, 9);
    ref::CallThis<void>(r::kNewMap, static_cast<void*>(g), static_cast<void*>(nullptr), static_cast<void*>(nullptr),
                        static_cast<void*>(nullptr), -1);
    std::memcpy(site, savedSite, 5);
    std::memcpy(end, savedEnd, 9);
    return true;
}

// Fake event records for the image's clearEventRecords: the scalar deleting destructor (vtable slot 0) logs its call.
struct FakeRecord {
    const void* const* vtable;
    int8_t player;
};
std::vector<std::pair<const FakeRecord*, int>> g_deleted;
void __fastcall FakeDelete(FakeRecord* self, void*, int flag) { g_deleted.push_back({self, flag}); }
const void* const kFakeVtable[6] = {reinterpret_cast<const void*>(&FakeDelete), nullptr, nullptr, nullptr, nullptr,
                                    nullptr};

// The players region against ours: the five fields per player, everything else as `before` had it.
std::string ComparePlayers(const uint8_t* g, const std::array<PlayerState, kPlayerCount>& ours,
                           const std::vector<uint8_t>& before) {
    const uint8_t* p0 = g + r::kPlayers;
    for (int p = 0; p < kPlayerCount; ++p) {
        const uint8_t* e = p0 + p * r::kPlayerSize;
        const PlayerState& o = ours[size_t(p)];
        if (int8_t(e[0]) != o.owner || int8_t(e[1]) != o.heroCount || I32At(e + 4) != o.currentHero ||
            int8_t(e[0x3E]) != o.townCount || int8_t(e[0x3F]) != o.currentTown)
            return "player " + std::to_string(p);
        for (uint32_t k = 0; k < r::kPlayerSize; ++k) {
            if (k == 0 || k == 1 || (k >= 4 && k < 8) || k == 0x3E || k == 0x3F) continue;
            if (e[k] != before[p * r::kPlayerSize + k]) return "player " + std::to_string(p) + " byte " + std::to_string(k);
        }
    }
    return {};
}

// What processRandomObjects and RefreshMapItemAppearance change: cells, templates (+42 of the file's templates is stack
// garbage in the image, copied along), DEFs (name, references), objects.
std::string CompareMapState(const LoadMapStand& ls) {
    const MapObjects& s = ls.ours.map.objects;
    std::string d = ComparePlacedCells(ls.ours.map.body, ls.fm);
    if (!d.empty()) return d;
    const ImageVec tv = Vec(ls.fm, 0x44);
    if (tv.count != s.templates.size()) return "template count " + std::to_string(tv.count) + " vs " + std::to_string(s.templates.size());
    for (size_t i = 0; i < tv.count; ++i) {
        ObjectTemplate tp = s.templates[i];
        const uint8_t* e = tv.At(i, 0x44);
        if (int16_t(tp.index) == 0) tp.index = uint16_t(e[0x42] | e[0x43] << 8);
        const std::string f = CompareTemplateFields(tp, e);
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
    return {};
}

// Missing DEFs on both sides (as LoadMapStand records them): sprites through MessageBoxA, others through the patched
// "could not find" box.
struct Missing {
    std::vector<std::string> messages, errors;
    explicit Missing(LoadMapStand& ls) : rc(ls.st.rc) {
        g_messages.clear();
        g_resErrors.clear();
        rc.onMissing = [this](const char* func, int type, const char* n) {
            if (type == 0x40)
                messages.push_back(std::string("ResourceManager|ResourceManager::") + (func ? func : "") +
                                   " could not find the \"sprite\" resource \"" + (n ? n : "") + "\".");
            else
                errors.push_back(std::string(func ? func : "") + "|" + std::to_string(type) + "|" + (n ? n : ""));
        };
    }
    ~Missing() { rc.onMissing = nullptr; }
    std::string Compare() const {
        if (messages != g_messages) return "messages";
        if (errors != g_resErrors) return "resource errors";
        return {};
    }
    h3::res::ResourceContext& rc;
};

// The objects RefreshMapItemAppearance handles (by the cell's type through a boat).
bool Refreshable(int32_t t) { return t == 5 || t == 54 || t == 71 || t == 77 || t == 79 || t == 98; }

// Our creature table with the fields the steps read: town, level, growth, advMapLow/High (+0x6c, +0x70).
std::vector<h3::game::CreatureInfo> ImageCreatureTable() {
    std::vector<h3::game::CreatureInfo> out = ImageCreatures();
    const uint8_t* t = Ptr(At<const uint8_t>(o::kCreaturesPtr));
    for (size_t i = 0; i < out.size(); ++i) {
        out[i].advMapLow = I32At(t + 0x74 * i + 0x6c);
        out[i].advMapHigh = I32At(t + 0x74 * i + 0x70);
    }
    return out;
}

// The creature bank table after the image's own loader (crbanks.txt); the fields initializeCreatureBank reads.
bool ImageBanks(std::vector<h3::game::CreatureBankSetup>& out) {
    if (ref::CallFast<uint8_t>(r::kInitBanks) == 0) return false;
    out.assign(h3::game::kCreatureBankCount, {});
    const uint8_t* t = At<const uint8_t>(r::kBankTable);
    for (size_t b = 0; b < out.size(); ++b)
        for (int l = 0; l < 4; ++l) {
            const uint8_t* s = t + 0x190 * b + 0x10 + 0x60 * l;
            h3::game::CreatureBankState& m = out[b].states[l];
            for (int k = 0; k < 7; ++k) {
                m.guardType[k] = I32At(s + 4 * k);
                m.guardCount[k] = I32At(s + 0x1c + 4 * k);
                m.resources[k] = I32At(s + 0x38 + 4 * k);
            }
            m.rewardType = I32At(s + 0x54);
            m.rewardCount = s[0x58];
            m.chance = s[0x59];
            m.upgradeChance = s[0x5a];
            std::memcpy(m.artifacts, s + 0x5b, 4);
        }
    return true;
}

// The image's state randomizeEvents reads, from ours: the players' human flags, towns and (empty) shipyard lists, the
// obelisk count, the tutorial flag, the shrines' used spells, isDead, the active player and the replay flag. The
// network flags must be off (sendMapChange).
struct ImageGlobals {
    int32_t current = 0;
    uint32_t active = 0, net1 = 0, net2 = 0;
    uint8_t replaying = 0;
    ImageGlobals() {
        current = *At<int32_t>(r::kCurrentPlayer);
        active = *At<uint32_t>(r::kActivePlayer);
        replaying = *At<uint8_t>(r::kReplaying);
        net1 = *At<uint32_t>(r::kNetwork1);
        net2 = *At<uint32_t>(r::kNetwork2);
        *At<uint32_t>(r::kNetwork1) = 0;
        *At<uint32_t>(r::kNetwork2) = 0;
    }
    ~ImageGlobals() {
        *At<int32_t>(r::kCurrentPlayer) = current;
        *At<uint32_t>(r::kActivePlayer) = active;
        *At<uint8_t>(r::kReplaying) = replaying;
        *At<uint32_t>(r::kNetwork1) = net1;
        *At<uint32_t>(r::kNetwork2) = net2;
    }
};

void PutRandomizeState(uint8_t* g, const RandomizeState& st, const RandomizeContext& ctx) {
    for (int p = 0; p < kPlayerCount; ++p) {
        uint8_t* e = g + r::kPlayers + p * r::kPlayerSize;
        const PlayerState& pl = (*st.players)[size_t(p)];
        std::memset(e + r::kShipyards, 0, 16);  // an empty vector (the buffer of an earlier map is dropped)
        e[r::kHuman] = pl.human;
        e[0x3E] = uint8_t(pl.townCount);
    }
    g[r::kObelisks] = uint8_t(st.lists->obeliskCount);
    g[r::kTutorial] = uint8_t(ctx.tutorial);
    std::memcpy(g + r::kShrines, st.scenario->disabledShrines.data(), 70);
    std::memcpy(g + r::kDisabledSpells, st.scenario->disabledSpells.data(), 70);
    std::memcpy(g + r::kIsDead, ctx.isDead.data(), 8);
    *At<int32_t>(r::kCurrentPlayer) = ctx.currentPlayer;
    const int32_t cur = ctx.currentPlayer >= 0 && ctx.currentPlayer < kPlayerCount ? ctx.currentPlayer : 0;
    *At<uint32_t>(r::kActivePlayer) = ctx.activePlayer ? uint32_t(uintptr_t(g + r::kPlayers + cur * r::kPlayerSize)) : 0;
    *At<uint8_t>(r::kReplaying) = uint8_t(ctx.replaying);
}

// A list of packed points against ours, without the stack bits.
std::string ComparePoints(const uint8_t* vec, const std::vector<uint32_t>& ours, const char* what) {
    const ImageVec v = Vec(vec, 4);
    if (v.count != ours.size()) return std::string(what) + " count";
    for (size_t i = 0; i < v.count; ++i)
        if ((U32At(v.At(i, 4)) ^ ours[i]) & kPointMask) return std::string(what) + " " + std::to_string(i);
    return {};
}

std::string CompareRecords(const uint8_t* g, const std::vector<ShroudRecord>& ours) {
    const ImageVec v = Vec(g + r::kRecords, 4);
    if (v.count != ours.size()) return "record count " + std::to_string(v.count) + " vs " + std::to_string(ours.size());
    for (size_t i = 0; i < v.count; ++i) {
        const uint8_t* e = Ptr(v.At(i, 4));
        const ShroudRecord& o = ours[i];
        if (!e || U32At(e) != uint32_t(r::kShroudVtable) || e[4] != o.player) return "record " + std::to_string(i);
        const ImageVec c = Vec(e + 8, 8);
        if (c.count != o.entries.size()) return "record " + std::to_string(i) + " changes";
        auto u16 = [](const uint8_t* q) { return uint16_t(q[0] | q[1] << 8); };
        for (size_t k = 0; k < c.count; ++k) {
            const uint8_t* ch = c.At(k, 8);
            const ShroudEntry& oc = o.entries[k];
            if (u16(ch) != oc.x || u16(ch + 2) != oc.yz || u16(ch + 4) != oc.before || u16(ch + 6) != oc.after)
                return "record " + std::to_string(i) + " change " + std::to_string(k);
        }
    }
    return {};
}

// What randomizeEvents writes besides the cells and the map lists.
std::string CompareRandomize(const uint8_t* g, const RandomizeState& st) {
    const ObjectLists& w = *st.lists;
    const ImageVec bm = Vec(g + r::kBlackMarkets, 0x1c);
    if (bm.count != w.blackMarkets.size()) return "black market count";
    for (size_t i = 0; i < bm.count; ++i)
        for (size_t k = 0; k < 7; ++k)
            if (I32At(bm.At(i, 0x1c) + 4 * k) != w.blackMarkets[i].artifacts[k]) return "black market " + std::to_string(i);
    const ImageVec un = Vec(g + r::kUniversities, 0x10);
    if (un.count != w.universities.size()) return "university count";
    for (size_t i = 0; i < un.count; ++i)
        for (size_t k = 0; k < 4; ++k)
            if (I32At(un.At(i, 0x10) + 4 * k) != w.universities[i].skills[k]) return "university " + std::to_string(i);
    const ImageVec bk = Vec(g + r::kBanks, 0x6c);
    if (bk.count != w.creatureBanks.size()) return "bank count";
    for (size_t i = 0; i < bk.count; ++i) {
        const uint8_t* e = bk.At(i, 0x6c);
        const CreatureBank& b = w.creatureBanks[i];
        bool same = SameArmy(b.guards, e) && I32At(e + 0x54) == b.rewardType && e[0x58] == b.rewardCount;
        for (size_t k = 0; k < 7; ++k) same = same && I32At(e + 0x38 + 4 * k) == b.resources[k];
        const ImageVec a = Vec(e + 0x5c, 4);
        same = same && a.count == b.artifacts.size();
        for (size_t k = 0; same && k < a.count; ++k) same = I32At(a.At(k, 4)) == b.artifacts[k];
        if (!same) return "bank " + std::to_string(i);
    }
    std::string d;
    for (size_t k = 0; k < 8 && d.empty(); ++k) {
        d = ComparePoints(g + r::kTwoWay + 0x10 * k, w.monolithsTwoWay[k], "two-way monoliths");
        if (d.empty()) d = ComparePoints(g + r::kOneWay + 0x10 * k, w.monolithsOneWay[k], "one-way monoliths");
    }
    if (d.empty()) d = ComparePoints(g + r::kWhirlpools, w.whirlpools, "whirlpools");
    if (d.empty()) d = ComparePoints(g + r::kGates, w.gates.positions, "gates");
    if (!d.empty()) return d;
    const ImageVec ids = Vec(g + r::kGateIds, 4);
    auto exits = [&] {
        std::string s = "gate exits: image";
        for (size_t i = 0; i < ids.count; ++i) s += " " + std::to_string(I32At(ids.At(i, 4)));
        s += " / ours";
        for (const int32_t e : w.gates.exits) s += " " + std::to_string(e);
        s += " (gates at";
        char hex[16];
        for (const uint32_t p : w.gates.positions) std::snprintf(hex, sizeof hex, " %x", p), s += hex;
        return s + ")";
    };
    // A gate puts −1 here; a monolith of subtype 10 (slot 18, PushTeleport) its packed point, which carries the stack
    // bits of randomizeEvents like the other point lists (a user map in H3_FULL): those are compared without them.
    if (ids.count != w.gates.exits.size()) return exits();
    for (size_t i = 0; i < ids.count; ++i) {
        const uint32_t mask = w.gates.exits[i] == -1 ? ~0u : kPointMask;
        if ((uint32_t(I32At(ids.At(i, 4))) ^ uint32_t(w.gates.exits[i])) & mask) return exits();
    }
    if (int8_t(g[r::kObelisks]) != w.obeliskCount) return "obelisk count";
    if (std::memcmp(g + r::kShrines, st.scenario->disabledShrines.data(), 70) != 0) return "shrine spells";
    for (int p = 0; p < kPlayerCount && d.empty(); ++p)
        d = ComparePoints(g + r::kPlayers + p * r::kPlayerSize + r::kShipyards, (*st.players)[size_t(p)].shipyards,
                          "shipyards");
    if (d.empty()) d = CompareRecords(g, *st.records);
    return d;
}

}  // namespace

TEST(Diff_H3m_NewMapRandom) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    MapStand st(game);
    LoadMapStand ls(st);
    CHECK(ls.Ready());
    if (!ls.Ready()) return;
    const std::vector<h3::game::ArtifactInfo> arts = ImageArtifacts();
    const std::vector<h3::game::CreatureInfo> creatures = ImageCreatureTable();
    std::vector<h3::game::CreatureBankSetup> banks;
    CHECK(ImageBanks(banks));
    h3::game::TownConstants townConstants;
    std::memcpy(&townConstants.visionMargin, At<const void>(r::kVisionMargin), 8);
    uint8_t* g = ls.g;
    ImageGlobals globals;

    int bad = 0, compared = 0, skipped = 0;
    size_t notReproduced[4] = {}, randomCells = 0, refreshed = 0, townCells = 0, templatesAdded = 0;
    size_t records = 0, shroud = 0, objectsSet = 0, bankCount = 0, markets = 0, universities = 0, owned = 0;
    size_t oldGenerators = 0, allShrinesTaken = 0, wogMonoliths = 0;
    // DI-Q8-2: a count-0 monster with a subtype past the creature table (or below it): the image reads the exe's
    // bytes there (advMapLow / advMapHigh); ours through game::CreatureRowAt. Compared / refused by ours.
    std::map<int32_t, int> hackedCompared, hackedRefused;
    // GF-GAME-09: artifact cells whose subtype lies outside 0..143 (MOVSX, game+0x4e224 + subtype unchecked).
    std::map<int32_t, int> oorArtCompared, oorArtRefused;
    h3::res::ExeImage exe;
    h3::game::HeroTables exeTables;
    std::vector<uint8_t> creatureWindow, creatureWindowBelow;
    if (exe.Open(ref::ExePath())) {
        using h3::game::CreatureWindowExeData;
        const CreatureWindowExeData cw = ref::ExeFor<CreatureWindowExeData>();
        exeTables.creatures = &creatures;
        if (h3::game::LoadCreatureWindow(exe, cw, creatureWindow)) exeTables.creatureWindow = &creatureWindow;
        if (h3::game::LoadCreatureWindowBelow(exe, cw, creatureWindowBelow))
            exeTables.creatureWindowBelow = &creatureWindowBelow;
        exeTables.exe = &exe;
        exeTables.creatureTraits = cw.traits;
        exeTables.creatureStatic = cw.pointerSprites;
        exeTables.creatureAdvNames = cw.advNameTables;
    }
    std::vector<std::string> nrNames;
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        std::string diff;
        if (ls.Load(gz.Data(), mi, uint32_t(mi * 7717 + 11), &diff) != LoadMapStand::Result::Same) {
            ++skipped;
            continue;
        }
        std::mt19937 rng(uint32_t(mi * 2654435761u + 7));
        auto fail = [&](const std::string& what) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": " + what);
        };

        // 1. The players loop, on random bytes.
        std::vector<uint8_t> before(kPlayerCount * r::kPlayerSize);
        for (uint8_t& b : before) b = uint8_t(rng());
        std::memcpy(g + r::kPlayers, before.data(), before.size());
        std::array<PlayerState, kPlayerCount> players{};
        for (int p = 0; p < kPlayerCount; ++p) {
            const uint8_t* e = before.data() + p * r::kPlayerSize;
            PlayerState& ps = players[size_t(p)];
            ps.owner = int8_t(e[0]), ps.heroCount = int8_t(e[1]), ps.currentHero = I32At(e + 4);
            ps.townCount = int8_t(e[0x3E]), ps.currentTown = int8_t(e[0x3F]);
        }
        if (!ImagePlayersLoop(g)) {
            fail("newMap: the patch sites");
            break;
        }
        ResetPlayers(players);
        diff = ComparePlayers(g, players, before);
        if (!diff.empty()) {
            fail("players: " + diff);
            continue;
        }

        // 2. clearEventRecords on fake records (some NULL).
        {
            std::vector<FakeRecord> recs(rng() % 6);
            std::vector<const FakeRecord*> ptrs;
            std::vector<ShroudRecord> ours;
            for (FakeRecord& f : recs) {
                f.vtable = kFakeVtable;
                f.player = int8_t(rng() % 8);
                ptrs.push_back(rng() % 4 == 0 ? nullptr : &f);
                ours.emplace_back();
                ours.back().player = uint8_t(f.player);
            }
            uint8_t saved[16];
            std::memcpy(saved, g + r::kRecords, 16);
            const uint32_t b = uint32_t(uintptr_t(ptrs.data())), e = b + uint32_t(4 * ptrs.size());
            std::memcpy(g + r::kRecords + 4, &b, 4);
            std::memcpy(g + r::kRecords + 8, &e, 4);
            std::memcpy(g + r::kRecords + 12, &e, 4);
            g_deleted.clear();
            ref::CallThis<void>(r::kClearRecords, static_cast<void*>(g));
            ClearEventRecords(ours);
            std::vector<std::pair<const FakeRecord*, int>> expect;
            for (size_t k = ptrs.size(); k-- > 0;)
                if (ptrs[k]) expect.push_back({ptrs[k], 1});
            const bool emptied = U32At(g + r::kRecords + 8) == b && U32At(g + r::kRecords + 4) == b;
            std::memcpy(g + r::kRecords, saved, 16);
            if (g_deleted != expect || !emptied || !ours.empty()) {
                fail("clearEventRecords");
                continue;
            }
        }

        // 3. initRandomArtifacts (the flags start as random bytes).
        ArtifactFlags used{};
        for (uint8_t& b : used) b = uint8_t(rng() % 3);
        std::memcpy(g + r::kRandomArtifacts, used.data(), used.size());
        RandomObjectsContext ctx;
        ctx.body = &ls.ours.map.body;
        ctx.mapWidth = ctx.mapHeight = ls.ours.header.Size();
        ctx.artifacts = &arts;
        ctx.creatures = &creatures;
        ctx.artifactBanned = &ls.ours.scenario.artifactBanned;
        ctx.randomArtifacts = &used;
        ctx.mapKind = ls.mapKind;
        ctx.campaign = *At<uint8_t>(r::kCampaign) != 0;
        ctx.bigCampaignIndex = I32At(g + r::kBigCampaignIndex);
        ctx.rng = &ls.rng;
        ctx.library = &ls.library;
        ctx.resources = &st.rc;
        if (ctx.mapKind != I32At(g + r::kMapKind)) {
            fail("mapKind");
            continue;
        }
        // First on synthetic cells (artifacts without an entrance and other types do not occur on the maps): 16
        // random cells become type 4..6 with a random entrance flag and subtype 0..143, then they are put back.
        {
            uint8_t* cells = const_cast<uint8_t*>(Ptr(ls.fm + 0xD0));
            std::vector<MapCell>& ourCells = ls.ours.map.body.cells;
            std::vector<std::pair<size_t, MapCell>> saved;
            std::vector<std::vector<uint8_t>> savedImage;
            for (int k = 0; k < 16 && !ourCells.empty(); ++k) {
                const size_t i = rng() % ourCells.size();
                saved.push_back({i, ourCells[i]});
                savedImage.emplace_back(cells + i * kCellSize, cells + (i + 1) * kCellSize);
                MapCell& c = ourCells[i];
                c.objectType = 4 + int32_t(rng() % 3);
                c.flags = uint16_t((c.flags & ~0x1000) | (rng() % 2 ? 0x1000 : 0));
                c.objectSubtype = int16_t(rng() % 144);
                uint8_t* e = cells + i * kCellSize;
                std::memcpy(e + 0x0C, &c.flags, 2);
                std::memcpy(e + 0x1E, &c.objectType, 4);
                std::memcpy(e + 0x22, &c.objectSubtype, 2);
            }
            for (uint8_t& b : used) b = uint8_t(rng() % 3);
            std::memcpy(g + r::kRandomArtifacts, used.data(), used.size());
            const bool same = InitRandomArtifacts(ctx);
            if (same) ref::CallThis<void>(r::kInitRandomArts, static_cast<void*>(g));
            const bool equal = same && std::memcmp(g + r::kRandomArtifacts, used.data(), used.size()) == 0;
            for (size_t k = saved.size(); k-- > 0;) {
                ourCells[saved[k].first] = saved[k].second;
                std::memcpy(cells + saved[k].first * kCellSize, savedImage[k].data(), kCellSize);
            }
            if (!equal) {
                fail("initRandomArtifacts on synthetic cells");
                continue;
            }
            for (uint8_t& b : used) b = uint8_t(rng() % 3);
            std::memcpy(g + r::kRandomArtifacts, used.data(), used.size());
        }
        // GF-GAME-09: the same with subtypes outside 0..143 on artifact entrance cells. The game's bytes m_heroAvailability
        // .. the sign vector (GameTailByte) are taken from the image, compared after the call, then put back on both
        // sides.
        {
            static const int16_t kSubtypes[] = {-1, -2, -100, -144, -145, -400, -780, -781, -2000, 144, 145, 200, 255,
                                                287, 288, 300, 343, 344, 345, 400, 0x7fff, -0x8000};
            constexpr int64_t kTailFrom = 0x4df18, kTailEnd = 0x4e37c;
            ScenarioState& sc = ls.ours.scenario;
            const ScenarioState savedScenario = sc;
            const std::vector<uint8_t> imageTail(g + kTailFrom, g + kTailEnd);
            h3::adv::VisitState visits;
            RandomObjectsContext hc = ctx;
            hc.scenario = &sc;
            hc.tail = ScenarioTail{&used, &visits};
            for (int64_t off = kTailFrom; off < kTailEnd; ++off)
                if (uint8_t* q = GameTailByte(sc, hc.tail, off)) *q = g[off];
            uint8_t* cells = const_cast<uint8_t*>(Ptr(ls.fm + 0xD0));
            std::vector<MapCell>& ourCells = ls.ours.map.body.cells;
            std::vector<std::pair<size_t, MapCell>> saved;
            std::vector<std::vector<uint8_t>> savedImage;
            std::vector<int16_t> put;
            for (int k = 0; k < 3 && !ourCells.empty(); ++k) {
                const size_t i = rng() % ourCells.size();
                saved.push_back({i, ourCells[i]});
                savedImage.emplace_back(cells + i * kCellSize, cells + (i + 1) * kCellSize);
                MapCell& c = ourCells[i];
                c.objectType = 5;
                c.flags = uint16_t(c.flags | 0x1000);
                c.objectSubtype = kSubtypes[rng() % (sizeof kSubtypes / sizeof kSubtypes[0])];
                put.push_back(c.objectSubtype);
                uint8_t* e = cells + i * kCellSize;
                std::memcpy(e + 0x0C, &c.flags, 2);
                std::memcpy(e + 0x1E, &c.objectType, 4);
                std::memcpy(e + 0x22, &c.objectSubtype, 2);
            }
            const bool same = InitRandomArtifacts(hc);
            std::string diff;
            if (same) {
                ref::CallThis<void>(r::kInitRandomArts, static_cast<void*>(g));
                for (int64_t off = kTailFrom; off < kTailEnd && diff.empty(); ++off)
                    if (const uint8_t* q = GameTailByte(sc, hc.tail, off); q && *q != g[off])
                        diff = "game byte +" + std::to_string(off) + ": image " + std::to_string(g[off]) + " ours " +
                               std::to_string(*q);
            }
            for (const int16_t v : put) (same ? oorArtCompared : oorArtRefused)[v] += v < 0 || v >= 144;
            for (size_t k = saved.size(); k-- > 0;) {
                ourCells[saved[k].first] = saved[k].second;
                std::memcpy(cells + saved[k].first * kCellSize, savedImage[k].data(), kCellSize);
            }
            std::memcpy(g + kTailFrom, imageTail.data(), imageTail.size());
            sc = savedScenario;
            for (uint8_t& b : used) b = uint8_t(rng() % 3);
            std::memcpy(g + r::kRandomArtifacts, used.data(), used.size());
            if (!diff.empty()) {
                fail("initRandomArtifacts, subtypes outside 0..143: " + diff);
                continue;
            }
        }
        if (!InitRandomArtifacts(ctx)) {
            ++notReproduced[0];
            nrNames.push_back(name + " (initRandomArtifacts)");
            continue;
        }
        ref::CallThis<void>(r::kInitRandomArts, static_cast<void*>(g));
        if (std::memcmp(g + r::kRandomArtifacts, used.data(), used.size()) != 0) {
            fail("initRandomArtifacts");
            continue;
        }

        // 4. processRandomObjects.
        MapObjects& s = ls.ours.map.objects;
        for (const MapCell& c : ls.ours.map.body.cells)
            if ((c.flags & 0x1000) && ((c.objectType >= 65 && c.objectType <= 76 && c.objectType != 70) ||
                                       (c.objectType >= 162 && c.objectType <= 164)))
                ++randomCells;
        const size_t templatesBefore = s.templates.size();
        {
            Missing missing(ls);
            if (ProcessRandomObjects(s, ctx) != 0) {
                ++notReproduced[1];
                nrNames.push_back(name + " (processRandomObjects)");
                continue;
            }
            ref::CallThis<void>(r::kProcessRandom, static_cast<void*>(g));
            diff = CompareMapState(ls);
            if (diff.empty() && std::memcmp(g + r::kRandomArtifacts, used.data(), used.size()) != 0) diff = "random artifacts";
            if (diff.empty()) diff = missing.Compare();
            if (diff.empty() && !rngtrace::SameRng(o::kRand, ls.rng)) diff = "RNG state";
        }
        if (!diff.empty()) {
            fail("processRandomObjects: " + diff);
            continue;
        }
        templatesAdded += s.templates.size() - templatesBefore;

        // 5. randomizeEvents, from random human flags, used shrine spells, obelisk count, tutorial, active player and
        // replay flag (the image's records of the previous map are deleted by its own clearEventRecords first).
        {
            for (PlayerState& p : players) {
                p.human = uint8_t(rng() % 3 == 0 ? 1 + rng() % 2 : 0);
                p.shipyards.clear();
            }
            ObjectLists lists;
            int16_t hackedSubtype = 0;
            int64_t hackedCell = -1;
            lists.obeliskCount = int8_t(rng() % 4 == 0 ? 40 + int(rng() % 12) : rng() % 8 == 0 ? -1 - int(rng() % 3) : 0);
            ScenarioState& sc = ls.ours.scenario;
            for (uint8_t& b : sc.disabledShrines) b = uint8_t(rng() % 4 == 0);
            // GF-GAME-04: now and then every spell taken (the shrines' getRandomSpell over an empty choice: its
            // second pass clears the level's flags and draws again).
            if (rng() % 8 == 0) {
                for (uint8_t& b : sc.disabledShrines) b = 1;
                ++allShrinesTaken;
            }
            std::vector<ShroudRecord> recs;
            std::vector<std::string> messages;
            RandomizeContext rc;
            rc.objects = ctx;
            rc.spells = &ls.traits->spells;
            rc.banks = &banks;
            rc.header = &ls.ours.header;
            rc.townConstants = &townConstants;
            for (uint8_t& b : rc.isDead) b = uint8_t(rng() % 6 == 0);
            rc.currentPlayer = int32_t(rng() % 8);
            rc.activePlayer = rng() % 3 == 0;
            rc.replaying = rng() % 16 == 0;
            rc.tutorial = rng() % 8 == 0;
            rc.messages = &messages;
            rc.heroTables = exeTables.exe ? &exeTables : nullptr;
            RandomizeState rs;
            rs.lists = &lists;
            rs.players = &players;
            rs.records = &recs;
            rs.scenario = &sc;
            ref::CallThis<void>(r::kClearRecords, static_cast<void*>(g));
            PutRandomizeState(g, rs, rc);
            // Random data in half of the cells whose data is content, not a list index (the maps mostly hold −1 or 0).
            {
                uint8_t* cells = const_cast<uint8_t*>(Ptr(ls.fm + 0xD0));
                std::vector<MapCell>& ourCells = ls.ours.map.body.cells;
                // GF-GAME-04: in a third of the maps one or two entrance cells become CREATURE_GENERATOR_2 / _3 (types
                // 18, 19: a map of an old editor) on both sides - randomizeEvents' "Please replace it" box (the
                // messages compared) and the loop going on.
                if (rng() % 3 == 0) {
                    std::vector<size_t> entrances;
                    for (size_t i = 0; i < ourCells.size(); ++i)
                        if (ourCells[i].flags & 0x1000) entrances.push_back(i);
                    for (int k = 0; k < 2 && !entrances.empty(); ++k) {
                        const size_t i = entrances[rng() % entrances.size()];
                        const int32_t type = 18 + int32_t(rng() % 2);
                        ourCells[i].objectType = type;
                        std::memcpy(cells + i * kCellSize + 0x1e, &type, 4);
                        ++oldGenerators;
                    }
                }
                for (size_t i = 0; i < ourCells.size(); ++i) {
                    MapCell& c = ourCells[i];
                    if (!(c.flags & 0x1000) || rng() % 2) continue;
                    switch (c.objectType) {
                    case 5: case 6: case 22: case 30: case 39: case 48: case 54: case 55: case 79: case 81: case 82:
                    case 88: case 89: case 90: case 101: case 102: case 105: case 108: case 109: case 112: case 113:
                        c.setup = uint32_t(rng()) ^ (rng() % 4 == 0 ? 0x7FE000u : 0);
                        if (rng() % 4 == 0) c.setup = 0;
                        // Round 9: a Pandora's box whose low word is -1..-6 (a hex-edited map's random artifact of
                        // the kinds 0..4 and one past them): randomizeEvents' switch on -1 - word.
                        if (c.objectType == 6 && rng() % 2)
                            c.setup = (c.setup & 0xFFFF0000u) | uint16_t(int16_t(-1 - int(rng() % 6)));
                        std::memcpy(cells + i * kCellSize, &c.setup, 4);
                        break;
                    default:
                        break;
                    }
                }
                // In half of the maps (a stream of its own) two entrance cells become a one-way exit and a two-way
                // monolith of a WoG subtype (8..10): the original pushes them into the next pools, SoD_SP's LoHooks
                // 0x4c1313 / 0x4c140c leave them out in single player.
                std::mt19937 wog(uint32_t(mi) * 2246822519u + 0x4c1313u);
                if (wog() % 2 == 0) {
                    std::vector<size_t> entrances;
                    for (size_t i = 0; i < ourCells.size(); ++i)
                        if (ourCells[i].flags & 0x1000) entrances.push_back(i);
                    for (const int32_t type : {int32_t(h3::content::ObjectType::MonolithOneWayExit), int32_t(h3::content::ObjectType::MonolithTwoWay)}) {
                        if (entrances.empty()) break;
                        const size_t i = entrances[wog() % entrances.size()];
                        ourCells[i].objectType = type;
                        ourCells[i].objectSubtype = int16_t(8 + wog() % 3);
                        std::memcpy(cells + i * kCellSize + 0x1e, &type, 4);
                        std::memcpy(cells + i * kCellSize + 0x22, &ourCells[i].objectSubtype, 2);
                        ++wogMonoliths;
                    }
                }
                // DI-Q8-2: in half of the maps one monster (type 54) gets a subtype outside the table and count 0.
                std::vector<size_t> monsters;
                for (size_t i = 0; i < ourCells.size(); ++i)
                    if ((ourCells[i].flags & 0x1000) && ourCells[i].objectType == 54) monsters.push_back(i);
                if (!monsters.empty() && rng() % 2 == 0) {
                    static const int16_t kSubtypes[] = {150, 151, 160, 200, 255, -1, -2};
                    const size_t i = monsters[rng() % monsters.size()];
                    MapCell& c = ourCells[i];
                    hackedSubtype = kSubtypes[rng() % std::size(kSubtypes)];
                    hackedCell = int64_t(i);
                    c.objectSubtype = hackedSubtype;
                    c.setup &= ~0xFFFu;
                    std::memcpy(cells + i * kCellSize, &c.setup, 4);
                    std::memcpy(cells + i * kCellSize + 0x22, &c.objectSubtype, 2);
                }
            }
            g_messages.clear();
            int64_t stoppedAt = -1;
            rs.stoppedAt = &stoppedAt;
            if (RandomizeEvents(s, rs, rc) != 0) {
                if (hackedCell >= 0 && stoppedAt == hackedCell) ++hackedRefused[hackedSubtype];
                ++notReproduced[3];
                const MapCell* c = stoppedAt >= 0 ? &ls.ours.map.body.cells[size_t(stoppedAt)] : nullptr;
                nrNames.push_back(name + " (randomizeEvents, cell " + std::to_string(stoppedAt) + ": type " +
                                  std::to_string(c ? c->objectType : -1) + ", subtype " +
                                  std::to_string(c ? c->objectSubtype : -1) + ", data " +
                                  std::to_string(c ? c->setup : 0) + ")");
                continue;
            }
            ref::CallThis<void>(r::kRandomizeEvents, static_cast<void*>(g));
            diff = CompareMapState(ls);
            if (diff.empty()) diff = CompareLists(s, ls.lists, Vec(ls.fm + 0x10, 12).begin);
            if (diff.empty()) diff = CompareRandomize(g, rs);
            if (diff.empty() && std::memcmp(g + r::kRandomArtifacts, used.data(), used.size()) != 0) diff = "random artifacts";
            if (diff.empty() && messages != g_messages) diff = "messages";
            if (diff.empty() && !rngtrace::SameRng(o::kRand, ls.rng)) diff = "RNG state";
            if (!diff.empty()) {
                fail("randomizeEvents: " + diff);
                continue;
            }
            if (hackedCell >= 0) ++hackedCompared[hackedSubtype];
            records += recs.size();
            for (const ShroudRecord& e : recs) shroud += e.entries.size();
            bankCount += lists.creatureBanks.size();
            markets += lists.blackMarkets.size();
            universities += lists.universities.size();
            for (const PlayerState& p : players) owned += p.shipyards.size();
            for (const MapCell& c : ls.ours.map.body.cells)
                if (c.flags & 0x1000) ++objectsSet;
        }

        // 6. RefreshMapItemAppearance on every remaining object cell it handles, with random town data: `built` of
        // every town index the cells use (capitol, fort, citadel, castle or none) on both sides.
        std::vector<uint64_t> built;
        for (const MapCell& c : ls.ours.map.body.cells)
            if ((c.flags & 0x1000) && (c.objectType == 77 || c.objectType == 98) && c.setup < 512)
                built.resize(std::max(built.size(), size_t(c.setup) + 1));
        for (uint64_t& b : built) {
            const uint32_t k = rng() % 6;
            b = (k == 0 ? 0 : k == 1 ? 1ull << 13 : k == 2 ? 1ull << 7 : k == 3 ? 1ull << 8 : k == 4 ? 1ull << 9 : 0) |
                (uint64_t(rng()) & 0x7Full) | (rng() % 3 == 0 ? (uint64_t(rng()) << 16) & 0xFFFFFFFF0000ull : 0);
        }
        std::vector<h3::game::TownState> townStates(built.size());
        for (size_t k = 0; k < built.size(); ++k) townStates[k].built = built[k];
        std::vector<uint8_t> towns(built.size() * 0x168 + 4, 0);
        for (size_t k = 0; k < built.size(); ++k) std::memcpy(&towns[k * 0x168 + 0x150], &built[k], 8);
        uint8_t savedTowns[16];
        std::memcpy(savedTowns, g + r::kTowns, 16);
        const uint32_t tb = built.empty() ? 0 : uint32_t(uintptr_t(towns.data()));
        const uint32_t te = tb + uint32_t(built.size() * 0x168);
        std::memcpy(g + r::kTowns + 4, &tb, 4);
        std::memcpy(g + r::kTowns + 8, &te, 4);
        std::memcpy(g + r::kTowns + 12, &te, 4);
        ctx.towns = &townStates;
        {
            Missing missing(ls);
            uint8_t* cells = const_cast<uint8_t*>(Ptr(ls.fm + 0xD0));
            std::vector<MapCell>& ourCells = ls.ours.map.body.cells;
            for (size_t i = 0; i < ourCells.size(); ++i) {
                MapCell& c = ourCells[i];
                if (!(c.flags & 0x1000)) continue;
                const std::optional<int32_t> t = CellObjectType(c, s);
                if (!t || !Refreshable(*t)) continue;
                if (RefreshMapItemAppearance(c, s, ctx) != 0) {
                    ++notReproduced[2];
                    nrNames.push_back(name + " (RefreshMapItemAppearance, cell " + std::to_string(i) + ": type " +
                                      std::to_string(*t) + ", subtype " + std::to_string(c.objectSubtype) + ")");
                    diff = "-";
                    break;
                }
                ++refreshed;
                if (*t == 77 || *t == 98) ++townCells;
                ref::CallThis<void>(r::kRefresh, static_cast<void*>(g), static_cast<void*>(cells + i * kCellSize));
            }
            if (diff.empty()) diff = CompareMapState(ls);  // once per map: every refresh compared cell by cell is slow
            if (diff.empty()) diff = missing.Compare();
        }
        std::memcpy(g + r::kTowns, savedTowns, 16);
        if (diff == "-") continue;
        if (diff.empty() && !rngtrace::SameRng(o::kRand, ls.rng)) diff = "RNG state";
        if (!diff.empty()) {
            fail("RefreshMapItemAppearance: " + diff);
            continue;
        }
        ++compared;
    }
    std::printf("  %d maps through every step, %d not loaded alike; not reproduced: %zu initRandomArtifacts, %zu "
                "processRandomObjects, %zu randomizeEvents, %zu refresh\n"
                "  %zu random object cells (%zu templates added), %zu cells refreshed afterwards (%zu towns)\n"
                "  randomizeEvents: %zu entrance cells, %zu black markets, %zu creature banks, %zu universities, "
                "%zu shipyards owned, %zu shroud records (%zu cells)\n",
                compared, skipped, notReproduced[0], notReproduced[1], notReproduced[3], notReproduced[2], randomCells,
                templatesAdded, refreshed, townCells, objectsSet, markets, bankCount, universities, owned, records,
                shroud);
    std::printf("  GF-GAME-04: %zu cells made CREATURE_GENERATOR_2 / _3, %zu maps with every shrine spell taken\n",
                oldGenerators, allShrinesTaken);
    std::printf("  %zu monoliths of WoG subtypes\n", wogMonoliths);
    CHECK(wogMonoliths > 0);
    {
        std::string line = "  DI-Q8-2: count-0 monsters with a subtype outside the table, compared:";
        for (const auto& e : hackedCompared) line += " " + std::to_string(e.first) + ":" + std::to_string(e.second);
        line += "; refused by ours:";
        for (const auto& e : hackedRefused) line += " " + std::to_string(e.first) + ":" + std::to_string(e.second);
        std::printf("%s\n", line.c_str());
        int n = 0;
        for (const auto& e : hackedCompared) n += e.second;
        NEED_AT_LEAST("monster_subtypes_past_table", n, 3);
    }
    {
        std::string line = "  GF-GAME-09: artifact cells with a subtype outside 0..143, compared:";
        int n = 0;
        for (const auto& e : oorArtCompared) {
            line += " " + std::to_string(e.first) + ":" + std::to_string(e.second);
            n += e.second;
        }
        line += "; refused by ours:";
        for (const auto& e : oorArtRefused) line += " " + std::to_string(e.first) + ":" + std::to_string(e.second);
        std::printf("%s\n", line.c_str());
        NEED_AT_LEAST("artifact_subtypes_outside_table", n, 4);
    }
    ref::CallThis<void>(r::kClearRecords, static_cast<void*>(g));
    PurgeRefCache("crbanks.txt");
    for (const std::string& n : nrNames) std::printf("  not reproduced: %s\n", n.c_str());
    CHECK_EQ(bad, 0);
}

// GetRandomArtifactOfLevel and getRandomMonster on random tables and states: artifact classes and disabled flags, the
// banned and used flags, creature levels, mapKind, the campaign and its index, level masks and ranges (also empty and
// out-of-range ones). The image's tables are restored afterwards.
TEST(Diff_H3m_RandomPicks) {
    const std::string game = test::OriginalDir();
    if (MapFiles(game).empty()) SKIP("no maps");
    MapStand st(game);
    LoadMapStand ls(st);
    CHECK(ls.Ready());
    if (!ls.Ready()) return;
    uint8_t* g = ls.g;
    uint8_t* artTable = const_cast<uint8_t*>(Ptr(At<const uint8_t>(r::kArtifactsPtr)));
    uint8_t* crTable = const_cast<uint8_t*>(Ptr(At<const uint8_t>(o::kCreaturesPtr)));
    const std::vector<uint8_t> artSaved(artTable, artTable + h3::game::kArtifactCount * 0x20);
    const std::vector<uint8_t> crSaved(crTable, crTable + h3::game::kCreatureCount * 0x74);
    const uint8_t campaignSaved = *At<uint8_t>(r::kCampaign);
    uint8_t gameSaved[0x200];
    std::memcpy(gameSaved, g + r::kRandomArtifacts, 0x120);  // randomArtifacts and artifactBanned
    const int32_t kindSaved = I32At(g + r::kMapKind), bigSaved = I32At(g + r::kBigCampaignIndex);

    std::mt19937 rng(20261017);
    int bad = 0;
    size_t artifactPicks = 0, artifactLoops = 0, monsterPicks = 0, monsterEmpty = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 8) test::Fail(__FILE__, __LINE__, what);
    };
    for (int round = 0; round < 400 && bad == 0; ++round) {
        // Tables and state.
        const uint32_t banP = rng() % 4 == 0 ? 100 : rng() % 60, usedP = rng() % 100, disP = rng() % 20;
        ArtifactFlags banned{}, used{};
        for (int i = 0; i < h3::game::kArtifactCount; ++i) {
            uint8_t* e = artTable + 0x20 * i;
            if (round % 2) {  // random classes (sometimes none, sometimes several bits)
                const int32_t cls = rng() % 10 == 0 ? int32_t(rng() % 64) : int32_t(1u << (rng() % 5));
                std::memcpy(e + 0x0C, &cls, 4);
                e[0x1C] = uint8_t(uint32_t(rng() % 100) < disP);
            } else {
                std::memcpy(e, &artSaved[size_t(0x20 * i)], 0x20);
            }
            banned[size_t(i)] = uint8_t(uint32_t(rng() % 100) < banP ? 1 + rng() % 2 : 0);
            used[size_t(i)] = uint8_t(uint32_t(rng() % 100) < usedP ? 1 + rng() % 3 : 0);
        }
        std::memcpy(g + 0x4e2b4, banned.data(), banned.size());
        std::memcpy(g + r::kRandomArtifacts, used.data(), used.size());
        const std::vector<h3::game::ArtifactInfo> arts = ImageArtifacts();
        std::vector<h3::game::CreatureInfo> creatures = ls.creatures;
        for (int i = 0; i < h3::game::kCreatureCount; ++i) {
            int32_t level;
            std::memcpy(&level, &crSaved[size_t(0x74 * i + 4)], 4);
            if (round % 3 == 1) level = int32_t(rng() % 10) - 1;
            std::memcpy(crTable + 0x74 * i + 4, &level, 4);
            creatures[size_t(i)].level = level;
        }
        const int32_t mapKind = int32_t(rng() % 4) - (rng() % 8 == 0 ? 1 : 0);
        const bool campaign = rng() % 2 == 0;
        const int32_t big = int32_t(rng() % 20);
        std::memcpy(g + r::kMapKind, &mapKind, 4);
        std::memcpy(g + r::kBigCampaignIndex, &big, 4);
        *At<uint8_t>(r::kCampaign) = uint8_t(campaign);
        const uint32_t seed = rng();
        ref::CallCdecl<void>(o::kSrand, seed);
        ls.rng.Seed(seed);

        RandomObjectsContext ctx;
        ctx.artifacts = &arts;
        ctx.creatures = &creatures;
        ctx.artifactBanned = &banned;
        ctx.randomArtifacts = &used;
        ctx.mapKind = mapKind;
        ctx.campaign = campaign;
        ctx.bigCampaignIndex = big;
        ctx.rng = &ls.rng;
        static const int32_t kLevels[] = {0x0E, 2, 4, 8, 0x10, 0x1E, 1, 0x20, 0x1F, 0, 6, 0x18};
        for (int k = 0; k < 40 && bad == 0; ++k) {
            const int32_t level = rng() % 8 == 0 ? int32_t(rng()) : kLevels[rng() % (sizeof kLevels / sizeof kLevels[0])];
            const std::optional<int32_t> ours = RandomArtifactOfLevel(level, ctx);
            if (!ours) {  // the original would loop forever
                ++artifactLoops;
                std::memcpy(used.data(), g + r::kRandomArtifacts, used.size());  // back to the image's flags
                continue;
            }
            const int32_t theirs = ref::CallThis<int32_t>(r::kRandomArtifact, static_cast<void*>(g), level);
            ++artifactPicks;
            if (theirs != *ours || std::memcmp(g + r::kRandomArtifacts, used.data(), used.size()) != 0)
                fail("artifact round " + std::to_string(round) + " level " + std::to_string(level) + ": " +
                     std::to_string(theirs) + " vs " + std::to_string(*ours));
        }
        for (int k = 0; k < 40 && bad == 0; ++k) {
            const int32_t lo = int32_t(rng() % 10) - 1;
            const int32_t hi = rng() % 4 == 0 ? lo : rng() % 3 == 0 ? int32_t(rng() % 10) - 1 : lo + int32_t(rng() % 3);
            const std::optional<int32_t> ours = RandomMonster(lo, hi, ctx);
            if (!ours) {  // bitset::test throws in the original
                ++monsterEmpty;
                continue;
            }
            const int32_t theirs = ref::CallThis<int32_t>(r::kRandomMonster, static_cast<void*>(g), lo, hi);
            ++monsterPicks;
            if (theirs != *ours)
                fail("monster round " + std::to_string(round) + " levels " + std::to_string(lo) + ".." + std::to_string(hi) +
                     ": " + std::to_string(theirs) + " vs " + std::to_string(*ours));
        }
        if (!rngtrace::SameRng(o::kRand, ls.rng)) fail("RNG state, round " + std::to_string(round));
    }
    std::memcpy(artTable, artSaved.data(), artSaved.size());
    std::memcpy(crTable, crSaved.data(), crSaved.size());
    *At<uint8_t>(r::kCampaign) = campaignSaved;
    std::memcpy(g + r::kRandomArtifacts, gameSaved, 0x120);
    std::memcpy(g + r::kMapKind, &kindSaved, 4);
    std::memcpy(g + r::kBigCampaignIndex, &bigSaved, 4);
    std::printf("  %zu artifact picks (%zu endless searches skipped), %zu monster picks (%zu empty pools skipped)\n",
                artifactPicks, artifactLoops, monsterPicks, monsterEmpty);
    CHECK_EQ(bad, 0);
}

// The callees of randomizeEvents on their own, on loaded maps from random states: getRandomSpell (random spell levels
// and schools, used and disabled flags, level sets), randomizeUniversity (random banned skills), initializeCreatureBank
// (random bank tables, creature towns and levels, artifact flags), setVisibility (random points, levels, players,
// radii, teams, flags, replay), claimShipyard (random owners, prefilled shipyard lists), claimMine and claimGenerator
// (random owners, towns, the "flag all dwellings" victory with random teams, humans, isDead and active player).
TEST(Diff_H3m_RandomizeParts) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    MapStand st(game);
    LoadMapStand ls(st);
    CHECK(ls.Ready());
    if (!ls.Ready()) return;
    uint8_t* g = ls.g;
    ImageGlobals globals;
    std::vector<h3::game::ArtifactInfo> arts = ImageArtifacts();
    std::vector<h3::game::CreatureInfo> creatures = ImageCreatureTable();
    std::vector<h3::game::CreatureBankSetup> banks;
    CHECK(ImageBanks(banks));
    const std::vector<h3::game::CreatureBankSetup> banksSaved = banks;
    h3::game::TownConstants townConstants;
    std::memcpy(&townConstants.visionMargin, At<const void>(r::kVisionMargin), 8);
    std::vector<h3::game::SpellInfo> spells = ls.traits->spells;
    uint8_t* spellTable = const_cast<uint8_t*>(Ptr(At<const uint8_t>(a::kSpellsPtr)));
    uint8_t* crTable = const_cast<uint8_t*>(Ptr(At<const uint8_t>(o::kCreaturesPtr)));
    uint8_t* bankTable = At<uint8_t>(r::kBankTable);
    const std::vector<uint8_t> spellSaved(spellTable, spellTable + h3::game::kSpellCount * 0x88);
    const std::vector<uint8_t> crSaved(crTable, crTable + h3::game::kCreatureCount * 0x74);
    const std::vector<uint8_t> bankSaved(bankTable, bankTable + h3::game::kCreatureBankCount * 0x190);

    std::mt19937 rng(424242);
    int bad = 0, mapsUsed = 0;
    size_t runs[7] = {}, skipped[7] = {};
    std::map<std::string, int> refusalOutcomes;  // GF-GAME-05: how the image ends the arms ours refuses
    static const char* const kNames[7] = {"getRandomSpell", "randomizeUniversity", "initializeCreatureBank",
                                          "setVisibility", "claimShipyard", "claimMine", "claimGenerator"};
    for (size_t mi = 0; mi < maps.size() && mapsUsed < 24 && bad == 0; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        std::string diff;
        // No towns for the map reader (an owned dwelling would update the owner's towns, of which there are none).
        for (int p = 0; p < kPlayerCount; ++p) g[r::kPlayers + p * r::kPlayerSize + 0x3E] = 0;
        // The installed tables for the map reader (the rounds below change them on both sides).
        std::memcpy(spellTable, spellSaved.data(), spellSaved.size());
        std::memcpy(crTable, crSaved.data(), crSaved.size());
        spells = ls.traits->spells;
        creatures = ImageCreatureTable();
        if (ls.Load(gz.Data(), mi, uint32_t(mi * 31 + 5), &diff) != LoadMapStand::Result::Same) continue;
        MapObjects& s = ls.ours.map.objects;
        MapBody& body = ls.ours.map.body;
        if (s.mines.empty() || s.dwellings.empty()) continue;
        ++mapsUsed;
        const std::string name = maps[mi].filename().string();
        ScenarioState& sc = ls.ours.scenario;
        MapHeader& header = ls.ours.header;
        uint8_t* hdr = g + a::kMapInfo;
        uint8_t* vision = const_cast<uint8_t*>(Ptr(At<const uint8_t>(a::kTileVision)));
        uint8_t* cells = const_cast<uint8_t*>(Ptr(ls.fm + 0xD0));
        const int32_t size = header.Size(), levels = int32_t(body.underground) + 1;

        ArtifactFlags used{};
        std::array<PlayerState, kPlayerCount> players{};
        ObjectLists lists;
        std::vector<ShroudRecord> recs;
        RandomizeContext rc;
        RandomObjectsContext& oc = rc.objects;
        oc.body = &body;
        oc.mapWidth = oc.mapHeight = size;
        oc.artifacts = &arts;
        oc.creatures = &creatures;
        oc.artifactBanned = &sc.artifactBanned;
        oc.randomArtifacts = &used;
        oc.mapKind = ls.mapKind;
        oc.rng = &ls.rng;
        rc.spells = &spells;
        rc.banks = &banks;
        rc.header = &header;
        rc.townConstants = &townConstants;
        RandomizeState rs;
        rs.lists = &lists;
        rs.players = &players;
        rs.records = &recs;
        rs.scenario = &sc;
        ref::CallThis<void>(r::kClearRecords, static_cast<void*>(g));
        PutRandomizeState(g, rs, rc);
        bool aborted = false;
        for (int round = 0; round < 300 && !aborted && bad == 0; ++round) {
            auto fail = [&](const std::string& what) {
                if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + " round " + std::to_string(round) + ": " + what);
            };
            // A fresh random state on both sides.
            for (int p = 0; p < kPlayerCount; ++p) {
                players[size_t(p)].human = uint8_t(rng() % 2);
                players[size_t(p)].townCount = int8_t(rng() % 10 == 0 ? 1 : 0);
            }
            for (uint8_t& b : sc.disabledShrines) b = uint8_t(rng() % 3 == 0);
            for (uint8_t& b : sc.disabledSpells) b = uint8_t(rng() % 5 == 0);
            for (size_t i = 0; i < sc.bannedSkills.size(); ++i) sc.bannedSkills[i] = uint8_t(rng() % (round % 4 ? 4 : 1) == 0);
            for (size_t i = 0; i < used.size(); ++i) {
                used[i] = uint8_t(rng() % 3 == 0);
                sc.artifactBanned[i] = uint8_t(rng() % 4 == 0);
            }
            for (size_t i = 0; i < 8; ++i) {
                header.SetU8(0x0D + i, uint8_t(rng() % 4 == 0 ? 0xFF : rng() % 4));
                rc.isDead[i] = uint8_t(rng() % 5 == 0);
            }
            header.SetU8(0x30, uint8_t(rng() % 3 == 0 ? 8 : rng() % 12));
            header.SetU8(0x32, uint8_t(rng() % 2));
            rc.currentPlayer = int32_t(rng() % 8);
            rc.activePlayer = rng() % 2 == 0;
            rc.replaying = rng() % 8 == 0;
            for (int k = 0; k < 64 && !body.tileVision.empty(); ++k) {  // some cells seen already
                const size_t i = rng() % (body.tileVision.size() / 2);
                body.tileVision[2 * i] = uint8_t(rng());
                body.tileVision[2 * i + 1] = uint8_t(rng() % 4 == 0 ? rng() : 0);
            }
            std::memcpy(vision, body.tileVision.data(), body.tileVision.size());
            std::memcpy(hdr + 0x0D, header.raw.data() + 0x0D, 8);
            hdr[0x30] = header.U8(0x30);
            hdr[0x32] = header.U8(0x32);
            std::memcpy(g + r::kBannedSkills, sc.bannedSkills.data(), sc.bannedSkills.size());
            std::memcpy(g + o::kArtifactBanned, sc.artifactBanned.data(), sc.artifactBanned.size());
            std::memcpy(g + r::kRandomArtifacts, used.data(), used.size());
            ref::CallThis<void>(r::kClearRecords, static_cast<void*>(g));
            recs.clear();
            PutRandomizeState(g, rs, rc);
            for (int p = 0; p < kPlayerCount; ++p) players[size_t(p)].shipyards.clear();
            const uint32_t seed = rng();
            ref::CallCdecl<void>(o::kSrand, seed);
            ls.rng.Seed(seed);

            const int kind = int(rng() % 7);
            ++runs[kind];
            std::string d;
            if (kind == 0) {  // getRandomSpell
                for (int i = 0; i < 70; ++i) {
                    h3::game::SpellInfo& sp = spells[size_t(i)];
                    // GF-GAME-05: a hacked spell table's levels 0, 6, 255 and -1 now and then.
                    static const int32_t kOddLevels[] = {0, 6, 255, -1};
                    sp.level = round % 8 == 0 && rng() % 40 == 0 ? kOddLevels[rng() % 4] : 1 + int32_t(rng() % 5);
                    sp.school = rng() % 5 == 0 ? 0 : 1u << (rng() % 4);
                    std::memcpy(spellTable + 0x88 * i + 0x18, &sp.level, 4);
                    std::memcpy(spellTable + 0x88 * i + 0x1c, &sp.school, 4);
                }
                const uint32_t levelSet = rng() % 32;
                const std::optional<int32_t> ours = RandomSpell(levelSet, sc, rc);
                if (!ours) {
                    ++skipped[kind];
                    // GF-GAME-05: the image on the refused arm must end the game (bitset<5>::test throws).
                    const throwcatch::Outcome o = throwcatch::Classify(
                        [&] { ref::CallThis<int32_t>(r::kRandomSpell, static_cast<void*>(g), levelSet); });
                    ++refusalOutcomes[std::string("getRandomSpell ") + throwcatch::OutcomeName(o)];
                    if (o == throwcatch::Outcome::Returned && bad++ < 8)
                        test::Fail(__FILE__, __LINE__, "getRandomSpell: ours refuses, the image returns");
                    continue;
                }
                const int32_t theirs = ref::CallThis<int32_t>(r::kRandomSpell, static_cast<void*>(g), levelSet);
                if (theirs != *ours) d = std::to_string(theirs) + " vs " + std::to_string(*ours);
                else if (std::memcmp(g + r::kShrines, sc.disabledShrines.data(), 70) != 0) d = "used flags";
            } else if (kind == 1) {  // randomizeUniversity
                const size_t i = rng() % body.cells.size();
                MapCell& c = body.cells[i];
                if (RandomizeUniversity(c, rs, rc) != 0) {
                    ++skipped[kind];
                    // GF-GAME-05: the image on the refused arm (fewer than four skills: bitset<28>::test throws).
                    const throwcatch::Outcome o = throwcatch::Classify([&] {
                        ref::CallThis<void>(r::kUniversity, static_cast<void*>(g), static_cast<void*>(cells + i * kCellSize));
                    });
                    ++refusalOutcomes[std::string("randomizeUniversity ") + throwcatch::OutcomeName(o)];
                    if (o == throwcatch::Outcome::Returned && bad++ < 8)
                        test::Fail(__FILE__, __LINE__, "randomizeUniversity: ours refuses, the image returns");
                    continue;  // nothing changed but the RNG (reseeded next round)
                }
                ref::CallThis<void>(r::kUniversity, static_cast<void*>(g), static_cast<void*>(cells + i * kCellSize));
                if (U32At(cells + i * kCellSize) != c.setup) d = "cell data";
                else d = CompareRandomize(g, rs);
            } else if (kind == 2) {  // initializeCreatureBank
                if (round % 2) {
                    for (size_t b = 0; b < banks.size(); ++b)
                        for (int l = 0; l < 4; ++l) {
                            h3::game::CreatureBankState& m = banks[b].states[l];
                            for (int k = 0; k < 7; ++k) {
                                m.guardType[k] = rng() % 3 == 0 ? -1 : int32_t(rng() % 145);
                                m.guardCount[k] = int32_t(rng() % 60) - (rng() % 10 == 0 ? 30 : 0);
                            }
                            m.chance = uint8_t(rng() % 4 == 0 ? rng() : rng() % 60);
                            m.upgradeChance = uint8_t(rng() % 4 == 0 ? rng() : rng() % 101);
                            for (uint8_t& a : m.artifacts) a = uint8_t(rng() % 5 == 0 ? rng() % 3 : 0);
                            m.rewardType = int32_t(rng() % 150) - 1;
                            m.rewardCount = uint8_t(rng());
                        }
                } else {
                    banks = banksSaved;
                }
                for (size_t b = 0; b < banks.size(); ++b)
                    for (int l = 0; l < 4; ++l) {
                        uint8_t* e = bankTable + 0x190 * b + 0x10 + 0x60 * l;
                        const h3::game::CreatureBankState& m = banks[b].states[l];
                        for (int k = 0; k < 7; ++k) {
                            std::memcpy(e + 4 * k, &m.guardType[k], 4);
                            std::memcpy(e + 0x1c + 4 * k, &m.guardCount[k], 4);
                            std::memcpy(e + 0x38 + 4 * k, &m.resources[k], 4);
                        }
                        std::memcpy(e + 0x54, &m.rewardType, 4);
                        e[0x58] = m.rewardCount;
                        e[0x59] = m.chance;
                        e[0x5a] = m.upgradeChance;
                        std::memcpy(e + 0x5b, m.artifacts, 4);
                    }
                for (int i = 0; i < h3::game::kCreatureCount; ++i) {  // towns and levels: the installed or random
                    h3::game::CreatureInfo& c = creatures[size_t(i)];
                    std::memcpy(&c.town, &crSaved[size_t(0x74 * i)], 4);
                    std::memcpy(&c.level, &crSaved[size_t(0x74 * i + 4)], 4);
                    if (round % 3 == 1) {
                        c.town = int32_t(rng() % 10) - 1;
                        c.level = int32_t(rng() % 7);
                    }
                    std::memcpy(crTable + 0x74 * i, &c.town, 4);
                    std::memcpy(crTable + 0x74 * i + 4, &c.level, 4);
                }
                const int32_t type = int32_t(rng() % h3::game::kCreatureBankCount);
                CreatureBank b;
                if (InitializeCreatureBank(b, type, rc) != 0) {
                    ++skipped[kind];
                    continue;
                }
                std::vector<uint8_t> mem(0x6c, 0);
                for (int k = 0; k < 7; ++k) std::memset(&mem[size_t(4 * k)], 0xFF, 4);  // H3Army(): types −1
                ref::CallFast<void>(r::kInitBank, static_cast<void*>(mem.data()), type);
                const uint8_t* e = mem.data();
                bool same = SameArmy(b.guards, e) && I32At(e + 0x54) == b.rewardType && e[0x58] == b.rewardCount;
                for (size_t k = 0; k < 7; ++k) same = same && I32At(e + 0x38 + 4 * k) == b.resources[k];
                const ImageVec av = Vec(e + 0x5c, 4);
                same = same && av.count == b.artifacts.size();
                for (size_t k = 0; same && k < av.count; ++k) same = I32At(av.At(k, 4)) == b.artifacts[k];
                if (!same) d = "bank of type " + std::to_string(type);
                else if (std::memcmp(g + r::kRandomArtifacts, used.data(), used.size()) != 0) d = "artifact flags";
            } else if (kind == 3) {  // setVisibility
                const int32_t x = int32_t(rng() % uint32_t(size + 8)) - 4, y = int32_t(rng() % uint32_t(size + 8)) - 4;
                const int32_t z = rng() % 16 == 0 ? levels : int32_t(rng() % uint32_t(levels));
                const int32_t player = int32_t(rng() % 12) - 2, radius = int32_t(rng() % 8);
                const uint8_t flag = uint8_t(rng() % 4 == 0);
                TownWorld w;  // setVisibility as randomizeEvents' claim functions reach it (town_setup.h)
                w.constants = &townConstants;
                w.header = &header;
                w.body = &body;
                w.mapWidth = w.mapHeight = size;
                w.records = &recs;
                w.currentPlayer = uint8_t(rc.currentPlayer);
                w.replaying = rc.replaying;
                if (!SetVisibility(x, y, z, player, radius, flag != 0, w)) {
                    ++skipped[kind];
                    continue;
                }
                ref::CallThis<void>(r::kSetVisibility, static_cast<void*>(g), x, y, z, player, radius, int32_t(flag));
            } else if (kind == 4) {  // claimShipyard
                const size_t i = rng() % body.cells.size();
                const int32_t x = int32_t(i % size_t(size)), y = int32_t(i / size_t(size) % size_t(size));
                const int32_t z = int32_t(i / (size_t(size) * size_t(size)));
                const uint32_t point = PackPoint(x, y, z) | (rng() % 2 ? (rng() & 0xC000FC00u) : 0);
                auto owner = [&]() { return rng() % 8 == 0 ? int32_t(0x80 + rng() % 0x7F) - 0x100 : int32_t(rng() % 9) - 1; };
                const int32_t old = owner(), now = owner();
                MapCell& c = body.cells[i];
                c.setup = (c.setup & ~0xFFu) | (uint32_t(old) & 0xFF);
                std::memcpy(cells + i * kCellSize, &c.setup, 4);
                for (int p = 0; p < kPlayerCount; ++p) {  // prefilled lists (in the image's heap)
                    std::vector<uint32_t>& list = players[size_t(p)].shipyards;
                    const size_t n = rng() % 4;
                    for (size_t k = 0; k < n; ++k)
                        list.push_back(rng() % 3 == 0 ? point ^ (rng() & 0xC000FC00u) : rng() & kPointMask);
                    uint8_t* v = g + r::kPlayers + p * r::kPlayerSize + r::kShipyards;
                    if (list.empty()) continue;
                    uint8_t* buf = static_cast<uint8_t*>(ref::CallCdecl<void*>(o::kNew, unsigned(4 * list.size())));
                    std::memcpy(buf, list.data(), 4 * list.size());
                    const uint32_t b = uint32_t(uintptr_t(buf)), e = b + uint32_t(4 * list.size());
                    std::memcpy(v + 4, &b, 4);
                    std::memcpy(v + 8, &e, 4);
                    std::memcpy(v + 12, &e, 4);
                }
                if (ClaimShipyard(point, now, s, rs, rc) != 0) {
                    ++skipped[kind];
                    std::memcpy(cells + i * kCellSize, &c.setup, 4);  // the lists and the vision are reset next round
                    continue;
                }
                ref::CallThis<void>(r::kClaimShipyard, static_cast<void*>(g), point, now);
                if (U32At(cells + i * kCellSize) != c.setup) d = "cell data";
                else d = CompareRandomize(g, rs);
            } else if (kind == 5) {  // claimMine
                const int32_t index = int32_t(rng() % s.mines.size());
                const int32_t owner = rng() % 4 == 0 ? int8_t(s.mines[size_t(index)].owner) : int32_t(rng() % 9) - 1;
                if (ClaimMine(index, owner, s, rs, rc) != 0) {
                    ++skipped[kind];
                    aborted = true;  // the owner differs now
                    continue;
                }
                ref::CallThis<void>(r::kClaimMine, static_cast<void*>(g), index, owner, 0);
                d = CompareLists(s, ls.lists, Vec(ls.fm + 0x10, 12).begin);
            } else {  // claimGenerator
                uint8_t* dw = const_cast<uint8_t*>(Vec(g + 0x4e398, 0x5c).begin);
                const bool allFlagged = rng() % 3 == 0;  // every dwelling the active player's: the victory check
                for (size_t k = 0; k < s.dwellings.size(); ++k)
                    if (allFlagged || rng() % 3 == 0) {
                        s.dwellings[k].owner = allFlagged ? uint8_t(rc.currentPlayer)
                                                          : uint8_t(rng() % 3 == 0 ? 0xFF : rng() % 8);
                        dw[0x5c * k + 0x57] = s.dwellings[k].owner;
                    }
                const int32_t index = int32_t(rng() % s.dwellings.size());
                const int32_t owner = rng() % 3 == 0 ? int8_t(s.dwellings[size_t(index)].owner) : int32_t(rng() % 9) - 1;
                if (ClaimGenerator(index, owner, s, rs, rc) != 0) {
                    ++skipped[kind];
                    for (size_t k = 0; k < s.dwellings.size(); ++k) dw[0x5c * k + 0x57] = s.dwellings[k].owner;
                    continue;  // the owners are put back above; the vision is reset next round
                }
                ref::CallThis<void>(r::kClaimGenerator, static_cast<void*>(g), index, owner);
                d = CompareLists(s, ls.lists, Vec(ls.fm + 0x10, 12).begin);
                if (d.empty() && (hdr[0x78] != header.U8(0x78) || hdr[0x79] != header.U8(0x79))) d = "victory";
            }
            if (d.empty() && std::memcmp(vision, body.tileVision.data(), body.tileVision.size()) != 0) d = "visibility";
            if (d.empty()) d = CompareRecords(g, recs);
            if (d.empty() && !rngtrace::SameRng(o::kRand, ls.rng)) d = "RNG state";
            if (!d.empty()) fail(std::string(kNames[kind]) + ": " + d);
        }
    }
    for (int p = 0; p < kPlayerCount; ++p) g[r::kPlayers + p * r::kPlayerSize + 0x3E] = 0;
    std::memcpy(spellTable, spellSaved.data(), spellSaved.size());
    std::memcpy(crTable, crSaved.data(), crSaved.size());
    std::memcpy(bankTable, bankSaved.data(), bankSaved.size());
    ref::CallThis<void>(r::kClearRecords, static_cast<void*>(g));
    PurgeRefCache("crbanks.txt");
    std::printf("  %d maps:", mapsUsed);
    for (int k = 0; k < 7; ++k) std::printf(" %s %zu (%zu not reproduced)%s", kNames[k], runs[k], skipped[k], k < 6 ? "," : "\n");
    for (const auto& [what, n] : refusalOutcomes) std::printf("  refused, the image %s: %d\n", what.c_str(), n);
    CHECK_EQ(bad, 0);
}

// RNG-G4 (re/tasks/rng.md), the random objects of loadMap's maps: on the sampled user maps x 5 seeds, entrance cells
// of plain objects are made random ones on both sides before initRandomArtifacts: artifacts (type 5) by turns any but
// relic / treasure / minor / major / relic (65..69), monsters (54) by turns any (71) and levels 1..7 (72..75,
// 162..164), with and without a count (setup 0: randomizeEvents' Range(advMapLow, advMapHigh)), resources (79) random
// (76) with and without an amount (setup 0: randomizeEvents draws it). Then initRandomArtifacts, processRandomObjects
// and randomizeEvents on both sides; after each the map state, the lists, the random artifacts' flags and the RNG
// (state and the trace of draws, rngtrace::SameRng) are compared. The random towns and dwellings and the starting
// bonuses run in newMap's tail (Diff_NewMap_UserMaps with the trace on every user map).
TEST(Diff_RngRandomObjects) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    MapStand st(game);
    LoadMapStand ls(st);
    CHECK(ls.Ready());
    if (!ls.Ready()) return;
    const std::vector<h3::game::ArtifactInfo> arts = ImageArtifacts();
    const std::vector<h3::game::CreatureInfo> creatures = ImageCreatureTable();
    std::vector<h3::game::CreatureBankSetup> banks;
    CHECK(ImageBanks(banks));
    h3::game::TownConstants townConstants;
    std::memcpy(&townConstants.visionMargin, At<const void>(r::kVisionMargin), 8);
    uint8_t* g = ls.g;
    ImageGlobals globals;
    static const int32_t kArtKinds[] = {65, 66, 67, 68, 69};
    static const int32_t kMonsterKinds[] = {71, 72, 73, 74, 75, 162, 163, 164};
    int bad = 0, runs = 0, notLoaded = 0;
    std::map<int32_t, int> kinds;
    int noCount = 0, crashAlike = 0, hangAlike = 0;
    int pastGame = 0;  // monoliths whose list lies past the game object (heap memory: the image not run)
    for (size_t mi = 0; mi < maps.size() && bad < 8; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        for (int seedIndex = 0; seedIndex < 5 && bad < 8; ++seedIndex) {
            std::string diff;
            if (ls.Load(gz.Data(), mi, uint32_t(mi * 7717 + 11 + 104729 * seedIndex), &diff) !=
                LoadMapStand::Result::Same) {
                ++notLoaded;
                break;
            }
            const std::string at = name + " seed " + std::to_string(seedIndex) + ": ";
            auto fail = [&](const std::string& what) {
                if (bad++ < 8) test::Fail(__FILE__, __LINE__, at + what);
            };
            // The crafted cells.
            uint8_t* cells = const_cast<uint8_t*>(Ptr(ls.fm + 0xD0));
            std::vector<MapCell>& ourCells = ls.ours.map.body.cells;
            int na = seedIndex, nm = seedIndex * 3, nr = seedIndex;
            for (size_t i = 0; i < ourCells.size(); ++i) {
                MapCell& c = ourCells[i];
                if (!(c.flags & 0x1000)) continue;
                int32_t type = -1;
                if (c.objectType == 5) type = kArtKinds[na++ % 5];
                else if (c.objectType == 54) {
                    type = kMonsterKinds[nm % 8];
                    if (nm++ % 2) c.setup &= ~0xfffu, ++noCount;  // no count: the low 12 bits
                } else if (c.objectType == 79) {
                    type = 76;
                    if (nr++ % 2) c.setup = 0, ++noCount;
                }
                if (type < 0) continue;
                c.objectType = type;
                ++kinds[type];
                uint8_t* e = cells + i * kCellSize;
                std::memcpy(e, &c.setup, 4);
                std::memcpy(e + 0x1E, &c.objectType, 4);
            }
            ArtifactFlags used{};
            std::memcpy(g + r::kRandomArtifacts, used.data(), used.size());
            RandomObjectsContext ctx;
            ctx.body = &ls.ours.map.body;
            ctx.mapWidth = ctx.mapHeight = ls.ours.header.Size();
            ctx.artifacts = &arts;
            ctx.creatures = &creatures;
            ctx.artifactBanned = &ls.ours.scenario.artifactBanned;
            ctx.randomArtifacts = &used;
            ctx.mapKind = ls.mapKind;
            ctx.campaign = *At<uint8_t>(r::kCampaign) != 0;
            ctx.bigCampaignIndex = I32At(g + r::kBigCampaignIndex);
            ctx.rng = &ls.rng;
            ctx.library = &ls.library;
            ctx.resources = &st.rc;
            if (!InitRandomArtifacts(ctx)) {
                fail("initRandomArtifacts not reproduced");
                continue;
            }
            ref::CallThis<void>(r::kInitRandomArts, static_cast<void*>(g));
            if (std::memcmp(g + r::kRandomArtifacts, used.data(), used.size()) != 0) {
                fail("initRandomArtifacts");
                continue;
            }
            MapObjects& s = ls.ours.map.objects;
            {
                Missing missing(ls);
                if (ProcessRandomObjects(s, ctx) != 0) {
                    // The first random entrance cell left in scan order is where ours stopped.
                    std::string where = "?";
                    for (size_t i = 0; i < ourCells.size(); ++i) {
                        const MapCell& c = ourCells[i];
                        if ((c.flags & 0x1000) && ((c.objectType >= 65 && c.objectType <= 76 && c.objectType != 70) ||
                                                   (c.objectType >= 162 && c.objectType <= 164))) {
                            where = "cell " + std::to_string(i) + " type " + std::to_string(c.objectType) +
                                    " subtype " + std::to_string(c.objectSubtype);
                            break;
                        }
                    }
                    // A random artifact when every artifact of its class and of all classes is used or banned: the
                    // original's getRandomArtifactOfLevel loops forever (see RandomArtifactOfLevel). Not run.
                    bool anyFree = false;
                    for (size_t i = 0; i < size_t(h3::game::kArtifactCount) && i < arts.size(); ++i)
                        anyFree = anyFree || (arts[i].disabled == 0 && (arts[i].artClass & h3::map::kArtClassAll) != 0 &&
                                              !ls.ours.scenario.artifactBanned[i]);
                    if (!anyFree && where.find(" type 6") != std::string::npos) {
                        ++hangAlike;
                        std::printf("  %sprocessRandomObjects refused at %s: every artifact banned, the original loops "
                                    "forever\n",
                                    at.c_str(), where.c_str());
                        break;
                    }
                    const uint32_t fault = throwcatch::CallGuarded(
                        [&] { ref::CallThis<void>(r::kProcessRandom, static_cast<void*>(g)); });
                    if (fault != 0) {
                        ++crashAlike;
                        std::printf("  %sprocessRandomObjects refused at %s, the image faulted (%08x)\n", at.c_str(),
                                    where.c_str(), fault);
                        break;
                    }
                    fail("processRandomObjects not reproduced at " + where + " (mapKind " + std::to_string(ls.mapKind) +
                         ")");
                    continue;
                }
                ref::CallThis<void>(r::kProcessRandom, static_cast<void*>(g));
                diff = CompareMapState(ls);
                if (diff.empty() && std::memcmp(g + r::kRandomArtifacts, used.data(), used.size()) != 0)
                    diff = "random artifacts";
                if (diff.empty()) diff = missing.Compare();
                if (diff.empty() && !rngtrace::SameRng(o::kRand, ls.rng)) diff = "RNG (" + rngtrace::LastReport() + ")";
            }
            if (!diff.empty()) {
                fail("processRandomObjects: " + diff);
                continue;
            }
            // randomizeEvents from a plain state (no humans, no records).
            std::array<PlayerState, kPlayerCount> players{};
            ResetPlayers(players);
            ObjectLists lists;
            std::vector<ShroudRecord> recs;
            std::vector<std::string> messages;
            RandomizeContext rc;
            rc.objects = ctx;
            rc.spells = &ls.traits->spells;
            rc.banks = &banks;
            rc.header = &ls.ours.header;
            rc.townConstants = &townConstants;
            rc.currentPlayer = 0;
            rc.messages = &messages;
            RandomizeState rs;
            rs.lists = &lists;
            rs.players = &players;
            rs.records = &recs;
            rs.scenario = &ls.ours.scenario;
            ref::CallThis<void>(r::kClearRecords, static_cast<void*>(g));
            PutRandomizeState(g, rs, rc);
            g_messages.clear();
            int64_t stoppedAt = -1;
            rs.stoppedAt = &stoppedAt;
            if (RandomizeEvents(s, rs, rc) != 0) {
                const MapCell* c = stoppedAt >= 0 ? &ourCells[size_t(stoppedAt)] : nullptr;
                const std::string where = "cell " + std::to_string(stoppedAt) + " type " +
                                          std::to_string(c ? c->objectType : -1) + " subtype " +
                                          std::to_string(c ? c->objectSubtype : -1) + " data " +
                                          std::to_string(c ? c->setup : 0);
                // A monolith whose subtype's list lies past the game object (one-way exits from subtype 13, two-way
                // from 21: game+0x4e67c + 0x10 * slot): the original pushes into whatever the heap holds after the
                // game - here the memory after the stand's buffer, other in every test order (in a chain it held a
                // vector that took the push, alone the image faulted). Not run.
                if (c && (c->objectType == 44 || c->objectType == 45)) {
                    const int64_t slot = (c->objectType == 44 ? 8 : 0) + int64_t(c->objectSubtype);
                    if (0x4e67c + 0x10 * slot + 12 > int64_t(a::kGameSize)) {
                        ++pastGame;
                        break;
                    }
                }
                const uint32_t fault = throwcatch::CallGuarded(
                    [&] { ref::CallThis<void>(r::kRandomizeEvents, static_cast<void*>(g)); });
                if (fault != 0) {
                    ++crashAlike;
                    std::printf("  %srandomizeEvents refused at %s, the image faulted (%08x)\n", at.c_str(),
                                where.c_str(), fault);
                    break;
                }
                fail("randomizeEvents not reproduced at " + where);
                continue;
            }
            ref::CallThis<void>(r::kRandomizeEvents, static_cast<void*>(g));
            diff = CompareMapState(ls);
            if (diff.empty()) diff = CompareLists(s, ls.lists, Vec(ls.fm + 0x10, 12).begin);
            if (diff.empty()) diff = CompareRandomize(g, rs);
            if (diff.empty() && messages != g_messages) diff = "messages";
            if (diff.empty() && !rngtrace::SameRng(o::kRand, ls.rng)) diff = "RNG (" + rngtrace::LastReport() + ")";
            if (!diff.empty()) {
                fail("randomizeEvents: " + diff);
                continue;
            }
            ++runs;
        }
    }
    ref::CallThis<void>(r::kClearRecords, static_cast<void*>(g));
    PurgeRefCache("crbanks.txt");
    std::printf("  %d map runs (%d maps not loaded alike); crafted cells by type:", runs, notLoaded);
    for (const auto& e : kinds) std::printf(" %d:%d", e.first, e.second);
    std::printf("; %d without a count or amount\n", noCount);
    std::printf("  %d map runs stopped at a monolith whose list lies past the game object (the image not run)\n",
                pastGame);
    CHECK(runs > 0);
    CHECK_EQ(bad, 0);
}
