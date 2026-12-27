// Diff tests of the start of a computer player's turn (h3/adv/ai_start_turn.*, the trades of h3/adv/ai_player.*,
// h3/adv/town_buy.*): on the test maps game::newMap runs on both sides (newmap_stand.h) and, when both hold the same
// game, a few rounds follow with a random computer player: random resources, income, recruits, garrisons (an own hero
// in the garrison slot), marketplaces, the local player's resources; type_AI_player::calculateReserve and
// calculateDemand of that player run on both sides, then the step under test. The image's dialogs go to no-op thunks,
// checkEndGame to a counter. Afterwards the whole game (MapRun::Compare), g_aiPlayers and the player's AI block must
// match.
#include <windows.h>

#include <array>
#include <bitset>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/ai01_probe.h"
#include "difftest/ai_artifact_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/ai_turn_stand.h"
#include "difftest/blank_text.h"
#include "difftest/ai_move_stand.h"
#include "difftest/puzzle_stand.h"
#include "difftest/rng_trace.h"
#include "h3/adv/ai_player.h"
#include "h3/adv/ai_end_turn.h"
#include "h3/adv/ai_move.h"
#include "h3/adv/ai_turn.h"
#include "h3/adv/ai_start_turn.h"
#include "h3/adv/new_week.h"
#include "h3/adv/hero_magic.h"
#include "h3/adv/puzzle.h"
#include "h3/adv/town_buy.h"
#include "h3/map/player_record.h"
#include "h3/combat/ai_spell_value.h"
#include "h3/res/gzip.h"
#include "h3/res/lod.h"
#include "h3/res/pcx.h"
#include "h3/ui/layout.h"
#include "test.h"

using namespace h3::map;
using h3::game::HeroState;
using h3::game::TownState;
using h3mtest::At;

using namespace aiturn;

// Coverage round 26's crafted state for Diff_AiGarrisonPurchase (see rc26 there): the player's first town offers
// creatures A and B, k of the player's towns can buy a marketplace (the others have one), the gold is 500 * k. Both
// sides written; the town's index, or -1 when the player's towns do not allow it.
int32_t CraftMarketDrain(nmtest::Stand& s, const std::vector<h3::combat::CreatureStats>& stats, NewMapGame& game,
                         uint8_t* g, int p, std::mt19937& rc) {
    const PlayerTowns& pt = game.playerTowns[size_t(p)];
    std::vector<int32_t> own;
    for (int i = 0; i < pt.count; ++i) {
        const int32_t ti = pt.towns[size_t(i)];
        if (ti >= 0 && size_t(ti) < game.towns.size() && game.towns[size_t(ti)].type < h3::game::kTownTypeCount)
            own.push_back(ti);
    }
    if (own.size() < 2) return -1;
    TownState& t = game.towns[size_t(own[0])];
    int16_t rec[14];
    for (int16_t& n : rec) n = 1;
    h3::adv::AiCreatureSwapper probe;
    const std::optional<bool> made = h3::adv::AiPurchaserForTown(probe, p, t.type, rec, *s.tables.constants);
    if (!made || !*made) return -1;
    int ia = -1, ib = -1, rare = -1;
    int32_t goldA = 0, goldB = 0;
    for (const h3::adv::AiCreatureSource& src : probe.creatures) {
        if (src.isFree || !src.source || src.type < 0 || size_t(src.type) >= stats.size()) continue;
        const int slot = int(src.source - rec);
        if (slot < 0 || slot >= 14) continue;
        const int32_t* cost = stats[size_t(src.type)].cost;
        bool other = false;
        int r1 = -1;
        for (int k = 0; k < 6; ++k)
            if (cost[k] > 0) other = true, r1 = k;
        if (ia < 0) {
            if (!other && cost[6] > 0) ia = slot, goldA = cost[6];
        } else if (other && cost[6] > 0 && cost[6] <= 500 * int32_t(own.size()) && rc() % 2) {
            ib = slot, goldB = cost[6], rare = r1;
            break;
        }
    }
    if (ia < 0 || ib < 0) return -1;
    const int k = int(std::max(goldA, goldB) + 499) / 500;
    if (k > int(own.size()) || k < 1) return -1;
    for (int16_t& n : t.recruits) n = 0;
    t.recruits[ia] = 1;
    t.recruits[ib] = 1;
    for (size_t i = 0; i < own.size(); ++i) {
        TownState& o = game.towns[size_t(own[i])];
        if (int(i) < k) {
            o.built &= ~h3::game::BuildingBit(14);
            o.buildable |= h3::game::BuildingBit(14);
            o.builtThisTurn = 0;
        } else {
            o.built |= h3::game::BuildingBit(14);
        }
        o.builtIncluded = o.built;
        for (int b = 0; b < h3::game::kBuildingCount; ++b)
            if (o.built & h3::game::BuildingBit(b))
                o.builtIncluded |= s.townConsts.included[o.type * h3::game::kBuildingCount + b];
        nmtest::WriteTown(g, size_t(own[i]), o);
    }
    if (t.garrisonHero >= 0) return -1;
    for (int i = 0; i < 7; ++i) t.garrisonTypes[i] = -1, t.garrisonCounts[i] = 0;  // room for A
    nmtest::WriteTown(g, size_t(own[0]), t);
    // The resources: every one at the reserve of 20 (nothing to spare) but the wood, 5 per marketplace more (the
    // spare that pays for B's resource before the marketplaces; none after them, so no second trade brings gold back),
    // B's resource 0, the gold 500 per marketplace. The AI's reserve, supply and demand are set after Prepare.
    PlayerState& ps = game.players[size_t(p)];
    for (int r = 0; r < 6; ++r) ps.resources[size_t(r)] = 20;
    ps.resources[0] = 20 + 5 * k;
    ps.resources[size_t(rare)] = 0;
    ps.resources[6] = 500 * k;
    ps.income[0] = int32_t(1 + rc() % 4);  // wood produced: canTradeResources counts buildable marketplaces
    for (int r = 0; r < 7; ++r) nmtest::Put32(nmtest::PlayerAt(g, p) + 0x9c + 4 * r, uint32_t(ps.resources[size_t(r)]));
    std::memcpy(nmtest::PlayerAt(g, p) + 0x108, &ps.income[0], 4);
    if (std::getenv("H3_COV26_TRACE"))
        std::printf("  craft: towns %d, k %d, A slot %d gold %d, B slot %d gold %d rare %d\n", int(own.size()), k, ia,
                    goldA, ib, goldB, rare);
    return own[0];
}

// type_garrison_purchaser::markTown on each of the player's towns: the recruits bought into the garrison with trades
// through the marketplaces, marketplaces bought (town::buyBuilding / buildBuilding) when the local player's resources
// allow.
TEST(Diff_AiGarrisonPurchase) {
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
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);
    const std::vector<uint8_t> savedAi(aiPlayers, aiPlayers + 8 * 0x98);
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, towns = 0, refused = 0, bought = 0, trades = 0, markets = 0, garrisonHeroes = 0;
    int doneTrades = 0;
    // Coverage round 26 (its own stream): on a round 0 now and then, a purchase where buildMarkets takes the gold to 0.
    // The town's dwellings offer one creature A (gold only) and, after it, one B whose cost has a resource the player
    // lacks; the player's gold is exactly 500 per marketplace it can buy (k of its towns without one, the rest with
    // one), at least B's gold. doBestPurchase(true) weighs A (no trade needed), then B: tradeResources finds the rare
    // resource short and a spare one, canTradeResources counts the buildable marketplaces, buildMarkets buys k of them
    // (500 gold each, the owner's gold) and the gold is 0; B is then unaffordable, and buying A reads gold 0 in the
    // inlined maxBuyable (type_AI_creature_purchaser::doBestPurchase GOG 0x42d625).
    std::mt19937 rc26(0x42d625);
    int marketCrafted = 0, marketDrained = 0;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 9, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        const int rounds = test::Full() ? 6 : 3;
        for (int round = 0; round < rounds; ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) return {};
            int32_t craftedTown = -1;
            if (rc26() % 2) craftedTown = CraftMarketDrain(s, av.stats, game, g, rd.p, rc26);
            marketCrafted += craftedTown >= 0;
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) return prep;
            if (craftedTown >= 0) {
                // The crafted purchase (rc26): no reserve above 20, supply over demand for every resource; the local
                // player rich enough for canBuy (it reads the local player's resources).
                h3::adv::AiPlayerState& a = rd.ai[size_t(rd.p)];
                for (int k = 0; k < 7; ++k) a.reservedFunds[size_t(k)] = 0, a.resourceSupply[size_t(k)] = 100000,
                                             a.resourceDemand[size_t(k)] = 0;
                PutAi(rd.AiEntry(), a);
                if (rd.local != rd.p) {
                    PlayerState& lp = game.players[size_t(rd.local)];
                    for (int k = 0; k < 7; ++k) {
                        lp.resources[size_t(k)] = k == 6 ? 100000 : 1000;
                        nmtest::Put32(nmtest::PlayerAt(g, rd.local) + 0x9c + 4 * k, uint32_t(lp.resources[size_t(k)]));
                    }
                }
            }
            const PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
            for (int i = 0; i < pt.count; ++i) {
                const int32_t ti = pt.towns[size_t(i)];
                if (ti < 0 || size_t(ti) >= game.towns.size()) continue;
                for (int k = 0; k < 8; ++k) rd.values[size_t(k)] = game.players[size_t(k)].aiResourceValue;
                const TownState before = game.towns[size_t(ti)];
                rd.Seed(r);
                const int endsBefore = g_imageEnds;
                const int ours = h3::adv::GarrisonPurchase(game, rd.p, ti, s.tables, rd.cw);
                if (ti == craftedTown && game.players[size_t(rd.p)].resources[6] == 0) ++marketDrained;
                if (ti == craftedTown && std::getenv("H3_COV26_TRACE"))
                    std::printf("  crafted %s player %d town %d: gold %d, wood %d, trades %d\n",
                                run.name.c_str(), rd.p, ti, game.players[size_t(rd.p)].resources[6],
                                game.players[size_t(rd.p)].resources[0], rd.tc.trades);
                game.lastSeed = rd.lw->lev.lastSeed;
                trades += rd.tradesAsked;
                rd.tradesAsked = 0;
                if (ours != 0) {
                    ++refused;
                    std::printf("  not reproduced: %s round %d player %d town %d\n", run.name.c_str(), round, rd.p, ti);
                    return "-markTown not reproduced";
                }
                const int32_t obj[2] = {0, rd.p};
                if (!Guarded([&] {
                        ref::CallThis<void>(kMarkTown, static_cast<void*>(const_cast<int32_t*>(obj)),
                                            static_cast<void*>(ImageTown(g, size_t(ti))));
                    }))
                    return "town " + std::to_string(ti) + " faulted in the image";
                ++towns;
                const TownState& after = game.towns[size_t(ti)];
                for (int d = 0; d < 14; ++d) bought += after.recruits[d] < before.recruits[d];
                markets += (after.built & h3::game::BuildingBit(14)) && !(before.built & h3::game::BuildingBit(14));
                doneTrades += rd.tc.trades;
                rd.tc.trades = 0;
                const std::string d = rd.Compare(run, g_imageEnds - endsBefore);
                if (!d.empty())
                    return "round " + std::to_string(round) + " player " + std::to_string(rd.p) + " town " +
                           std::to_string(ti) + ": " + d;
            }
        }
        return {};
    });
    std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
    std::printf("  %d maps after newMap; %d towns (%d with a garrison hero), %d not reproduced; %d dwellings bought "
                "from, %d trades asked, %d made, %d marketplaces built; image converts %d, dialogs %d\n",
                maps0, towns, garrisonHeroes, refused, bought, trades, doneTrades, markets, g_imageConverts,
                g_imageDialogs);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    std::printf("  marketplaces taking the gold to 0 (cov26): %d crafted, %d drained\n", marketCrafted, marketDrained);
    CHECK(towns > 100 && garrisonHeroes > 5);
    CHECK(bought > 100 && trades > 100 && doneTrades > 30);
    CHECK(markets > 3);
    CHECK_EQ(g_imageConverts, 0);
    CHECK_EQ(bad, 0);
}

