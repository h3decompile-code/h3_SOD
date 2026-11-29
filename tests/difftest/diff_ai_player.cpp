// Diff test of the computer player's bookkeeping (h3/adv/ai_player.*): on the test maps game::newMap runs on both
// sides (newmap_stand.h) and, when both hold the same game, a few rounds follow with a random player whose towns get
// random recruits, buildings, legal buildings and boat cells, random resources and income, a random day and tutorial
// flag: type_AI_player::calculateReserve and calculateDemand of that player (g_aiPlayers) run on both sides; the
// reserve, supply, demand and resource values, the player's AI block (+0x128, +0x160) and the towns must match.
// town::getBuildableMask of every town is compared on the way.
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/newmap_stand.h"
#include "h3/adv/ai_player.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::map;
using h3::game::TownState;
using h3mtest::At;

namespace {

constexpr ref::Addr kAiPlayers = {0x6929a0, 0};     // g_aiPlayers: type_AI_player[8] (0x98)
constexpr ref::Addr kReserve = {0x429ad0, 0};       // thiscall type_AI_player::calculateReserve()
constexpr ref::Addr kDemand = {0x428740, 0};        // thiscall type_AI_player::calculateDemand()
constexpr ref::Addr kBuildableMask = {0x5c1320, 0};  // thiscall town::getBuildableMask() -> __int64
constexpr ref::Addr kEfficiency = {0x678344, 0};    // float[11]
constexpr ref::Addr kMarketValues = {0x68c4d2, 0};  // u16[7]: GOG 0x68c482 (getMarketValue reads 0x68c480 + 2 + 2r)
constexpr ref::Addr kMagusHut = {0x429910, 0};      // fastcall findMagusHutValue(player, exploreMode)
constexpr ref::Addr kVisibilityValues = {0x6925fc, 0};  // g_aiEventVisibilityValues: i32[232]
constexpr uint32_t kTutorial = 0x1f69d;

template <class F>
bool Guarded(F f) {
    __try {
        f();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint8_t* ImageTown(uint8_t* g, size_t i) {
    return const_cast<uint8_t*>(h3mtest::Ptr(g + nmtest::nm::kTowns + 4)) + i * h3::game::kTownStateSize;
}

void PutAi(uint8_t* e, const h3::adv::AiPlayerState& a) {
    std::memcpy(e, &a.team, 2);
    std::memcpy(e + 4, &a.magusHutValue, 4);
    std::memcpy(e + 8, a.reservedFunds.data(), 28);
    std::memcpy(e + 0x24, a.resourceSupply.data(), 28);
    std::memcpy(e + 0x40, a.resourceDemand.data(), 28);
    std::memcpy(e + 0x60, a.resourceValue.data(), 56);
}

std::string CompareAi(const uint8_t* e, const h3::adv::AiPlayerState& a) {
    if (std::memcmp(e + 8, a.reservedFunds.data(), 28) != 0) return "reserved funds";
    if (std::memcmp(e + 0x24, a.resourceSupply.data(), 28) != 0) return "supply";
    if (std::memcmp(e + 0x40, a.resourceDemand.data(), 28) != 0) return "demand";
    if (std::memcmp(e + 0x60, a.resourceValue.data(), 56) != 0) return "resource values";
    return {};
}

}  // namespace

TEST(Diff_AiPlayerReserveDemand) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    CHECK(std::memcmp(At<float>(kEfficiency), h3::adv::kTradingPostEfficiency.data(), 44) == 0);
    for (int r = 0; r < 7; ++r) CHECK_EQ(int(At<uint16_t>(kMarketValues)[r]), h3::adv::kMarketValues[size_t(r)]);
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);
    const std::vector<uint8_t> savedAi(aiPlayers, aiPlayers + 8 * 0x98);
    // g_aiEventVisibilityValues as the game's startup leaves it (the stand does not run the static initializers).
    int32_t* visibility = At<int32_t>(kVisibilityValues);
    const std::vector<int32_t> savedVisibility(visibility, visibility + 232);
    {
        static const int32_t pairs[] = {2,   1,  4,   100, 5,   200, 6,   400, 8,   100, 10,  500, 11,  1,  12,  10,
                                        13,  1000, 14, 1, 15, 1,   16,  10,  17,  10,  20,  10,  22,  1,  23,  100,
                                        24,  10, 25,  10,  28,  1,   29,  5,   30,  1,   31,  1,   32,  100, 35, 1,
                                        36,  1000, 37, 200, 38, 1,  39,  1,   41,  400, 42,  10,  43,  50, 45,  100,
                                        47,  50, 48,  10,  49,  10,  51,  100, 52,  1,   53,  20,  55,  10, 56,  1,
                                        57,  10, 58,  100, 60,  100, 61,  100, 62,  200, 63,  10,  64,  1,  78,  10,
                                        79,  10, 81,  20,  82,  10,  83,  10,  84,  10,  85,  10,  86,  10, 88,  10,
                                        89,  10, 90,  10,  93,  10,  94,  10,  96,  1,   98,  200, 100, 50, 101, 20,
                                        102, 100, 104, 50, 105, 1,   106, 1,   107, 50,  108, 10,  109, 10, 110, 1,
                                        111, 50, 112, 10,  113, 50};
        std::fill(visibility, visibility + 232, 0);
        for (size_t i = 0; i + 1 < std::size(pairs); i += 2) visibility[pairs[i]] = pairs[i + 1];
    }
    h3mtest::LoadMapStand& ls = *s.ls;
    uint8_t* g = ls.g;

