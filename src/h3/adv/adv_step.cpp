#include "h3/adv/adv_step.h"

#include <vector>

#include "h3/adv/adv_ids.h"
#include "h3/adv/ai_move.h"
#include "h3/adv/new_week.h"
#include "h3/adv/pathfinder.h"
#include "h3/adv/terrain_cost.h"
#include "h3/game/hero_level.h"
#include "h3/mod/options.h"

namespace h3::adv {

namespace {

using game::HeroState;
using map::kNotReproduced;

using content::ObjectType;
using content::Raw;
constexpr uint32_t kBoatFlag = hero_flag::kInBoat;
constexpr uint16_t kEntrance = cell_flag::kTrigger, kBlocked = cell_flag::kBlocked;
constexpr uint16_t kMonsterVision = 0x100;  // the vision word's bit 8: a monster's zone of control
constexpr int32_t kAngelWings = Raw(content::ArtifactId::AngelWings);
constexpr int32_t kBootsOfLevitation = Raw(content::ArtifactId::BootsOfLevitation);
constexpr int32_t kNomad = Raw(content::CreatureId::Nomad), kWater = kTerrainWater;
constexpr int32_t kAnchorPoint = Raw(ObjectType::AnchorPoint), kBoat = Raw(ObjectType::Boat),
                  kEvent = Raw(ObjectType::Event), kGarrison = Raw(ObjectType::Garrison), kHero = Raw(ObjectType::Hero),
                  kShipwreck = Raw(ObjectType::Shipwreck), kSanctuary = Raw(ObjectType::Sanctuary),
                  kTown = Raw(ObjectType::Town), kBorderGate = Raw(ObjectType::BorderGate);
constexpr uint32_t kEventForComputer = 0x40000;  // a map event's data bit 18: computer players trigger it too
constexpr int32_t kViewCentreX = 9, kViewCentreY = 8;  // the adventure view's centre cell from the radar origin

int32_t Sx10(int32_t v) { return int32_t(uint32_t(v) << 22) >> 22; }

struct Step {
    AdvStepWorld& w;
    HeroContextWorld& c;
    map::NewMapGame& g;
    AdvContext& a;
    const game::HeroTables& t;
    bool bad = false;

    int Fail() {
        bad = true;
        return kNotReproduced;
    }

    // advManager::getCell(point): cell 0 for a point type_point::isValid refuses.
    map::MapCell* Cell(int32_t x, int32_t y, int32_t z) {
        map::MapBody& b = g.map.map.body;
        size_t i = 0;
        if (x >= 0 && x < c.sw->mapWidth && y >= 0 && y < c.sw->mapHeight && z >= 0 && z <= b.underground)
            i = size_t((int64_t(z) * b.size + y) * b.size + x);
        if (i >= b.cells.size()) {
            bad = true;
            return nullptr;
        }
        return &b.cells[i];
    }
    map::MapCell* Cell(uint32_t p) { return Cell(PointX(p), PointY(p), PointZ(p)); }
    // NewfullMap::cell(x, y, z): by the map's own size, without a check.
    map::MapCell* RawCell(int32_t x, int32_t y, int32_t z) {
        map::MapBody& b = g.map.map.body;
        const int64_t i = (int64_t(z) * b.size + y) * b.size + x;
        if (i < 0 || i >= int64_t(b.cells.size())) {
            bad = true;
            return nullptr;
        }
        return &b.cells[size_t(i)];
    }
    const game::ObjectTypeTraits* Traits(int32_t type) {
        if (type < 0 || size_t(type) >= c.sw->types->size()) {
            bad = true;
            return nullptr;
        }
        return &(*c.sw->types)[size_t(type)];
    }
    HeroState* HeroAt(int32_t id) {
        if (id < 0 || size_t(id) >= g.heroes.size()) {
            bad = true;
            return nullptr;
        }
        return &g.heroes[size_t(id)];
    }