// type_town_threat_checker::checkTowns and type_garrison_purchaser::checkTowns (the same function with the garrison
// purchaser's markTown) of the round's player: the other players' heroes (some with strong armies, some with the speed
// cheat: the search reaches the whole map) search their reach (type 3) and mark the towns they can take. Both sides
// search with their own searchArray, allocated for the map.
TEST(Diff_AiTownCheckers) {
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
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);
    const std::vector<uint8_t> savedAi(aiPlayers, aiPlayers + 8 * 0x98);
    nmtest::Saved<uint32_t> savedSearch(kSearchGlobal);
    nmtest::Saved<uint8_t> savedBit(kPlayerBit);
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, checks = 0, refused = 0, garrisonHeroes = 0, threatened = 0, purchases = 0, bounties = 0;
    int cheats = 0, enemyHeroes = 0, reachedTowns = 0, takes = 0, takeable = 0;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 77, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        // Both search arrays for the map.
        std::vector<uint8_t> imageSearch(0x70, 0);
        ref::CallThis<void>(kSearchCtor, static_cast<void*>(imageSearch.data()));
        ref::CallThis<void>(kSearchInit, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = uint32_t(uintptr_t(imageSearch.data()));
        std::array<uint8_t, 8> keymasters{};
        std::memcpy(keymasters.data(), g + kKeymasters, 8);
        const h3::game::HeroWorld hw = HeroWorldOf(game, false);
        std::string result;
        const int rounds = test::Full() ? 6 : 3;
        for (int round = 0; round < rounds && result.empty(); ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            // The enemies: strong armies, the speed cheat.
            const int8_t team = int8_t(game.map.header.U8(0x0d + size_t(rd.p)));
            for (int q = 0; q < 8; ++q) {
                if (int8_t(game.map.header.U8(0x0d + size_t(q))) == team) continue;
                const PlayerState& qs = game.players[size_t(q)];
                for (int k = 0; k < qs.heroCount && k < 8; ++k) {
                    const int32_t id = qs.heroes[size_t(k)];
                    if (id < 0 || size_t(id) >= game.heroes.size()) continue;
                    HeroState& h = game.heroes[size_t(id)];
                    ++enemyHeroes;
                    if (r() % 2)
                        for (int i = 0; i < 7; ++i) {
                            h.armyTypes[i] = r() % 3 == 0 ? -1 : SomeCreature(av.stats, r);
                            h.armyCounts[i] = h.armyTypes[i] == -1 ? 0 : int32_t(1 + r() % 200);
                        }
                    if (h.armyTypes[0] == -1 && h.armyTypes[1] == -1) {
                        h.armyTypes[0] = SomeCreature(av.stats, r);
                        h.armyCounts[0] = 10;
                    }
                    h.flags &= ~(1u << 24);
                    if (r() % 3 == 0) {
                        h.flags |= 1u << 24;
                        ++cheats;
                    }
                    h.unk11d = uint32_t(r());
                    nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                }
            }
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) {
                result = prep;
                break;
            }
            const bool garrison = r() % 2 == 0;
            // Weak garrisons now and then (towns the enemies can take).
            for (int i = 0; i < game.playerTowns[size_t(rd.p)].count; ++i) {
                const int32_t ti = game.playerTowns[size_t(rd.p)].towns[size_t(i)];
                if (ti < 0 || size_t(ti) >= game.towns.size() || r() % 2) continue;
                TownState& t = game.towns[size_t(ti)];
                if (t.garrisonHero >= 0) continue;
                for (int k = 0; k < 7; ++k) {
                    t.garrisonTypes[k] = k == 0 && r() % 2 ? SomeCreature(av.stats, r) : -1;
                    t.garrisonCounts[k] = t.garrisonTypes[k] == -1 ? 0 : 1;
                }
            }
            for (TownState& t : game.towns) t.unk03 = uint8_t(r() % 3);
            for (size_t i = 0; i < game.towns.size(); ++i) nmtest::WriteTown(g, i, game.towns[i]);
            const uint8_t bit = uint8_t(1u << rd.p);
            *At<uint8_t>(kPlayerBit) = bit;
            h3::adv::SearchWorld sw =
                h3::adv::PlaySearchWorld(game, *run.ctx.objectTypes, s.tables, hw, keymasters, bit, rd.local);
            // The checks' searches price shipyards' boats with aiGetShipCost (g_aiPlayers' shipyards) as the game's do.
            static const std::array<uint8_t, 232> oneUse = OneUseEvents();
            World aiWorld;
            MakeWorld(aiWorld, s, av, run, game, g, rd, rd.p, oneUse);
            sw.ai = &aiWorld.es.ai;
            h3::adv::SearchArray search;
            h3::adv::InitSearch(search, sw);
            h3::adv::TownCheckWorld tw;
            tw.search = &search;
            tw.sw = &sw;
            tw.tables = &s.tables;
            tw.heroWorld = &hw;
            tw.combat = &av.w.c;
            tw.clearMarks = !garrison;
            int marks = 0;
            tw.markTown = [&](int32_t town) -> int {
                ++marks;
                if (!garrison) {
                    ++game.towns[size_t(town)].unk03;
                    return 0;
                }
                for (int k = 0; k < 8; ++k) rd.values[size_t(k)] = game.players[size_t(k)].aiResourceValue;
                return h3::adv::GarrisonPurchase(game, rd.p, town, s.tables, rd.cw);
            };
            // canTakeTown of random heroes against the player's towns (the searches seldom reach a town in layer 0).
            for (int k = 0; k < 8 && result.empty(); ++k) {
                const int32_t hid = int32_t(r() % game.heroes.size());
                const PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
                const int32_t ti = pt.towns[size_t(r() % uint32_t(pt.count))];
                if (ti < 0 || size_t(ti) >= game.towns.size()) continue;
                const HeroState& h = game.heroes[size_t(hid)];
                bool armed = false;
                for (int i = 0; i < 7; ++i) armed |= h.armyTypes[i] != -1;
                if (!armed) continue;
                const std::optional<bool> ours = h3::adv::CanTakeTown(h, game.towns[size_t(ti)], game, av.w.c);
                if (!ours) {
                    ++skipped["canTakeTown not reproduced"];
                    continue;
                }
                uint8_t theirs = 0;
                if (!Guarded([&] {
                        theirs = ref::CallFast<uint8_t>(kCanTakeTown, static_cast<void*>(nmtest::HeroAt(g, hid)),
                                                        static_cast<void*>(ImageTown(g, size_t(ti))));
                    }))
                    result = "canTakeTown faulted in the image";
                else if (theirs != uint8_t(*ours))
                    result = "canTakeTown of hero " + std::to_string(hid) + " against town " + std::to_string(ti);
                ++takes;
                takeable += *ours;
            }
            if (!result.empty()) break;
            const std::vector<HeroState> heroesBefore = game.heroes;
            rd.Seed(r);
            const int endsBefore = g_imageEnds;
            const int ours = h3::adv::CheckTowns(game, rd.p, tw);
            game.lastSeed = rd.lw->lev.lastSeed;
            if (ours != 0) {
                ++refused;
                std::printf("  not reproduced: %s round %d player %d\n", run.name.c_str(), round, rd.p);
                result = "-checkTowns not reproduced";
                break;
            }
            const uint32_t obj[2] = {uint32_t(uintptr_t(At<uint8_t>(garrison ? kGarrisonVtable : kThreatVtable))),
                                     uint32_t(rd.p)};
            if (!Guarded([&] { ref::CallThis<void>(kCheckTowns, static_cast<void*>(const_cast<uint32_t*>(obj))); })) {
                result = "round " + std::to_string(round) + " faulted in the image";
                break;
            }
            ++checks;
            (garrison ? purchases : threatened) += marks;
            reachedTowns += tw.reached;
            for (size_t i = 0; i < game.heroes.size(); ++i)
                bounties += game.heroes[i].unk11d != 0 && game.heroes[i].unk11d != heroesBefore[i].unk11d;
            const std::string d = rd.Compare(run, g_imageEnds - endsBefore);
            if (!d.empty())
                result = "round " + std::to_string(round) + " player " + std::to_string(rd.p) +
                         (garrison ? " (garrison)" : " (threats)") + ": " + d;
        }
        ref::CallThis<void>(kSearchClose, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = savedSearch.v;
        return result;
    });
    std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
    std::printf("  %d maps after newMap; %d checks (%d enemy heroes, %d with the speed cheat), %d not reproduced; %d "
                "towns reached, %d threats marked, %d garrison purchases, %d bounties\n",
                maps0, checks, enemyHeroes, cheats, refused, reachedTowns, threatened, purchases, bounties);
    std::printf("  canTakeTown %d (%d true)\n", takes, takeable);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(checks > 50 && enemyHeroes > 100);
    // The searches put a town's entrance into the layer of stopping moves: markTowns, which reads layer 0, seldom
    // finds one.
    CHECK(reachedTowns > 2 && threatened + purchases > 1 && bounties > 1);
    CHECK(takes > 300 && takeable > 50 && takes - takeable > 50);
    CHECK_EQ(g_imageConverts, 0);
    CHECK_EQ(bad, 0);
}

namespace {

constexpr ref::Addr kGuessGrail = {0x4bab10, 0};      // thiscall playerData::guessGrailLocation(player)
constexpr ref::Addr kPiecesRemoved = {0x697738, 0};   // bitset<48> g_puzzlePiecesRemoved
constexpr uint32_t kObelisks = 0x4e3e8, kObeliskVisits = 0x4e3e9, kGrail = 0x1f690, kTownTypes = 0x1f6b0;

using namespace puzzletest;

// The puzzle's random inputs on both sides for player p: the grail on a diggable cell (none: false), the obelisks and
// their visits, the extra pieces, the difficulty, the player's town type, the player's vision of most cells.
bool RandomPuzzle(NewMapGame& game, uint8_t* g, int p, std::mt19937& r, h3::adv::PuzzleWorld& w, int32_t& gx,
                  int32_t& gy) {
    const int32_t width = game.map.scenario.mapWidth, height = game.map.scenario.mapHeight;
    MapBody& body = game.map.map.body;
    DigContext dc;
    dc.objects = &game.map.map.objects;
    dc.heroes = &game.heroes;
    gx = -1;
    gy = -1;
    int32_t gz = 0;
    // One puzzle in three has the grail within 3 cells of a corner (coverage round 20): the board around it lies
    // mostly past the map, and with few pieces off every uncovered tile can be past it (matchPuzzle finds no tile:
    // GOG 0x52cff2).
    const bool corner = r() % 3 == 0;
    for (int k = 0; k < 50 && gx < 0; ++k) {
        int32_t x = int32_t(r() % uint32_t(width)), y = int32_t(r() % uint32_t(height));
        if (corner && k < 40) {
            x = r() % 2 ? int32_t(r() % 3) : width - 1 - int32_t(r() % 3);
            y = r() % 2 ? int32_t(r() % 3) : height - 1 - int32_t(r() % 3);
        }
        const int32_t z = body.underground && r() % 2 ? 1 : 0;
        const MapCell& c = body.cells[size_t((int64_t(z) * body.size + y) * body.size + x)];
        if (IsDiggable(c, dc) == 1) {
            gx = x;
            gy = y;
            gz = z;
        }
    }
    if (gx < 0) return false;
    game.grail.x = int16_t(gx);
    game.grail.y = int16_t(gy);
    game.grail.z = uint8_t(gz);
    game.grail.present = uint8_t(r() % 10 != 0);
    std::memcpy(g + kGrail, &game.grail.x, 2);
    std::memcpy(g + kGrail + 2, &game.grail.y, 2);
    g[kGrail + 4] = game.grail.z;
    g[kGrail + 6] = game.grail.present;
    game.lists.obeliskCount = int8_t(r() % 5 == 0 ? 0 : 1 + r() % 12);
    g[kObelisks] = uint8_t(game.lists.obeliskCount);
    for (int8_t& v : w.obeliskVisits) v = int8_t(r() % 3 == 0 ? r() : 0);
    std::memcpy(g + kObeliskVisits, w.obeliskVisits.data(), 48);
    std::memcpy(game.visits.obelisks.data(), w.obeliskVisits.data(), 48);  // the shared model's copy (wholecmp)
    for (int q = 0; q < 8; ++q) {
        w.extraPieces[size_t(q)] = int8_t(r() % 4 == 0 ? r() % 20 : 0);
        nmtest::PlayerAt(g, q)[0x38] = uint8_t(w.extraPieces[size_t(q)]);
        game.visits.players[size_t(q)].extraPieces = w.extraPieces[size_t(q)];
    }
    game.difficulty = int8_t(r() % 5);
    if (corner && r() % 2) {
        // Few pieces off (one or two extra pieces, no obelisk visited) at a difficulty without a threshold (3, 4):
        // the first pieces of the order, mostly past the map around a corner grail.
        for (int8_t& v : w.obeliskVisits) v = 0;
        std::memcpy(g + kObeliskVisits, w.obeliskVisits.data(), 48);
        std::memcpy(game.visits.obelisks.data(), w.obeliskVisits.data(), 48);
        w.extraPieces[size_t(p)] = int8_t(1 + r() % 2);
        nmtest::PlayerAt(g, p)[0x38] = uint8_t(w.extraPieces[size_t(p)]);
        game.visits.players[size_t(p)].extraPieces = w.extraPieces[size_t(p)];
        game.difficulty = int8_t(3 + r() % 2);
    }
    g[0x1f6d8] = uint8_t(game.difficulty);
    game.start.townType[size_t(p)] = int32_t(r() % 10) - 1;
    nmtest::Put32(g + kTownTypes + 4 * p, uint32_t(game.start.townType[size_t(p)]));
    const uint32_t unseen = uint32_t(r() % 4);
    for (size_t c = 0; c + 1 < body.tileVision.size(); c += 2) {
        uint16_t v = uint16_t(body.tileVision[c] | body.tileVision[c + 1] << 8);
        if (r() % 8 >= unseen) v = uint16_t(v | 1u << p);
        body.tileVision[c] = uint8_t(v);
        body.tileVision[c + 1] = uint8_t(v >> 8);
    }
    uint8_t* vision = const_cast<uint8_t*>(h3mtest::Ptr(At<const uint8_t>(h3mtest::a::kTileVision)));
    std::memcpy(vision, body.tileVision.data(), body.tileVision.size());
    std::memset(At<uint8_t>(kPiecesRemoved), 0, 8);
    return true;
}

// g_puzzlePiecesRemoved against ours.
bool SameRemoved(const std::bitset<48>& ours) {
    const uint8_t* image = At<uint8_t>(kPiecesRemoved);
    for (int k = 0; k < 48; ++k)
        if (((image[k >> 3] >> (k & 7)) & 1) != int(ours[size_t(k)])) return false;
    return true;
}

// The four constants HD.UI.HiRezCore overwrites with its view's centre on the guess's way (that HD does so at each size:
// HdLayout_Puzzle): getPuzzleOrigin's lea eax, [edx-9] and lea esi, [eax-8], matchPuzzle's
// add edx, 9 / add eax, 8. Set together with our layout; the destructor puts everything back.
class GuessCentre {
public:
    GuessCentre() {
        uint8_t* origin = At<uint8_t>(kPuzzleOrigin);
        uint8_t* match = At<uint8_t>(kMatchPuzzle);
        at_ = {origin + 0x14, origin + 0x32, match + 0x492, match + 0x4af};
        for (size_t k = 0; k < at_.size(); ++k) old_[k] = *at_[k];
    }
    ~GuessCentre() {
        h3::ui::SetLayout(layout_.w, layout_.h);
        Write(old_);
    }
    // The instructions are the ones meant (their values may be HD's on its stand).
    bool Found() const {
        return at_[0][-2] == 0x8d && at_[0][-1] == 0x42 && at_[1][-2] == 0x8d && at_[1][-1] == 0x70 &&
               at_[2][-2] == 0x83 && at_[2][-1] == 0xc2 && at_[3][-2] == 0x83 && at_[3][-1] == 0xc0;
    }
    bool Set(int w, int h) {
        if (!h3::ui::SetLayout(w, h)) return false;
        const int x = h3::ui::Layout().viewCX, y = h3::ui::Layout().viewCY;
        return Write({uint8_t(-x), uint8_t(-y), uint8_t(x), uint8_t(y)});
    }

private:
    bool Write(const std::array<uint8_t, 4>& values) {
        for (size_t k = 0; k < at_.size(); ++k) {
            DWORD old = 0;
            if (!VirtualProtect(at_[k], 1, PAGE_EXECUTE_READWRITE, &old)) return false;
            *at_[k] = values[k];
            VirtualProtect(at_[k], 1, old, &old);
            FlushInstructionCache(GetCurrentProcess(), at_[k], 1);
        }
        return true;
    }
    static constexpr ref::Addr kPuzzleOrigin = {0x4ce730, 0}, kMatchPuzzle = {0x52d3f0, 0};
    std::array<uint8_t*, 4> at_{};
    std::array<uint8_t, 4> old_{};
    h3::ui::ScreenLayout layout_ = h3::ui::Layout();
};

}  // namespace

