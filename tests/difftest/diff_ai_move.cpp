// Diff tests of the computer player's choice of where its heroes go and of their moves (h3/adv/ai_move.*): on the
// test maps game::newMap runs on both sides and rounds follow with a random computer player (ai_turn_stand.h): the
// danger zones of the enemies (aiMarkDangerZones), then aiChooseDestination of one of its heroes (with or without the
// danger map, the spells and the exploring mode, a random previous destination); philAI's moveHero and
// determineHeroToMove with the adventure manager's side as a test model (ai_move_stand.h); attemptTeleport,
// checkMoveSpell and aiBuildShip on random ways. The image's window calls go to no-op thunks.
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/ai_move_stand.h"
#include "difftest/image_timed.h"
#include "difftest/throw_catch.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/sodsp_fusion.h"
#include "h3/adv/adv_step.h"
#include "h3/adv/ai_creatures.h"
#include "h3/adv/ai_move.h"
#include "h3/adv/object_visit.h"
#include "h3/core/refusal.h"
#include "h3/res/build_map.h"

using namespace aiturn;

namespace {
// AI-02: advManager::teleportTo's updateRadar(1, 1, 0, 0, 0) call (GOG 0x41dd60: teleportTo + 0x430), thiscall.
constexpr uint32_t kTeleportRadarCall = 0x430;
int g_teleportRadars = 0;
void __fastcall ImgTeleportRadar(void*, void*, int, int, int, int, int) { ++g_teleportRadars; }
// BT2-A2 / BT2-B2: mouseManager::hidePointer (GOG 0x50d540; attemptStep's inlined considerHidingMouse at attemptStep +
// 0x4a, GOG 0x42fc9a) and showPointer(0) (GOG 0x50d5b0; the outer moveHero's inlined restoreMouse at +0x5a6, GOG
// 0x526796) recorded with g_completeDrawEnabled; each sets the mouse manager's hidden flag (+0x68) as the real ones do.
constexpr ref::Addr kHidePointer = {0x50d740, 0};  // showPointer: the stand's kRestoreMouse patch
constexpr ref::Addr kCompleteDrawEnabled = {0x698a10, 0};
constexpr uint32_t kHidePointerCall = 0x4a;
std::vector<std::string> g_imageMouse;
void __fastcall ImgHidePointer(uint8_t* mouse, void*) {
    g_imageMouse.push_back("hide " + std::to_string(*At<int32_t>(kCompleteDrawEnabled)));
    mouse[0x68] = 1;
}
void ImgShowPointer(uint8_t* mouse, int32_t) {
    g_imageMouse.push_back("show " + std::to_string(*At<int32_t>(kCompleteDrawEnabled)));
    mouse[0x68] = 0;
}
// SP-23: teleportTo's sendMapChange(CMCTeleportHero) call (GOG 0x41d990: teleportTo + 0x60), the change in ecx.
constexpr uint32_t kTeleportSendCall = 0x60;
constexpr ref::Addr kSendMapChange = {0x481cb0, 0};
std::vector<std::vector<uint8_t>> g_imageChanges;
void __fastcall ImgSendMapChange(const uint8_t* msg) {
    uint32_t size;
    std::memcpy(&size, msg + 0xc, 4);
    g_imageChanges.emplace_back(msg, msg + size);
}
// GF-NETSTUB-22: moveHero's inlined sendMapChange(CMCMoveHero): its transmitRemoteData call (GOG 0x48101a: moveHero
// + 0xa3a; fastcall msg, 0x7f, then two stack arguments), reached only with adventure control and g_remoteOn. The
// message's byte +0x1b and the point's unused bits (getLocation fills the bit fields of an uninitialised local) are
// the original's stack: recorded as 0 (ours sends 0 there).
constexpr uint32_t kMoveTransmitCall = 0xa3a;
constexpr ref::Addr kTransmitRemote = {0x5549e0, 0};
int32_t __fastcall ImgMoveTransmit(const uint8_t* msg, int32_t, int32_t, int32_t) {
    constexpr size_t kGarbageAt = 0x1b, kPointAt = 0x17;
    ImgSendMapChange(msg);
    std::vector<uint8_t>& m = g_imageChanges.back();
    if (m.size() > kGarbageAt) {
        m[kGarbageAt] = 0;
        uint32_t point;
        std::memcpy(&point, m.data() + kPointAt, sizeof point);
        point &= h3::adv::kPointMask;
        std::memcpy(m.data() + kPointAt, &point, sizeof point);
    }
    return 1;
}

// executive::callManager(manager) in town::view (coverage round 22): the town screen, not run.
void __fastcall NoCallManager(void*, void*, void*) {}

// The boats game::createBoat made since `before` (its show-boat records).
int ShowBoatRecords(const NewMapGame& game, size_t before) {
    int n = 0;
    for (size_t i = before; i < game.playRecords.size(); ++i) n += game.playRecords[i].kind == PlayRecord::kShowBoat;
    return n;
}

std::string CheckConstants() {
    if (*At<float>(ref::Addr{0x63ac78, 0}) != 1.5f) return "the target's factor 1.5f";
    if (*At<double>(ref::Addr{0x63a698, 0}) != 100.0) return "100.0";
    return {};
}

struct Image16 {
    uint8_t b[16] = {};
};

}  // namespace

TEST(Diff_AiChooseDestination) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    {
        const std::string c = CheckConstants();
        if (!c.empty()) test::Fail(__FILE__, __LINE__, c);
    }
    nmtest::Session session(s);
    Patches patches;
    AddBuildPatches(patches);
    AddMovePatches(patches);
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    Globals globals;
    nmtest::Saved<uint32_t> savedSearch(kSearchGlobal);
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, chosen = 0, refused = 0, dangerCells = 0, withDanger = 0, withSpells = 0, unblocked = 0;
    int kept = 0, moved = 0, critical = 0, garrisonHeroes = 0;
    std::mt19937 r22(2222);  // coverage round 22's Sanctuary cases (their own stream)
    int sanctuaries = 0;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 211, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        std::vector<uint8_t> imageSearch(0x70, 0);
        ref::CallThis<void>(kSearchCtor, static_cast<void*>(imageSearch.data()));
        ref::CallThis<void>(kSearchInit, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = uint32_t(uintptr_t(imageSearch.data()));
        std::string result;
        const int rounds = test::Full() ? 8 : 4;
        for (int round = 0; round < rounds && result.empty(); ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            if (!StepOutOfTowns(game, g, rd.p, s, run, r)) {
                result = "-a hero's step not reproduced";
                break;
            }
            RandomDestinations(game, g, r);
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) {
                result = prep;
                break;
            }
            SetCurrent(g, rd.p);
            World w;
            MakeWorld(w, s, av, run, game, g, rd, rd.p, globals.oneUse);
            h3::adv::SearchArray search;
            h3::adv::InitSearch(search, w.sw);
            h3::adv::MoveWorld mw;
            mw.dest = &w.dw;
            mw.search = &search;
            // A hero of the player on the map.
            std::vector<int> ids;
            const PlayerState& ps = game.players[size_t(rd.p)];
            for (int k = 0; k < ps.heroCount && k < 8; ++k)
                if (ps.heroes[size_t(k)] >= 0 && game.heroes[size_t(ps.heroes[size_t(k)])].isVisible)
                    ids.push_back(ps.heroes[size_t(k)]);
            if (ids.empty()) continue;
            const int hero = ids[r() % ids.size()];
            // Coverage round 22 (its own stream): one choice in four puts the hero on a Sanctuary's entrance (the
            // image's restoreCell, the position, obscureCell; ours the same) and asks with no earlier destination:
            // unblockLith finds the Sanctuary under the hero and puts it back (GOG 0x42e6c0).
            bool onSanctuary = false;
            if (r22() % 4 == 0) {
                const auto& body = game.map.map.body;
                std::vector<std::array<int32_t, 3>> entrances;
                for (int32_t z = 0; z <= int32_t(body.underground); ++z)
                    for (int32_t y = 0; y < body.size; ++y)
                        for (int32_t x = 0; x < body.size; ++x) {
                            const MapCell& c = body.cells[size_t((int64_t(z) * body.size + y) * body.size + x)];
                            if (c.objectType != 0x50) continue;
                            const std::optional<bool> trigger = h3::adv::CellIsTrigger(game, c);
                            if (trigger && *trigger) entrances.push_back({x, y, z});
                        }
                if (!entrances.empty()) {
                    const std::array<int32_t, 3> e = entrances[r22() % entrances.size()];
                    HeroState& h = game.heroes[size_t(hero)];
                    uint8_t* he = nmtest::HeroAt(g, hero);
                    ref::CallThis<void>(kRestore, static_cast<void*>(he));
                    const int16_t p[3] = {int16_t(e[0]), int16_t(e[1]), int16_t(e[2])};
                    std::memcpy(he, p, 6);
                    ref::CallThis<void>(kObscure, static_cast<void*>(he), 0x22, hero);
                    if (h3::adv::RestoreCell(h, w.sw) != 0) return "-restoreCell";
                    h.x = int16_t(e[0]);
                    h.y = int16_t(e[1]);
                    h.z = int16_t(e[2]);
                    if (h3::adv::ObscureCell(h, w.sw) != 0) return "-obscureCell";
                    onSanctuary = true;
                    ++sanctuaries;
                }
            }
            const size_t boatsBefore = game.map.map.objects.boats.size();
            rd.Seed(r);
            // The danger zones.
            const size_t cells = size_t(game.map.map.body.underground + 1) * size_t(w.sw.mapWidth) * size_t(w.sw.mapHeight);
            std::vector<int32_t> ourDanger(cells, 0), theirDanger(cells, 0);
            if (h3::adv::AiMarkDangerZones(mw, hero, ourDanger) != 0) {
                ++refused;
                result = "-aiMarkDangerZones not reproduced";
                break;
            }
            if (!Guarded([&] {
                    ref::CallFast<void>(kMarkDanger, static_cast<void*>(nmtest::HeroAt(g, hero)),
                                        static_cast<void*>(theirDanger.data()));
                })) {
                result = "round " + std::to_string(round) + ": aiMarkDangerZones faulted in the image";
                break;
            }
            for (size_t i = 0; i < cells; ++i) dangerCells += ourDanger[i] != 0;
            if (ourDanger != theirDanger) {
                size_t i = 0;
                while (ourDanger[i] == theirDanger[i]) ++i;
                result = "round " + std::to_string(round) + " hero " + std::to_string(hero) + ": danger at " +
                         std::to_string(i) + " " + std::to_string(theirDanger[i]) + "/" + std::to_string(ourDanger[i]);
                break;
            }
            if (r() % 2) {  // the danger map on the searches (moveHero's setDangerZones)
                search.dangerMap = &ourDanger;
                nmtest::Put32(imageSearch.data() + 0x6c, uint32_t(uintptr_t(theirDanger.data())));
                ++withDanger;
            }
            // aiChooseDestination with a random earlier destination.
            const bool spells = r() % 3 == 0, explore = r() % 4 == 0;
            withSpells += spells;
            const int32_t maxDistance = r() % 3 ? 0x7fff : int32_t(1000 + r() % 4000);
            h3::adv::HeroDestination best;
            int32_t bestRaw = int32_t(r() % 20000) - 2000;
            if (r() % 2) {
                best.point = h3::adv::MakePoint(-1, 0, 0);
            } else {
                const HeroState& hh = game.heroes[size_t(hero)];
                const int32_t size = game.map.map.body.size;
                best.point = h3::adv::MakePoint(std::clamp(hh.x + int32_t(r() % 9) - 4, 0, size - 1),
                                                std::clamp(hh.y + int32_t(r() % 9) - 4, 0, size - 1), hh.z);
                best.value = int32_t(r() % 3) == 0 ? 0 : int32_t(r() % 5000);
                best.moveCost = int32_t(r() % 3000);
            }
            best.isNearby = uint8_t(r() % 2);
            best.isCritical = uint8_t(r() % 2);
            if (onSanctuary) best.point = h3::adv::MakePoint(-1, 0, 0);
            Image16 theirBest;
            std::memcpy(theirBest.b, &best.point, 4);
            std::memcpy(theirBest.b + 4, &best.value, 4);
            std::memcpy(theirBest.b + 8, &best.moveCost, 4);
            theirBest.b[0xc] = best.isNearby;
            theirBest.b[0xd] = best.isCritical;
            int32_t theirRaw = bestRaw;
            const uint32_t before = best.point;
            const std::optional<int32_t> ours =
                h3::adv::AiChooseDestination(mw, hero, maxDistance, best, bestRaw, spells, explore);
            if (!ours) {
                ++refused;
                result = "-aiChooseDestination not reproduced";
                break;
            }
            int32_t theirs = 0;
            if (!Guarded([&] {
                    theirs = ref::CallFast<int32_t>(kChoose, static_cast<void*>(nmtest::HeroAt(g, hero)), maxDistance,
                                                    static_cast<void*>(theirBest.b), static_cast<void*>(&theirRaw),
                                                    uint32_t(spells), uint32_t(explore));
                })) {
                result = "round " + std::to_string(round) + ": aiChooseDestination faulted in the image";
                break;
            }
            nmtest::Put32(imageSearch.data() + 0x6c, 0);
            AdoptNewBoats(game, g, boatsBefore);
            ++chosen;
            kept += h3::adv::SamePoint(before, best.point);
            moved += !h3::adv::SamePoint(before, best.point);
            critical += best.isCritical;
            unblocked += h3::adv::PointX(before) == 0x3ff && h3::adv::PointX(best.point) != 0x3ff;
            std::string d;
            if (theirs != *ours) d = "raw value " + std::to_string(theirs) + "/" + std::to_string(*ours);
            if (d.empty() && (((h3mtest::U32At(theirBest.b) ^ best.point) & h3::adv::kPointMask) != 0 ||
                              h3mtest::I32At(theirBest.b + 4) != best.value ||
                              h3mtest::I32At(theirBest.b + 8) != best.moveCost || theirBest.b[0xc] != best.isNearby ||
                              theirBest.b[0xd] != best.isCritical))
                d = "best point (" + std::to_string(h3mtest::I32At(theirBest.b) & 0x3ff) + ", " +
                    std::to_string((h3mtest::I32At(theirBest.b) >> 16) & 0x3ff) + ") value " +
                    std::to_string(h3mtest::I32At(theirBest.b + 4)) + " cost " +
                    std::to_string(h3mtest::I32At(theirBest.b + 8)) + " nearby " + std::to_string(theirBest.b[0xc]) +
                    " / ours (" + std::to_string(h3::adv::PointX(best.point)) + ", " +
                    std::to_string(h3::adv::PointY(best.point)) + ") value " + std::to_string(best.value) + " cost " +
                    std::to_string(best.moveCost) + " nearby " + std::to_string(best.isNearby);
            if (d.empty() && theirRaw != bestRaw) d = "best raw value " + std::to_string(theirRaw) + "/" + std::to_string(bestRaw);
            if (d.empty()) d = rd.Compare(run, 0);
            if (!d.empty())
                result = "round " + std::to_string(round) + " player " + std::to_string(rd.p) + " hero " +
                         std::to_string(hero) + (spells ? " (spells)" : "") + (explore ? " (explore)" : "") + ": " + d;
        }
        ref::CallThis<void>(kSearchClose, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = savedSearch.v;
        return result;
    });
    std::printf("  %d maps after newMap; %d choices (%d with spells, %d with the danger map), %d not reproduced; %d "
                "cells in danger; %d kept, %d moved (%d unblocked), %d critical\n",
                maps0, chosen, withSpells, withDanger, refused, dangerCells, kept, moved, unblocked, critical);
    std::printf("  heroes put on a Sanctuary's entrance (cov22) %d\n", sanctuaries);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(chosen > 100 && withSpells > 20 && withDanger > 30 && dangerCells > 1000 && moved > 50);
    CHECK_EQ(bad, 0);
}

namespace {

// AI-21: the return address of the _CxxThrowException call in std::bitset's range error (GOG 0x434ad0, called by
// type_AI_creature_swapper::getAlignments' inlined normalizeAlignment at GOG 0x42c0a9 / 0x42c0ce).
constexpr uint32_t kBitsetThrowReturn = 0x434b98;

// AI-11's synthetic objects: a cell made an entrance of `type` on both sides (the cell's setup, flags, type and
// subtype; the image's at NewfullMap+0xD0, kCellSize each).
void PutObjectCell(NewMapGame& game, uint8_t* g, size_t ci, const MapCell& c) {
    MapCell& ours = game.map.map.body.cells[ci];
    ours.setup = c.setup;
    ours.flags = c.flags;
    ours.objectType = c.objectType;
    ours.objectSubtype = c.objectSubtype;
    uint8_t* ic = const_cast<uint8_t*>(h3mtest::Ptr(g + h3mtest::o::kFullMap + 0xD0)) + ci * h3::map::kCellSize;
    std::memcpy(ic, &c.setup, 4);
    std::memcpy(ic + 0x0c, &c.flags, 2);
    std::memcpy(ic + 0x1e, &c.objectType, 4);
    std::memcpy(ic + 0x22, &c.objectSubtype, 2);
}

constexpr uint16_t kEntranceFlag = 0x1000;  // a cell's object entrance (H3API entranceTile)

// The game's object vectors AI-11 edits (game offset of the VC6 vector, record size).
constexpr uint32_t kMinesVec = 0x4e388, kGarrisonsVec = 0x4e3a8, kDwellingsVec = 0x4e398;
constexpr size_t kMineSize = 0x40, kGarrisonSize = 0x40, kDwellingSize = 0x5c;
constexpr size_t kDwellingPoint = 0x54, kDwellingOwner = 0x57;
uint8_t* ImageRecord(uint8_t* g, uint32_t vec, size_t elem, size_t i) {
    const h3mtest::ImageVec v = h3mtest::Vec(g + vec, elem);
    return i < v.count ? const_cast<uint8_t*>(v.At(i, elem)) : nullptr;
}

}  // namespace

