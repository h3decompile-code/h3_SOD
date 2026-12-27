#include "h3/ui/advmap/adv_cells.h"

#include "h3/mod/hd_sod.h"
#include "h3/ui/sprite.h"

namespace h3::ui::advmap {

namespace {

res::DefBlit Blit(const AdvMapWorld& w, int sx, int sy, int sw, int sh, int dx, int dy) {
    return BlitTo(*w.screen, sx, sy, sw, sh, dx, dy);
}

const res::DefFrame* Frame(AdvMapView& v, const res::Def& d, int seq, int frame) {
    const res::DefFrame* f = SpriteFrame(d, seq, frame);
    if (!f) ++v.undefined;
    return f;
}

}  // namespace

const map::MapCell* CellOf(const AdvMapWorld& w, int x, int y, int z) {
    const map::MapBody& b = w.game->map.map.body;
    const int64_t i = (int64_t(z) * b.size + y) * b.size + x;
    if (i < 0 || size_t(i) >= b.cells.size()) return nullptr;
    return &b.cells[size_t(i)];
}

// advManager::getCell GOG 0x412bd0 (point).
const map::MapCell* CellOfPoint(const AdvMapWorld& w, Point p) {
    // Inlined here: type_point::isValid GOG 0x4b1330 (the x, y test against g_mapWidth, g_mapHeight).
    if (!(p.x >= 0 && p.x < w.mapWidth && p.y >= 0 && p.y < w.mapHeight)) return CellOf(w, 0, 0, 0);
    return CellOf(w, p.x, p.y, p.z);
}

// getMapExtra GOG 0x4f79b0.
std::optional<uint16_t> MapExtraAt(const AdvMapWorld& w, int x, int y, int z) {
    const std::vector<uint8_t>& t = w.game->map.map.body.tileVision;
    const int64_t i = (int64_t(w.mapHeight) * z + y) * w.mapWidth + x;
    if (i < 0 || size_t(i) * 2 + 1 >= t.size()) return std::nullopt;
    return uint16_t(t[size_t(i) * 2] | t[size_t(i) * 2 + 1] << 8);
}

uint16_t MapExtra(AdvMapView& v, const AdvMapWorld& w, int x, int y, int z) {
    const std::optional<uint16_t> e = MapExtraAt(w, x, y, z);
    if (!e) return ++v.undefined, uint16_t(0);
    return *e;
}

const game::HeroState* HeroById(const AdvMapWorld& w, int32_t id) {
    if (id < 0 || size_t(id) >= w.game->heroes.size()) return nullptr;
    return &w.game->heroes[size_t(id)];
}

const map::Boat* BoatById(const AdvMapWorld& w, int32_t id) {
    const std::vector<map::Boat>& boats = w.game->map.map.objects.boats;
    if (id < 0 || size_t(id) >= boats.size()) return nullptr;
    return &boats[size_t(id)];
}

// game::getHeroBoat GOG 0x4ce900.
const map::Boat* HeroBoat(const AdvMapWorld& w, int32_t hero, bool occupied) {
    for (const map::Boat& b : w.game->map.map.objects.boats)
        if (b.active && b.hero == hero && b.unknown24 == (occupied ? 1 : 0)) return &b;
    return mod::HeroBoatOrDummy(nullptr, occupied);  // HD.SoD: its dummy boat instead of NULL
}

bool HeroDrawnInBoat(const AdvMapWorld& w, const game::HeroState& h, const map::Boat*& boat) {
    if (!(h.flags & kHeroInBoat)) return false;
    boat = HeroBoat(w, h.id, true);
    return boat || !mod::Current().hd.loaded;
}

Point BoatLocation(const map::Boat& b) { return Point::Make(int16_t(b.x), int16_t(b.y), int16_t(b.z)); }

int StandSequence(int facing) {
    switch (facing) {
    case 0:
        return 0;
    case 1:
    case 7:
        return 1;
    case 3:
    case 5:
        return 3;
    case 4:
        return 4;
    default:
        return 2;
    }
}

// getFlaggedObjectOwner GOG 0x40fd20.
bool FlaggedObjectOwner(const AdvMapWorld& w, const map::MapCell& cell, int& owner) {
    int32_t type = cell.objectType;
    int32_t extra = int32_t(cell.setup);
    owner = -1;
    if (type == kObjectHero) {
        const game::HeroState* h = HeroById(w, extra);
        if (!h) return false;
        type = h->objectTypeUnder;
        extra = int32_t(h->objectBelowSetup);
    }
    const map::MapObjects& o = w.game->map.map.objects;
    switch (type) {
    case kObjectRandomTown:
    case kObjectTown:
        if (extra < 0 || size_t(extra) >= w.game->towns.size()) return false;
        owner = w.game->towns[size_t(extra)].owner;
        break;
    case kObjectLighthouse:
    case kObjectMine:
        if (extra < 0 || size_t(extra) >= o.mines.size()) return false;
        owner = int8_t(o.mines[size_t(extra)].owner);
        break;
    case kObjectGarrison:
        if (extra < 0 || size_t(extra) >= o.garrisons.size()) return false;
        owner = int8_t(o.garrisons[size_t(extra)].owner);
        break;
    case kObjectGenerator1:
    case kObjectGenerator4:
        if (extra < 0 || size_t(extra) >= o.dwellings.size()) return false;
        owner = int8_t(o.dwellings[size_t(extra)].owner);
        break;
    case kObjectShipyard:
        owner = int8_t(uint8_t(extra));
        break;
    }
    return true;
}

uint16_t* RouteArrayPtr(uint16_t* routeArray, size_t count, int mapWidth, int mapHeight, int x, int y, int z) {
    const int64_t i = (int64_t(z) * mapHeight + y) * mapWidth + x;
    if (!routeArray || i < 0 || size_t(i) >= count) return nullptr;
    return &routeArray[size_t(i)];
}

int RouteAt(AdvMapView& v, const AdvMapWorld& w, int x, int y, int z) {
    if (!v.routeArray) return 0;
    const uint16_t* p = RouteArrayPtr(v.routeArray, v.routeCount, w.mapWidth, w.mapHeight, x, y, z);
    if (!p) return ++v.undefined, 0;
    return *p;
}

bool CellMapObject(const AdvMapWorld& w, const map::MapCell& cell, int32_t& type) {
    if (cell.objectType == kObjectHero) {
        const game::HeroState* h = HeroById(w, int32_t(cell.setup));
        if (!h) return false;
        type = h->isVisible ? h->objectTypeUnder : 0;
        return true;
    }
    if (cell.objectType == kObjectBoat) {
        const map::Boat* b = BoatById(w, int32_t(cell.setup));
        if (!b) return false;
        type = b->obscuring ? b->cellObjectType : 0;
        return true;
    }
    type = cell.objectType;
    return true;
}

bool CellMapExtraInfo(const AdvMapWorld& w, const map::MapCell& cell, uint32_t& extra) {
    if (cell.objectType == kObjectHero) {
        const game::HeroState* h = HeroById(w, int32_t(cell.setup));
        if (!h) return false;
        extra = h->objectBelowSetup;
        return true;
    }
    if (cell.objectType == kObjectBoat) {
        const map::Boat* b = BoatById(w, int32_t(cell.setup));
        if (!b) return false;
        extra = b->cellSetup;
        return true;
    }
    extra = cell.setup;
    return true;
}

// NewmapCell::getTriggerCell GOG 0x4fcaa0: the cell itself when it is a trigger; none for nothing, an anchor point, an
// event or the grail, or a drawn object outside the object list; else the object's trigger cell (CObject::getTrigger:
// findTrigger and the object's level), none when it has no trigger. A template past the list (the original's
// getObjectTypePtr reads past the vector) gives none here.
const map::MapCell* TriggerCell(const AdvMapWorld& w, const map::MapCell& cell) {
    if (cell.flags & kCellTrigger) return &cell;
    const int32_t t = cell.objectType;
    if (t == 0 || t == 3 || t == 26 || t == 36) return nullptr;  // nothing, anchor point (3), event, the grail
    const map::MapObjects& o = w.game->map.map.objects;
    const int16_t index = int16_t(cell.drawnObject);
    if (index < 0 || size_t(index) >= o.objects.size()) return nullptr;
    const map::MapObject& obj = o.objects[size_t(index)];
    const map::ObjectTemplate* type = map::ObjectTypeOf(o, obj);
    if (!type) return nullptr;
    map::ObjectReadContext ctx;
    ctx.mapWidth = w.mapWidth;
    ctx.mapHeight = w.mapHeight;
    int32_t x = -1, y = -1;
    if (!map::FindTrigger(obj, *type, ctx, x, y)) return nullptr;
    const Point p = Point::Make(x, y, obj.z);
    if (p.x < 0) return nullptr;
    return CellOf(w, p.x, p.y, p.z);  // game::getCell: no validity check
}

int SpriteFrameCount(const res::Def& d, int seq) { return SpriteFrames(d, seq); }

const res::Def* AdvMapCycleSprite(const AdvMapSprites& s, av::CycleSprite which) {
    constexpr size_t kWater = size_t(content::Raw(content::Terrain::Water));  // m_groundTileset[8]
    constexpr size_t kLava = size_t(content::Raw(content::Terrain::Lava));    // m_groundTileset[7]
    // The river sets: [1..4] clrrvr, icyrvr, mudrvr, lavrvr (m_riverTileset[1], [3], [4]).
    switch (which) {
    case av::CycleSprite::Ground8: return s.ground.size() > kWater ? s.ground[kWater] : nullptr;
    case av::CycleSprite::Ground7: return s.ground.size() > kLava ? s.ground[kLava] : nullptr;
    case av::CycleSprite::River1: return s.river[1];
    case av::CycleSprite::River3: return s.river[3];
    case av::CycleSprite::River4: return s.river[4];
    }
    return nullptr;
}

void CycleAdvMapSprite(const AdvMapSprites& s, av::CycleSprite which, int32_t first, int32_t last) {
    // The sprites are the resource cache's objects; the view keeps them const, the cycling writes their palettes.
    if (const res::Def* d = AdvMapCycleSprite(s, which)) SpriteColorCycle(*const_cast<res::Def*>(d), first, last, -1);
}

// CSprite::DrawTile GOG 0x47bf50, or CSprite::DrawTileShadow GOG 0x47bfa0 when shadow.
void DrawTileFrame(AdvMapView& v, const AdvMapWorld& w, const res::Def& d, int frame, int sx, int sy, int sw, int sh,
                   int dx, int dy, bool hflip, bool vflip, bool shadow) {
    const res::DefFrame* f = Frame(v, d, 0, frame);
    if (!f) return;
    if (shadow)
        res::DefShadow2(*f, Blit(w, sx, sy, sw, sh, dx, dy), w.blend, hflip, vflip);
    else
        res::DefDraw02(*f, Blit(w, sx, sy, sw, sh, dx, dy), d.pal16, w.blend, hflip, vflip);
}

// CSprite::DrawShroudTile GOG 0x47bff0: DrawTile then DrawTileShadow on one frame (every caller passes vflip false).
void DrawShroudFrame(AdvMapView& v, const AdvMapWorld& w, const res::Def& d, int frame, int sx, int sy, int sw, int sh,
                     int dx, int dy, bool hflip) {
    const res::DefFrame* f = Frame(v, d, 0, frame);
    if (!f) return;
    res::DefDraw02(*f, Blit(w, sx, sy, sw, sh, dx, dy), d.pal16, w.blend, hflip, false);
    res::DefShadow2(*f, Blit(w, sx, sy, sw, sh, dx, dy), w.blend, hflip, false);
}

// CSprite::DrawAdvObjWithFlag GOG 0x47be10 (hflip false at every caller).
// CSprite::DrawAdvObj GOG 0x47bdc0 too: flagColor 0 is the same DrawAdvObjImpl with no flag colour.
void DrawAdvObjFrame(AdvMapView& v, const AdvMapWorld& w, const res::Def& d, int frame, int sx, int sy, int sw, int sh,
                     int dx, int dy, uint16_t flagColor) {
    const res::DefFrame* f = Frame(v, d, 0, frame);
    if (!f) return;
    res::DefDraw3(*f, Blit(w, sx, sy, sw, sh, dx, dy), d.pal16, w.blend, false, flagColor);
}

// CSprite::DrawAdvObjShadow GOG 0x47be60 (hflip false at every caller).
void DrawAdvObjShadowFrame(AdvMapView& v, const AdvMapWorld& w, const res::Def& d, int frame, int sx, int sy, int sw,
                           int sh, int dx, int dy) {
    const res::DefFrame* f = Frame(v, d, 0, frame);
    if (!f) return;
    res::DefShadow3(*f, Blit(w, sx, sy, sw, sh, dx, dy), w.blend, false);
}

// CSprite::DrawHero GOG 0x47c080.
void DrawHeroFrame(AdvMapView& v, const AdvMapWorld& w, const res::Def& d, int seq, int frame, int sx, int sy, int sw,
                   int sh, int dx, int dy, bool hflip) {
    const res::DefFrame* f = Frame(v, d, seq, frame);
    if (!f) return;
    res::DefDraw3(*f, Blit(w, sx, sy, sw, sh, dx, dy), d.pal16, w.blend, hflip, 0);
}

// CSprite::DrawHeroShadow GOG 0x47c0d0.
void DrawHeroShadowFrame(AdvMapView& v, const AdvMapWorld& w, const res::Def& d, int seq, int frame, int sx, int sy,
                         int sw, int sh, int dx, int dy, bool hflip) {
    const res::DefFrame* f = Frame(v, d, seq, frame);
    if (!f) return;
    res::DefShadow3(*f, Blit(w, sx, sy, sw, sh, dx, dy), w.blend, hflip);
}

void DrawHeroChecked(AdvMapView& v, const AdvMapWorld& w, const res::Def* d, int seq, int frame, int sx, int sy, int sw,
                     int sh, int dx, int dy, bool hflip) {
    if (!d) return void(++v.undefined);
    DrawHeroFrame(v, w, *d, seq, frame, sx, sy, sw, sh, dx, dy, hflip);
}

void DrawHeroShadowChecked(AdvMapView& v, const AdvMapWorld& w, const res::Def* d, int seq, int frame, int sx, int sy,
                           int sw, int sh, int dx, int dy, bool hflip) {
    if (!d) return void(++v.undefined);
    DrawHeroShadowFrame(v, w, *d, seq, frame, sx, sy, sw, sh, dx, dy, hflip);
}

// CSprite::DrawHeroAlpha GOG 0x47c120 (DrawAdvObjWithFlagAlpha with colour 0) behind the null-sprite check.
void DrawHeroAlphaChecked(AdvMapView& v, const AdvMapWorld& w, const res::Def* d, int seq, int frame, int sx, int sy,
                          int sw, int sh, int dx, int dy, bool hflip) {
    if (!d) return void(++v.undefined);
    const res::DefFrame* f = Frame(v, *d, seq, frame);
    if (!f) return;
    res::DefDraw3Half(*f, Blit(w, sx, sy, sw, sh, dx, dy), d->pal16, w.blend, 0, hflip);
}

}  // namespace h3::ui::advmap