    bool Wears(const HeroState& h, int32_t artifact) const { return game::WearsArtifact(h, artifact, t); }
    // hero::isFlying(0): not in a boat, and flying (the spell or Angel Wings).
    bool Flying(const HeroState& h) const { return !(h.flags & kBoatFlag) && (h.flyPower != -1 || Wears(h, kAngelWings)); }
    // hero::canWalkOnWater(0): not in a boat, and walking on water (the spell or the Boots of Levitation).
    bool WalksOnWater(const HeroState& h) const {
        return !(h.flags & kBoatFlag) && (h.waterwalkPower != -1 || Wears(h, kBootsOfLevitation));
    }
    // hero::canLand: the hero's cell is land for a hero out of a boat (water in one), may be dug (0x40), and holds no
    // entrance that blocks landing.
    bool CanLand(const HeroState& h) {
        const map::MapCell* cell = Cell(h.x, h.y, h.z);
        if (!cell) return false;
        if ((cell->terrain == kWater) == !(h.flags & kBoatFlag)) return false;
        if (!(cell->flags & cell_flag::kPassable)) return false;
        if (cell->flags & kEntrance) {
            const game::ObjectTypeTraits* tr = Traits(cell->objectType);
            if (!tr) return false;
            if (tr->cannotEnter) return false;
        }
        return true;
    }
    // hero::isFlying(1): flying and not able to land here.
    bool FlyingOver(const HeroState& h) { return Flying(h) && !CanLand(h); }
    bool AtTarget(const HeroState& h, uint32_t p) const {
        return Sx10(h.destX) == PointX(p) && Sx10(h.destY) == PointY(p) && int32_t(uint32_t(h.destZ) << 28) >> 28 == PointZ(p);
    }

    int32_t NomadsOf(const HeroState& h) const {
        int32_t n = 0;
        for (int k = 0; k < game::kArmySlotCount; ++k)
            if (h.armyTypes[k] == kNomad) n = int32_t(uint32_t(n) + uint32_t(h.armyCounts[k]));
        return n;
    }
    std::vector<HeroUnder> Under() const {
        std::vector<HeroUnder> under(g.heroes.size());
        for (size_t i = 0; i < under.size(); ++i)
            under[i] = {g.heroes[i].isVisible, g.heroes[i].objectTypeUnder, g.heroes[i].objectBelowFlag};
        return under;
    }

    // getTerrainCost(hero, start, direction, moveLeft).
    std::optional<int32_t> TerrainCost(const HeroState& h, int32_t direction, int32_t moveLeft) {
        const Direction d = kDirections[size_t(direction)];
        map::MapCell* from = Cell(h.x, h.y, h.z);
        map::MapCell* to = Cell(h.x + d.dx, h.y + d.dy, h.z);
        if (!from || !to) return std::nullopt;
        int32_t fly = h.flyPower, water = h.waterwalkPower;
        if (Wears(h, kAngelWings)) fly = 3;
        if (Wears(h, kBootsOfLevitation)) water = 3;
        if (h.flags & kBoatFlag) fly = water = -1;
        int32_t native = -1;
        if (NativeTerrain(h, *c.sw, native) != 0) return std::nullopt;
        return CalcTerrainCost(*from, uint32_t(direction), moveLeft, h.secSkill[0], to->road, fly, water, native,
                               uint8_t(NomadsOf(h) > 0), g.map.map.objects, Under(), t.constants);
    }
    // minimumTerrainCost(cell, pointsLeft, pathfinding, flying, waterWalking, hasNomad).
    std::optional<int32_t> MinimumCost(const map::MapCell& cell, int32_t left, const HeroState& h) {
        const bool boat = (h.flags & kBoatFlag) != 0;
        // SoD_SP's MovementBugs: the Angel Wings' expert flying (LoHook 0x480158).
        const int32_t fly = !boat && mod::AngelWingsFlyNext() && Wears(h, kAngelWings) ? 3 : h.flyPower;
        if (fly != h.flyPower) mod::NoteChange("MovementBugs: Angel Wings");
        return CalcTerrainCost(cell, 0, left, h.secSkill[0], cell.road, boat ? -1 : fly,
                               boat ? -1 : h.waterwalkPower, int8_t(cell.terrain), uint8_t(NomadsOf(h) > 0),
                               g.map.map.objects, Under(), t.constants);
    }