// AI-11 (re/tasks/ai.md): aiChooseDestination with a synthetic object of every type 0..231 in turn near the chosen
// hero (Chebyshev distance 1, 5 or 20 cells; the cell's subtype and setup from an entrance of that type elsewhere on
// the map, else an index into the type's record list - black boxes, black markets, creature banks, garrisons, mines,
// seer huts, universities - or a dwelling record moved onto the cell; types with neither are skipped), its owner
// one of none / the player / an ally / an enemy where the record has one (dwellings, mines and lighthouses,
// garrisons, shipyards), guarded half the time by a copy of one of the map's monsters on a neighbouring cell. The
// round's state and the hero are Diff_AiChooseDestination's; compared: the raw value, the best destination, the
// RNG (netValueOfLocation's random(1, 25) per candidate pins the candidate list) and the whole state after.
TEST(Diff_AiChooseDestinationObjects) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    nmtest::Session session(s);
    Patches patches;
    AddBuildPatches(patches);
    AddMovePatches(patches);
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    Globals globals;
    nmtest::Saved<uint32_t> savedSearch(kSearchGlobal);
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, chosen = 0, refused = 0, picked = 0, guarded = 0, noRecords = 0, noHost = 0;
    int garrisonHeroes = 0, bare = 0, endlessProven = 0, throwsProven = 0, faultsProven = 0, clearedEntrances = 0;
    int32_t nextType = 0;  // the object types in turn over the maps
    std::map<int32_t, int> byType, refusedByType;
    std::map<std::string, int> owners;  // the owner variants made
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 0xa11, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        std::vector<uint8_t> imageSearch(0x70, 0);
        ref::CallThis<void>(kSearchCtor, static_cast<void*>(imageSearch.data()));
        ref::CallThis<void>(kSearchInit, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = uint32_t(uintptr_t(imageSearch.data()));
        std::string result;
        MapBody& body = game.map.map.body;
        MapObjects& objects = game.map.map.objects;
        const int rounds = test::Full() ? 32 : 12;
        for (int round = 0; round < rounds && result.empty(); ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            if (!StepOutOfTowns(game, g, rd.p, s, run, r)) {
                result = "-a hero's step not reproduced";
                break;
            }
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) {
                result = prep;
                break;
            }
            SetCurrent(g, rd.p);
            std::vector<int> ids;
            const PlayerState& ps = game.players[size_t(rd.p)];
            for (int k = 0; k < ps.heroCount && k < 8; ++k)
                if (ps.heroes[size_t(k)] >= 0 && game.heroes[size_t(ps.heroes[size_t(k)])].isVisible)
                    ids.push_back(ps.heroes[size_t(k)]);
            if (ids.empty()) continue;
            const int hero = ids[r() % ids.size()];
            const HeroState& hh = game.heroes[size_t(hero)];
            // The object's cell: plain land (no object, not water or rock) at the distance from the hero.
            const int32_t size = body.size;
            static const int32_t kDistances[] = {1, 5, 20};
            const int firstDistance = int(r() % 3);
            int32_t dist = 0;
            auto cellIndex = [&](int32_t x, int32_t y, int32_t z) {
                return size_t((int64_t(z) * size + y) * size + x);
            };
            auto plain = [&](int32_t x, int32_t y, int32_t z) {
                if (x < 0 || y < 0 || x >= size || y >= size) return false;
                const MapCell& c = body.cells[cellIndex(x, y, z)];
                return c.objectType == 0 && c.terrain < 8 && (c.flags & 0xff00) == 0 && c.draws.empty();
            };
            std::vector<std::array<int32_t, 2>> ring;
            for (int k = 0; k < 3 && ring.empty(); ++k) {  // the drawn distance, else the next ones
                dist = kDistances[(firstDistance + k) % 3];
                for (int32_t dy = -dist; dy <= dist; ++dy)
                    for (int32_t dx = -dist; dx <= dist; ++dx)
                        if (std::max(std::abs(dx), std::abs(dy)) == dist && plain(hh.x + dx, hh.y + dy, hh.z))
                            ring.push_back({hh.x + dx, hh.y + dy});
            }
            if (ring.empty()) {
                ++noHost;
                continue;
            }
            const std::array<int32_t, 2> at = ring[r() % ring.size()];
            const size_t ci = cellIndex(at[0], at[1], hh.z);
            const int32_t type = nextType++ % 232;
            MapCell c = body.cells[ci];
            c.objectType = type;
            // A donor entrance of the type on this map (its records are the map's own), else a record index.
            std::vector<size_t> donors;
            for (size_t i = 0; i < body.cells.size(); ++i)
                if (body.cells[i].objectType == type && (body.cells[i].flags & kEntranceFlag)) donors.push_back(i);
            int32_t dwelling = -1;  // the dwelling record moved onto the cell (types 17, 20)
            auto index = [&](size_t n) { return n ? std::optional<uint32_t>(uint32_t(r() % n)) : std::nullopt; };
            std::optional<uint32_t> setup;
            if (type == 17 || type == 20) {
                // generator lookup by the entrance point: one of the map's dwellings moved here (both sides).
                const h3mtest::ImageVec v = h3mtest::Vec(g + kDwellingsVec, kDwellingSize);
                if (!objects.dwellings.empty() && v.count == objects.dwellings.size()) {
                    dwelling = int32_t(r() % objects.dwellings.size());
                    setup = 0;
                    if (!donors.empty()) {
                        const MapCell& dc = body.cells[donors[r() % donors.size()]];
                        c.objectSubtype = dc.objectSubtype;
                        c.setup = dc.setup;
                        c.flags = dc.flags;
                    } else {
                        c.objectSubtype = int16_t(r() % 8);
                        c.setup = 0;
                        c.flags = uint16_t(c.flags | kEntranceFlag);
                    }
                }
            } else if (!donors.empty()) {
                const MapCell& dc = body.cells[donors[r() % donors.size()]];
                c.objectSubtype = dc.objectSubtype;
                c.setup = dc.setup;
                c.flags = dc.flags;
                setup = c.setup;
            } else {
                switch (type) {
                case 6: setup = index(std::min<size_t>(objects.blackBoxes.size(), 0x400)); break;
                case 7: setup = index(game.lists.blackMarkets.size()); break;
                case 16: case 24: case 25: case 84: case 85:
                    if (const auto i = index(std::min<size_t>(game.lists.creatureBanks.size(), 0x1000))) setup = *i << 13;
                    break;
                case 33: case 219: setup = index(objects.garrisons.size()); break;
                case 42: case 53: case 220: setup = index(objects.mines.size()); break;
                case 83: setup = index(objects.seerHuts.size()); break;
                case 8: setup = index(objects.boats.size()); break;          // the boat's record
                case 215: setup = index(objects.questGuards.size()); break;  // the quest guard's record
                case 103: setup = index(game.lists.gates.exits.size()); break;  // the gate's exit slot
                case 104:
                    if (const auto i = index(std::min<size_t>(game.lists.universities.size(), 0x1000))) setup = *i << 13;
                    break;
                default: break;
                }
                const bool listed = type == 6 || type == 7 || type == 16 || type == 24 || type == 25 || type == 84 ||
                                    type == 85 || type == 33 || type == 219 || type == 42 || type == 53 ||
                                    type == 220 || type == 83 || type == 104 || type == 8 || type == 215 ||
                                    type == 103;
                if (!setup && !listed) {
                    setup = uint32_t(r() % 4);  // a type valued from the cell alone: a bare setup
                    ++bare;
                }
                if (setup) {
                    c.objectSubtype = int16_t(r() % 8);
                    c.setup = *setup;
                    c.flags = uint16_t(c.flags | kEntranceFlag);
                }
            }
            if (!setup) {
                ++noRecords;
                continue;
            }
            // The owner variant where the record has one.
            const int8_t teamOf = int8_t(game.map.header.U8(0x0d + size_t(rd.p)));
            std::vector<int32_t> allies, enemies;
            for (int q = 0; q < 8; ++q) {
                if (q == rd.p) continue;
                (int8_t(game.map.header.U8(0x0d + size_t(q))) == teamOf ? allies : enemies).push_back(q);
            }
            const int variant = int(r() % 4);
            int32_t owner = -1;
            std::string kind = "none";
            if (variant == 1) owner = rd.p, kind = "self";
            if (variant == 2 && !allies.empty()) owner = allies[r() % allies.size()], kind = "ally";
            if (variant == 3 && !enemies.empty()) owner = enemies[r() % enemies.size()], kind = "enemy";
            auto setOwner = [&](uint8_t& ours, uint8_t* image) {
                ours = uint8_t(owner);
                if (image) *image = uint8_t(owner);
                ++owners[kind];
            };
            if (dwelling >= 0) {
                h3::map::Dwelling& d = objects.dwellings[size_t(dwelling)];
                uint8_t* rec = ImageRecord(g, kDwellingsVec, kDwellingSize, size_t(dwelling));
                // AI-21: the entrance the record leaves is cleared on both sides. Left as it was, a later valuation
                // of it finds no record there and the original reads the generator before the vector (heap bytes:
                // ours refuses, ai_event.cpp Generator; the image faulted in one full run and returned 1077252 in
                // another on the same case).
                if (d.x < size && d.y < size && d.z <= body.underground) {
                    const size_t oi = cellIndex(d.x, d.y, d.z);
                    MapCell oc = body.cells[oi];
                    if ((oc.objectType == 17 || oc.objectType == 20) && (oc.flags & kEntranceFlag)) {
                        oc.objectType = 0;
                        oc.objectSubtype = 0;
                        oc.setup = 0;
                        oc.flags = uint16_t(oc.flags & ~kEntranceFlag);
                        PutObjectCell(game, g, oi, oc);
                        ++clearedEntrances;
                    }
                }
                d.x = uint8_t(at[0]);
                d.y = uint8_t(at[1]);
                d.z = uint8_t(hh.z);
                rec[kDwellingPoint] = d.x;
                rec[kDwellingPoint + 1] = d.y;
                rec[kDwellingPoint + 2] = d.z;
                setOwner(d.owner, rec + kDwellingOwner);
            } else if ((type == 42 || type == 53 || type == 220) && c.setup < objects.mines.size()) {
                setOwner(objects.mines[c.setup].owner, ImageRecord(g, kMinesVec, kMineSize, c.setup));
            } else if ((type == 33 || type == 219) && c.setup < objects.garrisons.size()) {
                setOwner(objects.garrisons[c.setup].owner, ImageRecord(g, kGarrisonsVec, kGarrisonSize, c.setup));
            } else if (type == 87) {  // the shipyard's owner: the setup's low byte
                c.setup = (c.setup & ~0xffu) | uint8_t(owner);
                ++owners[kind];
            }
            PutObjectCell(game, g, ci, c);
            // A guard half the time: one of the map's monsters copied onto a plain neighbour.
            if (r() % 2) {
                std::vector<size_t> monsters;
                for (size_t i = 0; i < body.cells.size(); ++i)
                    if (body.cells[i].objectType == 54 && (body.cells[i].flags & kEntranceFlag)) monsters.push_back(i);
                std::vector<size_t> beside;
                for (int32_t dy = -1; dy <= 1; ++dy)
                    for (int32_t dx = -1; dx <= 1; ++dx)
                        if ((dx || dy) && plain(at[0] + dx, at[1] + dy, hh.z) &&
                            !(at[0] + dx == hh.x && at[1] + dy == hh.y))
                            beside.push_back(cellIndex(at[0] + dx, at[1] + dy, hh.z));
                if (!monsters.empty() && !beside.empty()) {
                    const MapCell& mc = body.cells[monsters[r() % monsters.size()]];
                    const size_t ni = beside[r() % beside.size()];
                    MapCell m = body.cells[ni];
                    m.objectType = mc.objectType;
                    m.objectSubtype = mc.objectSubtype;
                    m.setup = mc.setup;
                    m.flags = mc.flags;
                    PutObjectCell(game, g, ni, m);
                    ++guarded;
                }
            }
            World w;
            MakeWorld(w, s, av, run, game, g, rd, rd.p, globals.oneUse);
            h3::adv::SearchArray search;
            h3::adv::InitSearch(search, w.sw);
            h3::adv::MoveWorld mw;
            mw.dest = &w.dw;
            mw.search = &search;
            const size_t boatsBefore = objects.boats.size();
            rd.Seed(r);
            const int32_t maxDistance = r() % 2 ? 0x7fff : int32_t(400 + dist * 200);
            h3::adv::HeroDestination best;
            best.point = h3::adv::MakePoint(-1, 0, 0);
            int32_t bestRaw = int32_t(r() % 20000) - 2000;
            Image16 theirBest;
            std::memcpy(theirBest.b, &best.point, 4);
            std::memcpy(theirBest.b + 4, &best.value, 4);
            std::memcpy(theirBest.b + 8, &best.moveCost, 4);
            int32_t theirRaw = bestRaw;
            h3::refusal::Clear();
            const int endlessBefore = h3::adv::EndlessSwapCount(), throwsBefore = h3::adv::SwapThrowCount();
            const std::optional<int32_t> ours = h3::adv::AiChooseDestination(mw, hero, maxDistance, best, bestRaw, false, false);
            if (!ours) {
                // AI-21: the image is called with a time limit (image_timed.h) and its creature swap steps recorded.
                // Most refusals are the endless doSwap of valueOfTown's reinforcement estimate (AiSwapValue:
                // type_AI_creature_swapper::doBestSwap never ends, re/notes/ai_refusal_sweep.md row 1): the image's
                // loop must come back to a state of its own (the recorder stops it there) through the very states and
                // values ours saw before it said endless. Anything else (the image returns, faults or runs past the
                // limit) is reported. The image is stopped inside the call, so the map ends here either way.
                const bool endless = h3::adv::EndlessSwapCount() != endlessBefore;
                const bool throws = h3::adv::SwapThrowCount() != throwsBefore;
                std::printf("  refused: round %d hero %d type %d/%d setup %u at distance %d: %s%s%s %s\n", round, hero,
                            type, int(c.objectSubtype), unsigned(c.setup), dist, endless ? "endless doSwap " : "",
                            throws ? "Angelic Alliance throw " : "",
                            mw.failedStep ? mw.failedStep : "", h3::refusal::FirstText().c_str());
                ++refused;
                ++refusedByType[type];
                auto imageCall = [&] {
                    ref::CallFast<int32_t>(kChoose, static_cast<void*>(nmtest::HeroAt(g, hero)), maxDistance,
                                           static_cast<void*>(theirBest.b), static_cast<void*>(&theirRaw), 0u, 0u);
                };
                std::string d;
                if (endless) {
                    size_t steps = 0;
                    d = imagetimed::ProveEndlessSwap(imageCall, &steps);
                    if (d.empty()) {
                        ++endlessProven;
                        std::printf("    the image's doSwap loop repeats after %zu steps as ours\n", steps);
                    }
                } else {
                    uint32_t stoppedAt = 0;
                    const imagetimed::Outcome outcome =
                        imagetimed::CallTimed(imageCall, imagetimed::ImageLimitMs(), &stoppedAt);
                    if (outcome == imagetimed::Outcome::Threw && throws &&
                        throwcatch::g_throwFrom == kBitsetThrowReturn) {
                        // The Angelic Alliance's bitset::test of a town past 8 (normalizeAlignment): the image throws
                        // std::out_of_range, which no frame catches (the plain game ends; ai_refusal_sweep.md row 5).
                        ++throwsProven;
                        std::printf("    the image threw from %08x as ours refused there\n",
                                    unsigned(throwcatch::g_throwFrom));
                    } else if (outcome == imagetimed::Outcome::Faulted &&
                               throwcatch::g_fault == EXCEPTION_ACCESS_VIOLATION) {
                        // Ours refuses where the original crashes (an unchecked read of memory the port does not
                        // hold, e.g. a creature bank past the vector: the image's combat value then reads the
                        // creature traits of a wild type, GOG 0x4242d1): alike by the crash-proof rule.
                        ++faultsProven;
                        std::printf("    the image faulted at %08x as ours refused there\n",
                                    unsigned(throwcatch::g_faultAt));
                    } else {
                        char at[16];
                        std::snprintf(at, sizeof at, "%08x",
                                      outcome == imagetimed::Outcome::TimedOut ? stoppedAt
                                      : outcome == imagetimed::Outcome::Threw  ? throwcatch::g_throwFrom
                                                                               : throwcatch::g_faultAt);
                        d = std::string("ours refused") + (throws ? " (Angelic Alliance throw)" : "") +
                            ", the image " + imagetimed::OutcomeName(outcome) +
                            (outcome == imagetimed::Outcome::Returned ? " " + std::to_string(theirRaw)
                                                                      : std::string(" at ") + at);
                    }
                }
                if (d.empty()) {
                    result = endless  ? "-aiChooseDestination: the original's endless doSwap (compared)"
                             : throws ? "-aiChooseDestination: the original's std::out_of_range (compared)"
                                      : "-aiChooseDestination: the original's crash (compared)";
                } else {
                    result = "round " + std::to_string(round) + " player " + std::to_string(rd.p) + " hero " +
                             std::to_string(hero) + " type " + std::to_string(type) + "/" +
                             std::to_string(c.objectSubtype) + " setup " + std::to_string(c.setup) + " owner " + kind +
                             " at distance " + std::to_string(dist) + ": " + d;
                }
                break;
            }
            int32_t theirs = 0;
            if (!Guarded([&] {
                    theirs = ref::CallFast<int32_t>(kChoose, static_cast<void*>(nmtest::HeroAt(g, hero)), maxDistance,
                                                    static_cast<void*>(theirBest.b), static_cast<void*>(&theirRaw), 0u, 0u);
                })) {
                result = "round " + std::to_string(round) + " type " + std::to_string(type) +
                         ": aiChooseDestination faulted in the image";
                break;
            }
            AdoptNewBoats(game, g, boatsBefore);
            ++chosen;
            ++byType[type];
            picked += h3::adv::PointX(best.point) == at[0] && h3::adv::PointY(best.point) == at[1];
            std::string d;
            if (theirs != *ours) d = "raw value " + std::to_string(theirs) + "/" + std::to_string(*ours);
            if (d.empty() && (((h3mtest::U32At(theirBest.b) ^ best.point) & h3::adv::kPointMask) != 0 ||
                              h3mtest::I32At(theirBest.b + 4) != best.value ||
                              h3mtest::I32At(theirBest.b + 8) != best.moveCost || theirBest.b[0xc] != best.isNearby ||
                              theirBest.b[0xd] != best.isCritical))
                d = "best point (" + std::to_string(h3mtest::I32At(theirBest.b) & 0x3ff) + ", " +
                    std::to_string((h3mtest::I32At(theirBest.b) >> 16) & 0x3ff) + ") value " +
                    std::to_string(h3mtest::I32At(theirBest.b + 4)) + " / ours (" +
                    std::to_string(h3::adv::PointX(best.point)) + ", " + std::to_string(h3::adv::PointY(best.point)) +
                    ") value " + std::to_string(best.value);
            if (d.empty() && theirRaw != bestRaw) d = "best raw value " + std::to_string(theirRaw) + "/" + std::to_string(bestRaw);
            if (d.empty()) d = rd.Compare(run, 0);
            if (!d.empty())
                result = "round " + std::to_string(round) + " player " + std::to_string(rd.p) + " hero " +
                         std::to_string(hero) + " type " + std::to_string(type) + "/" + std::to_string(c.objectSubtype) +
                         " setup " + std::to_string(c.setup) + " owner " + kind + " at distance " +
                         std::to_string(dist) + ": " + d;
        }
        ref::CallThis<void>(kSearchClose, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = savedSearch.v;
        return result;
    });
    std::string refusedTypes;
    for (const auto& e : refusedByType) refusedTypes += " " + std::to_string(e.first) + ":" + std::to_string(e.second);
    std::printf("  %d maps after newMap; %d choices over %zu object types (%d picked the object, %d guarded), %d not "
                "reproduced (types%s; compared: %d the original's endless doSwap, %d its uncaught throw, %d its crash); "
                "%d bare setups; skipped %d without records, %d without a free cell\n",
                maps0, chosen, byType.size(), picked, guarded, refused, refusedTypes.c_str(), endlessProven,
                throwsProven, faultsProven, bare,
                noRecords, noHost);
    std::printf("  dwelling records moved off their entrance: %d (the old entrance cleared)\n", clearedEntrances);
    std::string kinds;
    for (const auto& e : owners) kinds += " " + e.first + ":" + std::to_string(e.second);
    std::printf("  owner variants:%s\n", kinds.c_str());
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(chosen > 50 && byType.size() > 30 && guarded > 10);
    CHECK_EQ(bad, 0);
}

