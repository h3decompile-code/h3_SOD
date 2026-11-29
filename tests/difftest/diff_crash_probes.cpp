// Crash probes (re/notes/crash_proof.md): the `crash` rows of re/audit/branch_gaps.csv are blocks of the original
// reached only where the original itself faults on broken data (a hacked map or save). Each probe here builds that
// broken state in the image after newMap (newmap_stand.h) - a -1 inside a player's hero or town list, a hero cell
// whose hero id is -1, a source hero record whose id is -1 - calls the image function under throwcatch::CallGuarded
// and requires an access violation; the coverage run (H3_COVERAGE) records that the crash block itself was reached
// before the fault. Where our port has a direct entry (calculateDemand, fillProhibitedArray, getMapExtraInfo) ours runs
// on the same state and must refuse (no clamping, no skipping of the -1).
// GOG only: the addresses are the GOG exe's (the crash rows are GOG blocks).
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/ai_turn_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/throw_catch.h"
#include "h3/adv/ai_end_turn.h"
#include "h3/adv/ai_player.h"
#include "h3/adv/garrison.h"
#include "h3/adv/ownership.h"
#include "h3/game/heroes.h"
#include "h3/res/gzip.h"
#include "h3/town/market.h"
#include "test.h"

using namespace h3::map;
using h3mtest::At;

namespace {

// GOG addresses (the test skips other builds).
namespace cp {
constexpr uint32_t kCalculateDemand = 0x428740;  // thiscall type_AI_player::calculateDemand()
constexpr uint32_t kStartTurn = 0x4297c0;        // thiscall type_AI_player::startTurn()
constexpr uint32_t kFillProhibited = 0x429d50;   // fastcall fillProhibitedArray(playerData*, bool[145])
constexpr uint32_t kCanTrade = 0x42a580;         // thiscall type_AI_player::canTradeResources(cost, supply, vector&)
constexpr uint32_t kBuildMarkets = 0x42ab40;     // thiscall type_AI_player::buildMarkets(int* supply)
constexpr uint32_t kResourceTrade = 0x42ac20;    // thiscall type_AI_player::doResourceTrade(int* supply)
constexpr uint32_t kPurchaseBuilding = 0x42ae00; // thiscall type_AI_player::purchaseBuilding(bool* prohibited)
constexpr uint32_t kCheckTowns = 0x4280e0;       // thiscall type_town_threat_checker::checkTowns()
constexpr uint32_t kMarkTowns = 0x4282b0;        // thiscall type_town_threat_checker::markTowns(hero*, searchArray*)
constexpr uint32_t kEndTurn = 0x428dd0;          // thiscall type_AI_player::endTurn()
constexpr uint32_t kHireHeroes = 0x431360;       // thiscall type_AI_player::hireHeroes() -> bool
constexpr uint32_t kConsiderHiring = 0x431800;   // fastcall considerHiring(long player, hero* candidate) -> bool
constexpr uint32_t kMarkDanger = 0x42de50;       // fastcall aiMarkDangerZones(hero*, long* dangerZones)
constexpr uint32_t kBuildShip = 0x430f80;        // fastcall aiBuildShip(hero*, x; y, z)
constexpr uint32_t kGrowthValue = 0x432d70;      // thiscall type_creature_growth_artifact::getValue(owner, eq, exact)
constexpr uint32_t kAngelicValue = 0x433130;     // thiscall type_angelic_alliance_artifact::getValue(owner, eq, exact)
constexpr uint32_t kLegionValue = 0x433580;      // thiscall type_statue_of_legion_artifact::getValue(owner, eq, exact)
constexpr uint32_t kValueForPlayer = 0x433aa0;   // fastcall aiGetValueOfArtifact(const type_artifact&, long player)
constexpr uint32_t kCrossoverHero = 0x486590;    // thiscall ScenarioStruct::initializeCrossoverHero(placeholder, hero)
constexpr uint32_t kMapExtraInfo = 0x4fcc30;     // thiscall NewmapCell::getMapExtraInfo()
constexpr uint32_t kFlaggedOwner = 0x40fd20;     // fastcall getFlaggedObjectOwner(NewmapCell*)
constexpr uint32_t kHeroQuickView = 0x416590;    // thiscall advManager::heroQuickView(heroId, x, y, dropShadow)
constexpr uint32_t kVwDrawSprite = 0x5f73b0;     // fastcall vwDrawSprite(CSprite*, NewmapCell*; frame, x, y, z)
constexpr uint32_t kVwScaleFloat = 0x68c6b8;     // float g_viewWorldScaleFloat
constexpr uint32_t kTraitsPtr = 0x6747b0;        // TCreatureTypeTraits* akCreatureTypeTraits (0x74 each)
constexpr uint32_t kBuyArtifacts = 0x5259e0;     // fastcall buyArtifacts(hero*, town*)
constexpr uint32_t kDetermine = 0x526a90;        // fastcall determineHeroToMove(player, u8* isLastHero)
constexpr uint32_t kTurnVars = 0x527960;         // thiscall philAI::getTurnAIVars(int player)
constexpr uint32_t kMerchants = 0x5e9d20;        // doArtifactMerchants()
constexpr uint32_t kFreelancers = 0x5e9ea0;      // fastcall doFreelancersGuild(town*)
constexpr uint32_t kMarketplace = 0x5e9fe0;      // doMarketplace()
constexpr uint32_t kSwapHeroes = 0x5be450;       // thiscall town::swapHeroes()
constexpr uint32_t kCurrentPlayer = 0x69ccb0;    // playerData* g_currentPlayer
constexpr uint32_t kLocalGamePos = 0x69cca8;     // int g_netLocalGamePos
constexpr uint32_t kTownManager = 0x6994fc;      // townManager* g_townManager (+0x38 m_townToView)
constexpr uint32_t kHeroes = 0x21620, kHeroSize = 0x492, kIsDead = 0x1f636, kDifficulty = 0x1f6d8;
constexpr uint32_t kSellRatios = 0x5ece80;       // thiscall TSellCreatureWindow::computeTradeRatios(left, right, int*x3)
constexpr uint32_t kSellRatiosIdiv = 0x5ecf33;   // its `idiv` by the rate (one stack: troops - 1)
constexpr uint32_t kSellRatiosIdiv2 = 0x5ecf50;  // the same with more stacks (troops)
constexpr uint32_t kMarketHero = 0x6aaa78;       // hero* g_marketHero
constexpr uint32_t kMarketCount = 0x6aaa98;      // int g_marketCount
}  // namespace cp

constexpr uint32_t kAccessViolation = 0xC0000005u;

struct Tally {
    int cases = 0, faults = 0, ranThrough = 0, otherFault = 0, oursRefused = 0, oursRan = 0;
    std::map<uint32_t, int> eips;
};

uint8_t* ImageHero(uint8_t* g, int id) { return g + cp::kHeroes + size_t(id) * cp::kHeroSize; }
uint8_t* ImageTownAt(uint8_t* g, int i) { return aiturn::ImageTown(g, size_t(i)); }

}  // namespace

