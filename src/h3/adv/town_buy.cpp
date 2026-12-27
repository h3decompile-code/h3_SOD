#include "h3/adv/town_buy.h"

#include <cmath>
#include <optional>

#include "h3/adv/adv_ids.h"
#include "h3/adv/new_day.h"
#include "h3/game/player_did.h"
#include "h3/map/newmap_heroes.h"
#include "h3/map/town_setup.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_movement.h"

namespace h3::adv {

namespace {

using game::BuildingBit;
using game::HeroState;
using game::TownState;
using map::kNotReproduced;

using content::BuildingId;
using content::Raw;
using content::TownType;
constexpr int kTower = Raw(TownType::Tower), kInferno = Raw(TownType::Inferno), kCastle = Raw(TownType::Castle),
              kDungeon = Raw(TownType::Dungeon), kStronghold = Raw(TownType::Stronghold),
              kFortress = Raw(TownType::Fortress);
constexpr int kFort = Raw(BuildingId::Fort), kCitadel = Raw(BuildingId::Citadel), kCastleBuilding = Raw(BuildingId::Castle),
              kCapitolBuilding = Raw(BuildingId::Capitol), kBoatBuilt = Raw(BuildingId::Ship),
              kLookout = Raw(BuildingId::TowerLookoutTower), kLighthouse = Raw(BuildingId::CastleLighthouse);
constexpr int kLibrary = Raw(BuildingId::TowerLibrary), kGrail = Raw(BuildingId::Grail),
              kSpecial21 = Raw(BuildingId::Special21), kSpecial23 = Raw(BuildingId::Special23),
              kCageOfWarlords = Raw(BuildingId::FortressCageOfWarlords);
constexpr int kAttack = Raw(content::PrimarySkill::Attack), kDefense = Raw(content::PrimarySkill::Defense),
              kSpellPower = Raw(content::PrimarySkill::SpellPower), kKnowledge = Raw(content::PrimarySkill::Knowledge);
constexpr int kVictoryUpgradeTown = 3;
constexpr uint32_t kStablesFlag = hero_flag::kStables;
constexpr int32_t kTownSpecialBits = map::kTownListSize;  // hero::townSpecialGranted: bitset<48> by town number

int32_t Ftol(double v) { return int32_t(int64_t(std::trunc(v))); }

bool Built(const TownState& t, int b) { return game::IsBuildingBuilt(t, b, false); }
bool Included(const TownState& t, int b) { return (t.builtIncluded & BuildingBit(b)) != 0; }

game::OwnerTowns OwnerTownsOf(const map::NewMapGame& g, int32_t owner) {
    game::OwnerTowns o;
    if (owner < 0 || owner >= map::kPlayerCount) return o;
    o.count = g.playerTowns[size_t(owner)].count;
    o.towns = g.playerTowns[size_t(owner)].towns.data();
    o.player = owner;
    return o;
}

// hero::townSpecialGranted (+0x121, bitset<48>) by the town's number as a signed byte. nullopt: past 47 (throws).
std::optional<bool> Visited(const HeroState& h, const TownState& t) {
    const int32_t n = int8_t(t.number);
    if (uint32_t(n) >= kTownSpecialBits) return std::nullopt;
    return ((h.visitedTowns[n >> 5] >> (n & 31)) & 1) != 0;
}
void MarkVisited(HeroState& h, const TownState& t) {
    const int32_t n = int8_t(t.number);
    h.visitedTowns[n >> 5] |= 1u << (n & 31);
}

// VictoryConditionStruct::checkForUpgradedTown GOG 0x5f1d40: the "upgrade a town" victory with an active player whose local player is
// alive: the town at the condition's position (NULL for none: not reproduced) owned and with the hall (+0x54: 0 town
// hall 11, 1 city hall 12, 2 capitol 13) and fort (+0x55: 0 fort 7, 1 citadel 8, 2 castle 9) levels (built or
// included) wins for its owner. nullopt: not reproduced.
std::optional<bool> CheckUpgradedTown(map::NewMapGame& g, const OwnershipContext& c) {
    map::MapHeader& h = g.map.header;
    if (h.U8(0x30) != kVictoryUpgradeTown || !c.activePlayer) return false;
    if (c.localPlayer < 0 || c.localPlayer >= map::kPlayerCount) return std::nullopt;
    if (g.isDead[size_t(c.localPlayer)]) return false;
    const int32_t id = TownIdAt(g, h.I32(0x48), h.I32(0x4c), h.I32(0x50));
    if (id < 0) return std::nullopt;
    const TownState& t = g.towns[size_t(id)];
    if (t.owner == -1) return false;
    bool hall = false, fort = false;
    switch (int8_t(h.U8(0x54))) {
    case 0: hall = Included(t, kTownHall); break;
    case 1: hall = Included(t, kCityHall); break;
    case 2: hall = Included(t, kCapitolBuilding); break;
    default: break;
    }
    switch (int8_t(h.U8(0x55))) {
    case 0: fort = Included(t, kFort); break;
    case 1: fort = Included(t, kCitadel); break;
    case 2: fort = Included(t, kCastleBuilding); break;
    default: break;
    }
    if (!hall || !fort) return false;
    h.SetU8(0x78, 1);
    h.SetU8(0x79, uint8_t(t.owner));
    return true;
}

}  // namespace

std::optional<bool> CanBuy(const TownState& t, int32_t b, int32_t localPlayer, const map::NewMapGame& g,
                           const TownBuyContext& c) {
    const std::optional<game::ResourceCost> cost = game::BuildCost(t, b, *c.costs, c.own->townConstants);
    if (!cost) return std::nullopt;
    if (localPlayer < 0 || localPlayer >= map::kPlayerCount) return std::nullopt;
    const map::PlayerState& p = g.players[size_t(localPlayer)];
    for (int r = 0; r < game::kResourceCount; ++r)
        if (p.resources[size_t(r)] < cost->r[r]) return false;
    return true;
}

// Whether town::applySpecialBuildingEffect (ApplySpecialBuildingEffect below) reads its hero at all: each arm tests
// the town type and a building before it touches the hero (ApplySpecialBuildingEffect's arms, in order).
static bool SpecialEffectReadsHero(const TownState& t) {
    return (t.type == kDungeon && t.manaVortex && Built(t, kSpecial21)) || (t.type == kCastle && Built(t, kSpecial21)) ||
           ((t.type == kTower || t.type == kInferno || t.type == kDungeon || t.type == kStronghold) &&
            Built(t, kSpecial23)) ||
           (t.type == kFortress && Built(t, kCageOfWarlords));
}

bool SpecialBuildingEffectReadsHero(const TownState& t) {
    // The tests of ApplySpecialBuildingEffect below in their order, each up to its first read of the hero.
    if (t.type == kDungeon && t.manaVortex && Built(t, kSpecial21)) return true;  // getMaxMana
    if (t.type == kCastle && Built(t, kSpecial21)) return true;                   // m_flags & 2
    for (const int type : {int(kTower), int(kInferno), int(kDungeon), int(kStronghold)})
        if (t.type == type && Built(t, kSpecial23)) return true;  // m_townSpecialGrantedMask
    return t.type == kFortress && Built(t, kCageOfWarlords);
}

int ApplySpecialBuildingEffect(map::NewMapGame& g, TownState& t, HeroState& h, TownBuyContext& c) {
    const game::Doing doing(game::Did::kTownGift, h.id, int32_t(&t - g.towns.data()));
    // genrltxt.txt lines 580..586 (the mana vortex, the stables, the Wall of Knowledge, the Order of Fire, the Battle
    // Scholar Academy, the Hall of Valhalla, the Cage of Warlords); the pictures are the primary skills (0x1f..0x22,
    // +1) and the experience (0x11).
    auto message = [&](int32_t owner, int32_t text, int32_t pictureType, int32_t pictureExtra) {
        // host: effectMessage — game::isLocalHuman GOG 0x4ce970 (the host shows it to a local human only).
        if (c.effectMessage) c.effectMessage(owner, text, pictureType, pictureExtra);
    };
    if (t.type == kDungeon && t.manaVortex && Built(t, kSpecial21)) {
        const std::optional<int32_t> maxMana = MaxSpellPoints(h, *c.own->tables);
        if (!maxMana) return kNotReproduced;
        const int32_t twice = *maxMana * 2;
        if (int32_t(h.spellPoints) < twice) {
            message(t.owner, 580, -1, 0);
            h.spellPoints = int16_t(twice);
            t.manaVortex = 0;
        }
    }
    if (t.type == kCastle && Built(t, kSpecial21) && !(h.flags & kStablesFlag)) {
        h.flags |= kStablesFlag;
        const game::HeroWorld hw = map::HeroWorldOf(g, c.own->rus);
        const std::optional<bool> toMax = mod::RecordStables(h, c.stablesBonus, *c.own->tables, hw);  // 0x5bddde
        if (!toMax) return kNotReproduced;
        if (*toMax) h.maxMovement += c.stablesBonus;
        h.movement += c.stablesBonus;
        message(h.owner, 581, -1, 0);
    }
    auto once = [&](int type, int building) -> std::optional<bool> {
        if (t.type != type || !Built(t, building)) return false;
        const std::optional<bool> v = Visited(h, t);
        if (!v) return std::nullopt;
        return !*v;
    };
    std::optional<bool> due = once(kTower, kSpecial23);
    if (!due) return kNotReproduced;
    if (*due) {
        MarkVisited(h, t);
        h.primarySkill[kKnowledge] = mod::AddPrimary(h.primarySkill[kKnowledge], 1);  // SoD_SP: 0x5bdea0
        message(h.owner, 582, 0x22, 1);
    }
    due = once(kInferno, kSpecial23);
    if (!due) return kNotReproduced;
    if (*due) {
        MarkVisited(h, t);
        h.primarySkill[kSpellPower] = mod::AddPrimary(h.primarySkill[kSpellPower], 1);  // SoD_SP: 0x5bdf55
        message(h.owner, 583, 0x21, 1);
    }
    due = once(kDungeon, kSpecial23);
    if (!due) return kNotReproduced;
    if (*due) {
        if (!c.combat || !c.level) return kNotReproduced;
        const std::optional<double> factor = combat::ExperienceBonusFactor(h, *c.combat);
        if (!factor) return kNotReproduced;
        const int32_t experience = Ftol(*factor * double(1000.0f));
        message(h.owner, 584, 0x11, experience);
        MarkVisited(h, t);
        if (!game::GiveExperience(h, experience, true, *c.level, true)) return kNotReproduced;  // (exp, 1, 1)
    }
    due = once(kStronghold, kSpecial23);
    if (!due) return kNotReproduced;
    if (*due) {
        message(h.owner, 585, 0x1f, 1);
        MarkVisited(h, t);
        // SoD_SP's hook at 0x5be143 (handler 0x1000eb60, made for the two buildings above) tests BL, but the new attack is in AL here and EBX is
        // the town's number: FixPrimaryOverflow does nothing for this building, and 127 becomes -128 as in the original.
        h.primarySkill[kAttack] = int8_t(uint8_t(h.primarySkill[kAttack]) + 1);
    }
    due = once(kFortress, kCageOfWarlords);
    if (!due) return kNotReproduced;
    if (*due) {
        message(h.owner, 586, 0x20, 1);
        MarkVisited(h, t);
        h.primarySkill[kDefense] = mod::AddPrimary(h.primarySkill[kDefense], 1);  // SoD_SP: 0x5be224
    }
    return 0;
}

int BuildBuilding(map::NewMapGame& g, int32_t town, int32_t b, bool setBuiltFlag, bool applySpecialEffect,
                  TownBuyContext& c) {
    if (town < 0 || size_t(town) >= g.towns.size()) return kNotReproduced;
    TownState& t = g.towns[size_t(town)];
    const game::TownConstants& tc = *c.own->townConstants;
    const bool hadFort = Built(t, kFort) || Built(t, kCitadel) || Built(t, kCastleBuilding);
    const bool hadCapitol = Built(t, kCapitolBuilding);
    if (!game::CreateBuilding(t, b, tc, *c.own->tables->creatures)) return kNotReproduced;
    // SoD_SP's HiHook on town::createBuilding (0x5bed30, handler 0x10004c90), this call only (return address
    // 0x5bf262): a Castle's lighthouse (17) built by the local player (g_netLocalGamePos) refreshes the sea maximum of
    // g_currentPlayer's heroes in a boat (FUN_10004ba0). In single player g_currentPlayer is the local player's record.
    if (mod::SodSpLoaded() && t.type == kCastle && b == kLighthouse && int32_t(t.owner) == c.own->localPlayer) {
        if (c.own->localPlayer < 0 || c.own->localPlayer >= map::kPlayerCount) return kNotReproduced;
        const map::PlayerState& p = g.players[size_t(c.own->localPlayer)];
        const game::HeroWorld hw = map::HeroWorldOf(g, c.own->rus);
        if (!mod::RefreshBoatHeroesMax(g.heroes, p.heroes.data(), p.heroes.size(), *c.own->tables, hw))
            return kNotReproduced;
    }
    if (setBuiltFlag && b != kBoatBuilt)
        t.builtThisTurn = g.difficulty >= 2 || IsHumanAlly(g, t.owner) ? 1 : 2;
    // updateFullBuildingMask (a type past 8 reads the dwelling costs after the table: types 9..18, TH-Q1).
    if (!game::UpdateFullBuildingMask(t, tc)) return kNotReproduced;
    // setSpellsAvailable (inlined twice) for a new guild level and the Tower's library.
    auto setSpells = [&] {
        // A stored mage level above 5 (a hacked save; only the library's call can see one: b <= 4 sets it first)
        // reads the guild table past its 5 levels (0x6782a3 + level), scans past the spells array and writes past
        // guildSpells into the name (TH-F16): not reproduced.
        if (t.mageLevel > game::kGuildLevelCount) return false;
        for (int l = 0; l < game::kGuildLevelCount; ++l) t.guildSpells[l] = 0;
        for (int level = 1; level <= t.mageLevel; ++level) {
            int32_t count = tc.guildSpells[level];
            if (t.type == kTower && Included(t, kLibrary)) ++count;
            while (count > 0 && t.spells[level - 1][count - 1] == -1) --count;
            t.guildSpells[level - 1] = uint8_t(count);
        }
        return true;
    };
    if (b <= 4) {
        t.mageLevel = int8_t(b + 1);
        setSpells();
    }
    if (t.type == kTower && b == kLibrary && !setSpells()) return kNotReproduced;
    {
        map::TownWorld tw = PlayTownWorld(g, *c.own);
        tw.spells = c.own->tables->spells;
        map::HeroPlacement hp;
        hp.towns = &tw;
        hp.heroes = &g.heroes;
        hp.scenario = &g.map.scenario;  // giveSpells: a hacked hero id reads the setups
        hp.rus = c.own->rus;
        if (map::GiveTownSpells(t, -1, hp) != 0) return kNotReproduced;
    }
    if ((Built(t, kCapitolBuilding) && !hadCapitol) ||
        ((Built(t, kFort) || Built(t, kCitadel) || Built(t, kCastleBuilding)) && !hadFort)) {
        // game::convertObject(the town's cell).
        if (c.convertObject) {
            if (c.convertObject(town) != 0) return kNotReproduced;
        } else {
            if (!c.objects) return kNotReproduced;
            map::MapBody& body = g.map.map.body;
            const int64_t i = (int64_t(t.z) * body.size + t.y) * body.size + t.x;
            if (i < 0 || uint64_t(i) >= body.cells.size()) return kNotReproduced;
            if (map::RefreshMapItemAppearance(body.cells[size_t(i)], g.map.map.objects, *c.objects) != 0)
                return kNotReproduced;
        }
    }
    const std::optional<bool> won = CheckUpgradedTown(g, *c.own);
    if (!won) return kNotReproduced;
    if (*won) {
        ++c.own->checkEndGameCalls;
        if (!c.own->checkEndGame || c.own->checkEndGame() != 0) return kNotReproduced;
    }
    if (t.type == kTower) {
        map::TownWorld tw = PlayTownWorld(g, *c.own);
        if (b == kLookout && !map::SetVisibility(t.x, t.y, t.z, t.owner, 20, false, tw)) return kNotReproduced;
        if (b == kGrail) {
            if (!map::SetVisibility(tw.mapWidth / 2, tw.mapHeight / 2, 0, t.owner, tw.mapWidth, false, tw))
                return kNotReproduced;
            if (g.map.map.body.underground != 0 &&
                !map::SetVisibility(tw.mapWidth / 2, tw.mapHeight / 2, 1, t.owner, tw.mapWidth, false, tw))
                return kNotReproduced;
        }
    }
    if (applySpecialEffect) {
        for (const int32_t id : {t.garrisonHero, t.visitingHero}) {
            if (id == -1) continue;
            // A hacked id (<= -2 or past the heroes): getHero(id) points at memory outside the heroes, read only by
            // an arm that applies to this town (not modelled: not reproduced); otherwise nothing happens.
            if (id < 0 || size_t(id) >= g.heroes.size()) {
                if (SpecialEffectReadsHero(t)) return kNotReproduced;
                continue;
            }
            if (ApplySpecialBuildingEffect(g, t, g.heroes[size_t(id)], c) != 0) return kNotReproduced;
        }
    }
    return 0;
}

int BuyBuilding(map::NewMapGame& g, int32_t town, int32_t b, TownBuyContext& c, bool& bought) {
    bought = false;
    if (town < 0 || size_t(town) >= g.towns.size()) return kNotReproduced;
    TownState& t = g.towns[size_t(town)];
    if (t.owner < 0) return 0;
    const std::optional<bool> can = game::CanBuild(t, b, g.towns, *c.own->townConstants, uint8_t(g.tutorial),
                                                   OwnerTownsOf(g, t.owner));
    if (!can) return kNotReproduced;
    if (!*can) return 0;
    const std::optional<game::ResourceCost> cost = game::BuildCost(t, b, *c.costs, c.own->townConstants);
    if (!cost) return kNotReproduced;
    map::PlayerState& p = g.players[size_t(t.owner)];
    if (!p.human) {  // Inlined here: playerData::isHuman GOG 0x4bada0
        // host: tradeResources — tradePlayerResources GOG 0x526d20 (the AI turn's adv::TradeResources(owner, cost, 1))
        if (!c.tradeResources || c.tradeResources(t.owner, cost->r) != 0) return kNotReproduced;
        if (t.builtThisTurn) return 0;
    }
    for (int r = 0; r < game::kResourceCount; ++r)
        if (p.resources[size_t(r)] < cost->r[r]) return 0;
    for (int r = 0; r < game::kResourceCount; ++r) p.resources[size_t(r)] -= cost->r[r];
    bought = true;
    return BuildBuilding(g, town, b, true, true, c);
}

}  // namespace h3::adv