namespace {

constexpr ref::Addr kValidMove = {0x481500, 0};  // thiscall advManager::validMove(hero*, dir, withEvent, normalOnly)

struct ValidMoveCounts {
    int calls = 0, valid = 0, boatFlips = 0, sanctuaries = 0, hidden = 0, fusionBoat = 0, fusionFly = 0;
};

// advManager::validMove called directly (coverage round 20; the moves only ask it about the steps of their paths):
// heroes of the map in every direction, now and then with the boat flag flipped (water and land the other way round),
// a hero cell next to them made a hero on a Sanctuary or a hero whose record is not on the map (+0x06 0:
// getMapObject's 0 at GOG 0x4fcc29). Ours (h3::adv::ValidMove) must answer the same; the states are put back.
std::string ValidMoveProbe(OurHost& oh, NewMapGame& game, uint8_t* g, std::mt19937& r, ValidMoveCounts& n) {
    const int32_t size = game.map.map.body.size;
    const int32_t levels = game.map.map.body.underground + 1;
    std::vector<int32_t> onMap, nextToHero;
    for (int32_t id = 0; id < h3::game::kHeroCount; ++id) {
        const HeroState& h = game.heroes[size_t(id)];
        if (h.owner < 0 || h.owner >= 8 || h.x < 0 || h.x >= size || h.y < 0 || h.y >= size || h.z < 0 || h.z >= levels)
            continue;
        onMap.push_back(id);
        for (const h3::adv::Direction& d : h3::adv::kDirections) {
            const int32_t x = h.x + d.dx, y = h.y + d.dy;
            if (x < 0 || x >= size || y < 0 || y >= size) continue;
            if (game.map.map.body.cells[size_t((int64_t(h.z) * size + y) * size + x)].objectType == h3::adv::object::kHero)
                nextToHero.push_back(id);
        }
    }
    if (onMap.empty()) return {};
    uint8_t* adv = ImageAdv();
    for (int k = 0; k < 40; ++k) {
        const int32_t id = !nextToHero.empty() && r() % 2 ? nextToHero[r() % nextToHero.size()] : onMap[r() % onMap.size()];
        HeroState& h = game.heroes[size_t(id)];
        uint8_t* ih = nmtest::HeroAt(g, id);
        const int32_t dir = int32_t(r() % 8);
        const bool normalOnly = r() % 2 == 0;
        const uint32_t savedFlags = h.flags;
        if (r() % 3 == 0) {
            h.flags ^= 0x40000u;
            std::memcpy(ih + 0x105, &h.flags, 4);
            ++n.boatFlips;
        }
        const h3::adv::Direction d = h3::adv::kDirections[size_t(dir)];
        const int32_t x = h.x + d.dx, y = h.y + d.dy;
        int32_t other = -1;
        HeroState savedOther;
        if (x >= 0 && x < size && y >= 0 && y < size) {
            const MapCell& c = game.map.map.body.cells[size_t((int64_t(h.z) * size + y) * size + x)];
            if (c.objectType == h3::adv::object::kHero && c.setup < uint32_t(h3::game::kHeroCount) && int32_t(c.setup) != id)
                other = int32_t(c.setup);
        }
        // HD-A6b: SoD_SP's HeroFusion arm of validMove (LoHook 0x4817a6) on crafted states, put back after on both
        // sides (the cells' and both records' bytes): kind 1 a hero in a boat stepping onto a water cell holding a
        // hero out of a boat (its own cell made land); kind 2 a flier's keyboard move (normalMoveOnly) onto a hero on
        // land from a land cell (SoD_SP's restoreCell of the hero shown on the source cell, then canLand).
        int fusion = 0;
        const size_t srcIndex = size_t((int64_t(h.z) * size + h.y) * size + h.x);
        const size_t destIndex = other >= 0 ? size_t((int64_t(h.z) * size + y) * size + x) : 0;
        MapCell savedSrc, savedDest;
        uint8_t savedSrcBytes[0x26], savedDestBytes[0x26];
        std::vector<uint8_t> savedHeroBytes(h3::game::kHeroStateSize), savedOtherBytes(h3::game::kHeroStateSize);
        const HeroState savedHero = h;
        // Its own stream: the stand's must stay as without the crafts (the later rounds' coverage depends on it).
        std::mt19937 fr(uint32_t(id) * 2654435761u + uint32_t(dir) * 40503u + uint32_t(k) * 977u + uint32_t(n.calls));
        if (other >= 0 && fr() % 3 == 0 && h.objectTypeUnder != h3::adv::object::kTown) {
            fusion = fr() % 2 ? 1 : 2;
            HeroState& o = game.heroes[size_t(other)];
            uint8_t* io = nmtest::HeroAt(g, other);
            MapCell& sc = game.map.map.body.cells[srcIndex];
            MapCell& dc = game.map.map.body.cells[destIndex];
            uint8_t* isc = ImageCells() + srcIndex * 0x26;
            uint8_t* idc = ImageCells() + destIndex * 0x26;
            savedSrc = sc;
            savedDest = dc;
            std::memcpy(savedSrcBytes, isc, 0x26);
            std::memcpy(savedDestBytes, idc, 0x26);
            std::memcpy(savedHeroBytes.data(), ih, savedHeroBytes.size());
            std::memcpy(savedOtherBytes.data(), io, savedOtherBytes.size());
            savedOther = o;
            sc.terrain = 0;
            isc[4] = 0;
            if (fusion == 1) {
                h.flags |= 0x40000u;
                o.flags &= ~0x40000u;
                dc.terrain = 8;
                ++n.fusionBoat;
            } else {
                h.flags &= ~0x40000u;
                h.flyPower = int32_t(fr() % 3);
                std::memcpy(ih + 0x112, &h.flyPower, 4);
                dc.terrain = 0;
                ++n.fusionFly;
            }
            idc[4] = dc.terrain;
            std::memcpy(ih + 0x105, &h.flags, 4);
            std::memcpy(io + 0x105, &o.flags, 4);
        }
        if (fusion) (void)r();  // the draw the Sanctuary / hidden choice below takes, so the stand's stream stays
        const bool normalArg = fusion == 2 ? true : normalOnly;
        if (other >= 0 && !fusion) {
            HeroState& o = game.heroes[size_t(other)];
            savedOther = o;
            uint8_t* io = nmtest::HeroAt(g, other);
            if (r() % 2) {
                o.objectTypeUnder = 0x50;  // a Sanctuary under it
                std::memcpy(io + 0x0c, &o.objectTypeUnder, 4);
                o.isVisible = 1;
                io[0x06] = 1;
                ++n.sanctuaries;
            } else {
                o.isVisible = 0;
                io[0x06] = 0;
                ++n.hidden;
            }
        }
        const std::optional<bool> ours = h3::adv::ValidMove(oh.step, h, dir, normalArg);
        int32_t theirs = -1;
        const bool ran = Guarded([&] {
            theirs = ref::CallThis<int32_t>(kValidMove, static_cast<void*>(adv), static_cast<void*>(ih), dir, 0,
                                            uint32_t(normalArg));
        });
        std::string fusionDiff;
        if (fusion) {
            // Both sides' states after the call (the restoreCell side effect), then everything put back.
            HeroState mine = h;
            HeroState image;
            h3::game::HeroFromBytes(ih, image);
            if (mine.isVisible != image.isVisible) fusionDiff = "HeroFusion's validMove: the mover's isVisible";
            const MapCell& sc = game.map.map.body.cells[srcIndex];
            const uint8_t* isc = ImageCells() + srcIndex * 0x26;
            uint32_t isetup;
            int32_t itype;
            uint16_t iflags;
            std::memcpy(&isetup, isc, 4);
            std::memcpy(&iflags, isc + 0x0c, 2);
            std::memcpy(&itype, isc + 0x1e, 4);
            if (fusionDiff.empty() && (sc.setup != isetup || sc.flags != iflags || sc.objectType != itype))
                fusionDiff = "HeroFusion's validMove: the source cell";
            game.map.map.body.cells[srcIndex] = savedSrc;
            game.map.map.body.cells[destIndex] = savedDest;
            std::memcpy(ImageCells() + srcIndex * 0x26, savedSrcBytes, 0x26);
            std::memcpy(ImageCells() + destIndex * 0x26, savedDestBytes, 0x26);
            h = savedHero;
            game.heroes[size_t(other)] = savedOther;
            std::memcpy(ih, savedHeroBytes.data(), savedHeroBytes.size());
            std::memcpy(nmtest::HeroAt(g, other), savedOtherBytes.data(), savedOtherBytes.size());
        }
        h.flags = savedFlags;
        std::memcpy(ih + 0x105, &h.flags, 4);
        if (other >= 0 && !fusion) {
            HeroState& o = game.heroes[size_t(other)];
            o.objectTypeUnder = savedOther.objectTypeUnder;
            o.isVisible = savedOther.isVisible;
            uint8_t* io = nmtest::HeroAt(g, other);
            std::memcpy(io + 0x0c, &o.objectTypeUnder, 4);
            io[0x06] = o.isVisible;
        }
        if (!ours) return "-validMove not reproduced";
        if (!ran) return "validMove faulted in the image";
        ++n.calls;
        n.valid += *ours;
        if (theirs != int32_t(*ours))
            return "validMove(hero " + std::to_string(id) + ", dir " + std::to_string(dir) + ", normal " +
                   std::to_string(normalArg) + ", fusion kind " + std::to_string(fusion) + "): " +
                   std::to_string(theirs) + "/" + std::to_string(*ours);
        if (!fusionDiff.empty()) return fusionDiff;
    }
    return {};
}

// BT-Q8-11: playerData::nextHero GOG 0x4baa40 with no current hero and a hacked -1 inside the hero list ([A, -1, B]
// or [-1, A]). The original skips findHero for currHero -1 (0x4baa51) and walks from slot 0: A when A is mobile and
// awake, else the -1 slot's NULL hero faults in hero::isMobile; ours must give A or refuse there. Both lists are put
// back afterwards. Counts: calls, the image's faults.
constexpr ref::Addr kNextHero = {0x4ba700, 0};  // thiscall playerData::nextHero() -> int
struct NextHeroCounts {
    int calls = 0, faults = 0, found = 0;
};
std::string NextHeroProbe(OurHost& oh, NewMapGame& game, uint8_t* g, int32_t p, std::mt19937& r, NextHeroCounts& n) {
    PlayerState& ps = game.players[size_t(p)];
    std::vector<int32_t> ids;
    for (int k = 0; k < ps.heroCount && k < 8; ++k)
        if (ps.heroes[size_t(k)] >= 0) ids.push_back(ps.heroes[size_t(k)]);
    if (ids.empty()) return {};
    uint8_t* rec = nmtest::PlayerAt(g, p);
    const PlayerState saved = ps;
    uint8_t savedBytes[0x28];
    std::memcpy(savedBytes, rec, sizeof savedBytes);
    std::string d;
    for (int k = 0; k < 4 && d.empty(); ++k) {
        const int32_t a = ids[r() % ids.size()], b = ids[r() % ids.size()];
        std::array<int32_t, 3> list = {a, -1, b};
        int count = 3;
        if (k % 2) list = {-1, a, -1}, count = 2;
        ps.heroCount = int8_t(count);
        ps.currentHero = -1;
        for (int i = 0; i < 3; ++i) ps.heroes[size_t(i)] = list[size_t(i)];
        rec[1] = uint8_t(count);
        nmtest::Put32(rec + 4, 0xffffffffu);
        std::memcpy(rec + 8, list.data(), 12);
        const std::optional<int32_t> ours = h3::adv::NextHero(oh.hc, p);
        int32_t theirs = -2;
        const bool ran = Guarded([&] { theirs = ref::CallThis<int32_t>(kNextHero, static_cast<void*>(rec)); });
        ++n.calls;
        n.faults += !ran;
        n.found += ran && theirs >= 0;
        if (ran != ours.has_value() || (ran && theirs != *ours))
            d = "nextHero([" + std::to_string(list[0]) + ", " + std::to_string(list[1]) + ", " + std::to_string(list[2]) +
                "], count " + std::to_string(count) + "): image " + (ran ? std::to_string(theirs) : "fault") +
                ", ours " + (ours ? std::to_string(*ours) : "refused");
    }
    ps = saved;
    std::memcpy(rec, savedBytes, sizeof savedBytes);
    return d;
}

}  // namespace

