#include "h3/adv/ai_town_visit.h"
#include "h3/game/town_past.h"
#include "h3/map/player_record.h"

#include <cmath>
#include <optional>

#include "h3/adv/ai_ids.h"
#include "h3/adv/ai_start_turn.h"
#include "h3/adv/ai_value.h"
#include "h3/adv/ownership.h"
#include "h3/combat/battle_end.h"
#include "h3/game/hero_level.h"
#include "h3/game/town_build.h"
#include "h3/map/newmap_heroes.h"
#include "h3/map/newmap_tail.h"
#include "h3/game/hero_skills.h"

namespace h3::adv {

namespace {
// The Dungeon's special building (the Academy of Battle Scholars): 1000 experience a visit.
constexpr float kDungeonExperience = 1000.0f;

using combat::AiArmy;
using game::BuildingBit;
using game::HeroArtifact;
using game::HeroState;
using game::TownState;
using map::kNotReproduced;

using B = content::BuildingId;
using T = content::TownType;

constexpr int32_t kGold = Raw(content::Resource::Gold), kTowns = kAiTownTypeCount;
constexpr int32_t kWood = Raw(content::Resource::Wood), kOre = Raw(content::Resource::Ore);
constexpr int32_t kGrailArtifact = Raw(content::ArtifactId::Grail), kSpellbook = Raw(content::ArtifactId::Spellbook),
                  kBallista = Raw(content::ArtifactId::Ballista), kAngelicAlliance = Raw(content::ArtifactId::AngelicAlliance);
constexpr int kMageGuild = Raw(B::MageGuild1), kMarketplace = Raw(B::Marketplace), kBlacksmith = Raw(B::Blacksmith),
              kSpecialBuilding = Raw(B::Special17), kExtra0 = Raw(B::Special21), kExtra1 = Raw(B::Special22),
              kExtra2 = Raw(B::Special23), kGrailBuilding = Raw(B::Grail), kDwelling0 = Raw(B::Dwelling1),
              kUpgradedDwelling0 = Raw(B::Dwelling1Upgraded);
constexpr int kTower = Raw(T::Tower), kInferno = Raw(T::Inferno), kDungeon = Raw(T::Dungeon),
              kStronghold = Raw(T::Stronghold), kFortress = Raw(T::Fortress), kConflux = Raw(T::Conflux);
constexpr int kVictoryBuildGrail = 4, kVictoryCaptureTown = 6;
constexpr int kWisdom = Raw(content::SecondarySkill::Wisdom);
constexpr int kSpellPower = Raw(content::PrimarySkill::SpellPower), kKnowledge = Raw(content::PrimarySkill::Knowledge);
constexpr int32_t kCure = Raw(content::SpellId::Cure), kDispel = Raw(content::SpellId::Dispel);
constexpr int32_t kMerchantSlots = 7;      // an artifact merchant's / black market's artifacts (game+0x1f664)
constexpr int32_t kMaxMarkets = 10;        // the purchase efficiency table's last row (kArtifactPurchaseEfficiency)
constexpr int32_t kBlackMarketMarkets = 5; // a black market prices its artifacts as with five marketplaces
constexpr int32_t kUniversitySkills = 4;   // the skills a university offers
// g_artifactPurchaseEfficency 0x678370 (by the number of marketplaces, at most 10).
constexpr std::array<float, 11> kArtifactPurchaseEfficiency = {0.0f, 0.2f, 0.25f, 0.3f, 0.35f, 0.4f,
                                                                0.45f, 0.5f, 0.55f, 0.6f, 0.6f};
// type_university::initializeMagicSkills GOG 0x5d2d80: the town university's skills, Fire, Air, Water and Earth Magic.
constexpr std::array<int32_t, kUniversitySkills> InitializeMagicSkills() {
    return {Raw(content::SecondarySkill::FireMagic), Raw(content::SecondarySkill::AirMagic),
            Raw(content::SecondarySkill::WaterMagic), Raw(content::SecondarySkill::EarthMagic)};
}
constexpr std::array<int32_t, kUniversitySkills> kMagicSkills = InitializeMagicSkills();
// siegeArtifactToCreature 0x550360: the catapult, ballista, ammo cart and first aid tent (artifacts 3..6).
constexpr int32_t kSiegeCreature[4] = {Raw(content::CreatureId::Catapult), Raw(content::CreatureId::Ballista),
                                      Raw(content::CreatureId::AmmoCart), Raw(content::CreatureId::FirstAidTent)};

// _ftol: fistp to a 64-bit integer (truncating), the low dword returned; out of range or NaN the 64-bit integer
// indefinite 0x8000000000000000, whose low dword is 0 (a price over zero markets).
int32_t Ftol(double v) {
    if (!(std::fabs(v) < 9223372036854775808.0)) return 0;
    return int32_t(uint32_t(uint64_t(int64_t(std::trunc(v)))));
}

bool Included(const TownState& t, int b) { return (t.builtIncluded & BuildingBit(b)) != 0; }
bool Built(const TownState& t, int b) { return (t.built & BuildingBit(b)) != 0; }

HeroState* HeroAt(map::NewMapGame& g, int32_t id) {
    return id >= 0 && size_t(id) < g.heroes.size() ? &g.heroes[size_t(id)] : nullptr;
}

game::OwnerTowns OwnerTownsOf(const map::NewMapGame& g, int32_t owner) {
    game::OwnerTowns o;
    if (owner < 0 || owner >= map::kPlayerCount) return o;
    o.count = g.playerTowns[size_t(owner)].count;
    o.towns = g.playerTowns[size_t(owner)].towns.data();
    o.player = owner;
    return o;
}

// hero::getPrimarySkillTotal: the four skills as getPrimarySkill clamps them, summed as a short.
int16_t PrimaryTotal(const HeroState& h) { return game::PrimarySkillTotal(h); }

// hero::hasArtifact: worn or in the backpack.
bool HeroHasArtifact(const HeroState& h, int32_t artifact) {
    for (const HeroArtifact& a : h.bodyArtifacts)
        if (a.id == artifact) return true;
    for (const HeroArtifact& a : h.backpack)
        if (a.id == artifact) return true;
    return false;
}

// town::getArmy: the garrison hero's army, else the town's own.
struct TownArmy {
    int32_t* types = nullptr;
    int32_t* counts = nullptr;
    AiArmy Copy() const {
        AiArmy a;
        for (int i = 0; i < kAiArmySlots; ++i) {
            a.types[size_t(i)] = types[i];
            a.counts[size_t(i)] = counts[i];
        }
        return a;
    }
    void Set(const AiArmy& a) const {
        for (int i = 0; i < kAiArmySlots; ++i) {
            types[i] = a.types[size_t(i)];
            counts[i] = a.counts[size_t(i)];
        }
    }
};
std::optional<TownArmy> ArmyOf(map::NewMapGame& g, TownState& t) {
    // Inlined here: town::getArmy GOG 0x5c1460
    if (t.garrisonHero >= 0) {
        HeroState* h = HeroAt(g, t.garrisonHero);
        if (!h) return std::nullopt;
        return TownArmy{h->armyTypes, h->armyCounts};
    }
    return TownArmy{t.garrisonTypes, t.garrisonCounts};
}

AiArmy HeroArmy(const HeroState& h) {
    AiArmy a;
    for (int i = 0; i < kAiArmySlots; ++i) {
        a.types[size_t(i)] = h.armyTypes[i];
        a.counts[size_t(i)] = h.armyCounts[i];
    }
    return a;
}
void SetHeroArmy(HeroState& h, const AiArmy& a) {
    for (int i = 0; i < kAiArmySlots; ++i) {
        h.armyTypes[i] = a.types[size_t(i)];
        h.armyCounts[i] = a.counts[size_t(i)];
    }
}

struct Visit {
    TownVisitWorld& w;
    map::NewMapGame& g;
    TownBuyContext& buy;
    const combat::CombatContext& c;

