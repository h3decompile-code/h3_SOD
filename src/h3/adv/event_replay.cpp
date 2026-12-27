#include "h3/adv/event_replay.h"

#include <cstdio>

#include "h3/adv/object_visit.h"
#include "h3/adv/pathfinder.h"
#include "h3/map/h3m_objects.h"
#include "h3/map/h3m_place.h"
#include "h3/mod/options.h"

namespace h3::adv {

namespace {

using game::HeroState;
using map::kNotReproduced;

constexpr uint32_t kBoatFlag = 0x40000;   // hero +0x105 bit 18: in a boat
constexpr int32_t kBoatObject = 8;        // type_obscuring_object's type of a boat

int Fail(ReplayWorld& w, const char* what) {
    w.failed = what;
    return kNotReproduced;
}

HeroContextWorld& Context(ReplayWorld& w) { return *w.step->context; }
map::NewMapGame& Game(ReplayWorld& w) { return *Context(w).game; }

// advManager::completeDraw GOG 0x40f870 (0) and advManager::updateScreen GOG 0x40f270 (0, 0): the host's screen.
void Screen(ReplayWorld& w) {
    ++w.screens;
    if (w.screen) w.screen();
}

// getMapExtraPtr GOG 0x4f79e0 (x, y, z): the visibility word of a cell ((H·z + y)·W + x with the global map size), unchecked in the
// original; nullptr (refused) past the array.
uint8_t* MapExtraPtr(ReplayWorld& w, int32_t x, int32_t y, int32_t z) {
    HeroContextWorld& c = Context(w);
    std::vector<uint8_t>& v = c.game->map.map.body.tileVision;
    const int64_t i = (int64_t(c.sw->mapHeight) * z + y) * c.sw->mapWidth + x;
    if (i < 0 || uint64_t(i) * 2 + 2 > v.size()) return nullptr;
    return &v[size_t(i) * 2];
}
// getMapExtra GOG 0x4f79b0 (x, y, z) & g_mapVisibilityBit. nullopt: past the array.
std::optional<bool> Visible(ReplayWorld& w, int32_t x, int32_t y, int32_t z) {
    const uint8_t* p = MapExtraPtr(w, x, y, z);
    if (!p) return std::nullopt;
    return (uint16_t(p[0] | p[1] << 8) & Context(w).visibilityBit) != 0;
}
// draw and the point seen by the local team: the screen. false: refused.
bool DrawIfVisible(ReplayWorld& w, bool draw, int32_t x, int32_t y, int32_t z) {
    if (!draw) return true;
    const std::optional<bool> seen = Visible(w, x, y, z);
    if (!seen) return false;
    if (*seen) Screen(w);
    return true;
}

HeroState* Hero(ReplayWorld& w, int32_t index) {
    map::NewMapGame& g = Game(w);
    return index >= 0 && size_t(index) < g.heroes.size() ? &g.heroes[size_t(index)] : nullptr;
}
map::Boat* BoatAt(ReplayWorld& w, int32_t index) {
    std::vector<map::Boat>& boats = Game(w).map.map.objects.boats;
    return index >= 0 && size_t(index) < boats.size() ? &boats[size_t(index)] : nullptr;
}

// The file's static setPlayer(newPlayer), inlined into the replays: another player than the local one first gets
// deactivateCurrTown(0) and deactivateCurrHero(0) (of g_currentPlayer); then g_netLocalGamePos, g_currentPlayer and
// g_curPlayerBit are the new player's. A player outside 0..7 (a record of a hex-edited save) makes g_currentPlayer
// point outside the players: refused.
int SetPlayer(ReplayWorld& w, int32_t player) {
    HeroContextWorld& c = Context(w);
    map::NewMapGame& g = *c.game;
    if (c.localPlayer != player) {
        // Inlined here: advManager::deactivateCurrTown GOG 0x417570 (0) and
        // Inlined here: advManager::deactivateCurrHero GOG 0x4175a0 (0).
        if (c.currentPlayer < 0 || c.currentPlayer >= map::kPlayerCount) return Fail(w, "setPlayer: no current player");
        g.players[size_t(c.currentPlayer)].currentTown = -1;  // deactivateCurrTown(0): 0xff
        if (DemobilizeCurrHero(c, false, false) != 0) return Fail(w, "setPlayer: deactivateCurrHero");
        g.players[size_t(c.currentPlayer)].currentHero = -1;
    }
    if (player < 0 || player >= map::kPlayerCount) return Fail(w, "setPlayer: a player outside 0..7");
    c.localPlayer = player;
    c.currentPlayer = player;
    w.step->own->localPlayer = player;
    c.sw->playerBit = uint8_t(1u << player);
    return 0;
}

// The hero's context unless it is the current player's mobile hero: setHeroContext(hero, 1, 0, draw).
int EnsureContext(ReplayWorld& w, const HeroState& h, bool draw) {
    HeroContextWorld& c = Context(w);
    if (c.currentPlayer < 0 || c.currentPlayer >= map::kPlayerCount) return Fail(w, "no current player");
    if (c.game->players[size_t(c.currentPlayer)].currentHero != h.id || !c.adv->curHeroMobile)
        if (SetHeroContext(c, h.id, 1, false, draw) != 0) return Fail(w, "setHeroContext");
    return 0;
}

// type_record_shroud::replay GOG 0x49be60 (draw): from the last change to the first each cell gets its new bits; a
// change of the local team's bit is drawn.
int ReplayShroud(ReplayWorld& w, const map::ShroudRecord& r, bool draw) {
    const uint16_t bit = Context(w).visibilityBit;
    bool changed = false;
    for (size_t i = r.entries.size(); i-- > 0;) {
        const map::ShroudEntry& e = r.entries[i];
        if ((bit & e.after) != (bit & e.before)) changed = true;
        uint8_t* p = MapExtraPtr(w, PointX(e.x), PointX(e.yz), int32_t(uint32_t(e.yz) << 18) >> 28);
        if (!p) return Fail(w, "shroud replay: a cell past the vision array");
        p[0] = uint8_t(e.after);
        p[1] = uint8_t(e.after >> 8);
    }
    if (draw && changed) Screen(w);
    return 0;
}
// type_record_shroud::undo GOG 0x49bf20: from the last change to the first each cell gets its old bits.
int UndoShroud(ReplayWorld& w, const map::ShroudRecord& r) {
    for (size_t i = r.entries.size(); i-- > 0;) {
        const map::ShroudEntry& e = r.entries[i];
        uint8_t* p = MapExtraPtr(w, PointX(e.x), PointX(e.yz), int32_t(uint32_t(e.yz) << 18) >> 28);
        if (!p) return Fail(w, "shroud undo: a cell past the vision array");
        p[0] = uint8_t(e.before);
        p[1] = uint8_t(e.before >> 8);
    }
    return 0;
}

// type_record_show_hero::replay GOG 0x49b800 (draw): setPlayer(the record's player); the hero at the location, on its
// cell, the new owner, in a boat or not; a drawn change seen by the local team takes the hero's context
// (setHeroContext(hero, 1, 0, draw) unless it is the current player's mobile hero) and the screen.
int ReplayShowHero(ReplayWorld& w, const map::ShowHeroRecord& r, bool draw) {
    if (SetPlayer(w, int8_t(r.currentPlayer)) != 0) return kNotReproduced;
    HeroState* h = Hero(w, r.hero);
    if (!h) return Fail(w, "show hero: a hero past the heroes");
    const int32_t x = PointX(r.position), y = PointY(r.position), z = PointZ(r.position);
    h->x = int16_t(x);
    h->y = int16_t(y);
    h->z = int16_t(z);
    if (ObscureCell(*h, *Context(w).sw) != 0) return Fail(w, "show hero: obscureCell");
    h->owner = int8_t(r.player);
    if (r.unk18) h->flags |= kBoatFlag;
    else h->flags &= ~kBoatFlag;
    if (draw) {
        const std::optional<bool> seen = Visible(w, x, y, z);
        if (!seen) return Fail(w, "show hero: a cell past the vision array");
        if (*seen) {
            if (EnsureContext(w, *h, draw) != 0) return kNotReproduced;
            Screen(w);
        }
    }
    return 0;
}
// type_record_show_hero::undo GOG 0x49b960: the hero off its cell; the local player's new hero gives up the cursor and
// the mobility latch; the previous owner, location and boat flag.
int UndoShowHero(ReplayWorld& w, const map::ShowHeroRecord& r) {
    HeroContextWorld& c = Context(w);
    HeroState* h = Hero(w, r.hero);
    if (!h) return Fail(w, "show hero undo: a hero past the heroes");
    if (RestoreCell(*h, *c.sw) != 0) return Fail(w, "show hero undo: restoreCell");
    if (c.localPlayer == int8_t(r.player)) {
        c.adv->drawCursor = 0;
        c.adv->curHeroMobile = 0;
    }
    h->owner = r.oldOwner;
    h->x = int16_t(PointX(r.oldPosition));
    h->y = int16_t(PointY(r.oldPosition));
    h->z = int16_t(PointZ(r.oldPosition));
    if (r.inBoat) h->flags |= kBoatFlag;
    else h->flags &= ~kBoatFlag;
    return 0;
}

// type_record_move_hero::replay GOG 0x49a7c0 (draw): setPlayer; the hero's context (setHeroContext(hero, 1, 0, draw)
// unless it is the current player's mobile hero); its facing the direction; the drawing on when drawn and
// getMoveShowIt (then the cursor drawn); turnTo when the cursor faces elsewhere; animateMove by the record's offset.
int ReplayMove(ReplayWorld& w, const map::PlayRecord& r, bool draw) {
    if (SetPlayer(w, int8_t(r.player)) != 0) return kNotReproduced;
    HeroContextWorld& c = Context(w);
    HeroState* h = Hero(w, r.move.hero);
    if (!h) return Fail(w, "move: a hero past the heroes");
    if (EnsureContext(w, *h, draw) != 0) return kNotReproduced;
    const int32_t direction = int8_t(r.move.direction);
    h->unk47 = r.move.direction;
    bool show = false;
    if (draw) {
        const std::optional<bool> s = GetMoveShowIt(c, *h, direction);
        if (!s) return Fail(w, "move: getMoveShowIt");
        show = *s;
    }
    c.adv->completeDrawEnabled = show ? 1 : 0;
    if (show) c.adv->drawCursor = 1;
    if (c.adv->cursorDirection != direction) TurnTo(c, direction);
    AnimateMove(c, *h, direction, PointX(r.move.destination) - PointX(r.move.source),
                PointY(r.move.destination) - PointY(r.move.source), w.step->animateMove);
    return 0;
}
// type_record_move_hero::undo GOG 0x49a910 (also type_record_teleport's): the hero's on-map flag (+0x06) sampled
// first, the hero off its cell, the facing restored, the source position, back on its cell when it was on the map.
int UndoMove(ReplayWorld& w, const map::PlayRecord& r) {
    HeroContextWorld& c = Context(w);
    HeroState* h = Hero(w, r.move.hero);
    if (!h) return Fail(w, "move undo: a hero past the heroes");
    const bool wasOnMap = h->isVisible != 0;
    if (RestoreCell(*h, *c.sw) != 0) return Fail(w, "move undo: restoreCell");
    h->unk47 = r.move.restoreFacing;
    h->x = int16_t(PointX(r.move.source));
    h->y = int16_t(PointY(r.move.source));
    h->z = int16_t(PointZ(r.move.source));
    if (wasOnMap && ObscureCell(*h, *c.sw) != 0) return Fail(w, "move undo: obscureCell");
    return 0;
}

// type_record_hide_hero::replay GOG 0x49b570 (draw): setPlayer; a hero that was not in a garrison takes the context
// when the local player owned it (unless it is the current mobile hero) and leaves its cell; restoreCell again (a
// garrison hero's; a no-op for one already off its cell); the new owner; the local player's hero gives up the cursor
// and the mobility latch; the screen when drawn.
int ReplayHideHero(ReplayWorld& w, const map::PlayRecord& r, bool draw) {
    if (SetPlayer(w, int8_t(r.player)) != 0) return kNotReproduced;
    HeroContextWorld& c = Context(w);
    HeroState* h = Hero(w, r.target);
    if (!h) return Fail(w, "hide hero: a hero past the heroes");
    if (!r.garrison) {
        if (c.localPlayer == r.oldOwner && EnsureContext(w, *h, draw) != 0) return kNotReproduced;
        if (RestoreCell(*h, *c.sw) != 0) return Fail(w, "hide hero: restoreCell");
    }
    if (RestoreCell(*h, *c.sw) != 0) return Fail(w, "hide hero: restoreCell");
    h->owner = int8_t(r.owner);
    if (c.localPlayer == r.oldOwner && !r.garrison) {
        c.adv->drawCursor = 0;
        c.adv->curHeroMobile = 0;
    }
    if (draw) Screen(w);
    return 0;
}
// type_record_hide_hero::undo GOG 0x49b680: the previous owner; a hero that was not in a garrison back on its cell.
int UndoHideHero(ReplayWorld& w, const map::PlayRecord& r) {
    HeroState* h = Hero(w, r.target);
    if (!h) return Fail(w, "hide hero undo: a hero past the heroes");
    h->owner = r.oldOwner;
    if (!r.garrison && ObscureCell(*h, *Context(w).sw) != 0) return Fail(w, "hide hero undo: obscureCell");
    return 0;
}

// type_record_claim_mine::replay GOG 0x49ab40 (draw): game::claimMine(mine, new owner, const_recorded_action 3) (no
// record; the visibility; the flagged-mine check); drawn when the mine's cell is seen by the local team.
int ReplayClaimMine(ReplayWorld& w, const map::PlayRecord& r, bool draw) {
    map::NewMapGame& g = Game(w);
    if (r.target < 0 || size_t(r.target) >= g.map.map.objects.mines.size()) return Fail(w, "claim mine: a mine past the mines");
    if (game::ClaimMineInPlay(g, r.target, int8_t(r.owner), 3, *w.victory) != 0) return Fail(w, "claimMine");
    const map::Mine& m = g.map.map.objects.mines[size_t(r.target)];
    if (!DrawIfVisible(w, draw, m.x, m.y, m.z)) return Fail(w, "claim mine: a cell past the vision array");
    return 0;
}
// type_record_claim_mine::undo GOG 0x49abc0: the previous owner.
int UndoClaimMine(ReplayWorld& w, const map::PlayRecord& r) {
    std::vector<map::Mine>& mines = Game(w).map.map.objects.mines;
    if (r.target < 0 || size_t(r.target) >= mines.size()) return Fail(w, "claim mine undo: a mine past the mines");
    mines[size_t(r.target)].owner = uint8_t(r.oldOwner);
    return 0;
}

// type_record_claim_town::replay GOG 0x49ac20 (draw): the town's new owner; drawn when its cell is seen.
int ReplayClaimTown(ReplayWorld& w, const map::PlayRecord& r, bool draw) {
    map::NewMapGame& g = Game(w);
    if (r.target < 0 || size_t(r.target) >= g.towns.size()) return Fail(w, "claim town: a town past the towns");
    game::TownState& t = g.towns[size_t(r.target)];
    t.owner = int8_t(r.owner);
    if (!DrawIfVisible(w, draw, t.x, t.y, t.z)) return Fail(w, "claim town: a cell past the vision array");
    return 0;
}
// type_record_claim_town::undo GOG 0x49aca0: the previous owner.
int UndoClaimTown(ReplayWorld& w, const map::PlayRecord& r) {
    map::NewMapGame& g = Game(w);
    if (r.target < 0 || size_t(r.target) >= g.towns.size()) return Fail(w, "claim town undo: a town past the towns");
    g.towns[size_t(r.target)].owner = r.oldOwner;
    return 0;
}

// type_record_hide_boat::replay GOG 0x49ae80 (draw): the boat's occupied byte and hero, the boat off its cell; the
// screen when drawn.
int ReplayHideBoat(ReplayWorld& w, const map::PlayRecord& r, bool draw) {
    map::Boat* b = BoatAt(w, r.boat.boat);
    if (!b) return Fail(w, "hide boat: a boat past the boats");
    b->unknown24 = r.boat.occupied;
    b->hero = r.boat.occupyingHero;
    if (!map::RestoreCell(*b, Game(w).map.map.body, &Game(w).towns)) return Fail(w, "hide boat: restoreCell");
    if (draw) Screen(w);
    return 0;
}
// type_record_hide_boat::undo GOG 0x49aed0: the previous occupied byte and hero, the boat back on its cell.
int UndoHideBoat(ReplayWorld& w, const map::PlayRecord& r) {
    map::Boat* b = BoatAt(w, r.boat.boat);
    if (!b) return Fail(w, "hide boat undo: a boat past the boats");
    b->unknown24 = r.boat.previousOccupied;
    b->hero = r.boat.previousHero;
    if (!map::ObscureCell(*b, kBoatObject, b->index, Game(w).map.map.body, &Game(w).towns)) return Fail(w, "hide boat undo: obscureCell");
    return 0;
}

// type_record_show_boat::replay GOG 0x49b040 (draw): the occupied byte, the location, the boat on its cell; drawn when
// the location is seen.
int ReplayShowBoat(ReplayWorld& w, const map::PlayRecord& r, bool draw) {
    map::Boat* b = BoatAt(w, r.boat.boat);
    if (!b) return Fail(w, "show boat: a boat past the boats");
    const int32_t x = PointX(r.boat.location), y = PointY(r.boat.location), z = PointZ(r.boat.location);
    b->unknown24 = r.boat.occupied;
    b->x = uint16_t(x);
    b->y = uint16_t(y);
    b->z = uint16_t(z);
    if (!map::ObscureCell(*b, kBoatObject, b->index, Game(w).map.map.body, &Game(w).towns)) return Fail(w, "show boat: obscureCell");
    if (!DrawIfVisible(w, draw, x, y, z)) return Fail(w, "show boat: a cell past the vision array");
    return 0;
}
// type_record_show_boat::undo GOG 0x49b100: the previous occupied byte, the boat off its cell, the previous location.
int UndoShowBoat(ReplayWorld& w, const map::PlayRecord& r) {
    map::Boat* b = BoatAt(w, r.boat.boat);
    if (!b) return Fail(w, "show boat undo: a boat past the boats");
    b->unknown24 = r.boat.previousOccupied;
    if (!map::RestoreCell(*b, Game(w).map.map.body, &Game(w).towns)) return Fail(w, "show boat undo: restoreCell");
    b->x = uint16_t(PointX(r.boat.previousLocation));
    b->y = uint16_t(PointY(r.boat.previousLocation));
    b->z = uint16_t(PointZ(r.boat.previousLocation));
    return 0;
}

// game::getCell(point): NewfullMap::cell(x, y, z) by the map's size, unchecked (refused past the cells).
map::MapCell* RawCell(ReplayWorld& w, uint32_t point) {
    map::MapBody& b = Game(w).map.map.body;
    const int64_t i = (int64_t(PointZ(point)) * b.size + PointY(point)) * b.size + PointX(point);
    return i >= 0 && i < int64_t(b.cells.size()) ? &b.cells[size_t(i)] : nullptr;
}

// type_record_erase::replay GOG 0x49b280 (draw): mobilizeCurrHero(1, 0, draw); eraseObj(cell, point, 0); drawn when
// the point is seen; demobilizeCurrHero(0, draw).
int ReplayErase(ReplayWorld& w, const map::PlayRecord& r, bool draw) {
    HeroContextWorld& c = Context(w);
    map::MapCell* cell = RawCell(w, r.erase.point);
    if (!cell) return Fail(w, "erase: a cell past the map");
    if (MobilizeCurrHero(c, 1, false, draw) != 0) return Fail(w, "erase: mobilizeCurrHero");
    const char* why = nullptr;
    if (visit::EraseObj(*c.game, *cell, r.erase.point, false, w.step->own->localPlayer, w.objectTypes, &why,
                        w.step->own) != 0)
        return Fail(w, why ? why : "eraseObj");
    // eraseObj's setEnvironmentOrigin(getMapCenter(), 1) GOG 0x4183d0 (the context's host; nothing without
    // m_playSounds).
    if (c.environmentOrigin) c.environmentOrigin(MapCenterOf(*c.adv), 1);
    if (!DrawIfVisible(w, draw, PointX(r.erase.point), PointY(r.erase.point), PointZ(r.erase.point)))
        return Fail(w, "erase: a cell past the vision array");
    if (DemobilizeCurrHero(c, false, draw) != 0) return Fail(w, "erase: demobilizeCurrHero");
    return 0;
}
// type_record_erase::undo GOG 0x49b370: NewfullMap::placeObject(the object, 0); the cell's data and subtype back.
int UndoErase(ReplayWorld& w, const map::PlayRecord& r) {
    map::NewMapGame& g = Game(w);
    HeroContextWorld& c = Context(w);
    map::PlaceContext pc;
    pc.body = &g.map.map.body;
    pc.mapWidth = c.sw->mapWidth;
    pc.mapHeight = c.sw->mapHeight;
    pc.heroes = &g.heroes;
    SearchWorld* sw = c.sw;
    pc.heroCell = [sw](HeroState& x, bool obscure) { return obscure ? ObscureCell(x, *sw) : RestoreCell(x, *sw); };
    if (map::PlaceObject(uint32_t(r.erase.object), 0, g.map.map.objects, pc) != 0) return Fail(w, "erase undo: placeObject");
    map::MapCell* cell = RawCell(w, r.erase.point);
    if (!cell) return Fail(w, "erase undo: a cell past the map");
    cell->setup = r.erase.setup;
    cell->objectSubtype = int16_t(r.erase.subtype);
    return 0;
}

uint8_t PlayRecordPlayer(const map::PlayRecord& p) {
    return p.kind == map::PlayRecord::kShowHero ? p.show.currentPlayer : p.player;
}

// type_record_move_hero, type_record_hide_hero or type_record_show_hero (the classes whose replay calls setPlayer
// and HD.Fix.Crit.ReplayTurn.AI7DaysExpireLose guards; teleport is not in HD's list).
bool IsHeroRecord(const map::NewMapGame& g, size_t i) {
    if (i < g.shroudRecords.size()) return false;
    i -= g.shroudRecords.size();
    if (i < g.showHeroRecords.size()) return true;
    const map::PlayRecord::Kind k = g.playRecords[i - g.showHeroRecords.size()].kind;
    return k == map::PlayRecord::kMove || k == map::PlayRecord::kHideHero || k == map::PlayRecord::kShowHero;
}

}  // namespace

size_t RecordCount(const map::NewMapGame& g) {
    return g.shroudRecords.size() + g.showHeroRecords.size() + g.playRecords.size();
}

uint8_t RecordPlayer(const map::NewMapGame& g, size_t i) {
    if (i < g.shroudRecords.size()) return g.shroudRecords[i].player;
    i -= g.shroudRecords.size();
    if (i < g.showHeroRecords.size()) return g.showHeroRecords[i].currentPlayer;
    return PlayRecordPlayer(g.playRecords[i - g.showHeroRecords.size()]);
}

int ReplayRecord(ReplayWorld& w, size_t i, bool draw) {
    map::NewMapGame& g = Game(w);
    if (i < g.shroudRecords.size()) return ReplayShroud(w, g.shroudRecords[i], draw);
    i -= g.shroudRecords.size();
    if (i < g.showHeroRecords.size()) return ReplayShowHero(w, g.showHeroRecords[i], draw);
    const map::PlayRecord& r = g.playRecords[i - g.showHeroRecords.size()];
    switch (r.kind) {
    case map::PlayRecord::kShroud: return ReplayShroud(w, r.shroud, draw);
    case map::PlayRecord::kShowHero: return ReplayShowHero(w, r.show, draw);
    case map::PlayRecord::kHideHero: return ReplayHideHero(w, r, draw);
    case map::PlayRecord::kClaimTown: return ReplayClaimTown(w, r, draw);
    case map::PlayRecord::kClaimMine: return ReplayClaimMine(w, r, draw);
    case map::PlayRecord::kShowBoat: return ReplayShowBoat(w, r, draw);
    case map::PlayRecord::kHideBoat: return ReplayHideBoat(w, r, draw);
    case map::PlayRecord::kMove: return ReplayMove(w, r, draw);
    case map::PlayRecord::kTeleport:  // type_record_teleport::replay GOG 0x49a9c0
        if (SetPlayer(w, int8_t(r.player)) != 0) return kNotReproduced;
        // advManager::teleportTo(hero, destination, no sample, not remote, draw, a replay).
        return TeleportTo(*w.spells, r.move.hero, r.move.destination, false, draw, true) == 0
                   ? 0
                   : Fail(w, "teleportTo");
    case map::PlayRecord::kErase: return ReplayErase(w, r, draw);
    case map::PlayRecord::kPlayerDeath:
        ReplayPlayerDeath(w, r.target, draw);
        return 0;
    }
    return Fail(w, "a record of an unknown class");
}

int UndoRecord(ReplayWorld& w, size_t i) {
    map::NewMapGame& g = Game(w);
    if (i < g.shroudRecords.size()) return UndoShroud(w, g.shroudRecords[i]);
    i -= g.shroudRecords.size();
    if (i < g.showHeroRecords.size()) return UndoShowHero(w, g.showHeroRecords[i]);
    const map::PlayRecord& r = g.playRecords[i - g.showHeroRecords.size()];
    switch (r.kind) {
    case map::PlayRecord::kShroud: return UndoShroud(w, r.shroud);
    case map::PlayRecord::kShowHero: return UndoShowHero(w, r.show);
    case map::PlayRecord::kHideHero: return UndoHideHero(w, r);
    case map::PlayRecord::kClaimTown: return UndoClaimTown(w, r);
    case map::PlayRecord::kClaimMine: return UndoClaimMine(w, r);
    case map::PlayRecord::kShowBoat: return UndoShowBoat(w, r);
    case map::PlayRecord::kHideBoat: return UndoHideBoat(w, r);
    case map::PlayRecord::kMove:
    case map::PlayRecord::kTeleport: return UndoMove(w, r);
    case map::PlayRecord::kErase: return UndoErase(w, r);
    case map::PlayRecord::kPlayerDeath: return 0;  // the base's empty undo (GOG 0x5bc690)
    }
    return Fail(w, "a record of an unknown class");
}

void ReplayPlayerDeath(ReplayWorld& w, int32_t player, bool draw) {
    // Inlined here: formatString GOG 0x50c600 (snprintf), of genrltxt.txt 6 with game::getPlayerName GOG 0x4ceb60 of the dead player (a signed
    // char; outside 0..7 it names player 0). No setPlayer: the record changes nothing.
    // host: playerDefeated — normalDialog GOG 0x4f6570 (the text, 1, -1, -1, 10, player, -1, -1, -1, 5000, -1, 0)
    if (!draw) return;
    // HD+ (HiHook 0x49b710, handler 0x01085ab0): nothing for a player outside 0..7.
    if (mod::HdMapRules() && (player < 0 || player >= game::kPlayerCount)) {
        mod::NoteChange("HD+: the death record of no player");
        return;
    }
    std::string text;
    if (w.victory && w.victory->general && w.victory->general->size() > 6) {
        const std::string name = game::GetPlayerName(Game(w), player, *w.victory);
        char buf[1024];
        std::snprintf(buf, sizeof buf, (*w.victory->general)[6].c_str(), name.c_str());
        text = buf;
    }
    if (w.playerDefeated) w.playerDefeated(player, text);
}

int PlayRecordedEvents(ReplayWorld& w) {
    HeroContextWorld& c = Context(w);
    map::NewMapGame& g = *c.game;
    AdvContext& a = *c.adv;
    OwnershipContext& own = *w.step->own;
    const int32_t savedPlayer = c.localPlayer;
    if (c.currentPlayer < 0 || c.currentPlayer >= map::kPlayerCount) return Fail(w, "no current player");
    const int32_t acting = c.currentPlayer;
    map::PlayerState& ps = g.players[size_t(acting)];
    int32_t currHero = ps.currentHero;  // game::getCurrHero: -1 none
    a.messageBypass = 1;                // g_completeDrawMessageBypass: no records while replaying
    own.replaying = true;
    int32_t currTown = int8_t(ps.currentTown) >= 0 ? int8_t(ps.currentTown) : -1;
    const bool hd = w.ownTurn || mod::SodReplay();
    auto skips = [&w](uint8_t player, bool heroRecord) {
        return w.ownTurn ? player >= map::kPlayerCount : mod::ReplaySkips(player, heroRecord);
    };
    // The player whose records are not drawn: the original's g_netLocalGamePos at the start; HD.SoD's
    // game::getLocalPlayerGamePos (GOG 0x4cea20, taken before the undo: the hot seat's local human, else
    // g_localGamePos).
    const int32_t ownPlayer = hd && w.victory ? game::LocalPlayerGamePos(g, *w.victory) : savedPlayer;
    // HD.SoD's replacement (mod::SodReplay): the vision words snapshot before anything, restored after the replay.
    std::vector<uint8_t> vision;
    if (hd) {
        vision = g.map.map.body.tileVision;
        // A hero id below -1 is no hero for HD (the original takes getCurrHero of it).
        if (currHero < -1) currHero = -1;
    }
    if (currHero == -1 && currTown == -1) {
        if (ps.heroCount > 0) {
            currHero = ps.heroes[0];
            if (hd && currHero < 0) currHero = -1;  // HD: heroes[0] >= 0 ? that hero : none
        } else if (hd) {
            // HD: townIds[0] >= 0 ? that town : none.
            const int32_t first = g.playerTowns[size_t(acting)].towns[0];
            currTown = first >= 0 ? first : -1;
        } else {
            // game::getTown(townIds[0]) with its -1 arm (GOG 0x49d848..0x49d851): a player without heroes and towns
            // gets no context restored at the end. A hacked slot below -1 makes a town pointer before the vector.
            currTown = g.playerTowns[size_t(acting)].towns[0];
            if (currTown < -1) return Fail(w, "a town slot below -1");
        }
    }
    const size_t count = RecordCount(g);
    for (size_t i = count; i-- > 0;) {
        if (hd && skips(RecordPlayer(g, i), false)) continue;
        if (UndoRecord(w, i) != 0) return kNotReproduced;
    }
    Screen(w);
    bool interrupted = false;
    const int32_t savedWalkSpeed = w.walkSpeed;
    // The original keeps the blackout as a bool (restored as 0 or 1); HD.SoD's replay keeps the dword itself.
    const int32_t savedSuppress = hd ? a.blackoutComputer : (a.blackoutComputer != 0 ? 1 : 0);
    if (w.walkSpeed > 4) w.walkSpeed = 4;
    a.blackoutComputer = 0;
    for (size_t j = 0; j < count; ++j) {
        const uint8_t player = RecordPlayer(g, j);
        const bool draw = !interrupted && (int8_t(player) == ownPlayer) == w.ownTurn;
        if (!skips(player, hd || IsHeroRecord(g, j)) && ReplayRecord(w, j, draw) != 0)
            return kNotReproduced;
        // host: getEvent — inputManager::getEvent GOG 0x4ec590 (an input interrupts the replay's drawing).
        const int32_t msg = w.getEvent ? w.getEvent() : kMessageNone;
        if (hd) {
            // HD: only Esc (KEY_DOWN with the key 1) interrupts; while not interrupted every poll is followed by
            // process1WindowsMessage.
            const int32_t key = w.eventKey ? w.eventKey() : 0;
            if (msg == kMessageKeyDown && key == kKeyEscape) interrupted = true;
            if (!interrupted && w.processMessage) w.processMessage();
            continue;
        }
        if (msg != kMessageNone) {
            if (msg == kMessageKeyDown || msg == kMessageLeftButtonDown || msg == kMessageRightButtonDown ||
                msg == kMessageWidget)
                interrupted = true;
            else if (w.processMessage)
                w.processMessage();
        }
    }
    w.interrupted = interrupted;
    if (hd) g.map.map.body.tileVision = vision;
    a.messageBypass = 0;
    own.replaying = false;
    a.completeDrawEnabled = 1;
    if (SetPlayer(w, savedPlayer) != 0) return kNotReproduced;
    if (currHero != -1 && SetHeroContext(c, currHero, 0, false, true) != 0) return Fail(w, "setHeroContext");
    if (currTown != -1 && SetTownContext(c, currTown, false, true) != 0) return Fail(w, "setTownContext");
    w.walkSpeed = savedWalkSpeed;
    a.blackoutComputer = savedSuppress;
    Screen(w);
    return 0;
}

bool ReplayAvailable(const map::NewMapGame& g, int32_t localPlayer) {
    const size_t count = RecordCount(g);
    for (size_t i = 0; i < count; ++i)
        if (int8_t(RecordPlayer(g, i)) != localPlayer) return true;
    return false;
}

}  // namespace h3::adv