TEST(Diff_AiMoveHero) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    for (const ref::Addr a : {kGameOver, kHourGlass, kMoveActive, kGoSolo, kMouseManager})
        if (!h3::res::GogFromEng(a.eng)) test::Fail(__FILE__, __LINE__, "an address without GOG");
    if (h3::res::GogFromEng(kMoveActive.eng).value_or(0) != 0x69ccd4 ||
        h3::res::GogFromEng(kHourGlass.eng).value_or(0) != 0x691684)
        test::Fail(__FILE__, __LINE__, "the globals' GOG addresses");
    nmtest::Session session(s);
    Patches patches;
    AddBuildPatches(patches);
    AddMovePatches(patches);
    AddHostPatches(patches);
    // AI-02: teleportTo's updateRadar(1, 1, 0, 0, 0) at its end (GOG 0x41dd60) counted (ours: teleportShown).
    patches.Add(kTeleportTo, ref::Addr{0x4136f0, 0}, kTeleportRadarCall, kTeleportRadarCall + 5,
                reinterpret_cast<const void*>(&ImgTeleportRadar));
    patches.Add(kTeleportTo, kSendMapChange, kTeleportSendCall, kTeleportSendCall + 5,
                reinterpret_cast<const void*>(&ImgSendMapChange));
    patches.Add(kAttemptStep, kHidePointer, kHidePointerCall, kHidePointerCall + 5,
                reinterpret_cast<const void*>(&ImgHidePointer));
    patches.Add(kAdvStep, kTransmitRemote, kMoveTransmitCall, kMoveTransmitCall + 5,
                reinterpret_cast<const void*>(&ImgMoveTransmit));
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    g_teleportRadars = 0;
    int freeSteps = 0;  // GF-NETSTUB-22: steps onto a free land cell
    int moveSends = 0;  // GF-NETSTUB-22: own steps with adventure control and g_remoteOn (CMCMoveHero compared)
    int ourTeleportRadars = 0;
    int pointerRounds = 0, pointerHides = 0, pointerShows = 0;  // BT2-A2 / BT2-B2
    // The stand already patches the outer moveHero's showPointer (ImgNoMouse); it records through this.
    aiturn::g_imgShowPointer = &ImgShowPointer;
    struct ShowReset {
        ~ShowReset() { aiturn::g_imgShowPointer = nullptr; }
    } showReset;
    Globals globals;
    nmtest::Saved<uint32_t> savedSearch(kSearchGlobal);
    nmtest::Saved<uint32_t> savedMouse(kMouseManager);
    nmtest::Saved<int32_t> savedOver(kGameOver), savedGlass(kHourGlass), savedActive(kMoveActive);
    nmtest::Saved<uint8_t> savedSolo(kGoSolo);
    std::vector<uint8_t> mouse(0x100, 0);
    mouse[0x68] = 1;  // not visible: the mouse calls are skipped
    *At<uint32_t>(kMouseManager) = uint32_t(uintptr_t(mouse.data()));
    uint8_t* g = s.ls->g;
    g_moveImage = g;
    NewMapGame game;
    int bad = 0, maps0 = 0, moves = 0, refused = 0, steps = 0, events = 0, teleports = 0, casts = 0, boats = 0;
    int netHandlers = 0;  // cov21
    int viewContexts = 0, viewSummons = 0;
    int fusionSteps = 0;  // HD-A6b's Angel Wings steps from a Border Gate
    int fusionOwnCells = 0;  // HD-A6c: of those, the flier's own cell shown as the Border Gate
    int fusionBlockedDests = 0;  // HD-A6c: of those, the destination an object one cannot enter (the default case)
    std::array<int, 7> c22Counts{};  // coverage round 22's direct calls by kind (6: SP-23's own teleports)
    std::array<int, 2> netContexts{};  // GF-NETSTUB-16: setHeroContext with g_remoteOn (1: the network arm returned)
    int netTeleports = 0;              // GF-NETSTUB-18: remote teleports with g_remoteOn
    std::array<int, 2> netSteps{};     // GF-NETSTUB-17: remote steps with g_remoteOn (1: moveHero's early exit)
    int offMapTries = 0, offMapSteps = 0;  // ADV-F14: remote steps off the map's edge (the hero left off the map)
    int determined = 0, fromGarrison = 0, calls = 0, garrisonHeroes = 0, guessMoves = 0;
    int shipyardCases = 0, shipyardBothRan = 0, shipyardBothStopped = 0, shipyardMoved = 0;  // OORR-Q7-13
    // AI-16: the moves of the spell matrix per spell (the nine adventure spells' ids 0..9 without Disguise), the ones
    // whose hero spent mana, and per mana pick (0, cost - 1, cost, plenty) the moves run.
    std::array<int, 10> matrixMoves{}, matrixSpent{};
    std::array<int, 4> matrixManaPicks{};
    int matrixCell = 0;
    std::array<int, 3> matrixLayouts{}, matrixLayoutSpent{};  // AI-16's layouts: water ring, rock ring, the map's own
    int matrixLayoutCells = 0;
    std::array<int, 3> matrixLayoutCasts{};  // the moves with a cast or a teleport (the host's counts) per layout
    std::mt19937 r22(2222);  // coverage round 22's re-plans (their own stream)
    int replans = 0;
    ValidMoveCounts validMoves;
    NextHeroCounts nextHeroes;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 307, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        std::vector<uint8_t> imageSearch(0x70, 0);
        ref::CallThis<void>(kSearchCtor, static_cast<void*>(imageSearch.data()));
        ref::CallThis<void>(kSearchInit, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = uint32_t(uintptr_t(imageSearch.data()));
        std::string result;
        const int rounds = test::Full() ? 8 : 4;
        for (int round = 0; round < rounds && result.empty(); ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            if (r() % 4) {  // mostly the moving player is g_netLocalGamePos (attemptStep goes on only then)
                rd.local = rd.p;
                *At<int32_t>(nmtest::nm::kCurrentPlayer) = rd.p;
            }
            if (!StepOutOfTowns(game, g, rd.p, s, run, r)) {
                result = "-a hero's step not reproduced";
                break;
            }
            RandomDestinations(game, g, r);
            RandomMovers(game, g, rd.p, r);
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) {
                result = prep;
                break;
            }
            SetCurrent(g, rd.p);
            World w;
            MakeWorld(w, s, av, run, game, g, rd, rd.p, globals.oneUse);
            h3::adv::SearchArray search;
            h3::adv::InitSearch(search, w.sw);
            OurHost oh;
            oh.game = &game;
            oh.sw = &w.sw;
            oh.player = rd.p;
            oh.Wire();
            oh.hc.teleportShown = [&ourTeleportRadars] { ++ourTeleportRadars; };
            h3::adv::MoveWorld mw;
            mw.dest = &w.dw;
            mw.search = &search;
            mw.host = &oh.host;
            mw.ai = &rd.ai;
            mw.buy = &rd.buy;
            h3::adv::TownVisitWorld visit = VisitWorld(rd, w, av, game, oh);
            mw.visit = &visit;
            RandomAdv(oh, r, rd.local, &mw.aiHeroMoveActive);
            // cov21 (counted apart from the stream): one round in three with a network message handler at the
            // advManager's +0x38 (a stand-in: its m_inPopup byte at +4, set one time in two): moveHero's inlined
            // isInPopup turns the complete draw off (GOG 0x48072b, 0x480732). Taken away after the round.
            static uint32_t netTick = 0;
            static uint8_t netHandler[0x10] = {};
            struct NetHandlerUndo {
                ~NetHandlerUndo() { nmtest::Put32(ImageAdv() + 0x38, 0); }
            } netUndo;
            if (++netTick % 3 == 0) {
                netHandler[4] = uint8_t(netTick / 3 % 2);
                nmtest::Put32(ImageAdv() + 0x38, uint32_t(uintptr_t(netHandler)));
                oh.adv.netHandlerInPopup = netHandler[4] != 0;
                ++netHandlers;
            }
            oh.spells.own = &rd.oc;
            oh.spells.levels = &s.levelConsts;
            oh.events.own = &rd.oc;
            oh.events.level = &rd.lw->lev;
            mw.context = &oh.hc;
            oh.step.own = &rd.oc;
            rd.oc.adv = &oh.adv;
            rd.oc.fizzleDraw = &aiturn::OurCentreFizzle;
            aiturn::g_ourFizzles.clear();
            aiturn::g_imageFizzles.clear();
            oh.step.levels = &s.levelConsts;
            mw.playersChanged = [&w, &rd] { RefreshCopies(rd, w.es); };
            mw.goSolo = uint8_t(r() % 2);
            *At<uint8_t>(kGoSolo) = mw.goSolo;
            oh.step.goSolo = mw.goSolo;
            mw.hourGlass = int32_t(r() % 10);
            *At<int32_t>(kHourGlass) = mw.hourGlass;
            mw.aiHeroMoveActive = int32_t(r() % 2);
            *At<int32_t>(kMoveActive) = mw.aiHeroMoveActive;
            *At<int32_t>(kGameOver) = 0;
            // BT2-A2 / BT2-B2 (a stream of its own): one round in three with the pointer visible (the mouse manager's
            // +0x68 clear): attemptStep hides it for a shown step, the outer moveHero shows it again at its end.
            const bool pointerShown =
                std::mt19937(uint32_t(round) * 0x42fc9au + uint32_t(rd.p) * 31u + uint32_t(moves) * 7u + 1u)() % 3 == 0;
            mouse[0x68] = pointerShown ? 0 : 1;
            g_imageMouse.clear();
            bool ourHidden = !pointerShown;
            std::vector<std::string> ourMouse;
            mw.pointerVisible = [&ourHidden] { return !ourHidden; };
            mw.hidePointer = [&] {
                ourMouse.push_back("hide " + std::to_string(oh.hc.adv->completeDrawEnabled));
                ourHidden = true;
            };
            mw.showPointer = [&] {
                ourMouse.push_back("show " + std::to_string(oh.hc.adv->completeDrawEnabled));
                ourHidden = false;
            };
            pointerRounds += pointerShown;
            if (round == 0) {
                const std::string v = ValidMoveProbe(oh, game, g, r, validMoves);
                if (!v.empty()) {
                    result = "round 0: " + v;
                    break;
                }
                // BT-Q8-11 (its own stream: the main stream's cases stay as they were).
                std::mt19937 rn(uint32_t(maps0) * 7907u + uint32_t(rd.p) * 13u + 11u);
                const std::string nh = NextHeroProbe(oh, game, g, rd.p, rn, nextHeroes);
                if (!nh.empty()) {
                    result = "round 0: " + nh;
                    break;
                }
            }
            for (int q = 0; q < 8; ++q)
                std::memcpy(At<uint8_t>(kAiPlayers) + 0x98 * q + 4, &rd.ai[size_t(q)].magusHutValue, 4);
            PlayerState& ps = game.players[size_t(rd.p)];
            const size_t boatsBefore = game.map.map.objects.boats.size();
            const size_t recordsBefore = game.playRecords.size();
            const size_t cells =
                size_t(game.map.map.body.underground + 1) * size_t(w.sw.mapWidth) * size_t(w.sw.mapHeight);
            std::vector<int32_t> ourDanger(cells, 0), theirDanger(cells, 0);
            std::string d;
            const int endsBefore = g_imageEnds;
            if (r() % 3 == 0) {
                // determineHeroToMove.
                uint8_t ourLast = 7, theirLast = 7;
                int hero = -1;
                rd.Seed(r);
                const uint32_t streams = uint32_t(r());
                oh.side.rng.seed(streams);
                g_imageSide = HostSide{};
                g_imageSide.rng.seed(streams);
                std::vector<int32_t> garrisons;
                for (const TownState& t : game.towns) garrisons.push_back(t.garrisonHero);
                if (h3::adv::DetermineHeroToMove(mw, rd.p, ourLast, hero) != 0) {
                    ++refused;
                    result = "-determineHeroToMove not reproduced";
                    break;
                }
                void* theirs = nullptr;
                if (!Guarded([&] { theirs = ref::CallFast<void*>(kDetermine, rd.p, static_cast<void*>(&theirLast)); })) {
                    result = "round " + std::to_string(round) + ": determineHeroToMove faulted in the image";
                    break;
                }
                ++determined;
                fromGarrison += hero >= 0 && std::find(garrisons.begin(), garrisons.end(), hero) != garrisons.end();
                if (ImageHeroIndex(theirs) != hero)
                    d = "hero " + std::to_string(ImageHeroIndex(theirs)) + "/" + std::to_string(hero);
                if (d.empty() && theirLast != ourLast) d = "isLastHero";
            } else {
                // moveHero of a hero of the player.
                std::vector<int> ids;
                for (int k = 0; k < ps.heroCount && k < 8; ++k)
                    if (ps.heroes[size_t(k)] >= 0) ids.push_back(ps.heroes[size_t(k)]);
                if (ids.empty()) continue;
                const int hero = ids[r() % ids.size()];
                const int32_t current = r() % 3 == 0 ? hero : (r() % 2 ? -1 : ids[r() % ids.size()]);
                ps.currentHero = current;
                nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 4, uint32_t(current));
                if (current == hero)  // the danger map of an earlier move
                    for (size_t i = 0; i < cells; ++i)
                        if (r() % 50 == 0) ourDanger[i] = theirDanger[i] = -int32_t(r() % 100000);
                const bool isLast = r() % 4 == 0;
                bool ourExplore = r() % 2 == 0;
                uint8_t theirExplore = ourExplore;
                rd.Seed(r);
                const uint32_t streams = uint32_t(r());
                oh.side.rng.seed(streams);
                g_imageSide = HostSide{};
                g_imageSide.rng.seed(streams);
                // Round 21 (its own stream): one move in five is aiAttemptMove itself with the hero standing on its
                // player's puzzle guess, which is also its target (GOG 0x42ffd4..0x42fff9): with full movement the
                // computer digs (processSearch), else its movement is zeroed.
                std::mt19937 rv(uint32_t(moves) * 2654435761u + uint32_t(round) * 977u + uint32_t(hero) + 21u);
                const bool direct = rv() % 5 == 0;
                // Coverage round 22 (its own stream): one move in two of the others where the hero is already the
                // current one (moveHero's setHeroContext done, as the steps need) is aiAttemptMove after both
                // sides' aiChooseDestination (no earlier destination), with the player's puzzle guess on the first
                // step of the hero's path when that step can stop and another follows: after the step the re-plan
                // chooses the guess under the hero (checkHolyGrail), buildPath to the hero's own cell finds no
                // step and the step loop ends (GOG 0x430576) - the aim; the re-plans so far chose neighbouring cells
                // (re/notes/cov22-combat-ai.md).
                const bool replan = !direct && current == hero && r22() % 2 == 0;
                int ours = 0;
                int32_t matrixSpell = -1;  // AI-16's case of this move (its spell), or -1
                int16_t matrixMana = 0;
                int matrixLayout = -1;  // AI-16's layout of this move, or -1
                int matrixHostBefore = 0;  // the host's casts + teleports before the move
                if (replan) {
                    HeroState& h = game.heroes[size_t(hero)];
                    h.movement = h.maxMovement;
                    nmtest::WriteHero(nmtest::HeroAt(g, hero), h);
                    h3::adv::HeroDestination ourDest;
                    ourDest.point = h3::adv::MakePoint(-1, 0, 0);
                    int32_t ourRaw = 0, theirRaw = 0;
                    Image16 theirDest;
                    std::memcpy(theirDest.b, &ourDest.point, 4);
                    const std::optional<int32_t> chose =
                        h3::adv::AiChooseDestination(mw, hero, 0x7fff, ourDest, ourRaw, false, ourExplore);
                    if (!chose) {
                        ++refused;
                        result = "-aiChooseDestination not reproduced";
                        break;
                    }
                    if (!Guarded([&] {
                            ref::CallFast<int32_t>(kChoose, static_cast<void*>(nmtest::HeroAt(g, hero)), 0x7fff,
                                                   static_cast<void*>(theirDest.b), static_cast<void*>(&theirRaw), 0u,
                                                   uint32_t(theirExplore));
                        })) {
                        result = "round " + std::to_string(round) + ": aiChooseDestination faulted in the image";
                        break;
                    }
                    // The path ours would take (on a copy of the hero: buildPath zeroes the movement of a hero with
                    // no step, a flight's jump moves the destination).
                    const HeroState savedHero = h;
                    h3::adv::HeroDestination probe = ourDest;
                    std::vector<h3::adv::PathCell> path;
                    const int built = h3::adv::BuildAiPath(mw, hero, path, probe);
                    h = savedHero;
                    if (built != 0) {
                        ++refused;
                        result = "-buildPath not reproduced";
                        break;
                    }
                    if (path.size() >= 2 && (path[0].flags & h3::adv::kCellGoesOn)) {
                        const uint32_t guess = path[0].pos & h3::adv::kPointMask;
                        std::memcpy(nmtest::PlayerAt(g, rd.p) + 0x39, &guess, 4);
                        w.es.w.players[size_t(rd.p)].puzzleGuess = guess;
                        game.visits.players[size_t(rd.p)].puzzleGuess = guess;
                        ++replans;
                    }
                    h3::adv::HeroDestination ourMove = ourDest;
                    int32_t theirMoveRaw = theirRaw;
                    ours = h3::adv::AiAttemptMove(mw, hero, ourMove, ourRaw, ourExplore);
                    if (ours == 0 && !Guarded([&] {
                            ref::CallFast<void>(kAttemptMove, static_cast<void*>(nmtest::HeroAt(g, hero)),
                                                static_cast<void*>(theirDest.b), static_cast<void*>(&theirMoveRaw),
                                                uint32_t(theirExplore));
                        })) {
                        result = "round " + std::to_string(round) + ": aiAttemptMove faulted in the image";
                        break;
                    }
                    if (ours == 0 && (((h3mtest::U32At(theirDest.b) ^ ourMove.point) & h3::adv::kPointMask) != 0 ||
                                      theirMoveRaw != ourRaw))
                        d = "the re-planned destination";
                } else if (direct) {
                    HeroState& h = game.heroes[size_t(hero)];
                    const uint32_t here = h3::adv::MakePoint(h.x, h.y, h.z);
                    h.destX = h.x, h.destY = h.y, h.destZ = h.z;
                    if (rv() % 2) h.movement = h.maxMovement;
                    nmtest::WriteHero(nmtest::HeroAt(g, hero), h);
                    // Coverage round 22: one in two with the puzzle guess elsewhere (one cell off, or none): the hero's
                    // target is still its own cell, so the static buildPath's searchArray::buildPath gives no steps
                    // (GOG 0x43067c: the hero's movement zeroed).
                    const uint32_t guess = rv() % 2 ? here : h3::adv::MakePoint(h.x + 1, h.y, h.z);
                    std::memcpy(nmtest::PlayerAt(g, rd.p) + 0x39, &guess, 4);
                    w.es.w.players[size_t(rd.p)].puzzleGuess = guess;
                    game.visits.players[size_t(rd.p)].puzzleGuess = guess;
                    h3::adv::HeroDestination ourDest{here, 0, 0, 0, 0}, theirDest = ourDest;
                    int32_t ourRaw = 0, theirRaw = 0;
                    ours = h3::adv::AiAttemptMove(mw, hero, ourDest, ourRaw, ourExplore);
                    if (ours == 0 && !Guarded([&] {
                            ref::CallFast<void>(kAttemptMove, static_cast<void*>(nmtest::HeroAt(g, hero)),
                                                static_cast<void*>(&theirDest), static_cast<void*>(&theirRaw),
                                                uint32_t(theirExplore));
                        })) {
                        result = "round " + std::to_string(round) + ": aiAttemptMove faulted in the image";
                        break;
                    }
                    ++guessMoves;
                } else {
                    // AI-16 (re/tasks/ai.md; its own stream, the main stream's moves unchanged): one move in three
                    // the hero knows exactly one of the nine adventure spells (Summon Boat, Scuttle Boat, Visions,
                    // View Earth, View Air, Fly, Water Walk, Dimension Door, Town Portal), the four school skills at
                    // one mastery 0..3, and the mana 0 / the spell's cost - 1 / its cost / plenty. The cells of the
                    // 9 x 4 x 4 matrix are taken in turn, so the full run (8 rounds a map on every map) passes each
                    // many times; the map's own ways give the layouts (water, rocks, distant own towns, open ground).
                    // The move is then the round's usual one: the hero, the danger map, the game and the RNG trace
                    // compared after it.
                    static std::mt19937 spellMatrix(0xa116);
                    if (spellMatrix() % 3 == 0) {
                        static const int32_t kAdvSpells[9] = {0, 1, 2, 3, 5, 6, 7, 8, 9};
                        const int cell = matrixCell++ % 144;
                        const int32_t spell = kAdvSpells[cell % 9];  // the spell fastest: all nine in a short run
                        const int manaPick = cell / 9 % 4, mastery = cell / 36;
                        HeroState& mh = game.heroes[size_t(hero)];
                        std::memset(mh.learnedSpells, 0, sizeof mh.learnedSpells);
                        std::memset(mh.availableSpells, 0, sizeof mh.availableSpells);
                        mh.learnedSpells[spell] = mh.availableSpells[spell] = 1;
                        for (int school = 14; school <= 17; ++school) mh.secSkill[school] = int8_t(mastery);
                        const std::optional<int32_t> cost = h3::adv::SpellCost(mh, spell, nullptr, -1, s.tables);
                        const int32_t c = cost ? *cost : 1;
                        mh.spellPoints = int16_t(manaPick == 0 ? 0 : manaPick == 1 ? c - 1 : manaPick == 2 ? c : 500);
                        nmtest::WriteHero(nmtest::HeroAt(g, hero), mh);
                        RefreshCopies(rd, w.es);
                        matrixSpell = spell;
                        matrixMana = mh.spellPoints;
                        matrixHostBefore = oh.side.casts + oh.side.teleports;
                        ++matrixManaPicks[size_t(manaPick)];
                        // AI-16's crafted layouts (a stream of its own): two moves in three the hero is walled in by a
                        // ring of water (the way on needs Water Walk, Fly, a summoned boat or Dimension Door) or of
                        // rock (Fly or Dimension Door) on its eight neighbours (the move is one step, so the ring is
                        // the step the spell decides): the ring's plain land cells (no object, nothing drawn) get the
                        // terrain on both sides. The third keeps the map's own ways (open ground, water, a distant own
                        // town for Town Portal).
                        static test::Stream layouts(0xa1161);
                        const int layout = int(layouts() % 3);
                        if (layout < 2) {
                            MapBody& lb = game.map.map.body;
                            const int32_t radius = 1;  // the move is one step: the ring is the first one
                            uint8_t* imageCells = const_cast<uint8_t*>(h3mtest::Ptr(g + h3mtest::o::kFullMap + 0xD0));
                            int changed = 0;
                            for (int32_t dy = -radius; dy <= radius; ++dy)
                                for (int32_t dx = -radius; dx <= radius; ++dx) {
                                    if (std::max(std::abs(dx), std::abs(dy)) != radius) continue;
                                    const int32_t x = mh.x + dx, y = mh.y + dy;
                                    if (x < 0 || y < 0 || x >= lb.size || y >= lb.size) continue;
                                    const size_t ci = size_t((int64_t(mh.z) * lb.size + y) * lb.size + x);
                                    MapCell& lc = lb.cells[ci];
                                    if (lc.objectType != 0 || !lc.draws.empty() || lc.terrain >= 8) continue;
                                    lc.terrain = uint8_t(layout == 0 ? 8 : 9);  // water, rock
                                    imageCells[ci * h3::map::kCellSize + 4] = lc.terrain;
                                    ++changed;
                                }
                            matrixLayouts[size_t(layout)] += changed > 0;
                            matrixLayoutCells += changed;
                            if (changed) {
                                matrixLayout = layout;
                                // The ring's case: a spell that crosses it (water: Summon Boat, Fly, Water Walk,
                                // Dimension Door; rock: Fly, Dimension Door), mana for it with the AI's reserve
                                // (the search takes a spell with cost + 20 only) and a full day's movement.
                                static const int32_t kWaterSpells[4] = {0, 6, 7, 8}, kRockSpells[2] = {6, 8};
                                const int32_t ringSpell = layout == 0 ? kWaterSpells[layouts() % 4] : kRockSpells[layouts() % 2];
                                std::memset(mh.learnedSpells, 0, sizeof mh.learnedSpells);
                                std::memset(mh.availableSpells, 0, sizeof mh.availableSpells);
                                mh.learnedSpells[ringSpell] = mh.availableSpells[ringSpell] = 1;
                                mh.spellPoints = int16_t(100 + layouts() % 400);
                                mh.movement = mh.maxMovement;
                                nmtest::WriteHero(nmtest::HeroAt(g, hero), mh);
                                RefreshCopies(rd, w.es);
                                matrixSpell = ringSpell;
                                matrixMana = mh.spellPoints;
                                matrixHostBefore = oh.side.casts + oh.side.teleports;
                            }
                        } else {
                            ++matrixLayouts[2];
                            matrixLayout = 2;
                        }
                    }
                    // OORR-Q7-13 (its own stream): one move in eight of a hacked save whose player has a -1 entry in
                    // its town list and less than 1000 gold: markShipyards returns early (GOG 0x5263c2 / 0x5263ce),
                    // so its walk of the list does not fault first. The sampled cases fault earlier still, in
                    // aiChooseDestination's town lookup (GOG 0x56b11f, NULL+0x10), before clearShipyards (0x52658a,
                    // NULL+8 at 0x5265ac) is reached; ours refuses there too. Both stop; the hero's position at that
                    // point is compared and the map ends (its state is no longer the same on the two sides).
                    static std::mt19937 shipyards(0x526594);
                    PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
                    HeroState& mh = game.heroes[size_t(hero)];
                    if (pt.count > 0 && mh.movement > 0 && shipyards() % 8 == 0) {
                        uint8_t* pe = nmtest::PlayerAt(g, rd.p);
                        const int slot = int(shipyards() % uint32_t(pt.count));
                        pt.towns[size_t(slot)] = -1;
                        pe[0x40 + slot] = 0xff;
                        const int32_t gold = int32_t(shipyards() % 1000);
                        ps.resources[6] = gold;
                        nmtest::Put32(pe + 0x9c + 4 * 6, uint32_t(gold));
                        RefreshCopies(rd, w.es);
                        const int16_t x0 = mh.x, y0 = mh.y, z0 = mh.z;
                        ours = h3::adv::AiMoveHero(mw, hero, ourDanger, isLast, ourExplore);
                        // throwcatch: the image's fault can come early (aiChooseDestination's town lookup, GOG
                        // 0x56b11f) under the image's own SEH frames, which Guarded's __except does not unwind.
                        const bool imageRan = throwcatch::CallGuarded([&] {
                            ref::CallFast<void>(kOuterMove, static_cast<void*>(nmtest::HeroAt(g, hero)),
                                                static_cast<void*>(theirDanger.data()), uint32_t(isLast),
                                                static_cast<void*>(&theirExplore));
                        }) == 0;
                        const HeroState& oh2 = game.heroes[size_t(hero)];
                        int16_t ix, iy, iz;
                        std::memcpy(&ix, nmtest::HeroAt(g, hero), 2);
                        std::memcpy(&iy, nmtest::HeroAt(g, hero) + 2, 2);
                        std::memcpy(&iz, nmtest::HeroAt(g, hero) + 4, 2);
                        ++shipyardCases;
                        if (ours == 0 && imageRan) {
                            ++shipyardBothRan;  // the move did not reach clearShipyards' town loop (e.g. no move made)
                            result = "-OORR-Q7-13 case ran on both sides";
                        } else if (ours != 0 && !imageRan) {
                            ++shipyardBothStopped;
                            shipyardMoved += oh2.x != x0 || oh2.y != y0 || oh2.z != z0;
                            if (oh2.x != ix || oh2.y != iy || oh2.z != iz)
                                result = "round " + std::to_string(round) + ": OORR-Q7-13 hero " + std::to_string(hero) +
                                         " at (" + std::to_string(oh2.x) + "," + std::to_string(oh2.y) + "," +
                                         std::to_string(oh2.z) + "), the image's at (" + std::to_string(ix) + "," +
                                         std::to_string(iy) + "," + std::to_string(iz) + ")";
                            else
                                result = "-OORR-Q7-13 case (both stopped)";
                        } else {
                            result = "round " + std::to_string(round) + ": OORR-Q7-13 ours " +
                                     (ours != 0 ? "refused, the image ran" : "ran, the image faulted");
                        }
                        break;
                    }
                    ours = h3::adv::AiMoveHero(mw, hero, ourDanger, isLast, ourExplore);
                }
                game.lastSeed = rd.lw->lev.lastSeed;
                if (ours != 0) {
                    ++refused;
                    result = "-moveHero not reproduced";
                    break;
                }
                if (!direct && !replan && !Guarded([&] {
                        ref::CallFast<void>(kOuterMove, static_cast<void*>(nmtest::HeroAt(g, hero)),
                                            static_cast<void*>(theirDanger.data()), uint32_t(isLast),
                                            static_cast<void*>(&theirExplore));
                    })) {
                    result = "round " + std::to_string(round) + ": moveHero faulted in the image";
                    break;
                }
                ++moves;
                if (matrixSpell >= 0) {
                    ++matrixMoves[size_t(matrixSpell)];
                    matrixSpent[size_t(matrixSpell)] += game.heroes[size_t(hero)].spellPoints < matrixMana;
                    if (matrixLayout >= 0) {
                        matrixLayoutSpent[size_t(matrixLayout)] += game.heroes[size_t(hero)].spellPoints < matrixMana;
                        matrixLayoutCasts[size_t(matrixLayout)] += oh.side.casts + oh.side.teleports > matrixHostBefore;
                    }
                }
                if (theirExplore != uint8_t(ourExplore)) d = "exploreMode";
                if (d.empty() && ourMouse != g_imageMouse)
                    d = "the pointer calls " + std::to_string(g_imageMouse.size()) + "/" + std::to_string(ourMouse.size()) +
                        (g_imageMouse.empty() ? "" : " [" + g_imageMouse[0] + "]") +
                        (ourMouse.empty() ? "" : " [" + ourMouse[0] + "]");
                for (const std::string& e : g_imageMouse) (e[0] == 'h' ? pointerHides : pointerShows) += 1;
                if (d.empty() && ourDanger != theirDanger) d = "danger map";
            }
            // Coverage round 22 (its own stream; after the round's move, compared with it): one round in three a
            // direct call of the image's advManager::moveHero or teleportTo against ours on a crafted state.
            //  0: teleportTo of a hero of the player as a network peer's (isRemoteMove: restoreCell, then
            //     obscureCell; GOG 0x41db7f, 0x41dc7b) onto a free land cell;
            //  1: a computer's step into a cell an object blocks (not an entrance): validMove fails after the
            //     trigger checks, the movement zeroed, endMoveHero (0x480cd8..0x480cfc);
            //  2: a hero in a boat (flag 0x40000, put next to a boat on the water) steps onto that boat: the BOAT
            //     case's endMoveHero (0x480c25, 0x480c43); put back after;
            //  3: a hero steps onto an event object's cell next to a wandering monster whose model loses the player
            //     its current hero (demobilized): the event's inlined stopCursor with the current hero -1 after
            //     endMoveHero (0x4816f2, 0x4816f4), then handleMapEvent.
            if (d.empty()) {
                std::mt19937 rq(uint32_t(round) * 2246822519u + uint32_t(rd.p) * 97u + uint32_t(moves + determined) * 7u + 22u);
                const int kind = rq() % 3 == 0 ? int(rq() % 6) : -1;
                std::vector<int> mine;
                for (int k = 0; k < ps.heroCount && k < 8; ++k) {
                    const int32_t id = ps.heroes[size_t(k)];
                    if (id >= 0 && size_t(id) < game.heroes.size() && game.heroes[size_t(id)].z >= 0 &&
                        !(game.heroes[size_t(id)].flags & 0x40000))
                        mine.push_back(id);
                }
                const MapBody& b = game.map.map.body;
                const int32_t size = b.size;
                auto cellAt = [&](int32_t x, int32_t y, int32_t z) -> const MapCell* {
                    if (x < 0 || y < 0 || x >= size || y >= size || z < 0 || z > b.underground) return nullptr;
                    return &b.cells[size_t((int64_t(z) * size + y) * size + x)];
                };
                auto freeLand = [&](const MapCell* c) { return c && c->objectType == 0 && !(c->flags & 0x1000) && c->terrain < 8; };
                auto freeWater = [&](const MapCell* c) { return c && c->objectType == 0 && !(c->flags & 0x1000) && c->terrain == 8; };
                // Both sides' hero to another cell (as StepOutOfTowns does).
                auto place = [&](int id, int32_t x, int32_t y, int32_t z) {
                    HeroState& h = game.heroes[size_t(id)];
                    if (h3::adv::RestoreCell(h, w.sw) != 0) return false;
                    h.x = int16_t(x), h.y = int16_t(y), h.z = int16_t(z);
                    if (h3::adv::ObscureCell(h, w.sw) != 0) return false;
                    uint8_t* he = nmtest::HeroAt(g, id);
                    ref::CallThis<void>(kRestore, static_cast<void*>(he));
                    std::memcpy(he, &h.x, 2);
                    std::memcpy(he + 2, &h.y, 2);
                    std::memcpy(he + 4, &h.z, 2);
                    ref::CallThis<void>(kObscure, static_cast<void*>(he), 0x22, id);
                    return true;
                };
                auto setCurrent = [&](int id) {
                    ps.currentHero = id;
                    nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 4, uint32_t(id));
                };
                auto setFlags = [&](int id, uint32_t flags) {
                    game.heroes[size_t(id)].flags = flags;
                    std::memcpy(nmtest::HeroAt(g, id) + 0x105, &flags, 4);
                };
                auto setMovement = [&](int id, int32_t mp) {
                    game.heroes[size_t(id)].movement = mp;
                    nmtest::Put32(nmtest::HeroAt(g, id) + 0x4d, uint32_t(mp));
                };
                // The step itself on both sides: the results compared.
                auto step = [&](int id, int dir, bool computer, bool standEnd = false, bool remote = false) -> std::string {
                    setCurrent(id);
                    const uint32_t streams = uint32_t(rq());
                    oh.side.rng.seed(streams);
                    g_imageSide.rng.seed(streams);
                    uint32_t ourTrigger = 0, theirTrigger = 0;
                    int32_t ourNoMove = 0, theirNoMove = 0, ourFought = 0, theirFought = 0;
                    MapCell* ourCell = nullptr;
                    // GF-NETSTUB-22 (its own stream): one own step in two with adventure control and g_remoteOn 1 in
                    // the image (sendMapChange's gate; ours: the host's), its CMCMoveHero compared; put back after.
                    std::mt19937 nq(streams * 2654435761u + uint32_t(id) * 97u + uint32_t(dir) + 22u);
                    const bool sendStep = !remote && nq() % 2 == 0;
                    static constexpr ref::Addr kControlGog = {0x6977d8, 0};  // GOG 0x697788
                    static constexpr ref::Addr kRemoteOnStepGog = {0x69959c, 0};  // GOG 0x69954c
                    const int32_t controlWas = *At<int32_t>(kControlGog), remoteOnWas = *At<int32_t>(kRemoteOnStepGog);
                    std::vector<std::vector<uint8_t>> ourSends;
                    const auto savedSend = rd.oc.sendMapChange;
                    if (sendStep)
                        rd.oc.sendMapChange = [&ourSends](const std::vector<uint8_t>& m) { ourSends.push_back(m); };
                    struct SendBack {
                        std::function<void(const std::vector<uint8_t>&)>& hook;
                        std::function<void(const std::vector<uint8_t>&)> was;
                        int32_t control, remoteOn;
                        ~SendBack() {
                            hook = was;
                            *At<int32_t>(kControlGog) = control;
                            *At<int32_t>(kRemoteOnStepGog) = remoteOn;
                        }
                    } sendBack{rd.oc.sendMapChange, savedSend, controlWas, remoteOnWas};
                    if (h3::adv::AdvMoveHero(oh.step, dir, standEnd, ourTrigger, ourNoMove, computer, ourFought, remote, ourCell) != 0)
                        return "-cov22: moveHero not reproduced";
                    if (sendStep) {
                        *At<int32_t>(kControlGog) = 1;
                        *At<int32_t>(kRemoteOnStepGog) = 1;
                    }
                    g_imageChanges.clear();
                    void* theirCell = nullptr;
                    if (!Guarded([&] {
                            theirCell = ref::CallThis<void*>(kAdvStep, static_cast<void*>(ImageAdv()), dir, uint32_t(standEnd),
                                                             static_cast<void*>(&theirTrigger), static_cast<void*>(&theirNoMove),
                                                             uint32_t(computer), static_cast<void*>(&theirFought),
                                                             uint32_t(remote));
                        }))
                        return "cov22: the image's moveHero faulted";
                    if (sendStep) {
                        ++moveSends;
                        if (g_imageChanges != ourSends) {
                            auto hex = [](const std::vector<std::vector<uint8_t>>& v) {
                                std::string t;
                                for (const auto& m : v) {
                                    t += " ";
                                    for (uint8_t c : m) {
                                        char x[3];
                                        std::snprintf(x, sizeof x, "%02x", c);
                                        t += x;
                                    }
                                }
                                return t;
                            };
                            return "GF-NETSTUB-22: moveHero's CMCMoveHero (image" + hex(g_imageChanges) + ", ours" +
                                   hex(ourSends) + ")";
                        }
                    }
                    if (ImageCellIndex(theirCell) != oh.CellIndex(ourCell)) return "cov22: moveHero's event cell";
                    if (theirNoMove != ourNoMove || theirFought != ourFought) return "cov22: moveHero's noMove / foughtBattle";
                    if ((theirTrigger & h3::adv::kPointMask) != (ourTrigger & h3::adv::kPointMask)) return "cov22: moveHero's trigger";
                    return {};
                };
                std::string cd;
                if (kind == 0 && !mine.empty()) {
                    const int id = mine[rq() % mine.size()];
                    for (int t = 0; t < 400 && cd.empty(); ++t) {
                        const int32_t x = int32_t(rq() % uint32_t(size)), y = int32_t(rq() % uint32_t(size));
                        const int32_t z = int32_t(rq() % uint32_t(b.underground + 1));
                        if (!freeLand(cellAt(x, y, z))) continue;
                        const uint32_t to = h3::adv::MakePoint(x, y, z);
                        const bool draw = rq() % 2;
                        // SP-23 (its own stream): one teleport in three is our own (not remote, not a replay, no
                        // drawing): its CMCTeleportHero map change is compared with the image's.
                        std::mt19937 sq(uint32_t(t) * 7919u + uint32_t(id) * 31u + uint32_t(to));
                        const bool remote = sq() % 3 != 0;
                        const bool drawn = remote && draw;
                        // GF-NETSTUB-18 (its own stream): one remote teleport in two with g_remoteOn 1 on both sides
                        // (onTeleportHero on the waiting machine: setHeroContext's network arm inside), a network
                        // protocol with g_localGamePos 0..7; put back after.
                        std::mt19937 tq(uint32_t(t) * 104729u + uint32_t(id) * 17u + uint32_t(to) * 3u + 18u);
                        const bool netTeleport = remote && tq() % 2 == 0;
                        static constexpr ref::Addr kRemoteOnGog = {0x69959c, 0};  // GOG 0x69954c
                        static constexpr ref::Addr kNetProtocolGog = {0x698a40, 0};  // GOG 0x6989f0
                        static constexpr ref::Addr kLocalGamePosGog = {0x6995a4, 0};  // GOG 0x699554
                        const int32_t remoteWas = *At<int32_t>(kRemoteOnGog), protocolWas = *At<int32_t>(kNetProtocolGog);
                        const int32_t localPosWas = *At<int32_t>(kLocalGamePosGog);
                        if (netTeleport) {
                            const int32_t localPos = int32_t(tq() % 8);
                            *At<int32_t>(kRemoteOnGog) = 1;
                            *At<int32_t>(kNetProtocolGog) = 1;
                            *At<int32_t>(kLocalGamePosGog) = localPos;
                            oh.hc.remoteOn = 1;
                            oh.hc.goSolo = mw.goSolo;
                            oh.hc.localGamePos = localPos;
                            // g_followPlayerMode [GOG 0x682a38] as the image has it (the stand's 1): with ours left 0,
                            // our setHeroContext took the network arm's early return where the image went on (the
                            // complete draw and the ambient terrain; H3_FULL maps).
                            oh.hc.followPlayerMode = *At<uint8_t>(ref::Addr{0x682a88, 0}) != 0;
                            ++netTeleports;
                        }
                        std::vector<std::vector<uint8_t>> ourChanges;
                        const auto savedSend = rd.oc.sendMapChange;
                        rd.oc.sendMapChange = [&ourChanges](const std::vector<uint8_t>& m) { ourChanges.push_back(m); };
                        const int tr = h3::adv::TeleportTo(oh.spells, id, to, remote, drawn, false);
                        rd.oc.sendMapChange = savedSend;
                        struct NetBack {
                            OurHost& oh;
                            int32_t remote, protocol, localPos;
                            ~NetBack() {
                                *At<int32_t>(kRemoteOnGog) = remote;
                                *At<int32_t>(kNetProtocolGog) = protocol;
                                *At<int32_t>(kLocalGamePosGog) = localPos;
                                oh.hc.remoteOn = 0;
                                oh.hc.followPlayerMode = 0;
                                oh.hc.goSolo = 0;
                                oh.hc.localGamePos = 0;
                            }
                        } netBack{oh, remoteWas, protocolWas, localPosWas};
                        if (tr != 0) {
                            cd = "-cov22: teleportTo not reproduced";
                            break;
                        }
                        g_imageChanges.clear();
                        if (!Guarded([&] {
                                ref::CallThis<void>(kTeleportTo, static_cast<void*>(ImageAdv()),
                                                    static_cast<void*>(nmtest::HeroAt(g, id)), to, "", uint32_t(remote),
                                                    uint32_t(drawn), 0);
                            }))
                            cd = "cov22: the image's teleportTo faulted";
                        else if (g_imageChanges != ourChanges)
                            cd = "SP-23: teleportTo's map changes (image " + std::to_string(g_imageChanges.size()) +
                                 ", ours " + std::to_string(ourChanges.size()) + ")";
                        ++c22Counts[remote ? 0 : 6];
                        break;
                    }
                } else if (kind == 1 && !mine.empty()) {
                    const int id = mine[rq() % mine.size()];
                    const HeroState& h = game.heroes[size_t(id)];
                    for (int dir = 0; dir < 8; ++dir) {
                        const h3::adv::Direction dd = h3::adv::kDirections[size_t(dir)];
                        const MapCell* c = cellAt(h.x + dd.dx, h.y + dd.dy, h.z);
                        if (!c || c->objectType == 0 || (c->flags & 0x1000) || c->terrain >= 8) continue;
                        setMovement(id, h.maxMovement > 1000 ? h.maxMovement : 1500);
                        cd = step(id, dir, true);
                        ++c22Counts[1];
                        break;
                    }
                    // GF-NETSTUB-22: then a step onto a free land cell (a valid move: moveHero sends its CMCMoveHero
                    // past validMove; the steps above mostly end at a blocked cell before it).
                    for (int dir = 0; dir < 8 && cd.empty(); ++dir) {
                        const HeroState& hh = game.heroes[size_t(id)];
                        const h3::adv::Direction dd = h3::adv::kDirections[size_t(dir)];
                        if (!freeLand(cellAt(hh.x + dd.dx, hh.y + dd.dy, hh.z))) continue;
                        setMovement(id, hh.maxMovement > 1000 ? hh.maxMovement : 1500);
                        cd = step(id, dir, true);
                        ++freeSteps;
                        break;
                    }
                } else if (kind == 2 && !mine.empty()) {
                    const int id = mine[rq() % mine.size()];
                    const std::vector<h3::map::Boat>& boats = game.map.map.objects.boats;
                    for (size_t bi = 0; bi < boats.size() && cd.empty(); ++bi) {
                        const h3::map::Boat& bt = boats[(bi + rq() % boats.size()) % boats.size()];
                        if (!bt.active || int16_t(bt.x) < 0) continue;
                        const MapCell* bc = cellAt(bt.x, bt.y, bt.z);
                        if (!bc || bc->objectType != h3::adv::object::kBoat || !(bc->flags & 0x1000)) continue;
                        int found = -1;
                        for (int dir = 0; dir < 8 && found < 0; ++dir) {
                            const h3::adv::Direction dd = h3::adv::kDirections[size_t(dir)];
                            if (freeWater(cellAt(bt.x - dd.dx, bt.y - dd.dy, bt.z))) found = dir;
                        }
                        if (found < 0) continue;
                        const h3::adv::Direction dd = h3::adv::kDirections[size_t(found)];
                        const HeroState was = game.heroes[size_t(id)];
                        if (!place(id, bt.x - dd.dx, bt.y - dd.dy, bt.z)) {
                            cd = "-cov22: the hero's placement";
                            break;
                        }
                        setFlags(id, was.flags | 0x40000u);
                        setMovement(id, 1500);
                        cd = step(id, found, true);
                        // Back on both sides: the flag, then the hero's cell.
                        setFlags(id, game.heroes[size_t(id)].flags & ~0x40000u);
                        if (!place(id, was.x, was.y, was.z) && cd.empty()) cd = "-cov22: the hero's placement back";
                        ++c22Counts[2];
                        break;
                    }
                } else if (kind == 3 && !mine.empty()) {
                    const int id = mine[rq() % mine.size()];
                    // A free land cell next to a monster made an event object for the step (all players, computers
                    // too: hasTriggerableEvent), a free land cell next to it for the hero.
                    for (int t = 0; t < 4000 && cd.empty(); ++t) {
                        const size_t mi = rq() % b.cells.size();
                        const MapCell& mc = b.cells[mi];
                        if (mc.objectType != h3::adv::object::kMonster || !(mc.flags & 0x1000)) continue;
                        const int32_t mx = int32_t(mi % size_t(size)), my = int32_t(mi / size_t(size) % size_t(size)),
                                      mz = int32_t(mi / (size_t(size) * size_t(size)));
                        int to = -1, from = -1;
                        for (int d1 = 0; d1 < 8 && to < 0; ++d1) {
                            const h3::adv::Direction a = h3::adv::kDirections[size_t(d1)];
                            // findAdjacentMonster starts at the event's own row (a trigger without exitTop): the
                            // monster on that row or below it.
                            if (a.dy > 0 || !freeLand(cellAt(mx + a.dx, my + a.dy, mz))) continue;
                            for (int d2 = 0; d2 < 8; ++d2) {
                                const h3::adv::Direction c2 = h3::adv::kDirections[size_t(d2)];
                                const int32_t fx = mx + a.dx - c2.dx, fy = my + a.dy - c2.dy;
                                if ((fx == mx && fy == my) || !freeLand(cellAt(fx, fy, mz))) continue;
                                to = d1, from = d2;
                                break;
                            }
                        }
                        if (to < 0) continue;
                        const h3::adv::Direction a = h3::adv::kDirections[size_t(to)], c2 = h3::adv::kDirections[size_t(from)];
                        const int32_t ex = mx + a.dx, ey = my + a.dy;
                        const size_t ei = size_t((int64_t(mz) * size + ey) * size + ex);
                        MapCell& ec = game.map.map.body.cells[ei];
                        uint8_t* iec = ImageCells() + ei * 0x26;
                        const MapCell ecWas = ec;
                        std::array<uint8_t, 0x26> iecWas{};
                        std::memcpy(iecWas.data(), iec, 0x26);
                        if (!place(id, ex - c2.dx, ey - c2.dy, mz)) {
                            cd = "-cov22: the hero's placement";
                            break;
                        }
                        ec.objectType = 26;
                        ec.flags = uint16_t(ec.flags | 0x1000);
                        ec.setup = 0xffu << 10 | 0x40000u;
                        std::memcpy(iec, &ec.setup, 4);
                        std::memcpy(iec + 0x0c, &ec.flags, 2);
                        std::memcpy(iec + 0x1e, &ec.objectType, 4);
                        setMovement(id, 1500);
                        g_c22KillCurrent = true;
                        const size_t logBefore = oh.side.log.size();
                        // standEnd: a flying hero (the movers' spells) meets the monster only where it stops.
                        cd = step(id, from, true, true);
                        g_c22KillCurrent = false;
                        if (std::getenv("H3_C22_TRACE"))
                            std::fprintf(stderr, "[c22 kind 3] hero %d step %d to %d,%d (now %d,%d) extra %x: log %zu -> %zu, current %d / image %d, mobile %d, '%s'%c",
                                         id, from, ex, ey, game.heroes[size_t(id)].x, game.heroes[size_t(id)].y,
                                         unsigned(b.tileVision[ei * 2] | b.tileVision[ei * 2 + 1] << 8),
                                         logBefore, oh.side.log.size(), ps.currentHero,
                                         int32_t(h3mtest::U32At(nmtest::PlayerAt(g, rd.p) + 4)), int(oh.adv.curHeroMobile),
                                         cd.c_str(), 10);
                        // The event cell back, then the hero (taken off the map by the move and left there by the
                        // lost-hero model) put on it on both sides.
                        ec = ecWas;
                        std::memcpy(iec, iecWas.data(), 0x26);
                        HeroState& kh = game.heroes[size_t(id)];
                        if (!oh.adv.curHeroMobile && cd.empty()) {
                            if (h3::adv::ObscureCell(kh, w.sw) != 0) cd = "-cov22: obscureCell after the step";
                            ref::CallThis<void>(kObscure, static_cast<void*>(nmtest::HeroAt(g, id)), 0x22, id);
                        }
                        ++c22Counts[3];
                        break;
                    }
                }
                if (kind == 5 && !mine.empty()) {
                    // A network peer's step replayed (isRemoteMove; g_remoteOn and g_followPlayerMode 0 on both
                    // sides): no movement or validMove checks, the hero's cell restored once more (GOG 0x481152,
                    // 0x48115f, 0x481166), no adjacent monster; onto a free land cell.
                    const int id = mine[rq() % mine.size()];
                    const HeroState& h = game.heroes[size_t(id)];
                    for (int dir = 0; dir < 8; ++dir) {
                        const int dd = (dir + int(rq() % 8)) % 8;
                        const h3::adv::Direction dv = h3::adv::kDirections[size_t(dd)];
                        if (!freeLand(cellAt(h.x + dv.dx, h.y + dv.dy, h.z))) continue;
                        // g_followPlayerMode [GOG 0x682a38] and g_remoteOn [0x69954c] of the image read for ours, the
                        // mode 0 one step in two (its restoreCell), put back after.
                        constexpr ref::Addr kFollow = {0x682a88, 0}, kRemoteOn = {0x69959c, 0};
                        const uint8_t followWas = *At<uint8_t>(kFollow);
                        if (rq() % 2) *At<uint8_t>(kFollow) = 0;
                        oh.step.followPlayerMode = *At<uint8_t>(kFollow) != 0;
                        oh.step.remoteOn = *At<int32_t>(kRemoteOn) != 0;
                        // GF-NETSTUB-17 (its own stream): one step in two with g_remoteOn 1 on both sides (onMoveHero
                        // on the waiting machine): the current player human or a computer, local or not, a network
                        // protocol with g_localGamePos 0..7 (the team radar's test); another machine's player's step
                        // takes moveHero's early exit (the hero one cell on, demobilizeCurrHero(0, 1), no event cell).
                        // The flags are put back after.
                        std::mt19937 mq(uint32_t(round) * 40503u + uint32_t(id) * 13u + uint32_t(dd) * 5u + 17u);
                        const bool net = mq() % 4 != 0;
                        static constexpr ref::Addr kRemoteOnGog = {0x69959c, 0};  // GOG 0x69954c
                        static constexpr ref::Addr kNetProtocolGog = {0x698a40, 0};  // GOG 0x6989f0
                        static constexpr ref::Addr kLocalGamePosGog = {0x6995a4, 0};  // GOG 0x699554
                        constexpr int kIsLocalField = 0xe1, kIsHumanField = 0xe2;
                        uint8_t* ip = nmtest::PlayerAt(g, rd.p);
                        const uint8_t humanWas = game.players[size_t(rd.p)].human, localWas = oh.hc.isLocal[size_t(rd.p)];
                        const uint8_t imageHumanWas = ip[kIsHumanField], imageLocalWas = ip[kIsLocalField];
                        const int32_t remoteWas = *At<int32_t>(kRemoteOnGog), protocolWas = *At<int32_t>(kNetProtocolGog);
                        const int32_t localPosWas = *At<int32_t>(kLocalGamePosGog);
                        bool early = false;
                        if (net) {
                            // Another machine's player: a human not local, or a computer (local or not; a local
                            // human's setHeroContext draws the adventure window, which the stand does not patch).
                            // g_followPlayerMode set explicitly (the stand's is 1): 0 for two network steps in three -
                            // the early exit - and 1 for the rest (the step goes on as a local one).
                            const uint8_t human = uint8_t(mq() % 2), local = human ? 0 : uint8_t(mq() % 2);
                            *At<uint8_t>(kFollow) = uint8_t(netSteps[1] > 2 * netSteps[0]);
                            oh.step.followPlayerMode = *At<uint8_t>(kFollow) != 0;
                            game.players[size_t(rd.p)].human = human;
                            ip[kIsHumanField] = human;
                            oh.hc.isLocal[size_t(rd.p)] = local;
                            ip[kIsLocalField] = local;
                            const int32_t localPos = int32_t(mq() % 8);
                            *At<int32_t>(kRemoteOnGog) = 1;
                            *At<int32_t>(kNetProtocolGog) = 1;
                            *At<int32_t>(kLocalGamePosGog) = localPos;
                            oh.step.remoteOn = true;
                            oh.hc.localGamePos = localPos;
                            early = !oh.step.followPlayerMode;
                        }
                        // The same flags for setHeroContext (its network arm returns before restoreCell and the reseed:
                        // moveHero's mobilizeCurrHero of a hero not mobile reaches it; an H3_FULL map), as kind 0 sets
                        // them; g_goSolo is the round's.
                        oh.hc.remoteOn = oh.step.remoteOn;
                        oh.hc.followPlayerMode = oh.step.followPlayerMode;
                        oh.hc.goSolo = mw.goSolo;
                        cd = step(id, dd, rq() % 2 == 0, false, true);
                        if (net) {
                            ++netSteps[early ? 1 : 0];
                            game.players[size_t(rd.p)].human = humanWas;
                            ip[kIsHumanField] = imageHumanWas;
                            oh.hc.isLocal[size_t(rd.p)] = localWas;
                            ip[kIsLocalField] = imageLocalWas;
                            *At<int32_t>(kRemoteOnGog) = remoteWas;
                            *At<int32_t>(kNetProtocolGog) = protocolWas;
                            *At<int32_t>(kLocalGamePosGog) = localPosWas;
                            oh.hc.localGamePos = 0;
                        }
                        *At<uint8_t>(kFollow) = followWas;
                        oh.step.followPlayerMode = false;
                        oh.step.remoteOn = false;
                        oh.hc.remoteOn = 0;
                        oh.hc.followPlayerMode = 0;
                        oh.hc.goSolo = 0;
                        ++c22Counts[5];
                        break;
                    }
                }
                if (kind == 4 && !mine.empty() && !game.towns.empty()) {
                    // town::view's end (its town screen, executive::callManager, a no-op; g_townManager a
                    // stand-in): a visitor, the watched player its owner or not (GOG 0x5be271..0x5be2ae).
                    const int id = mine[rq() % mine.size()];
                    const size_t ti = rq() % game.towns.size();
                    TownState& t = game.towns[ti];
                    uint8_t* it = aiturn::ImageTown(g, ti);
                    const int32_t visitorWas = t.visitingHero;
                    t.visitingHero = id;
                    nmtest::Put32(it + 0x10, uint32_t(id));
                    const int32_t watch = rq() % 3 ? int32_t(game.heroes[size_t(id)].owner) : int32_t(rq() % 9) - 1;
                    constexpr ref::Addr kTownViewEng = {0x5be610, 0}, kCallManager = {0x4b09d0, 0};
                    constexpr ref::Addr kTownManager = {0x69954c, 0}, kWatch = {0x6977dc, 0};
                    static uint8_t manager[0x100] = {};
                    const uint32_t managerWas = *At<uint32_t>(kTownManager);
                    const int32_t watchWas = *At<int32_t>(kWatch);
                    *At<uint32_t>(kTownManager) = uint32_t(uintptr_t(manager));
                    *At<int32_t>(kWatch) = watch;
                    if (h3::adv::TownViewEnd(oh.hc, id, watch) != 0) {
                        cd = "-cov22: townViewEnd not reproduced";
                    } else {
                        nmtest::CallPatch noScreen(kTownViewEng, kCallManager, 0, 0xb4, reinterpret_cast<const void*>(&NoCallManager));
                        if (!noScreen.Ok() ||
                            !Guarded([&] { ref::CallThis<void>(kTownViewEng, static_cast<void*>(it), 0); }))
                            cd = "cov22: the image's town::view faulted";
                    }
                    *At<uint32_t>(kTownManager) = managerWas;
                    *At<int32_t>(kWatch) = watchWas;
                    t.visitingHero = visitorWas;
                    nmtest::Put32(it + 0x10, uint32_t(visitorWas));
                    ++c22Counts[4];
                }
                // ADV-F14 (its own stream; after a kind-5 step, one in two): a network peer's CMCMoveHero from a
                // modified client - a hero of the player on the first or last column (row 1..size-2, a free land
                // cell) stepping off the map (isRemoteMove, standEnd 0), with cell (0,0,0) a trigger (flag 0x1000 set
                // on both sides for the step). getCell of the off-map point is cell 0 on both sides, so the step meets
                // a trigger; validMoveWithEvent's destination-outside-the-map return 0 (GOG 0x481bd3) sends it on as a
                // plain step to the off-map point (its raw cell: the previous / next row's end). Cell 0's flags and the
                // hero's place are put back after (the hero from its off-map cell, both sides alike).
                std::mt19937 oq(uint32_t(round) * 2654435769u + uint32_t(rd.p) * 61u + uint32_t(moves + determined) * 3u + 14u);
                if (cd.empty() && kind == 5 && !mine.empty() && oq() % 2 == 0 && size > 3) {
                    const int id = mine[oq() % mine.size()];
                    const HeroState was = game.heroes[size_t(id)];
                    int32_t fx = -1, fy = -1, fz = 0, fd = -1;
                    for (int t = 0; t < 200 && fd < 0; ++t) {
                        const int32_t x = oq() % 2 ? 0 : size - 1, y = 1 + int32_t(oq() % uint32_t(size - 2));
                        const int32_t z = int32_t(oq() % uint32_t(b.underground + 1));
                        if (!freeLand(cellAt(x, y, z))) continue;
                        const int first = int(oq() % 8);
                        for (int k = 0; k < 8 && fd < 0; ++k) {
                            const int dd = (first + k) % 8;
                            const h3::adv::Direction dv = h3::adv::kDirections[size_t(dd)];
                            if (dv.dx != (x == 0 ? -1 : 1) || y + dv.dy < 0 || y + dv.dy >= size) continue;
                            fx = x, fy = y, fz = z, fd = dd;
                        }
                    }
                    if (fd >= 0 && place(id, fx, fy, fz)) {
                        MapCell& c0 = game.map.map.body.cells[0];
                        uint8_t* ic0 = ImageCells();
                        const uint16_t c0Was = c0.flags;
                        uint16_t ic0Was;
                        std::memcpy(&ic0Was, ic0 + 0x0c, 2);
                        c0.flags = uint16_t(c0.flags | 0x1000);
                        const uint16_t ic0Now = uint16_t(ic0Was | 0x1000);
                        std::memcpy(ic0 + 0x0c, &ic0Now, 2);
                        setMovement(id, int32_t(oq() % 3 == 0 ? 0 : 1500));
                        cd = step(id, fd, oq() % 2 == 0, false, true);
                        c0.flags = c0Was;
                        std::memcpy(ic0 + 0x0c, &ic0Was, 2);
                        const HeroState& now = game.heroes[size_t(id)];
                        offMapSteps += now.x < 0 || now.x >= size;
                        if (!place(id, was.x, was.y, was.z) && cd.empty()) cd = "-ADV-F14: the hero's placement back";
                    } else if (fd >= 0 && cd.empty()) {
                        cd = "-ADV-F14: the hero's placement";
                    }
                    ++offMapTries;
                }
                // GF-NETSTUB-16 (its own stream; one round in three without another kind): setHeroContext(id, 0, 0,
                // 0) with g_remoteOn 1 on both sides - the current player human or a computer, local or not,
                // g_followPlayerMode and g_completeDrawMessageBypass 0 or 1, g_goSolo as the round set it, a network
                // protocol (not the hot seat) with g_localGamePos 0..7 for isLastHuman. The arm (advmgr.cpp:7573-7581)
                // returns before restoreCell for another machine's player; the round's compare checks the cells and
                // the advManager fields. The flags are put back after.
                std::mt19937 nq(uint32_t(round) * 2654435761u + uint32_t(rd.p) * 131u + uint32_t(moves + determined) * 11u + 16u);
                if (cd.empty() && kind == -1 && !mine.empty() && nq() % 3 == 0) {
                    static constexpr ref::Addr kRemoteOnGog = {0x69959c, 0};  // GOG 0x69954c
                    static constexpr ref::Addr kFollowGog = {0x682a88, 0};  // GOG 0x682a38
                    static constexpr ref::Addr kNetProtocolGog = {0x698a40, 0};  // GOG 0x6989f0
                    static constexpr ref::Addr kLocalGamePosGog = {0x6995a4, 0};  // GOG 0x699554
                    constexpr int kIsLocalField = 0xe1, kIsHumanField = 0xe2;
                    const int id = mine[nq() % mine.size()];
                    uint8_t* ip = nmtest::PlayerAt(g, rd.p);
                    const uint8_t humanWas = game.players[size_t(rd.p)].human, localWas = oh.hc.isLocal[size_t(rd.p)];
                    const uint8_t imageHumanWas = ip[kIsHumanField], imageLocalWas = ip[kIsLocalField];
                    const int32_t remoteWas = *At<int32_t>(kRemoteOnGog), protocolWas = *At<int32_t>(kNetProtocolGog);
                    const int32_t localPosWas = *At<int32_t>(kLocalGamePosGog);
                    const uint8_t followWas = *At<uint8_t>(kFollowGog), bypassWas = oh.adv.messageBypass;
                    const uint8_t human = uint8_t(nq() % 2), local = uint8_t(nq() % 2);
                    game.players[size_t(rd.p)].human = human;
                    ip[kIsHumanField] = human;
                    oh.hc.isLocal[size_t(rd.p)] = local;
                    ip[kIsLocalField] = local;
                    *At<int32_t>(kRemoteOnGog) = 1;
                    *At<int32_t>(kNetProtocolGog) = 1;  // TCP/IP: getLocalPlayerGamePos reads g_localGamePos
                    const int32_t localPos = int32_t(nq() % 8);
                    *At<int32_t>(kLocalGamePosGog) = localPos;
                    const uint8_t follow = uint8_t(nq() % 4 == 0), bypass = uint8_t(nq() % 4 == 0);
                    *At<uint8_t>(kFollowGog) = follow;
                    oh.adv.messageBypass = bypass;
                    PutAdv(oh.adv, oh.hc.visibilityBit);
                    oh.hc.remoteOn = 1;
                    oh.hc.followPlayerMode = follow;
                    oh.hc.goSolo = mw.goSolo;
                    oh.hc.localGamePos = localPos;
                    // drawChanges 0: the arm comes before the drawn part (the route's seedTo / showRoute and the screen,
                    // which the stand does not patch for a direct call).
                    const bool draw = false;
                    (void)nq();
                    setCurrent(id);
                    if (h3::adv::SetHeroContext(oh.hc, id, 0, false, draw) != 0) {
                        cd = "-netstub16: setHeroContext not reproduced";
                    } else if (!Guarded([&] {
                                   ref::CallThis<void>(kHeroContext, static_cast<void*>(ImageAdv()), id, 0, 0,
                                                       uint32_t(draw));
                               })) {
                        cd = "netstub16: the image's setHeroContext faulted";
                    }
                    const bool other = human ? !local : (!mw.goSolo && !h3::game::IsLastHuman(game, localPos));
                    ++netContexts[!follow && !bypass && other ? 1 : 0];
                    oh.hc.remoteOn = 0;
                    oh.hc.followPlayerMode = 0;
                    oh.hc.goSolo = 0;
                    *At<int32_t>(kRemoteOnGog) = remoteWas;
                    *At<int32_t>(kNetProtocolGog) = protocolWas;
                    *At<int32_t>(kLocalGamePosGog) = localPosWas;
                    *At<uint8_t>(kFollowGog) = followWas;
                    // The model's and the image's flags back; messageBypass stays as set on both sides (compared).
                    game.players[size_t(rd.p)].human = humanWas;
                    ip[kIsHumanField] = imageHumanWas;
                    oh.hc.isLocal[size_t(rd.p)] = localWas;
                    ip[kIsLocalField] = imageLocalWas;
                    (void)bypassWas;
                }
                // The view's three functions with their screens (its own stream; one round in three without another kind):
                // setHeroContext(id), demobilizeCurrHero(0, 1) and setTownContext(town, 0, 1) - the view's origin, the
                // rectangle shown and the sounds' point. The town and the hero put back on both sides after.
                std::mt19937 vq(uint32_t(round) * 40503u + uint32_t(rd.p) * 977u + uint32_t(moves + determined) * 5u + 21u);
                if (cd.empty() && kind == -1 && !mine.empty() && !game.towns.empty() && vq() % 3 == 0) {
                    static constexpr ref::Addr kDemobilize = {0x4175e0, 0}, kTownContext = {0x417790, 0};
                    constexpr int kTownAt = 0x3f;
                    const int id = mine[vq() % mine.size()], town = int(vq() % game.towns.size());
                    uint8_t* ip = nmtest::PlayerAt(g, rd.p);
                    const uint8_t imageTown = ip[kTownAt];
                    const auto townWas = ps.currentTown;
                    if (vq() % 2) oh.adv.completeDrawEnabled = 1, oh.adv.inViewWorld = 0;  // demobilizeCurrHero draws
                    PutAdv(oh.adv, oh.hc.visibilityBit);
                    setCurrent(id);
                    void* adv = static_cast<void*>(ImageAdv());
                    if (h3::adv::SetHeroContext(oh.hc, id, 0, false, false) != 0 ||
                        h3::adv::DemobilizeCurrHero(oh.hc, false, true) != 0 ||
                        h3::adv::SetTownContext(oh.hc, town, false, true) != 0) {
                        cd = "-the view's contexts not reproduced";
                    } else if (!Guarded([&] {
                                   ref::CallThis<void>(kHeroContext, adv, id, 0, 0, 0);
                                   ref::CallThis<void>(kDemobilize, adv, 0, 1);
                                   ref::CallThis<void>(kTownContext, adv, town, 0, 1);
                               })) {
                        cd = "the image's contexts faulted";
                    }
                    ++viewContexts;
                    ps.currentTown = townWas;
                    ip[kTownAt] = imageTown;
                    setCurrent(id);
                    // castSpell(Summon Boat) of an expert with the boat it takes in the view, most often past the original's 19 x 17
                    // cells of it: a plain land cell beside the hero becomes water on both sides.
                    HeroState& sh = game.heroes[size_t(id)];
                    MapBody& sb = game.map.map.body;
                    const std::vector<h3::map::Boat>& sea = game.map.map.objects.boats;
                    const int boat = h3::adv::FindSummonableBoat(sh, sea, oh.hc.localPlayer);
                    MapCell* water = nullptr;
                    size_t waterAt = 0;
                    if (cd.empty() && boat >= 0 && sb.cells[size_t((int64_t(sh.z) * sb.size + sh.y) * sb.size + sh.x)].terrain < 8)
                        for (int k = 0; k < 9 && !water; ++k) {
                            const int32_t x = sh.x + k % 3 - 1, y = sh.y + k / 3 - 1;
                            if (k == 4 || x < 0 || y < 0 || x >= sb.size || y >= sb.size) continue;
                            waterAt = size_t((int64_t(sh.z) * sb.size + y) * sb.size + x);
                            MapCell& c = sb.cells[waterAt];
                            if (c.objectType == 0 && c.draws.empty() && c.terrain < 8) water = &c;
                        }
                    if (water) {
                        water->terrain = 8;
                        ImageCells()[waterAt * h3::map::kCellSize + 4] = 8;
                        const auto offset = [&](int cells, int plain) {
                            return vq() % 4 ? plain - 1 + int(vq() % uint32_t(cells - plain + 3)) : int(vq() % uint32_t(cells));
                        };
                        sh.learnedSpells[h3::adv::kSpellSummonBoat] = sh.availableSpells[h3::adv::kSpellSummonBoat] = 1;
                        for (int school = 14; school <= 17; ++school) sh.secSkill[school] = 3;
                        sh.spellPoints = 200;
                        nmtest::WriteHero(nmtest::HeroAt(g, id), sh);
                        const h3::map::Boat& b = sea[size_t(boat)];
                        const int offX = offset(h3::ui::Layout().viewW, 19), offY = offset(h3::ui::Layout().viewH, 17);
                        oh.adv.radarOrigin = h3::adv::MakePoint(int16_t(b.x) - offX, int16_t(b.y) - offY, int16_t(b.z));
                        PutAdv(oh.adv, oh.hc.visibilityBit);
                        if (h3::adv::CastSpell(oh.spells, h3::adv::kSpellSummonBoat) != 0)
                            cd = "-summonBoat not reproduced";
                        else if (!Guarded([&] { ref::CallThis<void>(kCastSpell, static_cast<void*>(ImageAdv()), int(h3::adv::kSpellSummonBoat)); }))
                            cd = "the image's summonBoat faulted";
                        ++viewSummons;
                    }
                }
                // HD-A6b (option runs only, a map's last round, its own stream: the other rounds stay as they are): a hero wearing
                // the Angel Wings whose record says it stands on a Border Gate (type 212, an entrance: what restoreCell
                // shows under it in moveHero) steps onto a hero of its player next to it on land: moveHero's
                // isFlying(1) canLand of the HERO case (SoD_SP's HiHook 0x480728) and the Angel Wings' fly level with
                // HeroFusion onto a hero's cell (LoHook 0x480158). The record put back on both sides after.
                std::mt19937 fq(uint32_t(round) * 1103515245u + uint32_t(rd.p) * 12345u + uint32_t(moves + determined) * 7u + 6u);
                if (cd.empty() && h3::mod::SodSpLoaded() && round == rounds - 1 && mine.size() >= 2) {
                    // Hero a steps onto hero b, put on a free land cell next to a (both sides, back after).
                    const size_t ai = fq() % mine.size();
                    const int fa = mine[ai], fb = mine[(ai + 1 + fq() % (mine.size() - 1)) % mine.size()];
                    const HeroState& ha = game.heroes[size_t(fa)];
                    int fdir = -1;
                    for (int k = 0; k < 8 && fdir < 0; ++k) {
                        const int dir = int((fq() + uint32_t(k)) % 8);
                        const h3::adv::Direction dd = h3::adv::kDirections[size_t(dir)];
                        const MapCell* src = cellAt(ha.x, ha.y, ha.z);
                        if (src && src->terrain < 8 && freeLand(cellAt(ha.x + dd.dx, ha.y + dd.dy, ha.z))) fdir = dir;
                    }
                    if (fdir >= 0) {
                        const h3::adv::Direction dd = h3::adv::kDirections[size_t(fdir)];
                        const HeroState bWas = game.heroes[size_t(fb)];
                        const int32_t tx = ha.x + dd.dx, ty = ha.y + dd.dy;
                        // Everything back after: the three cells (a's, the target, b's own) and both records, ours
                        // and the image's (the flier lands on b's cell, both heroes on it).
                        struct CellBack { size_t i; MapCell ours; std::array<uint8_t, 0x26> image; };
                        std::vector<CellBack> cells;
                        for (const std::array<int32_t, 3>& q : {std::array<int32_t, 3>{ha.x, ha.y, ha.z},
                                                                 std::array<int32_t, 3>{tx, ty, ha.z},
                                                                 std::array<int32_t, 3>{bWas.x, bWas.y, bWas.z}}) {
                            const size_t ci = size_t((int64_t(q[2]) * size + q[1]) * size + q[0]);
                            CellBack c{ci, game.map.map.body.cells[ci], {}};
                            std::memcpy(c.image.data(), ImageCells() + ci * 0x26, 0x26);
                            cells.push_back(c);
                        }
                        const HeroState aWas = game.heroes[size_t(fa)];
                        std::vector<uint8_t> aBytes(nmtest::HeroAt(g, fa), nmtest::HeroAt(g, fa) + h3::game::kHeroStateSize);
                        std::vector<uint8_t> bBytes(nmtest::HeroAt(g, fb), nmtest::HeroAt(g, fb) + h3::game::kHeroStateSize);
                        if (!place(fb, tx, ty, ha.z)) {
                            cd = "-HD-A6b: the second hero's placement";
                        } else {
                            HeroState& h = game.heroes[size_t(fa)];
                            uint8_t* ih = nmtest::HeroAt(g, fa);
                            h.objectTypeUnder = h3::mod::kFusionBorderGate;
                            h.objectBelowFlag = 1;
                            h.bodyArtifacts[1].id = 72;  // the Angel Wings in the cape slot
                            h.bodyArtifacts[1].extra = -1;
                            // HD-A6c (two in three, its own draw): a's own cell shows the Border Gate entrance too, so
                            // moveHero's canLand of the HERO case reads type 212 (SoD_SP's HiHook 0x480728; in play the
                            // cell shows HERO until restoreCell), and the route ends on b (a flier reaches the switch only
                            // at its destination). Both sides; put back with the cells and records above.
                            const bool ownGate = fq() % 3 != 0;
                            if (ownGate) {
                                h.destX = tx;
                                h.destY = ty;
                                h.destZ = int16_t(ha.z);
                            }
                            nmtest::WriteHero(ih, h);
                            if (ownGate) {
                                MapCell& own = game.map.map.body.cells[cells[0].i];
                                uint8_t* iown = ImageCells() + cells[0].i * 0x26;
                                own.objectType = h3::mod::kFusionBorderGate;
                                own.flags = uint16_t(own.flags | 0x1000);
                                const int32_t t = h3::mod::kFusionBorderGate;
                                std::memcpy(iown + 0x1e, &t, 4);
                                uint16_t f;
                                std::memcpy(&f, iown + 0x0c, 2);
                                f = uint16_t(f | 0x1000);
                                std::memcpy(iown + 0x0c, &f, 2);
                                ++fusionOwnCells;
                                // Half of those: the destination shows an entrance of an object one cannot enter
                                // (not a boat, hero, town or Border Gate) over b, so moveHero takes the default case's
                                // canLand (SoD_SP's HiHook 0x48087e). The step stops there (no visit: step() runs
                                // moveHero only).
                                int32_t blockType = -1;
                                for (const int32_t t : {79, 5, 101, 12, 93, 22, 29})
                                    if (blockType < 0 && w.sw.types && size_t(t) < w.sw.types->size() &&
                                        (*w.sw.types)[size_t(t)].cannotEnter)
                                        blockType = t;
                                if (blockType >= 0 && fq() % 2 == 0) {
                                    MapCell& dc = game.map.map.body.cells[cells[1].i];
                                    uint8_t* idc = ImageCells() + cells[1].i * 0x26;
                                    dc.objectType = blockType;
                                    dc.flags = uint16_t(dc.flags | 0x1000);
                                    std::memcpy(idc + 0x1e, &blockType, 4);
                                    uint16_t df;
                                    std::memcpy(&df, idc + 0x0c, 2);
                                    df = uint16_t(df | 0x1000);
                                    std::memcpy(idc + 0x0c, &df, 2);
                                    ++fusionBlockedDests;
                                }
                            }
                            setMovement(fa, 1500);
                            cd = step(fa, fdir, true);
                            if (std::getenv("H3_A6B_TRACE"))
                                std::fprintf(stderr, "[a6b] step a %d (%d,%d,%d) dir %d onto b %d: '%s', a now (%d,%d)\n", fa,
                                             aWas.x, aWas.y, aWas.z, fdir, fb, cd.c_str(), h.x, h.y);
                        }
                        if (cd.empty() || cd[0] == '-') {
                            for (const CellBack& c : cells) {
                                game.map.map.body.cells[c.i] = c.ours;
                                std::memcpy(ImageCells() + c.i * 0x26, c.image.data(), 0x26);
                            }
                            game.heroes[size_t(fa)] = aWas;
                            game.heroes[size_t(fb)] = bWas;
                            std::memcpy(nmtest::HeroAt(g, fa), aBytes.data(), aBytes.size());
                            std::memcpy(nmtest::HeroAt(g, fb), bBytes.data(), bBytes.size());
                        }
                        if (cd.empty() || cd[0] != '-') {
                            ++fusionSteps;
                        }
                    }
                }
                if (!cd.empty()) d = (cd[0] == '-' ? "-" : "") + std::string("kind ") + std::to_string(kind) + ": " + cd;
            }
            nmtest::Put32(imageSearch.data() + 0x6c, 0);
            AdoptNewBoats(game, g, boatsBefore);
            steps += oh.side.steps;
            events += oh.side.events;
            teleports += oh.side.teleports;
            casts += oh.side.casts;
            boats += ShowBoatRecords(game, recordsBefore);
            calls += int(oh.side.log.size());
            if (d.empty()) d = CompareLogs(g_imageSide.log, oh.side.log);
            if (d.empty()) d = aiturn::CompareFizzles();
            if (d.empty()) d = CompareAdv(oh.adv);
            NormalizeLostTargets(game, g);
            if (d.empty() && *At<int32_t>(kHourGlass) != mw.hourGlass) d = "hourglass";
            if (d.empty() && *At<int32_t>(kMoveActive) != mw.aiHeroMoveActive) d = "aiHeroMoveActive";
            for (int q = 0; q < 8 && d.empty(); ++q)
                if (h3mtest::I32At(At<uint8_t>(kAiPlayers) + 0x98 * q + 4) != rd.ai[size_t(q)].magusHutValue)
                    d = "magus hut value of player " + std::to_string(q) + ": " +
                        std::to_string(h3mtest::I32At(At<uint8_t>(kAiPlayers) + 0x98 * q + 4)) + "/" +
                        std::to_string(rd.ai[size_t(q)].magusHutValue);
            if (d.empty()) d = rd.Compare(run, g_imageEnds - endsBefore);
            if (d.empty() && ourTeleportRadars != g_teleportRadars)
                d = "teleportTo's updateRadar " + std::to_string(g_teleportRadars) + " vs " + std::to_string(ourTeleportRadars);
            if (!d.empty()) result = "round " + std::to_string(round) + " player " + std::to_string(rd.p) + ": " + d;
        }
        ref::CallThis<void>(kSearchClose, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = savedSearch.v;
        return result;
    });
    std::printf("  %d times the view set to a hero and a town, %d boats summoned in it%c", viewContexts, viewSummons, 10);
    std::printf("  the image showed the view %d times, the whole screen %d%c", aiturn::g_imageMapShown, aiturn::g_imageAllShown, 10);
    std::printf("  AI-02: %d drawn teleports (teleportTo's updateRadar)%c", g_teleportRadars, 10);
    std::printf("  %d maps after newMap; %d moves, %d choices of the hero (%d from a garrison), %d not reproduced; "
                "%d host calls: %d steps, %d events, %d teleports, %d spells, %d boats\n",
                maps0, moves, determined, fromGarrison, refused, calls, steps, events, teleports, casts, boats);
    std::printf("  validMove probes %d (%d valid; %d with the boat flag flipped, %d next to a hero on a Sanctuary, %d "
                "next to a hero off its record)\n",
                validMoves.calls, validMoves.valid, validMoves.boatFlips, validMoves.sanctuaries, validMoves.hidden);
    std::printf("  HD-A6b: HeroFusion validMove crafts: %d boat onto a hero, %d keyboard flights\n", validMoves.fusionBoat,
                validMoves.fusionFly);
    CHECK(validMoves.fusionBoat > 0 && validMoves.fusionFly > 0);
    std::printf("  BT-Q8-11: nextHero with a -1 in the list %d (%d found a hero, the image faulted %d)\n",
                nextHeroes.calls, nextHeroes.found, nextHeroes.faults);
    std::printf("  aiAttemptMove on the puzzle guess %d\n", guessMoves);
    std::printf("  OORR-Q7-13: moves with a -1 town and under 1000 gold %d: both stopped %d (the hero moved first %d), "
                "both ran %d\n", shipyardCases, shipyardBothStopped, shipyardMoved, shipyardBothRan);
    CHECK(shipyardBothStopped > 0);
    std::printf("  AI-16: the spell matrix's moves (spell: moves/spent mana):");
    for (int sp = 0; sp < 10; ++sp)
        if (sp != 4) std::printf(" %d:%d/%d", sp, matrixMoves[size_t(sp)], matrixSpent[size_t(sp)]);
    std::printf("; mana picks 0/cost-1/cost/plenty %d/%d/%d/%d%c", matrixManaPicks[0], matrixManaPicks[1],
                matrixManaPicks[2], matrixManaPicks[3], 10);
    for (int sp = 0; sp < 10; ++sp) CHECK(sp == 4 || matrixMoves[size_t(sp)] > 0);
    std::printf("  AI-16: layouts water ring / rock ring / the map's own: %d / %d / %d moves (%d cells changed), mana "
                "spent in %d / %d / %d, a cast or teleport in %d / %d / %d%c", matrixLayouts[0], matrixLayouts[1],
                matrixLayouts[2], matrixLayoutCells, matrixLayoutSpent[0], matrixLayoutSpent[1], matrixLayoutSpent[2],
                matrixLayoutCasts[0], matrixLayoutCasts[1], matrixLayoutCasts[2], 10);
    CHECK(matrixLayouts[0] > 0 && matrixLayouts[1] > 0);
