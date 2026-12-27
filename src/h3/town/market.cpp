#include "h3/town/market.h"
#include "h3/map/player_record.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "h3/adv/ai_player.h"
#include "h3/game/game_ids.h"
#include "h3/game/hero_level.h"
#include "h3/game/player_did.h"
#include "h3/mod/options.h"

namespace h3::town {

namespace {

using map::kNotReproduced;

constexpr int kMarketplaceBuilding = content::Raw(content::BuildingId::Marketplace);
constexpr int32_t kGoldResource = content::Raw(content::Resource::Gold);
constexpr int kMaxMarketCount = kMarketEfficiencyRows - 1;   // the efficiency index: markets owned, at most 10 (the tables' last row)
constexpr int kFixedMarketCount = 5;  // a trading post, the Freelancer's Guild on the map, a black market trade as 5
constexpr int kWornSlotsShown = 18;   // the sell window's worn slots 0..17; 18..: the backpack
constexpr int kFirstWarMachineSlot = 13, kSpellbookSlot = 17;  // worn slots 13..16 war machines, 17 the spellbook
constexpr int kBackpackSlotsShown = 5;  // the sell window's backpack strip
constexpr int kMerchantSlots = 7;       // the artifact merchant's / a black market's artifacts

// _ftol: the 64-bit truncation's low dword (0 for what is out of the 64-bit range: inf, nan).
int32_t Ftol(double v) {
    if (!(std::fabs(v) < 9.2e18)) return 0;
    return int32_t(uint32_t(uint64_t(int64_t(std::trunc(v)))));
}

map::PlayerState* Current(const MarketWorld& w) {
    if (w.currentPlayer < 0 || w.currentPlayer >= map::kPlayerCount) return nullptr;
    return &w.game->players[size_t(w.currentPlayer)];
}

game::HeroState* Hero(const MarketWorld& w, int32_t id) {
    if (id < 0 || size_t(id) >= w.game->heroes.size()) return nullptr;
    return &w.game->heroes[size_t(id)];
}

bool ValidResource(int32_t r) { return r >= 0 && r < game::kResourceCount; }

void ClearSelection(Market& m, int32_t leftDenominated) {
    m.leftDenominated = leftDenominated;
    m.left = -1;
    m.selected = -1;
}

// The artifact a sell-artifact slot's rates are of: 0..17 worn, 18..: backpack[slot - 18], without the window's start.
// HD+ (LoHooks 0x5ec7f5, 0x5ed1e7, 0x5ee619, 0x5ee756, 0x5ee8c0; 0x0109dbc0) takes the artifact the cell shows.
const game::HeroArtifact* SlotArtifact(const game::HeroState& h, int32_t slot, int32_t start) {
    if (slot < 0) return nullptr;
    if (slot < kWornSlotsShown) return &h.bodyArtifacts[slot];
    if (mod::Current().hd.plus) {
        const int32_t cells = std::max(kBackpackSlotsShown, int32_t(uint8_t(h.backpackCount)));
        slot = (start + slot - kWornSlotsShown) % cells + kWornSlotsShown;
    }
    if (slot - kWornSlotsShown >= game::kBackpackSize) return nullptr;
    return &h.backpack[slot - kWornSlotsShown];
}

std::optional<int32_t> ArtifactCost(const MarketWorld& w, int32_t artifact) {
    const std::vector<game::ArtifactInfo>& a = *w.tables->artifacts;
    if (artifact < 0 || size_t(artifact) >= a.size()) return std::nullopt;
    return a[size_t(artifact)].cost;
}

// TSellArtifactWindow::computeTradeRatios GOG 0x5ecdc0 (slot, resource) (and the arrows' inlined copy).
int SellArtifactRates(Market& m, const MarketWorld& w) {
    const game::HeroState* h = Hero(w, m.hero);
    if (!h || !ValidResource(m.left) || m.count < 0 || m.count > kMaxMarketCount) return kNotReproduced;
    const game::HeroArtifact* a = SlotArtifact(*h, m.selected, m.backpackStart);
    if (!a) return kNotReproduced;
    const std::optional<int32_t> cost = ArtifactCost(w, a->id);
    if (!cost) return kNotReproduced;
    const float leftValue = float(float(*cost) * kArtifactPurchaseEfficiency[size_t(m.count)]);
    const float market = float(adv::kMarketValues[size_t(m.left)]);
    float result = float(leftValue / market);
    if (result < 1.0f) result = 1.0f;
    m.ratioInverted = 1;
    m.giveQuantity = Ftol(double(result) + 0.5);
    m.maxTradeUnits = 1;
    return 0;
}

}  // namespace

const std::array<int32_t, game::kResourceCount> kArtifactMarketValues = {125, 250, 125, 250, 250, 250, 1};
const std::array<float, kMarketEfficiencyRows> kArtifactPurchaseEfficiency = {0.0f,  0.2f, 0.25f, 0.3f,  0.35f, 0.4f,
                                                           0.45f, 0.5f, 0.55f, 0.6f,  0.6f};
const std::array<float, kMarketEfficiencyRows> kCreatureSaleEfficiency = {0.0f,  0.3f, 0.45f, 0.5f, 0.65f, 0.7f,
                                                       0.85f, 0.9f, 1.0f,  1.0f, 1.0f};

std::optional<int32_t> CountMarkets(const MarketWorld& w) {
    const map::NewMapGame& g = *w.game;
    if (w.currentPlayer < 0 || w.currentPlayer >= map::kPlayerCount) return std::nullopt;
    const map::PlayerTowns& pt = g.playerTowns[size_t(w.currentPlayer)];
    int32_t count = 0;
    // The list up to the count unchecked: a hacked count reads the record's next fields (player_record.h).
    for (int i = 0; i < pt.count; ++i) {
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, w.currentPlayer, i);
        if (!slot) return std::nullopt;
        const int8_t id = *slot;
        if (id < 0 || size_t(id) >= g.towns.size()) return std::nullopt;
        if (g.towns[size_t(id)].builtIncluded & game::BuildingBit(kMarketplaceBuilding)) ++count;
    }
    return count > kMaxMarketCount ? int32_t(kMaxMarketCount) : count;
}