    int Fail(const char* step) {
        if (!w.failedStep) w.failedStep = step;
        return kNotReproduced;
    }
    void Changed() const {
        if (w.playersChanged) w.playersChanged();
    }
    // game::townAlreadyBuiltOn (inlined: m_towns[number].m_builtThisTurn, the vector unchecked). A hacked number past
    // the towns reads the heap after the vector (BT-Q8-9): nullopt (refused).
    std::optional<bool> AlreadyBuilt(const TownState& t) const {
        if (size_t(t.number) >= g.towns.size()) return std::nullopt;
        return g.towns[t.number].builtThisTurn != 0;
    }
    map::PlayerState& Current() { return g.players[size_t(w.currentPlayer)]; }

    std::optional<bool> CanBuild(const TownState& t, int b) const {
        return game::CanBuild(t, b, g.towns, *buy.own->townConstants, uint8_t(g.tutorial), OwnerTownsOf(g, t.owner));
    }
    std::optional<game::ResourceCost> Cost(const TownState& t, int b) const {
        return game::BuildCost(t, b, *buy.costs, buy.own->townConstants);
    }
    int BuyBuilding(int32_t town, int b, bool& bought) {
        const int r = adv::BuyBuilding(g, town, b, buy, bought);
        Changed();
        return r;
    }
    // aiResourceCost(player, cost) with the player's own AI resource values (playerData +0x128).
    int32_t ResourceCost(int32_t player, const int32_t* cost) const {
        AiPlayer p;
        p.resourceValue = g.players[size_t(player)].aiResourceValue;
        return AiResourceCost(p, cost);
    }
    // hero::giveArtifact(artifact, announce, checkEnd) during play.
    int GiveArtifact(HeroState& h, int32_t artifact, bool announce, bool checkEnd) {
        // host: askAssembly - formatString GOG 0x50c600 (the assembly prompt, play/ai_turn.cpp)
        map::OwnedArtifactContext oc;
        oc.tables = c.tables;
        oc.world = w.equip.heroWorld;
        oc.players = &g.players;
        oc.header = &g.map.header;
        oc.isDead = &g.isDead;
        oc.activePlayerSet = buy.own->activePlayer;
        oc.currentPlayer = buy.own->localPlayer;
        oc.bigCampaignIndex = g.bigCampaignIndex;
        oc.campaignMapIndex = g.campaignMapIndex;
        oc.localPlayer = buy.own->localGamePos ? buy.own->localGamePos() : buy.own->localPlayer;
        oc.askAssembly = w.askAssembly;
        oc.checkArtifactWin = w.checkArtifactWin;
        // hero::giveArtifact's checkEndGame(0) after a met artifact victory (AI-22: unset, a won "acquire artifact"
        // victory through an AI town visit's purchase refused).
        oc.checkEndGame = [this] {
            ++buy.own->checkEndGameCalls;
            return buy.own->checkEndGame ? buy.own->checkEndGame() : int(kNotReproduced);
        };
        return map::GiveArtifactToHero(h, {artifact, -1}, announce, checkEnd, oc) == 0 ? 0 : Fail("giveArtifact");
    }

    // VictoryConditionStruct::checkForGrailBuildingWin GOG 0x5f1ef0.
    std::optional<bool> GrailBuildingWin() {
        map::MapHeader& hd = g.map.header;
        if (hd.U8(0x30) != kVictoryBuildGrail || !buy.own->activePlayer) return false;
        const int32_t local = buy.own->localPlayer;
        if (local < 0 || local >= map::kPlayerCount) return std::nullopt;
        if (g.isDead[size_t(local)]) return false;
        const uint32_t grail = MakePoint(hd.I32(0x48), hd.I32(0x4c), hd.I32(0x50)) & kPointMask;
        const uint32_t any = MakePoint(-1, -1, -1) & kPointMask;
        const int8_t team = int8_t(hd.U8(0x0d + size_t(local)));
        for (int p = 0; p < map::kPlayerCount; ++p) {
            if (int8_t(hd.U8(0x0d + size_t(p))) != team) continue;
            const map::PlayerTowns& pt = g.playerTowns[size_t(p)];
            for (int j = 0; j < pt.count; ++j) {
                // townIds[j] unchecked: a hacked count reads the record's next fields (map::PlayerTownAt).
                const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, p, j);
                if (!slot) return std::nullopt;
                const int32_t ti = *slot;
                if (ti < 0 || size_t(ti) >= g.towns.size()) return std::nullopt;
                const TownState& t = g.towns[size_t(ti)];
                const uint32_t here = MakePoint(t.x, t.y, t.z) & kPointMask;
                if ((here == grail || any == grail) && Included(t, kGrailBuilding)) {
                    hd.SetU8(0x78, 1);
                    hd.SetU8(0x79, uint8_t(t.owner));
                    return true;
                }
            }
        }
        return false;
    }

