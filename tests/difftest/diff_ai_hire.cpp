// Diff tests of the computer player's destination list and its hiring of heroes (h3/adv/ai_hire.*): on the test maps
// game::newMap runs on both sides and rounds follow with a random computer player (ai_turn_stand.h). The image's
// adventure window calls (animateBottomView, checkDoMain) go to no-op thunks, the dialogs and checkEndGame as in the
// other turn tests. The AI's valuations on our side are our ports (aiValueOfEvent, aiGetValueOfArtifact).
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/ai_turn_stand.h"
#include "h3/adv/ai_hire.h"
#include "h3/adv/ai_start_turn.h"

using namespace aiturn;

namespace {

constexpr ref::Addr kHireHeroes = {0x431360, 0};   // thiscall type_AI_player::hireHeroes() -> bool
constexpr ref::Addr kFree = {0x60b0f0, 0};         // cdecl operator delete
constexpr ref::Addr kHeroLimits = {0x660518, 0};   // i32[5]
constexpr ref::Addr kGlobalLimits = {0x66052c, 0}; // i32[5]
constexpr ref::Addr kTavernMask = {0x66cdc0, 0};   // u64: town::hasBuilding's mask of building 5
constexpr uint32_t kDifficulty = 0x1f6d8;

std::string CheckConstants() {
    static const int32_t heroLimits[5] = {2, 3, 4, 5, 6}, globalLimits[5] = {8, 11, 14, 17, 20};
    if (std::memcmp(At<int32_t>(kHeroLimits), heroLimits, sizeof heroLimits) != 0) return "g_heroLimits";
    if (std::memcmp(At<int32_t>(kGlobalLimits), globalLimits, sizeof globalLimits) != 0) return "g_globalLimits";
    if (*At<uint64_t>(kTavernMask) != h3::game::BuildingBit(5)) return "the tavern's mask";
    return {};
}


}  // namespace

