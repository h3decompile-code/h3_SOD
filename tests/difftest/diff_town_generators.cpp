// Generators of re/tasks/town-hero.md (TH-G1, TH-G2, ...): systematic grids over the town's game logic on the AI
// turn's stand (ai_turn_stand.h: game::newMap on both sides over the sampled test maps, then a round's state written
// to both games); the image's function and ours run on the same state and the whole game is compared after each case.
#include <numeric>
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/ai_artifact_stand.h"
#include "difftest/ai_turn_stand.h"
#include "difftest/newmap_stand.h"
#include "h3/mod/hdplus.h"
#include "h3/core/random.h"
#include "h3/game/town_data.h"
#include "h3/adv/new_week.h"
#include "h3/town/town_rules.h"
#include "test.h"

// The i-th cell of a sampled walk over a grid of factors: a golden-ratio stride prime to the grid, so that a run of
// consecutive i meets every factor's values and their pairs (a stride near a multiple of a factor's product does not:
// 7919 is -1 modulo 720 and 7920 = 9 x 44 x 20).
static int GoldenCell(int64_t i, int grid) {
    int m = int(grid * 0.6180339887);
    while (std::gcd(m, grid) != 1) ++m;
    return int(i * m % grid);
}

using namespace h3::map;
using h3::game::BuildingBit;
using h3::game::TownState;
using h3mtest::At;

using namespace aiturn;

namespace {

constexpr ref::Addr kBuyBuilding = {0x5bf7c0, 0};     // thiscall town::buyBuilding(b) -> bool (GOG 0x5bf3c0)
constexpr ref::Addr kSetupCastle = {0x460d70, 0};     // thiscall townManager::setupCastle(heroWindow*, isReset)
constexpr ref::Addr kWatchPlayer = {0x6977dc, 0};     // the watched player: whose purse HD+ counts (0x46133e)
constexpr ref::Addr kBroadcast = {0x5ff3a0, 0};       // thiscall heroWindow::broadcastMessage(message&)
constexpr ref::Addr kBuildOrder = {0x694ec0, 0};      // g_castleBuildOrder: u8[18]
constexpr uint32_t kTutorial = 0x1f69d;

// heroWindow::broadcastMessage's messages: codeX (+4), codeY (+8), extra (+0x18).
struct Msg {
    int32_t codeX, codeY, extra;
};
std::vector<Msg> g_messages;
void __fastcall RecordBroadcast(void*, void*, const uint8_t* m) {
    g_messages.push_back({h3mtest::I32At(m + 4), h3mtest::I32At(m + 8), h3mtest::I32At(m + 0x18)});
}

// The hall page of town i (setupCastle) on both sides: the canBuy / canBuild masks, the slot order, each slot's state
// and frame. "" when equal; "-" prefix: ours refused.
std::string CompareHall(nmtest::Stand& s, NewMapGame& game, uint8_t* g, size_t i, int local) {
    const TownState& t = game.towns[i];
    const std::optional<h3::town::HallView> ours = h3::town::SetupHall(t, game, h3::mod::ShownPlayer(local, *At<int32_t>(kWatchPlayer)), s.townConsts, s.db.buildingCosts);
    if (!ours) return "-setupCastle not reproduced";
    std::vector<uint8_t> manager(0x400, 0);
    nmtest::Put32(manager.data() + 0x38, uint32_t(uintptr_t(ImageTown(g, i))));
    nmtest::Put32(manager.data() + 0x1a0, 0x11111111);
    nmtest::Put32(manager.data() + 0x1a8, 0x22222222);
    uint8_t window[0x40] = {};
    g_messages.clear();
    if (!Guarded([&] { ref::CallThis<void>(kSetupCastle, static_cast<void*>(manager.data()), static_cast<void*>(window), 0); }))
        return "setupCastle faulted in the image";
    uint64_t canBuy = 0, canBuild = 0;
    std::memcpy(&canBuy, manager.data() + 0x1a0, 8);
    std::memcpy(&canBuild, manager.data() + 0x1a8, 8);
    if (canBuy != ours->canBuy || canBuild != ours->canBuild) return "setupCastle's masks";
    for (int k = 0; k < ours->count; ++k)
        if (At<uint8_t>(kBuildOrder)[k] != ours->order[size_t(k)]) return "setupCastle's slot " + std::to_string(k);
    for (int k = 0; k < ours->count; ++k) {
        int state = -1, frame = -1;
        for (const Msg& m : g_messages) {
            if (m.codeY == 0x320 + k && m.codeX == 4) state = m.extra;
            if (m.codeY == 0x190 + k && m.codeX == 4) frame = m.extra;
        }
        if (state != ours->state[size_t(k)] || frame != ours->frame[size_t(k)])
            return "setupCastle's slot " + std::to_string(k) + " state " + std::to_string(state) + "/" +
                   std::to_string(ours->state[size_t(k)]) + " frame " + std::to_string(frame) + "/" +
                   std::to_string(ours->frame[size_t(k)]);
    }
    return {};
}

}  // namespace

