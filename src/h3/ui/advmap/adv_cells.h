#pragma once
// The adventure map view's helpers over the game state (internal to h3/ui/advmap): the cell lookups of advManager
// and NewfullMap, the vision words, the heroes and boats the drawing reads, the flags' owners and the sprite calls
// that count what the original would draw from outside its arrays.
#include <cstdint>
#include <optional>

#include "h3/content/ids.h"
#include "h3/ui/advmap/adv_view.h"

namespace h3::ui::advmap {

constexpr uint16_t kCellBlocked = 0x100;      // NewmapCell +0x0c bit 8
constexpr uint16_t kCellTrigger = 0x1000;     // NewmapCell +0x0c bit 12 (m_isTrigger)
constexpr uint16_t kCellPassable = 0x40;      // bit 6 (m_passable)
constexpr uint16_t kCellBeachBorder = 0x200;  // bit 9 (m_isBeachBorder)
constexpr uint32_t kHeroInBoat = 0x40000;     // hero +0x105 bit 18
constexpr int32_t kObjectBoat = content::Raw(content::ObjectType::Boat);
constexpr int32_t kObjectHero = content::Raw(content::ObjectType::Hero);
constexpr int32_t kObjectTown = content::Raw(content::ObjectType::Town);
// The flagged objects (hasFlag, getFlaggedObjectOwner, the radar's owner colours).
constexpr int32_t kObjectGenerator1 = content::Raw(content::ObjectType::CreatureGenerator1);
constexpr int32_t kObjectGenerator4 = content::Raw(content::ObjectType::CreatureGenerator4);
constexpr int32_t kObjectGarrison = content::Raw(content::ObjectType::Garrison);
constexpr int32_t kObjectLighthouse = content::Raw(content::ObjectType::Lighthouse);
constexpr int32_t kObjectMine = content::Raw(content::ObjectType::Mine);
constexpr int32_t kObjectRandomTown = content::Raw(content::ObjectType::RandomTown);
constexpr int32_t kObjectShipyard = content::Raw(content::ObjectType::Shipyard);

// NewfullMap::cell(x, y, z): the cell (z·size + y)·size + x; null past the cells.
const map::MapCell* CellOf(const AdvMapWorld& w, int x, int y, int z);
// advManager::getCell(point): cell (0, 0, 0) for a point type_point::isValid refuses (x or y outside the map).
const map::MapCell* CellOfPoint(const AdvMapWorld& w, Point p);
// getMapExtra GOG 0x4f79b0 (x, y, z): the cell's vision word ((z·H + y)·W + x with the global map size), unchecked in
// the original. nullopt: past the array (heap the stand does not model).
std::optional<uint16_t> MapExtraAt(const AdvMapWorld& w, int x, int y, int z);
// The drawing's form: a read past the array is counted in v.undefined (the frame is refused) and gives 0.
uint16_t MapExtra(AdvMapView& v, const AdvMapWorld& w, int x, int y, int z);
// Whether the cell is drawn as seen by the local team.
inline bool Seen(AdvMapView& v, const AdvMapWorld& w, int x, int y, int z) {
    return (MapExtra(v, w, x, y, z) & w.visibilityBit) != 0 || w.wholeMap;
}

// game::getHero (null for -1 and past the heroes), getBoat, getHeroBoat(id, occupied).
const game::HeroState* HeroById(const AdvMapWorld& w, int32_t id);
const map::Boat* BoatById(const AdvMapWorld& w, int32_t id);
const map::Boat* HeroBoat(const AdvMapWorld& w, int32_t hero, bool occupied);
// Whether the hero is drawn in a boat: its flag, and with HD.SoD loaded also its boat found (LoHooks 0x40fdea, 0x41027a,
// 0x47f1f4, 0x47f4d2, 0x47f6ab -> HD_SOD 0x01048730, 0x01048790, 0x010487f0: getHeroBoat's NULL makes the flag's test
// fail, the hero is drawn as on land; with HD's dummy boat in force, as HD ships it, there is never a NULL).
bool HeroDrawnInBoat(const AdvMapWorld& w, const game::HeroState& h, const map::Boat*& boat);
Point BoatLocation(const map::Boat& b);
// hero::getStandSequence GOG 0x4d9110 / boat::getStandSequence GOG 0x4d9160 of a facing: 0 north, 1 north-east or
// north-west, 3 south-east or south-west, 4 south, 2 (east) for any other value.
int StandSequence(int facing);
constexpr int kWalkSequence = 5;  // startCursor GOG 0x47f6f0's walking sequence of a facing: the standing one's and 5
// getFlaggedObjectOwner GOG 0x40fd20 of a cell (a hero's cell: the object under the hero); false where the original indexes past
// the lists.
bool FlaggedObjectOwner(const AdvMapWorld& w, const map::MapCell& cell, int& owner);
// advManager::getRouteArrayPtr GOG 0x41b010 (x, y, z): the route array's entry of the cell, (z · H + y) · W + x with the
// global map size. nullptr past the array (the original points past it).
uint16_t* RouteArrayPtr(uint16_t* routeArray, size_t count, int mapWidth, int mapHeight, int x, int y, int z);
// advManager::getRouteArray(x, y, z); 0 without a route array.
int RouteAt(AdvMapView& v, const AdvMapWorld& w, int x, int y, int z);

// NewmapCell::getMapObject / getMapExtraInfo / getTriggerCell.
bool CellMapObject(const AdvMapWorld& w, const map::MapCell& cell, int32_t& type);
bool CellMapExtraInfo(const AdvMapWorld& w, const map::MapCell& cell, uint32_t& extra);
const map::MapCell* TriggerCell(const AdvMapWorld& w, const map::MapCell& cell);

// CSprite::GetNumFrames.
int SpriteFrameCount(const res::Def& d, int seq);
// The CSprite calls of the passes; a frame the sprite does not have counts in v.undefined.
void DrawTileFrame(AdvMapView& v, const AdvMapWorld& w, const res::Def& d, int frame, int sx, int sy, int sw, int sh,
                   int dx, int dy, bool hflip, bool vflip, bool shadow);
void DrawShroudFrame(AdvMapView& v, const AdvMapWorld& w, const res::Def& d, int frame, int sx, int sy, int sw, int sh,
                     int dx, int dy, bool hflip);
void DrawAdvObjFrame(AdvMapView& v, const AdvMapWorld& w, const res::Def& d, int frame, int sx, int sy, int sw, int sh,
                     int dx, int dy, uint16_t flagColor);
void DrawAdvObjShadowFrame(AdvMapView& v, const AdvMapWorld& w, const res::Def& d, int frame, int sx, int sy, int sw,
                           int sh, int dx, int dy);
void DrawHeroFrame(AdvMapView& v, const AdvMapWorld& w, const res::Def& d, int seq, int frame, int sx, int sy, int sw,
                   int sh, int dx, int dy, bool hflip);
void DrawHeroShadowFrame(AdvMapView& v, const AdvMapWorld& w, const res::Def& d, int seq, int frame, int sx, int sy,
                         int sw, int sh, int dx, int dy, bool hflip);
// The same with a possibly missing DEF (counted).
void DrawHeroChecked(AdvMapView& v, const AdvMapWorld& w, const res::Def* d, int seq, int frame, int sx, int sy, int sw,
                     int sh, int dx, int dy, bool hflip);
void DrawHeroShadowChecked(AdvMapView& v, const AdvMapWorld& w, const res::Def* d, int seq, int frame, int sx, int sy,
                           int sw, int sh, int dx, int dy, bool hflip);
// CSprite::DrawHeroAlpha: the 50 % format-3 decoder.
void DrawHeroAlphaChecked(AdvMapView& v, const AdvMapWorld& w, const res::Def* d, int seq, int frame, int sx, int sy,
                          int sw, int sh, int dx, int dy, bool hflip);

}  // namespace h3::ui::advmap
