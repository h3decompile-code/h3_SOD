#include "h3/town/recruit.h"

#include <cstring>

#include "h3/adv/ai_value.h"
#include "h3/adv/new_week.h"
#include "h3/game/game_ids.h"
#include "h3/game/hero_level.h"
#include "h3/game/player_did.h"
#include "h3/game/town_data.h"
#include "h3/mod/hdplus.h"

namespace h3::town {

namespace {

using map::kNotReproduced;

constexpr int32_t kSourceTown = 0x62;
constexpr uint32_t kSiegeWeapon = 0x40;
using C = content::CreatureId;
using A = content::ArtifactId;
constexpr int32_t kCatapult = content::Raw(C::Catapult), kBallista = content::Raw(C::Ballista),
                  kFirstAidTent = content::Raw(C::FirstAidTent), kAmmoCart = content::Raw(C::AmmoCart);
constexpr int32_t kCatapultArtifact = content::Raw(A::Catapult), kBallistaArtifact = content::Raw(A::Ballista),
                  kFirstAidTentArtifact = content::Raw(A::FirstAidTent), kAmmoCartArtifact = content::Raw(A::AmmoCart);
constexpr int32_t kGoldResource = content::Raw(content::Resource::Gold);  // the last resource; 0..5 the others
constexpr int32_t kRecruitSlots = 4;  // the dialog's creatures (monTypes / available)

// akCreatureTypeTraits[type]'s cost (+0x20, 7 int32) and attributes (+0x10) as the original reads them: the table's
// record, or for a type past it the exe's bytes there (game::CreatureRowAt). nullopt: unknown memory.
struct CreatureCost {
    uint32_t flags = 0;
    int32_t cost[game::kResourceCount] = {};
};

std::optional<CreatureCost> Creature(const RecruitWorld& w, int32_t type) {
    CreatureCost c;
    if (type >= 0 && size_t(type) < w.creatures->size()) {
        const game::CreatureInfo& info = (*w.creatures)[size_t(type)];
        c.flags = info.flags;
        std::memcpy(c.cost, info.cost, sizeof c.cost);
        return c;
    }
    if (!w.tables) return std::nullopt;
    const uint8_t* row = game::CreatureRowAt(*w.tables, type);
    if (!row) return std::nullopt;
    std::memcpy(&c.flags, row + 0x10, 4);
    std::memcpy(c.cost, row + 0x20, sizeof c.cost);
    return c;
}

// recruitUnit::updateCost: the gold, and the first other resource with a cost.
bool UpdateCost(RecruitUnit& u, const RecruitWorld& w) {
    const std::optional<CreatureCost> c = Creature(w, u.monsterType);
    if (!c) return false;
    u.goldPerTroop = c->cost[kGoldResource];
    u.altResource = -1;
    u.resourcesPerTroop = 0;
    for (int r = 0; r < kGoldResource; ++r)
        if (c->cost[r] != 0) {
            u.altResource = r;
            u.resourcesPerTroop = c->cost[r];
            break;
        }
    return true;
}

// The war machine's artifact (the switch inlined into update): catapult 3, ballista 4, first aid tent 6, ammo cart 5.
int32_t SiegeArtifact(int32_t type) {
    switch (type) {
    case kCatapult: return kCatapultArtifact;
    case kBallista: return kBallistaArtifact;
    case kFirstAidTent: return kFirstAidTentArtifact;
    case kAmmoCart: return kAmmoCartArtifact;
    default: return -1;
    }
}

game::HeroState* HeroOf(const RecruitWorld& w, int32_t id) {
    if (id < 0 || size_t(id) >= w.game->heroes.size()) return nullptr;
    return &w.game->heroes[size_t(id)];
}

}  // namespace

bool CanJoin(const ArmyRef& a, int32_t type) {
    for (int i = 0; i < game::kArmySlotCount; ++i)
        if (a.types[i] == type || a.types[i] == -1) return true;
    return false;
}

// armyGroup::getNumArmies GOG 0x44acc0: the slots with a type other than -1.
int32_t NumArmies(const ArmyRef& a) {
    int32_t n = 0;
    for (int i = 0; i < game::kArmySlotCount; ++i) n += a.types[i] != -1;
    return n;
}

std::optional<ArmyRef> TownArmy(map::NewMapGame& g, game::TownState& t) {
    if (t.garrisonHero < 0) return ArmyRef{t.garrisonTypes, t.garrisonCounts};
    if (size_t(t.garrisonHero) >= g.heroes.size()) return std::nullopt;
    game::HeroState& h = g.heroes[size_t(t.garrisonHero)];
    return ArmyRef{h.armyTypes, h.armyCounts};
}

std::optional<RecruitUnit> TownRecruit(const RecruitWorld& w, int32_t town, int32_t dwelling, int32_t inTownMainScreen) {
    map::NewMapGame& g = *w.game;
    if (town < 0 || size_t(town) >= g.towns.size()) return std::nullopt;
    game::TownState& t = g.towns[size_t(town)];
    const int type = int8_t(t.type);
    if (type < 0 || type >= game::kTownTypeCount || dwelling < 0 || dwelling >= game::kTownCreatureCount) return std::nullopt;
    RecruitUnit u;
    u.inTownMainScreen = inTownMainScreen;
    u.source = kSourceTown;
    u.hero = -1;
    u.monsterType = game::kTownCreatures[type][dwelling];
    u.numAvail = &t.recruits[dwelling];
    const std::optional<ArmyRef> army = TownArmy(g, t);
    if (!army) return std::nullopt;
    u.army = *army;
    u.armyIsTownGarrison = 1;
    u.viewOnly = uint8_t(int32_t(t.owner) != w.localPlayer);
    u.monTypes = {u.monsterType, -1, -1, -1};
    u.selected = 0;
    u.available = {u.numAvail, nullptr, nullptr, nullptr};
    if (dwelling >= game::kDwellingLevelCount) {
        u.monTypes[1] = game::kTownCreatures[type][dwelling - game::kDwellingLevelCount];
        u.available[1] = u.numAvail;
    }
    if (!UpdateCost(u, w)) return std::nullopt;
    return u;
}

void HdPlusTownPortal(RecruitUnit& u, const RecruitWorld& w, int32_t town) {
    if (mod::Current().hd.plus) u.viewOnly = uint8_t(int32_t(w.game->towns[size_t(town)].owner) != w.localPlayer);
}

std::optional<RecruitUnit> PortalRecruit(const RecruitWorld& w, int32_t town, bool& none) {
    none = false;
    map::NewMapGame& g = *w.game;
    if (town < 0 || size_t(town) >= g.towns.size()) return std::nullopt;
    game::TownState& t = g.towns[size_t(town)];
    if (t.portalCreature == -1) {
        if (!w.rng || !adv::SetSummoningGenerator(t, g.map.map.objects.dwellings, *w.creatures, *w.rng))
            return std::nullopt;
    }
    if (t.portalCreature == -1) {
        none = true;
        return std::nullopt;
    }
    const std::optional<ArmyRef> army = TownArmy(g, t);
    if (!army) return std::nullopt;
    RecruitUnit u;
    u.source = -1;
    u.viewOnly = 0;
    u.inTownMainScreen = 0;
    u.hero = -1;
    u.army = *army;
    u.armyIsTownGarrison = 1;
    u.monsterType = t.portalCreature;
    u.numAvail = &t.portalCount;
    u.selected = 0;
    u.monTypes = {t.portalCreature, -1, -1, -1};
    u.available = {&t.portalCount, nullptr, nullptr, nullptr};
    if (!UpdateCost(u, w)) return std::nullopt;
    return u;
}

std::optional<RecruitUnit> ArmyRecruit(const RecruitWorld& w, const ArmyRef& army, bool isGarrison, int32_t hero,
                                       const std::array<int32_t, 4>& types, const std::array<int16_t*, 4>& stocks) {
    RecruitUnit u;
    u.source = -1;
    u.viewOnly = 0;
    u.inTownMainScreen = 0;
    u.hero = hero;
    u.army = army;
    u.armyIsTownGarrison = uint8_t(isGarrison);
    // not ported: baseManager::baseManager GOG 0x44d530 - recruitUnit's manager base (the executive's list is h3/ui)
    // Inlined here: GameTime::get GOG 0x4f82e0 (g_timers[0] = now + 100: set by the caller, ScreenVisitWindows::Recruit)
    u.monsterType = types[0];
    u.numAvail = stocks[0];
    u.selected = 0;
    u.monTypes = types;
    u.available = stocks;
    if (!UpdateCost(u, w)) return std::nullopt;
    return u;
}

int Update(RecruitUnit& u, const RecruitWorld& w, int32_t slot) {
    if (slot == -1) slot = u.selected;
    if (slot < 0 || slot >= kRecruitSlots) return kNotReproduced;
    if (!UpdateCost(u, w)) return kNotReproduced;
    u.numAvail = u.available[size_t(slot)];
    if (!u.numAvail) return kNotReproduced;
    if (Creature(w, u.monsterType)->flags & kSiegeWeapon) {  // UpdateCost read the same row
        const game::HeroState* h = HeroOf(w, u.hero);
        if (!h) return kNotReproduced;
        const int16_t n = int16_t(1 - int(adv::HasArtifact(*h, SiegeArtifact(u.monsterType))));
        *u.numAvail = n < 0 ? 0 : n;
    }
    // HD+ (0x55097e): the watched player's resources.
    const int32_t payer = w.watchPlayer < 0 ? w.currentPlayer : mod::ShownPlayer(w.currentPlayer, w.watchPlayer);
    if (payer < 0 || payer >= map::kPlayerCount) return kNotReproduced;
    const map::PlayerState& p = w.game->players[size_t(payer)];
    if (u.goldPerTroop == 0) return kNotReproduced;
    const int32_t byGold = p.resources[kGoldResource] / u.goldPerTroop;
    if (u.altResource != -1) {
        if (u.resourcesPerTroop == 0) return kNotReproduced;
        const int32_t byResource = p.resources[size_t(u.altResource)] / u.resourcesPerTroop;
        u.maxAvail = byGold < byResource ? byGold : byResource;
    } else {
        u.maxAvail = byGold;
    }
    if (u.maxAvail > *u.numAvail) u.maxAvail = *u.numAvail;
    if (u.maxAvail < u.numberToBuy) u.numberToBuy = u.maxAvail;
    u.totalGold = u.numberToBuy * u.goldPerTroop;
    if (u.altResource == -1) u.resourcesPerTroop = 0;
    u.totalResources = u.numberToBuy * u.resourcesPerTroop;
    return 0;
}

int Select(RecruitUnit& u, const RecruitWorld& w, int32_t slot) {
    if (slot < 0 || slot >= kRecruitSlots) return kNotReproduced;
    if (u.selected == slot) return 0;  // the creature's window
    u.selected = slot;
    u.monsterType = u.monTypes[size_t(slot)];
    u.numberToBuy = 0;
    return Update(u, w, slot);
}

int Maximum(RecruitUnit& u, const RecruitWorld& w) {
    u.numberToBuy = u.maxAvail;
    return Update(u, w, -1);
}

int Quantity(RecruitUnit& u, const RecruitWorld& w, int32_t n) {
    u.numberToBuy = n;
    return Update(u, w, -1);
}

std::optional<AcceptResult> Accept(RecruitUnit& u, const RecruitWorld& w) {
    if (u.numberToBuy == 0 && u.monTypes[1] == -1) return AcceptResult::Closed;
    const std::optional<CreatureCost> c = Creature(w, u.monsterType);
    if (!c) return std::nullopt;
    const game::Doing doing(c->flags & kSiegeWeapon ? game::Did::kBuyMachine : game::Did::kRecruit, u.hero);
    if (c->flags & kSiegeWeapon) {
        game::HeroState* h = HeroOf(w, u.hero);
        if (!h) return std::nullopt;
        if (int8_t(h->backpackCount) + u.numberToBuy > game::kBackpackSize) return AcceptResult::Refused;
        for (int32_t i = 0; i < u.numberToBuy; ++i) {
            int32_t artifact = -1;
            if (u.monsterType == kBallista) artifact = kBallistaArtifact;
            else if (u.monsterType == kFirstAidTent) artifact = kFirstAidTentArtifact;
            else if (u.monsterType == kAmmoCart) artifact = kAmmoCartArtifact;
            if (artifact == -1) continue;
            if (!w.artifacts || map::GiveArtifactToHero(*h, {artifact, -1}, true, true, *w.artifacts) != 0)
                return std::nullopt;
        }
    } else if (!u.army.types) {
        return std::nullopt;  // the hero constructor's dialog has no army group (the original reads NULL)
    } else if (CanJoin(u.army, u.monsterType)) {
        game::AddStack(u.army.types, u.army.counts, u.monsterType, u.numberToBuy, -1);
    } else {
        return AcceptResult::Refused;
    }
    if (w.currentPlayer < 0 || w.currentPlayer >= map::kPlayerCount) return std::nullopt;
    map::PlayerState& p = w.game->players[size_t(w.currentPlayer)];
    p.resources[kGoldResource] -= u.goldPerTroop * u.numberToBuy;
    if (u.altResource != -1) p.resources[size_t(u.altResource)] -= u.resourcesPerTroop * u.numberToBuy;
    *u.numAvail = int16_t(*u.numAvail - int16_t(u.numberToBuy));
    u.numberToBuy = 0;
    if (u.monTypes[1] == -1 || u.source == kSourceTown) return AcceptResult::Closed;
    if (Update(u, w, u.selected) != 0) return std::nullopt;
    return AcceptResult::Stays;
}

}  // namespace h3::town