std::optional<bool> OpenMarketplace(Market& m, const MarketWorld& w, const game::TownState& town) {
    const std::optional<int32_t> count = CountMarkets(w);
    if (!count) return std::nullopt;
    m.count = *count;
    m.hero = town.visitingHero;
    m.artifacts = w.game->merchant.data();
    m.window = kTradeWindow;
    m.source = kMarketplace;
    return true;
}

void OpenTradingPost(Market& m, const MarketWorld& w) {
    m.count = kFixedMarketCount;
    m.artifacts = w.game->merchant.data();
    m.window = kTradeWindow;
    m.source = kTradingPost;
}

std::optional<bool> OpenArtifactMerchants(Market& m, const MarketWorld& w, const game::TownState& town) {
    if (town.visitingHero == -1) return false;
    m.artifacts = w.game->merchant.data();
    const std::optional<int32_t> count = CountMarkets(w);
    if (!count) return std::nullopt;
    m.count = *count;
    m.hero = town.visitingHero;
    m.window = kBuyWindow;
    m.source = kMarketplace;
    return true;
}

std::optional<bool> OpenFreelancersGuild(Market& m, const MarketWorld& w, const game::TownState& town) {
    if (town.visitingHero == -1) return false;
    m.artifacts = w.game->merchant.data();
    const std::optional<int32_t> count = CountMarkets(w);
    if (!count) return std::nullopt;
    m.count = *count;
    m.hero = town.visitingHero;
    m.window = kSellCreatureWindow;
    m.source = kMarketplace;
    return true;
}

void OpenFreelancersGuild(Market& m, const MarketWorld& w, int32_t hero) {
    m.count = kFixedMarketCount;
    m.hero = hero;
    m.artifacts = w.game->merchant.data();
    m.window = kSellCreatureWindow;
    m.source = kFreelancerOnMap;
}

void OpenBlackMarket(Market& m, const MarketWorld&, int32_t hero, int32_t* artifacts) {
    m.hero = hero;
    m.artifacts = artifacts;
    m.count = kFixedMarketCount;
    m.window = kBuyWindow;
    m.source = kBlackMarket;
}