    int ConsiderGarrisoning(HeroState& h, TownState& t) {
        if (Current().heroCount < 2 || !g.difficulty || t.unk03 != 0) return 0;
        HeroState* second = nullptr;
        if (t.garrisonHero != -1) {
            second = HeroAt(g, t.garrisonHero);
            if (!second) return Fail("considerGarrisoning: the garrison hero");
            if (PrimaryTotal(*second) >= PrimaryTotal(h)) return 0;
        }
        // shouldGarrisonTown: the capture-town victory's town, by a hero other than the local player's best.
        const map::MapHeader& hd = g.map.header;
        if (int8_t(hd.U8(0x30)) != kVictoryCaptureTown) return 0;
        const int32_t id = TownIdAt(g, hd.I32(0x48), hd.I32(0x4c), hd.I32(0x50));
        if (id < 0 || id != t.number) return 0;
        const int32_t local = buy.own->localPlayer;
        if (local < 0 || local >= map::kPlayerCount) return Fail("considerGarrisoning: the local player");
        const map::PlayerState& lp = g.players[size_t(local)];
        const HeroState* best = nullptr;
        int16_t bestSkill = 0;
        for (int i = 0; i < lp.heroCount; ++i) {
            // heroes[i] unchecked: a hacked count reads the record's next fields (map::PlayerHeroAt).
            const std::optional<int32_t> slot = map::PlayerHeroAt(lp.heroes, local, i);
            if (!slot) return Fail("considerGarrisoning: the local player's heroes past the known record");
            const HeroState* x = HeroAt(g, *slot);
            if (!x) return Fail("getBestHero");
            const int16_t skill = PrimaryTotal(*x);
            if (skill >= bestSkill) {
                bestSkill = skill;
                best = x;
            }
        }
        if (&h == best) return 0;
        h.movement = 0;
        if (h.owner < 0 || h.owner >= map::kPlayerCount) return Fail("considerGarrisoning: the owner");
        const std::optional<bool> alliance = HasGivenArtifact(g, h.owner, kAngelicAlliance, *c.tables);
        if (!alliance) return Fail("considerGarrisoning: hasGivenArtifact");
        const std::optional<TownArmy> army = ArmyOf(g, t);
        if (!army) return Fail("considerGarrisoning: the town's army");
        AiArmy source = army->Copy();
        AiCreatureSwapper swapper;
        const bool ok = AiDoSwap(swapper, h, source, second, uint8_t(*alliance), *w.creatures);
        army->Set(source);
        if (!ok) return Fail(swapper.endless ? "considerGarrisoning: doSwap never ends in the original" : "considerGarrisoning: doSwap");
        if (!second) {
            if (!MergeArmies(h.armyTypes, h.armyCounts, army->types, army->counts, c))
                return Fail("mergeArmies");
            for (int i = 0; i < kAiArmySlots; ++i) {  // armyGroup::initialize
                army->types[i] = -1;
                army->counts[i] = 0;
            }
        }
        return 0;
    }

    int BuyCreatures(HeroState& h, int32_t town) {
        // Inlined here: armyGroup::getNumArmies GOG 0x44acc0 (the inlined doSwap's loop test: Swap::NumArmies)
        TownState& t = g.towns[size_t(town)];
        const int32_t team = h.owner;  // g_aiPlayers[hero owner]
        map::PlayerState& player = g.players[size_t(team)];
        AiCreatureSwapper p;
        // Inlined here: type_AI_creature_purchaser::set GOG 0x42d1b0 (AiPurchaserForTown, here and after the build;
        // its constructor fields it also rewrites are the same or set again before use)
        if (!AiPurchaserForTown(p, h.owner, t.type, t.recruits, *c.tables->constants)) return Fail("buyCreatures: set");
        HeroState* garrison = t.garrisonHero > -1 ? HeroAt(g, t.garrisonHero) : nullptr;
        if (t.garrisonHero > -1 && !garrison) return Fail("buyCreatures: the garrison hero");
        // The town's own garrison hero buying: town::getArmy is the hero's army, so doSwap's and doPurchase's two
        // armies are one (`own`).
        const bool own = garrison == &h;
        const std::optional<bool> alliance = HasGivenArtifact(g, h.owner, kAngelicAlliance, *c.tables);
        if (!alliance) return Fail("buyCreatures: hasGivenArtifact");
        const uint8_t aa = uint8_t(*alliance);
        const std::optional<TownArmy> army = ArmyOf(g, t);
        if (!army) return Fail("buyCreatures: the town's army");
        AiArmy townArmy = army->Copy();
        // GOG's buyCreatures also calls hero::getPrimarySkillTotal GOG 0x4e5960 itself (doSwap's inlined value
        // helpers): AiDoSwap does it.
        bool ok = AiDoSwap(p, h, townArmy, garrison, aa, *w.creatures, own);
        if (!own) army->Set(townArmy);
        if (!ok) return Fail(p.endless ? "buyCreatures: doSwap never ends in the original" : "buyCreatures: doSwap");
        p.subtractCostMode = 0;
        auto morale = [&]() { return combat::HeroMoraleBonus(h, nullptr, false, true, c, *w.creatures->towns); };
        {
            const std::optional<int32_t> m = morale();
            if (!m) return Fail("buyCreatures: getMorale");
            AiArmy heroArmy = HeroArmy(h);
            ok = AiDoPurchase(p, heroArmy, int16_t(*m), own ? &heroArmy : &townArmy, player.resources, true, aa,
                              *w.creatures);
            SetHeroArmy(h, heroArmy);
            if (!own) army->Set(townArmy);
            Changed();
            if (!ok) return Fail("buyCreatures: doPurchase");
        }
        const std::optional<bool> built = AlreadyBuilt(t);
        if (!built) return Fail("buyCreatures: townAlreadyBuiltOn of a number past the towns");
        if (*built) return 0;
        if (!g.difficulty && !IsHumanAlly(g, buy.own->localPlayer)) return 0;
        const std::optional<uint64_t> mask = BuildableMask(t, g, *buy.own->townConstants);
        if (!mask) return Fail("buyCreatures: getBuildableMask");
        const std::optional<int32_t> m = morale();
        if (!m) return Fail("buyCreatures: getMorale");
        int32_t bestValue = 0, bestBuilding = 0;
        for (int b = kDwelling0; b <= kDwelling0 + 6; ++b) {
            if (!(*mask & BuildingBit(b))) continue;
            const int32_t creature = c.tables->constants->creatureUpgrades[t.type * 14 + (b - kDwelling0)];
            if (creature < 0 || size_t(creature) >= c.creatures->size()) return Fail("buyCreatures: the creature");
            const std::optional<game::ResourceCost> cost = Cost(t, b);
            if (!cost) return Fail("buyCreatures: the cost");
            std::array<int32_t, kAiResourceCount> funds;
            bool affordable = true;
            for (int r = 0; r < kAiResourceCount; ++r) {
                funds[size_t(r)] = player.resources[size_t(r)] - cost->r[r];
                if (funds[size_t(r)] < 0) affordable = false;
            }
            if (!affordable) continue;
            const int16_t amount = int16_t((*c.creatures)[size_t(creature)].grow);
            AiPurchaserForCreature(p, h.owner, creature, amount, false);
            p.subtractCostMode = 0;
            const AiArmy heroArmy = HeroArmy(h);
            const AiArmy* adjacent = own ? &heroArmy : &townArmy;
            const std::optional<int32_t> v = AiPurchaseValue(p, heroArmy, int16_t(*m), adjacent, funds, aa, *w.creatures);
            if (!v) return Fail("buyCreatures: getPurchaseValue");
            if (*v > bestValue) {
                bestValue = *v;
                bestBuilding = b;
            }
        }
        if (bestValue <= 0) return 0;
        const std::optional<game::ResourceCost> cost = Cost(t, bestBuilding);
        if (!cost) return Fail("buyCreatures: the cost");
        if (BuildBuilding(g, town, bestBuilding, true, true, buy) != 0) return Fail("buyCreatures: buildBuilding");
        for (int r = 0; r < kAiResourceCount; ++r) player.resources[size_t(r)] -= cost->r[r];
        Changed();
        if (!AiPurchaserForTown(p, h.owner, t.type, t.recruits, *c.tables->constants)) return Fail("buyCreatures: set");
        p.subtractCostMode = 0;
        // town::getArmy again (buildBuilding may have changed nothing of it, but the copy is read back).
        townArmy = army->Copy();
        AiArmy heroArmy = HeroArmy(h);
        ok = AiDoPurchase(p, heroArmy, int16_t(*m), own ? &heroArmy : &townArmy, player.resources, true, aa,
                          *w.creatures);
        SetHeroArmy(h, heroArmy);
        if (!own) army->Set(townArmy);
        Changed();
        return ok ? 0 : Fail("buyCreatures: doPurchase");
    }

