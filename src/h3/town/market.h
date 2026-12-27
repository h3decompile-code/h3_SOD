#pragma once
// The marketplace and its relatives as the human player uses them: the resource trade, giving resources to another
// player, the artifact merchants (buying), selling artifacts and the Freelancer's Guild (selling creatures). The five
// windows share tradpost.cpp's globals (Market); each window's message handler is a set of functions here. Reference
// is the original English GOG exe (GOG addresses, ENG HD in parentheses); ported from homm3-decomp's source
// (src/tradpost.cpp), checked against the instructions and the diff test Diff_TownMarket
// (tests/difftest/diff_town_actions.cpp):
//  - the entry points doMarketplace 0x5e9fe0 (0x5ea3e0), doTradingPost 0x5ea0c0, doArtifactMerchants 0x5e9d20,
//    doFreelancersGuild(town) 0x5e9ea0, (hero) 0x5e9e60, doBlackMarket 0x5ea100 with the inlined countMarkets, and
//    doMarket 0x5ea130 (0x5ea530)'s state for each window (the give window's recipients);
//  - TTradeResourceWindow::windowHandler 0x5ecfe0 (0x5ed3e0) with the inlined computeTradeRatios, tradeResourceSlider
//    0x5e1600; TGiveResourceWindow::windowHandler 0x5ed550 (0x5ed950), giveResourceSlider 0x5e3670;
//    TBuyArtifactWindow::windowHandler 0x5ed9e0 (0x5edde0) with the inlined computeTradeRatios;
//    TSellArtifactWindow::windowHandler 0x5edf60 (0x5ee360) with computeTradeRatios 0x5ecdc0 (0x5ed1c0), the inlined
//    backpack arrows, hero::removeArtifact and removeBackpackArtifact; TSellCreatureWindow::windowHandler 0x5ee890
//    (0x5eec90) with computeTradeRatios 0x5ece80 (0x5ed280), sellCreatureSlider 0x5e9c60.
// The rates are computed in floats as the original does (each value rounded to a float, the rounding to an integer in
// double through _ftol).
// ui only: normalDialog GOG 0x4f6570 - doArtifactMerchants' and doFreelancersGuild(town)'s "visiting hero only"
// message is the caller's (OpenArtifactMerchants / OpenFreelancersGuild return false; the town screen shows it).
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/game/artifacts.h"
#include "h3/game/creatures.h"
#include "h3/game/game_ids.h"
#include "h3/game/hero_state.h"
#include "h3/map/newmap.h"
#include "h3/map/newmap_tail.h"