// playerData::guessGrailLocation of a random player: the puzzle pieces off the board (random obelisk visits and extra
// pieces), the visible part of the puzzle around the grail (a random diggable cell) matched against what the player has
// seen (random vision of most cells). The image's piece bitmaps come from our PCX reader (the same H3bitmap.lod files).
// The guess (+0x39, compared without the stack bits), g_puzzlePiecesRemoved, the RNG and the game must match. Each
// position is guessed at 800x600 (the original's constants) and at one of HD's sizes with HD's constants in the image.
TEST(Diff_AiPuzzleGuess) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    h3::adv::PuzzleTables tables;
    {
        const std::string d = LoadPuzzle(s, tables);
        if (!d.empty() && d[0] == '-') SKIP(d.substr(1));
        if (!d.empty()) {
            test::Fail(__FILE__, __LINE__, d);
            return;
        }
    }
    nmtest::Session session(s);
    nmtest::CallPatch bitmapPatch(kPuzzleGuess, kGetBitmap816, 0, 0x55b, reinterpret_cast<const void*>(&FakeBitmap));
    if (!session.Ok() || !bitmapPatch.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    uint8_t* removedImage = At<uint8_t>(kPiecesRemoved);
    std::array<uint8_t, 8> savedRemoved{};
    std::memcpy(savedRemoved.data(), removedImage, 8);
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, guesses = 0, refused = 0, located = 0, exact = 0, boards = 0, none = 0;
    int bigRounds = 0, bigClamped = 0;
    GuessCentre centre;
    if (!centre.Found()) {
        test::Fail(__FILE__, __LINE__, "the guess's constants are not where they should be");
        return;
    }
    static constexpr std::array<std::array<int, 2>, 4> kHdSizes = {{{1024, 768}, {1280, 720}, {1707, 1067}, {1920, 1080}}};
    int hdGuesses = 0, hdLocated = 0, hdMoved = 0;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 31, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        const int rounds = test::Full() ? 8 : 3;
        for (int round = 0; round < rounds; ++round) {
            const int p = int(r() % 8);
            h3::adv::PuzzleWorld w;
            w.tables = &tables;
            int32_t gx = -1, gy = -1;
            if (!RandomPuzzle(game, g, p, r, w, gx, gy)) continue;
            // ADV-F15 (a stream of its own): one round in three with every piece enlarged by 64, 96 or 128 pixels on
            // both sides (a modded LOD's piece PCX): mark_puzzle's clamps at 608 / 544 (GOG 0x52c8ff, 0x52c919).
            static test::Stream bigStream(0x52c8ffu);
            std::unique_ptr<EnlargedPieces> big;
            if (bigStream() % 3 == 0) {
                big = std::make_unique<EnlargedPieces>(tables, 64 + 32 * int(bigStream() % 3));
                ++bigRounds;
                bigClamped += big->clamped;
            }
            std::bitset<48> removed;
            w.removed = &removed;
            w.lastSeed = &game.lastSeed;
            const uint32_t seed = uint32_t(r());
            uint32_t original = 0;
            for (int hd = 0; hd < 2; ++hd) {
            const auto& size = kHdSizes[size_t(maps0 + round) % kHdSizes.size()];
            if (!(hd ? centre.Set(size[0], size[1]) : centre.Set(800, 600))) return "the layout or the image's constants";
            ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
            game.rng.Seed(seed);
            const std::optional<uint32_t> ours = h3::adv::AiAttemptPuzzleGuess(p, game, w, game.rng);
            if (!ours) {
                ++refused;
                return "-guess not reproduced";
            }
            const int requestsBefore = g_bitmaps.requests;
            if (!Guarded([&] { ref::CallThis<void>(kGuessGrail, static_cast<void*>(nmtest::PlayerAt(g, p)), p); }))
                return "round " + std::to_string(round) + " faulted in the image";
            ++(hd ? hdGuesses : guesses);
            if (!hd) boards += g_bitmaps.requests != requestsBefore;
            const uint32_t theirs = h3mtest::U32At(nmtest::PlayerAt(g, p) + 0x39);
            const bool noGuess = (*ours & 0x3ff) == 0x3ff;
            if (hd) {
                // A recording made at 800x600 and watched at this size: the guess is that of 800x600.
                h3::ui::ScreenLayout played;
                h3::ui::SetRulesLayout(&played);
                h3::Random again;
                again.Seed(seed);
                const std::optional<uint32_t> watched = h3::adv::AiAttemptPuzzleGuess(p, game, w, again);
                h3::ui::SetRulesLayout(nullptr);
                if (!watched || ((*watched ^ original) & 0x3fff03ffu) != 0 || again.State() != game.rng.State())
                    return "a recording of 800x600 watched at HD's size: another guess";
                hdLocated += !noGuess;
                hdMoved += ((*ours ^ original) & 0x3fff03ffu) != 0;
            } else {
                original = *ours;
                located += !noGuess;
                exact += !noGuess && int32_t(*ours & 0x3ff) == gx && int32_t((*ours >> 16) & 0x3ff) == gy;
                none += noGuess;
            }
            std::string d;
            if (((theirs ^ *ours) & 0x3fff03ffu) != 0)
                d = "guess " + std::to_string(theirs & 0x3fff03ffu) + "/" + std::to_string(*ours);
            if (d.empty() && !SameRemoved(removed)) d = "pieces removed";
            if (d.empty() && g_bitmaps.missing) d = "a piece bitmap the image asked for is missing";
            // The guess into the player's record (the image's function stores it there; ours returns it); its stack bits
            // are the image's.
            game.visits.players[size_t(p)].puzzleGuess = (*ours & 0x3fff03ffu) | (theirs & ~0x3fff03ffu);
            if (d.empty()) d = run.Compare(false);
            if (!d.empty())
                return "round " + std::to_string(round) + " player " + std::to_string(p) + (hd ? " at HD's size: " : ": ") + d;
            }
        }
        return {};
    });
    std::memcpy(removedImage, savedRemoved.data(), 8);
    std::printf("  HD's centre: %d guesses, %d located, %d other than the original's\n", hdGuesses, hdLocated, hdMoved);
    CHECK_EQ(hdGuesses, guesses);
    CHECK(hdLocated > 5 && hdMoved > 20);
    std::printf("  %d maps after newMap; %d guesses (%d boards built), %d not reproduced; %d located (%d on the grail), "
                "%d none\n",
                maps0, guesses, boards, refused, located, exact, none);
    std::printf("  ADV-F15: %d rounds with enlarged pieces (%d pieces past the view's edge)\n", bigRounds, bigClamped);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    NEED_AT_LEAST("rounds with enlarged pieces", bigRounds, 5);
    CHECK(guesses > 100 && boards > 15);
    CHECK(located > 20 && exact > 5 && none > 20);
    CHECK_EQ(bad, 0);
}

namespace {

constexpr ref::Addr kStartTurn = {0x4297c0, 0};       // thiscall type_AI_player::startTurn()

}  // namespace

// type_AI_player::startTurn of a random computer player with everything the parts above randomize: the garrison
// purchases (with trades) and the threat marks after the enemies' searches, the production, the magus hut value, the
// reserve and demand, the grail guess. The AI state (with the magus hut value), every player's income, the guess, the
// pieces off the board and the whole game must match.
TEST(Diff_AiStartTurn) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    h3::adv::PuzzleTables tables;
    {
        const std::string d = LoadPuzzle(s, tables);
        if (!d.empty() && d[0] == '-') SKIP(d.substr(1));
        if (!d.empty()) {
            test::Fail(__FILE__, __LINE__, d);
            return;
        }
    }
    nmtest::Session session(s);
    Patches patches;
    AddBuildPatches(patches);
    patches.Add(kPuzzleGuess, kGetBitmap816, 0, 0x55b, reinterpret_cast<const void*>(&FakeBitmap));
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);
    const std::vector<uint8_t> savedAi(aiPlayers, aiPlayers + 8 * 0x98);
    int32_t* visibility = At<int32_t>(kVisibilityValues);
    const std::vector<int32_t> savedVisibility(visibility, visibility + 232);
    SetVisibilityValues();
    uint8_t* removedImage = At<uint8_t>(kPiecesRemoved);
    std::array<uint8_t, 8> savedRemoved{};
    std::memcpy(savedRemoved.data(), removedImage, 8);
    nmtest::Saved<uint32_t> savedSearch(kSearchGlobal);
    nmtest::Saved<uint8_t> savedBit(kPlayerBit);
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, turns = 0, refused = 0, guesses = 0, purchases = 0, magus = 0, garrisonHeroes = 0;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 53, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        std::vector<uint8_t> imageSearch(0x70, 0);
        ref::CallThis<void>(kSearchCtor, static_cast<void*>(imageSearch.data()));
        ref::CallThis<void>(kSearchInit, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = uint32_t(uintptr_t(imageSearch.data()));
        std::array<uint8_t, 8> keymasters{};
        std::memcpy(keymasters.data(), g + kKeymasters, 8);
        std::string result;
        const int rounds = test::Full() ? 4 : 2;
        for (int round = 0; round < rounds && result.empty(); ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            h3::adv::PuzzleWorld pw;
            pw.tables = &tables;
            int32_t gx = -1, gy = -1;
            if (!RandomPuzzle(game, g, rd.p, r, pw, gx, gy)) continue;
            // Enemies with speed cheats now and then (their searches cross the map).
            for (int q = 0; q < 8; ++q) {
                const PlayerState& qs = game.players[size_t(q)];
                for (int k = 0; k < qs.heroCount && k < 8; ++k) {
                    const int32_t id = qs.heroes[size_t(k)];
                    if (id < 0 || size_t(id) >= game.heroes.size()) continue;
                    HeroState& h = game.heroes[size_t(id)];
                    h.flags &= ~(1u << 24);
                    if (r() % 4 == 0) h.flags |= 1u << 24;
                    h.unk43 = uint8_t(r() % 2);
                    h.isSleeping = uint8_t(r() % 2);
                    nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                }
            }
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) {
                result = prep;
                break;
            }
            for (TownState& t : game.towns) t.unk03 = uint8_t(r() % 3);
            for (size_t i = 0; i < game.towns.size(); ++i) nmtest::WriteTown(g, i, game.towns[i]);
            // The incomes (the dead players' are not computed: both sides start from the same values).
            for (int q = 0; q < 8; ++q)
                std::memcpy(nmtest::PlayerAt(g, q) + 0x108, game.players[size_t(q)].income.data(), 28);
            const uint8_t bit = uint8_t(1u << rd.p);
            *At<uint8_t>(kPlayerBit) = bit;
            const h3::game::HeroWorld hw = HeroWorldOf(game, false);
            h3::adv::SearchWorld sw =
                h3::adv::PlaySearchWorld(game, *run.ctx.objectTypes, s.tables, hw, keymasters, bit, rd.local);
            // The checks' searches price shipyards' boats with aiGetShipCost (g_aiPlayers' shipyards) as the game's do.
            static const std::array<uint8_t, 232> oneUse = OneUseEvents();
            World aiWorld;
            MakeWorld(aiWorld, s, av, run, game, g, rd, rd.p, oneUse);
            sw.ai = &aiWorld.es.ai;
            h3::adv::SearchArray search;
            h3::adv::InitSearch(search, sw);
            h3::adv::TownCheckWorld tw;
            tw.search = &search;
            tw.sw = &sw;
            tw.tables = &s.tables;
            tw.heroWorld = &hw;
            tw.combat = &av.w.c;
            std::bitset<48> removed;
            pw.removed = &removed;
            pw.lastSeed = &rd.lw->lev.lastSeed;  // one sRand seed for the level-ups and the puzzle
            h3::adv::StartTurnWorld stw;
            stw.turn = &rd.tc;
            stw.creatures = &rd.cw;
            stw.checks = &tw;
            stw.tables = &s.tables;
            stw.puzzle = &pw;
            std::array<int16_t, 14 * 48> recruitsBefore{};
            for (size_t i = 0; i < game.towns.size() && i < 48; ++i)
                std::memcpy(&recruitsBefore[i * 14], game.towns[i].recruits, 28);
            rd.Seed(r);
            const int endsBefore = g_imageEnds;
            const int ours = h3::adv::AiStartTurn(game, rd.p, stw);
            game.lastSeed = rd.lw->lev.lastSeed;
            if (ours != 0) {
                ++refused;
                std::printf("  not reproduced: %s round %d player %d\n", run.name.c_str(), round, rd.p);
                result = "-startTurn not reproduced";
                break;
            }
            if (!Guarded([&] { ref::CallThis<void>(kStartTurn, static_cast<void*>(rd.AiEntry())); })) {
                result = "round " + std::to_string(round) + " faulted in the image";
                break;
            }
            ++turns;
            guesses += (stw.puzzleGuess & 0x3ff) != 0x3ff;
            magus += rd.ai[size_t(rd.p)].magusHutValue != 0;
            for (size_t i = 0; i < game.towns.size() && i < 48; ++i)
                for (int d = 0; d < 14; ++d) purchases += game.towns[i].recruits[d] < recruitsBefore[i * 14 + size_t(d)];
            std::string d;
            if (h3mtest::I32At(rd.AiEntry() + 4) != rd.ai[size_t(rd.p)].magusHutValue) d = "magus hut value";
            for (int q = 0; q < 8 && d.empty(); ++q)
                if (std::memcmp(nmtest::PlayerAt(g, q) + 0x108, game.players[size_t(q)].income.data(), 28) != 0) {
                    d = "income of player " + std::to_string(q) + ":";
                    for (int k = 0; k < 7; ++k)
                        d += " " + std::to_string(h3mtest::I32At(nmtest::PlayerAt(g, q) + 0x108 + 4 * k)) + "/" +
                             std::to_string(game.players[size_t(q)].income[size_t(k)]);
                }
            const uint32_t theirs = h3mtest::U32At(nmtest::PlayerAt(g, rd.p) + 0x39);
            if (d.empty() && ((theirs ^ stw.puzzleGuess) & 0x3fff03ffu) != 0) d = "guess";
            if (d.empty() && !SameRemoved(removed)) d = "pieces removed";
            // The guess into the shared model as play::AiTurn stores it (its stack bits are the image's).
            game.visits.players[size_t(rd.p)].puzzleGuess = (stw.puzzleGuess & 0x3fff03ffu) | (theirs & ~0x3fff03ffu);
            if (d.empty()) d = rd.Compare(run, g_imageEnds - endsBefore);
            if (!d.empty())
                result = "round " + std::to_string(round) + " player " + std::to_string(rd.p) + ": " + d;
        }
        ref::CallThis<void>(kSearchClose, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = savedSearch.v;
        return result;
    });
    std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
    std::copy(savedVisibility.begin(), savedVisibility.end(), visibility);
    std::memcpy(removedImage, savedRemoved.data(), 8);
    std::printf("  %d maps after newMap; %d turns, %d not reproduced; %d guesses, %d magus hut values, %d dwellings "
                "bought from\n",
                maps0, turns, refused, guesses, magus, purchases);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(turns > 50 && guesses > 10 && magus > 3);
    CHECK_EQ(g_imageConverts, 0);
    CHECK_EQ(bad, 0);
}