// TH-G1: town::buyBuilding (GOG 0x5bf3c0, with canBuild, getBuildCost and buildBuilding) of the round player's first
// town over a grid: town type 0..8 x building 0..43 x the state {a requirement missing (or the building not allowed),
// the resources exactly the cost, the cost less 1 (gold: 1) of one resource of the cost (seven slots over the cost's
// resources), plenty} x builtThisTurn 0 / 1 x a variant {none; a visiting hero of the owner (carrying the Grail for
// building 26); the building's special state: the Grail already built (26), another capitol of the player elsewhere
// (13), no boat cell (6), else a garrison hero} x the owner human / computer (tradePlayerResources first, and its
// builtThisTurn refusal) = 47520 cases, every 32nd unless H3_FULL (every 2nd). Compared: the return, the whole game
// (resources, the town's built / builtIncluded / builtThisTurn / mage guild / recruits, the heroes, the map cells),
// g_aiPlayers, checkEndGame's calls, and the hall page afterwards (setupCastle: masks, slot order, states, frames).
TEST(Diff_TownBuyBuildingGrid) {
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
    const uint32_t bounds[] = {0, 0x60, 0x700, 0x800, 0x840, 0x880, 0x91c};
    for (int k = 0; k < 6; ++k)
        patches.Add(kSetupCastle, kBroadcast, bounds[k], bounds[k + 1], reinterpret_cast<const void*>(&RecordBroadcast));
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);
    const std::vector<uint8_t> savedAi(aiPlayers, aiPlayers + 8 * 0x98);
    uint8_t* g = s.ls->g;
    NewMapGame game;
    constexpr int kStates = 10, kVariants = 3;
    constexpr int kGrid = 9 * 44 * kStates * 2 * kVariants * 2;
    const int step = test::Full() ? 2 : 32;
    const int perMap = test::Full() ? 120 : 60;
    int bad = 0, maps0 = 0, cases = 0, bought = 0, refusedByUs = 0, garrisonHeroes = 0, noOther = 0, noHero = 0,
        halls = 0, next = 0;
    std::array<int, kStates> boughtByState{}, byState{};
    std::map<std::string, int> skipped;
    const h3::game::TownConstants& tc = s.townConsts;
    ForEachMap(s, session, game, 8123, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        nmtest::CallPatch defPatch(kConvertObject, kDefLoad, 0, 0x43a, reinterpret_cast<const void*>(&FakeDefLoad));
        if (!defPatch.Ok()) return "the DEF patch";
        g_fakeDefMap = s.ls->fm;
        g_fakeDefs.clear();
        for (int op = 0; op < perMap && next * step < kGrid; ++op) {
            const int c = GoldenCell(next, kGrid);
            ++next;
            const int type = c % 9, b = c / 9 % 44, state = c / 396 % kStates;
            const bool btt = c / 3960 % 2 != 0;
            const int variant = c / 7920 % kVariants;
            const bool human = c / 23760 % 2 == 0;
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) return {};
            PlayerState& ps = game.players[size_t(rd.p)];
            const PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
            std::vector<int32_t> towns;
            for (int i = 0; i < pt.count; ++i)
                if (pt.towns[size_t(i)] >= 0 && size_t(pt.towns[size_t(i)]) < game.towns.size())
                    towns.push_back(pt.towns[size_t(i)]);
            if (towns.empty()) return {};
            auto include = [&](TownState& t) {
                t.builtIncluded = t.built;
                for (int k = 0; k < h3::game::kBuildingCount; ++k)
                    if (t.built & BuildingBit(k)) t.builtIncluded |= tc.included[t.type * h3::game::kBuildingCount + k];
            };
            for (int32_t ti : towns) {  // (no capitol elsewhere unless the case puts one there; both sides)
                game.towns[size_t(ti)].built &= ~BuildingBit(13);
                include(game.towns[size_t(ti)]);
                nmtest::WriteTown(g, size_t(ti), game.towns[size_t(ti)]);
            }
            const int32_t ti = towns[0];
            TownState& t = game.towns[size_t(ti)];
            t.type = uint8_t(type);
            t.buildable = tc.allowed[type] | BuildingBit(26);
            // The building's requirements, closed over theirs, built (with the village hall).
            uint64_t need = tc.requirements[type][b];
            for (int pass = 0; pass < 8; ++pass)
                for (int k = 0; k < h3::game::kBuildingCount; ++k)
                    if (need & BuildingBit(k)) need |= tc.requirements[type][k];
            t.built = BuildingBit(10) | need;
            t.built &= ~BuildingBit(b);
            include(t);
            if (state == 0) {  // a requirement missing (one of them at random), or the building not allowed
                std::vector<int> reqs;
                for (int k = 0; k < h3::game::kBuildingCount; ++k)
                    if (tc.requirements[type][b] & BuildingBit(k)) reqs.push_back(k);
                if (reqs.empty()) {
                    t.buildable &= ~BuildingBit(b);
                } else {
                    const int k = reqs[r() % reqs.size()];
                    t.built &= ~BuildingBit(k);
                    for (int j = 0; j < h3::game::kBuildingCount; ++j)  // and every building that includes it
                        if (tc.included[type * h3::game::kBuildingCount + j] & BuildingBit(k)) t.built &= ~BuildingBit(j);
                    include(t);
                }
            }
            t.builtThisTurn = btt ? 1 : 0;
            t.visitingHero = -1;
            if (t.garrisonHero >= 0 && !(variant == 2 && b != 26 && b != 13 && b != 6)) t.garrisonHero = -1;
            // The other towns of the player without the case's buildings' extras.
            if (b == 26 && variant == 2) t.built |= BuildingBit(26);
            if (b == 13 && variant == 2) {
                if (towns.size() > 1) {
                    TownState& o = game.towns[size_t(towns[1])];
                    o.built |= BuildingBit(13);
                    include(o);
                    nmtest::WriteTown(g, size_t(towns[1]), o);
                } else {
                    ++noOther;
                }
            }
            if (b == 6) t.boatX = variant == 2 ? 0xff : (t.boatX == 0xff ? uint8_t(t.x) : t.boatX);
            if (b == 6 && t.boatX != 0xff && t.boatY == 0xff) t.boatY = t.y;
            include(t);
            // A hero of the owner in no town: the visitor (variant 1) or the garrison (variant 2 of the plain ones).
            const bool wantHero = variant == 1 || (variant == 2 && b != 26 && b != 13 && b != 6 && t.garrisonHero < 0);
            if (wantHero) {
                int32_t hid = -1;
                for (int k = 0; k < ps.heroCount && k < 8 && hid < 0; ++k) {
                    const int32_t h = ps.heroes[size_t(k)];
                    if (h < 0 || size_t(h) >= game.heroes.size()) continue;
                    bool used = false;
                    for (const TownState& o : game.towns) used |= o.garrisonHero == h || o.visitingHero == h;
                    if (!used) hid = h;
                }
                if (hid < 0) {
                    ++noHero;
                } else if (variant == 1) {
                    t.visitingHero = hid;
                    if (b == 26) {  // the Grail carried
                        h3::game::HeroState& h = game.heroes[size_t(hid)];
                        if (h.backpackCount < h3::game::kBackpackSize) {
                            h.backpack[h.backpackCount] = {2, -1};
                            ++h.backpackCount;
                            nmtest::WriteHero(nmtest::HeroAt(g, hid), h);
                        }
                    }
                } else if (!game.heroes[size_t(hid)].isVisible) {
                    t.garrisonHero = hid;
                }
            }
            nmtest::WriteTown(g, size_t(ti), t);
            // The owner's resources: plenty, or the cost exactly / one short of one resource.
            ps.human = human ? 1 : 0;
            nmtest::PlayerAt(g, rd.p)[0xe2] = uint8_t(ps.human);
            const std::optional<h3::game::ResourceCost> cost = h3::game::BuildCost(t, b, s.db.buildingCosts, &tc);
            if (!cost) return "case " + std::to_string(c) + ": BuildCost refused";
            std::vector<int> inCost;
            for (int k = 0; k < 7; ++k)
                if (cost->r[k] > 0) inCost.push_back(k);
            for (int k = 0; k < 7; ++k) {
                int32_t v = state == 9 || state == 0 ? cost->r[k] + int32_t(r() % (k == 6 ? 20000u : 30u)) : cost->r[k];
                if (state >= 2 && state <= 8 && !inCost.empty() && inCost[size_t(state - 2) % inCost.size()] == k) v -= 1;
                ps.resources[size_t(k)] = v;
                nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 0x9c + 4 * k, uint32_t(v));
            }
            game.tutorial = false;
            g[kTutorial] = 0;
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) return prep;
            const h3::map::RandomObjectsContext objects = h3::adv::PlayObjectsContext(game, run.ctx);
            rd.buy.objects = &objects;
            rd.Seed(r);
            const int endsBefore = g_imageEnds;
            const std::string at = "case " + std::to_string(c) + " (type " + std::to_string(type) + ", building " +
                                   std::to_string(b) + ", state " + std::to_string(state) +
                                   (btt ? ", built this turn" : "") + ", variant " + std::to_string(variant) +
                                   (human ? ", human" : ", computer") + ")";
            bool ours = false;
            const int v = h3::adv::BuyBuilding(game, ti, b, rd.buy, ours);
            game.lastSeed = rd.lw->lev.lastSeed;
            if (v != 0) {
                ++refusedByUs;
                return "-" + std::string("buyBuilding not reproduced");
            }
            uint8_t theirs = 0;
            if (!Guarded([&] { theirs = ref::CallThis<uint8_t>(kBuyBuilding, static_cast<void*>(ImageTown(g, size_t(ti))), b); }))
                return at + ": faulted in the image";
            ++cases;
            ++byState[size_t(state)];
            if ((theirs != 0) != ours) return at + ": bought " + std::to_string(theirs) + "/" + std::to_string(ours);
            bought += ours;
            boughtByState[size_t(state)] += ours;
            std::string d = rd.Compare(run, g_imageEnds - endsBefore);
            if (!d.empty()) return at + " player " + std::to_string(rd.p) + ": " + d;
            d = CompareHall(s, game, g, size_t(ti), rd.local);
            if (!d.empty() && d[0] == '-') {
                ++skipped[d.substr(1)];
            } else if (!d.empty()) {
                return at + ": " + d;
            } else {
                ++halls;
            }
        }
        return {};
    });
    std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
    std::printf("  %d maps after newMap; %d cases of %d, %d bought (by state:", maps0, cases, (kGrid + step - 1) / step,
                bought);
    for (int k = 0; k < kStates; ++k) std::printf(" %d/%d", boughtByState[size_t(k)], byState[size_t(k)]);
    std::printf("), %d hall pages equal; %d refused by us; %d capitol-elsewhere cases without a second town, %d "
                "without a free hero\n", halls, refusedByUs, noOther, noHero);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(next * step >= kGrid);
    // (state 0 can still buy: a requirement the type's table also meets through another building - both sides agree)
    CHECK(bought > 0 && boughtByState[1] > 0 && boughtByState[9] > 0);
    CHECK_EQ(refusedByUs, 0);
    CHECK_EQ(bad, 0);
}