// The -1 probes on the computer player's functions over the test maps (every 8th map, every map with H3_FULL).
TEST(Diff_CrashProbe_NullListIds) {
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(test::OriginalDir());
    if (maps.empty()) SKIP("no maps");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the session");
        return;
    }
    uint8_t* aiPlayers = At<uint8_t>(aiturn::kAiPlayers);
    const std::vector<uint8_t> savedAi(aiPlayers, aiPlayers + 8 * 0x98);
    uint32_t* currentPlayer = At<uint32_t>(cp::kCurrentPlayer);
    int32_t* localPos = At<int32_t>(cp::kLocalGamePos);
    uint32_t* townManager = At<uint32_t>(cp::kTownManager);
    const uint32_t savedCurrent = *currentPlayer, savedTownManager = *townManager;
    const int32_t savedLocal = *localPos;
    uint8_t* g = s.ls->g;
    NewMapGame game;
    std::map<std::string, Tally> tallies;
    int bad = 0, maps0 = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    const size_t step = test::Full() ? 1 : 8;
    for (size_t mi = 0; mi < maps.size() && bad < 10; mi += step) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(false).empty()) continue;
        // A player with towns and heroes, and an enemy of it with a hero slot. The player's first hero must be its own
        // by the hero's record too: the artifact values and aiBuildShip read the lists of the hero's owner, and a map
        // whose list and record disagree (Arrogance, Kingdom for sale (allies)) left the -1 in another player's list.
        int p = -1;
        for (int q = 0; q < 8 && p < 0; ++q)
            if (game.playerTowns[size_t(q)].count > 0 && game.players[size_t(q)].heroCount > 0 &&
                game.players[size_t(q)].heroes[0] >= 0 &&
                size_t(game.players[size_t(q)].heroes[0]) < game.heroes.size() &&
                game.heroes[size_t(game.players[size_t(q)].heroes[0])].owner == q)
                p = q;
        if (p < 0) continue;
        ++maps0;
        std::mt19937 r(uint32_t(mi * 7919 + 11));
        const int hero = game.players[size_t(p)].heroes[0];
        const int town = game.playerTowns[size_t(p)].towns[0];
        uint8_t* pe = nmtest::PlayerAt(g, p);
        uint8_t* ae = aiPlayers + 0x98 * size_t(p);
        // What every probe may change: the players, the hero's and the town's records, the game's flags.
        const std::vector<uint8_t> players0(nmtest::PlayerAt(g, 0), nmtest::PlayerAt(g, 0) + 8 * 0x168);
        const std::vector<uint8_t> hero0(ImageHero(g, hero), ImageHero(g, hero) + cp::kHeroSize);
        const std::vector<uint8_t> town0(ImageTownAt(g, town), ImageTownAt(g, town) + 0x168);
        uint8_t dead0[8];
        std::memcpy(dead0, g + cp::kIsDead, 8);
        const uint8_t difficulty0 = g[cp::kDifficulty];
        const auto restore = [&] {
            std::memcpy(nmtest::PlayerAt(g, 0), players0.data(), players0.size());
            std::memcpy(ImageHero(g, hero), hero0.data(), hero0.size());
            std::memcpy(ImageTownAt(g, town), town0.data(), town0.size());
            std::memcpy(g + cp::kIsDead, dead0, 8);
            g[cp::kDifficulty] = difficulty0;
            std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
            *currentPlayer = savedCurrent;
            *localPos = savedLocal;
            *townManager = savedTownManager;
        };
        auto townMinus = [&](uint8_t* player) { player[0x40] = 0xff; };  // the first of a list of >= 1 towns
        auto heroMinus = [&](uint8_t* player) {                          // the first of a list of >= 1 heroes
            if (int8_t(player[1]) < 1) player[1] = 1;
            nmtest::Put32(player + 8, 0xffffffffu);
        };
        // One image call under CallGuarded: it must fault with an access violation.
        auto image = [&](const std::string& probe, const std::function<void()>& f) {
            Tally& t = tallies[probe];
            ++t.cases;
            const uint32_t code = throwcatch::CallGuarded([&] { f(); });
            if (code == kAccessViolation) {
                ++t.faults;
                ++t.eips[throwcatch::g_faultAt];
            } else if (code == 0) {
                ++t.ranThrough;
                fail(name + ": " + probe + ": the image ran through");
            } else {
                ++t.otherFault;
                fail(name + ": " + probe + ": the image's exception " + std::to_string(code));
            }
            restore();
        };
        auto setAi = [&] {
            const int16_t team = int16_t(p);
            std::memcpy(ae, &team, 2);
        };
        std::array<int32_t, 7> supply{};
        for (int32_t& v : supply) v = int32_t(r() % 50);
        std::array<int32_t, 7> cost{};
        for (int32_t& v : cost) v = int32_t(r() % 20);
        uint32_t vec[4] = {};  // a VC6 std::vector<long> the call never reaches

        // calculateDemand (0x42890a): ours on the same list must refuse.
        {
            PlayerTowns& pt = game.playerTowns[size_t(p)];
            const int8_t saved = pt.towns[0];
            pt.towns[0] = -1;
            h3::adv::AiPlayerState ai;
            ai.team = int16_t(p);
            h3::adv::GrowthWorld gw;
            gw.creatures = &s.db.creatures;
            gw.townConstants = &s.townConsts;
            gw.tables = &s.tables;
            gw.heroes = &game.heroes;
            gw.towns = &game.towns;
            gw.players = &game.players;
            gw.playerTowns = &game.playerTowns;
            gw.body = &game.map.map.body;
            h3::adv::AiPlayerWorld w;
            w.game = &game;
            w.townConstants = &s.townConsts;
            w.costs = &s.db.buildingCosts;
            w.creatures = &s.db.creatures;
            w.growth = &gw;
            Tally& t = tallies["calculateDemand"];
            if (h3::adv::CalculateDemand(ai, w)) {
                ++t.oursRan;
                fail(name + ": calculateDemand: ours ran over the -1");
            } else {
                ++t.oursRefused;
            }
            // fillProhibitedArray (0x429da9): the player's own list.
            const std::optional<h3::adv::ProhibitedCreatures> ours = h3::adv::FillProhibited(game, p, p, w);
            Tally& tf = tallies["fillProhibitedArray own towns"];
            if (ours) {
                ++tf.oursRan;
                fail(name + ": fillProhibitedArray: ours ran over the -1");
            } else {
                ++tf.oursRefused;
            }
            pt.towns[0] = saved;
            // fillProhibitedArray at difficulty 0 with a computer local player off every human team: a human
            // player's list (sumPlayerDwellings of the humans, 0x429efe) or the local player's own (0x429ff2).
            for (int which = 0; which < 2; ++which) {
                NewMapGame& gm = game;
                const auto playersSaved = gm.players;
                const auto townsSaved = gm.playerTowns;
                const int8_t diffSaved = gm.difficulty;
                const auto deadSaved = gm.isDead;
                gm.difficulty = 0;
                for (int q = 0; q < 8; ++q) gm.players[size_t(q)].human = 0;
                int human = -1;
                for (int q = 0; q < 8 && human < 0; ++q) {
                    if (q == p) continue;
                    gm.players[size_t(q)].human = 1;
                    if (!h3::adv::IsHumanAlly(gm, p) && gm.playerTowns[size_t(q)].count > 0)
                        human = q;
                    else
                        gm.players[size_t(q)].human = 0;
                }
                if (human >= 0) {
                    gm.isDead[size_t(human)] = 0;
                    gm.isDead[size_t(p)] = 0;
                    PlayerTowns& lt = gm.playerTowns[size_t(which == 0 ? human : p)];
                    // which 0: the -1 in the human's list (the humans' sums, 0x429efe); which 1: in the local
                    // player's list, the local position on another computer player off every human team (the local
                    // sum, 0x429ff2; the player's own list stays valid for the first loop).
                    int local = p;
                    if (which == 1) {
                        local = -1;
                        for (int q = 0; q < 8 && local < 0; ++q)
                            if (q != p && q != human && gm.playerTowns[size_t(q)].count > 0) {
                                const uint8_t h = gm.players[size_t(q)].human;
                                gm.players[size_t(q)].human = 0;
                                if (!h3::adv::IsHumanAlly(gm, q)) local = q;
                                gm.players[size_t(q)].human = h;
                            }
                    }
                    if (local >= 0) {
                        PlayerTowns& target = which == 0 ? lt : gm.playerTowns[size_t(local)];
                        const int8_t s0 = target.towns[0];
                        target.towns[0] = -1;
                        const char* probe = which == 0 ? "fillProhibitedArray human towns" : "fillProhibitedArray local towns";
                        Tally& tl = tallies[probe];
                        if (h3::adv::FillProhibited(gm, p, local, w)) {
                            ++tl.oursRan;
                            fail(name + ": " + probe + ": ours ran over the -1");
                        } else {
                            ++tl.oursRefused;
                        }
                        // The image: the same players' human flags, the difficulty, the dead flags, the local position.
                        for (int q = 0; q < 8; ++q) nmtest::PlayerAt(g, q)[0xe2] = gm.players[size_t(q)].human;
                        g[cp::kDifficulty] = 0;
                        std::memcpy(g + cp::kIsDead, gm.isDead.data(), 8);
                        *localPos = local;
                        nmtest::PlayerAt(g, which == 0 ? human : local)[0x40] = 0xff;
                        bool prohibited[160] = {};
                        image(probe, [&] {
                            ref::CallFast<void>(cp::kFillProhibited, static_cast<void*>(pe), static_cast<void*>(prohibited));
                        });
                        target.towns[0] = s0;
                    }
                }
                gm.players = playersSaved;
                gm.playerTowns = townsSaved;
                gm.difficulty = diffSaved;
                gm.isDead = deadSaved;
            }
        }
        setAi();
        townMinus(pe);
        image("calculateDemand", [&] { ref::CallThis<void>(cp::kCalculateDemand, static_cast<void*>(ae)); });
        townMinus(pe);
        bool prohibited[160] = {};
        image("fillProhibitedArray own towns", [&] {
            ref::CallFast<void>(cp::kFillProhibited, static_cast<void*>(pe), static_cast<void*>(prohibited));
        });
        // startTurn: the hero list (0x4297f9), then the town list with no heroes (0x42983f).
        setAi();
        heroMinus(pe);
        image("startTurn heroes", [&] { ref::CallThis<void>(cp::kStartTurn, static_cast<void*>(ae)); });
        setAi();
        pe[1] = 0;
        townMinus(pe);
        image("startTurn towns", [&] { ref::CallThis<void>(cp::kStartTurn, static_cast<void*>(ae)); });
        // endTurn: its own town loop (0x428eda) comes after purchaseBuildings' fillProhibitedArray and the garrison
        // purchaser's checkTowns over the same list: the image faults there first (the row is unreachable).
        setAi();
        townMinus(pe);
        image("endTurn", [&] { ref::CallThis<void>(cp::kEndTurn, static_cast<void*>(ae)); });
        // hireHeroes: the recruits' artifacts valued over the player's heroes (the inlined aiGetValueOfArtifact of
        // totalArtifactValue): the first recruit's are valued through the out-of-line game::getHero (0x4317db), the
        // second's inline: its backpack (0x431625) and its body (0x4316dc). Rich, no other computer heroes (the
        // global limit), a recruit with an artifact in its head slot or its first backpack entry.
        for (int variant = 0; variant < 3; ++variant) {
            const bool second = variant > 0, backpack = variant == 2;
            int recruit = -1;
            for (int h = 0; h < h3::game::kHeroCount && recruit < 0; ++h)
                if (int8_t(ImageHero(g, h)[0x22]) < 0 && h != hero) recruit = h;
            if (recruit < 0) break;
            const std::vector<uint8_t> recruit0(ImageHero(g, recruit), ImageHero(g, recruit) + cp::kHeroSize);
            setAi();
            for (int q = 0; q < 8; ++q) nmtest::PlayerAt(g, q)[1] = 0;
            heroMinus(pe);
            nmtest::Put32(pe + 0x9c + 6 * 4, 1000000);
            nmtest::Put32(pe + 0x28, second ? 0xffffffffu : uint32_t(recruit));
            nmtest::Put32(pe + 0x2c, second ? uint32_t(recruit) : 0xffffffffu);
            const uint32_t slot = backpack ? 0x1d4 : 0x12d;
            nmtest::Put32(ImageHero(g, recruit) + slot, uint32_t(7 + r() % 30));
            nmtest::Put32(ImageHero(g, recruit) + slot + 4, 0xffffffffu);
            if (backpack) ImageHero(g, recruit)[0x3d4] = 1;
            image(variant == 0 ? "hireHeroes first recruit" : backpack ? "hireHeroes second recruit backpack" : "hireHeroes second recruit",
                  [&] { ref::CallThis<uint8_t>(cp::kHireHeroes, static_cast<void*>(ae)); });
            std::memcpy(ImageHero(g, recruit), recruit0.data(), recruit0.size());
        }
        // considerHiring: the candidate (the player's own hero: its artifacts valued over valid heroes) against
        // the player's towns (0x431a32); rich, so the gold test does not return first.
        nmtest::Put32(pe + 0x9c + 6 * 4, 1000000);
        townMinus(pe);
        image("considerHiring", [&] { ref::CallFast<uint8_t>(cp::kConsiderHiring, p, static_cast<void*>(ImageHero(g, hero))); });
        // The trades and purchases over the player's towns.
        setAi();
        townMinus(pe);
        image("canTradeResources", [&] {
            ref::CallThis<uint8_t>(cp::kCanTrade, static_cast<void*>(ae), static_cast<const void*>(cost.data()),
                                   static_cast<void*>(supply.data()), static_cast<void*>(vec));
        });
        // buildMarkets returns before its loop without wood income or with a negative wood supply.
        setAi();
        townMinus(pe);
        supply[0] = int32_t(r() % 50);
        nmtest::Put32(pe + 0x108, 1 + r() % 5);
        image("buildMarkets", [&] { ref::CallThis<uint8_t>(cp::kBuildMarkets, static_cast<void*>(ae), static_cast<void*>(supply.data())); });
        setAi();
        townMinus(pe);
        image("doResourceTrade", [&] { ref::CallThis<void>(cp::kResourceTrade, static_cast<void*>(ae), static_cast<void*>(supply.data())); });
        setAi();
        townMinus(pe);
        image("purchaseBuilding towns", [&] { ref::CallThis<uint8_t>(cp::kPurchaseBuilding, static_cast<void*>(ae), static_cast<void*>(prohibited)); });
        // The threat checker and the danger zones: an enemy's hero list (0x428167, 0x42deda).
        int enemy = -1;
        for (int q = 0; q < 8 && enemy < 0; ++q) {
            if (q == p || game.isDead[size_t(q)]) continue;
            const int8_t tp = int8_t(game.map.header.U8(0x0d + size_t(p))), tq = int8_t(game.map.header.U8(0x0d + size_t(q)));
            if (tp != tq) enemy = q;
        }
        if (enemy >= 0) {
            heroMinus(nmtest::PlayerAt(g, enemy));
            const uint32_t obj[2] = {uint32_t(uintptr_t(At<uint8_t>(aiturn::kThreatVtable))), uint32_t(p)};
            image("checkTowns", [&] { ref::CallThis<void>(cp::kCheckTowns, static_cast<void*>(const_cast<uint32_t*>(obj))); });
            // markTowns(enemyHero, search) directly: the checker's own player's towns (0x428302).
            townMinus(pe);
            uint8_t search[0x80] = {};
            image("markTowns", [&] {
                ref::CallThis<void>(cp::kMarkTowns, static_cast<void*>(const_cast<uint32_t*>(obj)),
                                    static_cast<void*>(ImageHero(g, hero)), static_cast<void*>(search));
            });
            heroMinus(nmtest::PlayerAt(g, enemy));
            std::vector<int32_t> zones(size_t(game.map.map.body.underground + 1) * 256 * 256, 0);
            image("aiMarkDangerZones", [&] {
                ref::CallFast<void>(cp::kMarkDanger, static_cast<void*>(ImageHero(g, hero)), static_cast<void*>(zones.data()));
            });
        }
        // The artifact values over the owner's lists.
        {
            uint32_t growth[3] = {0, uint32_t(r() % 7), 1 + uint32_t(r() % 3)};  // vtable (not read), dwelling, bonus
            townMinus(pe);
            image("creature growth getValue", [&] {
                ref::CallThis<int32_t>(cp::kGrowthValue, static_cast<void*>(growth), static_cast<void*>(ImageHero(g, hero)), 0, 0);
            });
            uint32_t angelic[1] = {0};
            heroMinus(pe);
            image("angelic alliance getValue heroes", [&] {
                ref::CallThis<int32_t>(cp::kAngelicValue, static_cast<void*>(angelic), static_cast<void*>(ImageHero(g, hero)), 0, 0);
            });
            pe[1] = 0;
            townMinus(pe);
            image("angelic alliance getValue towns", [&] {
                ref::CallThis<int32_t>(cp::kAngelicValue, static_cast<void*>(angelic), static_cast<void*>(ImageHero(g, hero)), 0, 0);
            });
            townMinus(pe);
            image("statue of legion getValue", [&] {
                ref::CallThis<int32_t>(cp::kLegionValue, static_cast<void*>(angelic), static_cast<void*>(ImageHero(g, hero)), 0, 0);
            });
            int32_t artifact[2] = {int32_t(r() % 140), -1};
            heroMinus(pe);
            image("aiGetValueOfArtifact player", [&] {
                ref::CallFast<int32_t>(cp::kValueForPlayer, static_cast<void*>(artifact), p);
            });
        }
        // aiBuildShip: the owner's towns (getShipyardTown, inlined; 0x430fd6). The owner must not be human.
        nmtest::PlayerAt(g, p)[0xe2] = 0;
        townMinus(pe);
        image("aiBuildShip", [&] {
            ref::CallFast<void>(cp::kBuildShip, static_cast<void*>(ImageHero(g, hero)), int32_t(r() % 36), int32_t(r() % 36), 0);
        });
        // buyArtifacts and determineHeroToMove: g_currentPlayer's / the player's towns (0x525a1d, 0x526bce).
        *currentPlayer = uint32_t(uintptr_t(pe));
        townMinus(pe);
        ImageTownAt(g, town)[4] = uint8_t(r() % 2 ? 2 : 5);  // only a Tower or a Dungeon buys artifacts
        image("buyArtifacts", [&] {
            ref::CallFast<void>(cp::kBuyArtifacts, static_cast<void*>(ImageHero(g, hero)), static_cast<void*>(ImageTownAt(g, town)));
        });
        // determineHeroToMove reads the towns only when no hero can move: no heroes.
        townMinus(pe);
        pe[1] = 0;
        uint8_t isLast = 0;
        image("determineHeroToMove", [&] { ref::CallFast<void*>(cp::kDetermine, p, static_cast<void*>(&isLast)); });
        // getTurnAIVars: g_currentPlayer's heroes (0x527990).
        *currentPlayer = uint32_t(uintptr_t(pe));
        heroMinus(pe);
        uint8_t philAi[64] = {};
        image("getTurnAIVars", [&] { ref::CallThis<void>(cp::kTurnVars, static_cast<void*>(philAi), p); });
        // The market family: countMarkets (inlined) over g_currentPlayer's towns (0x5e9db5, 0x5e9f39, 0x5ea013).
        *currentPlayer = uint32_t(uintptr_t(pe));
        townMinus(pe);
        image("doMarketplace", [&] { ref::CallCdecl<void>(cp::kMarketplace); });
        *currentPlayer = uint32_t(uintptr_t(pe));
        townMinus(pe);
        nmtest::Put32(ImageTownAt(g, town) + 0x10, uint32_t(hero));  // a visiting hero: no "visiting hero only" dialog
        image("doFreelancersGuild", [&] { ref::CallFast<void>(cp::kFreelancers, static_cast<void*>(ImageTownAt(g, town))); });
        *currentPlayer = uint32_t(uintptr_t(pe));
        townMinus(pe);
        nmtest::Put32(ImageTownAt(g, town) + 0x10, uint32_t(hero));
        uint8_t fakeManager[0x40] = {};
        nmtest::Put32(fakeManager + 0x38, uint32_t(uintptr_t(ImageTownAt(g, town))));
        *townManager = uint32_t(uintptr_t(fakeManager));
        image("doArtifactMerchants", [&] { ref::CallCdecl<void>(cp::kMerchants); });
        // oor-recheck (town-ai): town::swapHeroes with a garrison hero whose record's own id (+0x1a) is -1 (a hacked
        // save; the town's garrison index is valid). The visitor leaves the map first (recordHideHero, restoreCell,
        // the player's list), then placeInMap(garrisonHero->m_id): the inlined getHero(-1) arm (GOG 0x5be593) gives
        // NULL and hero::placeInMap (0x4d7900) faults on it. Ours (PlaceHeroInPlay) refuses the -1. Last: the
        // visitor's cell and the play records stay changed for this map.
        {
            const int garrison = (hero + 1) % h3::game::kHeroCount;
            uint8_t* gh = ImageHero(g, garrison);
            const std::vector<uint8_t> garrison0(gh, gh + cp::kHeroSize);
            uint8_t* rt = ImageTownAt(g, town);
            nmtest::Put32(rt + 0x0c, uint32_t(garrison));
            nmtest::Put32(rt + 0x10, uint32_t(hero));
            nmtest::Put32(gh + 0x1a, 0xffffffffu);
            nmtest::Put32(pe + 4, 0xffffffffu);  // the visitor is not the current hero (no advManager latches)
            *currentPlayer = uint32_t(uintptr_t(pe));
            image("town::swapHeroes garrison id -1", [&] { ref::CallThis<void>(cp::kSwapHeroes, static_cast<void*>(rt)); });
            std::memcpy(gh, garrison0.data(), garrison0.size());
            h3::game::TownState& t = game.towns[size_t(town)];
            t.garrisonHero = garrison;
            t.visitingHero = hero;
            game.heroes[size_t(garrison)].id = -1;
            game.players[size_t(p)].currentHero = -1;
            h3::adv::OwnershipContext oc;
            oc.tables = &s.tables;
            oc.townConstants = &s.townConsts;
            oc.localPlayer = p;
            Tally& ts = tallies["town::swapHeroes garrison id -1"];
            if (h3::adv::SwapHeroes(game, town, p, oc) == kNotReproduced) {
                ++ts.oursRefused;
            } else {
                ++ts.oursRan;
                fail(name + ": town::swapHeroes: ours ran over the garrison hero's id -1");
            }
        }
    }
    std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
    *currentPlayer = savedCurrent;
    *localPos = savedLocal;
    *townManager = savedTownManager;
    std::printf("  %d maps\n", maps0);
    for (const auto& e : tallies) {
        const Tally& t = e.second;
        std::printf("  %-36s cases %3d, faults %3d, ran through %d, other %d; ours refused %d, ran %d; EIP",
                    e.first.c_str(), t.cases, t.faults, t.ranThrough, t.otherFault, t.oursRefused, t.oursRan);
        for (const auto& x : t.eips) std::printf(" %08x x%d", x.first, x.second);
        std::printf("\n");
        if (t.cases > 0) CHECK(t.faults > 0);
    }
    CHECK(maps0 > 3);
    CHECK_EQ(bad, 0);
}