namespace h3::town {

constexpr int kMarketEfficiencyRows = 11;  // the efficiency tables' rows: markets owned 0..10
constexpr int kGiveRecipientSlots = 7;     // the give window's slots: the players other than the local one

// g_artifactMarketValues 0x68c490 + 2 (u16[7]), g_artifactPurchaseEfficency 0x678370 and g_creatureSaleEfficency
// 0x67839c (float[11]); the resource market values and g_tradingPostEfficency are adv::kMarketValues and
// adv::kTradingPostEfficiency.
extern const std::array<int32_t, game::kResourceCount> kArtifactMarketValues;
extern const std::array<float, kMarketEfficiencyRows> kArtifactPurchaseEfficiency;
extern const std::array<float, kMarketEfficiencyRows> kCreatureSaleEfficiency;

// The windows (g_marketWindow) and the sources (g_marketSource).
enum MarketWindow : int32_t { kTradeWindow = 0, kGiveWindow = 1, kBuyWindow = 2, kSellArtifactWindow = 3,
                              kSellCreatureWindow = 4 };
enum MarketSource : int32_t { kMarketplace = 0, kTradingPost = 1, kBlackMarket = 2, kFreelancerOnMap = 3 };

// tradpost.cpp's globals.
struct Market {
    int32_t window = kTradeWindow;  // g_marketWindow 0x6aaaa4
    int32_t source = kMarketplace;  // g_marketSource 0x6aaac4
    int32_t count = 0;              // g_marketCount 0x6aaa98: the efficiency index (markets owned, at most 10)
    int32_t hero = -1;              // g_marketHero 0x6aaa78
    int32_t* artifacts = nullptr;   // g_marketArtifacts 0x6aaa74: the merchant's (game+0x1f664) or a black market's
    int32_t selected = -1;          // g_selectedArtifact 0x6aaa90: what is given (resource, artifact slot, stack)
    int32_t left = -1;              // g_leftResource 0x6aaacc: what is received (resource, recipient, artifact slot)
    int32_t leftDenominated = 0;    // g_leftDenominated 0x6aaaac
    int32_t ratioInverted = 0;      // g_ratioInverted 0x6aaa80
    int32_t giveQuantity = 0;       // g_giveQuantity 0x6aaac0
    int32_t maxTradeUnits = 0;      // g_maxTradeUnits 0x6aaa94
    int32_t rightAmount = 0;        // g_rightAmount 0x6aaab0
    uint8_t backpackStart = 0;      // g_backpackStart 0x6aaa70
    std::array<int32_t, kGiveRecipientSlots> recipients{};  // TGiveResourceWindow +0x64: the players of the give window's slots
    int32_t recipientCount = 0;
    int32_t dialogReturn = 0;       // g_windowManager->m_dialogReturn after a tab
};

struct MarketWorld {
    map::NewMapGame* game = nullptr;
    int32_t currentPlayer = 0;  // g_currentPlayer: whose resources trade
    int32_t localPlayer = 0;    // g_netLocalGamePos (the give window's recipients)
    int32_t localGamePos = 0;   // g_localGamePos (SoD_SP's FixResourcesOverflow in the sell window)
    const game::HeroTables* tables = nullptr;  // artifact costs, creature costs (hero::removeArtifact)
    map::OwnedArtifactContext* artifacts = nullptr;  // hero::giveArtifact of a bought artifact
    // The give window's gift to a human recipient with g_remoteOn (TGiveResourceWindow::windowHandler GOG 0x5ed550):
    // CGiftMsg (0x20 bytes: -1, 0, the type 1074, the size, 0, the giver game::getLocalPlayerGamePos, the resource,
    // the amount) through transmitRemoteData(&msg, recipient, 0, 1), for any human recipient (the original does not
    // ask whether that player plays here). remoteOn false or no transmit: nothing sent. mpProtocol: g_mpNetProtocol
    // (3: the hot seat, where the giver is localPlayer when human, else the last human; otherwise localGamePos).
    bool remoteOn = false;
    int32_t mpProtocol = 0;
    std::function<void(const std::vector<uint8_t>& msg, int32_t toWho)> transmit;
};

// countMarkets: the current player's towns with the marketplace (built or included), at most 10. nullopt: a town
// entry -1 or past the towns.
std::optional<int32_t> CountMarkets(const MarketWorld& w);

// The entry points: doMarketplace (the town's visitor as the hero), doTradingPost, doArtifactMerchants and
// doFreelancersGuild(town) (a visitor is needed: false without one, the message only), doFreelancersGuild(hero),
// doBlackMarket(hero, artifacts). They set the window, source, count, hero and artifacts. false: not opened.
// nullopt: CountMarkets' refusals.
std::optional<bool> OpenMarketplace(Market& m, const MarketWorld& w, const game::TownState& town);
void OpenTradingPost(Market& m, const MarketWorld& w);
std::optional<bool> OpenArtifactMerchants(Market& m, const MarketWorld& w, const game::TownState& town);
std::optional<bool> OpenFreelancersGuild(Market& m, const MarketWorld& w, const game::TownState& town);
void OpenFreelancersGuild(Market& m, const MarketWorld& w, int32_t hero);
void OpenBlackMarket(Market& m, const MarketWorld& w, int32_t hero, int32_t* artifacts);

// doMarket's reset when it opens m.window: no selection, no amount; the give window's recipients are the players
// other than the local one that are not out of the game.
void OpenWindow(Market& m, const MarketWorld& w);

// The sliders (tradeResourceSlider, giveResourceSlider, sellCreatureSlider): rightAmount = state.
void Slider(Market& m, int32_t state);
// A tab (codeY 0x10..0x14 of the windows that have it): the window's index in dialogReturn, the selection reset; the
// next window is opened by doMarket (OpenWindow).
void Tab(Market& m, int32_t window);

// The resource trade. SelectSell(r) / SelectBuy(r): a new selection; with both chosen the rate (computeTradeRatios:
// the bought resource's market value over the sold one's times g_tradingPostEfficency[count]; at least 1: whole units
// of the sold resource per bought one (+0.5 rounded), up to resources / rate; below 1: whole units bought per sold
// one, up to the resources), and rightAmount 0. Maximum: rightAmount = maxTradeUnits. Execute: with an amount, the
// trade (inverted: the bought resource + rate · amount, the sold - amount; else the sold - rate · amount, the bought +
// amount), then no selection and leftDenominated 1. 0 or kNotReproduced (a resource outside 0..6, the current
// player outside 0..7).
int TradeSelectSell(Market& m, const MarketWorld& w, int32_t resource);
int TradeSelectBuy(Market& m, const MarketWorld& w, int32_t resource);
void TradeMaximum(Market& m);
int TradeExecute(Market& m, const MarketWorld& w);

// Giving resources: SelectResource(r) / SelectRecipient(slot) (rate 1, up to the resources); Maximum; Execute: the
// current player gives rightAmount of the resource to the slot's player (remote players are not modelled).
int GiveSelectResource(Market& m, const MarketWorld& w, int32_t resource);
int GiveSelectRecipient(Market& m, const MarketWorld& w, int32_t slot);
void GiveMaximum(Market& m);
int GiveExecute(Market& m, const MarketWorld& w);

// Buying an artifact: SelectResource(r) / SelectArtifact(slot of the 7): the price in the resource (the artifact's
// cost over the resource's artifact market value times g_artifactPurchaseEfficency[count], +0.5 rounded; 0 for a
// free one), the most units, and rightAmount 1 when the player has the price. Execute: the price paid, the artifact
// given to the hero (giveArtifact(art, 1, 1)), the merchant's slot emptied. kNotReproduced also for an empty slot (the
// original reads the record before the artifact table) or a price of 0 (it divides by it).
int BuySelectResource(Market& m, const MarketWorld& w, int32_t resource);
int BuySelectArtifact(Market& m, const MarketWorld& w, int32_t slot);
int BuyExecute(Market& m, const MarketWorld& w);

// Selling an artifact: SelectResource(r) / SelectSlot(slot: 0..12 worn, 18..22 the backpack's five shown; 13..17
// refused with a message: false) with computeTradeRatios (the artifact's cost times g_artifactPurchaseEfficency[count]
// over the resource's market value, at least 1, +0.5 rounded; a backpack slot reads backpack[slot - 18] without the
// window's start) and rightAmount 1. Arrows (left / right): the backpack's start moves when the hero carries more than
// five, then the rate again (the inlined computation). Execute: the resource + rate, the artifact removed (worn: from
// its slot; backpack: entry (start + slot - 18) % count). kNotReproduced: no hero, an empty slot or a slot outside
// the hero.
std::optional<bool> SellArtifactSelectSlot(Market& m, const MarketWorld& w, int32_t slot);
int SellArtifactSelectResource(Market& m, const MarketWorld& w, int32_t resource);
int SellArtifactArrow(Market& m, const MarketWorld& w, bool right);
// SoD_SP's LoHooks 0x5ee601 / 0x5ee73e: an arrow of the backpack with no artifact chosen gives the least rate, 1 (the
// original reads the slot -1).
void SellArtifactNoSlot(Market& m);
int SellArtifactExecute(Market& m, const MarketWorld& w);

// Selling creatures (the Freelancer's Guild): SelectResource(r) / SelectStack(slot) with computeTradeRatios (the
// resource's market value over the creature's gold cost times g_creatureSaleEfficency[count]; at least 1: creatures
// per unit, else units per creature; the most is the stack (less one when it is the hero's only stack) over the
// rate); Maximum; Execute (the stack loses the creatures sold and becomes empty at 0).
// kOriginalFaults: a rate of 0 creatures per unit, which the original divides the stack by (an integer divide by
// zero, GOG 0x5ecf33 for the only stack, 0x5ecf50 with more): g_creatureSaleEfficency[0] is 0, so a guild opened while
// g_currentPlayer owns no marketplace (a hacked save; the current player not the town's owner) makes the ratio
// infinite and _ftol(inf + 0.5) 0; so does a creature whose gold cost is 0 (an edited crtraits.txt).
constexpr int kOriginalFaults = -3;
int SellCreatureSelectResource(Market& m, const MarketWorld& w, int32_t resource);
int SellCreatureSelectStack(Market& m, const MarketWorld& w, int32_t slot);
void SellCreatureMaximum(Market& m);
int SellCreatureExecute(Market& m, const MarketWorld& w);

}  // namespace h3::town
