#include "h3/adv/adv_events.h"
#include "h3/map/game_memory.h"
#include "h3/map/player_record.h"

#include "h3/adv/adv_ids.h"
#include "h3/adv/pathfinder.h"

namespace h3::adv {

namespace {

using game::HeroState;
using map::kNotReproduced;

constexpr int kVictoryTotalCreatures = 1, kVictoryTotalResources = 2;

// armyGroup::getCreatureTotal(type).
int32_t CreatureTotal(const int32_t types[game::kArmySlotCount], const int32_t counts[game::kArmySlotCount], int32_t type) {
    int32_t total = 0;
    for (int k = 0; k < game::kArmySlotCount; ++k)
        if (types[k] == type) total = int32_t(uint32_t(total) + uint32_t(counts[k]));
    return total;
}

// VictoryConditionStruct::checkForTotalCreatures GOG 0x5f1b10 and checkForTotalResources GOG 0x5f1c80: the
// total-creatures (type 1) and total-resources (type 2) victories of the local player, counted on g_currentPlayer's
// heroes, towns and resources. nullopt: not reproduced.
std::optional<bool> TotalVictory(AiEventVisitWorld& w, int type) {
    map::NewMapGame& g = *w.game;
    map::MapHeader& hd = g.map.header;
    if (int8_t(hd.U8(0x30)) != type || !w.own->activePlayer) return false;
    const int32_t local = w.own->localPlayer;
    if (local < 0 || local >= map::kPlayerCount) return std::nullopt;
    if (g.isDead[size_t(local)]) return false;
    if (!IsHumanAlly(g, local) && !hd.U8(0x32)) return false;
    if (w.currentPlayer < 0 || w.currentPlayer >= map::kPlayerCount) return std::nullopt;
    const map::PlayerState& p = g.players[size_t(w.currentPlayer)];
    bool won = false;
    if (type == kVictoryTotalCreatures) {
        const int32_t creature = hd.I32(0x38);
        int32_t total = 0;
        // The lists up to their counts unchecked: a hacked count reads the record's next fields (player_record.h).
        for (int i = 0; i < p.heroCount; ++i) {
            const std::optional<int32_t> slot = map::PlayerHeroAt(p.heroes, w.currentPlayer, i);
            if (!slot) return std::nullopt;
            // ADV-F11a: an id past the 156 records reads the game's tail (map::HeroRecordArmy); -1 is NULL.
            int32_t types[game::kArmySlotCount], counts[game::kArmySlotCount];
            if (!map::HeroRecordArmy(g, *slot, types, counts)) return std::nullopt;
            total = int32_t(uint32_t(total) + uint32_t(CreatureTotal(types, counts, creature)));
        }
        const map::PlayerTowns& pt = g.playerTowns[size_t(w.currentPlayer)];
        for (int i = 0; i < pt.count; ++i) {
            const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, w.currentPlayer, i);
            if (!slot) return std::nullopt;
            const int32_t ti = *slot;
            if (ti < 0 || size_t(ti) >= g.towns.size()) return std::nullopt;
            const game::TownState& t = g.towns[size_t(ti)];
            int32_t n = 0;  // town::getArmy
            if (t.garrisonHero >= 0) {
                int32_t types[game::kArmySlotCount], counts[game::kArmySlotCount];
                if (!map::HeroRecordArmy(g, t.garrisonHero, types, counts)) return std::nullopt;
                n = CreatureTotal(types, counts, creature);
            } else {
                n = CreatureTotal(t.garrisonTypes, t.garrisonCounts, creature);
            }
            total = int32_t(uint32_t(total) + uint32_t(n));
        }
        won = total >= hd.I32(0x3c);
    } else {
        const int32_t resource = hd.I32(0x40);
        int32_t have = 0;
        if (resource >= 0 && resource <= kLastResource) {
            have = p.resources[size_t(resource)];
        } else {
            // QR-Q8-1: m_resources[type] (playerData +0x9c) unchecked (GOG 0x5f1d13), as game::CheckForTotalResources:
            // the record's other fields, the next players' records; the shipyards' vector and beyond refused.
            const std::optional<int32_t> v = map::PlayerRecordDword(
                w.currentPlayer, int64_t(map::kRecordResources) + int64_t(sizeof(int32_t)) * resource);
            if (!v) return std::nullopt;
            have = *v;
        }
        won = have >= hd.I32(0x44);
    }
    if (!won) return false;
    hd.SetU8(0x79, uint8_t(local));
    hd.SetU8(0x78, 1);
    return true;
}

}  // namespace

int DoAiEvent(AiEventVisitWorld& w, map::MapCell* cell, int32_t hero, uint32_t point) {
    map::NewMapGame& g = *w.game;
    if (hero < 0 || size_t(hero) >= g.heroes.size()) return kNotReproduced;
    HeroState& h = g.heroes[size_t(hero)];
    if (PointX(point) == h.destX && PointY(point) == h.destY && PointZ(point) == h.destZ) {
        h.destX = -1;
        h.destY = -1;
    }
    --h.movement;
    if (h.movement < 0) h.movement = 0;
    if (!w.dispatchEvent || w.dispatchEvent(hero, cell, point) != 0) return kNotReproduced;
    if (h.owner != -1 && !game::CheckLevel(h, *w.level)) return kNotReproduced;
    for (const int type : {kVictoryTotalCreatures, kVictoryTotalResources}) {
        const std::optional<bool> won = TotalVictory(w, type);
        if (!won) return kNotReproduced;
        if (*won) {
            ++w.own->checkEndGameCalls;
            if (!w.own->checkEndGame || w.own->checkEndGame() != 0) return kNotReproduced;
        }
    }
    return 0;
}

}  // namespace h3::adv