    int BuyMageGuild(HeroState& h, int32_t town) {
        TownState& t = g.towns[size_t(town)];
        const int32_t team = h.owner;
        const AiPlayerState& ai = (*w.ai)[size_t(team)];
        const int32_t building = t.mageLevel;
        if (building >= 5 || building >= h.secSkill[kWisdom] + 2) return 0;
        std::optional<bool> can = CanBuild(t, building);
        if (!can) return Fail("buyMageGuild: canBuild");
        if (!*can) return 0;
        auto skill = [&](int k) {
            const int8_t v = h.primarySkill[k];
            return v > kAiPrimarySkillCap ? kAiPrimarySkillCap : v > 0 ? int32_t(v) : 1;
        };
        if ((skill(kSpellPower) < 3 || skill(kKnowledge) < 3) && (building > 0 || h.availableSpells[kCure] || h.availableSpells[kDispel])) return 0;
        if (building > 0 || ai.resourceSupply[kWood] < ai.resourceDemand[kWood] || ai.resourceSupply[kOre] < ai.resourceDemand[kOre]) {
            const map::PlayerTowns& pt = g.playerTowns[size_t(team)];
            for (int i = 0; i < pt.count; ++i) {
                const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, team, i);
                if (!slot) return Fail("buyMageGuild: a town slot past the known record");
                const int32_t oi = *slot;
                if (oi < 0 || size_t(oi) >= g.towns.size()) return Fail("buyMageGuild: a town");
                const TownState& o = g.towns[size_t(oi)];
                const int32_t level = o.mageLevel;
                if (level > building && level < h.secSkill[kWisdom] + 2) {
                    can = CanBuild(o, o.mageLevel);
                    if (!can) return Fail("buyMageGuild: canBuild");
                    if (*can) return 0;
                }
            }
        }
        const std::optional<game::ResourceCost> cost = Cost(t, building);
        if (!cost) return Fail("buyMageGuild: the cost");
        if (!buy.tradeResources || buy.tradeResources(team, cost->r) != 0) return Fail("buyMageGuild: tradeResources");
        Changed();
        const std::optional<bool> affordable = CanBuy(t, building, buy.own->localPlayer, g, buy);
        if (!affordable) return Fail("buyMageGuild: canBuy");
        std::optional<bool> built = false;
        if (*affordable) built = AlreadyBuilt(t);  // && short-circuits: read only for an affordable guild
        if (!built) return Fail("buyMageGuild: townAlreadyBuiltOn of a number past the towns");
        if (*affordable && !*built) {
            bool bought = false;
            if (BuyBuilding(town, building, bought) != 0) return Fail("buyMageGuild: buyBuilding");
        }
        return 0;
    }

    int UpgradeCreatures(HeroState& h, const TownState& t) {
        map::PlayerState& cur = Current();
        for (int d = 0; d < 7; ++d) {
            if (!Included(t, kUpgradedDwelling0 + d)) continue;
            // g_dwellingType[type][d], [d + 7] of the signed type byte: 9..127 read the .data after the 9 rows (TH-Q1,
            // game::TownCreatureAt); a negative type the run-time globals before them (refused).
            const std::optional<int32_t> upgradeWord = game::TownCreatureAt(int8_t(t.type), d + 7);
            const std::optional<int32_t> baseWord = game::TownCreatureAt(int8_t(t.type), d);
            if (!upgradeWord || !baseWord) return Fail("upgradeCreatures: g_dwellingType before the table");
            const int32_t upgrade = *upgradeWord;
            const int32_t base = *baseWord;
            for (int slot = 0; slot < kAiArmySlots; ++slot) {
                if (h.armyTypes[slot] != base) continue;
                const int32_t type = h.armyTypes[slot];
                if (type < 0 || size_t(type) >= c.creatures->size() || upgrade < 0 ||
                    size_t(upgrade) >= c.creatures->size())
                    return Fail("upgradeCreatures: the creature");
                const int32_t* baseCost = (*c.creatures)[size_t(type)].cost;
                const int32_t* upCost = (*c.creatures)[size_t(upgrade)].cost;
                const int32_t amount = h.armyCounts[slot];
                int32_t difference[kAiResourceCount];
                int r = 0;
                for (; r < kAiResourceCount; ++r) {
                    difference[r] = int32_t(uint32_t(upCost[r] - baseCost[r]) * uint32_t(amount));
                    if (difference[r] > cur.resources[size_t(r)]) break;
                }
                if (r < kAiResourceCount) continue;
                for (r = 0; r < kAiResourceCount; ++r) cur.resources[size_t(r)] -= difference[r];
                h.armyTypes[slot] = upgrade;
                Changed();
            }
        }
        return 0;
    }