#ifdef H3_HD_STAND
    // Under HD+'s rules the same draws give other valuations on both sides: no cast is left in the default sample.
    if (!h3::mod::HdMapRules())
#endif
        CHECK(matrixLayoutCasts[0] + matrixLayoutCasts[1] > 0);
    std::printf("  aiAttemptMove with the guess on the path's first step (cov22) %d\n", replans);
    std::printf("  %d rounds with a network message handler (cov21)%c", netHandlers, 10);
    std::printf("  cov22: %d remote teleports, %d steps into a blocked cell, %d boats onto a boat, %d steps with "
                "the current hero lost at an event, %d town views' ends, %d remote steps\n", c22Counts[0], c22Counts[1],
                c22Counts[2], c22Counts[3], c22Counts[4], c22Counts[5]);
    std::printf("  SP-23: %d own teleports with their CMCTeleportHero%c", c22Counts[6], 10);
    std::printf("  HD-A6b: %d Angel Wings steps from a Border Gate onto a hero of the player%c", fusionSteps, 10);
    std::printf("  HD-A6c: %d of them with the flier's own cell shown as the Border Gate (canLand 0x480728)%c", fusionOwnCells, 10);
    std::printf("  HD-A6c: %d of them onto an object one cannot enter (canLand 0x48087e)%c", fusionBlockedDests, 10);
    if (h3::mod::SodSpLoaded()) CHECK(fusionSteps > 0);
    std::printf("  ADV-F14: %d remote steps off the map's edge onto a trigger cell 0 (%d heroes left off the map)%c", offMapTries,
                offMapSteps, 10);
    std::printf("  GF-NETSTUB-22: %d own steps with their CMCMoveHero, %d steps onto a free cell%c", moveSends, freeSteps,
                10);
    std::printf("  BT2-A2/B2: %d rounds with the pointer visible, %d hidePointer, %d showPointer (the image's)%c",
                pointerRounds, pointerHides, pointerShows, 10);

    std::printf("  GF-NETSTUB-16: %d network setHeroContext calls, %d of them by the network arm%c",
                netContexts[0] + netContexts[1], netContexts[1], 10);
    CHECK(netContexts[1] > 0 && netContexts[0] > 0);
    std::printf("  GF-NETSTUB-18: %d remote teleports with g_remoteOn%c", netTeleports, 10);
    CHECK(netTeleports > 0);
    std::printf("  GF-NETSTUB-17: %d remote steps with g_remoteOn, %d of them by the early exit%c",
                netSteps[0] + netSteps[1], netSteps[1], 10);
    CHECK(netSteps[1] > 0 && netSteps[0] > 0);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(moves > 50 && determined > 20 && steps > 60 && events > 10);
    CHECK(validMoves.calls > 100 && validMoves.valid > 0);
    CHECK(nextHeroes.calls > 0 && nextHeroes.found > 0 && nextHeroes.faults > 0);
    CHECK_EQ(bad, 0);
}

