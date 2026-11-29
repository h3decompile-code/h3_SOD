// The visits that move the hero or change its way of moving (h3/adv/object_visit.h): the boat and the anchor point,
// the whirlpools, the monoliths and the subterranean gates (game::getRandomLith 0x4cdb80 and its forms 0x4cddc0,
// 0x4cddf0, 0x4cde20, game::getUndergroundGateExit 0x4cde40, then advManager::teleportTo), advManager::checkAdjacentMon
// 0x481900 (ENG 0x481220) after the anchor, and the Cover of Darkness.
#include "h3/adv/adv_spells.h"
#include "h3/adv/new_day.h"
#include "h3/adv/object_visit_impl.h"
#include "h3/adv/pathfinder.h"
#include "h3/game/victory.h"
#include "h3/map/town_setup.h"
#include "h3/mod/sodsp_movement.h"

namespace h3::adv::visit {

namespace {

constexpr int32_t kAdmiralsHat = 0x88, kSeaCaptainsHat = 0x7b;
constexpr uint32_t kBoatFlag = hero_flag::kInBoat, kSpeedCheat = hero_flag::kSpeedCheat;

}  // namespace

// The new movement of a hero whose boat state changed (inBoat in its flags already): with the Admiral's Hat the
// maximum is getMobility again and the points keep their share (signed, truncated); else no points left.
int Visit::BoatMovement() {
    if (h.flags & kSpeedCheat) return 0;
    if (game::WearsArtifact(h, kAdmiralsHat, *w.own->tables)) {
        const int32_t oldMax = h.maxMovement, old = h.movement;
        const game::HeroWorld hw = map::HeroWorldOf(g, w.own->rus);
        const std::optional<int32_t> max = game::CalcMaxMovement(h, *w.own->tables, hw);
        if (!max) return Refuse("boat: getMobility");
        if (oldMax == 0) return Refuse("boat: a maximum movement of 0 (division by zero)");
        h.maxMovement = *max;
        int32_t multiplier = *max, divisor = oldMax;
        mod::AdmiralShare(h, (h.flags & kBoatFlag) != 0, multiplier, divisor);  // SoD_SP: 0x4a0cfb, 0x49e334
        if (divisor == 0) return Refuse("boat: a divisor of 0 (division by zero)");
        h.movement = int32_t(int64_t(int32_t(uint32_t(multiplier) * uint32_t(old))) / divisor);
    } else {
        h.movement = 0;
    }
    return 0;  // the hero's locator: the screen
}

// advManager::doEventBoat 0x4a1010 (ENG 0x4a0c80): the boat of the data leaves its cell; the hero is in a boat (no
// flight or water walking), its movement as BoatMovement; the boat taken by the hero and its owner; a local human's
// cursor becomes the boat's.
int Visit::Boat() {
    std::vector<map::Boat>& boats = g.map.map.objects.boats;
    if (cell->setup >= boats.size()) return Refuse("boat: a boat past the list");
    map::Boat& b = boats[cell->setup];
    if (!map::RestoreCell(b, g.map.map.body)) return Refuse("boat: restoreCell");
    h.flyPower = -1;
    h.waterwalkPower = -1;
    h.flags |= kBoatFlag;
    if (BoatMovement() != 0) return kNotReproduced;
    b.hero = h.id;
    b.unknown24 = 1;
    b.owner = uint8_t(h.owner);
    if (game::IsLocalHuman(g, h.owner, *w.victory)) {
        AdvContext& a = *w.context->adv;
        a.cursorType = 8;
        a.cursorDirection = int8_t(b.unknown1b);
        a.drawCursor = 1;
    }
    return 0;
}

// advManager::checkAdjacentMon(&fought) for g_currentPlayer's current hero: a wandering monster next to it is fought
// (doEventWanderingMonster; interactive for a local human current player without g_goSolo).
int Visit::CheckAdjacentMon() {
    map::PlayerState* p = Current();
    if (!p) return Refuse("checkAdjacentMon: no current player");
    if (p->currentHero < 0 || size_t(p->currentHero) >= g.heroes.size())
        return Refuse("checkAdjacentMon: no current hero (the original reads through NULL)");
    HeroState& x = g.heroes[size_t(p->currentHero)];
    uint32_t monster = kSearchNoPoint;
    if (!FindAdjacentMonster(*w.context->sw, MakePoint(x.x, x.y, x.z), monster, monster)) return 0;
    StopCursor(*w.context, true);
    x.destY = -1;
    x.destX = -1;
    const map::MapBody& b = g.map.map.body;
    const int64_t i = (int64_t(PointZ(monster)) * b.size + PointY(monster)) * b.size + PointX(monster);
    if (i < 0 || i >= int64_t(b.cells.size())) return Refuse("checkAdjacentMon: a cell past the map");
    const bool interactive = game::IsLocalHuman(g, w.currentPlayer, *w.victory) && !w.goSolo;
    if (!w.wanderingMonster) return Refuse("checkAdjacentMon: doEventWanderingMonster");
    return w.wanderingMonster(&g.map.map.body.cells[size_t(i)], p->currentHero, monster, interactive) == 0
               ? 0
               : Refuse("doEventWanderingMonster");
}

// advManager::doEventAnchor 0x49e670 (ENG 0x49e2e0): a hero in a boat lands: the boat flag cleared, its movement
// (BoatMovement), its facing the cursor's, the cursor a hero's (34), the fade's fizzle, checkAdjacentMon.
int Visit::Anchor() {
    if (!(h.flags & kBoatFlag)) return 0;
    h.flags &= ~kBoatFlag;
    if (BoatMovement() != 0) return kNotReproduced;
    AdvContext& a = *w.context->adv;
    h.unk47 = uint8_t(a.cursorDirection);
    a.cursorType = 0x22;
    a.drawCursor = 1;
    if (FizzleCenter(0) != 0) return kNotReproduced;
    return CheckAdjacentMon();
}

// game::getRandomLith GOG 0x4cdb80 (points, &result, exitType, excluded): the points whose cell is an enemy hero's (not
// of the local player's team) or an entrance of exitType with data other than excluded are counted; Range(1, count)
// picks one.
std::optional<bool> Visit::RandomLith(const std::vector<uint32_t>& points, int32_t exitType, uint32_t excluded,
                                      uint32_t& result) {
    const map::MapBody& b = g.map.map.body;
    auto open = [&](uint32_t pt) -> std::optional<bool> {
        const int64_t i = (int64_t(PointZ(pt)) * b.size + PointY(pt)) * b.size + PointX(pt);
        if (i < 0 || i >= int64_t(b.cells.size())) return std::nullopt;
        const map::MapCell& c = b.cells[size_t(i)];
        if (c.objectType == o::kHero && (c.flags & cell_flag::kTrigger)) {
            if (c.setup >= g.heroes.size()) return std::nullopt;
            if (!game::OnSameTeam(g, g.heroes[c.setup].owner, w.localPlayer)) return true;
        }
        return c.objectType == exitType && c.setup != excluded && (c.flags & cell_flag::kTrigger);
    };
    int32_t count = 0;
    for (const uint32_t pt : points) {
        const std::optional<bool> o = open(pt);
        if (!o) return std::nullopt;
        count += *o;
    }
    if (count == 0) return false;
    count = g.rng.Range(1, count);
    for (const uint32_t pt : points) {
        if (!*open(pt)) continue;
        if (--count == 0) {
            result = pt;
            return true;
        }
    }
    return false;
}

// The way out of a monolith or a gate: a hero standing there is seen by the local player (setVisibility radius 1)
// and met first (doEventHero; the visiting hero lost: done); then for a monolith stopCursor(1) and teleportTo(hero,
// point, sample, 0, 1, 0), for a gate (stop false) teleportTo when the exit is still a gate.
int Visit::TeleportOut(uint32_t to, bool stop) {
    map::MapBody& b = g.map.map.body;
    const int64_t i = (int64_t(PointZ(to)) * b.size + PointY(to)) * b.size + PointX(to);
    if (i < 0 || i >= int64_t(b.cells.size())) return Refuse("teleport: a cell past the map");
    map::MapCell& exit = b.cells[size_t(i)];
    if (exit.objectType == o::kHero) {
        // g_remoteOn: CSetVisibilityMsg(exit, g_netLocalGamePos, 1) to everyone first (transmitRemoteData GOG 0x5545f0).
        if (w.netBattle && w.netBattle->sendVisibility) w.netBattle->sendVisibility(to, w.localPlayer, 1);
        map::TownWorld tw = PlayTownWorld(g, *w.own);
        if (!map::SetVisibility(PointX(to), PointY(to), PointZ(to), w.localPlayer, 1, false, tw))
            return Refuse("teleport: setVisibility");
        Visit v{w, g, h, hero, &exit, to, human};
        if (v.Hero() != 0) return kNotReproduced;
        if (h.owner < 0) return 0;
    }
    if (stop) {
        StopCursor(*w.context, true);
    } else if (exit.objectType != o::kSubterraneanGate) {
        return 0;
    }
    if (!w.spells) return Refuse("teleport: no spell world");
    return TeleportTo(*w.spells, hero, to, false, true, false) == 0 ? 0 : Refuse("teleportTo");
}

// advManager::doEventLithOneWay 0x4a8230 / doEventLithTwoWay 0x4a8390 (ENG 0x4a7ea0, 0x4a8000): a random exit of the
// colour (the subtype): the one-way exits (type 44), or the other two-way monoliths (type 45, not this one's data).
int Visit::Monolith(bool twoWay) {
    // The teleport pools indexed with the signed subtype unchecked (as randomizeEvents' PushTeleport): one run of
    // 4-byte vectors, slots 0..7 two-way, 8..15 one-way exits, 16 whirlpools, 17 the gates' positions, 18 their pairs
    // (read as points). Further out (the event records' pointers) or below: refused.
    const int32_t slot = (twoWay ? 0 : 8) + cell->objectSubtype;
    const map::ObjectLists& l = g.lists;
    const std::vector<uint32_t>* pool = nullptr;
    std::vector<uint32_t> pairs;
    if (slot >= 0 && slot < 8) pool = &l.monolithsTwoWay[size_t(slot)];
    else if (slot >= 8 && slot < 16) pool = &l.monolithsOneWay[size_t(slot - 8)];
    else if (slot == 16) pool = &l.whirlpools;
    else if (slot == 17) pool = &l.gates.positions;
    else if (slot == 18) {
        pairs.assign(l.gates.exits.begin(), l.gates.exits.end());
        pool = &pairs;
    }
    if (!pool) return Refuse("monolith: a colour past the lists");
    uint32_t to = 0;
    const std::optional<bool> found = twoWay ? RandomLith(*pool, o::kMonolithTwoWay, cell->setup, to)
                                             : RandomLith(*pool, o::kMonolithExit, 0xffffffffu, to);
    if (!found) return Refuse("monolith: getRandomLith");
    if (!*found) return 0;
    return TeleportOut(to, true);
}

// The whirlpool (advManager::doWhirlpool 0x4acaa0 (ENG 0x4ac790) inlined before the exit): a human owner's hero
// without the Sea Captain's Hat loses half its weakest stack (by count · fight value; a lone stack keeps one), with a
// message; then a random other whirlpool's exit. SoD_SP's FixCreaturesOverflow chooses the stack by a 64-bit product
// (mod::WhirlpoolWide).
int Visit::Whirlpool() {
    if (game::IsHuman(g, h.owner) && !game::WearsArtifact(h, kSeaCaptainsHat, *w.own->tables)) {
        int32_t weakest = -1, weakestValue = 99999999;
        const std::vector<game::CreatureInfo>& cr = *w.own->tables->creatures;
        int stacks = 0;
        for (const int32_t type : h.armyTypes) stacks += type != -1;  // armyGroup::getNumArmies
        // SoD_SP's FixCreaturesOverflow (HiHook 0x4ac790, handler 0x1000f150): the least unsigned 64-bit product
        // (`wideWeakest`); without a stack it returns before the loop; none chosen: no loss and no message.
        const bool wide = mod::WhirlpoolWide();
        int32_t wideWeakest = -1;
        uint64_t least = UINT64_MAX;
        for (int k = 0; k < game::kArmySlotCount && !(wide && stacks == 0); ++k) {
            if (h.armyCounts[k] <= 0) continue;
            if (h.armyTypes[k] < 0 || size_t(h.armyTypes[k]) >= cr.size()) return Refuse("whirlpool: a creature past the table");
            const int32_t fight = cr[size_t(h.armyTypes[k])].fightValue;
            const int32_t v = int32_t(uint32_t(h.armyCounts[k]) * uint32_t(fight));
            if (v < weakestValue) {
                weakest = k;
                weakestValue = v;
            }
            const uint64_t wv = uint64_t(int64_t(h.armyCounts[k]) * int64_t(fight));
            if (wv < least) {
                wideWeakest = k;
                least = wv;
            }
        }
        if (wide) {
            if (wideWeakest != weakest) mod::NoteChange("FixCreaturesOverflow: doWhirlpool");
            weakest = wideWeakest;
        }
        if (weakest >= 0) {
            if (stacks > 1) {
                h.armyCounts[weakest] >>= 1;
                if (h.armyCounts[weakest] == 0) h.armyTypes[weakest] = -1;
            } else if (h.armyCounts[weakest] > 1) {
                h.armyCounts[weakest] >>= 1;
            }
            if (Message(Event(168)) != 0) return kNotReproduced;
        } else if (!wide) {
            return Refuse("whirlpool: no stack with troops (the original indexes −1)");
        }
    }
    uint32_t to = 0;
    const std::optional<bool> found = RandomLith(g.lists.whirlpools, o::kWhirlpool, cell->setup, to);
    if (!found) return Refuse("whirlpool: getRandomWhirlpool");
    if (!*found) return 0;
    StopCursor(*w.context, true);
    if (!w.spells) return Refuse("teleport: no spell world");
    return TeleportTo(*w.spells, hero, to, false, true, false) == 0 ? 0 : Refuse("teleportTo");
}

// The Subterranean Gate (inlined): the paired gate's point (none: a message, also for the AI); a hero there is met
// first; then teleportTo when the exit is a gate.
int Visit::SubterraneanGate() {
    const map::UndergroundGates& gates = g.lists.gates;
    if (cell->setup >= gates.exits.size()) return Refuse("gate: a gate past the list");
    const int32_t pair = gates.exits[cell->setup];
    uint32_t to = 0x3cff00ffu;  // type_point(0xff, 0xff, 0xff)
    if (pair >= 0) {
        if (size_t(pair) >= gates.positions.size()) return Refuse("gate: a pair past the list");
        to = gates.positions[size_t(pair)];
        const map::MapBody& b = g.map.map.body;
        const int64_t i = (int64_t(PointZ(to)) * b.size + PointY(to)) * b.size + PointX(to);
        if (i < 0 || i >= int64_t(b.cells.size())) return Refuse("gate: a cell past the map");
        const map::MapCell& c = b.cells[size_t(i)];
        if (!(c.objectType == o::kHero && (c.flags & cell_flag::kTrigger)) && c.objectType != o::kSubterraneanGate) to = kSearchNoPoint;
    }
    if ((to & 0x3ff) == 0xff) return Message(Event(153));
    return TeleportOut(to, false);
}

// advManager::doEventCoverOfDarkness 0x4a14b0 (ENG 0x4a1120): the cells within 20 are hidden from everyone but the
// local player's team, then every player's vision is set again.
int Visit::CoverOfDarkness() {
    if (human && Message(Event(31)) != 0) return kNotReproduced;
    map::TownWorld tw = PlayTownWorld(g, *w.own);
    if (!ResetVisibility(PointX(point), PointY(point), PointZ(point), w.localPlayer, 20, tw))
        return Refuse("cover of darkness: resetVisibility");
    if (!w.level || !w.level->constants) return Refuse("cover of darkness: no level constants");
    return ResetAllPlayerVisibility(g, tw, *w.own->tables, *w.level->constants) == 0
               ? 0
               : Refuse("cover of darkness: resetAllPlayerVisibility");
}

}  // namespace h3::adv::visit