// findAllDestinations of a random hero of a random computer player on the map (the current player now and then
// another one): random destinations of the other heroes, patrols, town threats and puzzle guesses; with or without the
// spells, hiring and exploring. The danger value, the destinations (point, value, move cost, critical) and the whole
// game must match.
TEST(Diff_AiFindAllDestinations) {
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
    AddWindowPatches(patches);
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    Globals globals;
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, calls = 0, refused = 0, destinations = 0, critical = 0, grails = 0, unseen = 0;
    int protecting = 0, withSpells = 0, garrisonHeroes = 0;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 131, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        const int rounds = test::Full() ? 12 : 6;
        for (int round = 0; round < rounds; ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) return {};
            RandomDestinations(game, g, r);
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) return prep;
            const int32_t current = r() % 4 ? rd.p : int32_t(r() % 8);
            SetCurrent(g, current);
            World w;
            MakeWorld(w, s, av, run, game, g, rd, current, globals.oneUse);
            // A visible hero of the player (else any visible hero).
            std::vector<int> ids;
            for (int k = 0; k < game.players[size_t(rd.p)].heroCount && k < 8; ++k)
                if (game.players[size_t(rd.p)].heroes[size_t(k)] >= 0) ids.push_back(game.players[size_t(rd.p)].heroes[size_t(k)]);
            if (ids.empty())
                for (size_t i = 0; i < game.heroes.size(); ++i)
                    if (game.heroes[i].isVisible && game.heroes[i].owner >= 0) ids.push_back(int(i));
            if (ids.empty()) return {};
            const int hero = ids[r() % ids.size()];
            const bool spells = r() % 3 == 0, hiring = r() % 4 == 0, explore = r() % 3 == 0;
            const int32_t maxDistance = r() % 3 ? 0x7fff : int32_t(1000 + r() % 4000);
            // The owner's puzzle guess near the hero now and then, sometimes with the build-grail victory.
            const HeroState& hh = game.heroes[size_t(hero)];
            uint32_t guess = 0xffffffffu;
            if (hh.owner >= 0 && hh.owner < 8 && r() % 2) {
                const int32_t size = game.map.map.body.size;
                const int32_t gx = std::clamp(hh.x + int32_t(r() % 11) - 5, 0, size - 1);
                const int32_t gy = std::clamp(hh.y + int32_t(r() % 11) - 5, 0, size - 1);
                guess = h3::adv::MakePoint(gx, gy, hh.z);
                std::memcpy(nmtest::PlayerAt(g, hh.owner) + 0x39, &guess, 4);
                w.es.w.players[size_t(hh.owner)].puzzleGuess = guess;
                game.visits.players[size_t(hh.owner)].puzzleGuess = guess;
                const uint8_t victory = r() % 3 == 0 ? 4 : uint8_t(game.map.header.U8(0x30) == 4 ? 0xff : game.map.header.U8(0x30));
                game.map.header.SetU8(0x30, victory);
                g[h3mtest::a::kMapInfo + 0x30] = victory;
                w.es.cw.victoryType = int8_t(victory);
                av.w.victoryType = int8_t(victory);
            }
            const size_t boatsBefore = game.map.map.objects.boats.size();
            rd.Seed(r);
            h3::adv::SearchArray search;
            std::vector<h3::adv::HeroDestination> ours;
            const std::optional<int32_t> ourDanger =
                h3::adv::FindAllDestinations(w.dw, search, hero, ours, maxDistance, hiring, spells, explore);
            if (!ourDanger) {
                ++refused;
                return "-findAllDestinations not reproduced";
            }
            std::vector<uint8_t> imageSearch(0x70, 0);
            ref::CallThis<void>(kSearchCtor, static_cast<void*>(imageSearch.data()));
            uint8_t vec[16] = {};
            int32_t theirDanger = 0;
            const bool ran = Guarded([&] {
                theirDanger = ref::CallFast<int32_t>(kFindAll, static_cast<void*>(nmtest::HeroAt(g, hero)),
                                                     static_cast<void*>(imageSearch.data()), static_cast<void*>(vec),
                                                     maxDistance, uint32_t(hiring), uint32_t(spells), uint32_t(explore));
            });
            ref::CallThis<void>(kSearchClose, static_cast<void*>(imageSearch.data()));
            if (!ran) return "round " + std::to_string(round) + " faulted in the image";
            AdoptNewBoats(game, g, boatsBefore);
            const uint8_t* first = reinterpret_cast<const uint8_t*>(uintptr_t(h3mtest::U32At(vec + 4)));
            const uint8_t* last = reinterpret_cast<const uint8_t*>(uintptr_t(h3mtest::U32At(vec + 8)));
            const size_t count = first ? size_t(last - first) / 16 : 0;
            ++calls;
            withSpells += spells;
            const HeroState& hs = game.heroes[size_t(hero)];
            const int32_t townId = h3::adv::TownIdAt(game, hs.x, hs.y, hs.z);
            protecting += townId >= 0 && game.towns[size_t(townId)].unk03 > 0;
            destinations += int(ours.size());
            std::string d;
            if (theirDanger != *ourDanger) d = "danger " + std::to_string(theirDanger) + "/" + std::to_string(*ourDanger);
            auto where = [&](uint32_t pt) {
                const MapBody& b = game.map.map.body;
                const int32_t x = h3::adv::PointX(pt), y = h3::adv::PointY(pt), z = h3::adv::PointZ(pt);
                const int64_t ci = (int64_t(z) * b.size + y) * b.size + x;
                const MapCell* c = ci >= 0 && ci < int64_t(b.cells.size()) ? &b.cells[size_t(ci)] : nullptr;
                return "(" + std::to_string(x) + ", " + std::to_string(y) + ", " + std::to_string(z) + ") type " +
                       std::to_string(c ? c->objectType : -1) + (c && (c->flags & 0x1000) ? " entrance" : "");
            };
            for (size_t i = 0; i < std::max(count, ours.size()) && d.empty(); ++i) {
                const uint8_t* e = i < count ? first + 16 * i : nullptr;
                const h3::adv::HeroDestination* o = i < ours.size() ? &ours[i] : nullptr;
                if (o) {
                    critical += o->isCritical;
                    grails += ((o->point ^ guess) & h3::adv::kPointMask) == 0;
                    unseen += o->value == 100 || o->value == 100000;
                }
                if (!e || !o || ((h3mtest::U32At(e) ^ o->point) & h3::adv::kPointMask) != 0 ||
                    h3mtest::I32At(e + 4) != o->value || h3mtest::I32At(e + 8) != o->moveCost || e[0xd] != o->isCritical)
                    d = "destination " + std::to_string(i) + " of " + std::to_string(count) + "/" +
                        std::to_string(ours.size()) + ": theirs " +
                        (e ? where(h3mtest::U32At(e)) + " value " + std::to_string(h3mtest::I32At(e + 4)) + " cost " +
                                 std::to_string(h3mtest::I32At(e + 8))
                           : std::string("none")) +
                        ", ours " +
                        (o ? where(o->point) + " value " + std::to_string(o->value) + " cost " + std::to_string(o->moveCost)
                           : std::string("none"));
            }
            if (first) ref::CallCdecl<void>(kFree, const_cast<uint8_t*>(first));
            if (d.empty()) d = rd.Compare(run, 0);
            if (!d.empty())
                return "round " + std::to_string(round) + " player " + std::to_string(rd.p) + " hero " +
                       std::to_string(hero) + (spells ? " (spells)" : "") + (hiring ? " (hiring)" : "") +
                       (explore ? " (explore)" : "") + ": " + d;
        }
        return {};
    });
    std::printf("  %d maps after newMap; %d searches (%d with spells, %d protecting a town), %d not reproduced; %d "
                "destinations (%d critical, %d unseen, %d puzzle guesses)\n",
                maps0, calls, withSpells, protecting, refused, destinations, critical, unseen, grails);
    std::printf("  %d window calls patched\n", g_animations + g_mainChecks);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(calls > 100 && destinations > 1000 && withSpells > 20);
    CHECK(unseen > 50 && protecting > 3 && grails > 10);
    CHECK_EQ(bad, 0);
}