    std::optional<bool> ValidMove(const HeroState& h, int32_t direction, bool normalMoveOnly) {
        const Direction d = kDirections[size_t(direction)];
        const int32_t sx = h.x, sy = h.y, dx = sx + d.dx, dy = sy + d.dy;
        if (dx < 0 || dx >= c.sw->mapWidth || dy < 0 || dy >= c.sw->mapWidth) return false;  // y against the width
        const bool boat = (h.flags & kBoatFlag) != 0;
        if (Flying(h) && !normalMoveOnly) return true;
        const map::MapCell* dest = RawCell(dx, dy, h.z);
        const map::MapCell* src = RawCell(sx, sy, h.z);
        if (!dest || !src) return std::nullopt;
        if (dest->flags & kBlocked) return false;
        const bool walks = WalksOnWater(h) && !normalMoveOnly;
        if (dest->terrain == kWater) {
            if (!boat && !walks && !(dest->objectType == kBoat && (dest->flags & kEntrance))) {
                if (dest->objectType != kShipwreck || !(dest->flags & kEntrance)) return false;
            }
            if (src->terrain == kWater && d.dx && d.dy && (boat || !walks)) {
                const map::MapCell* a1 = RawCell(sx + d.dx, sy, h.z);
                const map::MapCell* a2 = RawCell(sx, sy + d.dy, h.z);
                if (!a1 || !a2) return std::nullopt;
                if (a1->terrain != kWater || a2->terrain != kWater) return false;
            }
        } else {
            if (boat && dest->objectType != kAnchorPoint) return false;
            if (boat && dest->objectType == kAnchorPoint) return true;
        }
        const uint32_t bit = 1u << direction;
        auto blockedFromNorth = [&](const map::MapCell& cell) -> std::optional<bool> {
            const std::optional<bool> trig = CellIsTrigger(g, cell);
            if (!trig) return std::nullopt;
            if (!*trig) return false;
            const std::optional<int32_t> obj = CellMapObject(g, cell);
            if (!obj) return std::nullopt;
            const game::ObjectTypeTraits* tr = Traits(*obj);
            if (!tr) return std::nullopt;
            return tr->exitTop == 0;
        };
        if (bit & kUpDirections) {
            const std::optional<bool> b = blockedFromNorth(*src);
            if (!b) return std::nullopt;
            if (*b) return false;
        }
        if (bit & kDownDirections) {
            const std::optional<bool> b = blockedFromNorth(*dest);
            if (!b) return std::nullopt;
            if (*b) return false;
        }
        if (dest->objectType == kHero) {
            const std::optional<int32_t> obj = CellMapObject(g, *dest);
            if (!obj) return std::nullopt;
            if (*obj == kSanctuary) {
                const HeroState* other = HeroAt(int32_t(dest->setup));
                if (!other) return std::nullopt;
                if (other->owner != h.owner) return false;
            }
        }
        return true;
    }

    std::optional<bool> ValidMoveWithEvent(const HeroState& h, int32_t direction) {
        const Direction d = kDirections[size_t(direction)];
        const int32_t dx = h.x + d.dx, dy = h.y + d.dy;
        if (dx < 0 || dx > c.sw->mapWidth - 1 || dy < 0 || dy > c.sw->mapHeight - 1) return false;
        const map::MapCell* dest = RawCell(dx, dy, h.z);
        if (!dest) return std::nullopt;
        if (dest->objectType != kHero) return ValidMove(h, direction, false);
        if (h.flags & kBoatFlag) {
            const HeroState* other = HeroAt(int32_t(dest->setup));
            if (!other) return std::nullopt;  // -1 reads through NULL
            return (other->flags & kBoatFlag) != 0;
        }
        return true;
    }

    // stopCursor(1) as moveHero inlines it (the stand sequence and the walk sample: the screen).
    void StopCursor() {
        a.cursorFrameCount = 0;
        a.cursorTurning = 0;
    }

