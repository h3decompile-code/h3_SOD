#pragma once
// The computer player's bookkeeping (type_AI_player, ai_player.cpp). Reference is the original English GOG exe (the
// same addresses in ENG HD unless noted); ported from homm3-decomp's source, checked against the instructions:
//  - type_AI_player::calculateReserve 0x429ad0, calculateDemand 0x428740 with town::getBuildableMask 0x5c0f20 (ENG
//    0x5c1320), playerData::hasCapitol 0x4b9f40 (ENG 0x4b9c00), town::getBuildCostArray 0x5c1080, getMarketValue
//    0x5ecd10 (ENG 0x5ed110), g_tradingPostEfficency 0x678344;
//  - findMagusHutValue 0x429910 with aiValueOfObservatory 0x432220 (ai_event.h);
//  - the trades: tradeResources 0x42a470, checkTradeSupply 0x42a2b0, canTradeResources 0x42a580, buildMarkets
//    0x42ab40, doResourceTrade 0x42ac20 with getTradeRatio 0x5ecd20 (ENG 0x5ed120).
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "h3/adv/new_week.h"
#include "h3/adv/town_buy.h"
#include "h3/game/town_data.h"
#include "h3/game/town_state.h"
#include "h3/map/newmap.h"

namespace h3::adv {

// type_AI_player (0x98): g_aiPlayers 0x692950 (ENG 0x6929a0), one per player.
struct AiPlayerState {
    int16_t team = 0;                         // +0x00: the player
    int32_t magusHutValue = 0;                // +0x04
    std::array<int32_t, 7> reservedFunds{};   // +0x08
    std::array<int32_t, 7> resourceSupply{};  // +0x24
    std::array<int32_t, 7> resourceDemand{};  // +0x40
    std::array<double, 7> resourceValue{};    // +0x60 (aiGetValueOfArtifact, getSkillValue read it)
};

// g_tradingPostEfficency 0x678344 (by the number of marketplaces) and getMarketValue's word table 0x68c480 (+1; ENG 0x68c4d0).
extern const std::array<float, 11> kTradingPostEfficiency;
extern const std::array<int32_t, 7> kMarketValues;

// What calculateReserve and calculateDemand read besides the player's own records.
struct AiPlayerWorld {
    map::NewMapGame* game = nullptr;        // the players (resources, income, towns; the AI block written), the towns
    const game::TownConstants* townConstants = nullptr;  // the building requirements
    const game::BuildingCosts* costs = nullptr;
    const std::vector<game::CreatureInfo>* creatures = nullptr;  // cost, AI value
    const GrowthWorld* growth = nullptr;    // town::getGrowthRate
};

// town::getBuildableMask GOG 0x5c0f20: the buildings not built yet (+0x158) whose requirements are (in the tutorial the
// Castle's dwelling 32 does not need the blacksmith 16), within the town's legal buildings (+0x160), without the
// shipyard (6) when the town has no boat cell, without the capitol (13) when the owner has one (playerData::hasCapitol:
// building 13 in +0x150 of one of its towns). nullopt: a town type past the requirements, an owner outside 0..7, a town
// entry -1 or past the towns in the owner's list.
std::optional<uint64_t> BuildableMask(const game::TownState& t, const map::NewMapGame& g, const game::TownConstants& c);

// type_AI_player::calculateReserve: for each of the player's towns, the cost of the two most valuable recruit stacks
// (sorted by count * AI value as a short; nothing with fewer than two) — the reserve is the most of any town per
// resource. false: not reproduced (a town entry -1 or past the towns, a town type past the creature table).
bool CalculateReserve(AiPlayerState& ai, const AiPlayerWorld& w);

// type_AI_player::calculateDemand: supply = resources + 2 · income; demand = the most any buildable building costs, plus
// the cost of the three creatures with the most valuable recruits (on day 5 and later the week's growth counts; VC6's
// sort by count · AI value); each resource's value from demand and supply with the marketplaces' efficiency, times its
// market value (into this and the player's +0x128); the player's +0x160 = the sum of the first six values (each step
// truncated) / 5. false: not reproduced (BuildableMask's, GrowthRate's refusals).
bool CalculateDemand(AiPlayerState& ai, const AiPlayerWorld& w);

// findMagusHutValue(player, exploreMode): every level, column (x < the global map width), row: each entrance of an eye
// of the magi (27) adds aiValueOfObservatory(cell, player, 10) (wrapping); with exploreMode a positive sum is 1000000.
// nullopt: AiValueOfObservatory's refusals or a cell past the map.
std::optional<int32_t> FindMagusHutValue(int32_t player, bool exploreMode, const map::NewMapGame& g);

// The computer players during their turn: g_aiPlayers and what their trades touch.
struct AiTurnContext {
    std::array<AiPlayerState, 8>* ai = nullptr;  // g_aiPlayers (ai[p].team is p)
    AiPlayerWorld world;                          // calculateDemand after a trade (world.game: the game)
    // town::buyBuilding (buildMarkets); its tradeResources is set to TradeResources by the callers.
    TownBuyContext* buy = nullptr;
    int32_t localPlayer = 0;                      // g_netLocalGamePos 0x69cca8 (ENG 0x69ccf4): canBuy's player
    int depth = 0;                                // TradeResources' recursion through buyBuilding
    int trades = 0;                               // doResourceTrade calls with a marketplace (statistics)
    const char* failedStep = nullptr;             // the step that was not reproduced (diagnostics)
    // makeGift's two extendedDialog GOG 0x4f7690 windows for a human recipient who plays here: the gift (request false: the
    // (resource, amount) pairs given; GENERAL_TEXT_AI_GIFT_RECEIVED_FORMAT with the giver's colour, g_aiPlayers'
    // team), then, when the giver is short of some resources, its request ((resource, 0) pairs; the single or multiple
    // resource request text). timeout: extendedDialog's last argument (the request's 15000 ms when the turn timer is
    // on, else 0; BT2-A3). Unset: none.
    std::function<void(int32_t recipient, int32_t team, const std::vector<std::pair<int32_t, int32_t>>& list,
                       bool request, int32_t timeout)>
        giftDialog;
    // g_turnDuration.isOn() (CTurnDuration::isOn GOG 0x557a80 on 0x69d630); unset: off.
    std::function<bool()> turnTimerOn;
    // makeGift to a human recipient who does not play here, with g_remoteOn (AI-F05): CGiftMsg (0x20 bytes: the giver
    // g_netLocalGamePos (localPlayer) +0x14, the resource +0x18, the amount +0x1c) per resource given, then
    // CGiftRequestMsg (0x1c: the giver, the resource) per resource it is short of, each with
    // transmitRemoteData(&msg, recipient, 0, 1) (transmit: the whole message). isLocalHuman unset: every human
    // recipient plays here (no messages).
    bool remoteOn = false;
    std::function<bool(int32_t player)> isLocalHuman;
    std::function<void(const std::vector<uint8_t>& msg, int32_t toWho)> transmit;
    // endTurn's last step (GOG 0x42902b..0x4290d4): for every resource the player holds below 0 (0..6 in order), a
    // line formatString("Warning!  AI player has %i %s.\n", amount, g_resourceNames[resource]) (the exe's string at
    // GOG 0x660838); the lines joined are shown with normalDialog(text, 1, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0) GOG
    // 0x4f6570 for any player. The (resource, amount) pairs; unset: nothing shown.
    std::function<void(const std::vector<std::pair<int32_t, int32_t>>& negative)> resourceWarning;
};

// type_AI_player::tradeResources(cost, number) 0x42a470 of g_aiPlayers[player]: checkTradeSupply 0x42a2b0 (the
// quantities to try: number and, for each resource short, what the resources pay for + 1; the supply each resource can
// spare above max(reserve, 20) and below the AI's supply − demand), canTradeResources 0x42a580 (the marketplaces built,
// or buildable while wood is spared and produced, at most 10, set the efficiency; the largest quantity whose shortfall
// the spare supply's market value covers; a smaller one lowers the shortfall to trade for), buildMarkets 0x42ab40
// (marketplaces bought where canBuy — the LOCAL player's resources — allows; then the checks again) and
// doResourceTrade 0x42ac20 (each spare resource traded at getTradeRatio 0x5ecd20 for the short ones, then
// calculateDemand). 0 or kNotReproduced: a player outside 0..7, a town -1 or past the towns, the refusals of the
// functions called, or a recursion through buyBuilding deeper than 16 (buildMarkets buys for the local player's
// resources: a rich local player and a poor computer one recurse until the stack overflows).
int TradeResources(AiTurnContext& c, int32_t player, const int32_t cost[7], int32_t number);

// getTotalValue's test (inlined in 0x42a150): checkTradeSupply(cost, 1) and canTradeResources of g_aiPlayers[player].
// 1 a trade could pay for the cost, 0 not, kNotReproduced.
int CanTradeFor(AiTurnContext& c, int32_t player, const int32_t cost[7]);

}  // namespace h3::adv