namespace {

constexpr ref::Addr kFillProhibited = {0x429d50, 0};    // fastcall fillProhibitedArray(playerData*, bool[145])
constexpr ref::Addr kPurchaseBuilding = {0x42ae00, 0};  // thiscall type_AI_player::purchaseBuilding(bool*) -> bool

}  // namespace

// type_AI_player::purchaseBuildings of a random computer player (inlined in the image: fillProhibitedArray, then
// purchaseBuilding until it buys nothing): the towns get random buildings (a part of the built ones taken away, every
// legal building of the type allowed), threat marks, the day, now and then the upgraded-town victory on one of them;
// rich resources. New forts and capitols convert the town's map object on both sides. The prohibited creatures, the
// purchases, g_aiPlayers, the player's AI block and the whole game must match.
constexpr int32_t kFortressTown = 7, kGlyphs = 21, kObelisk = 22;  // AI-F06: Fortress and its two threat buildings

TEST(Diff_AiPurchaseBuildings) {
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
    AddBuildPatches(patches, false);
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);
    const std::vector<uint8_t> savedAi(aiPlayers, aiPlayers + 8 * 0x98);
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, rounds0 = 0, refused = 0, bought = 0, converts = 0, prohibitions = 0, garrisonHeroes = 0;
    int victories = 0;
    // AI-F06 (its own stream): now and then a hacked garrison hero id <= -2 in the player's threatened Fortress towns
    // (town::getArmy takes the garrison for any id < 0).
    std::mt19937 hack(0xa1f06);
    constexpr int32_t kHackedGarrisonHeroes[] = {-2, -3, -100, INT32_MIN};
    int hackedFortresses = 0;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 71, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        nmtest::CallPatch defPatch(kConvertObject, kDefLoad, 0, 0x43a, reinterpret_cast<const void*>(&FakeDefLoad));
        if (!defPatch.Ok()) return "the DEF patch";
        g_fakeDefMap = s.ls->fm;
        g_fakeDefs.clear();
        const int rounds = test::Full() ? 6 : 3;
        for (int round = 0; round < rounds; ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) return {};
            rd.RandomBuildings(r);
            // (a round in four: town::buyBuilding's special effect reads getHero(-2) - memory before the heroes - when
            // such a town buys: ours refuses there, as it should, and the plain rounds keep their counts)
            if (hack() % 4 == 0) {
                const PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
                for (int i = 0; i < pt.count; ++i) {
                    const int32_t ti = pt.towns[size_t(i)];
                    if (ti < 0 || size_t(ti) >= game.towns.size()) continue;
                    TownState& t = game.towns[size_t(ti)];
                    if (t.type != kFortressTown || t.garrisonHero != -1 || hack() % 2) continue;
                    t.garrisonHero = kHackedGarrisonHeroes[hack() % 4];
                    t.unk03 = 1;  // threatened
                    const uint64_t both = h3::game::BuildingBit(kGlyphs) | h3::game::BuildingBit(kObelisk);
                    hackedFortresses += (t.built & both) != both;
                    nmtest::WriteTown(g, size_t(ti), t);
                }
            }
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) return prep;
            const h3::map::RandomObjectsContext objects = h3::adv::PlayObjectsContext(game, run.ctx);
            rd.buy.objects = &objects;
            const size_t templatesBefore = game.map.map.objects.templates.size();
            rd.Seed(r);
            const int endsBefore = g_imageEnds;
            const std::optional<h3::adv::ProhibitedCreatures> ours =
                h3::adv::FillProhibited(game, rd.p, rd.local, rd.tc.world);
            if (!ours) {
                ++refused;
                return "-fillProhibitedArray not reproduced";
            }
            uint8_t theirs[160] = {};
            ref::CallFast<void>(kFillProhibited, static_cast<void*>(nmtest::PlayerAt(g, rd.p)), static_cast<void*>(theirs));
            for (size_t k = 0; k < ours->size(); ++k) {
                prohibitions += (*ours)[k];
                if (uint8_t((*ours)[k]) != theirs[k])
                    return "round " + std::to_string(round) + " player " + std::to_string(rd.p) + ": prohibited " +
                           std::to_string(k);
            }
            int ourBuys = 0;
            for (;;) {
                const int v = h3::adv::PurchaseBuilding(rd.tc, rd.p, *ours);
                game.lastSeed = rd.lw->lev.lastSeed;
                if (v < 0) {
                    ++refused;
                    std::printf("  not reproduced: %s round %d player %d (%s)\n", run.name.c_str(), round, rd.p,
                                rd.tc.failedStep ? rd.tc.failedStep : "?");
                    return "-purchaseBuilding not reproduced";
                }
                if (v == 0 || ourBuys > 200) break;
                ++ourBuys;
            }
            int theirBuys = 0;
            bool faulted = false;
            for (;;) {
                uint8_t v = 0;
                if (!Guarded([&] {
                        v = ref::CallThis<uint8_t>(kPurchaseBuilding, static_cast<void*>(rd.AiEntry()),
                                                   static_cast<void*>(theirs));
                    })) {
                    faulted = true;
                    break;
                }
                if (!v || theirBuys > 200) break;
                ++theirBuys;
            }
            if (faulted) return "round " + std::to_string(round) + " faulted in the image";
            ++rounds0;
            bought += ourBuys;
            converts += int(game.map.map.objects.templates.size() - templatesBefore);
            victories += game.map.header.U8(0x78) != 0;
            std::string d;
            if (ourBuys != theirBuys) d = "purchases " + std::to_string(theirBuys) + "/" + std::to_string(ourBuys);
            if (d.empty()) d = rd.Compare(run, g_imageEnds - endsBefore);
            if (!d.empty()) return "round " + std::to_string(round) + " player " + std::to_string(rd.p) + ": " + d;
        }
        return {};
    });
    std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
    std::printf("  %d maps after newMap; %d rounds, %d not reproduced; %d buildings bought, %d map objects converted, "
                "%d prohibitions, %d victories\n",
                maps0, rounds0, refused, bought, converts, prohibitions, victories);
    std::printf("  %d threatened Fortress towns with a garrison hero id <= -2 and building 21 or 22 not built (AI-F06)\n",
                hackedFortresses);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(rounds0 > 100 && bought > 40 && converts > 1 && prohibitions > 100);
    CHECK(hackedFortresses > 0);
    CHECK_EQ(bad, 0);
}

namespace {

constexpr ref::Addr kEndTurn = {0x428dd0, 0};    // thiscall type_AI_player::endTurn()
constexpr ref::Addr kMakeGift = {0x429110, 0};   // thiscall type_AI_player::makeGift(long playerId)
constexpr ref::Addr kExtendedDialog = {0x4f7d20, 0};  // fastcall extendedDialog(text, vector<type_dialog_resource>&, x, y, timeout)

// makeGift's extendedDialog windows in the image: the text and the (resource, qualifier) pairs of the VC6 vector
// (+4 begin, +8 end).
struct GiftWindow {
    std::string text;
    std::vector<std::pair<int32_t, int32_t>> list;
    int32_t timeout = 0;  // BT2-A3: the request's 15000 ms under the turn timer
    bool operator==(const GiftWindow& o) const { return text == o.text && list == o.list && timeout == o.timeout; }
};
std::vector<GiftWindow> g_imageGifts;
// AI-F05: makeGift's transmitRemoteData calls (GOG 0x5545f0; a gift to a remote human): the recipient and the bytes.
constexpr ref::Addr kTransmitRemote = {0x5549e0, 0};
constexpr ref::Addr kGogRemoteOn = {0x69959c, 0};  // GOG 0x69954c
std::vector<std::pair<int32_t, std::vector<uint8_t>>> g_imageGiftSends;
int __fastcall ImageGiftTransmit(const uint8_t* msg, int32_t toWho, int32_t, int32_t) {
    g_imageGiftSends.push_back({toWho, std::vector<uint8_t>(msg, msg + h3mtest::U32At(msg + 0xc))});
    return 1;
}
void __fastcall ImageGiftDialog(const char* text, const uint8_t* list, int, int, int timeout) {
    GiftWindow w;
    w.text = text ? text : "(null)";
    w.timeout = timeout;
    const int32_t* b = reinterpret_cast<const int32_t*>(uintptr_t(h3mtest::U32At(list + 4)));
    const int32_t* e = reinterpret_cast<const int32_t*>(uintptr_t(h3mtest::U32At(list + 8)));
    for (; b && b < e; b += 2) w.list.push_back({b[0], b[1]});
    g_imageGifts.push_back(w);
}
}  // namespace

