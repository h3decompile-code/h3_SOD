// The visits that move the hero or change its way of moving (h3/adv/object_visit.h): the boat and the anchor point,
// the whirlpools, the monoliths and the subterranean gates (game::getRandomLith 0x4cdb80 and its forms 0x4cddc0,
// 0x4cddf0, 0x4cde20, game::getUndergroundGateExit 0x4cde40, then advManager::teleportTo), advManager::checkAdjacentMon
// 0x481900 (ENG 0x481220) after the anchor, and the Cover of Darkness.
#include "h3/adv/adv_spells.h"
#include "h3/adv/new_day.h"
#include "h3/adv/object_visit_impl.h"
#include "h3/ui/advmap/adv_cells.h"
#include "h3/adv/pathfinder.h"
#include "h3/game/victory.h"
#include "h3/map/town_setup.h"
#include "h3/mod/sodsp_adventure.h"
#include "h3/mod/sodsp_movement.h"
#include "h3/mod/sodsp_fusion.h"

namespace h3::adv::visit {

namespace {

constexpr int32_t kAdmiralsHat = 0x88, kSeaCaptainsHat = 0x7b;
// advevent.txt 168: the whirlpool took troops; the hero record's m_armies[-1] (the dword before the types at +0x91).
constexpr int32_t kTextWhirlpool = 168;
constexpr int64_t kRecArmyMinusOne = 0x8d;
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
        // SoD_SP (LoHook 0x49e340, doEventAnchor's branch without the hat): landing, the maximum is getMobility(land).
        if (!(h.flags & kBoatFlag) && mod::SodSpLoaded()) {
            const game::HeroWorld hw = map::HeroWorldOf(g, w.own->rus);
            if (!mod::RefreshMaxMovement(h, 0, *w.own->tables, hw)) return Refuse("anchor: getMobility");
        }
    }
    // host: screen - TAdventureMapWindow::updateHeroLocator GOG 0x403560 (-1, 1, 1), any player
    Screen(VisitWorld::ScreenCall::kHeroLocator);
    return 0;
}

// advManager::doEventBoat 0x4a1010 (ENG 0x4a0c80): the boat of the data leaves its cell; the hero is in a boat (no
// flight or water walking), its movement as BoatMovement; the boat taken by the hero and its owner; a local human's
// cursor becomes the boat's.
int Visit::Boat() {
    std::vector<map::Boat>& boats = g.map.map.objects.boats;
    if (cell->setup >= boats.size()) return Refuse("boat: a boat past the list");
    map::Boat& b = boats[cell->setup];
    if (!map::RestoreCell(b, g.map.map.body, &g.towns)) return Refuse("boat: restoreCell");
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
        a.cursorSequence = ui::advmap::StandSequence(int8_t(b.unknown1b));
        // Inlined here: boat::getStandSequence GOG 0x4d9160 (StandSequence); m_cursorBaseFrame
        // (+0x1f8) is never read.
        a.drawCursor = 1;
        // host: screen - advManager::completeDraw GOG 0x40f870 (0) and advManager::updateScreen GOG 0x40f270 (0, 0):
        // the hero drawn as the boat at once (kRedraw; ADV-F44)
        Screen(VisitWorld::ScreenCall::kRedraw);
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
    // covers: soundManager::stopSample GOG 0x599e80 via StopCursor -> walkSampleStop
    StopCursor(*w.context, true);
    x.destY = -1;
    x.destX = -1;
    // host: screen - advManager::completeDraw GOG 0x40f870 (0) and advManager::updateScreen GOG 0x40f270 (0, 0):
    // the map without the route before the battle (kRedraw; ADV-F44). Not recorded in `dialogs`: the stands cannot
    // tell this caller (doEventAnchor) from moveHero's endMoveHero, whose copy is adv_step's host completeDraw.
    if (w.screen) w.screen(VisitWorld::ScreenCall::kRedraw);
    const map::MapBody& b = g.map.map.body;
    // Inlined here: advManager::getCell GOG 0x412bd0 (the monster's cell)
    const int64_t i = (int64_t(PointZ(monster)) * b.size + PointY(monster)) * b.size + PointX(monster);
    if (i < 0 || i >= int64_t(b.cells.size())) return Refuse("checkAdjacentMon: a cell past the map");
    // Inlined here: playerData::isLocalHuman GOG 0x4bad80 of g_currentPlayer (game::IsLocalHuman of its index).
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
    a.cursorSequence = ui::advmap::StandSequence(int8_t(h.unk47));
    // Inlined here: hero::getStandSequence GOG 0x4d9110 (StandSequence); m_cursorBaseFrame
    // (+0x1f8) is never read.
    a.drawCursor = 1;
    if (FizzleCenter(0) != 0) return kNotReproduced;
    return CheckAdjacentMon();
}