    int BuySpecialBuilding(HeroState& h, int32_t town) {
        TownState& t = g.towns[size_t(town)];
        if (h.owner != t.owner) return 0;
        const std::optional<bool> built = AlreadyBuilt(t);
        if (!built) return Fail("buySpecialBuilding: townAlreadyBuiltOn of a number past the towns");
        if (*built) return 0;
        int building = -1;
        switch (t.type) {
        case kTower: case kInferno: case kDungeon: case kStronghold: building = kExtra2; break;
        case kFortress: building = kSpecialBuilding; break;
        case kConflux: building = kExtra0; break;
        default: return 0;
        }
        const std::optional<bool> can = CanBuild(t, building);
        if (!can) return Fail("buySpecialBuilding: canBuild");
        if (!*can) return 0;
        bool want = false;
        if (t.type == kConflux) {
            const std::optional<int32_t> v = UniversityValue(h, false);
            if (!v) return Fail("buySpecialBuilding: valueOfUniversity");
            want = *v > 0;
        } else {
            const std::optional<game::ResourceCost> cost = Cost(t, building);
            if (!cost) return Fail("buySpecialBuilding: the cost");
            const int32_t rc = ResourceCost(h.owner, cost->r);
            switch (t.type) {
            case kTower: want = rc < int32_t(h.aiKnowledgeEffectiveness); break;
            case kInferno: want = rc < int32_t(h.aiSpellPowerEffectiveness); break;
            case kDungeon: want = ExperienceWorthCost(rc, kDungeonExperience, h.aiExperienceEffectiveness); break;
            default: {  // Stronghold, Fortress: a level's experience at the hero's value of experience
                // Inlined here: hero::getExperienceIncrement GOG 0x4da420 (next - now)
                const std::optional<int32_t> next = game::ExperienceForLevel(h.level + 1, *buy.level->constants);
                const std::optional<int32_t> now = game::ExperienceForLevel(h.level, *buy.level->constants);
                if (!next || !now) return Fail("buySpecialBuilding: getExperienceIncrement");
                want = ExperienceWorthCost(rc, float(*next - *now), h.aiExperienceEffectiveness);
            }
            }
        }
        if (!want) return 0;
        bool bought = false;
        return BuyBuilding(town, building, bought) == 0 ? 0 : Fail("buySpecialBuilding: buyBuilding");
    }

    // valueOfUniversity GOG 0x525bf0 (hero, the magic skills, mustPay).
    std::optional<int32_t> UniversityValue(const HeroState& h, bool mustPay) {
        if (h.secSkillCount >= 8) return 0;
        if (mustPay && Current().resources[kGold] < 2000) return 0;
        if (h.heroClass < 0 || size_t(h.heroClass) >= w.level->tables->classes->size()) return std::nullopt;
        const game::HeroClassInfo& cls = (*w.level->tables->classes)[size_t(h.heroClass)];
        int32_t total = 0;
        for (const int32_t skill : kMagicSkills) {
            if (!cls.secondaryChance[skill] || h.secSkill[skill] > 0) continue;
            const std::optional<bool> wants = game::WantsSkill(h, skill, *w.level, true);
            if (!wants) return std::nullopt;
            if (!*wants) continue;
            const std::optional<int32_t> v = game::SkillValue(h, skill, *w.level, true);
            if (!v) return std::nullopt;
            total = int32_t(uint32_t(total) + uint32_t(*v));
        }
        return total;
    }

    // aiVisitUniversity GOG 0x524ed0 (hero, the university's four skills; aiEnterTown: the magic skills).
    int VisitUniversity(HeroState& h, const std::array<int32_t, kUniversitySkills>& skills = kMagicSkills) {
        if (h.secSkillCount >= 8) return 0;
        map::PlayerState& cur = Current();
        if (cur.resources[kGold] < 2000) return 0;
        if (h.heroClass < 0 || size_t(h.heroClass) >= w.level->tables->classes->size())
            return Fail("aiVisitUniversity: the class");
        const game::HeroClassInfo& cls = (*w.level->tables->classes)[size_t(h.heroClass)];
        do {
            int32_t bestSkill = -1, bestValue = 0;
            for (const int32_t skill : skills) {
                if (skill < 0 || skill >= game::kSecondarySkillCount) return Fail("aiVisitUniversity: a skill");
                if (!cls.secondaryChance[skill] || h.secSkill[skill] >= 1) continue;
                const std::optional<bool> wants = game::WantsSkill(h, skill, *w.level, true);
                if (!wants) return Fail("aiVisitUniversity: wantsSkill");
                if (!*wants) continue;
                const std::optional<int32_t> v = game::SkillValue(h, skill, *w.level, true);
                if (!v) return Fail("aiVisitUniversity: getSkillValue");
                if (*v >= bestValue) {
                    bestValue = *v;
                    bestSkill = skill;
                }
            }
            if (bestSkill == -1) return 0;
            game::LearnSecondarySkill(h, bestSkill, 1);
            cur.resources[kGold] -= 2000;
            Changed();
        } while (cur.resources[kGold] >= 2000);
        return 0;
    }

    // getArtifactPurchaseValue(artifact, markets, funds): 0 when not affordable from funds, else the local player's
    // value of it less the price at the current player's value of the resource, at least 0.
    std::optional<int32_t> PurchaseValue(int32_t artifact, int32_t markets, const int32_t* funds) {
        if (artifact == -1) return 0;
        int32_t resource = kGold;
        const std::optional<int32_t> price = ArtifactPurchasePrice(w, artifact, markets, resource);
        if (!price) return std::nullopt;
        if (*price > funds[resource]) return 0;
        const std::optional<int32_t> value =
            AiValueOfArtifactForPlayer({artifact, -1}, buy.own->localPlayer, *w.equip.artifacts);
        if (!value) return std::nullopt;
        const int32_t v = Ftol(double(*value) - double(*price) * Current().aiResourceValue[size_t(resource)]);
        return v < 0 ? 0 : v;
    }

    // buyArtifacts(hero, artifactList, marketCount) GOG 0x524400: the list's artifacts bought while one is worth it.
    int BuyArtifactList(HeroState& h, int32_t* list, int32_t markets) {
        map::PlayerState& cur = Current();
        // Inlined here: hero::getNumberInBackpack GOG 0x4d90c0 (the backpack count)
        for (;;) {
            if (int8_t(h.backpackCount) == game::kBackpackSize) return 0;
            int best = -1;
            int32_t bestValue = 0;
            for (int i = 0; i < kMerchantSlots; ++i) {
                if (list[i] == -1) continue;
                const std::optional<int32_t> v = PurchaseValue(list[i], markets, cur.resources.data());
                if (!v) return Fail("buyArtifacts: getArtifactPurchaseValue");
                if (*v > bestValue) {
                    bestValue = *v;
                    best = i;
                }
            }
            if (best < 0) return AiEquipArtifacts(h, w.equip) == 0 ? 0 : Fail("aiEquipArtifacts");
            int32_t resource = kGold;
            const std::optional<int32_t> price = ArtifactPurchasePrice(w, list[best], markets, resource);
            if (!price) return Fail("buyArtifacts: getArtifactPurchasePrice");
            cur.resources[size_t(resource)] -= *price;
            if (GiveArtifact(h, list[best], true, true) != 0) return kNotReproduced;
            list[best] = -1;
            Changed();
        }
    }