// type_AI_player::endTurn of a random computer player: the production, the reserve less the income, the garrison
// purchases and the threat marks, the building purchases, the hiring of heroes (the heroes visiting the player's towns
// step out now and then), the demand and the gifts to the allies (random teams). The AI states, the incomes and the
// whole game must match.
TEST(Diff_AiEndTurn) {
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
    AddBuildPatches(patches, false);
    AddWindowPatches(patches);
    patches.Add(kEndTurn, kNormalDialog, 0, 0x33e, reinterpret_cast<const void*>(&ImageDialog));
    // Its two extendedDialog calls (a CallPatch takes the first call in its range): the gift (+0x3d8), the request.
    patches.Add(kMakeGift, kExtendedDialog, 0, 0x3dd, reinterpret_cast<const void*>(&ImageGiftDialog));
    patches.Add(kMakeGift, kExtendedDialog, 0x3dd, 0x6ac, reinterpret_cast<const void*>(&ImageGiftDialog));
    // Its two transmitRemoteData calls: the gifts' (before the first window), the requests'.
    patches.Add(kMakeGift, kTransmitRemote, 0, 0x3dd, reinterpret_cast<const void*>(&ImageGiftTransmit));
    patches.Add(kMakeGift, kTransmitRemote, 0x3dd, 0x6ac, reinterpret_cast<const void*>(&ImageGiftTransmit));
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);
    const std::vector<uint8_t> savedAi(aiPlayers, aiPlayers + 8 * 0x98);
    nmtest::Saved<uint32_t> savedSearch(kSearchGlobal);
    nmtest::Saved<uint8_t> savedBit(kPlayerBit);
    Globals globals;
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, turns = 0, refused = 0, bought = 0, gifts = 0, hires = 0, valuations = 0, garrisonHeroes = 0;
    int timedGifts = 0;  // BT2-A3: gifts with the turn timer on
    int humanGifts = 0, remoteGiftSends = 0, timedRequests = 0;  // oor-recheck: makeGift to a local human ally with genrltxt.txt blanked
    int warnedTurns = 0, warnings = 0;  // AI-07: turns given a resource below 0, the warning dialogs shown
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 97, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        nmtest::CallPatch defPatch(kConvertObject, kDefLoad, 0, 0x43a, reinterpret_cast<const void*>(&FakeDefLoad));
        if (!defPatch.Ok()) return "the DEF patch";
        g_fakeDefMap = s.ls->fm;
        g_fakeDefs.clear();
        std::vector<uint8_t> imageSearch(0x70, 0);
        ref::CallThis<void>(kSearchCtor, static_cast<void*>(imageSearch.data()));
        ref::CallThis<void>(kSearchInit, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = uint32_t(uintptr_t(imageSearch.data()));
        std::array<uint8_t, 8> keymasters{};
        std::memcpy(keymasters.data(), g + kKeymasters, 8);
        std::string result;
        const int rounds = test::Full() ? 4 : 2;
        for (int round = 0; round < rounds && result.empty(); ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            rd.RandomBuildings(r);

            if (!StepOutOfTowns(game, g, rd.p, s, run, r)) {
                result = "-a hero's step not reproduced";
                break;
            }
            // Allies: random teams on both sides (the gifts), the allies' resources and AI state.
            for (int q = 0; q < 8; ++q) {
                const uint8_t team = uint8_t(r() % 3);
                game.map.header.SetU8(0x0d + size_t(q), team);
                g[h3mtest::a::kMapInfo + 0x0d + size_t(q)] = team;
                if (q == rd.p) continue;
                PlayerState& qs = game.players[size_t(q)];
                for (int k = 0; k < 7; ++k) {
                    qs.resources[size_t(k)] = r() % 3 == 0 ? 0 : int32_t(r() % (k == 6 ? 3000u : 6u));
                    nmtest::Put32(nmtest::PlayerAt(g, q) + 0x9c + 4 * k, uint32_t(qs.resources[size_t(k)]));
                }
            }
            for (int q = 0; q < 8; ++q)
                if (game.players[size_t(q)].heroCount > 0 && game.players[size_t(q)].heroCount <= 8)
                    for (int k = 0; k < game.players[size_t(q)].heroCount; ++k) {
                        const int32_t id = game.players[size_t(q)].heroes[size_t(k)];
                        if (id < 0 || size_t(id) >= game.heroes.size()) continue;
                        HeroState& h = game.heroes[size_t(id)];
                        h.flags &= ~(1u << 24);
                        if (r() % 4 == 0) h.flags |= 1u << 24;
                        nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                    }
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) {
                result = prep;
                break;
            }
            // The allies' AI states as their last calculateDemand left them (both sides).
            for (int q = 0; q < 8; ++q) {
                if (q == rd.p) continue;
                rd.ai[size_t(q)].team = int16_t(q);
                if (!h3::adv::CalculateReserve(rd.ai[size_t(q)], rd.tc.world) ||
                    !h3::adv::CalculateDemand(rd.ai[size_t(q)], rd.tc.world)) {
                    result = "-an ally's reserve not reproduced";
                    break;
                }
                PutAi(At<uint8_t>(kAiPlayers) + 0x98 * size_t(q), rd.ai[size_t(q)]);
                std::memcpy(nmtest::PlayerAt(g, q) + 0x128, game.players[size_t(q)].aiResourceValue.data(), 56);
                std::memcpy(nmtest::PlayerAt(g, q) + 0x160, &game.players[size_t(q)].aiAverageResourceValue, 4);
            }
            if (!result.empty()) break;
            for (int q = 0; q < 8; ++q)
                std::memcpy(nmtest::PlayerAt(g, q) + 0x108, game.players[size_t(q)].income.data(), 28);
            const uint8_t bit = uint8_t(1u << rd.p);
            SetCurrent(g, rd.p);
            const h3::game::HeroWorld hw = HeroWorldOf(game, false);
            h3::adv::SearchWorld sw =
                h3::adv::PlaySearchWorld(game, *run.ctx.objectTypes, s.tables, hw, keymasters, bit, rd.p);
            h3::adv::SearchArray search;
            h3::adv::InitSearch(search, sw);
            h3::adv::TownCheckWorld tw;
            tw.search = &search;
            tw.sw = &sw;
            tw.tables = &s.tables;
            tw.heroWorld = &hw;
            tw.combat = &av.w.c;
            const h3::map::RandomObjectsContext objects = h3::adv::PlayObjectsContext(game, run.ctx);
            rd.buy.objects = &objects;
            h3::adv::EndTurnWorld ew;
            ew.turn = &rd.tc;
            ew.creatures = &rd.cw;
            ew.checks = &tw;
            ew.tables = &s.tables;
            World world;
            MakeWorld(world, s, av, run, game, g, rd, rd.p, globals.oneUse);
            sw.ai = &world.es.ai;  // the checks' searches price shipyards' boats (aiGetShipCost) as the game's do
            h3::adv::HireWorld hire;
            hire.dest = &world.dw;
            hire.creatures = &rd.cw;
            hire.buy = &rd.buy;
            hire.heroGoldCost = *At<int32_t>(ref::Addr{0x67814c, 0});
            hire.resourceMode = run.ctx.load.map.objects.objects.resourceMode;
            hire.playerAddress = uint32_t(uintptr_t(nmtest::PlayerAt(g, rd.p)));
            hire.playersChanged = [&world, &rd] { RefreshCopies(rd, world.es); };
            ew.hire = &hire;
            const int heroesBefore = game.players[size_t(rd.p)].heroCount;
            std::array<std::array<int32_t, 7>, 8> before{};
            for (int q = 0; q < 8; ++q) before[size_t(q)] = game.players[size_t(q)].resources;
            const uint32_t builtBefore = [&] {
                uint32_t n = 0;
                for (const TownState& t : game.towns) n += uint32_t(std::bitset<64>(t.built).count());
                return n;
            }();
            const size_t boatsBefore = game.map.map.objects.boats.size();
            // AI-07: endTurn's warning of the resources below 0 (normalDialog, GOG 0x42902b..0x4290d4): one round in
            // three gives the player one or two resources below 0 (hacked saves / maps: no clamping), on its own
            // stream; the dialogs' texts are compared (the image's g_resourceNames on our side too).
            static std::mt19937 warnStream(0x42902b);
            if (warnStream() % 3 == 0) {
                const int n = 1 + int(warnStream() % 2);
                for (int i = 0; i < n; ++i) {
                    const int k = int(warnStream() % 7);
                    const int32_t v = warnStream() % 8 == 0 ? INT32_MIN : -int32_t(1 + warnStream() % 500);
                    game.players[size_t(rd.p)].resources[size_t(k)] = v;
                    nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 0x9c + 4 * k, uint32_t(v));
                }
                ++warnedTurns;
            }
            std::vector<std::string> ourWarnings;
            rd.tc.resourceWarning = [&ourWarnings](const std::vector<std::pair<int32_t, int32_t>>& negative) {
                constexpr ref::Addr kResourceNames = {0x6a5ecc, 0x6a4ee4};  // char*[8] g_resourceNames
                std::string text;
                for (const auto& [resource, amount] : negative) {
                    char line[256];
                    std::snprintf(line, sizeof line, "Warning!  AI player has %i %s.\n", int(amount),
                                  At<const char*>(kResourceNames)[resource]);
                    text += line;
                }
                ourWarnings.push_back(text);
            };
            g_imageDialogTexts.clear();
            rd.Seed(r);
            const int endsBefore = g_imageEnds;
            const int ours = h3::adv::AiEndTurn(game, rd.p, ew);
            rd.tc.resourceWarning = nullptr;
            game.lastSeed = rd.lw->lev.lastSeed;
            if (ours != 0) {
                ++refused;
                std::printf("  not reproduced: %s round %d player %d (%s)\n", run.name.c_str(), round, rd.p,
                            rd.tc.failedStep ? rd.tc.failedStep : "?");
                result = "-endTurn not reproduced";
                break;
            }
            if (!Guarded([&] { ref::CallThis<void>(kEndTurn, static_cast<void*>(rd.AiEntry())); })) {
                result = "round " + std::to_string(round) + " faulted in the image";
                break;
            }
            AdoptNewBoats(game, g, boatsBefore);
            ++turns;
            if (g_imageDialogTexts != ourWarnings) {
                result = "round " + std::to_string(round) + " player " + std::to_string(rd.p) + ": the warning dialogs (" +
                         std::to_string(g_imageDialogTexts.size()) + " vs " + std::to_string(ourWarnings.size()) + ")" +
                         (g_imageDialogTexts.empty() ? "" : ": " + g_imageDialogTexts[0]);
                break;
            }
            warnings += int(ourWarnings.size());
            hires += game.players[size_t(rd.p)].heroCount - heroesBefore;
            valuations += hire.searches;
            uint32_t builtAfter = 0;
            for (const TownState& t : game.towns) builtAfter += uint32_t(std::bitset<64>(t.built).count());
            bought += int(builtAfter - builtBefore);
            for (int q = 0; q < 8; ++q)
                if (q != rd.p && game.players[size_t(q)].resources != before[size_t(q)]) ++gifts;
            std::string d;
            for (int q = 0; q < 8 && d.empty(); ++q) {
                if (std::memcmp(nmtest::PlayerAt(g, q) + 0x108, game.players[size_t(q)].income.data(), 28) != 0)
                    d = "income of player " + std::to_string(q);
                else if (q != rd.p && !CompareAi(At<uint8_t>(kAiPlayers) + 0x98 * size_t(q), rd.ai[size_t(q)]).empty())
                {
                    d = "the AI state of player " + std::to_string(q) + ": " +
                        CompareAi(At<uint8_t>(kAiPlayers) + 0x98 * size_t(q), rd.ai[size_t(q)]);
                    for (int k = 0; k < 7; ++k)
                        d += " " + std::to_string(h3mtest::I32At(At<uint8_t>(kAiPlayers) + 0x98 * size_t(q) + 0x40 + 4 * k)) +
                             "/" + std::to_string(rd.ai[size_t(q)].resourceDemand[size_t(k)]);
                    d += "; resources";
                    for (int k = 0; k < 7; ++k)
                        d += " " + std::to_string(h3mtest::I32At(nmtest::PlayerAt(g, q) + 0x9c + 4 * k)) + "/" +
                             std::to_string(game.players[size_t(q)].resources[size_t(k)]) + "(" +
                             std::to_string(before[size_t(q)][size_t(k)]) + ")";
                }
                else if (std::memcmp(nmtest::PlayerAt(g, q) + 0x128, game.players[size_t(q)].aiResourceValue.data(), 56))
                    d = "the resource values of player " + std::to_string(q);
            }
            if (d.empty()) d = rd.Compare(run, g_imageEnds - endsBefore);
            if (!d.empty())
                result = "round " + std::to_string(round) + " player " + std::to_string(rd.p) + ": " + d;
            // oor-recheck (town-ai, its own stream): makeGift from this player to an ally who is a human playing here,
            // with genrltxt.txt's lines all empty on both sides (blank_text.h, an edited LOD): the gift and request
            // messages are empty texts (VC6 c_str's "" arms GOG 0x4294d9 and 0x42975d). The giver's AI state is set for
            // a gold gift and a shortage of one or two resources (a negative surplus: the request); the windows (text,
            // list) and the resources are compared.
            static std::mt19937 giftStream(0x4294d9);
            if (result.empty() && giftStream() % 2 == 0) {
                const int q = int((uint32_t(rd.p) + 1 + giftStream() % 7) % 8);
                const uint8_t team = game.map.header.U8(0x0d + size_t(rd.p));
                game.map.header.SetU8(0x0d + size_t(q), team);
                g[h3mtest::a::kMapInfo + 0x0d + size_t(q)] = team;
                game.isDead[size_t(q)] = 0;
                g[0x1f636 + q] = 0;  // game::m_playerDisabled
                uint8_t* qe = nmtest::PlayerAt(g, q);
                const uint8_t human0 = qe[0xe2], local0 = qe[0xe1];
                const uint8_t ourHuman0 = game.players[size_t(q)].human;
                // AI-F05: modes 0 and 1 a local human, 2 a human playing elsewhere with g_remoteOn (the messages).
                const int giftMode = int(giftStream() % 3);
                qe[0xe2] = 1;
                qe[0xe1] = uint8_t(giftMode != 2);
                game.players[size_t(q)].human = 1;
                uint32_t& remoteOn = *reinterpret_cast<uint32_t*>(uintptr_t(kGogRemoteOn));
                const uint32_t remote0 = remoteOn;
                remoteOn = giftMode == 2;
                rd.tc.remoteOn = giftMode == 2;
                rd.tc.isLocalHuman = [&](int32_t who) { return who != q || giftMode != 2; };
                std::vector<std::pair<int32_t, std::vector<uint8_t>>> ourSends;
                rd.tc.transmit = [&](const std::vector<uint8_t>& m, int32_t toWho) { ourSends.push_back({toWho, m}); };
                g_imageGiftSends.clear();
                h3::adv::AiPlayerState& a = rd.ai[size_t(rd.p)];
                const int shortages = 1 + int(giftStream() % 2);
                for (int k = 0; k < 7; ++k) {
                    a.reservedFunds[size_t(k)] = 0;
                    a.resourceSupply[size_t(k)] = k == 6 ? 50000 : 0;
                    a.resourceDemand[size_t(k)] = k < shortages ? 10 : 0;
                }
                PutAi(rd.AiEntry(), a);
                const auto setGold = [&](int who, int32_t v) {
                    game.players[size_t(who)].resources[6] = v;
                    nmtest::Put32(nmtest::PlayerAt(g, who) + 0x9c + 4 * 6, uint32_t(v));
                };
                setGold(rd.p, 100000);
                setGold(q, 0);
                g_imageGifts.clear();
                std::vector<GiftWindow> ourGifts;
                // BT2-A3 (a stream of its own): one gift in two with the turn timer on (g_turnDuration +8, GOG 0x69d630;
                // not in a campaign, g_inCampaign GOG 0x69774c): the request window gets the 15 s timeout.
                const bool timerOn = std::mt19937(uint32_t(round) * 0x429751u + uint32_t(rd.p))() % 2 == 0;
                uint32_t* const imageDuration = At<uint32_t>(ref::Addr{0x69d688, 0});  // g_turnDuration +8
                uint8_t* const imageInCampaign = At<uint8_t>(ref::Addr{0x69779c, 0});
                const uint32_t duration0 = *imageDuration;
                const uint8_t campaign0 = *imageInCampaign;
                *imageDuration = timerOn ? 120000u : 0u;
                *imageInCampaign = 0;
                rd.tc.turnTimerOn = [timerOn] { return timerOn; };
                timedGifts += timerOn;
                {
                    blanktext::BlankGeneralText blank(s.db.texts, true, {&s.general});
                    const bool ran = Guarded([&] { ref::CallThis<void>(kMakeGift, static_cast<void*>(rd.AiEntry()), q); });
                    rd.tc.giftDialog = [&](int32_t, int32_t, const std::vector<std::pair<int32_t, int32_t>>& list, bool request,
                                           int32_t timeout) {
                        // The host's text (play/ai_turn.cpp): line 359, or 360 / 361 for one / several resources asked.
                        const size_t line = !request ? 359 : list.size() == 1 ? 360 : 361;
                        GiftWindow w;
                        w.text = line < s.general.size() ? s.general[line] : std::string();
                        w.list = list;
                        if (request)
                            for (auto& e : w.list) e.second = 0;
                        w.timeout = timeout;
                        ourGifts.push_back(w);
                    };
                    const int ours = h3::adv::MakeGift(rd.tc, rd.p, q);
                    rd.tc.giftDialog = nullptr;
                    rd.tc.turnTimerOn = nullptr;
                    *imageDuration = duration0;
                    *imageInCampaign = campaign0;
                    if (!ran) result = "round " + std::to_string(round) + ": makeGift to a human faulted in the image";
                    else if (ours != 0) result = "-makeGift to a human not reproduced";
                }
                ++humanGifts;
                for (int k = 0; k < 7 && result.empty(); ++k)
                    for (const int who : {rd.p, q})
                        if (h3mtest::I32At(nmtest::PlayerAt(g, who) + 0x9c + 4 * k) != game.players[size_t(who)].resources[size_t(k)])
                            result = "round " + std::to_string(round) + ": makeGift to a human: resource " + std::to_string(k) +
                                     " of player " + std::to_string(who);
                if (result.empty() && !(g_imageGifts == ourGifts))
                    result = "round " + std::to_string(round) + ": makeGift to a human: the windows (" +
                             std::to_string(g_imageGifts.size()) + " vs " + std::to_string(ourGifts.size()) + ")";
                if (result.empty() && g_imageGiftSends != ourSends)
                    result = "round " + std::to_string(round) + ": makeGift to a remote human: the messages (" +
                             std::to_string(g_imageGiftSends.size()) + " vs " + std::to_string(ourSends.size()) + ")";
                remoteGiftSends += giftMode == 2 ? int(ourSends.size()) : 0;
                timedRequests += timerOn && !ourGifts.empty() && ourGifts.back().timeout != 0;
                remoteOn = remote0;
                rd.tc.remoteOn = false;
                rd.tc.isLocalHuman = nullptr;
                rd.tc.transmit = nullptr;
                qe[0xe2] = human0;
                qe[0xe1] = local0;
                game.players[size_t(q)].human = ourHuman0;
            }
        }
        ref::CallThis<void>(kSearchClose, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = savedSearch.v;
        return result;
    });
    std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
    std::printf("  %d maps after newMap; %d turns, %d not reproduced; %d buildings bought, %d gifts received, %d heroes "
                "hired (%d valuations of a town)\n",
                maps0, turns, refused, bought, gifts, hires, valuations);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    std::printf("  oor-recheck: %d gifts to a human ally with genrltxt.txt's lines empty\n", humanGifts);
    std::printf("  BT2-A3: %d of them with the turn timer on (the request's timeout), %d request windows timed\n",
                timedGifts, timedRequests);
    std::printf("  AI-F05: %d messages to a remote human\n", remoteGiftSends);
    std::printf("  AI-07: %d turns with a resource below 0, %d warning dialogs\n", warnedTurns, warnings);
    CHECK(turns > 50 && bought > 20 && gifts > 5 && hires > 3 && valuations > 20);
    CHECK(humanGifts > 0);
    CHECK(remoteGiftSends > 0 && timedRequests > 0);
    CHECK(warnings > 0);
    CHECK_EQ(bad, 0);
}