// game::getRandomLith GOG 0x4cdb80 (points, &result, exitType, excluded): the points whose cell is an enemy hero's (not
// of the local player's team) or an entrance of exitType with data other than excluded are counted; Range(1, count)
// picks one.
std::optional<bool> Visit::RandomLith(const std::vector<uint32_t>& pool, int32_t exitType, uint32_t poolExcluded,
                                      uint32_t& result) {
    const map::MapBody& b = g.map.map.body;
    const std::optional<bool> wog = WogLith(exitType);
    if (!wog) return std::nullopt;
    const std::vector<uint32_t>& points = *wog ? wogExits_ : pool;
    const uint32_t excluded = *wog ? 0xfffffffeu : poolExcluded;
    // SoD_SP's HeroFusion (LoHook 0x4cd8d4 in the counting loop's hero branch, handler 0x1001bbf0): in single player a
    // whirlpool's exit holding a hero (any owner) is not counted. The picking loop is not hooked: it still takes enemy
    // heroes' exits, so the drawn index may land on one and the last open exits are never drawn.
    const bool fusion = exitType == o::kWhirlpool && mod::HeroFusionSp();
    auto open = [&](uint32_t pt, bool counting) -> std::optional<bool> {
        const int64_t i = (int64_t(PointZ(pt)) * b.size + PointY(pt)) * b.size + PointX(pt);
        if (i < 0 || i >= int64_t(b.cells.size())) return std::nullopt;
        const map::MapCell& c = b.cells[size_t(i)];
        if (counting && fusion && c.objectType == o::kHero) {
            if (c.flags & cell_flag::kTrigger) mod::NoteChange("HeroFusion: a whirlpool's exit under a hero");
            return false;
        }
        if (c.objectType == o::kHero && (c.flags & cell_flag::kTrigger)) {
            if (c.setup >= g.heroes.size()) return std::nullopt;
            if (!game::OnSameTeam(g, g.heroes[c.setup].owner, w.localPlayer)) return true;
        }
        return c.objectType == exitType && c.setup != excluded && (c.flags & cell_flag::kTrigger);
    };
    int32_t count = 0;
    for (const uint32_t pt : points) {
        const std::optional<bool> o = open(pt, true);
        if (!o) return std::nullopt;
        count += *o;
    }
    if (count == 0) return false;
    count = g.rng.Range(1, count);
    for (const uint32_t pt : points) {
        if (!*open(pt, false)) continue;
        if (--count == 0) {
            result = pt;
            return true;
        }
    }
    return false;
}