namespace {

// A path as the original's std::vector<pathCell> (+4 first, +8 last, +0xc end; 0x1e per record).
struct ImagePath {
    std::vector<uint8_t> data, vec = std::vector<uint8_t>(16, 0);
    explicit ImagePath(const std::vector<h3::adv::PathCell>& path) : data(path.size() * 0x1e + 1, 0) {
        for (size_t i = 0; i < path.size(); ++i) {
            uint8_t* e = data.data() + i * 0x1e;
            const h3::adv::PathCell& c = path[i];
            std::memcpy(e, &c.pos, 4);
            std::memcpy(e + 4, &c.flags, 4);
            std::memcpy(e + 8, &c.parent, 4);
            std::memcpy(e + 0xc, &c.guard, 4);
            std::memcpy(e + 0x10, &c.value, 4);
            std::memcpy(e + 0x14, &c.danger, 4);
            std::memcpy(e + 0x18, &c.cost, 2);
            std::memcpy(e + 0x1a, &c.order, 2);
            std::memcpy(e + 0x1c, &c.left, 2);
        }
        nmtest::Put32(vec.data() + 4, uint32_t(uintptr_t(data.data())));
        nmtest::Put32(vec.data() + 8, uint32_t(uintptr_t(data.data() + path.size() * 0x1e)));
        nmtest::Put32(vec.data() + 0xc, uint32_t(uintptr_t(data.data() + path.size() * 0x1e)));
    }
};

// A random way from the hero: steps in random directions inside the map, costs rising, random flags of the moves.
std::vector<h3::adv::PathCell> RandomPath(const HeroState& h, int32_t size, std::mt19937& r) {
    std::vector<h3::adv::PathCell> path(1 + r() % 14);
    int32_t x = h.x, y = h.y, cost = 0;
    uint32_t parent = h3::adv::MakePoint(x, y, h.z);
    for (h3::adv::PathCell& c : path) {
        const h3::adv::Direction d = h3::adv::kDirections[r() % 8];
        const int32_t jump = r() % 6 == 0 ? 1 + int32_t(r() % 5) : 1;
        x = std::clamp(x + d.dx * jump, 0, size - 1);
        y = std::clamp(y + d.dy * jump, 0, size - 1);
        c.pos = h3::adv::MakePoint(x, y, h.z);
        c.parent = parent;
        parent = c.pos;
        cost += int32_t(50 + r() % 600);
        c.cost = uint16_t(cost);
        c.flags = uint32_t(r() % 8) << 12;
        if (r() % 4) c.flags |= h3::adv::kCellGoesOn;
        if (r() % 3 == 0) c.flags |= h3::adv::kCellParentStops;
        if (r() % 5 == 0) c.flags |= h3::adv::kCellDoor;
        if (r() % 5 == 0) c.flags |= h3::adv::kCellFly;
        if (r() % 5 == 0) c.flags |= h3::adv::kCellWaterWalk;
        if (r() % 8 == 0) c.flags |= h3::adv::kCellBoat;
    }
    return path;
}

}  // namespace