    NewMapGame game;
    int bad = 0, maps0 = 0, calls = 0, refused = 0, masks = 0, magus = 0, magusNonzero = 0, withTowns = 0, reserved = 0, overDemand = 0;
    std::map<std::string, int> skipped;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan) {
            ++skipped["newMap not run"];
            continue;
        }
        if (!run.Compare(true).empty()) {
            ++skipped["newMap differs"];
            continue;
        }
        ++maps0;
        std::mt19937 r(uint32_t(mi * 3301 + 5));
        std::string where;
        for (int round = 0; round < 4 && where.empty(); ++round) {
            const int p = int(r() % 8);
            // The player's towns and the rest of the towns (getBuildableMask is compared for all).
            for (size_t i = 0; i < game.towns.size(); ++i) {
                TownState& t = game.towns[i];
                if (r() % 2) {
                    for (int16_t& n : t.recruits) n = int16_t(r() % 3 == 0 ? 0 : r() % 4 == 0 ? int(r() % 400) - 50 : r() % 30);
                    t.built = (uint64_t(r()) << 32 | r()) & (uint64_t(r()) << 32 | r()) & 0xfffffffffffull;
                    t.builtIncluded = t.built | ((uint64_t(r()) << 32 | r()) & 0xfffffffffffull & (uint64_t(r()) << 32));
                    // Legal buildings of the town's type (the costs of the others are past the tables).
                    if (r() % 3 == 0 && t.type < h3::game::kTownTypeCount)
                        t.buildable = (uint64_t(r()) << 32 | r()) & s.townConsts.allowed[t.type];
                    if (r() % 4 == 0) t.boatX = uint8_t(r() % 2 ? 0xff : r() % 100);
                }
                nmtest::WriteTown(g, i, t);
            }
            PlayerState& ps = game.players[size_t(p)];
            for (int k = 0; k < 7; ++k) {
                ps.resources[size_t(k)] = int32_t(r() % (k == 6 ? 60000 : 60)) - (r() % 10 == 0 ? 30 : 0);
                ps.income[size_t(k)] = int32_t(r() % (k == 6 ? 4000 : 6));
            }
            nmtest::WritePlayers(g, game);
            for (int k = 0; k < 7; ++k) std::memcpy(nmtest::PlayerAt(g, p) + 0x108 + 4 * k, &ps.income[size_t(k)], 4);
            game.date.day = uint16_t(1 + r() % 7);
            std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
            game.tutorial = r() % 6 == 0;
            g[kTutorial] = uint8_t(game.tutorial);
            withTowns += game.playerTowns[size_t(p)].count > 0;

            // getBuildableMask of every owned town.
            for (size_t i = 0; i < game.towns.size() && where.empty(); ++i) {
                const TownState& t = game.towns[i];
                if (t.owner < 0 || t.owner >= 8) continue;
                const std::optional<uint64_t> ours = h3::adv::BuildableMask(t, game, s.townConsts);
                if (!ours) {
                    ++skipped["getBuildableMask not reproduced"];
                    continue;
                }
                const uint64_t theirs = ref::CallThis<uint64_t>(kBuildableMask, static_cast<void*>(ImageTown(g, i)));
                ++masks;
                if (theirs != *ours) where = name + ": getBuildableMask of town " + std::to_string(i);
            }
            if (!where.empty()) break;

            // findMagusHutValue of the player.
            {
                const bool explore = r() % 2 == 0;
                const std::optional<int32_t> ours = h3::adv::FindMagusHutValue(p, explore, game);
                if (!ours) {
                    ++skipped["findMagusHutValue not reproduced"];
                } else {
                    const int32_t theirs = ref::CallFast<int32_t>(kMagusHut, p, int(explore));
                    ++magus;
                    magusNonzero += *ours != 0;
                    if (theirs != *ours)
                        where = name + ": findMagusHutValue " + std::to_string(theirs) + "/" + std::to_string(*ours);
                }
            }
            if (!where.empty()) break;

            h3::adv::AiPlayerState ai;
            ai.team = int16_t(p);
            for (int k = 0; k < 7; ++k) {  // stale values the functions overwrite
                ai.reservedFunds[size_t(k)] = int32_t(r() % 100);
                ai.resourceValue[size_t(k)] = double(r() % 1000) / 7.0;
            }
            uint8_t* ae = aiPlayers + 0x98 * size_t(p);
            PutAi(ae, ai);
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
            const bool ok = h3::adv::CalculateReserve(ai, w) && h3::adv::CalculateDemand(ai, w);
            if (!ok) {
                ++refused;
                ++skipped["reserve or demand not reproduced"];
                std::printf("  not reproduced: %s round %d player %d\n", name.c_str(), round, p);
                break;
            }
            const bool ran = Guarded([&] {
                ref::CallThis<void>(kReserve, static_cast<void*>(ae));
                ref::CallThis<void>(kDemand, static_cast<void*>(ae));
            });
            ++calls;
            if (!ran) {
                where = name + ": round " + std::to_string(round) + " faulted in the image";
                break;
            }
            for (int k = 0; k < 7; ++k) {
                reserved += ai.reservedFunds[size_t(k)] > 0;
                overDemand += ai.resourceDemand[size_t(k)] > ai.resourceSupply[size_t(k)];
            }
            std::string d = CompareAi(ae, ai);
            const uint8_t* pe = nmtest::PlayerAt(g, p);
            if (d.empty() && std::memcmp(pe + 0x128, ps.aiResourceValue.data(), 56) != 0) d = "player's resource values";
            if (d.empty() && std::memcmp(pe + 0x160, &ps.aiAverageResourceValue, 4) != 0) d = "player's average value";
            if (d.empty()) d = nmtest::CompareTowns(g, game.towns);
            if (!d.empty()) where = name + ": round " + std::to_string(round) + " player " + std::to_string(p) + ": " + d;
        }
        if (!where.empty()) fail(where);
    }
    std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
    std::copy(savedVisibility.begin(), savedVisibility.end(), visibility);
    std::printf("  findMagusHutValue %d (%d not 0)\n", magus, magusNonzero);
    std::printf("  %d maps after newMap; %d players (%d with towns), %d buildable masks, %d not reproduced; %d reserved "
                "resources, %d over demand\n",
                maps0, calls, withTowns, masks, refused, reserved, overDemand);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(calls > 50 && withTowns > 20 && masks > 100);
    CHECK(reserved > 20 && overDemand > 20);
    CHECK(magus > 50 && magusNonzero > 5);
    CHECK_EQ(bad, 0);
}