namespace {

constexpr ref::Addr kGrowthRate = {0x5bff60, 0};        // thiscall town::getGrowthRate(short) -> short
constexpr ref::Addr kIncreasePopulation = {0x5c01d0, 0};  // thiscall town::increasePopulation(c1, c2, bonus) (GOG 0x5bfdd0)
constexpr ref::Addr kPerMonth = {0x4c8c00, 0};          // thiscall game::perMonth()
constexpr ref::Addr kCompleteDraw = {0x40f7d0, 0};      // thiscall advManager::completeDraw(bool)
constexpr ref::Addr kWeekType = {0x6977a0, 0};
constexpr ref::Addr kWeekCreature = {0x69844c, 0};
constexpr ref::Addr kMonthType = {0x698884, 0};
constexpr ref::Addr kMonthCreature = {0x697798, 0};
constexpr int kImp = 42, kFamiliar = 43;

int g_monthDraws = 0;
void __fastcall NoMonthDraw(void*, void*, int) { ++g_monthDraws; }

h3::adv::GrowthWorld GrowthWorldOf(nmtest::Stand& s, NewMapGame& game) {
    h3::adv::GrowthWorld w;
    w.creatures = &s.db.creatures;
    w.townConstants = &s.townConsts;
    w.tables = &s.tables;
    w.game = h3::model::GameOf(game);
    w.body = &game.map.map.body;
    return w;
}

// A town of the grid: type, the case's dwelling level built (upgraded or not), the other dwellings at random, the
// fort level 0..3 (none, fort, citadel, castle), the type's horde buildings, the grail, dwellingBonus (external
// dwellings of the level's creature) and the level's stock.
void GrowthTown(nmtest::Stand& s, TownState& t, int type, int level, bool upgraded, int fort, bool horde, bool grail,
                int external, int16_t stock, std::mt19937& r) {
    const h3::game::TownConstants& tc = s.townConsts;
    t.type = uint8_t(type);
    t.built = BuildingBit(10);
    for (int k = 0; k < 7; ++k) {
        if (k == level || r() % 2) t.built |= BuildingBit(30 + k);
        if ((k == level && upgraded) || (k != level && r() % 3 == 0)) t.built |= BuildingBit(37 + k);
    }
    if (fort > 0) t.built |= BuildingBit(6 + fort);  // 7 fort, 8 citadel, 9 castle
    if (horde)
        for (int b : {18, 19, 24, 25})
            if (tc.allowed[type] & BuildingBit(b)) t.built |= BuildingBit(b);
    if (grail) t.built |= BuildingBit(26);
    t.builtIncluded = t.built;
    for (int k = 0; k < h3::game::kBuildingCount; ++k)
        if (t.built & BuildingBit(k)) t.builtIncluded |= tc.included[type * h3::game::kBuildingCount + k];
    for (int k = 0; k < h3::game::kTownCreatureCount; ++k) {
        t.recruits[k] = int16_t(r() % 40);
        t.dwellingBonus[k] = int32_t(r() % 3 == 0 ? r() % 3 : 0);
    }
    t.recruits[level] = stock;
    t.recruits[level + 7] = stock;
    t.dwellingBonus[level] = external;
    t.dwellingBonus[level + 7] = external;
}

}  // namespace