    int BuyArtifacts(HeroState& h, int32_t town) {
        TownState& t = g.towns[size_t(town)];
        if (t.type != kTower && t.type != kDungeon) return 0;
        map::PlayerState& cur = Current();
        const map::PlayerTowns& pt = g.playerTowns[size_t(w.currentPlayer)];
        int32_t markets = 0;
        for (int i = 0; i < pt.count; ++i) {
            const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, w.currentPlayer, i);
            if (!slot) return Fail("buyArtifacts: a town slot past the known record");
            const int32_t oi = *slot;
            if (oi < 0 || size_t(oi) >= g.towns.size()) return Fail("buyArtifacts: a town");
            if (Included(g.towns[size_t(oi)], kMarketplace)) ++markets;
        }
        if (markets > 10) markets = 10;
        if (!Included(t, kSpecialBuilding)) {
            const std::optional<bool> can = CanBuild(t, kSpecialBuilding);
            if (!can) return Fail("buyArtifacts: canBuild");
            if (!*can) return 0;
            const std::optional<game::ResourceCost> cost = Cost(t, kSpecialBuilding);
            if (!cost) return Fail("buyArtifacts: the cost");
            int32_t funds[kAiResourceCount];
            for (int r = 0; r < kAiResourceCount; ++r) {
                funds[r] = cur.resources[size_t(r)] - cost->r[r];
                if (funds[r] < 0) return 0;
            }
            int32_t value = 0;
            for (int i = 0; i < kMerchantSlots; ++i) {
                const std::optional<int32_t> v = PurchaseValue(g.merchant[size_t(i)], markets, funds);
                if (!v) return Fail("buyArtifacts: getArtifactPurchaseValue");
                value = int32_t(uint32_t(value) + uint32_t(*v));
            }
            if (value < ResourceCost(buy.own->localPlayer, cost->r)) return 0;
            bool bought = false;
            if (BuyBuilding(town, kSpecialBuilding, bought) != 0) return Fail("buyArtifacts: buyBuilding");
        }
        return BuyArtifactList(h, g.merchant.data(), markets);
    }

    int BuySiegeEngine(HeroState& h, int32_t town, int building, int32_t engine) {
        // Inlined here: hero::hasArtifact GOG 0x4d91b0 (HeroHasArtifact)
        if (HeroHasArtifact(h, engine)) return 0;
        const std::optional<int32_t> value = AiValueOfArtifact({engine, -1}, h, false, true, *w.equip.artifacts);
        if (!value) return Fail("buySiegeEngine: aiGetValueOfArtifact");
        // Inlined here: siegeArtifactToCreature GOG 0x550360: -1 for an engine outside 3..6 (a hacked town type's engine, read past
        // g_blacksmithArtifacts); akCreatureTypeTraits[creature].cost is read only after the value test.
        const int32_t creature = engine >= 3 && engine <= 6 ? kSiegeCreature[engine - 3] : -1;
        if (!*value) return 0;
        int32_t cost[kAiResourceCount];
        if (creature >= 0 && size_t(creature) < c.creatures->size()) {
            for (int r = 0; r < kAiResourceCount; ++r) cost[r] = (*c.creatures)[size_t(creature)].cost[r];
        } else {
            // Row -1 (or another row outside the table): the exe's bytes there (game::CreatureRowAt).
            for (int r = 0; r < kAiResourceCount; ++r) {
                const std::optional<int32_t> v = game::CreatureRowI32(*c.tables, creature, size_t(0x20 + 4 * r));
                if (!v) return Fail("buySiegeEngine: the creature row (unknown memory)");
                cost[r] = *v;
            }
        }
        map::PlayerState& cur = Current();
        for (int r = 0; r < kAiResourceCount; ++r)
            if (cur.resources[size_t(r)] < cost[r]) return 0;
        if (!Included(g.towns[size_t(town)], building)) {
            bool bought = false;
            if (BuyBuilding(town, building, bought) != 0) return Fail("buySiegeEngine: buyBuilding");
            if (!bought) return 0;
            for (int r = 0; r < kAiResourceCount; ++r)
                if (cur.resources[size_t(r)] < cost[r]) return 0;
        }
        for (int r = 0; r < kAiResourceCount; ++r) cur.resources[size_t(r)] -= cost[r];
        Changed();
        return GiveArtifact(h, engine, true, true);
    }
};

}  // namespace

bool MergeArmies(int32_t types[kAiArmySlots], int32_t counts[kAiArmySlots], int32_t sourceTypes[kAiArmySlots],
                 int32_t sourceCounts[kAiArmySlots],
                 const combat::CombatContext& c) {
    auto aiValue = [&](int32_t type) -> std::optional<int32_t> {
        if (type < 0 || size_t(type) >= c.creatures->size()) return std::nullopt;
        return (*c.creatures)[size_t(type)].aiValue;
    };
    auto canJoin = [&](int32_t type) {
        for (int i = 0; i < kAiArmySlots; ++i)
            if (types[i] == type || types[i] == -1) return true;
        return false;
    };
    for (int guard = 0;; ++guard) {
        if (guard > 1000) return false;
        int bestIndex = -1, weakestIndex = -1;
        int32_t bestGain = 0, weakestValue = 0;
        for (int i = 0; i < kAiArmySlots; ++i) {
            if (types[i] == -1) break;
            const std::optional<int32_t> v = aiValue(types[i]);
            if (!v) return false;
            const int32_t value = int32_t(uint32_t(*v) * uint32_t(counts[i]));
            if (weakestIndex < 0 || weakestValue >= value) {
                weakestValue = value;
                weakestIndex = i;
            }
        }
        for (int j = 0; j < 7; ++j) {
            if (sourceTypes[j] == -1) continue;
            const std::optional<int32_t> v = aiValue(sourceTypes[j]);
            if (!v) return false;
            int32_t gain = int32_t(uint32_t(*v) * uint32_t(sourceCounts[j]));
            if (!canJoin(sourceTypes[j])) gain = int32_t(uint32_t(gain) - uint32_t(weakestValue));
            if (gain > bestGain) {
                bestGain = gain;
                bestIndex = j;
            }
        }
        if (bestIndex < 0) return true;
        if (canJoin(sourceTypes[bestIndex])) {
            // armyGroup::add(type, count, -1), then the source slot dismissed.
            game::ArmyGroupAdd(types, counts, sourceTypes[bestIndex], sourceCounts[bestIndex]);
            sourceTypes[bestIndex] = -1;
            sourceCounts[bestIndex] = 0;
        } else {
            if (weakestIndex < 0) return false;  // swaps with slot -1 in the original
            std::swap(sourceTypes[bestIndex], types[weakestIndex]);
            std::swap(sourceCounts[bestIndex], counts[weakestIndex]);
        }
    }
}

bool ExperienceWorthCost(int32_t cost, float experience, float ratio) {
    return double(float(cost)) < double(experience) * double(ratio);
}

