// Diff tests of the computer player's destination list and its hiring of heroes (h3/adv/ai_hire.*): on the test maps
// game::newMap runs on both sides and rounds follow with a random computer player (ai_turn_stand.h). The image's
// adventure window calls (animateBottomView, checkDoMain) go to no-op thunks, the dialogs and checkEndGame as in the
// other turn tests. The AI's valuations on our side are our ports (aiValueOfEvent, aiGetValueOfArtifact).
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <malloc.h>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/ai_turn_stand.h"
#include "difftest/image_timed.h"
#include "difftest/throw_catch.h"
#include "h3/adv/ai_creatures.h"
#include "h3/adv/ai_hire.h"
#include "h3/adv/ai_start_turn.h"
#include "h3/core/refusal.h"
#include "h3/map/map_ids.h"
#include "h3/map/player_record.h"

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
    int protecting = 0, withSpells = 0, garrisonHeroes = 0, hackedOwners = 0;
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
            // DI-Q8-6 (a) / BT-Q8-8 (a stream of its own): a hero guarding its town, one time in two, sees other map
            // heroes whose owner byte is 8..127 (a hacked save): the team bytes past the eight (map header +0x0d +
            // owner) on both sides.
            struct OwnerUndo {
                std::vector<std::pair<int, int8_t>> v;
                NewMapGame& game;
                uint8_t* g;
                ~OwnerUndo() {
                    for (auto it = v.rbegin(); it != v.rend(); ++it) {
                        game.heroes[size_t(it->first)].owner = it->second;
                        nmtest::HeroAt(g, it->first)[0x22] = uint8_t(it->second);
                    }
                }
            } ownerUndo{{}, game, g};
            {
                const HeroState& hp = game.heroes[size_t(hero)];
                const int32_t townHere = h3::adv::TownIdAt(game, hp.x, hp.y, hp.z);
                std::mt19937 ro(uint32_t(maps0 * 7907 + round * 131 + hero));
                if (townHere >= 0 && game.towns[size_t(townHere)].unk03 > 0 && ro() % 2 == 0) {
                    static const int8_t kOwners[] = {8, 9, 20, 50, 127};
                    for (size_t i = 0; i < game.heroes.size(); ++i) {
                        HeroState& o = game.heroes[i];
                        if (int(i) == hero || o.owner < 0 || !o.isVisible || ro() % 2) continue;
                        ownerUndo.v.push_back({int(i), o.owner});
                        o.owner = kOwners[ro() % 5];
                        nmtest::HeroAt(g, int(i))[0x22] = uint8_t(o.owner);
                    }
                    hackedOwners += !ownerUndo.v.empty();
                }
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
    std::printf("  DI-Q8-6/BT-Q8-8: %d protecting searches with hero owners of 8..127\n", hackedOwners);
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
    int oddDifficulties = 0;
    int garrisonHeroes = 0, alliances = 0;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 173, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        const int rounds = test::Full() ? 12 : 6;
        // (one more round at the end with a difficulty outside 0..4: AI-F04 below)
        for (int round = 0; round <= rounds; ++round) {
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
            {
                // q6 AI-F04 (a stream of its own): the map's last round with a difficulty byte outside 0..4
                // (hireHeroes reads g_heroLimits / g_globalLimits with no bound: the exe's data around them, the
                // attack bonuses).
                static std::mt19937 oddDifficulty(0xa1f07);
                static const int8_t kOdd[] = {5, 6, 7, 9, 12, 20, 60, 127, -1, -2, -5, -7, -8, -12, -13, -20, -128};
                if (round == rounds) {
                    game.difficulty = kOdd[oddDifficulty() % (sizeof kOdd)];
                    ++oddDifficulties;
                }
            }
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
            {
                const uint8_t* lim = At<uint8_t>(ref::Addr{h3::adv::kHireLimitsWindowVa, 0});
                hw.limitsData.assign(lim, lim + h3::adv::kHireLimitsWindowSize);
            }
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
            h3::refusal::Clear();
            const int ours = h3::adv::HireHeroes(game, rd.p, hw);
            game.lastSeed = rd.lw->lev.lastSeed;
            if (ours < 0) {
                ++refused;
                std::printf("  not reproduced: %s round %d player %d difficulty %d (%s)\n", run.name.c_str(), round, rd.p,
                            int(game.difficulty), h3::refusal::FirstText().c_str());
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
    std::printf("  rounds with a difficulty outside 0..4 (AI-F04): %d\n", oddDifficulties);
    CHECK(oddDifficulties > 5);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(turns > 100 && hires > 15 && searches > 50 && found > 500);
    CHECK(emptySlots > 10);
    CHECK_EQ(g_imageConverts, 0);
    CHECK_EQ(bad, 0);
}

// AI-15 (re/tasks/ai.md): type_AI_player::hireHeroes (valueOfHiring of each tavern hero, considerHiring) over a grid:
// the two tavern heroes' classes 18 x 18 (a free hero of the class the player may hire, put into the slot; the slot
// empty when the map has none), the player's hero list cut to 0..8 heroes, gold 2499 / 2500 / 50000, the player's
// towns with no population and no garrison or full ones = 17496 cases, every 16th unless H3_FULL (every 2nd), on the
// sampled maps after newMap (40 per map). The result, the hired hero, the new tavern hero (RNG), the records, the AI
// state, the whole game (valueOfHiring's temporary changes put back) and the RNG trace compared.
TEST(Diff_AiHireGrid) {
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
    constexpr int kGrid = 18 * 18 * 9 * 3 * 2;
    const int step = test::Full() ? 2 : 16;
    int bad = 0, maps0 = 0, turns = 0, hires = 0, noClass = 0, shortLists = 0, garrisonHeroes = 0, alike = 0;
    std::mt19937 hack(0xa1f07);
    // town::giveSpells' getHero(id) of these reads the spellbook slot (and adds spells) in the hero setups (-9, -50,
    // -100) or hero 0 itself (INT32_MIN: the product wraps). Left out: -2 (the spells would go into the players'
    // records, read-only to the model) and -3..-7 (NewfullMap, not modelled).
    constexpr int32_t kHackedGarrisonHeroes[] = {-9, -50, -100, INT32_MIN};
    int hackedGarrisons = 0;
    // The players' records those reads reach: the image's (the same state, written before each call).
    const h3::map::ScopedPlayerRecordSource recordSource([g](int q, h3::map::PlayerRecordBytes& out) {
        std::memcpy(out.data(), nmtest::PlayerAt(g, q), out.size());
        return true;
    });
    int hangAlike = 0;
    int next = 0;
    std::map<std::string, int> skipped;
    constexpr uint32_t kHeroOwnerA = 0x4df18;
    ForEachMap(s, session, game, 1777, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        for (int op = 0; op < 40 && next < kGrid; ++op) {
            const int c = next;
            next += step;
            const int clsA = c % 18, clsB = c / 18 % 18, heroes = c / 324 % 9, goldKind = c / 2916 % 3;
            const bool full = c / 8748 % 2 != 0;
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) return {};
            RandomDestinations(game, g, r);
            PlayerState& ps = game.players[size_t(rd.p)];
            // The tavern slots.
            h3::map::ScenarioState& sc = game.map.scenario;
            for (int slot = 0; slot < 2; ++slot) {
                const int cls = slot == 0 ? clsA : clsB;
                int32_t& id = ps.tavernHeroes[size_t(slot)];
                if (id >= 0 && size_t(id) < sc.heroOwner.size() && sc.heroOwner[size_t(id)] == h3::map::kHeroOwnerUnavailable)
                    sc.heroOwner[size_t(id)] = h3::map::kHeroOwnerNone;
                id = -1;
                for (int i = 0; i < h3::game::kHeroCount; ++i)
                    if (sc.heroOwner[size_t(i)] == h3::map::kHeroOwnerNone && game.heroes[size_t(i)].heroClass == cls &&
                        ((uint32_t(sc.heroMayBeHiredBy[size_t(i)]) >> rd.p) & 1)) {
                        id = i;
                        sc.heroOwner[size_t(i)] = h3::map::kHeroOwnerUnavailable;
                        break;
                    }
                noClass += id < 0;
                nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 0x28 + 4 * slot, uint32_t(id));
            }
            for (int i = 0; i < h3::game::kHeroCount; ++i) g[kHeroOwnerA + size_t(i)] = sc.heroOwner[size_t(i)];
            // The hero list.
            if (heroes < ps.heroCount) {
                ps.heroCount = int8_t(heroes);
                nmtest::PlayerAt(g, rd.p)[1] = uint8_t(heroes);
            } else if (heroes > ps.heroCount) {
                ++shortLists;
            }
            ps.resources[6] = goldKind == 0 ? 2499 : goldKind == 1 ? 2500 : 50000;
            nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 0x9c + 24, uint32_t(ps.resources[6]));
            // The towns' population and garrisons.
            const PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
            for (int i = 0; i < pt.count; ++i) {
                const int32_t ti = pt.towns[size_t(i)];
                if (ti < 0 || size_t(ti) >= game.towns.size()) continue;
                TownState& t = game.towns[size_t(ti)];
                for (int16_t& n : t.recruits) n = int16_t(full ? 50 : 0);
                if (t.garrisonHero < 0)
                    for (int k = 0; k < 7; ++k) {
                        t.garrisonTypes[k] = full ? SomeCreature(av.stats, r) : -1;
                        t.garrisonCounts[k] = full ? int32_t(1 + r() % 50) : 0;
                    }
                // AI-F07 (its own stream): a hacked garrison hero id <= -2; town::getArmy takes the garrison.
                if (t.garrisonHero == -1 && hack() % 4 == 0) {
                    t.garrisonHero = kHackedGarrisonHeroes[hack() % 4];
                    ++hackedGarrisons;
                }
                nmtest::WriteTown(g, size_t(ti), t);
            }
            game.difficulty = int8_t(c % 5);
            g[kDifficulty] = uint8_t(game.difficulty);
            if (!StepOutOfTowns(game, g, rd.p, s, run, r)) return "-a hero's step not reproduced";
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) return prep;
            SetCurrent(g, rd.p);
            World w;
            MakeWorld(w, s, av, run, game, g, rd, rd.p, globals.oneUse);
            h3::adv::HireWorld hw;
            hw.dest = &w.dw;
            hw.creatures = &rd.cw;
            hw.buy = &rd.buy;
            hw.heroGoldCost = *At<int32_t>(ref::Addr{0x67814c, 0});
            {
                const uint8_t* lim = At<uint8_t>(ref::Addr{h3::adv::kHireLimitsWindowVa, 0});
                hw.limitsData.assign(lim, lim + h3::adv::kHireLimitsWindowSize);
            }
            hw.resourceMode = run.ctx.load.map.objects.objects.resourceMode;
            hw.playerAddress = uint32_t(uintptr_t(nmtest::PlayerAt(g, rd.p)));
            hw.playersChanged = [&w, &rd] { RefreshCopies(rd, w.es); };
            const size_t boatsBefore = game.map.map.objects.boats.size();
            rd.Seed(r);
            const int endsBefore = g_imageEnds;
            h3::refusal::Clear();
            const int endlessBefore = h3::adv::EndlessSwapCount();
            const int ours = h3::adv::HireHeroes(game, rd.p, hw);
            game.lastSeed = rd.lw->lev.lastSeed;
            const std::string at = "case " + std::to_string(c) + " (classes " + std::to_string(clsA) + "/" +
                                   std::to_string(clsB) + ", heroes " + std::to_string(heroes) + ", gold " +
                                   std::to_string(ps.resources[6]) + (full ? ", full towns" : ", empty towns") + ")";
            if (ours < 0) {
                if (h3::adv::EndlessSwapCount() != endlessBefore) {
                    // AI-21: the swap loop never ends in the original (a state repeats): its call runs with the swap
                    // steps recorded and a time limit (image_timed.h); its loop must repeat through ours' states.
                    size_t steps = 0;
                    const std::string d = imagetimed::ProveEndlessSwap(
                        [&] { ref::CallThis<uint8_t>(kHireHeroes, static_cast<void*>(rd.AiEntry())); }, &steps);
                    if (!d.empty()) return at + ": " + d;
                    if (hangAlike++ < 6)
                        std::printf("  %s: the original's doSwap loop never ends (compared: %zu steps)\n", at.c_str(),
                                    steps);
                    return "-the original's swap loop never ends (compared)";
                }
                // Ours refuses where the original throws (a bitset test out of range, uncaught: the game ends) or
                // faults: alike, counted; the map is left (the image's state is half-changed).
                const std::string why = h3::refusal::FirstText();
                throwcatch::ThrowCatcher catcher;
                throwcatch::g_throwFrom = 0;
                const uint32_t fault = throwcatch::CallGuarded(
                    [&] { ref::CallThis<uint8_t>(kHireHeroes, static_cast<void*>(rd.AiEntry())); });
                if (fault == 0xC00000FD) _resetstkoflw();  // the image overflowed its stack: the guard page back
                if (fault == 0 && throwcatch::g_throwFrom == 0)
                    return at + ": hireHeroes not reproduced (" + why + "), the image went on";
                if (alike++ < 12)
                    std::printf("  %s: ours refused (%s), the image %s %08x\n", at.c_str(), why.c_str(),
                                fault ? "faulted" : "threw from", fault ? fault : unsigned(throwcatch::g_throwFrom));
                return "-ours refused, the image threw or faulted";
            }
            uint8_t theirs = 0;
            if (!Guarded([&] { theirs = ref::CallThis<uint8_t>(kHireHeroes, static_cast<void*>(rd.AiEntry())); }))
                return at + ": faulted in the image";
            AdoptNewBoats(game, g, boatsBefore);
            ++turns;
            hires += ours;
            std::string d;
            if (theirs != uint8_t(ours)) d = "result " + std::to_string(theirs) + "/" + std::to_string(ours);
            if (d.empty()) d = rd.Compare(run, g_imageEnds - endsBefore);
            if (!d.empty()) return at + ": " + d;
        }
        return {};
    });
    std::printf("  %d maps after newMap; %d hireHeroes calls of %d grid cases, %d hires; %d slots without a free hero "
                "of the class, %d lists shorter than the case; %d refusals where the image threw or faulted, %d "
                "endless swap loops\n",
                maps0, turns, (kGrid + step - 1) / step, hires, noClass, shortLists, alike, hangAlike);
    std::printf("  %d towns with a garrison hero id <= -2 (AI-F07)\n", hackedGarrisons);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(next >= kGrid);
    CHECK(hires > 0);
    CHECK(hackedGarrisons > 0);
    CHECK_EQ(bad, 0);
}