// type_AI_player::hireHeroes of a random computer player: random resources, difficulty, buildings (taverns taken away),
// tavern slots (now and then one empty); the image's hireHeroes against ours. The result, the hired hero, the new
// tavern hero (RNG), the records, the AI state and the whole game must match.
TEST(Diff_AiHireHeroes) {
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
    AddWindowPatches(patches);
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    Globals globals;
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, turns = 0, refused = 0, hires = 0, searches = 0, found = 0, taverns = 0, emptySlots = 0;
    int garrisonHeroes = 0, alliances = 0;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 173, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        const int rounds = test::Full() ? 12 : 6;
        for (int round = 0; round < rounds; ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) return {};
            if (r() % 2) rd.RandomBuildings(r);
            RandomDestinations(game, g, r);
            if (r() % 2)  // random teams
                for (int q = 0; q < 8; ++q) {
                    const uint8_t team = uint8_t(r() % 3);
                    game.map.header.SetU8(0x0d + size_t(q), team);
                    g[h3mtest::a::kMapInfo + 0x0d + size_t(q)] = team;
                }
            if (r() % 2)  // the speed cheat now and then
                for (int q = 0; q < 8; ++q)
                    for (int k = 0; k < game.players[size_t(q)].heroCount && k < 8; ++k) {
                        const int32_t id = game.players[size_t(q)].heroes[size_t(k)];
                        if (id < 0 || size_t(id) >= game.heroes.size()) continue;
                        HeroState& h = game.heroes[size_t(id)];
                        h.flags &= ~(1u << 24);
                        if (r() % 4 == 0) h.flags |= 1u << 24;
                        nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                    }
            PlayerState& ps = game.players[size_t(rd.p)];
            ps.resources[6] = r() % 5 ? int32_t(2000 + r() % 40000) : int32_t(r() % 3000);
            nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 0x9c + 24, uint32_t(ps.resources[6]));
            game.difficulty = int8_t(r() % 4 ? 2 + r() % 3 : r() % 2);  // mostly the higher limits
            g[kDifficulty] = uint8_t(game.difficulty);
            if (r() % 5 == 0) {
                const int slot = int(r() % 2);
                ps.tavernHeroes[size_t(slot)] = -1;
                nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 0x28 + 4 * slot, uint32_t(-1));
                ++emptySlots;
            }
            if (round % 3 == 2) {  // a hex-edited Knowledge on heroes without an owner: replaceRecruit's new
                                   // recruit's inlined getMaxMana clamps it (above 99 to 99, 0 or less to 1)
                std::mt19937 rk(uint32_t(round * 131 + maps0 * 7 + rd.p));
                for (size_t i = 0; i < game.heroes.size(); ++i) {
                    HeroState& h = game.heroes[i];
                    if (h.owner >= 0 || rk() % 2) continue;
                    h.primarySkill[3] = int8_t(rk() % 2 ? -int(rk() % 129) : 100 + int(rk() % 28));
                    nmtest::WriteHero(nmtest::HeroAt(g, int(i)), h);
                }
            }
            {  // backpack artifacts on the tavern heroes (totalArtifactValue's backpack loop; its own stream)
                std::mt19937 rb(uint32_t(round * 7919 + maps0 * 104729 + rd.p));
                for (int slot = 0; slot < 2; ++slot) {
                    const int32_t id = ps.tavernHeroes[size_t(slot)];
                    if (id < 0 || size_t(id) >= game.heroes.size() || rb() % 2) continue;
                    HeroState& h = game.heroes[size_t(id)];
                    h.backpackCount = uint8_t(1 + rb() % 4);
                    for (int k = 0; k < h.backpackCount; ++k) h.backpack[k] = {int32_t(7 + rb() % 120), -1};
                    nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                }
            }
            {  // coverage round 22 (its own stream): a tavern hero wearing the Angelic Alliance (129) in its weapon
               // slot, as a hero who retreated with it comes back to the taverns: valueOfHiring's alliance test is
               // true on the hero's own artifact (GOG 0x431d14)
                std::mt19937 ra(uint32_t(round * 6151 + maps0 * 7727 + rd.p * 31 + 22));
                for (int slot = 0; slot < 2; ++slot) {
                    const int32_t id = ps.tavernHeroes[size_t(slot)];
                    if (id < 0 || size_t(id) >= game.heroes.size() || ra() % 4) continue;
                    HeroState& h = game.heroes[size_t(id)];
                    h.bodyArtifacts[3] = {129, -1};
                    nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                    ++alliances;
                }
            }
            if (!StepOutOfTowns(game, g, rd.p, s, run, r)) return "-a hero's step not reproduced";
            for (size_t i = 0; i < game.towns.size(); ++i) {  // taverns taken away now and then
                TownState& t = game.towns[i];
                if (t.owner != rd.p || r() % 3) continue;
                t.built &= ~h3::game::BuildingBit(5);
                t.builtIncluded &= ~h3::game::BuildingBit(5);
                nmtest::WriteTown(g, i, t);
            }
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) return prep;
            const int32_t current = r() % 4 ? rd.p : int32_t(r() % 8);
            SetCurrent(g, current);
            World w;
            MakeWorld(w, s, av, run, game, g, rd, current, globals.oneUse);
            h3::adv::HireWorld hw;
            hw.dest = &w.dw;
            hw.creatures = &rd.cw;
            hw.buy = &rd.buy;
            hw.heroGoldCost = *At<int32_t>(ref::Addr{0x67814c, 0});
            hw.resourceMode = run.ctx.load.map.objects.objects.resourceMode;
            hw.playerAddress = uint32_t(uintptr_t(nmtest::PlayerAt(g, rd.p)));
            hw.playersChanged = [&w, &rd] { RefreshCopies(rd, w.es); };
            const uint32_t tavernsBefore = [&] {
                uint32_t n = 0;
                for (const TownState& t : game.towns) n += (t.built >> 5) & 1;
                return n;
            }();
            const size_t boatsBefore = game.map.map.objects.boats.size();
            rd.Seed(r);
            const int endsBefore = g_imageEnds;
            const int ours = h3::adv::HireHeroes(game, rd.p, hw);
            game.lastSeed = rd.lw->lev.lastSeed;
            if (ours < 0) {
                ++refused;
                std::printf("  not reproduced: %s round %d player %d\n", run.name.c_str(), round, rd.p);
                return "-hireHeroes not reproduced";
            }
            uint8_t theirs = 0;
            if (!Guarded([&] { theirs = ref::CallThis<uint8_t>(kHireHeroes, static_cast<void*>(rd.AiEntry())); }))
                return "round " + std::to_string(round) + " faulted in the image";
            AdoptNewBoats(game, g, boatsBefore);
            ++turns;
            hires += ours;
            searches += hw.searches;
            found += hw.destinations;
            for (const TownState& t : game.towns) taverns += (t.built >> 5) & 1;
            taverns -= int(tavernsBefore);
            std::string d;
            if (theirs != uint8_t(ours)) d = "result " + std::to_string(theirs) + "/" + std::to_string(ours);
            if (d.empty()) d = rd.Compare(run, g_imageEnds - endsBefore);
            if (!d.empty())
                return "round " + std::to_string(round) + " player " + std::to_string(rd.p) + " difficulty " +
                       std::to_string(game.difficulty) + ": " + d;
        }
        return {};
    });
    std::printf("  %d maps after newMap; %d turns, %d not reproduced; %d hires, %d valuations of a town (%d "
                "destinations), %d taverns bought, %d empty tavern slots\n",
                maps0, turns, refused, hires, searches, found, taverns, emptySlots);
    std::printf("  tavern heroes wearing the Angelic Alliance (cov22) %d\n", alliances);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(turns > 100 && hires > 15 && searches > 50 && found > 500);
    CHECK(emptySlots > 10);
    CHECK_EQ(g_imageConverts, 0);
    CHECK_EQ(bad, 0);
}
