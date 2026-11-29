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
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/ai_move_stand.h"
#include "h3/adv/adv_step.h"
#include "h3/adv/ai_move.h"
#include "h3/adv/object_visit.h"
#include "h3/res/build_map.h"

using namespace aiturn;

namespace {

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

constexpr ref::Addr kValidMove = {0x481500, 0};  // thiscall advManager::validMove(hero*, dir, withEvent, normalOnly)

struct ValidMoveCounts {
    int calls = 0, valid = 0, boatFlips = 0, sanctuaries = 0, hidden = 0;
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
        if (other >= 0) {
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
        const std::optional<bool> ours = h3::adv::ValidMove(oh.step, h, dir, normalOnly);
        int32_t theirs = -1;
        const bool ran = Guarded([&] {
            theirs = ref::CallThis<int32_t>(kValidMove, static_cast<void*>(adv), static_cast<void*>(ih), dir, 0,
                                            uint32_t(normalOnly));
        });
        h.flags = savedFlags;
        std::memcpy(ih + 0x105, &h.flags, 4);
        if (other >= 0) {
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
                   std::to_string(normalOnly) + "): " + std::to_string(theirs) + "/" + std::to_string(*ours);
    }
    return {};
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
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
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
    std::array<int, 6> c22Counts{};  // coverage round 22's direct calls by kind
    int determined = 0, fromGarrison = 0, calls = 0, garrisonHeroes = 0, guessMoves = 0;
    std::mt19937 r22(2222);  // coverage round 22's re-plans (their own stream)
    int replans = 0;
    ValidMoveCounts validMoves;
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
            if (round == 0) {
                const std::string v = ValidMoveProbe(oh, game, g, r, validMoves);
                if (!v.empty()) {
                    result = "round 0: " + v;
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
                if (theirExplore != uint8_t(ourExplore)) d = "exploreMode";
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
                    if (h3::adv::AdvMoveHero(oh.step, dir, standEnd, ourTrigger, ourNoMove, computer, ourFought, remote, ourCell) != 0)
                        return "-cov22: moveHero not reproduced";
                    void* theirCell = nullptr;
                    if (!Guarded([&] {
                            theirCell = ref::CallThis<void*>(kAdvStep, static_cast<void*>(ImageAdv()), dir, uint32_t(standEnd),
                                                             static_cast<void*>(&theirTrigger), static_cast<void*>(&theirNoMove),
                                                             uint32_t(computer), static_cast<void*>(&theirFought),
                                                             uint32_t(remote));
                        }))
                        return "cov22: the image's moveHero faulted";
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
                        if (h3::adv::TeleportTo(oh.spells, id, to, true, draw, false) != 0) {
                            cd = "-cov22: teleportTo not reproduced";
                            break;
                        }
                        if (!Guarded([&] {
                                ref::CallThis<void>(kTeleportTo, static_cast<void*>(ImageAdv()),
                                                    static_cast<void*>(nmtest::HeroAt(g, id)), to, "", 1, uint32_t(draw), 0);
                            }))
                            cd = "cov22: the image's teleportTo faulted";
                        ++c22Counts[0];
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
                        cd = step(id, dd, rq() % 2 == 0, false, true);
                        *At<uint8_t>(kFollow) = followWas;
                        oh.step.followPlayerMode = false;
                        oh.step.remoteOn = false;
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
            if (!d.empty()) result = "round " + std::to_string(round) + " player " + std::to_string(rd.p) + ": " + d;
        }
        ref::CallThis<void>(kSearchClose, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = savedSearch.v;
        return result;
    });
    std::printf("  %d maps after newMap; %d moves, %d choices of the hero (%d from a garrison), %d not reproduced; "
                "%d host calls: %d steps, %d events, %d teleports, %d spells, %d boats\n",
                maps0, moves, determined, fromGarrison, refused, calls, steps, events, teleports, casts, boats);
    std::printf("  validMove probes %d (%d valid; %d with the boat flag flipped, %d next to a hero on a Sanctuary, %d "
                "next to a hero off its record)\n",
                validMoves.calls, validMoves.valid, validMoves.boatFlips, validMoves.sanctuaries, validMoves.hidden);
    std::printf("  aiAttemptMove on the puzzle guess %d\n", guessMoves);
    std::printf("  aiAttemptMove with the guess on the path's first step (cov22) %d\n", replans);
    std::printf("  %d rounds with a network message handler (cov21)%c", netHandlers, 10);
    std::printf("  cov22: %d remote teleports, %d steps into a blocked cell, %d boats onto a boat, %d steps with "
                "the current hero lost at an event, %d town views' ends, %d remote steps\n", c22Counts[0], c22Counts[1],
                c22Counts[2], c22Counts[3], c22Counts[4], c22Counts[5]);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(moves > 50 && determined > 20 && steps > 60 && events > 10);
    CHECK(validMoves.calls > 100 && validMoves.valid > 0);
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
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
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
            if (d.empty()) d = CompareAdv(oh.adv);
            if (d.empty()) d = rd.Compare(run, g_imageEnds - endsBefore);
            if (!d.empty())
                result = "round " + std::to_string(round) + " player " + std::to_string(rd.p) + " hero " +
                         std::to_string(hero) + " step " + std::to_string(step) + ": " + d;
        }
        return result;
    });
    std::printf("  %d maps after newMap; %d teleport attempts (%d teleported), %d move spells (%d go on), %d ship "
                "builds (%d boats built)\n",
                maps0, teleportCalls, teleported, spellCalls, spellsOk, ships, shipsBuilt);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(teleportCalls > 50 && teleported > 5 && spellCalls > 50 && spellsOk > 10 && ships > 50 &&
          shipsBuilt > (test::Full() ? 10 : 0));  // ~1.3% of the builds (34 of 2581 in the full run)
    CHECK_EQ(bad, 0);
}