TEST(Diff_AiMoveSpells) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    nmtest::Session session(s);
    Patches patches;
    AddBuildPatches(patches);
    AddHostPatches(patches);
    // AI-02: teleportTo's updateRadar(1, 1, 0, 0, 0) at its end (GOG 0x41dd60) counted (ours: teleportShown).
    patches.Add(kTeleportTo, ref::Addr{0x4136f0, 0}, kTeleportRadarCall, kTeleportRadarCall + 5,
                reinterpret_cast<const void*>(&ImgTeleportRadar));
    patches.Add(kTeleportTo, kSendMapChange, kTeleportSendCall, kTeleportSendCall + 5,
                reinterpret_cast<const void*>(&ImgSendMapChange));
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    g_teleportRadars = 0;
    int ourTeleportRadars = 0;
    Globals globals;
    nmtest::Saved<uint8_t> savedSolo(kGoSolo);
    uint8_t* g = s.ls->g;
    g_moveImage = g;
    NewMapGame game;
    int bad = 0, maps0 = 0, teleportCalls = 0, teleported = 0, spellCalls = 0, spellsOk = 0, ships = 0, shipsBuilt = 0;
    int garrisonHeroes = 0;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 409, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        std::string result;
        const int rounds = test::Full() ? 24 : 16;
        for (int round = 0; round < rounds && result.empty(); ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            RandomDestinations(game, g, r);
            RandomMovers(game, g, rd.p, r);
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) {
                result = prep;
                break;
            }
            SetCurrent(g, rd.p);
            World w;
            MakeWorld(w, s, av, run, game, g, rd, rd.p, globals.oneUse);
            OurHost oh;
            oh.game = &game;
            oh.sw = &w.sw;
            oh.player = rd.p;
            oh.Wire();
            oh.hc.teleportShown = [&ourTeleportRadars] { ++ourTeleportRadars; };
            h3::adv::MoveWorld mw;
            mw.dest = &w.dw;
            mw.host = &oh.host;
            mw.ai = &rd.ai;
            mw.buy = &rd.buy;
            h3::adv::TownVisitWorld visit = VisitWorld(rd, w, av, game, oh);
            mw.visit = &visit;
            RandomAdv(oh, r, rd.local, &mw.aiHeroMoveActive);
            oh.spells.own = &rd.oc;
            oh.spells.levels = &s.levelConsts;
            oh.events.own = &rd.oc;
            oh.events.level = &rd.lw->lev;
            mw.context = &oh.hc;
            oh.step.own = &rd.oc;
            rd.oc.adv = &oh.adv;
            rd.oc.fizzleDraw = &aiturn::OurCentreFizzle;
            aiturn::g_ourFizzles.clear();
            aiturn::g_imageFizzles.clear();
            oh.step.levels = &s.levelConsts;
            mw.playersChanged = [&w, &rd] { RefreshCopies(rd, w.es); };
            mw.goSolo = uint8_t(r() % 2);
            *At<uint8_t>(kGoSolo) = mw.goSolo;
            oh.step.goSolo = mw.goSolo;
            const PlayerState& ps = game.players[size_t(rd.p)];
            std::vector<int> ids;
            for (int k = 0; k < ps.heroCount && k < 8; ++k)
                if (ps.heroes[size_t(k)] >= 0 && game.heroes[size_t(ps.heroes[size_t(k)])].isVisible)
                    ids.push_back(ps.heroes[size_t(k)]);
            if (ids.empty()) continue;
            const int hero = ids[r() % ids.size()];
            const int32_t size = game.map.map.body.size;
            HeroState& h = game.heroes[size_t(hero)];
            const std::vector<h3::adv::PathCell> path = RandomPath(h, size, r);
            // The way leads to the hero's target (buildPath's); Dimension Door with mana for several casts.
            h.destX = h3::adv::PointX(path.back().pos);
            h.destY = h3::adv::PointY(path.back().pos);
            h.destZ = int16_t(h3::adv::PointZ(path.back().pos));
            if (r() % 4) h.availableSpells[h3::adv::kSpellDimensionDoor] = 1;
            if (r() % 2) h.spellPoints = int16_t(100 + r() % 400);
            if (r() % 2) h.dimDoorCastCount = 0;
            nmtest::WriteHero(nmtest::HeroAt(g, hero), h);
            ImagePath ip(path);
            const int32_t step = int32_t(r() % path.size());
            const uint32_t streams = uint32_t(r());
            oh.side.rng.seed(streams);
            g_imageSide = HostSide{};
            g_imageSide.rng.seed(streams);
            const size_t boatsBefore = game.map.map.objects.boats.size();
            const size_t recordsBefore = game.playRecords.size();
            const int endsBefore = g_imageEnds;
            std::string d;
            const int kind = int(r() % 3);
            if (kind == 0) {
                bool done = false;
                if (h3::adv::AttemptTeleport(mw, hero, path, step, done) != 0) {
                    result = "-attemptTeleport not reproduced";
                    break;
                }
                uint8_t theirs = 0;
                if (!Guarded([&] {
                        theirs = ref::CallFast<uint8_t>(kTeleport, static_cast<void*>(nmtest::HeroAt(g, hero)),
                                                        static_cast<void*>(ip.vec.data()), step);
                    })) {
                    result = "round " + std::to_string(round) + ": attemptTeleport faulted in the image";
                    break;
                }
                ++teleportCalls;
                teleported += done && oh.side.teleports > 0;
                if (theirs != uint8_t(done)) d = "attemptTeleport " + std::to_string(theirs) + "/" + std::to_string(done);
            } else if (kind == 1) {
                const int32_t spell = r() % 2 ? h3::adv::kSpellFly : h3::adv::kSpellWaterWalk;
                const bool active = r() % 3 == 0;
                bool ok = false;
                if (h3::adv::CheckMoveSpell(mw, hero, path, step, spell, active, ok) != 0) {
                    result = "-checkMoveSpell not reproduced";
                    break;
                }
                uint8_t theirs = 0;
                if (!Guarded([&] {
                        theirs = ref::CallFast<uint8_t>(kMoveSpell, static_cast<void*>(nmtest::HeroAt(g, hero)),
                                                        static_cast<void*>(ip.vec.data()), step, spell,
                                                        uint32_t(active));
                    })) {
                    result = "round " + std::to_string(round) + ": checkMoveSpell faulted in the image";
                    break;
                }
                ++spellCalls;
                spellsOk += ok;
                if (theirs != uint8_t(ok)) d = "checkMoveSpell " + std::to_string(theirs) + "/" + std::to_string(ok);
            } else {
                // A town's boat cell, a shipyard's boat cell or a random cell; rich or poor.
                int32_t x = int32_t(r() % uint32_t(size)), y = int32_t(r() % uint32_t(size)), z = 0;
                const PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
                std::vector<int32_t> docks;
                for (int i = 0; i < pt.count; ++i)
                    if (game.towns[size_t(pt.towns[size_t(i)])].boatX != 0xff) docks.push_back(pt.towns[size_t(i)]);
                if (r() % 4 && !docks.empty()) {
                    const int32_t ti = docks[r() % docks.size()];
                    TownState& t = game.towns[size_t(ti)];
                    if (r() % 4) {  // the shipyard built (mostly: buying one rarely succeeds)
                        t.built |= h3::game::BuildingBit(6);
                        t.builtIncluded |= h3::game::BuildingBit(6);
                        nmtest::WriteTown(g, size_t(ti), t);
                    }
                    x = t.boatX;
                    y = t.boatY;
                    z = t.z;
                } else if (r() % 2 && pt.count > 0) {
                    const TownState& t = game.towns[size_t(pt.towns[r() % size_t(pt.count)])];
                    x = t.boatX;
                    y = t.boatY;
                    z = t.z;
                } else if (r() % 2 && !ps.shipyards.empty()) {
                    const uint32_t sp = ps.shipyards[r() % ps.shipyards.size()];
                    const MapCell& c = game.map.map.body.cells[size_t(
                        (int64_t(h3::adv::PointZ(sp)) * size + h3::adv::PointY(sp)) * size + h3::adv::PointX(sp))];
                    x = int32_t((c.setup >> 8) & 0xff);
                    y = int32_t((c.setup >> 16) & 0xff);
                    z = h3::adv::PointZ(sp);
                }
                PlayerState& own = game.players[size_t(rd.p)];
                if (r() % 4) {
                    own.resources[0] = int32_t(5 + r() % 60);
                    own.resources[6] = int32_t(500 + r() % 15000);
                    nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 0x9c, uint32_t(own.resources[0]));
                    nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 0x9c + 24, uint32_t(own.resources[6]));
                }
                if (h3::adv::AiBuildShip(mw, hero, x, y, z) != 0) {
                    result = "-aiBuildShip not reproduced";
                    break;
                }
                if (!Guarded([&] {
                        ref::CallFast<void>(kBuildShip, static_cast<void*>(nmtest::HeroAt(g, hero)), x, y, z);
                    })) {
                    result = "round " + std::to_string(round) + ": aiBuildShip faulted in the image";
                    break;
                }
                ++ships;
                shipsBuilt += ShowBoatRecords(game, recordsBefore);
            }
            AdoptNewBoats(game, g, boatsBefore);
            if (d.empty()) d = CompareLogs(g_imageSide.log, oh.side.log);
            if (d.empty()) d = aiturn::CompareFizzles();
            if (d.empty()) d = CompareAdv(oh.adv);
            if (d.empty()) d = rd.Compare(run, g_imageEnds - endsBefore);
            if (d.empty() && ourTeleportRadars != g_teleportRadars)
                d = "teleportTo's updateRadar " + std::to_string(g_teleportRadars) + " vs " + std::to_string(ourTeleportRadars);
            if (!d.empty())
                result = "round " + std::to_string(round) + " player " + std::to_string(rd.p) + " hero " +
                         std::to_string(hero) + " step " + std::to_string(step) + ": " + d;
        }
        return result;
    });
    std::printf("  the image showed the view %d times, the whole screen %d%c", aiturn::g_imageMapShown, aiturn::g_imageAllShown, 10);
    std::printf("  AI-02: %d drawn teleports (teleportTo's updateRadar)%c", g_teleportRadars, 10);
    std::printf("  %d maps after newMap; %d teleport attempts (%d teleported), %d move spells (%d go on), %d ship "
                "builds (%d boats built)\n",
                maps0, teleportCalls, teleported, spellCalls, spellsOk, ships, shipsBuilt);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(teleportCalls > 50 && teleported > 5 && spellCalls > 50 && spellsOk > 10 && ships > 50 &&
          shipsBuilt > (test::Full() ? 10 : 0));  // ~1.3% of the builds (34 of 2581 in the full run)
    CHECK_EQ(bad, 0);
}