void OpenWindow(Market& m, const MarketWorld& w) {
    m.leftDenominated = 0;
    m.backpackStart = 0;
    m.selected = -1;
    m.left = -1;
    m.rightAmount = 0;
    if (m.window == kGiveWindow) {
        m.recipientCount = 0;
        for (int i = 0; i < map::kPlayerCount; ++i)
            if (i != w.localPlayer && w.game->isDead[size_t(i)] == 0) m.recipients[size_t(m.recipientCount++)] = i;
    }
}

void Slider(Market& m, int32_t state) { m.rightAmount = state; }

void Tab(Market& m, int32_t window) {
    m.dialogReturn = window;
    m.left = -1;
    m.selected = -1;
    m.leftDenominated = 0;
}

// --- the resource trade ---

namespace {

int TradeRates(Market& m, const MarketWorld& w) {
    const map::PlayerState* p = Current(w);
    if (!p || !ValidResource(m.selected) || !ValidResource(m.left) || m.count < 0 || m.count > kMaxMarketCount)
        return kNotReproduced;
    const float leftValue = float(float(adv::kMarketValues[size_t(m.selected)]) *
                                  adv::kTradingPostEfficiency[size_t(m.count)]);
    const float ratio = float(float(adv::kMarketValues[size_t(m.left)]) / leftValue);
    if (ratio >= 1.0f) {
        m.ratioInverted = 0;
        m.giveQuantity = Ftol(double(ratio) + 0.5);
        if (m.giveQuantity == 0) return kNotReproduced;  // the original divides by it
        m.maxTradeUnits = p->resources[size_t(m.selected)] / m.giveQuantity;
    } else {
        m.ratioInverted = 1;
        m.giveQuantity = Ftol(1.0 / double(ratio) + 0.5);
        m.maxTradeUnits = p->resources[size_t(m.selected)];
    }
    m.rightAmount = 0;
    return 0;
}

}  // namespace

int TradeSelectSell(Market& m, const MarketWorld& w, int32_t resource) {
    if (resource == m.selected) return 0;
    m.selected = resource;
    return m.left != -1 ? TradeRates(m, w) : 0;
}

int TradeSelectBuy(Market& m, const MarketWorld& w, int32_t resource) {
    if (resource == m.left) return 0;
    m.left = resource;
    return m.selected != -1 ? TradeRates(m, w) : 0;
}

void TradeMaximum(Market& m) { m.rightAmount = m.maxTradeUnits; }

int TradeExecute(Market& m, const MarketWorld& w) {
    if (m.rightAmount == 0) return 0;
    const game::Doing doing(game::Did::kTrade);
    map::PlayerState* p = Current(w);
    if (!p || !ValidResource(m.selected) || !ValidResource(m.left)) return kNotReproduced;
    if (m.ratioInverted) {
        p->resources[size_t(m.left)] =  // SoD_SP: 0x5ed47b
            mod::AddResource(p->resources[size_t(m.left)], m.giveQuantity * m.rightAmount, mod::Multiplayer());
        p->resources[size_t(m.selected)] -= m.rightAmount;
    } else {
        p->resources[size_t(m.selected)] -= m.giveQuantity * m.rightAmount;
        p->resources[size_t(m.left)] += m.rightAmount;
    }
    ClearSelection(m, 1);
    return 0;
}

// --- giving resources ---

namespace {

int GiveRates(Market& m, const MarketWorld& w) {
    const map::PlayerState* p = Current(w);
    if (!p || !ValidResource(m.selected)) return kNotReproduced;
    m.ratioInverted = 0;
    m.giveQuantity = 1;
    m.maxTradeUnits = p->resources[size_t(m.selected)];
    m.rightAmount = 0;
    return 0;
}

}  // namespace

int GiveSelectResource(Market& m, const MarketWorld& w, int32_t resource) {
    if (resource == m.selected) return 0;
    m.selected = resource;
    return m.left != -1 ? GiveRates(m, w) : 0;
}

int GiveSelectRecipient(Market& m, const MarketWorld& w, int32_t slot) {
    if (slot == m.left) return 0;
    m.left = slot;
    return m.selected != -1 ? GiveRates(m, w) : 0;
}