std::optional<int32_t> ArtifactPurchasePrice(const TownVisitWorld& w, int32_t artifact, int32_t markets,
                                             int32_t& resource) {
    const auto& arts = *w.equip.artifacts->c.tables->artifacts;
    if (artifact < 0 || size_t(artifact) >= arts.size() || markets < 0 || markets > kMaxMarkets) return std::nullopt;
    const map::PlayerState& p = w.game->players[size_t(w.currentPlayer)];
    resource = kGold;
    const int32_t price =
        Ftol(double(float(arts[size_t(artifact)].cost)) / double(kArtifactPurchaseEfficiency[size_t(markets)]));  // x87
    int32_t bestPrice = price;
    int32_t bestValue = Ftol(double(price) * p.aiResourceValue[kGold]);
    for (int r = 0; r < kGold; ++r) {
        // Inlined here: getMarketValue GOG 0x5ecd10 (kMarketValues).
        const int32_t amount = int32_t(int64_t(int32_t(uint32_t(price) * 2u)) / kMarketValues[size_t(r)]);
        if (amount > p.resources[size_t(r)]) continue;
        const int32_t v = Ftol(double(amount) * p.aiResourceValue[size_t(r)]);
        if (v > bestValue) continue;
        bestValue = v;
        bestPrice = amount;
        resource = r;
    }
    return bestPrice;
}

int AiTownVisitPart(TownVisitWorld& w, TownVisitPart part, int32_t hero, int32_t town) {
    map::NewMapGame& g = *w.game;
    if (town < 0 || size_t(town) >= g.towns.size()) return kNotReproduced;
    HeroState* h = HeroAt(g, hero);
    if (!h || h->owner < 0 || h->owner >= map::kPlayerCount) return kNotReproduced;
    if (w.currentPlayer < 0 || w.currentPlayer >= map::kPlayerCount) return kNotReproduced;
    if (g.towns[size_t(town)].type >= kTowns) return kNotReproduced;
    Visit v{w, g, *w.buy, w.equip.artifacts->c};
    switch (part) {
    case TownVisitPart::ConsiderGarrisoning: return v.ConsiderGarrisoning(*h, g.towns[size_t(town)]);
    case TownVisitPart::BuyCreatures: return v.BuyCreatures(*h, town);
    case TownVisitPart::BuyMageGuild: return v.BuyMageGuild(*h, town);
    case TownVisitPart::BuyArtifacts: return v.BuyArtifacts(*h, town);
    }
    return kNotReproduced;
}

int AiVisitUniversity(TownVisitWorld& w, int32_t hero, const std::array<int32_t, kUniversitySkills>& skills) {
    map::NewMapGame& g = *w.game;
    HeroState* h = HeroAt(g, hero);
    if (!h || h->owner < 0 || h->owner >= map::kPlayerCount) return kNotReproduced;
    if (w.currentPlayer < 0 || w.currentPlayer >= map::kPlayerCount) return kNotReproduced;
    Visit v{w, g, *w.buy, w.equip.artifacts->c};
    return v.VisitUniversity(*h, skills);
}

int AiVisitBlackMarket(TownVisitWorld& w, int32_t hero, int32_t artifacts[kMerchantSlots]) {
    map::NewMapGame& g = *w.game;
    HeroState* h = HeroAt(g, hero);
    if (!h || h->owner < 0 || h->owner >= map::kPlayerCount) return kNotReproduced;
    if (w.currentPlayer < 0 || w.currentPlayer >= map::kPlayerCount) return kNotReproduced;
    Visit v{w, g, *w.buy, w.equip.artifacts->c};
    return v.BuyArtifactList(*h, artifacts, kBlackMarketMarkets);
}

namespace {

int Fail(TownVisitWorld& w, const char* step) {
    if (!w.failedStep) w.failedStep = step;
    return kNotReproduced;
}

// The purchase of aiPurchaseCreatures and aiRecruitRefugees: doPurchase(hero's army, hero::getMorale(0, 0, 1), no
// adjacent army, g_currentPlayer's resources, trades allowed, the owner's Angelic Alliance); aiJoinDecision's
// with getMorale(0, 0, 0) and no trades.
int PurchaseInto(TownVisitWorld& w, HeroState& h, AiCreatureSwapper& p, const char* what, bool join = false) {
    map::NewMapGame& g = *w.game;
    const combat::CombatContext& c = w.equip.artifacts->c;
    const std::optional<bool> alliance = HasGivenArtifact(g, h.owner, kAngelicAlliance, *c.tables);
    if (!alliance) return Fail(w, what);
    const std::optional<int32_t> morale = combat::HeroMoraleBonus(h, nullptr, false, !join, c, *w.creatures->towns);
    if (!morale) return Fail(w, what);
    AiArmy army = HeroArmy(h);
    const bool ok = AiDoPurchase(p, army, int16_t(*morale), nullptr, g.players[size_t(w.currentPlayer)].resources,
                                 !join, uint8_t(*alliance), *w.creatures);
    SetHeroArmy(h, army);
    if (w.playersChanged) w.playersChanged();
    return ok ? 0 : Fail(w, what);
}

}  // namespace

int AiPurchaseCreatures(TownVisitWorld& w, int32_t hero, map::Dwelling& d) {
    map::NewMapGame& g = *w.game;
    HeroState* h = HeroAt(g, hero);
    if (!h || h->owner < 0 || h->owner >= map::kPlayerCount) return kNotReproduced;
    if (w.currentPlayer < 0 || w.currentPlayer >= map::kPlayerCount) return kNotReproduced;
    AiCreatureSwapper p;
    AiPurchaserForDwelling(p, h->owner, d.creatures, d.counts, *w.creatures);
    size_t k = 0;  // the sources point at the dwelling's numbers (written back by doPurchase)
    for (int i = 0; i < 4; ++i)
        if (d.creatures[i] != -1) p.creatures[k++].source = &d.counts[i];
    return PurchaseInto(w, *h, p, "aiPurchaseCreatures");
}

int AiRecruitRefugees(TownVisitWorld& w, int32_t hero, int32_t type, int16_t& number) {
    map::NewMapGame& g = *w.game;
    HeroState* h = HeroAt(g, hero);
    if (!h || h->owner < 0 || h->owner >= map::kPlayerCount) return kNotReproduced;
    if (w.currentPlayer < 0 || w.currentPlayer >= map::kPlayerCount) return kNotReproduced;
    AiCreatureSwapper p;
    AiPurchaserForCreature(p, h->owner, type, number, false);
    p.creatures[0].source = &number;
    return PurchaseInto(w, *h, p, "aiRecruitRefugees");
}

int AiJoinDecision(TownVisitWorld& w, int32_t hero, int32_t type, int16_t amount) {
    map::NewMapGame& g = *w.game;
    HeroState* h = HeroAt(g, hero);
    if (!h || h->owner < 0 || h->owner >= map::kPlayerCount) return kNotReproduced;
    if (w.currentPlayer < 0 || w.currentPlayer >= map::kPlayerCount) return kNotReproduced;
    AiCreatureSwapper p;
    AiPurchaserForCreature(p, h->owner, type, amount, true);
    p.creatures[0].source = &amount;
    return PurchaseInto(w, *h, p, "aiJoinDecision", true);
}