// AI-17 (re/tasks/ai.md): aiMarkDangerZones and aiChooseDestination with an enemy hero put near a hero of the round's
// computer player over a grid: the enemy's army the hero's own creature types with the counts scaled by 0.1 / 0.5 /
// 0.9 / 1.0 / 1.1 / 2 / 10 x the enemy put 1..15 cells away (Chebyshev distance, on the hero's level, on an empty land
// cell) x the difficulty 0 / 1..4 x the danger map handed to aiChooseDestination or not, x 2 = 840 cases, every 4th
// unless H3_FULL (all), on the sampled maps after newMap (24 per map, 48 when full). Water positions (heroes in boats)
// are left to Diff_AiChooseDestination's random rounds. The danger map (the whole array), the chosen destination, the
// game and the RNG trace compared.
TEST(Diff_AiDangerGrid) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    nmtest::Session session(s);
    Patches patches;
    AddBuildPatches(patches);
    AddMovePatches(patches);
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    Globals globals;
    nmtest::Saved<uint32_t> savedSearch(kSearchGlobal);
    uint8_t* g = s.ls->g;
    NewMapGame game;
    constexpr double kRatios[] = {0.1, 0.5, 0.9, 1.0, 1.1, 2.0, 10.0};
    constexpr int kGrid = 7 * 15 * 2 * 2 * 2;
    const int step = test::Full() ? 1 : 4;
    const int perMap = test::Full() ? 48 : 24;
    int bad = 0, maps0 = 0, cases = 0, next = 0, garrisonHeroes = 0, dangerCells = 0, noPlace = 0, moved = 0;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 1717, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        std::vector<uint8_t> imageSearch(0x70, 0);
        ref::CallThis<void>(kSearchCtor, static_cast<void*>(imageSearch.data()));
        ref::CallThis<void>(kSearchInit, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = uint32_t(uintptr_t(imageSearch.data()));
        const int8_t savedDifficulty = game.difficulty;
        std::string result;
        for (int op = 0; op < perMap && next < kGrid && result.empty(); ++op) {
            const int c = next;
            next += step;
            const int ratioIndex = c % 7, distance = 1 + c / 7 % 15;
            const bool hard = c / 105 % 2 != 0, withDangerMap = c / 210 % 2 != 0;
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            if (!StepOutOfTowns(game, g, rd.p, s, run, r)) {
                result = "-a hero's step not reproduced";
                break;
            }
            game.difficulty = int8_t(hard ? 1 + c / 7 % 4 : 0);
            g[0x1f6d8] = uint8_t(game.difficulty);
            // The hero and an enemy hero (visible, not a garrison hero).
            const PlayerState& ps = game.players[size_t(rd.p)];
            std::vector<int> ids;
            for (int k = 0; k < ps.heroCount && k < 8; ++k)
                if (ps.heroes[size_t(k)] >= 0 && game.heroes[size_t(ps.heroes[size_t(k)])].isVisible)
                    ids.push_back(ps.heroes[size_t(k)]);
            std::vector<int> enemies;
            for (int p = 0; p < kPlayerCount; ++p) {
                if (p == rd.p) continue;
                const PlayerState& e = game.players[size_t(p)];
                for (int k = 0; k < e.heroCount && k < 8; ++k)
                    if (e.heroes[size_t(k)] >= 0 && game.heroes[size_t(e.heroes[size_t(k)])].isVisible)
                        enemies.push_back(e.heroes[size_t(k)]);
            }
            if (ids.empty() || enemies.empty()) {
                ++noPlace;
                continue;
            }
            const int hero = ids[r() % ids.size()];
            const int enemy = enemies[r() % enemies.size()];
            HeroState& h = game.heroes[size_t(hero)];
            HeroState& e = game.heroes[size_t(enemy)];
            // The enemy's army: the hero's types, the counts scaled.
            for (int k = 0; k < 7; ++k) {
                e.armyTypes[k] = h.armyTypes[k];
                e.armyCounts[k] = h.armyTypes[k] < 0 ? 0
                                                      : std::max(1, int32_t(double(h.armyCounts[k]) * kRatios[ratioIndex]));
            }
            nmtest::WriteHero(nmtest::HeroAt(g, enemy), e);
            // A free land cell at the distance on the hero's level.
            const MapBody& body = game.map.map.body;
            const int32_t size = body.size;
            std::vector<std::array<int32_t, 2>> ring;
            for (int32_t dy = -distance; dy <= distance; ++dy)
                for (int32_t dx = -distance; dx <= distance; ++dx) {
                    if (std::max(std::abs(dx), std::abs(dy)) != distance) continue;
                    const int32_t x = h.x + dx, y = h.y + dy;
                    if (x < 0 || y < 0 || x >= size || y >= size) continue;
                    const MapCell& mc = body.cells[size_t((int64_t(h.z) * size + y) * size + x)];
                    if (mc.objectType != 0 || mc.terrain >= 8 || (mc.flags & 0xff00) != 0) continue;
                    ring.push_back({x, y});
                }
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) {
                result = prep;
                break;
            }
            SetCurrent(g, rd.p);
            World w;
            MakeWorld(w, s, av, run, game, g, rd, rd.p, globals.oneUse);
            if (!ring.empty()) {
                const std::array<int32_t, 2> at = ring[r() % ring.size()];
                uint8_t* he = nmtest::HeroAt(g, enemy);
                ref::CallThis<void>(kRestore, static_cast<void*>(he));
                const int16_t p[3] = {int16_t(at[0]), int16_t(at[1]), int16_t(h.z)};
                std::memcpy(he, p, 6);
                ref::CallThis<void>(kObscure, static_cast<void*>(he), 0x22, enemy);
                if (h3::adv::RestoreCell(e, w.sw) != 0) return "-restoreCell";
                e.x = p[0];
                e.y = p[1];
                e.z = p[2];
                if (h3::adv::ObscureCell(e, w.sw) != 0) return "-obscureCell";
                ++moved;
            } else {
                ++noPlace;
            }
            h3::adv::SearchArray search;
            h3::adv::InitSearch(search, w.sw);
            h3::adv::MoveWorld mw;
            mw.dest = &w.dw;
            mw.search = &search;
            const size_t boatsBefore = game.map.map.objects.boats.size();
            rd.Seed(r);
            const std::string at = "case " + std::to_string(c) + " (ratio " + std::to_string(kRatios[ratioIndex]) +
                                   ", distance " + std::to_string(distance) + ", difficulty " +
                                   std::to_string(game.difficulty) + (withDangerMap ? ", danger map" : "") +
                                   ") player " + std::to_string(rd.p) + " hero " + std::to_string(hero) + " enemy " +
                                   std::to_string(enemy);
            const size_t cells = size_t(body.underground + 1) * size_t(w.sw.mapWidth) * size_t(w.sw.mapHeight);
            std::vector<int32_t> ourDanger(cells, 0), theirDanger(cells, 0);
            if (h3::adv::AiMarkDangerZones(mw, hero, ourDanger) != 0) {
                result = at + ": aiMarkDangerZones not reproduced";
                break;
            }
            if (!Guarded([&] {
                    ref::CallFast<void>(kMarkDanger, static_cast<void*>(nmtest::HeroAt(g, hero)),
                                        static_cast<void*>(theirDanger.data()));
                })) {
                result = at + ": aiMarkDangerZones faulted in the image";
                break;
            }
            for (size_t i = 0; i < cells; ++i) dangerCells += ourDanger[i] != 0;
            if (ourDanger != theirDanger) {
                size_t i = 0;
                while (ourDanger[i] == theirDanger[i]) ++i;
                result = at + ": danger at " + std::to_string(i) + " " + std::to_string(theirDanger[i]) + "/" +
                         std::to_string(ourDanger[i]);
                break;
            }
            if (withDangerMap) {
                search.dangerMap = &ourDanger;
                nmtest::Put32(imageSearch.data() + 0x6c, uint32_t(uintptr_t(theirDanger.data())));
            }
            h3::adv::HeroDestination best;
            best.point = h3::adv::MakePoint(-1, 0, 0);
            int32_t bestRaw = 0;
            Image16 theirBest;
            std::memcpy(theirBest.b, &best.point, 4);
            std::memcpy(theirBest.b + 4, &best.value, 4);
            std::memcpy(theirBest.b + 8, &best.moveCost, 4);
            theirBest.b[0xc] = best.isNearby;
            theirBest.b[0xd] = best.isCritical;
            int32_t theirRaw = bestRaw;
            const std::optional<int32_t> ours = h3::adv::AiChooseDestination(mw, hero, 0x7fff, best, bestRaw, false, false);
            if (!ours) {
                result = at + ": aiChooseDestination not reproduced";
                break;
            }
            int32_t theirs = 0;
            if (!Guarded([&] {
                    theirs = ref::CallFast<int32_t>(kChoose, static_cast<void*>(nmtest::HeroAt(g, hero)), 0x7fff,
                                                    static_cast<void*>(theirBest.b), static_cast<void*>(&theirRaw), 0u,
                                                    0u);
                })) {
                result = at + ": aiChooseDestination faulted in the image";
                break;
            }
            nmtest::Put32(imageSearch.data() + 0x6c, 0);
            AdoptNewBoats(game, g, boatsBefore);
            ++cases;
            std::string d;
            if (theirs != *ours) d = "raw value " + std::to_string(theirs) + "/" + std::to_string(*ours);
            if (d.empty() && (((h3mtest::U32At(theirBest.b) ^ best.point) & h3::adv::kPointMask) != 0 ||
                              h3mtest::I32At(theirBest.b + 4) != best.value ||
                              h3mtest::I32At(theirBest.b + 8) != best.moveCost || theirBest.b[0xc] != best.isNearby ||
                              theirBest.b[0xd] != best.isCritical))
                d = "best point";
            if (d.empty() && theirRaw != bestRaw) d = "best raw value " + std::to_string(theirRaw) + "/" + std::to_string(bestRaw);
            if (d.empty()) d = rd.Compare(run, 0);
            if (!d.empty()) result = at + ": " + d;
        }
        game.difficulty = savedDifficulty;
        g[0x1f6d8] = uint8_t(savedDifficulty);
        ref::CallThis<void>(kSearchClose, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = savedSearch.v;
        return result;
    });
    std::printf("  %d maps after newMap; %d cases of %d (%d enemies moved, %d without a place or an enemy); %d cells "
                "in danger\n",
                maps0, cases, (kGrid + step - 1) / step, moved, noPlace, dangerCells);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(next >= kGrid);
    CHECK(cases > 100 && moved > 100 && dangerCells > 1000);
    CHECK_EQ(bad, 0);
}