void GiveMaximum(Market& m) { m.rightAmount = m.maxTradeUnits; }

namespace {

// game::getLocalPlayerGamePos GOG 0x4cea20 (inlined in the give window): the hot seat (protocol 3) the local player
// when human, else the last human player (0 when none); otherwise g_localGamePos.
int32_t LocalPlayerGamePos(const MarketWorld& w) {
    constexpr int32_t kHotSeat = 3;
    if (w.mpProtocol != kHotSeat) return w.localGamePos;
    const auto& players = w.game->players;
    const int32_t pos = w.localPlayer;
    if (pos >= 0 && pos < map::kPlayerCount && players[size_t(pos)].human) return pos;
    for (int32_t i = map::kPlayerCount - 1; i >= 0; --i)
        if (players[size_t(i)].human) return i;
    return 0;
}

}  // namespace

int GiveExecute(Market& m, const MarketWorld& w) {
    if (m.rightAmount == 0) return 0;
    map::PlayerState* p = Current(w);
    if (!p || !ValidResource(m.selected) || m.left < 0 || m.left >= kGiveRecipientSlots) return kNotReproduced;
    const int32_t to = m.recipients[size_t(m.left)];
    if (to < 0 || to >= map::kPlayerCount) return kNotReproduced;
    const game::Doing doing(game::Did::kGive, -1, -1, to);
    p->resources[size_t(m.selected)] -= m.rightAmount;
    int32_t& given = w.game->players[size_t(to)].resources[size_t(m.selected)];
    const int32_t sum = int32_t(uint32_t(given) + uint32_t(m.rightAmount));
    // SoD_SP's LoHook 0x5eda0a (with no option): a gift that wraps the recipient's resource leaves it at the most.
    given = mod::SodSpLoaded() && given >= 0 && m.rightAmount > 0 && sum <= 0 ? INT32_MAX : sum;
    // A human recipient with g_remoteOn: the gift goes to the other machines.
    // Inlined here: playerData::isHuman GOG 0x4bada0 (the recipient's human flag).
    // host: w.transmit - transmitRemoteData GOG 0x5545f0 (CGiftMsg, recipient, 0, 1)
    if (w.remoteOn && w.game->players[size_t(to)].human && w.transmit) {
        constexpr int32_t kGiftType = 1074;
        constexpr uint32_t kGiftSize = 0x20;
        const int32_t fields[] = {-1, 0, kGiftType, int32_t(kGiftSize), 0, LocalPlayerGamePos(w), m.selected,
                                  m.rightAmount};
        std::vector<uint8_t> msg(kGiftSize);
        std::memcpy(msg.data(), fields, kGiftSize);
        w.transmit(msg, to);
    }
    ClearSelection(m, 1);
    return 0;
}

// --- buying artifacts ---

namespace {

int BuyRates(Market& m, const MarketWorld& w) {
    const map::PlayerState* p = Current(w);
    if (!p || !ValidResource(m.selected) || m.left < 0 || m.left >= kMerchantSlots || !m.artifacts || m.count < 0 || m.count > kMaxMarketCount)
        return kNotReproduced;
    m.ratioInverted = 0;
    const float leftValue = float(float(kArtifactMarketValues[size_t(m.selected)]) *
                                  kArtifactPurchaseEfficiency[size_t(m.count)]);
    const std::optional<int32_t> cost = ArtifactCost(w, m.artifacts[m.left]);
    if (!cost) return kNotReproduced;
    const float artifactValue = float(*cost);
    if (leftValue == 0.0f || artifactValue == 0.0f) {
        m.giveQuantity = 0;
        m.maxTradeUnits = 0;
    } else {
        const float ratio = float(artifactValue / leftValue);
        m.giveQuantity = Ftol(double(ratio) + 0.5);
        if (m.giveQuantity == 0) return kNotReproduced;
        m.maxTradeUnits = p->resources[size_t(m.selected)] / m.giveQuantity;
    }
    m.rightAmount = p->resources[size_t(m.selected)] >= m.giveQuantity ? 1 : 0;
    return 0;
}

}  // namespace