    // The records of the boats and heroes.
    void RecordHideHero(const HeroState& h) {
        map::PlayRecord r;
        r.kind = map::PlayRecord::kHideHero;
        r.player = uint8_t(w.own->localPlayer);
        r.target = h.id;
        r.owner = uint8_t(h.owner);
        r.oldOwner = h.owner;
        r.garrison = 0;
        g.playRecords.push_back(r);
    }
    void RecordShowHero(const HeroState& h, uint32_t point, uint8_t reset) {
        map::PlayRecord r;
        r.kind = map::PlayRecord::kShowHero;
        r.show.currentPlayer = uint8_t(w.own->localPlayer);
        r.show.hero = h.id;
        r.show.player = uint8_t(h.owner);
        r.show.oldOwner = h.owner;
        r.show.position = point;
        r.show.oldPosition = MakePoint(h.x, h.y, h.z);
        r.show.unk18 = reset;
        r.show.inBoat = uint8_t((h.flags >> hero_flag::kInBoatShift) & 1);
        g.playRecords.push_back(r);
    }
    void RecordBoat(map::PlayRecord::Kind kind, int32_t index, uint8_t occupied, int32_t hero, uint32_t point) {
        const map::Boat& b = g.map.map.objects.boats[size_t(index)];
        map::PlayRecord r;
        r.kind = kind;
        r.player = uint8_t(w.own->localPlayer);
        r.boat.boat = index;
        r.boat.occupied = occupied;
        r.boat.previousOccupied = b.unknown24;
        r.boat.occupyingHero = hero;
        r.boat.previousHero = b.hero;
        r.boat.location = point;
        r.boat.previousLocation = MakePoint(int16_t(b.x), int16_t(b.y), int16_t(b.z));
        g.playRecords.push_back(r);
    }

    // endMoveHero(hero, returnCell, isRemoteMove, origX, origY, standEnd, &foughtBattle).
    map::MapCell* EndMove(HeroState& h, map::MapCell* returnCell, int32_t origX, int32_t origY, bool standEnd,
                          int32_t& fought, bool isRemoteMove = false) {
        // advManager::updateRadar GOG 0x413790 (1, 1, 0, 0, 0): the host's screen.
        if (w.radarUpdated) w.radarUpdated();
        // A remote move (a network peer's, replayed) meets no adjacent monster and keeps its cell.
        if (isRemoteMove || (origX == h.x && origY == h.y)) return returnCell;
        if ((h.flags & kBoatFlag) && returnCell && returnCell->objectType == kAnchorPoint) return returnCell;
        const map::MapBody& b = g.map.map.body;
        const int64_t vi = (int64_t(c.sw->mapHeight) * h.z + h.y) * c.sw->mapWidth + h.x;
        if (vi < 0 || size_t(vi) * 2 + 1 >= b.tileVision.size()) {
            bad = true;
            return nullptr;
        }
        const uint16_t extra = uint16_t(b.tileVision[size_t(vi) * 2] | b.tileVision[size_t(vi) * 2 + 1] << 8);
        if (!(extra & kMonsterVision) || (returnCell && returnCell->objectType == kBoat)) return returnCell;
        if (!Flying(h) || standEnd || AtTarget(h, MakePoint(h.x, h.y, h.z))) {
            // checkAdjacentMon.
            uint32_t monster = 0x3cff00ffu;  // (0xff, 0xff, 0xff) as the original packs it
            if (FindAdjacentMonster(*c.sw, MakePoint(h.x, h.y, h.z), monster, monster)) {
                StopCursor();
                h.destY = -1;
                h.destX = -1;
                // completeDraw(0) and updateScreen(0, 0): the host's screen.
                if (c.completeDraw) c.completeDraw();
                map::MapCell* cell = Cell(monster);
                if (!cell) return nullptr;
                const bool interactive = IsLocalHuman(c.currentPlayer) && !w.goSolo;
                // doEventWanderingMonster GOG 0x4a79c0: the monster drawn facing the hero (m_movingObject*: its
                // object, its creature, hero x < monster x), completeDraw(0) and updateScreen(0, 0), then
                // doWanderingMonsterResult (the visit), the moving object cleared.
                a.movingObjectIndex = cell->drawnObject == 0xFFFF ? -1 : int32_t(int16_t(cell->drawnObject));
                a.movingObjectSequence = cell->objectSubtype;
                a.movingObjectFrame = h.x < int32_t(PointX(monster)) ? 1 : 0;
                if (c.completeDraw) c.completeDraw();
                const int result = w.wanderingMonster ? w.wanderingMonster(cell, h.id, monster, interactive) : -1;
                a.movingObjectIndex = -1;
                a.movingObjectSequence = -1;
                if (result != 0) {
                    bad = true;
                    return nullptr;
                }
                fought = 1;
            }
        }
        if (h.owner != w.own->localPlayer) returnCell = nullptr;
        return returnCell;
    }
    bool IsLocalHuman(int32_t p) const {
        return p >= 0 && p < map::kPlayerCount && g.players[size_t(p)].human && c.isLocal[size_t(p)];
    }

