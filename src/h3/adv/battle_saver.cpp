#include "h3/adv/battle_saver.h"

#include "h3/adv/adv_ids.h"
#include "h3/adv/pathfinder.h"
#include "h3/game/victory.h"

namespace h3::adv {
namespace {

constexpr int32_t kEventObject = 0x1a, kGarrisonObject = 0x21;
constexpr uint16_t kGuarded = 0x100;       // the cell's word: a monster stands on it or beside it
constexpr uint16_t kTriggerFlag = 0x1000;  // NewmapCell +0x0c bit 12
constexpr uint32_t kBoxIndexMask = 0x3ff;  // ExtraInfoUnion: an event's record

bool HasTroops(const map::Army& a) {
    for (int32_t type : a.types)
        if (type != -1) return true;  // armyGroup::getNumArmies 0x44aa70
    return false;
}

// advManager::getCell 0x4086d0 (an invalid point: cell 0).
const map::MapCell* CellAt(const BattleSaverWorld& w, int32_t x, int32_t y, int32_t z) {
    const map::MapBody& b = w.game->map.map.body;
    const int64_t at = AdvCellIndex(MakePoint(x, y, z), w.mapWidth, w.mapHeight, b.size);
    return at < 0 || at >= int64_t(b.cells.size()) ? nullptr : &b.cells[size_t(at)];
}

// getMapExtra 0x4f8040, bit 8.
bool Guarded(const BattleSaverWorld& w, int32_t x, int32_t y, int32_t z) {
    const std::vector<uint8_t>& vision = w.game->map.map.body.tileVision;
    const int64_t i = (int64_t(w.mapHeight) * z + y) * w.mapWidth + x;
    constexpr size_t kTileBytes = 2;
    constexpr int kByteBits = 8;
    if (i < 0) return false;
    const size_t at = size_t(i) * kTileBytes;
    if (at + 1 >= vision.size()) return false;
    return ((vision[at] | vision[at + 1] << kByteBits) & kGuarded) != 0;
}

bool GuardedEvent(const BattleSaverWorld& w, const map::MapCell& c) {
    const auto& boxes = w.game->map.map.objects.blackBoxes;
    const size_t at = c.setup & kBoxIndexMask;
    return c.objectType == kEventObject && at < boxes.size() && boxes[at].treasure.hasGuards != 0 &&
           HasTroops(boxes[at].treasure.guards);
}

bool HostileGarrison(const BattleSaverWorld& w, const map::MapCell& c) {
    const auto& garrisons = w.game->map.map.objects.garrisons;
    if (c.objectType != kGarrisonObject || size_t(c.setup) >= garrisons.size()) return false;
    const map::Garrison& g = garrisons[size_t(c.setup)];
    const int32_t owner = int8_t(g.owner);
    if (owner == w.localPlayer) return false;
    if (owner != -1 && game::OnSameTeam(*w.game, owner, w.localPlayer)) return false;
    return HasTroops(g.army);
}

game::HeroState* CurrentHero(const BattleSaverWorld& w) {
    if (w.currentPlayer != w.localPlayer || w.currentPlayer < 0 || w.currentPlayer >= map::kPlayerCount) return nullptr;
    const int32_t id = w.game->players[size_t(w.currentPlayer)].currentHero;
    return id < 0 || size_t(id) >= w.game->heroes.size() ? nullptr : &w.game->heroes[size_t(id)];
}

}  // namespace

void BattleSaver::Save(const BattleSaverWorld& w) {
    if (saved) return;
    saved = inMemory = true;
    if (w.saveToMemory) w.saveToMemory();
}

void BattleSaver::WalkStarts(const BattleSaverWorld& w, const std::vector<uint32_t>& way, bool flying) {
    saved = inMemory = false;
    if (way.empty() || !flying) return;
    for (size_t i = 0; i < way.size(); ++i) {
        const int32_t x = PointX(way[i]), y = PointY(way[i]), z = PointZ(way[i]);
        const map::MapCell* cell = CellAt(w, x, y, z);
        if (Guarded(w, x, y, z) || (cell && (GuardedEvent(w, *cell) || (i == 0 && HostileGarrison(w, *cell)))))
            return Save(w);
    }
}

void BattleSaver::Step(const BattleSaverWorld& w, int32_t direction) {
    const game::HeroState* h = CurrentHero(w);
    if (!h || direction < 0 || size_t(direction) >= kDirections.size()) return;
    movement[h->id] = h->movement;
    const int32_t x = h->x + kDirections[size_t(direction)].dx, y = h->y + kDirections[size_t(direction)].dy;
    const map::MapCell* cell = CellAt(w, x, y, h->z);
    if (Guarded(w, x, y, h->z) || (cell && (GuardedEvent(w, *cell) || HostileGarrison(w, *cell)))) Save(w);
}

void BattleSaver::Event(const BattleSaverWorld& w) {
    const game::HeroState* h = CurrentHero(w);
    if (!h) return;
    const map::MapCell* cell = CellAt(w, h->x, h->y, h->z);
    if (!cell || !(cell->flags & kTriggerFlag) || cell->objectType == kGarrisonObject) return;
    saved = false;
    movement[h->id] = h->movement;
}

void BattleSaver::DimensionDoor(const BattleSaverWorld& w, uint32_t target) {
    if (w.currentPlayer != w.localPlayer || !Guarded(w, PointX(target), PointY(target), PointZ(target))) return;
    // Straight to the disk: what an earlier step left in memory stays there, and the battle writes it over this save.
    saved = true;
    if (w.saveToDisk) w.saveToDisk();
}

void BattleSaver::Combat(const BattleSaverWorld& w) {
    game::HeroState* h = CurrentHero(w);
    if (!h) return;
    if (!saved) {
        // HD: the hero has the movement of before the step only while it is saved.
        saved = true;
        const int32_t now = h->movement;
        const auto before = movement.find(h->id);
        h->movement = before == movement.end() ? 0 : before->second;
        if (w.saveToDisk) w.saveToDisk();
        h->movement = now;
    } else if (inMemory) {
        if (w.writeToDisk) w.writeToDisk();
        inMemory = false;
    }
}

}  // namespace h3::adv