int BuySelectResource(Market& m, const MarketWorld& w, int32_t resource) {
    if (resource == m.selected) return 0;
    m.selected = resource;
    return m.left != -1 ? BuyRates(m, w) : 0;
}

int BuySelectArtifact(Market& m, const MarketWorld& w, int32_t slot) {
    if (slot == m.left) return 0;
    m.left = slot;
    return m.selected != -1 ? BuyRates(m, w) : 0;
}

int BuyExecute(Market& m, const MarketWorld& w) {
    if (m.rightAmount == 0) return 0;
    const game::Doing doing(game::Did::kBuyArtifact, m.hero);
    map::PlayerState* p = Current(w);
    if (!p || !ValidResource(m.selected) || m.left < 0 || m.left >= kMerchantSlots || !m.artifacts) return kNotReproduced;
    if (m.ratioInverted) {
        p->resources[size_t(m.left)] += m.giveQuantity * m.rightAmount;
    } else {
        p->resources[size_t(m.selected)] -= m.giveQuantity * m.rightAmount;
        game::HeroState* h = Hero(w, m.hero);
        if (!h || !w.artifacts) return kNotReproduced;
        if (map::GiveArtifactToHero(*h, {m.artifacts[m.left], -1}, true, true, *w.artifacts) != 0) return kNotReproduced;
        m.artifacts[m.left] = -1;
    }
    ClearSelection(m, 1);
    return 0;
}

// --- selling artifacts ---

std::optional<bool> SellArtifactSelectSlot(Market& m, const MarketWorld& w, int32_t slot) {
    if (slot >= kFirstWarMachineSlot && slot <= kSpellbookSlot) return false;  // "this item cannot be traded"
    if (slot == m.selected) return true;
    m.selected = slot;
    if (m.left != -1) {
        if (SellArtifactRates(m, w) != 0) return std::nullopt;
        m.rightAmount = 1;
    }
    return true;
}

int SellArtifactSelectResource(Market& m, const MarketWorld& w, int32_t resource) {
    if (resource == m.left) return 0;
    m.left = resource;
    if (m.selected == -1) return 0;
    if (SellArtifactRates(m, w) != 0) return kNotReproduced;
    m.rightAmount = 1;
    return 0;
}

int SellArtifactArrow(Market& m, const MarketWorld& w, bool right) {
    const game::HeroState* h = Hero(w, m.hero);
    if (!h) return kNotReproduced;
    const int32_t n = int8_t(h->backpackCount);
    if (n > kBackpackSlotsShown) m.backpackStart = uint8_t(right ? (m.backpackStart + 1) % n : (m.backpackStart + n - 1) % n);
    // The inlined computation, whatever is selected.
    if (SellArtifactRates(m, w) != 0) return kNotReproduced;
    m.rightAmount = 1;
    return 0;
}

void SellArtifactNoSlot(Market& m) {
    m.ratioInverted = 1;
    m.giveQuantity = 1;
    m.maxTradeUnits = 1;
}

int SellArtifactExecute(Market& m, const MarketWorld& w) {
    if (m.rightAmount == 0) return 0;
    const game::Doing doing(game::Did::kSellArtifact, m.hero);
    if (m.ratioInverted) {
        map::PlayerState* p = Current(w);
        game::HeroState* h = Hero(w, m.hero);
        if (!p || !h || !ValidResource(m.left) || m.selected < 0) return kNotReproduced;
        const int32_t before = p->resources[size_t(m.left)];
        p->resources[size_t(m.left)] += m.giveQuantity * m.rightAmount;
        p->resources[size_t(m.left)] =  // SoD_SP: 0x5ee360
            mod::FixSoldResource(before, p->resources[size_t(m.left)], w.currentPlayer, w.localGamePos);
        if (m.selected < kWornSlotsShown) {
            map::RemoveArtifact(*h, m.selected, *w.tables);
        } else {
            const int32_t n = int8_t(h->backpackCount);
            if (n <= 0) return kNotReproduced;
            game::RemoveBackpackArtifact(*h, int16_t((m.backpackStart + m.selected - kWornSlotsShown) % n));
        }
    }
    ClearSelection(m, 1);
    return 0;
}