    // handleStopOnTrigger(hero, cell, isRemoteMove, standEnd, &foughtBattle, cost, nextMinCost).
    map::MapCell* StopOnTrigger(HeroState& h, map::MapCell* dest, bool standEnd, int32_t& fought, int32_t cost,
                                int32_t nextMin) {
        StopCursor();
        if (a.completeDrawEnabled) a.radarOrigin = MakePoint(h.x - 9, h.y - 8, h.z);
        h.destX = h.destY = -1;
        // advManager::completeDraw GOG 0x40f3f0 (0) and updateScreen(0, 0): the host's screen.
        if (c.completeDraw) c.completeDraw();
        h.movement -= cost;
        if (h.movement < nextMin) {
            h.movement = 0;
            standEnd = true;
        }
        return EndMove(h, dest, h.x, h.y, standEnd, fought);
    }
};

}  // namespace

std::optional<bool> ValidMove(const AdvStepWorld& w, const HeroState& h, int32_t direction, bool normalMoveOnly) {
    AdvStepWorld& mw = const_cast<AdvStepWorld&>(w);
    Step s{mw, *mw.context, *mw.context->game, *mw.context->adv, *mw.own->tables};
    const std::optional<bool> v = s.ValidMove(h, direction, normalMoveOnly);
    if (s.bad) return std::nullopt;
    return v;
}

std::optional<bool> GetMoveShowIt(HeroContextWorld& w, const HeroState& h, int32_t direction) {
    if (direction < 0 || direction >= int32_t(kDirections.size())) return std::nullopt;  // g_normalDirTable[direction]
    const Direction d = kDirections[size_t(direction)];
    const int32_t p = w.currentPlayer;
    // Inlined here: playerData::isLocalHuman GOG 0x4bad80.
    const bool localHuman =
        p >= 0 && p < map::kPlayerCount && w.game->players[size_t(p)].human && w.isLocal[size_t(p)];
    if (!localHuman && w.adv->blackoutComputer) return false;
    std::optional<bool> seen = SeenAround(w, h.x, h.y, h.z);
    if (!seen || *seen) return seen;
    return SeenAround(w, h.x + d.dx, h.y + d.dy, h.z);
}

void TurnTo(HeroContextWorld& w, int32_t direction) {
    w.adv->cursorDirection = direction;
    StopCursor(w, false);
}

void AnimateMove(HeroContextWorld& w, HeroState& h, int32_t direction, int32_t xInc, int32_t yInc,
                 const std::function<void(int32_t direction, int32_t dx, int32_t dy)>& frames) {
    AdvContext& a = *w.adv;
    // m_scrollX, m_scrollY 0, startCursor's walk sequence (m_cursorSequence): the screen.
    a.cursorDirection = direction;  // startCursor
    a.heroMoving = 1;
    h.x = int16_t(h.x + xInc);
    h.y = int16_t(h.y + yInc);
    if (a.completeDrawEnabled) {
        a.radarOrigin = MakePoint(h.x - 9, h.y - 8, h.z);
        a.forceCompleteDraw = 1;
        // The frames (the view scrolled towards the hero's new cell at g_config.walkSpeed, completeDraw,
        // updateScreen, GameTime::delayTil): the host's screen.
        if (frames) frames(direction, xInc, yInc);
    }
    a.heroMoving = 0;  // g_unnamed6968e8 := 0: not modelled (a screen flag)
}

int AdvMoveHero(AdvStepWorld& w, int32_t direction, bool standEnd, uint32_t& triggerPoint, int32_t& noMove,
                bool computerMove, int32_t& foughtBattle, bool isRemoteMove, map::MapCell*& eventCell) {
    eventCell = nullptr;
    // A network peer's move (isRemoteMove) with g_remoteOn: its boarding's restoreCell, the radar of the team and the
    // early return of another player's hero are network play's (not modelled: refused).
    if ((isRemoteMove && w.remoteOn) || direction < 0 || direction > 7) return kNotReproduced;
    HeroContextWorld& c = *w.context;
    map::NewMapGame& g = *c.game;
    AdvContext& a = *c.adv;
    Step s{w, c, g, a, *w.own->tables};
    a.heroMoveTriggeredEvent = 0;
    foughtBattle = 0;
    noMove = 0;
    if (c.currentPlayer < 0 || c.currentPlayer >= map::kPlayerCount) return kNotReproduced;
    HeroState* hp = s.HeroAt(g.players[size_t(c.currentPlayer)].currentHero);
    if (!hp) return kNotReproduced;
    HeroState& h = *hp;
    const int32_t origX = h.x, origY = h.y;
    const Direction d = kDirections[size_t(direction)];
    triggerPoint = MakePoint(h.x + d.dx, h.y + d.dy, h.z);
    {
        const std::optional<bool> show = GetMoveShowIt(c, h, direction);
        if (!show) return kNotReproduced;
        a.completeDrawEnabled = *show ? 1 : 0;
        // Inlined here: CNetMsgHandler::isInPopup (m_netMsgHandler +0x38, its +4 byte; GOG 0x48072b).
        if (a.netHandlerInPopup) a.completeDrawEnabled = 0;
    }
    map::MapCell* dest = s.Cell(triggerPoint);
    if (!dest || !s.Cell(h.x, h.y, h.z)) return kNotReproduced;
    const std::optional<int32_t> cost = s.TerrainCost(h, direction, h.movement);
    if (!cost) return kNotReproduced;
    const std::optional<int32_t> nextMin = s.MinimumCost(*dest, h.movement - *cost, h);
    if (!nextMin) return kNotReproduced;
    auto end = [&](map::MapCell* r, int32_t ox, int32_t oy, bool se, bool remote = false) {
        eventCell = s.EndMove(h, r, ox, oy, se, foughtBattle, remote);
        return s.bad ? kNotReproduced : 0;
    };
    if (!isRemoteMove && h.movement < *cost) {
        noMove = 1;
        h.movement = 0;
        s.StopCursor();
        return end(nullptr, origX, origY, standEnd);
    }
    if (MobilizeCurrHero(c, 0, false, true) != 0) return kNotReproduced;
    if (a.completeDrawEnabled) a.drawCursor = 1;
    if (a.cursorDirection != direction) TurnTo(c, direction);
    h.unk47 = uint8_t(direction);
    bool becameBoat = false;
    if ((h.flags & kBoatFlag) && dest->objectType == kAnchorPoint) {  // the boat stays behind
        std::vector<map::Boat>& boats = g.map.map.objects.boats;
        int32_t index = -1;
        for (size_t i = 0; i < boats.size() && index < 0; ++i)
            if (boats[i].active && boats[i].hero == h.id && boats[i].unknown24 == 1) index = int32_t(i);
        if (index < 0) return kNotReproduced;  // getHeroBoat: NULL
        s.RecordHideHero(h);
        s.RecordBoat(map::PlayRecord::kShowBoat, index, 0, boats[size_t(index)].hero, MakePoint(h.x, h.y, h.z));
        s.RecordShowHero(h, triggerPoint, 0);
        map::Boat& b = boats[size_t(index)];
        b.x = uint16_t(h.x);
        b.y = uint16_t(h.y);
        b.z = uint16_t(h.z);
        if (!map::ObscureCell(b, kBoat, b.index, g.map.map.body)) return kNotReproduced;
        b.unknown24 = 0;
        b.unknown1b = h.unk47;
        a.drawCursor = 0;
        becameBoat = true;
        s.StopCursor();
    }
    // The route's arrow at the step cleared (*advManager::getRouteArrayPtr GOG 0x41b010 (next) = 0 with m_showRoute):
    // the host's route (ui::advmap::RouteArrayPtr).
    if (a.routeShown && w.routeStepped) w.routeStepped(triggerPoint);
    if ((!s.Flying(h) || s.AtTarget(h, triggerPoint)) && (dest->flags & kEntrance)) {
        const std::optional<bool> valid = s.ValidMoveWithEvent(h, direction);
        if (!valid) return kNotReproduced;
        if (*valid) {
            switch (dest->objectType) {
            case kBoat: {
                if (h.flags & kBoatFlag) return end(nullptr, origX, origY, standEnd, isRemoteMove);
                const int32_t index = int32_t(dest->setup);
                if (index < 0 || size_t(index) >= g.map.map.objects.boats.size()) return kNotReproduced;
                s.RecordHideHero(h);
                s.RecordBoat(map::PlayRecord::kHideBoat, index, 1, h.id, 0);
                s.RecordShowHero(h, triggerPoint, 1);
                becameBoat = true;
                s.StopCursor();
                a.drawCursor = 0;  // fizzleCenter(0): the screen
                break;
            }
            case kHero:
                if (h.flags & kBoatFlag) {
                    const HeroState* other = s.HeroAt(int32_t(dest->setup));
                    if (!other) return kNotReproduced;
                    if (!(other->flags & kBoatFlag)) return end(nullptr, origX, origY, standEnd, isRemoteMove);
                }
                if (!s.FlyingOver(h)) {
                    if (s.bad) return kNotReproduced;
                    eventCell = s.StopOnTrigger(h, dest, standEnd, foughtBattle, *cost, *nextMin);
                    return s.bad ? kNotReproduced : 0;
                }
                break;
            case kTown: {
                const int32_t ti = int32_t(dest->setup);
                if (ti < 0 || size_t(ti) >= g.towns.size()) return kNotReproduced;
                const game::TownState& t = g.towns[size_t(ti)];
                const int32_t local = w.own->localPlayer;
                const map::MapHeader& hd = g.map.header;
                const bool sameTeam = t.owner >= 0 && local >= 0 && local < map::kPlayerCount &&
                                      hd.U8(0x0d + size_t(t.owner)) == hd.U8(0x0d + size_t(local));
                const std::optional<bool> garrison = TownHasGarrison(t, g.heroes);
                if (!garrison) return kNotReproduced;
                if (!sameTeam && *garrison) {
                    eventCell = s.StopOnTrigger(h, dest, standEnd, foughtBattle, *cost, *nextMin);
                    return s.bad ? kNotReproduced : 0;
                }
                break;
            }
            case kBorderGate: {
                // borderTentVisitFlags[subtype] unchecked: a colour past 7 (hacked maps) reads the next fields.
                const int32_t colour = dest->objectSubtype;
                std::optional<uint8_t> visited;
                if (colour >= 0 && colour < game::kPlayerCount) visited = c.sw->keymasters[size_t(colour)];
                else if (colour >= game::kPlayerCount && c.sw->visits) visited = KeymasterByte(*c.sw->visits, colour);
                if (!visited) return kNotReproduced;
                if (!(*visited & c.sw->playerBit)) {
                    eventCell = s.StopOnTrigger(h, dest, standEnd, foughtBattle, *cost, *nextMin);
                    return s.bad ? kNotReproduced : 0;
                }
                break;
            }
            default: {
                const game::ObjectTypeTraits* tr = s.Traits(dest->objectType);
                if (!tr) return kNotReproduced;
                if (tr->cannotEnter && !s.FlyingOver(h)) {
                    if (s.bad) return kNotReproduced;
                    eventCell = s.StopOnTrigger(h, dest, standEnd, foughtBattle, *cost, *nextMin);
                    return s.bad ? kNotReproduced : 0;
                }
                break;
            }
            }
        }
    }
    if (!isRemoteMove) {
        const std::optional<bool> valid = s.ValidMove(h, direction, false);
        if (!valid) return kNotReproduced;
        if (!*valid) {
            if (computerMove) h.movement = 0;
            return end(nullptr, origX, origY, standEnd);
        }
    }
    // The remote move's hero off its cell again unless g_followPlayerMode [0x682a38] (GOG 0x481152..0x481166).
    if (isRemoteMove && !w.followPlayerMode && RestoreCell(h, *c.sw) != 0) return kNotReproduced;
    if (!becameBoat) {  // game::recordMove
        map::PlayRecord r;
        r.kind = map::PlayRecord::kMove;
        r.player = uint8_t(w.own->localPlayer);
        r.move.hero = h.id;
        r.move.source = MakePoint(h.x, h.y, h.z);
        r.move.restoreFacing = h.unk47;
        r.move.direction = uint8_t(direction);
        r.move.destination = triggerPoint;
        g.playRecords.push_back(r);
    }
    {
        const std::optional<int32_t> radius = game::ScoutingRadius(h, *w.own->tables, *w.levels);
        if (!radius) return kNotReproduced;
        map::TownWorld tw = PlayTownWorld(g, *w.own);
        if (!map::SetVisibility(h.x + d.dx, h.y + d.dy, h.z, h.owner, *radius, isRemoteMove, tw)) return kNotReproduced;
    }
    a.forceCompleteDraw = 1;
    // The hero one cell on (it is off its cell while mobile), the view follows when drawn.
    AnimateMove(c, h, direction, d.dx, d.dy, w.animateMove);
    h.movement -= *cost;
    if (h.movement < *nextMin) {
        h.movement = 0;
        standEnd = true;
    }
    bool hasEvent = false;  // NewmapCell::hasTriggerableEvent (not for a remote move)
    if (!isRemoteMove && dest->objectType == kEvent) {
        const uint32_t players = (dest->setup >> 10) & 0xff;
        const bool localHuman = s.IsLocalHuman(c.currentPlayer);
        hasEvent = (localHuman && (players & c.sw->playerBit)) ||
                   (!localHuman && (dest->setup & kEventForComputer) && (players & c.sw->playerBit));
    }
    if (!computerMove && hasEvent) standEnd = true;
    if (standEnd) a.cursorFrameCount = 0;  // stopCursor(standEnd)
    a.cursorTurning = 0;
    {
        const map::MapCell* centre =
            s.Cell(PointX(a.radarOrigin) + kViewCentreX, PointY(a.radarOrigin) + kViewCentreY, PointZ(a.radarOrigin));
        if (!centre) return kNotReproduced;
        const int32_t ground = int8_t(centre->terrain);
        if (ground != a.lastTerrain) a.lastTerrain = ground;  // the ambient music and the walk sample: the screen
    }
    if (w.environmentOrigin)  // setEnvironmentOrigin(getMapCenter(), 0)
        w.environmentOrigin(MakePoint(PointX(a.radarOrigin) + kViewCentreX, PointY(a.radarOrigin) + kViewCentreY,
                                     PointZ(a.radarOrigin)), 0);
    map::MapCell* returnCell = nullptr;
    map::MapCell* cell = s.Cell(triggerPoint);
    if (!cell) return kNotReproduced;
    if ((cell->flags & kEntrance) || ((h.flags & kBoatFlag) && cell->objectType == kAnchorPoint)) {
        const game::ObjectTypeTraits* tr = s.Traits(cell->objectType);
        if (!tr) return kNotReproduced;
        if ((!s.Flying(h) || s.AtTarget(h, triggerPoint)) &&
            (!tr->cannotEnter || !s.FlyingOver(h) || cell->objectType == kBoat))
            returnCell = cell;
        if (s.bad) return kNotReproduced;
        const bool human = g.players[size_t(c.currentPlayer)].human != 0;
        using T = ObjectType;
        switch (content::FromRaw<T>(cell->objectType)) {
        case T::Garrison: {
            if (s.AtTarget(h, triggerPoint) || !human) break;
            const int32_t gi = int32_t(cell->setup);
            if (gi < 0 || size_t(gi) >= g.map.map.objects.garrisons.size()) return kNotReproduced;
            const int32_t owner = int8_t(g.map.map.objects.garrisons[size_t(gi)].owner);
            const int32_t local = w.own->localPlayer;
            const map::MapHeader& hd = g.map.header;
            if (local >= 0 && owner >= 0 && local < map::kPlayerCount && owner < map::kPlayerCount &&
                hd.U8(0x0d + size_t(local)) == hd.U8(0x0d + size_t(owner)))
                returnCell = nullptr;
            break;
        }
        case T::BorderGate:
            if (!s.AtTarget(h, triggerPoint) && human) returnCell = nullptr;
            break;
        case T::Cactus: case T::Crater: case T::DeadVegetation: case T::Flowers: case T::Hole: case T::Lake:
        case T::LavaLake: case T::Mandrake: case T::Mound: case T::Mountain: case T::Outcropping: case T::Rock:
        case T::SandDune: case T::Shrub: case T::Stump: case T::Trees: case T::Volcano:
            returnCell = nullptr;  // the decorations
            break;
        default:
            break;
        }
    }
    eventCell = s.EndMove(h, returnCell, origX, origY, standEnd, foughtBattle, isRemoteMove);
    if (s.bad) return kNotReproduced;
    if (computerMove && w.computerStepped) w.computerStepped(h.id);
    if (hasEvent) {
        a.heroMoveTriggeredEvent = 1;
        s.StopCursor();
        if (!w.mapEvent || w.mapEvent(h.id, dest, triggerPoint, !computerMove) != 0) return kNotReproduced;
    }
    return 0;
}

}  // namespace h3::adv
