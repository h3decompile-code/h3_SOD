#include "h3/town/town_services.h"
#include "h3/map/player_record.h"

#include "h3/adv/ai_value.h"
#include "h3/adv/garrison.h"
#include "h3/adv/pathfinder.h"
#include "h3/combat/battle_end.h"
#include "h3/game/player_did.h"
#include "h3/map/newmap_heroes.h"
#include "h3/map/town_setup.h"
#include "h3/town/town_rules.h"

namespace h3::town {

namespace {

using game::BuildingBit;
using game::HeroState;
using game::TownState;
using map::kNotReproduced;

constexpr int32_t kSpellbook = content::Raw(content::ArtifactId::Spellbook);
constexpr int32_t kGrailArtifact = content::Raw(content::ArtifactId::Grail);
constexpr int32_t kGrailBuilding = content::Raw(content::BuildingId::Grail);
constexpr int32_t kBoatBuilding = content::Raw(content::BuildingId::Ship);
constexpr int32_t kGold = content::Raw(content::Resource::Gold), kWood = content::Raw(content::Resource::Wood);
constexpr int32_t kMaxHeroesPerPlayer = 8;  // the heroes a player may own on the map
// The mage guild refuses the spellbook to this hero in this campaign (the original's hard-coded pair).
constexpr int32_t kNoSpellbookHero = 45, kNoSpellbookCampaign = 14;
constexpr int32_t kSpellbookPrice = 500, kBoatGold = 1000, kBoatWood = 10;
constexpr int kVictoryBuildGrail = 4;

HeroState* HeroOf(const ServicesWorld& w, int32_t id) {
    if (id < 0 || size_t(id) >= w.game->heroes.size()) return nullptr;
    return &w.game->heroes[size_t(id)];
}

map::PlayerState* Player(const ServicesWorld& w, int32_t p) {
    if (p < 0 || p >= map::kPlayerCount) return nullptr;
    return &w.game->players[size_t(p)];
}

// The visitor, else the garrison hero (townManager's town hero); nullptr: none.
HeroState* TownHero(const ServicesWorld& w, const TownState& t) {
    return HeroOf(w, t.visitingHero != -1 ? t.visitingHero : t.garrisonHero);
}

}  // namespace

// VictoryConditionStruct::checkForGrailBuildingWin: the build-grail victory with an active player whose local player is
// alive: a town of the local player's team at the condition's position (any position: x -1) with the grail building
// (built or included) wins for its owner.
std::optional<bool> GrailBuildingWin(const ServicesWorld& w) {
    map::NewMapGame& g = *w.game;
    map::MapHeader& hd = g.map.header;
    if (hd.U8(0x30) != kVictoryBuildGrail || !w.buy->own->activePlayer) return false;
    const int32_t local = w.buy->own->localPlayer;
    if (local < 0 || local >= map::kPlayerCount) return std::nullopt;
    if (g.isDead[size_t(local)]) return false;
    const uint32_t grail = adv::MakePoint(hd.I32(0x48), hd.I32(0x4c), hd.I32(0x50)) & adv::kPointMask;
    const uint32_t any = adv::MakePoint(-1, -1, -1) & adv::kPointMask;
    const int8_t team = int8_t(hd.U8(0x0d + size_t(local)));
    for (int p = 0; p < map::kPlayerCount; ++p) {
        if (int8_t(hd.U8(0x0d + size_t(p))) != team) continue;
        const map::PlayerTowns& pt = g.playerTowns[size_t(p)];
        // The list up to the count unchecked: a hacked count reads the record's next fields (player_record.h).
        for (int j = 0; j < pt.count; ++j) {
            const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, p, j);
            if (!slot) return std::nullopt;
            const int32_t ti = *slot;
            if (ti < 0 || size_t(ti) >= g.towns.size()) return std::nullopt;
            const TownState& t = g.towns[size_t(ti)];
            const uint32_t here = adv::MakePoint(t.x, t.y, t.z) & adv::kPointMask;
            if ((here == grail || any == grail) && (t.builtIncluded & BuildingBit(kGrailBuilding))) {
                hd.SetU8(0x78, 1);
                hd.SetU8(0x79, uint8_t(t.owner));
                return true;
            }
        }
    }
    return false;
}