int AiEnterGarrison(TownVisitWorld& w, int32_t hero, map::Garrison& garrison, bool campaignBefore7) {
    map::NewMapGame& g = *w.game;
    HeroState* h = HeroAt(g, hero);
    if (!h) return kNotReproduced;
    if (uint8_t(h->owner) != garrison.owner || !garrison.removable || campaignBefore7) return 0;
    if (h->owner < 0 || h->owner >= map::kPlayerCount) return kNotReproduced;
    const combat::CombatContext& c = w.equip.artifacts->c;
    const std::optional<bool> alliance = HasGivenArtifact(g, h->owner, kAngelicAlliance, *c.tables);
    if (!alliance) return Fail(w, "aiEnterGarrison: hasGivenArtifact");
    AiCreatureSwapper swapper;
    AiArmy source;
    for (int i = 0; i < kAiArmySlots; ++i) {
        source.types[size_t(i)] = garrison.army.types[i];
        source.counts[size_t(i)] = garrison.army.counts[i];
    }
    const bool ok = AiDoSwap(swapper, *h, source, nullptr, uint8_t(*alliance), *w.creatures);
    for (int i = 0; i < kAiArmySlots; ++i) {
        garrison.army.types[i] = source.types[size_t(i)];
        garrison.army.counts[i] = source.counts[size_t(i)];
    }
    return ok ? 0 : Fail(w, swapper.endless ? "aiEnterGarrison: doSwap never ends in the original" : "aiEnterGarrison: doSwap");
}

int AiEnterTown(TownVisitWorld& w, int32_t hero, int32_t town) {
    map::NewMapGame& g = *w.game;
    if (town < 0 || size_t(town) >= g.towns.size()) return kNotReproduced;
    HeroState* hp = HeroAt(g, hero);
    if (!hp || hp->owner < 0 || hp->owner >= map::kPlayerCount) return kNotReproduced;
    if (w.currentPlayer < 0 || w.currentPlayer >= map::kPlayerCount) return kNotReproduced;
    HeroState& h = *hp;
    Visit v{w, g, *w.buy, w.equip.artifacts->c};
    TownState& t = g.towns[size_t(town)];
    // A town type outside 0..8 (a hacked save): the original reads every type-indexed table unchecked; the steps below
    // follow it where the port has the exe's values and refuse each read past a table it does not model (oor-close-hero).
    // The Grail.
    // Inlined here: hero::hasArtifact GOG 0x4d91b0 (HeroHasArtifact)
    if (HeroHasArtifact(h, kGrailArtifact) && !Built(t, kGrailBuilding) && game::IsLegalBuilding(t, kGrailBuilding)) {
        combat::RemoveArtifactById(h, kGrailArtifact, *v.c.tables);
        if (BuildBuilding(g, town, kGrailBuilding, true, true, *w.buy) != 0) return v.Fail("aiEnterTown: the grail");
        v.Changed();
        const std::optional<bool> won = v.GrailBuildingWin();
        if (!won) return v.Fail("checkForGrailBuildingWin");
        if (*won) {
            ++w.buy->own->checkEndGameCalls;
            if (!w.buy->own->checkEndGame || w.buy->own->checkEndGame() != 0) return v.Fail("checkEndGame");
        }
    }
    // The hero may be the town's own garrison hero (its army is then the town's, town::getArmy: ArmyOf's pointers alias
    // the hero's); the original has no case for it, and neither has this.
    const int32_t garrisonId = t.garrisonHero;
    HeroState* garrison = garrisonId != -1 ? HeroAt(g, garrisonId) : nullptr;
    if (garrisonId != -1 && !garrison) return v.Fail("aiEnterTown: the garrison hero");
    if (h.owner == t.owner) {
        if (v.ConsiderGarrisoning(h, t) != 0) return kNotReproduced;
        if (h.movement > 0) {
            if (v.BuyCreatures(h, town) != 0) return kNotReproduced;
            if (v.BuyMageGuild(h, town) != 0) return kNotReproduced;
        }
    }
    map::PlayerState& owner = g.players[size_t(h.owner)];
    if (owner.resources[kGold] >= 500 && Included(t, kMageGuild) && !game::WearsArtifact(h, kSpellbook, *v.c.tables)) {
        if (v.GiveArtifact(h, kSpellbook, true, true) != 0) return kNotReproduced;
        owner.resources[kGold] -= 500;
        v.Changed();
    }
    {
        map::TownWorld tw = PlayTownWorld(g, *w.buy->own);
        tw.spells = v.c.tables->spells;
        map::HeroPlacement place;
        place.towns = &tw;
        place.heroes = &g.heroes;
        place.scenario = &g.map.scenario;  // giveSpells: a hacked hero id reads the setups
        place.rus = w.buy->own->rus;
        if (map::GiveTownSpells(t, hero, place) != 0) return v.Fail("aiEnterTown: giveSpells");
    }
    if (h.movement > 0 && h.owner == t.owner) {
        if (v.UpgradeCreatures(h, t) != 0) return kNotReproduced;
        if (v.BuySpecialBuilding(h, town) != 0) return kNotReproduced;
        if (v.BuyArtifacts(h, town) != 0) return kNotReproduced;
        if (g.difficulty) {
            if (garrison) {
                if (AiSwapArtifacts(h, *garrison, w.equip) != 0) return v.Fail("aiSwapArtifacts");
                if (AiSwapArtifacts(*garrison, h, w.equip) != 0) return v.Fail("aiSwapArtifacts");
            }
            // g_blacksmithArtifacts[type] (GOG 0x5258fa: the type sign-extended).
            const int32_t type = int8_t(t.type);
            std::optional<int32_t> engine;
            if (type >= 0 && type < kTowns)
                engine = w.blacksmithArtifacts[size_t(type)];
            else if (w.blacksmithPastTable)
                engine = w.blacksmithPastTable(type);
            if (!engine) return v.Fail("aiEnterTown: g_blacksmithArtifacts past the town types (unknown memory)");
            if (v.BuySiegeEngine(h, town, kBlacksmith, *engine) != 0) return kNotReproduced;
            if (t.type == kStronghold && v.BuySiegeEngine(h, town, kExtra1, kBallista) != 0) return kNotReproduced;
        }
    }
    if (t.type == kConflux && Included(t, kExtra0) && v.VisitUniversity(h) != 0) return kNotReproduced;
    if (!w.demobilize || w.demobilize() != 0) return v.Fail("demobilizeCurrHero");
    if (garrison && ApplySpecialBuildingEffect(g, t, *garrison, *w.buy) != 0)
        return v.Fail("aiEnterTown: applySpecialBuildingEffect");
    if (t.visitingHero != -1) {
        HeroState* visitor = HeroAt(g, t.visitingHero);
        if (!visitor) return v.Fail("aiEnterTown: the visiting hero");
        if (ApplySpecialBuildingEffect(g, t, *visitor, *w.buy) != 0)
            return v.Fail("aiEnterTown: applySpecialBuildingEffect");
    }
    return 0;
}

}  // namespace h3::adv