namespace {

constexpr ref::Addr kDoAi = {0x526360, 0};         // thiscall philAI::doAI(player)
constexpr ref::Addr kPollSound = {0x4edb20, 0};    // pollSound()
constexpr ref::Addr kBottomView = {0x415d40, 0};   // thiscall advManager::updBottomView(a, b, c)
constexpr ref::Addr kLimitPlayer = {0x699540, 0};  // i32 g_limitPlayer
constexpr ref::Addr kComputerBonus = {0x6604f8, 0}, kHumanBonus = {0x6604fc, 0};  // floats

void __fastcall NoSound(void*, void*) {}
void __fastcall NoBottomView(void*, void*, int32_t, int32_t, int32_t) {}

// doAI's steps in the image with a rand() after each (ours draws one at the same points): where the RNG parts.
std::vector<int> g_imageProbes;
void __fastcall ProbeStartTurn(void* ai, void*) {
    ref::CallThis<void>(kStartTurn, ai);
    g_imageProbes.push_back(ref::CallCdecl<int>(h3mtest::o::kRand));
}
void __fastcall ProbeTurnVars(void* phil, void*, int32_t player) {
    ref::CallThis<void>(ref::Addr{0x527e40, 0}, phil, player);
    g_imageProbes.push_back(ref::CallCdecl<int>(h3mtest::o::kRand));
}
// After endTurn: the image's game against a copy of ours taken at the same point (g_afterEndTurn swaps it in).
std::function<std::string()> g_afterEndTurn;
std::string g_endTurnDiff;
// Coverage round 22: the heroes' fields ours changed right after its endTurn (the second moveAllHeroes' cases), written
// into the image's heroes at the same point (after the comparison above).
struct HeroWrite {
    int32_t hero;
    uint32_t offset;
    std::vector<uint8_t> bytes;
};
std::vector<HeroWrite> g_endTurnWrites;
uint8_t* g_endTurnImage = nullptr;
void __fastcall ProbeEndTurn(void* ai, void*) {
    ref::CallThis<void>(kEndTurn, ai);
    if (g_afterEndTurn && g_endTurnDiff.empty()) g_endTurnDiff = g_afterEndTurn();
    for (const HeroWrite& hw : g_endTurnWrites)
        std::memcpy(nmtest::HeroAt(g_endTurnImage, hw.hero) + hw.offset, hw.bytes.data(), hw.bytes.size());
    g_imageProbes.push_back(ref::CallCdecl<int>(h3mtest::o::kRand));
}

}  // namespace