// --- selling creatures ---

namespace {

// TSellCreatureWindow::computeTradeRatios GOG 0x5ece80
int SellCreatureRates(Market& m, const MarketWorld& w) {
    const game::HeroState* h = Hero(w, m.hero);
    if (!h || m.selected < 0 || m.selected >= game::kArmySlotCount || !ValidResource(m.left) || m.count < 0 || m.count > kMaxMarketCount)
        return kNotReproduced;
    const int32_t type = h->armyTypes[m.selected];
    const std::vector<game::CreatureInfo>& c = *w.tables->creatures;
    // computeTradeRatios reads akCreatureTypeTraits[type]'s gold cost (+0x38) unchecked: a stack of a type outside the
    // table (a hacked save) takes the row the original finds there (QR1-T10); unknown memory is refused.
    int32_t gold = 0;
    if (type >= 0 && size_t(type) < c.size()) {
        gold = c[size_t(type)].cost[kGoldResource];
    } else {
        constexpr size_t kGoldCostOffset = 0x20 + 4 * size_t(kGoldResource);
        const std::optional<int32_t> row = game::CreatureRowI32(*w.tables, type, kGoldCostOffset);
        if (!row) return kNotReproduced;
        gold = *row;
    }
    const float denominator = float(float(gold) * kCreatureSaleEfficiency[size_t(m.count)]);
    const float ratio = float(float(adv::kMarketValues[size_t(m.left)]) / denominator);
    int32_t armies = 0;
    for (int k = 0; k < game::kArmySlotCount; ++k) armies += h->armyTypes[k] != -1;
    // Inlined here: armyGroup::getNumArmies GOG 0x44acc0
    const int32_t troops = h->armyCounts[m.selected];
    if (ratio >= 1.0f) {
        m.ratioInverted = 0;
        m.giveQuantity = Ftol(double(ratio) + 0.5);
        if (m.giveQuantity == 0) return kOriginalFaults;  // the original's idiv by it faults (GOG 0x5ecf33 / 0x5ecf50)
        m.maxTradeUnits = (armies == 1 ? troops - 1 : troops) / m.giveQuantity;
    } else if (ratio == 0.0f) {
        m.ratioInverted = 1;
        m.giveQuantity = 0;
        m.maxTradeUnits = 0;
    } else {
        m.ratioInverted = 1;
        m.giveQuantity = Ftol(1.0 / double(ratio) + 0.5);
        m.maxTradeUnits = armies == 1 ? troops - 1 : troops;
    }
    m.rightAmount = 0;
    return 0;
}

}  // namespace

int SellCreatureSelectResource(Market& m, const MarketWorld& w, int32_t resource) {
    if (resource == m.left) return 0;
    m.left = resource;
    return m.selected != -1 ? SellCreatureRates(m, w) : 0;
}

int SellCreatureSelectStack(Market& m, const MarketWorld& w, int32_t slot) {
    if (slot == m.selected) return 0;
    m.selected = slot;
    return m.left != -1 ? SellCreatureRates(m, w) : 0;
}

void SellCreatureMaximum(Market& m) { m.rightAmount = m.maxTradeUnits; }

int SellCreatureExecute(Market& m, const MarketWorld& w) {
    if (m.rightAmount == 0) return 0;
    const game::Doing doing(game::Did::kSellTroops, m.hero);
    map::PlayerState* p = Current(w);
    game::HeroState* h = Hero(w, m.hero);
    if (!p || !h || m.selected < 0 || m.selected >= game::kArmySlotCount || !ValidResource(m.left)) return kNotReproduced;
    if (m.ratioInverted) {
        p->resources[size_t(m.left)] += m.giveQuantity * m.rightAmount;
        h->armyCounts[m.selected] -= m.rightAmount;
    } else {
        h->armyCounts[m.selected] -= m.giveQuantity * m.rightAmount;
        p->resources[size_t(m.left)] += m.rightAmount;
    }
    if (h->armyCounts[m.selected] == 0) h->armyTypes[m.selected] = -1;
    ClearSelection(m, 1);
    return 0;
}

}  // namespace h3::town