std::optional<bool> BlacksmithCanBuy(const ServicesWorld& w, const TownState& viewed, int32_t townType) {
    if (townType < 0 || townType >= game::kTownTypeCount) return std::nullopt;
    if (!w.currentLocalHuman) return false;
    const map::PlayerState* local = Player(w, w.localPlayer);
    if (!local) return std::nullopt;
    const std::vector<game::CreatureInfo>& c = *w.buy->own->tables->creatures;
    const int32_t machine = w.blacksmithMachines[size_t(townType)];
    if (local->resources[kGold] < c[size_t(machine)].cost[kGold]) return false;
    const HeroState* visitor = HeroOf(w, viewed.visitingHero);
    if (!visitor) return std::nullopt;
    return !adv::HasArtifact(*visitor, w.blacksmithArtifacts[size_t(townType)]);
}

int Blacksmith(const ServicesWorld& w, int32_t hero, int32_t townType, bool bought) {
    if (hero == -1) return 0;  // "only a visiting hero can use the ..."
    if (!w.currentLocalHuman || !bought) return 0;
    if (townType < 0 || townType >= game::kTownTypeCount) return kNotReproduced;
    HeroState* h = HeroOf(w, hero);
    map::PlayerState* p = Player(w, w.currentPlayer);
    if (!h || !p || !w.artifacts) return kNotReproduced;
    const game::Doing doing(game::Did::kBuyMachine, hero);
    if (map::GiveArtifactToHero(*h, {w.blacksmithArtifacts[size_t(townType)], -1}, true, true, *w.artifacts) != 0)
        return kNotReproduced;
    const game::CreatureInfo& c = (*w.buy->own->tables->creatures)[size_t(w.blacksmithMachines[size_t(townType)])];
    for (int r = 0; r < game::kResourceCount; ++r) p->resources[kGold] -= c.cost[r];
    return 0;
}

std::optional<SpellbookOffer> MageGuild(const ServicesWorld& w, int32_t town, bool accept) {
    map::NewMapGame& g = *w.game;
    if (town < 0 || size_t(town) >= g.towns.size()) return std::nullopt;
    TownState& t = g.towns[size_t(town)];
    SpellbookOffer offer = SpellbookOffer::None;
    HeroState* h = TownHero(w, t);
    if (h && !adv::HasArtifact(*h, kSpellbook) && w.currentLocalHuman) {
        map::PlayerState* p = Player(w, w.currentPlayer);
        if (!p) return std::nullopt;
        if (w.inCampaign && h->id == kNoSpellbookHero && g.bigCampaignIndex == kNoSpellbookCampaign) return SpellbookOffer::Refused;
        if (p->resources[kGold] < kSpellbookPrice) {
            offer = SpellbookOffer::CannotAfford;
        } else if (!accept) {
            offer = SpellbookOffer::Declined;
        } else {
            const game::Doing doing(game::Did::kBuySpellbook, h->id);
            if (!w.artifacts || map::GiveArtifactToHero(*h, {kSpellbook, -1}, true, true, *w.artifacts) != 0)
                return std::nullopt;
            p->resources[kGold] -= kSpellbookPrice;
            offer = SpellbookOffer::Bought;
        }
    }
    // townManager::main: m_townToView->giveSpells(0).
    map::TownWorld tw = adv::PlayTownWorld(g, *w.buy->own);
    tw.spells = w.buy->own->tables->spells;
    map::HeroPlacement hp;
    hp.towns = &tw;
    hp.heroes = &g.heroes;
    hp.scenario = &g.map.scenario;  // giveSpells: a hacked hero id reads the setups
    hp.rus = w.buy->own->rus;
    if (map::GiveTownSpells(t, -1, hp) != 0) return std::nullopt;
    return offer;
}

int32_t TavernHero(const ServicesWorld& w) {
    const map::PlayerState* p = Player(w, w.localPlayer);
    if (!p) return -1;
    if (p->tavernHeroes[0] != -1) return p->tavernHeroes[0];
    return p->tavernHeroes[1];
}

bool TavernCanHire(const ServicesWorld& w, const TownState& t, int32_t hero, int32_t heroGoldCost) {
    const map::PlayerState* p = Player(w, w.localPlayer);
    if (!p || !w.currentLocalHuman) return false;
    return !(p->resources[kGold] < heroGoldCost || hero == -1 || p->heroCount >= kMaxHeroesPerPlayer || t.visitingHero != -1);
}