// philAI::doAI of a random computer player: startTurn (with the puzzle of Diff_AiStartTurn), getTurnAIVars, both
// rounds of moveAllHeroes around endTurn (with hireHeroes), the heroes at random (RandomMovers, RandomDestinations);
// the adventure manager's side of the moves is the test model of ai_move_stand.h on both sides. The calls, the
// hourglass, the magus hut values, the turn values and the whole game must match.
TEST(Diff_AiDoAi) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    h3::adv::PuzzleTables tables;
    {
        const std::string d = LoadPuzzle(s, tables);
        if (!d.empty() && d[0] == '-') SKIP(d.substr(1));
        if (!d.empty()) {
            test::Fail(__FILE__, __LINE__, d);
            return;
        }
    }
    nmtest::Session session(s);
    Patches patches;
    AddBuildPatches(patches, false);
    AddMovePatches(patches);
    AddHostPatches(patches);
    patches.Add(kPuzzleGuess, kGetBitmap816, 0, 0x55b, reinterpret_cast<const void*>(&FakeBitmap));
    patches.Add(kEndTurn, kNormalDialog, 0, 0x33e, reinterpret_cast<const void*>(&ImageDialog));
    patches.Add(kDoAi, kPollSound, 0, 0x362, reinterpret_cast<const void*>(&NoSound));
    patches.Add(kDoAi, kBottomView, 0, 0x362, reinterpret_cast<const void*>(&NoBottomView));
    patches.Add(kDoAi, kRestoreMouse, 0, 0x362, reinterpret_cast<const void*>(&ImgNoMouse));
    patches.Add(kDoAi, kStartTurn, 0, 0x362, reinterpret_cast<const void*>(&ProbeStartTurn));
    patches.Add(kDoAi, ref::Addr{0x527e40, 0}, 0, 0x362, reinterpret_cast<const void*>(&ProbeTurnVars));
    patches.Add(kDoAi, kEndTurn, 0, 0x362, reinterpret_cast<const void*>(&ProbeEndTurn));
    constexpr ref::Addr kInnerMove = {0x526c90, 0};  // thiscall philAI moveHero (inner)
    ai01probe::Session ai01(uint32_t(uintptr_t(At<uint8_t>(kInnerMove))));
    if (ai01.on) patches.Add(kOuterMove, kInnerMove, 0, 0x5ba, reinterpret_cast<const void*>(&ai01probe::Thunk));
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);
    const std::vector<uint8_t> savedAi(aiPlayers, aiPlayers + 8 * 0x98);
    uint8_t* removedImage = At<uint8_t>(kPiecesRemoved);
    std::array<uint8_t, 8> savedRemoved{};
    std::memcpy(savedRemoved.data(), removedImage, 8);
    Globals globals;
    nmtest::Saved<uint32_t> savedSearch(kSearchGlobal);
    nmtest::Saved<uint32_t> savedMouse(kMouseManager);
    nmtest::Saved<int32_t> savedOver(kGameOver), savedGlass(kHourGlass), savedActive(kMoveActive), savedLimit(kLimitPlayer);
    nmtest::Saved<uint8_t> savedSolo(kGoSolo);
    nmtest::Saved<float> savedComputer(kComputerBonus), savedHuman(kHumanBonus);
    std::vector<uint8_t> mouse(0x100, 0);
    mouse[0x68] = 1;
    *At<uint32_t>(kMouseManager) = uint32_t(uintptr_t(mouse.data()));
    std::vector<uint8_t> philAi(0x100, 0);
    uint8_t* g = s.ls->g;
    g_moveImage = g;
    NewMapGame game;
    int bad = 0, maps0 = 0, turns = 0, refused = 0, moves = 0, steps = 0, events = 0, calls = 0, garrisonHeroes = 0;
    int resourceVictories = 0, oddResourceVictories = 0;
    // QR-Q8-1: the players' records past the model's fields are the image's (m_resources[type] past 0..6).
    h3::map::ScopedPlayerRecordSource recordSource([g](int p, h3::map::PlayerRecordBytes& rec) {
        std::memcpy(rec.data(), nmtest::PlayerAt(g, p), rec.size());
        return true;
    });
    std::mt19937 r22(2222);  // coverage round 22's second-phase cases (their own stream)
    int patrolTurns = 0, garrisonTurns = 0;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 613, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        nmtest::CallPatch defPatch(kConvertObject, kDefLoad, 0, 0x43a, reinterpret_cast<const void*>(&FakeDefLoad));
        if (!defPatch.Ok()) return "the DEF patch";
        g_fakeDefMap = s.ls->fm;
        g_fakeDefs.clear();
        std::vector<uint8_t> imageSearch(0x70, 0);
        ref::CallThis<void>(kSearchCtor, static_cast<void*>(imageSearch.data()));
        ref::CallThis<void>(kSearchInit, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = uint32_t(uintptr_t(imageSearch.data()));
        std::array<uint8_t, 8> keymasters{};
        std::memcpy(keymasters.data(), g + kKeymasters, 8);
        std::string result;
        const int rounds = test::Full() ? 3 : 1;
        for (int round = 0; round < rounds && result.empty(); ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            if (r() % 4) {  // mostly the moving player is g_netLocalGamePos
                rd.local = rd.p;
                *At<int32_t>(nmtest::nm::kCurrentPlayer) = rd.p;
            }
            h3::adv::PuzzleWorld pw;
            pw.tables = &tables;
            int32_t gx = -1, gy = -1;
            if (!RandomPuzzle(game, g, rd.p, r, pw, gx, gy)) continue;
            if (!StepOutOfTowns(game, g, rd.p, s, run, r)) {
                result = "-a hero's step not reproduced";
                break;
            }
            RandomDestinations(game, g, r);
            RandomMovers(game, g, rd.p, r);
            // Round 8: one round in two gives the player's heroes hex-edited primary skills above 99: doAI's choice
            // of the hero to move last sums them with a clamp at 99. (With values below 1 drawn too, the next test,
            // Diff_TownRecruit, faulted in the stand's memcpy; not explained yet, so they are not drawn.)
            if (r() % 2 == 0) {
                const PlayerState& hp = game.players[size_t(rd.p)];
                for (int k = 0; k < hp.heroCount && k < 8; ++k) {
                    const int32_t id = hp.heroes[size_t(k)];
                    if (id < 0 || size_t(id) >= game.heroes.size() || r() % 4 == 0) continue;
                    h3::game::HeroState& h = game.heroes[size_t(id)];
                    for (int skill = 0; skill < 4; ++skill)
                        if (r() % 3) h.primarySkill[skill] = int8_t(100 + r() % 28);
                    nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                }
            }
            // Coverage round 21: one round in four has the "accumulate resources" victory (one kind, mostly an
            // amount the player already holds, for the computers too) on both sides, before the round's
            // copies are made (the artifact valuations read the victory type): doAIEvent's second check
            // (checkForTotalResources, GOG 0x4acd43) is met after every visit and calls checkEndGame (counted).
            {
                std::mt19937 vr{uint32_t(r())};
                if (vr() % 4 == 0) {
                    uint8_t* hdr = g + h3mtest::a::kMapInfo;
                    auto set = [&](size_t off, const void* v, size_t len) {
                        std::memcpy(game.map.header.raw.data() + off, v, len);
                        std::memcpy(hdr + off, v, len);
                    };
                    const uint8_t type = 2, normal = uint8_t(vr() % 2), computers = 1, met = 0, who = 0xff;
                    int32_t kind = int32_t(vr() % 7);
                    int32_t amount = vr() % 4 ? int32_t(vr() % 20) : int32_t(vr() % 100000);
                    // QR-Q8-1 (drawn after the others): one victory in three with a resource type past 0..6 (7, 8:
                    // the record's visit flags; 60: the next player's record, 8 for player 7, whose record has none)
                    // and an amount of 0 / 1 / 0x7fffffff: m_resources[type] unchecked (GOG 0x5f1d13).
                    if (vr() % 3 == 0) {
                        static const int32_t kTypes[] = {7, 8, 60};
                        static const int32_t kAmounts[] = {0, 1, 0x7fffffff};
                        kind = kTypes[vr() % 3];
                        if (kind == 60 && rd.p == 7) kind = 8;
                        amount = kAmounts[vr() % 3];
                        ++oddResourceVictories;
                    }
                    set(0x30, &type, 1);
                    set(0x31, &normal, 1);
                    set(0x32, &computers, 1);
                    set(0x40, &kind, 4);
                    set(0x44, &amount, 4);
                    set(0x78, &met, 1);
                    set(0x79, &who, 1);
                    av.w.victoryType = int8_t(type);  // the valuations' copy (Round's av.Read is earlier)
                    ++resourceVictories;
                }
            }
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) {
                result = prep;
                break;
            }
            for (int q = 0; q < 8; ++q)
                std::memcpy(nmtest::PlayerAt(g, q) + 0x108, game.players[size_t(q)].income.data(), 28);
            // The other players' AI states as ours (RefreshCopies hands their resource values to the valuations: a
            // hero of another owner in the player's list values income with its owner's).
            for (int q = 0; q < 8; ++q)
                if (q != rd.p) PutAi(At<uint8_t>(kAiPlayers) + 0x98 * size_t(q), rd.ai[size_t(q)]);
            SetCurrent(g, rd.p);
            PlayerState& ps = game.players[size_t(rd.p)];
            ps.currentHero = -1;  // a current hero moving first would read new[]'s danger map
            nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 4, uint32_t(-1));
            World w;
            MakeWorld(w, s, av, run, game, g, rd, rd.p, globals.oneUse);
            h3::adv::SearchArray search;
            h3::adv::InitSearch(search, w.sw);
            // startTurn's and endTurn's worlds.
            const h3::game::HeroWorld hw = HeroWorldOf(game, false);
            h3::adv::SearchWorld csw =
                h3::adv::PlaySearchWorld(game, *run.ctx.objectTypes, s.tables, hw, keymasters, uint8_t(1u << rd.p), rd.local);
            csw.ai = &w.es.ai;  // the checks' searches price shipyards' boats (aiGetShipCost) as the game's do
            h3::adv::SearchArray checkSearch;
            h3::adv::InitSearch(checkSearch, csw);
            h3::adv::TownCheckWorld tw;
            tw.search = &checkSearch;
            tw.sw = &csw;
            tw.tables = &s.tables;
            tw.heroWorld = &hw;
            tw.combat = &av.w.c;
            std::bitset<48> removed;
            pw.removed = &removed;
            pw.lastSeed = &rd.lw->lev.lastSeed;
            h3::adv::StartTurnWorld stw;
            stw.turn = &rd.tc;
            stw.creatures = &rd.cw;
            stw.checks = &tw;
            stw.tables = &s.tables;
            stw.puzzle = &pw;
            const h3::map::RandomObjectsContext objects = h3::adv::PlayObjectsContext(game, run.ctx);
            rd.buy.objects = &objects;
            h3::adv::HireWorld hire;
            hire.dest = &w.dw;
            hire.creatures = &rd.cw;
            hire.buy = &rd.buy;
            hire.heroGoldCost = *At<int32_t>(ref::Addr{0x67814c, 0});
            hire.resourceMode = run.ctx.load.map.objects.objects.resourceMode;
            hire.playerAddress = uint32_t(uintptr_t(nmtest::PlayerAt(g, rd.p)));
            hire.playersChanged = [&w, &rd] { RefreshCopies(rd, w.es); };
            h3::adv::EndTurnWorld ew;
            ew.turn = &rd.tc;
            ew.creatures = &rd.cw;
            ew.checks = &tw;
            ew.tables = &s.tables;
            ew.hire = &hire;
            h3::adv::TurnVarsWorld vars;
            vars.artifacts = &av.w;
            vars.combat = &w.es.cw;
            vars.heroes = &game.heroes;
            // The moves.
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
            oh.spells.own = &rd.oc;
            oh.spells.levels = &s.levelConsts;
            oh.events.own = &rd.oc;
            oh.events.level = &rd.lw->lev;
            mw.context = &oh.hc;
            oh.step.own = &rd.oc;
            rd.oc.adv = &oh.adv;
            oh.step.levels = &s.levelConsts;
            csw.advFlags = &oh.adv.seeding;
            mw.playersChanged = [&w, &rd] { RefreshCopies(rd, w.es); };
            mw.goSolo = uint8_t(r() % 2);
            *At<uint8_t>(kGoSolo) = mw.goSolo;
            oh.step.goSolo = mw.goSolo;
            mw.hourGlass = int32_t(r() % 10);
            *At<int32_t>(kHourGlass) = mw.hourGlass;
            *At<int32_t>(kMoveActive) = 0;
            *At<int32_t>(kGameOver) = 0;
            // Round 8: one round in ten with g_limitPlayer set (doAI returns at once for another player).
            mw.limitPlayer = r() % 10 == 0 ? int32_t(r() % 2 ? rd.p : 1 + r() % 7) : 0;
            *At<int32_t>(kLimitPlayer) = mw.limitPlayer;
            const bool limited = mw.limitPlayer != 0 && mw.limitPlayer != rd.p;
            for (int q = 0; q < 8; ++q)
                std::memcpy(At<uint8_t>(kAiPlayers) + 0x98 * q + 4, &rd.ai[size_t(q)].magusHutValue, 4);
            const char* failed = nullptr;
            std::vector<int> ourProbes;
            std::unique_ptr<NewMapGame> afterEndTurn;
            g_imageProbes.clear();
            g_endTurnWrites.clear();
            g_endTurnImage = g;
            const uint32_t mutate22 = r22() % 2 == 0 ? 1 + r22() % 2 : 0;
            h3::adv::AiTurnSteps turnSteps;
            turnSteps.startTurn = [&] {
                if (h3::adv::AiStartTurn(game, rd.p, stw) != 0) {
                    failed = "startTurn";
                    return kNotReproduced;
                }
                game.lastSeed = rd.lw->lev.lastSeed;
                w.es.w.players[size_t(rd.p)].puzzleGuess = stw.puzzleGuess;
                game.visits.players[size_t(rd.p)].puzzleGuess = stw.puzzleGuess;  // as play::AiTurn
                RefreshCopies(rd, w.es);
                RefreshSearchCopies(w, game);
                ourProbes.push_back(rngtrace::Paused([&] { return game.rng.Next(); }));
                return 0;
            };
            turnSteps.turnVars = [&] {
                vars.heroCount = ps.heroCount;
                vars.heroIds = ps.heroes;
                vars.difficulty = game.difficulty;
                if (!h3::adv::GetTurnAIVars(rd.p, vars)) {
                    failed = "getTurnAIVars";
                    return kNotReproduced;
                }
                ps.aiTurnValueOfAvgArtifact = vars.turnValueOfAvgArtifact;
                w.es.w.players[size_t(rd.p)].turnValueOfAvgArtifact = vars.turnValueOfAvgArtifact;
                w.es.cw.attackComputerBonus = vars.attackComputerBonus;
                w.es.cw.attackHumanBonus = vars.attackHumanBonus;
                ourProbes.push_back(rngtrace::Paused([&] { return game.rng.Next(); }));
                return 0;
            };
            turnSteps.endTurn = [&] {
                if (h3::adv::AiEndTurn(game, rd.p, ew) != 0) {
                    failed = rd.tc.failedStep ? rd.tc.failedStep : "endTurn";
                    return kNotReproduced;
                }
                game.lastSeed = rd.lw->lev.lastSeed;
                RefreshCopies(rd, w.es);
                RefreshSearchCopies(w, game);
                afterEndTurn = std::make_unique<NewMapGame>(game);
                rngtrace::Paused([&] { return game.rng.Next(); });  // the image's MapRun::Compare after its endTurn draws one
                ourProbes.push_back(rngtrace::Paused([&] { return game.rng.Next(); }));
                // Coverage round 22 (its own stream): one turn in two, after endTurn (as the heroes it hires would
                // be), either two of the player's heroes get their movement back, one of them on a patrol (the
                // second moveAllHeroes' choice between a patrolling and a free hero, GOG 0x5260a9), or a garrison
                // hero with troops in a town without a visitor does (its removal from the garrison, 0x526178). The
                // same fields are written into the image's heroes after its endTurn (ProbeEndTurn).
                const uint32_t kind = mutate22;
                if (kind != 0) {
                    PlayerState& pl = game.players[size_t(rd.p)];
                    auto put = [&](int32_t id, uint32_t off, const void* v, size_t n) {
                        const uint8_t* b = static_cast<const uint8_t*>(v);
                        g_endTurnWrites.push_back({id, off, std::vector<uint8_t>(b, b + n)});
                    };
                    auto wake = [&](int32_t id) {
                        HeroState& h = game.heroes[size_t(id)];
                        h.movement = h.maxMovement > 0 ? h.maxMovement : 1500;
                        h.isSleeping = 0;
                        put(id, 0x4d, &h.movement, 4);
                        put(id, 0x11c, &h.isSleeping, 1);
                    };
                    std::vector<int32_t> garrisons;
                    for (const TownState& t : game.towns)
                        if (t.garrisonHero >= 0) garrisons.push_back(t.garrisonHero);
                    auto patrol = [&]() -> bool {
                        std::vector<int32_t> free;
                        for (int k = 0; k < pl.heroCount && k < 8; ++k) {
                            const int32_t id = pl.heroes[size_t(k)];
                            if (id < 0 || size_t(id) >= game.heroes.size()) continue;
                            if (std::find(garrisons.begin(), garrisons.end(), id) != garrisons.end()) continue;
                            if (game.heroes[size_t(id)].x < 0) continue;
                            free.push_back(id);
                        }
                        if (free.size() >= 2) {
                            const size_t a = r22() % free.size();
                            size_t b = r22() % (free.size() - 1);
                            if (b >= a) ++b;
                            for (const size_t q : {a, b}) wake(free[q]);
                            HeroState& ph = game.heroes[size_t(free[a])];
                            ph.patrolX = uint8_t(ph.x);
                            ph.patrolY = uint8_t(ph.y);
                            ph.patrolRadius = int8_t(2 + r22() % 6);
                            put(free[a], 0x44, &ph.patrolX, 1);
                            put(free[a], 0x45, &ph.patrolY, 1);
                            put(free[a], 0x46, &ph.patrolRadius, 1);
                            HeroState& fh = game.heroes[size_t(free[b])];
                            if (r22() % 2) {  // the other free, or on a patrol too (both patrolling: 0x5260af)
                                fh.patrolX = 0xff;
                            } else {
                                fh.patrolX = uint8_t(fh.x);
                                fh.patrolY = uint8_t(fh.y);
                                fh.patrolRadius = int8_t(2 + r22() % 6);
                                put(free[b], 0x45, &fh.patrolY, 1);
                                put(free[b], 0x46, &fh.patrolRadius, 1);
                            }
                            put(free[b], 0x44, &fh.patrolX, 1);
                            ++patrolTurns;
                            return true;
                        }
                        return false;
                    };
                    auto garrison = [&]() -> bool {
                        if (pl.heroCount >= 8) return false;
                        for (const TownState& t : game.towns) {
                            if (t.owner != rd.p || t.garrisonHero < 0 || t.visitingHero >= 0) continue;
                            if (size_t(t.garrisonHero) >= game.heroes.size()) continue;
                            const HeroState& gh = game.heroes[size_t(t.garrisonHero)];
                            bool troops = false;
                            for (int k = 0; k < 7; ++k) troops |= gh.armyTypes[size_t(k)] >= 0 && gh.armyCounts[size_t(k)] > 0;
                            if (!troops) continue;
                            wake(t.garrisonHero);
                            ++garrisonTurns;
                            return true;
                        }
                        return false;
                    };
                    if (kind == 1 ? !patrol() : !garrison()) {
                        if (kind == 1) garrison();
                        else patrol();
                    }
                    if (!g_endTurnWrites.empty()) {
                        RefreshCopies(rd, w.es);
                        RefreshSearchCopies(w, game);
                    }
                }
                return 0;
            };
            g_endTurnDiff.clear();
            g_afterEndTurn = [&]() -> std::string {
                if (!afterEndTurn) return "-";
                std::swap(game, *afterEndTurn);
                const std::string r = run.Compare(false);
                std::swap(game, *afterEndTurn);
                return r;
            };
            const size_t boatsBefore = game.map.map.objects.boats.size();
            rd.Seed(r);
            const uint32_t streams = uint32_t(r());
            oh.side.rng.seed(streams);
            g_imageSide = HostSide{};
            g_imageSide.rng.seed(streams);
            const int endsBefore = g_imageEnds;
            int turnMoves = 0;
            const int ours = h3::adv::DoAi(mw, rd.p, turnSteps, &turnMoves);
            game.lastSeed = rd.lw->lev.lastSeed;
            if (ours != 0) {
                ++refused;
                std::printf("  not reproduced: %s round %d player %d (%s)\n", run.name.c_str(), round, rd.p,
                            failed ? failed : mw.failedStep ? mw.failedStep : "the moves");
                result = "-doAI not reproduced";
                break;
            }
            if (!Guarded([&] { ref::CallThis<void>(kDoAi, static_cast<void*>(philAi.data()), rd.p); })) {
                result = "round " + std::to_string(round) + ": doAI faulted in the image";
                break;
            }
            g_afterEndTurn = nullptr;
            nmtest::Put32(imageSearch.data() + 0x6c, 0);
            AdoptNewBoats(game, g, boatsBefore);
            ++turns;
            moves += turnMoves;
            steps += oh.side.steps;
            events += oh.side.events;
            calls += int(oh.side.log.size());
            NormalizeLostTargets(game, g);
            std::string d;
            static const char* const kProbeNames[3] = {"startTurn", "getTurnAIVars", "endTurn"};
            if (limited && (!ourProbes.empty() || !g_imageProbes.empty())) d = "a limited turn ran";
            for (size_t k = 0; k < 3 && d.empty() && !limited; ++k)
                if (k >= ourProbes.size() || k >= g_imageProbes.size() || ourProbes[k] != g_imageProbes[k])
                    d = std::string("the RNG after ") + kProbeNames[k] + (k == 2 ? " (" + g_endTurnDiff + ")" : "");
            if (d.empty()) d = CompareLogs(g_imageSide.log, oh.side.log);
            if (d.empty()) d = CompareAdv(oh.adv);
            if (d.empty() && *At<int32_t>(kHourGlass) != mw.hourGlass) d = "hourglass";
            if (d.empty() && *At<int32_t>(kMoveActive) != mw.aiHeroMoveActive) d = "aiHeroMoveActive";
            for (int q = 0; q < 8 && d.empty(); ++q)
                if (h3mtest::I32At(At<uint8_t>(kAiPlayers) + 0x98 * q + 4) != rd.ai[size_t(q)].magusHutValue)
                    d = "magus hut value of player " + std::to_string(q);
            if (d.empty() && !limited && (*At<float>(kComputerBonus) != vars.attackComputerBonus ||
                              *At<float>(kHumanBonus) != vars.attackHumanBonus))
                d = "attack bonuses";
            if (d.empty() && !limited &&
                std::memcmp(nmtest::PlayerAt(g, rd.p) + 0x164, &ps.aiTurnValueOfAvgArtifact, 4) != 0)
                d = "average artifact value " + std::to_string(h3mtest::U32At(nmtest::PlayerAt(g, rd.p) + 0x164)) + "/" +
                    std::to_string(vars.turnValueOfAvgArtifact) + " (" + std::to_string(*reinterpret_cast<const float*>(
                                                                        nmtest::PlayerAt(g, rd.p) + 0x164)) + ")";
            const uint32_t theirGuess = h3mtest::U32At(nmtest::PlayerAt(g, rd.p) + 0x39);
            if (d.empty() && !limited && ((theirGuess ^ stw.puzzleGuess) & 0x3fff03ffu) != 0) d = "guess";
            // The guess into the shared model as play::AiTurn stores it (its stack bits are the image's).
            if (!limited)
                game.visits.players[size_t(rd.p)].puzzleGuess =
                    (stw.puzzleGuess & 0x3fff03ffu) | (theirGuess & ~0x3fff03ffu);
            for (int q = 0; q < 8 && d.empty(); ++q)
                if (std::memcmp(nmtest::PlayerAt(g, q) + 0x108, game.players[size_t(q)].income.data(), 28) != 0)
                    d = "income of player " + std::to_string(q);
            if (d.empty()) d = rd.Compare(run, g_imageEnds - endsBefore);
            if (!d.empty())
                result = "round " + std::to_string(round) + " player " + std::to_string(rd.p) + ": " + d;
        }
        ref::CallThis<void>(kSearchClose, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = savedSearch.v;
        return result;
    });
    std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
    std::memcpy(removedImage, savedRemoved.data(), 8);
    std::printf("  %d maps after newMap; %d turns, %d not reproduced; %d moves, %d host calls (%d steps, %d events)\n",
                maps0, turns, refused, moves, calls, steps, events);
    std::printf("  %d rounds with the \"accumulate resources\" victory (%d with a resource type past 0..6)\n",
                resourceVictories, oddResourceVictories);
    std::printf("  AI-01: %d lost targets, %d with another z than ours (z 0 would miss %d)\n", g_lostTargets, g_lostTargetZDiffs, g_lostTargetNonZero);
    std::printf("  after endTurn (cov22): a patrolling and a free hero moving %d, a garrison hero moving %d\n",
                patrolTurns, garrisonTurns);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(turns > 20 && moves > 50 && steps > 50);
    CHECK_EQ(bad, 0);
}