// Probes without a map: a hero cell whose hero id is -1 (NewmapCell::getMapExtraInfo, 0x4fcc3f) and a crossover
// source hero whose own id is -1 (ScenarioStruct::initializeCrossoverHero, 0x4865ba).
TEST(Diff_CrashProbe_NullRecords) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    int faults = 0;
    // NewmapCell (0x26 bytes): +0 the extra info, +0x1e the object type (0x22 a hero).
    uint8_t cell[0x40] = {};
    nmtest::Put32(cell, 0xffffffffu);
    nmtest::Put32(cell + 0x1e, 0x22);
    uint32_t code = throwcatch::CallGuarded([&] { ref::CallThis<uint32_t>(cp::kMapExtraInfo, static_cast<void*>(cell)); });
    std::printf("  getMapExtraInfo: exception %08x at %08x\n", code, throwcatch::g_faultAt);
    CHECK_EQ(code, kAccessViolation);
    faults += code == kAccessViolation;
    // initializeCrossoverHero(placeholder, source): the source's id (+0x1a) -1.
    std::vector<uint8_t> self(0x400, 0), placeholder(0x100, 0), source(0x500, 0);
    nmtest::Put32(source.data() + 0x1a, 0xffffffffu);
    code = throwcatch::CallGuarded([&] {
        ref::CallThis<void>(cp::kCrossoverHero, static_cast<void*>(self.data()), static_cast<void*>(placeholder.data()),
                            static_cast<void*>(source.data()));
    });
    std::printf("  initializeCrossoverHero: exception %08x at %08x\n", code, throwcatch::g_faultAt);
    CHECK_EQ(code, kAccessViolation);
    faults += code == kAccessViolation;
    // getFlaggedObjectOwner(cell) of a hero cell -1 (0x40fd3a): getHero(-1) is NULL, getObscuredType reads it.
    code = throwcatch::CallGuarded([&] { ref::CallFast<int32_t>(cp::kFlaggedOwner, static_cast<void*>(cell)); });
    std::printf("  getFlaggedObjectOwner: exception %08x at %08x\n", code, throwcatch::g_faultAt);
    CHECK_EQ(code, kAccessViolation);
    faults += code == kAccessViolation;
    // advManager::heroQuickView(-1) (0x4165bf): the hero's location read through NULL before any window.
    std::vector<uint8_t> adv(0x400, 0);
    code = throwcatch::CallGuarded([&] { ref::CallThis<void>(cp::kHeroQuickView, static_cast<void*>(adv.data()), -1, 100, 100, 0); });
    std::printf("  heroQuickView: exception %08x at %08x\n", code, throwcatch::g_faultAt);
    CHECK_EQ(code, kAccessViolation);
    faults += code == kAccessViolation;
    // vwDrawSprite(icon, hero cell -1, ...) inside the view (0x5f746e): the hero's owner read through NULL.
    {
        float* scale = At<float>(cp::kVwScaleFloat);
        const float saved = *scale;
        *scale = 16.0f;
        uint8_t icon[0x40] = {};
        code = throwcatch::CallGuarded([&] {
            ref::CallFast<void>(cp::kVwDrawSprite, static_cast<void*>(icon), static_cast<void*>(cell), 0, 100, 100, 0);
        });
        *scale = saved;
    }
    std::printf("  vwDrawSprite: exception %08x at %08x\n", code, throwcatch::g_faultAt);
    CHECK_EQ(code, kAccessViolation);
    faults += code == kAccessViolation;
    CHECK_EQ(faults, 5);
}