// TH-G2 (growth): town::increasePopulation (GOG 0x5bfdd0, with getGrowthRate) over a grid: town type 0..8 x the
// dwelling level 0..6 x upgraded or not x the fort level (none / fort / citadel / castle) x the type's horde buildings
// or not x the grail or not x 0..3 external dwellings of the level's creature x the week {normal; a week of the
// level's creature; the Inferno grail's week of the imp (imp and familiar, the imp's growth); a week of another
// creature} x the level's stock {0, 1, 32760} = 48384 cases on the sampled maps' towns (owned and neutral), every 4th
// unless H3_FULL; then game::perMonth with the month forced by the seed (normal, a month of the town's level
// creature: doubling, plague; also after the imp's week) over type x level x month x stock = 756 cases, every 4th
// unless H3_FULL. Compared: getGrowthRate of levels 0..14 before, every town after increasePopulation; the whole game,
// the week / month globals and the RNG after perMonth.
TEST(Diff_TownGrowthGrid) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    nmtest::CallPatch drawPatch(kPerMonth, kCompleteDraw, 0x300, 0x378, reinterpret_cast<const void*>(&NoMonthDraw));
    if (!session.Ok() || !drawPatch.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    nmtest::Saved<int32_t> weekType(kWeekType), weekCreature(kWeekCreature), monthType(kMonthType),
        monthCreature(kMonthCreature);
    uint8_t* g = s.ls->g;
    NewMapGame game;
    constexpr int kGrid = 9 * 7 * 2 * 4 * 2 * 2 * 4 * 4 * 3;
    constexpr int kMonthGrid = 9 * 7 * 4 * 3;
    const int step = test::Full() ? 1 : 4, monthStep = test::Full() ? 1 : 4;
    const int perMap = test::Full() ? 4000 : 1500, monthsPerMap = test::Full() ? 40 : 12;
    const int16_t stocks[3] = {0, 1, 32760};
    int bad = 0, maps0 = 0, cases = 0, months = 0, growthCalls = 0, next = 0, nextMonth = 0, neutral = 0,
        wrapped = 0, notFound = 0;
    std::map<int, int> monthTypes;
    std::map<std::string, int> skipped;
    const int16_t impGrow = int16_t(s.db.creatures[kImp].grow);
    ForEachMap(s, session, game, 9311, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        if (game.towns.empty()) return {};
        const h3::adv::GrowthWorld gw = GrowthWorldOf(s, game);
        for (int op = 0; op < perMap && next * step < kGrid; ++op) {
            const int c = GoldenCell(next, kGrid);
            ++next;
            const int type = c % 9, level = c / 9 % 7;
            const bool upgraded = c / 63 % 2 != 0;
            const int fort = c / 126 % 4;
            const bool horde = c / 504 % 2 != 0, grail = c / 1008 % 2 != 0;
            const int external = c / 2016 % 4, week = c / 8064 % 4;
            const int16_t stock = stocks[c / 32256 % 3];
            const size_t ti = size_t(c) % game.towns.size();
            TownState& t = game.towns[ti];
            GrowthTown(s, t, type, level, upgraded, fort, horde, grail, external, stock, r);
            // (most map towns start neutral: one in four made neutral, the others given a player)
            t.owner = r() % 4 == 0 ? -1 : int8_t(r() % 8);
            neutral += t.owner < 0;
            nmtest::WriteTown(g, ti, t);
            const int32_t levelCreature = h3::game::kTownCreatures[type][level + (upgraded ? 7 : 0)];
            int32_t c1 = -1, c2 = -1, bonus = 5;
            if (week == 1) c1 = levelCreature;
            if (week == 2) {
                c1 = kImp;
                c2 = kFamiliar;
                bonus = impGrow;
            }
            if (week == 3) c1 = h3::game::kTownCreatures[(type + 1) % 9][level];
            const std::string at = "case " + std::to_string(c) + " (town " + std::to_string(ti) + " type " +
                                   std::to_string(type) + " level " + std::to_string(level) +
                                   (upgraded ? " upgraded" : "") + " fort " + std::to_string(fort) +
                                   (horde ? " horde" : "") + (grail ? " grail" : "") + " external " +
                                   std::to_string(external) + " week " + std::to_string(week) + " stock " +
                                   std::to_string(stock) + (t.owner < 0 ? " neutral" : "") + ")";
            for (int l = 0; l <= 14; ++l) {
                const std::optional<int16_t> ours = h3::adv::GrowthRate(t, l, gw);
                if (!ours) return "-getGrowthRate not reproduced";
                const int16_t theirs = int16_t(ref::CallThis<uint32_t>(kGrowthRate, static_cast<void*>(ImageTown(g, ti)), l));
                ++growthCalls;
                if (theirs != *ours)
                    return at + ": getGrowthRate " + std::to_string(l) + " " + std::to_string(theirs) + "/" +
                           std::to_string(*ours);
            }
            if (h3::adv::IncreasePopulation(t, c1, c2, bonus, gw) != 0) return "-increasePopulation not reproduced";
            if (!Guarded([&] {
                    ref::CallThis<void>(kIncreasePopulation, static_cast<void*>(ImageTown(g, ti)), c1, c2, bonus);
                }))
                return at + ": increasePopulation faulted in the image";
            ++cases;
            wrapped += t.recruits[level] < 0 || t.recruits[level + 7] < 0;
            const std::string d = nmtest::CompareTowns(g, game.towns);
            if (!d.empty()) return at + ": " + d;
        }
        // perMonth with the month forced through the seed.
        h3::adv::WeekContext wc;
        wc.game = &run.ctx;
        int ourDraws = 0;
        wc.completeDraw = [&ourDraws] { ++ourDraws; };
        for (int op = 0; op < monthsPerMap && nextMonth * monthStep < kMonthGrid; ++op) {
            const int c = GoldenCell(nextMonth, kMonthGrid);
            ++nextMonth;
            const int type = c % 9, level = c / 9 % 7, month = c / 63 % 4;
            const int16_t stock = stocks[c / 252 % 3];
            const size_t ti = size_t(c) % game.towns.size();
            TownState& t = game.towns[ti];
            GrowthTown(s, t, type, level, false, int(r() % 4), r() % 2 != 0, false, int(r() % 4), stock, r);
            if (month == 3) {  // after the imp's week: an Inferno grail somewhere
                game.weekType = 2;
                game.weekCreature = kImp;
            } else {
                game.weekType = int32_t(r() % 2);
                game.weekCreature = int32_t(r() % 145);
            }
            for (size_t i = 0; i < game.towns.size(); ++i) nmtest::WriteTown(g, i, game.towns[i]);
            *At<int32_t>(kWeekType) = game.weekType;
            *At<int32_t>(kWeekCreature) = game.weekCreature;
            *At<int32_t>(kMonthType) = game.monthType;
            *At<int32_t>(kMonthCreature) = game.monthCreature;
            game.date.day = 1;
            game.date.week = 1;
            std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
            // The seed: month 0 normal (roll 1..5), 1 a month of the level's creature (6..9 and that creature), 2 the
            // plague (10), 3 any roll (the imp's month).
            const int32_t want = h3::game::kTownCreatures[type][level];
            uint32_t seed = uint32_t(r());
            bool found = month == 3;
            for (int tries = 0; tries < 200000 && !found; ++tries, ++seed) {
                h3::Random tmp;
                tmp.Seed(seed);
                const int roll = tmp.Range(1, 10);
                if (month == 0) found = roll <= 5;
                if (month == 2) found = roll == 10;
                if (month == 1 && roll >= 6 && roll <= 9)
                    found = h3::adv::kMonthCreatures[size_t(tmp.Range(0, 11))] == want;
            }
            if (!found) {
                ++notFound;  // a creature no month doubles (kMonthCreatures holds a few of each town)
                seed = uint32_t(r());
            }
            ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
            game.rng.Seed(seed);
            const std::string at = "month case " + std::to_string(c) + " (town " + std::to_string(ti) + " type " +
                                   std::to_string(type) + " level " + std::to_string(level) + " month " +
                                   std::to_string(month) + " stock " + std::to_string(stock) + ")";
            ourDraws = 0;
            const int drawsBefore = g_monthDraws;
            if (h3::adv::PerMonth(game, wc) != 0) {
                ++skipped[std::string("perMonth not reproduced at ") + (wc.failedStep ? wc.failedStep : "?")];
                return "-";
            }
            if (!Guarded([&] { ref::CallThis<void>(kPerMonth, static_cast<void*>(g)); }))
                return at + ": perMonth faulted in the image";
            ++months;
            ++monthTypes[game.monthType];
            std::string d = run.Compare(false);
            if (*At<int32_t>(kMonthType) != game.monthType || *At<int32_t>(kMonthCreature) != game.monthCreature)
                d += " the month globals";
            if (g_monthDraws - drawsBefore != 1 || ourDraws != 1) d += " completeDraw";
            if (!d.empty()) return at + ": " + d;
        }
        return {};
    });
    std::printf("  %d maps after newMap; %d growth cases of %d (%d neutral, %d stocks past 32767), %d getGrowthRate; "
                "%d months of %d (types:", maps0, cases, (kGrid + step - 1) / step, neutral, wrapped, growthCalls, months,
                (kMonthGrid + monthStep - 1) / monthStep);
    for (const auto& e : monthTypes) std::printf(" %d:%d", e.first, e.second);
    std::printf("), %d forced months without a seed\n", notFound);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(next * step >= kGrid && nextMonth * monthStep >= kMonthGrid);
    // SoD_SP's DisablePlague: no plague (the imp's month stays a month of a creature with DisableDoubleGrowth too).
    const size_t types = 3u - h3::mod::SodSp(&h3::mod::Options::SodSp::disablePlague);
    CHECK_EQ(monthTypes.size(), types);
    CHECK_EQ(bad, 0);
}