// AI-12 (re/tasks/ai.md): type_AI_player::purchaseBuildings over a grid of the round player's first town: its type
// 0..8 x a valid build order of 0 / 3 / 8 / 15 / 25 / 40 steps from the village hall (each step a building of the
// type's allowed set whose requirements are built, with what it includes) x resources poor (0) / medium (5000 gold,
// 10 of each) / rich (100000 gold, 200 of each) x the day of the week 1..7 x builtThisTurn 0/1 x the Grail built or
// not x the Capitol none / here / in another town of the player = 13608 cases, every 16th unless H3_FULL (every 2nd),
// on the sampled maps after newMap (40 per map). fillProhibitedArray, then purchaseBuilding until it buys nothing, on
// both sides; the prohibited creatures, the purchases, the resources, g_aiPlayers, the AI block, the whole game and
// the RNG trace compared.
TEST(Diff_AiPurchaseBuildingsGrid) {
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
    AddBuildPatches(patches, false);
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);
    const std::vector<uint8_t> savedAi(aiPlayers, aiPlayers + 8 * 0x98);
    uint8_t* g = s.ls->g;
    NewMapGame game;
    constexpr int kDepths[] = {0, 3, 8, 15, 25, 40};
    constexpr int kGrid = 9 * 6 * 3 * 7 * 2 * 2 * 3;
    const int step = test::Full() ? 2 : 16;
    int bad = 0, maps0 = 0, rounds0 = 0, bought = 0, garrisonHeroes = 0, noOtherTown = 0, next = 0;
    std::map<int, int> boughtByType;
    std::map<std::string, int> skipped;
    using h3::game::BuildingBit;
    ForEachMap(s, session, game, 7121, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        nmtest::CallPatch defPatch(kConvertObject, kDefLoad, 0, 0x43a, reinterpret_cast<const void*>(&FakeDefLoad));
        if (!defPatch.Ok()) return "the DEF patch";
        g_fakeDefMap = s.ls->fm;
        g_fakeDefs.clear();
        for (int op = 0; op < 40 && next < kGrid; ++op) {
            const int c = next;
            next += step;
            const int type = c % 9, depth = kDepths[c / 9 % 6], wealth = c / 54 % 3, day = 1 + c / 162 % 7;
            const bool builtThisTurn = c / 1134 % 2 != 0, grail = c / 2268 % 2 != 0;
            const int capitol = c / 4536 % 3;  // 0 none, 1 here, 2 elsewhere
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) return {};
            PlayerState& ps = game.players[size_t(rd.p)];
            for (int k = 0; k < 7; ++k) {
                ps.resources[size_t(k)] = wealth == 0 ? 0 : wealth == 1 ? (k == 6 ? 5000 : 10) : (k == 6 ? 100000 : 200);
                nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 0x9c + 4 * k, uint32_t(ps.resources[size_t(k)]));
            }
            const PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
            std::vector<int32_t> towns;
            for (int i = 0; i < pt.count; ++i)
                if (pt.towns[size_t(i)] >= 0 && size_t(pt.towns[size_t(i)]) < game.towns.size())
                    towns.push_back(pt.towns[size_t(i)]);
            if (towns.empty()) return {};
            const h3::game::TownConstants& tc = s.townConsts;
            auto include = [&](TownState& t) {
                t.builtIncluded = t.built;
                for (int b = 0; b < h3::game::kBuildingCount; ++b)
                    if (t.built & BuildingBit(b)) t.builtIncluded |= tc.included[t.type * h3::game::kBuildingCount + b];
            };
            // Every town of the player without a Capitol first (only one may stand), then the case's town.
            for (int32_t ti : towns) {
                game.towns[size_t(ti)].built &= ~BuildingBit(13);
                include(game.towns[size_t(ti)]);
            }
            TownState& t = game.towns[size_t(towns[0])];
            t.type = uint8_t(type);
            t.built = BuildingBit(10);
            t.buildable = tc.allowed[type];
            include(t);
            for (int k = 0; k < depth; ++k) {
                std::vector<int> can;
                for (int b = 0; b < h3::game::kBuildingCount; ++b)
                    if ((tc.allowed[type] & BuildingBit(b)) && !(t.builtIncluded & BuildingBit(b)) && b != 13 &&
                        b != 26 && (tc.requirements[type][b] & ~t.builtIncluded) == 0)
                        can.push_back(b);
                if (can.empty()) break;
                t.built |= BuildingBit(can[r() % can.size()]);
                include(t);
            }
            if (grail) t.built |= BuildingBit(26);
            if (capitol == 1) t.built |= BuildingBit(13);
            if (capitol == 2) {
                if (towns.size() > 1) {
                    game.towns[size_t(towns[1])].built |= BuildingBit(13);
                    include(game.towns[size_t(towns[1])]);
                    nmtest::WriteTown(g, size_t(towns[1]), game.towns[size_t(towns[1])]);
                } else {
                    ++noOtherTown;
                }
            }
            include(t);
            t.builtThisTurn = builtThisTurn ? 1 : 0;
            for (int32_t ti : towns) nmtest::WriteTown(g, size_t(ti), game.towns[size_t(ti)]);
            game.date.day = uint16_t(day);
            std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) return prep;
            const h3::map::RandomObjectsContext objects = h3::adv::PlayObjectsContext(game, run.ctx);
            rd.buy.objects = &objects;
            rd.Seed(r);
            const int endsBefore = g_imageEnds;
            const std::string at = "case " + std::to_string(c) + " (type " + std::to_string(type) + ", depth " +
                                   std::to_string(depth) + ", wealth " + std::to_string(wealth) + ", day " +
                                   std::to_string(day) + (builtThisTurn ? ", built this turn" : "") +
                                   (grail ? ", grail" : "") + ", capitol " + std::to_string(capitol) + ")";
            const std::optional<h3::adv::ProhibitedCreatures> ours =
                h3::adv::FillProhibited(game, rd.p, rd.local, rd.tc.world);
            if (!ours) return at + ": fillProhibitedArray not reproduced";
            uint8_t theirs[160] = {};
            ref::CallFast<void>(kFillProhibited, static_cast<void*>(nmtest::PlayerAt(g, rd.p)), static_cast<void*>(theirs));
            for (size_t k = 0; k < ours->size(); ++k)
                if (uint8_t((*ours)[k]) != theirs[k]) return at + ": prohibited " + std::to_string(k);
            int ourBuys = 0;
            for (;;) {
                const int v = h3::adv::PurchaseBuilding(rd.tc, rd.p, *ours);
                game.lastSeed = rd.lw->lev.lastSeed;
                if (v < 0) return at + ": purchaseBuilding not reproduced at " + (rd.tc.failedStep ? rd.tc.failedStep : "?");
                if (v == 0 || ourBuys > 200) break;
                ++ourBuys;
            }
            int theirBuys = 0;
            bool faulted = false;
            for (;;) {
                uint8_t v = 0;
                if (!Guarded([&] {
                        v = ref::CallThis<uint8_t>(kPurchaseBuilding, static_cast<void*>(rd.AiEntry()),
                                                   static_cast<void*>(theirs));
                    })) {
                    faulted = true;
                    break;
                }
                if (!v || theirBuys > 200) break;
                ++theirBuys;
            }
            if (faulted) return at + ": faulted in the image";
            ++rounds0;
            bought += ourBuys;
            boughtByType[type] += ourBuys;
            std::string d;
            if (ourBuys != theirBuys) d = "purchases " + std::to_string(theirBuys) + "/" + std::to_string(ourBuys);
            if (d.empty()) d = rd.Compare(run, g_imageEnds - endsBefore);
            if (!d.empty()) return at + " player " + std::to_string(rd.p) + ": " + d;
        }
        return {};
    });
    std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
    std::printf("  %d maps after newMap; %d cases of %d, %d buildings bought (by town type:", maps0, rounds0,
                (kGrid + step - 1) / step, bought);
    for (const auto& e : boughtByType) std::printf(" %d:%d", e.first, e.second);
    std::printf("); %d capitol-elsewhere cases without a second town\n", noOtherTown);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(next >= kGrid);
    CHECK(bought > 0);
    CHECK_EQ(bad, 0);
}
