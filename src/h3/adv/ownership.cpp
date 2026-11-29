#include "h3/adv/ownership.h"
#include "h3/map/player_record.h"

#include <cstring>

#include <initializer_list>
#include <optional>

#include "h3/adv/adv_ids.h"
#include "h3/adv/hero_context.h"
#include "h3/adv/new_day.h"
#include "h3/game/victory.h"
#include "h3/map/newmap_heroes.h"
#include "h3/mod/sodsp_movement.h"

namespace h3::adv {

namespace {

using game::HeroState;
using game::TownState;
using map::kNotReproduced;

constexpr uint32_t kBoatFlag = hero_flag::kInBoat, kTavernFlag = hero_flag::kInTavern;
constexpr uint8_t kAvailableNone = 0xff, kTavernPool = 0x40;
constexpr int32_t kTownObject = content::Raw(content::ObjectType::Town);
constexpr int32_t kTower = content::Raw(content::TownType::Tower);
constexpr int kVictoryCaptureTown = 6;

int32_t Signed10(uint32_t v) { return int32_t(v << 22) >> 22; }

// town::deallocate GOG 0x5be2d0: the town out of its owner's list.
bool DeallocateTown(map::NewMapGame& g, TownState& t) {
    const int32_t owner = t.owner;
    if (owner < 0 || owner >= map::kPlayerCount) return false;
    map::PlayerTowns& pt = g.playerTowns[size_t(owner)];
    map::PlayerState& ps = g.players[size_t(owner)];
    const int count = pt.count;
    int slot = -1;
    // The list up to the count unchecked: a hacked count reads the record's next fields (player_record.h).
    for (int i = 0; i < count; ++i) {
        const std::optional<int8_t> id = map::PlayerTownAt(pt.towns, owner, i);
        if (!id) return false;
        if (uint8_t(*id) == t.number) slot = i;
    }
    if (slot < 0) return false;  // the shift would start at the current-town byte
    // the original writes the record's next fields (the shift and townIds[count - 1] past the 48 slots): not reproduced
    if (count > map::kPlayerTownCapacity) return false;
    for (int j = slot; j < count - 1; ++j) pt.towns[size_t(j)] = pt.towns[size_t(j) + 1];
    pt.towns[size_t(count) - 1] = -1;
    if (uint8_t(ps.currentTown) == t.number) ps.currentTown = -1;
    pt.count = int8_t(count - 1);
    ps.townCount = pt.count;
    g.towns[t.number].owner = -1;
    t.owner = -1;
    return true;
}

}  // namespace

// type_obscuring_object::restoreCell for a hero (inlined in hero::deallocate).
bool RestoreHeroCell(map::NewMapGame& g, HeroState& h) {
    if (!h.isVisible) return true;
    map::MapBody& body = g.map.map.body;
    const uint32_t p = h.mixedPosition;
    const int32_t x = Signed10(p), y = Signed10(p >> 16), z = int32_t(p << 2) >> 28;
    const int64_t index = (int64_t(z) * body.size + y) * body.size + x;
    if (index < 0 || uint64_t(index) >= body.cells.size()) return false;
    h.isVisible = 0;
    map::MapCell& c = body.cells[size_t(index)];
    c.objectType = h.objectTypeUnder;
    c.flags = uint16_t((c.flags & uint16_t(~cell_flag::kTrigger)) | (h.objectBelowFlag & 1) << cell_flag::kTriggerShift);
    c.setup = h.objectBelowSetup;
    if (h.objectTypeUnder == kTownObject && h.objectBelowFlag) {
        const int32_t town = int32_t(h.objectBelowSetup);
        if (town < 0 || size_t(town) >= g.towns.size()) return false;  // -1: the original writes through NULL
        g.towns[size_t(town)].visitingHero = -1;
    }
    return true;
}

int32_t TownIdAt(const map::NewMapGame& g, int32_t x, int32_t y, int32_t z) {
    for (size_t i = 0; i < g.towns.size(); ++i) {
        const TownState& t = g.towns[i];
        if (t.x == x && t.y == y && t.z == z) return int32_t(i);
    }
    return -1;
}

bool IsHumanAlly(const map::NewMapGame& g, int32_t player) {
    const int32_t team = player >= 0 ? int8_t(g.map.header.U8(0x0d + size_t(player))) : player;
    return IsHumanTeam(team, g.map.header, g.players);
}

int DeallocateHero(map::NewMapGame& g, int hero, bool gameLoaded, bool remoteMove, OwnershipContext& c) {
    if (hero < 0 || size_t(hero) >= g.heroes.size()) return kNotReproduced;
    HeroState& h = g.heroes[size_t(hero)];
    if (h.id < 0 || h.id >= game::kHeroCount) return kNotReproduced;
    std::array<uint8_t, game::kHeroCount>& available = g.map.scenario.heroOwner;
    uint8_t freedGarrison = 0;
    const int32_t townId = TownIdAt(g, h.x, h.y, h.z);
    if (townId >= 0 && g.towns[size_t(townId)].garrisonHero == h.id) {
        g.towns[size_t(townId)].garrisonHero = -1;
        freedGarrison = 1;
    }
    const int32_t oldOwner = h.owner;
    if (oldOwner < 0 || oldOwner >= map::kPlayerCount) return kNotReproduced;  // playersInfo[owner]
    if (gameLoaded && !remoteMove) {
        // CMCDeadHero (0x1c: the hero at +0x14, its location at +0x18) through sendMapChange.
        if (c.sendMapChange) {
            std::vector<uint8_t> m(0x1c, 0);
            const int32_t header[5] = {-1, 0, 0x423, 0x1c, 0};
            std::memcpy(m.data(), header, sizeof header);
            const int32_t id = h.id;
            std::memcpy(m.data() + 0x14, &id, 4);
            const uint16_t px = uint16_t(h.x & 0x3ff), pyz = uint16_t((h.y & 0x3ff) | (h.z & 0xf) << 10);
            std::memcpy(m.data() + 0x18, &px, 2);
            std::memcpy(m.data() + 0x1a, &pyz, 2);
            c.sendMapChange(m);
        }
        map::PlayRecord r;
        r.kind = map::PlayRecord::kHideHero;
        r.player = uint8_t(c.localPlayer);
        r.target = hero;
        r.owner = 0xff;
        r.oldOwner = h.owner;
        r.garrison = freedGarrison;
        g.playRecords.push_back(r);
    }
    if (gameLoaded && c.mobilize && c.mobilize() != 0) return kNotReproduced;
    if (h.flags & kBoatFlag) {
        if (!mod::DeallocateInBoat(h)) return kNotReproduced;  // SoD_SP: 0x4da26b (a division by zero)
        map::Boat* boat = nullptr;
        for (map::Boat& b : g.map.map.objects.boats)
            if (b.active && b.hero == h.id && b.unknown24 == 1) {
                boat = &b;
                break;
            }
        if (!boat) return kNotReproduced;  // getHeroBoat returns NULL
        boat->active = 0;
        h.flags &= ~kBoatFlag;
    }
    if (!RestoreHeroCell(g, h)) return kNotReproduced;
    if (!c.combatSurrendered)
        for (int k = 0; k < game::kArmySlotCount; ++k) {  // armyGroup::dismiss
            h.armyTypes[k] = -1;
            h.armyCounts[k] = 0;
        }
    map::PlayerState& p = g.players[size_t(oldOwner)];
    int pos = -1;
    // findHero: the list up to the count unchecked (a hacked count reads the record's next fields, player_record.h).
    for (int i = 0; i < p.heroCount; ++i) {
        const std::optional<int32_t> id = map::PlayerHeroAt(p.heroes, oldOwner, i);
        if (!id) return kNotReproduced;
        if (*id == h.id) {
            pos = i;
            break;
        }
    }
    // the original writes the record's next fields (the shift and m_heroes[count - 1] past +0x28): not reproduced
    if (pos >= 0 && p.heroCount > 8) return kNotReproduced;
    if (pos >= 0) {
        for (int i = pos; i < p.heroCount - 1; ++i) p.heroes[size_t(i)] = p.heroes[size_t(i) + 1];
        p.heroes[size_t(p.heroCount) - 1] = -1;
        --p.heroCount;
    }
    if (p.currentHero == h.id) {
        p.currentHero = -1;
        if (c.adv && c.localPlayer == h.owner) {
            c.adv->drawCursor = 0;
            c.adv->curHeroMobile = 0;
        }
    }
    available[size_t(h.id)] = kAvailableNone;
    if (c.combatRetreated || c.combatSurrendered) {
        int slot = g.rng.Range(0, 1);
        int32_t other = p.tavernHeroes[size_t(slot)];
        if (other != -1) {
            if (other < 0 || size_t(other) >= g.heroes.size()) return kNotReproduced;
            if (g.heroes[size_t(other)].flags & kTavernFlag) {
                slot = 1 - slot;
                other = p.tavernHeroes[size_t(slot)];
            }
            if (other != -1) {
                if (other < 0 || other >= game::kHeroCount) return kNotReproduced;
                if (available[size_t(other)] == kTavernPool) available[size_t(other)] = kAvailableNone;
            }
        }
        p.tavernHeroes[size_t(slot)] = h.id;
        available[size_t(h.id)] = kTavernPool;
        h.flags |= kTavernFlag;
    }
    if (g.campaign) {
        if (g.bigCampaignIndex == 8) {
            if (h.picture == 0x9e) available[size_t(h.id)] = kTavernPool;
        } else if (g.bigCampaignIndex == 12) {
            if (h.id == 0x96) available[0x96] = kTavernPool;
        }
    }
    h.owner = -1;
    h.destY = -1;
    h.destX = -1;
    const game::HeroWorld w = map::HeroWorldOf(g, c.rus);
    if (!(h.flags & kTavernFlag)) {
        const std::optional<int32_t> mana = MaxSpellPoints(h, *c.tables);
        if (!mana) return kNotReproduced;
        h.spellPoints = int16_t(*mana);
        const std::optional<int32_t> movement = game::CalcMaxMovement(h, *c.tables, w);
        if (!movement) return kNotReproduced;
        h.movement = h.maxMovement = *movement;
    }
    // game::setRandomHeroArmies(m_id, 0, 1): the record the id field names (a hacked save's record whose id is not
    // its index arms that other hero; cov21).
    if (!c.combatSurrendered) {
        if (size_t(h.id) >= g.heroes.size()) return kNotReproduced;
        HeroState& armed = g.heroes[size_t(h.id)];
        if (!game::SetRandomHeroArmies(armed, h.id, true, *c.tables, w, g.rng)) return kNotReproduced;
    }
    return 0;
}

int HeroLoses(map::NewMapGame& g, int hero, int vanishSound, OwnershipContext& c) {
    if (hero < 0 || size_t(hero) >= g.heroes.size()) return kNotReproduced;
    const int8_t owner = g.heroes[size_t(hero)].owner;
    if (DeallocateHero(g, hero, true, false, c) != 0) return kNotReproduced;
    if (c.completeDraw && vanishSound == 1) g.rng.Range(1, 7);  // the pickup sample's name
    // advManager::updateRadar GOG 0x413790 (1, 1, 0, 0, 0) and TAdventureMapWindow::updateHeroLocators GOG 0x4032e0
    // (-1, 1, 1): the host's screen.
    if (c.heroLost) c.heroLost();
    if (game::HeroKilled(g, g.heroes[size_t(hero)], *c.tables)) {
        g.map.header.SetU8(0x9f, uint8_t(owner));  // the loser
        ++c.checkEndGameCalls;
        if (!c.checkEndGame || c.checkEndGame() != 0) return kNotReproduced;
    }
    return 0;
}

map::TownWorld PlayTownWorld(map::NewMapGame& g, const OwnershipContext& c) {
    map::TownWorld w;
    w.constants = c.townConstants;
    w.creatures = c.tables->creatures;
    w.mapKind = g.mapKind;
    w.header = &g.map.header;
    w.body = &g.map.map.body;
    w.mapWidth = g.map.scenario.mapWidth;
    w.mapHeight = g.map.scenario.mapHeight;
    w.dwellings = &g.map.map.objects.dwellings;
    w.players = &g.playerTowns;
    w.records = &g.shroudRecords;
    w.currentPlayer = uint8_t(c.localPlayer);
    w.replaying = c.replaying;
    w.newMap = g.newMapFlag;
    w.heroes = &g.heroes;
    w.towns = &g.towns;
    w.playRecords = &g.playRecords;
    return w;
}

int ClaimTown(map::NewMapGame& g, int32_t number, int32_t owner, bool checkEndGame, OwnershipContext& c) {
    if (number < 0 || size_t(number) >= g.towns.size()) return kNotReproduced;
    map::TownWorld w = PlayTownWorld(g, c);
    TownState& t = g.towns[size_t(number)];
    const int32_t oldOwner = t.owner;
    if (oldOwner == owner) return 0;
    if (owner < -1 || owner >= map::kPlayerCount) return kNotReproduced;
    if (!g.newMapFlag) {  // Inlined here: game::recordClaimTown GOG 0x49c190
        map::PlayRecord r;
        r.kind = map::PlayRecord::kClaimTown;
        r.player = uint8_t(c.localPlayer);
        r.target = number;
        r.owner = uint8_t(owner);
        r.oldOwner = t.owner;
        g.playRecords.push_back(r);
    }
    t.unk32 = 0;
    if (map::OwnerDwellingBonus(oldOwner, owner, -1, w) != 0) return kNotReproduced;
    if (t.owner != -1) {
        const map::MapHeader& h = g.map.header;
        const int32_t oldTeam = t.owner >= 0 ? int8_t(h.U8(0x0d + size_t(t.owner))) : t.owner;
        const int32_t newTeam = owner >= 0 ? int8_t(h.U8(0x0d + size_t(owner))) : owner;
        if (oldTeam >= 0 && !IsHumanTeam(oldTeam, h, g.players) && IsHumanTeam(newTeam, h, g.players))
            t.builtThisTurn = 0;
        if (!DeallocateTown(g, t)) return kNotReproduced;
    }
    t.owner = int8_t(owner);
    if (!map::ClearTownArmy(t, w)) return kNotReproduced;
    if (t.owner != -1) {
        map::PlayerTowns& pt = g.playerTowns[size_t(owner)];
        // the original writes the record's next fields (townIds[count] past the 48 slots or before the list for a
        // hacked count): not reproduced
        if (pt.count < 0 || pt.count >= map::kPlayerTownCapacity) return kNotReproduced;
        pt.towns[size_t(pt.count)] = int8_t(uint8_t(number));
        ++pt.count;
        g.players[size_t(owner)].townCount = pt.count;
        map::MapHeader& h = g.map.header;
        if (checkEndGame && h.U8(0x30) == kVictoryCaptureTown &&
            int8_t(t.number) == TownIdAt(g, h.I32(0x48), h.I32(0x4c), h.I32(0x50))) {
            // VictoryConditionStruct::checkForTownCaptureWin GOG 0x5f22a0 (isTownCaptureTarget GOG 0x5f2260 is the test
            // above).
            const int32_t local = c.localPlayer;
            if (local < 0 || local >= map::kPlayerCount) return kNotReproduced;
            if (c.activePlayer && !g.isDead[size_t(local)] && (IsHumanAlly(g, local) || h.U8(0x32) != 0)) {
                const int32_t target = TownIdAt(g, h.I32(0x48), h.I32(0x4c), h.I32(0x50));
                if (target >= 0) {
                    h.SetU8(0x79, uint8_t(g.towns[size_t(target)].owner));
                    h.SetU8(0x78, 1);
                    ++c.checkEndGameCalls;
                    if (!c.checkEndGame || c.checkEndGame() != 0) return kNotReproduced;
                }
            }
        }
        if (!map::SetVisibility(t.x, t.y, t.z, owner, 5, false, w)) return kNotReproduced;
        if (t.type == kTower) {
            if ((t.built & game::BuildingBit(kLookoutTower)) && !map::SetVisibility(t.x, t.y, t.z, owner, 20, false, w))
                return kNotReproduced;
            if (t.built & game::BuildingBit(kGrailBuilding)) {
                if (!map::SetVisibility(w.mapWidth / 2, w.mapHeight / 2, 0, owner, w.mapWidth, false, w))
                    return kNotReproduced;
                if (g.map.map.body.underground != 0 &&
                    !map::SetVisibility(w.mapWidth / 2, w.mapHeight / 2, 1, owner, w.mapWidth, false, w))
                    return kNotReproduced;
            }
        }
    }
    return map::OwnerDwellingBonus(oldOwner, owner, 1, w);
}

int PlaceHeroInPlay(map::NewMapGame& g, int hero, int32_t player, uint32_t point, bool resetFlags,
                    const OwnershipContext& c) {
    // town::placeInMap GOG 0x5c13b0's inlined getHero: -1 (a hacked hero record's own id) is NULL and hero::placeInMap
    // faults on it; an id past the heroes reads unknown memory. Both refused.
    if (hero < 0 || size_t(hero) >= g.heroes.size()) return kNotReproduced;
    map::TownWorld tw = PlayTownWorld(g, c);
    tw.spells = c.tables->spells;
    map::HeroPlacement hp;
    hp.towns = &tw;
    hp.heroes = &g.heroes;
    hp.players = &g.players;
    hp.scenario = &g.map.scenario;
    std::vector<map::ShowHeroRecord> records;
    hp.records = &records;
    hp.rus = c.rus;
    const int r = map::PlaceHero(hero, player, point, resetFlags, hp);
    for (const map::ShowHeroRecord& sr : records) {  // game::recordShowHero during play
        map::PlayRecord pr;
        pr.kind = map::PlayRecord::kShowHero;
        pr.show = sr;
        g.playRecords.push_back(pr);
    }
    return r == 0 ? 0 : kNotReproduced;
}

}  // namespace h3::adv