// SoD_SP's HiHook on game::getRandomLith (0x4cd840, handler 0x10015010; mod::WogLithExits): in single player, when
// the cell under g_currentPlayer's current hero (getHero: -1 none) has a WoG subtype (8+), the exits are the map's
// entrances of exitType with that subtype (wogExits_). True: they apply; nullopt: a read past the cells or the heroes.
std::optional<bool> Visit::WogLith(int32_t exitType) {
    wogExits_.clear();
    if (!mod::SodSpLoaded() || mod::Multiplayer()) return false;
    const map::PlayerState* p = Current();
    if (!p) return std::nullopt;
    if (p->currentHero == -1) return false;
    if (p->currentHero < 0 || size_t(p->currentHero) >= g.heroes.size()) return std::nullopt;
    const game::HeroState& at = g.heroes[size_t(p->currentHero)];
    const map::MapBody& b = g.map.map.body;
    const int64_t source = (int64_t(at.z) * b.size + at.y) * b.size + at.x;  // GetMapItem 0x4086d0, unchecked
    const int r = mod::WogLithExits(b, &g.heroes, source, exitType, true, wogExits_);
    if (r == mod::kWogLithBad) return std::nullopt;
    return r == 1;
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
    // A monolith's teleportTo passes "telptout.wav"; a gate's passes none.
    const char* sample = stop ? "telptout.wav" : nullptr;
    return TeleportTo(*w.spells, hero, to, false, true, false, sample) == 0 ? 0 : Refuse("teleportTo");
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
    // With SoD_SP's WoG exits (RandomLith) the pool is not read: only its address is taken.
    static const std::vector<uint32_t> kNoPool;
    if (!pool) {
        const std::optional<bool> wog = WogLith(twoWay ? o::kMonolithTwoWay : o::kMonolithExit);
        if (!wog || !*wog) return Refuse("monolith: a colour past the lists");
        pool = &kNoPool;
    }
    // Inlined here: game::getRandomLithExit GOG 0x4cddc0 (one-way: the exits of the colour, type 44, none excluded)
    // Inlined here: game::getRandomLith GOG 0x4cddf0 (two-way: the colour's monoliths, type 45, this one excluded)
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
        for (const int32_t type : h.armyTypes) stacks += type != -1;  // Inlined here: armyGroup::getNumArmies GOG 0x44acc0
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
            if (Message(Event(kTextWhirlpool)) != 0) return kNotReproduced;
        } else if (!wide) {
            // No stack with troops: the original indexes slot -1 unchecked (ADV-G18). m_numTroops[-1] is
            // m_armies[6] (the counts follow the seven types at hero +0x91), m_armies[-1] the dword at hero +0x8d.
            int32_t& troops = h.armyTypes[game::kArmySlotCount - 1];
            if (stacks > 1) {
                troops >>= 1;
                if (troops == 0)
                    for (int64_t b = 0; b < 4; ++b)
                        if (!game::SetHeroRecordByte(g.heroes, h, kRecArmyMinusOne + b, 0xff)) return Refuse("whirlpool: m_armies[-1] past the records");
            } else if (troops > 1) {
                troops >>= 1;
            }
            if (Message(Event(kTextWhirlpool)) != 0) return kNotReproduced;
        }
    }
    // Inlined here: game::getRandomWhirlpool GOG 0x4cde20 (the whirlpools, type 111, this one excluded)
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
    // Inlined here: game::getUndergroundGateExit GOG 0x4cde40 (the paired gate: a hero on it or a gate, else none)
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
    if (human && MapMessage(0x4a1155, Event(31)) != 0) return kNotReproduced;
    // host: sendResetVisibility — transmitRemoteData GOG 0x5545f0 (g_remoteOn: netBattle is set exactly then):
    // CResetVisibilityMsg(point, g_netLocalGamePos, 20) to 0x7f.
    constexpr int32_t kCoverRange = 20;
    if (w.netBattle && w.netBattle->sendResetVisibility)
        w.netBattle->sendResetVisibility(point, w.localPlayer, kCoverRange);
    map::TownWorld tw = PlayTownWorld(g, *w.own);
    if (!ResetVisibility(PointX(point), PointY(point), PointZ(point), w.localPlayer, kCoverRange, tw))
        return Refuse("cover of darkness: resetVisibility");
    if (!w.level || !w.level->constants) return Refuse("cover of darkness: no level constants");
    if (ResetAllPlayerVisibility(g, tw, *w.own->tables, *w.level->constants) != 0)
        return Refuse("cover of darkness: resetAllPlayerVisibility");
    // host: screen - advManager::completeDraw GOG 0x40f870 (0) and advManager::updateScreen GOG 0x40f270 (0, 0):
    // the shroud drawn at once, for every player (kRedraw; ADV-F44)
    Screen(VisitWorld::ScreenCall::kRedraw);
    return 0;
}

}  // namespace h3::adv::visit