int TavernHire(const ServicesWorld& w, int32_t town, int32_t hero) {
    map::NewMapGame& g = *w.game;
    if (!w.hire || adv::TownHire(g, town, hero, w.localPlayer, *w.hire) != 0) return kNotReproduced;
    TownState& t = g.towns[size_t(town)];
    HeroState* visitor = HeroOf(w, t.visitingHero);
    if (!visitor) return kNotReproduced;  // the original passes NULL on
    return adv::ApplySpecialBuildingEffect(g, t, *visitor, *w.buy);
}

// game::getBoatsBuilt GOG 0x4ccdd0: the boats with their allocated flag set.
int32_t BoatsBuilt(const map::NewMapGame& g) {
    int32_t n = 0;
    for (const map::Boat& b : g.map.map.objects.boats) n += b.active != 0;
    return n;
}

bool ShipyardCanBuy(const ServicesWorld& w) {
    const map::PlayerState* p = Player(w, w.localPlayer);
    if (!p || !w.currentLocalHuman) return false;
    return p->resources[kGold] >= kBoatGold && p->resources[kWood] >= kBoatWood;
}

int BuyBoat(const ServicesWorld& w, int32_t town) {
    map::NewMapGame& g = *w.game;
    if (town < 0 || size_t(town) >= g.towns.size()) return kNotReproduced;
    const TownState& t = g.towns[size_t(town)];
    int32_t id = -1;
    const game::Doing doing(game::Did::kBuyBoat, -1, town);
    if (adv::CreateBoat(g, t.boatX, t.boatY, t.z, w.localPlayer, false, 1, *w.buy->own, id) != 0) return kNotReproduced;
    if (id == -1) return 0;
    if (BuildObj(w, town, kBoatBuilding) != 0) return kNotReproduced;
    map::PlayerState* p = Player(w, w.localPlayer);
    if (!p) return kNotReproduced;
    p->resources[kGold] -= kBoatGold;
    p->resources[kWood] -= kBoatWood;
    return 0;
}

int BuyBuild(const ServicesWorld& w, int32_t town, int32_t b) {
    map::NewMapGame& g = *w.game;
    if (town < 0 || size_t(town) >= g.towns.size()) return kNotReproduced;
    const std::optional<CostList> l = BuildCostList(g.towns[size_t(town)], b, *w.buy->costs, w.buy->own->townConstants);
    map::PlayerState* p = Player(w, w.currentPlayer);
    if (!l || !p) return kNotReproduced;
    for (int i = 0; i < l->count; ++i) p->resources[size_t(l->types[size_t(i)])] -= l->amounts[size_t(i)];
    return 0;
}

int BuildObj(const ServicesWorld& w, int32_t town, int32_t b) {
    map::NewMapGame& g = *w.game;
    if (town < 0 || size_t(town) >= g.towns.size() || b < 0 || b >= game::kBuildingBitCount) return kNotReproduced;
    if (g.towns[size_t(town)].builtIncluded & BuildingBit(b)) return 0;
    return adv::BuildBuilding(g, town, b, true, true, *w.buy);
}

std::optional<bool> HallClick(const ServicesWorld& w, int32_t town, bool accept) {
    map::NewMapGame& g = *w.game;
    if (town < 0 || size_t(town) >= g.towns.size()) return std::nullopt;
    TownState& t = g.towns[size_t(town)];
    HeroState* h = TownHero(w, t);
    if (!h || !adv::HasArtifact(*h, kGrailArtifact) || (t.built & BuildingBit(kGrailBuilding)) || !w.currentLocalHuman)
        return true;
    if (t.buildable & BuildingBit(kGrailBuilding)) {
        if (!accept) return true;
        combat::RemoveArtifactById(*h, kGrailArtifact, *w.buy->own->tables);
        if (BuildObj(w, town, kGrailBuilding) != 0) return std::nullopt;
        const std::optional<bool> won = GrailBuildingWin(w);
        if (!won) return std::nullopt;
        if (*won) {
            ++w.buy->own->checkEndGameCalls;
            if (!w.buy->own->checkEndGame || w.buy->own->checkEndGame() != 0) return std::nullopt;
        }
        return false;
    }
    if (!g.flag90) g.flag90 = 1;  // "this town lacks faith": once
    return true;
}

}  // namespace h3::town