// getArmyName's "" arm (type < 0 or > g_creatureTypeLast 150) sits after a read of akCreatureTypeTraits[type] in
// the functions of the former crash rows (getMonsterCost, sacrificeValue, the AI value, the sprite name, the struct
// copy). The rows were triaged as reads past a heap table; the table is the exe's static array (GOG 0x6703b8, 150
// records of 0x74, the pointer to it right after at 0x6747b0, then the town creature table), so a type a little past
// 150 or below 0 reads the exe's own data: no fault there. This test pins that layout down for the notes.
TEST(Diff_CrashProbe_TraitsExtent) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    nmtest::Stand s;  // loads crtraits.txt into the image's table as the game's startup does
    if (!s.ok) SKIP("no game data");
    const uint32_t table = *At<uint32_t>(cp::kTraitsPtr);
    std::printf("  akCreatureTypeTraits at %08x (the pointer at %08x)\n", table, cp::kTraitsPtr);
    CHECK_EQ(table, 0x6703b8u);
    CHECK_EQ(table + 150u * 0x74u, cp::kTraitsPtr);  // record 150 starts at the pointer itself
}

// oor-close-siege (re/notes/oor-close-siege.md): the Freelancer's Guild without a marketplace. doFreelancersGuild(town)
// counts g_currentPlayer's marketplaces (a hacked save: the guild's town owned by a player without one, or the current
// player not the town's owner); with 0 the sale efficiency g_creatureSaleEfficency[0] is 0, the ratio market value /
// (cost * 0) infinite, the rate _ftol(inf + 0.5) 0, and computeTradeRatios divides the stack by it (GOG 0x5ecf33 for
// the hero's only stack, 0x5ecf50 with more).
// The image's computeTradeRatios runs on a hero with each creature type 0..149 and each resource under CallGuarded and
// must fault there; ours (town::SellCreatureSelectResource) must return kOriginalFaults on the same state. Counts 1..10
// on the same stacks must run on both sides with the same rates.
TEST(Diff_CrashProbe_GuildNoMarket) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    nmtest::Stand s;  // crtraits.txt in the image's table
    if (!s.ok) SKIP("no game data");
    uint8_t* g = s.ls->g;
    uint8_t* imageHero = ImageHero(g, 0);
    const std::vector<uint8_t> savedHero(imageHero, imageHero + cp::kHeroSize);
    const uint32_t savedMarketHero = *At<uint32_t>(cp::kMarketHero), savedCount = *At<uint32_t>(cp::kMarketCount);
    h3::map::NewMapGame game;
    game.heroes.resize(1);
    h3::town::MarketWorld w;
    w.game = &game;
    w.tables = &s.tables;
    std::mt19937 r(0x5ecf33);
    int faults = 0, otherFaults = 0, oursFaults = 0, ranBoth = 0, mismatch = 0;
    std::map<uint32_t, int> eips;
    const int types = int(std::min<size_t>(150, s.tables.creatures->size()));
    for (int type = 0; type < types; ++type) {
        for (int32_t count = 0; count <= 10; count += type % 5 == 0 ? 1 : 10) {
            const int32_t resource = int32_t(r() % 7);
            h3::game::HeroState h = game.heroes[0];
            for (int k = 0; k < 7; ++k) {
                h.armyTypes[k] = -1;
                h.armyCounts[k] = 0;
            }
            h.armyTypes[0] = type;
            h.armyCounts[0] = int32_t(1 + r() % 500);
            if (r() % 2) {  // a second stack (the getNumArmies arm)
                h.armyTypes[3] = int32_t(r() % 150);
                h.armyCounts[3] = 5;
            }
            game.heroes[0] = h;
            nmtest::WriteHero(imageHero, h);
            *At<uint32_t>(cp::kMarketHero) = uint32_t(uintptr_t(imageHero));
            *At<uint32_t>(cp::kMarketCount) = uint32_t(count);
            int32_t rate = -7, inverted = -7, most = -7;
            uint8_t self[0x100] = {};
            const uint32_t code = throwcatch::CallGuarded([&] {
                ref::CallThis<void>(cp::kSellRatios, static_cast<void*>(self), 0, resource, &rate, &inverted, &most);
            });
            h3::town::Market m;
            m.window = h3::town::kSellCreatureWindow;
            m.count = count;
            m.hero = 0;
            m.selected = 0;
            const int ours = h3::town::SellCreatureSelectResource(m, w, resource);
            oursFaults += ours == h3::town::kOriginalFaults;
            if (code) {
                ++eips[throwcatch::g_faultAt];
                const bool idiv = code == 0xC0000094u &&
                                  (throwcatch::g_faultAt == cp::kSellRatiosIdiv || throwcatch::g_faultAt == cp::kSellRatiosIdiv2);
                faults += idiv;
                otherFaults += !idiv;
                if (ours != h3::town::kOriginalFaults) ++mismatch;
            } else {
                ++ranBoth;
                if (ours != 0 || m.giveQuantity != rate || m.ratioInverted != inverted || m.maxTradeUnits != most) {
                    if (mismatch++ < 8)
                        test::Fail(__FILE__, __LINE__, "type " + std::to_string(type) + " count " + std::to_string(count) +
                                                           ": ours " + std::to_string(ours) + " rate " +
                                                           std::to_string(m.giveQuantity) + " vs " + std::to_string(rate));
                }
            }
        }
    }
    std::memcpy(imageHero, savedHero.data(), savedHero.size());
    *At<uint32_t>(cp::kMarketHero) = savedMarketHero;
    *At<uint32_t>(cp::kMarketCount) = savedCount;
    std::printf("  computeTradeRatios: divide by zero at %08x / 0x5ecf50 %d, other faults %d, ran %d; ours kOriginalFaults %d, "
                "mismatches %d\n", cp::kSellRatiosIdiv, faults, otherFaults, ranBoth, oursFaults, mismatch);
    for (const auto& e : eips) std::printf("    fault at %08x: %d\n", e.first, e.second);
    CHECK(faults >= types);  // every type without a marketplace
    CHECK_EQ(otherFaults, 0);
    CHECK_EQ(oursFaults, faults);
    CHECK_EQ(mismatch, 0);
    CHECK(ranBoth > 0);
}
