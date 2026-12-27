#include "h3/ui/advmap/adv_view.h"

#include <algorithm>
#include <functional>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "h3/content/ids.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"
#include "h3/ui/advmap/adv_cells.h"
#include "h3/ui/sprite.h"

namespace h3::ui::advmap {

namespace {

using content::ObjectType;

// The parts of a hero or a boat drawn over its cells (scanForHeroOrBoat: 2 columns of 3 cells).
constexpr int kHeroBoatParts = 6;
// Boat types (map::Boat::subtype; the boats / froth / boat flag DEF rows).
constexpr int kBoatTypeCount = 3;

// NewmapCell +0x0c mirror bits (homm3-decomp mapcell.h: ground, river, road; horizontal then vertical).
constexpr int kGroundFlipVShift = 1, kRiverFlipHShift = 2, kRiverFlipVShift = 3, kRoadFlipHShift = 4,
              kRoadFlipVShift = 5;

// getCloudLookup's neighbour bits set for a cell on the map's edge (the neighbours past the edge count as shrouded).
constexpr int kCloudWestEdge = 0xc8, kCloudEastEdge = 0x32, kCloudNorthEdge = 0x91, kCloudSouthEdge = 0x64;

// The view's drawing area: x 8..600, y 0..544 of the cells, drawn 8 pixels lower (wider and higher by the layout's
// growth).
struct CellClip {
    int baseX = 0, baseY = 0, tilex = 0, tiley = 0, tilew = 32, tileh = 32;
};

// The clipping every pass repeats; false: nothing of the cell is in the view.
bool Clip(const AdvMapView& v, const AdvMapWorld& w, int destX, int destY, int yOffset, CellClip& c) {
    c.baseX = v.scrollX + destX * 32;
    c.baseY = v.scrollY + destY * 32 + yOffset;
    if (c.baseX < 8) {
        c.tilex = 8 - c.baseX;
        c.tilew = c.baseX + 24;
        c.baseX = 8;
    }
    if (c.baseY < 0) {
        c.tiley = -c.baseY;
        c.tileh = c.baseY + 32;
        c.baseY = 0;
    }
    const int right = 600 + w.layout.dx, bottom = 544 + w.layout.dy;
    if (c.baseX + c.tilew > right) c.tilew = right - c.baseX;
    if (c.baseY + c.tileh > bottom) c.tileh = bottom - c.baseY;
    return true;
}

bool Visible(const CellClip& c) { return c.tilew > 0 && c.tileh > 0; }

// The passes' bounds check (srcX, srcY inside g_mapWidth x g_mapHeight).
bool InMap(const AdvMapWorld& w, int x, int y) {
    // Inlined here: type_point::isValid GOG 0x4b1330 (the same test on the cell's point).
    return x >= 0 && y >= 0 && x < w.mapWidth && y < w.mapHeight;
}

// The objects drawn only on the puzzle map (the terrain decorations).
bool PuzzleObject(int32_t type) {
    switch (type) {  // TERRAIN_BRUSH 114 ... TERRAIN_PLANT 138 but the hole (124), TERRAIN_ROCK 147 ... TERRAIN_REEF 161
    case Raw(ObjectType::Brush): case Raw(ObjectType::Bush): case Raw(ObjectType::Cactus):
    case Raw(ObjectType::Canyon): case Raw(ObjectType::Crater): case Raw(ObjectType::DeadVegetation):
    case Raw(ObjectType::Flowers): case Raw(ObjectType::FrozenLake): case Raw(ObjectType::Hedge):
    case Raw(ObjectType::Hill): case Raw(ObjectType::Kelp): case Raw(ObjectType::Lake):
    case Raw(ObjectType::LavaFlow): case Raw(ObjectType::LavaLake): case Raw(ObjectType::Mushrooms):
    case Raw(ObjectType::Log): case Raw(ObjectType::Mandrake): case Raw(ObjectType::Moss):
    case Raw(ObjectType::Mound): case Raw(ObjectType::Mountain): case Raw(ObjectType::OakTrees):
    case Raw(ObjectType::Outcropping): case Raw(ObjectType::PineTrees): case Raw(ObjectType::Plant):
    case Raw(ObjectType::Rock): case Raw(ObjectType::SandDune): case Raw(ObjectType::SandPit):
    case Raw(ObjectType::Shrub): case Raw(ObjectType::Skull): case Raw(ObjectType::Stalagmite):
    case Raw(ObjectType::Stump): case Raw(ObjectType::TarPit): case Raw(ObjectType::Trees):
    case Raw(ObjectType::Vine): case Raw(ObjectType::VolcanicTent): case Raw(ObjectType::Volcano):
    case Raw(ObjectType::WillowTrees): case Raw(ObjectType::YuccaTrees): case Raw(ObjectType::Reef):
        return true;
    default:
        return false;
    }
}

// One object part of a cell: its template, DEF and the cell of the template (counted from the bottom right).
struct ObjectPart {
    const map::ObjectTemplate* type = nullptr;
    const res::Def* sprite = nullptr;
    const map::MapObject* object = nullptr;
    int cellX = 0, cellY = 0;  // the signed nibbles of the draw entry
};

bool PartOf(AdvMapView& v, const AdvMapWorld& w, const map::ObjectDraw& d, ObjectPart& p) {
    const map::MapObjects& o = w.game->map.map.objects;
    if (d.object >= o.objects.size()) return ++v.undefined, false;
    p.object = &o.objects[d.object];
    const size_t t = p.object->templateIndex;
    if (t >= o.templates.size() || t >= o.templateDefs.size()) return ++v.undefined, false;
    p.type = &o.templates[t];
    p.sprite = o.templateDefs[t];
    p.cellX = int8_t(uint8_t(d.tile << 4)) >> 4;
    p.cellY = int8_t(d.tile) >> 4;
    return true;
}

// CObjectType::getBitPos of the part's cell in one of the template's masks; false when the original indexes past
// the 48 bits (a negative nibble).
bool MaskBit(AdvMapView& v, uint64_t mask, const ObjectPart& p, bool& bit) {
    const uint32_t pos = 47u - uint32_t(p.cellY) * 8u - uint32_t(p.cellX);
    if (pos >= 48) return ++v.undefined, false;
    bit = (mask >> pos) & 1;
    return true;
}

// (animCtr + the object's offset) % the frames of sequence 0; -1: no frames (the original divides by zero).
int ObjectFrame(AdvMapView& v, const ObjectPart& p) {
    const int n = p.sprite ? SpriteFrameCount(*p.sprite, 0) : 0;
    if (n <= 0) return ++v.undefined, -1;
    return (v.animCtr + p.object->random) % n;
}

// The player colour [64 + owner] of the system palette; false past the palette.
bool PlayerColor(AdvMapView& v, const AdvMapWorld& w, int owner, uint16_t& c) {
    const int i = 64 + owner;
    if (i < 0 || i >= 256) return ++v.undefined, false;
    c = (*w.systemPalette)[size_t(i)];
    return true;
}

// getFlaggedObjectOwner of the object's trigger cell (findTrigger, then getCell of that point on the drawn level).
bool FlagColor(AdvMapView& v, const AdvMapWorld& w, const ObjectPart& p, int z, uint16_t& c) {
    int32_t tx = -1, ty = -1;
    map::ObjectReadContext ctx;
    ctx.mapWidth = w.mapWidth;
    ctx.mapHeight = w.mapHeight;
    if (!map::FindTrigger(*p.object, *p.type, ctx, tx, ty)) return ++v.undefined, false;
    const map::MapCell* trigger = CellOfPoint(w, Point::Make(tx, ty, z));
    if (!trigger) return ++v.undefined, false;
    int owner = -1;
    if (!FlaggedObjectOwner(w, *trigger, owner)) return ++v.undefined, false;
    return PlayerColor(v, w, owner, c);
}

void DrawObjectPart(AdvMapView& v, const AdvMapWorld& w, const ObjectPart& p, const CellClip& c, bool flagged, int z) {
    const int sx = c.tilex + (int8_t(p.type->width) - p.cellX - 1) * 32;
    const int sy = c.tiley + (int8_t(p.type->height) - p.cellY - 1) * 32;
    if (flagged) {
        uint16_t color = 0;
        if (!FlagColor(v, w, p, z, color)) return;
        const int frame = ObjectFrame(v, p);
        if (frame < 0) return;
        DrawAdvObjFrame(v, w, *p.sprite, frame, sx, sy, c.tilew, c.tileh, c.baseX, c.baseY + 8, color);
        return;
    }
    const int frame = ObjectFrame(v, p);
    if (frame < 0) return;
    DrawAdvObjFrame(v, w, *p.sprite, frame, sx, sy, c.tilew, c.tileh, c.baseX, c.baseY + 8, 0);
}

// scanForHeroOrBoat: the triggers of `type` (34 heroes, 8 boats) among the cells (x - 1 .. x + 1, y .. y + 1); part
// (dy·3 + dx + 1) holds the id of the one found there.
struct DrawParts {
    bool valid = false;
    int x = 0, y = 0;
    int id = 0;
};

// advManager::scanForHeroOrBoat GOG 0x40fb30 (getCell of each cell through CellOfPoint).
bool ScanForHeroOrBoat(const AdvMapWorld& w, int srcX, int srcY, int z, int32_t type, std::array<DrawParts, kHeroBoatParts>& parts) {
    // Inlined here: type_point::isValid GOG 0x4b1330 (the bounds test of each cell below).
    if (w.drawingPuzzle) return false;
    int partNum = 0;
    bool found = false;
    for (int cy = 0; cy < 2; ++cy)
        for (int cx = -1; cx < 2; ++cx) {
            if (srcX + cx >= 0 && srcY + cy >= 0 && srcX + cx < w.mapWidth && srcY + cy < w.mapHeight) {
                const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX + cx, srcY + cy, z));
                if (cell && cell->objectType == type && (cell->flags & kCellTrigger) && cell->setup != ~0u) {
                    parts[size_t(partNum)].valid = true;
                    parts[size_t(partNum)].x = cx;
                    parts[size_t(partNum)].y = cy;
                    parts[size_t(partNum)].id = int32_t(cell->setup);
                    found = true;
                }
            }
            ++partNum;
        }
    return found;
}

// The frame of a hero, boat or flag DEF: animCtr % the frames of sequence 0, drawn from the hero's stand sequence.
bool HeroFrame(AdvMapView& v, const res::Def* d, int& frame) {
    const int n = d ? SpriteFrameCount(*d, 0) : 0;
    if (n <= 0) return ++v.undefined, false;
    frame = v.animCtr % n;
    return true;
}

void DrawHeroLike(AdvMapView& v, const AdvMapWorld& w, const res::Def* d, int seq, int sx, int sy, const CellClip& c,
                  bool hflip, bool shadow) {
    int frame = 0;
    if (!HeroFrame(v, d, frame)) return;
    if (shadow)
        DrawHeroShadowFrame(v, w, *d, seq, frame, sx, sy, c.tilew, c.tileh, c.baseX, c.baseY + 8, hflip);
    else
        DrawHeroFrame(v, w, *d, seq, frame, sx, sy, c.tilew, c.tileh, c.baseX, c.baseY + 8, hflip);
}

// advManager::drawHeroPart GOG 0x40fe30 and drawHeroPartShadow GOG 0x4102c0 (shadow): getHeroBoat (HeroBoat),
// getCell of the hero's location (CellOfPoint), hero::getStandSequence (StandSequence).
void DrawHeroPart(AdvMapView& v, const AdvMapWorld& w, int part, const DrawParts& dp, const CellClip& c, bool shadow) {
    // Inlined here: NewfullMap::zCell GOG 0x408770 (getCell's cell index, inlined in the original: CellOfPoint).
    const game::HeroState* h = HeroById(w, dp.id);
    if (!h) return void(++v.undefined);
    const int heroCellY = part % 3, heroCellX = part / 3;
    const int sx = c.tilex + (3 - heroCellY - 1) * 32;
    const int sy = c.tiley + (2 - heroCellX - 1) * 32;
    const int seq = StandSequence(int8_t(h->unk47));
    const bool hflip = uint8_t(h->unk47) > 4;
    const AdvMapSprites& s = *w.sprites;
    if (const map::Boat* b = nullptr; HeroDrawnInBoat(w, *h, b)) {
        if (shadow && (h->owner < 0 || h->owner >= kPlayerCount)) return;
        if (!b || uint8_t(b->subtype) >= 3 || uint8_t(b->owner) >= kPlayerCount) return void(++v.undefined);
        const map::MapCell* cell = CellOfPoint(w, Point::Make(h->x, h->y, h->z));
        if (!cell) return void(++v.undefined);
        if (!(cell->flags & kCellBeachBorder)) DrawHeroLike(v, w, s.froth[b->subtype], seq, sx, sy, c, hflip, shadow);
        DrawHeroLike(v, w, s.boatFlags[b->subtype][b->owner], seq, sx, sy, c, hflip, shadow);
        DrawHeroLike(v, w, s.boats[b->subtype], seq, sx, sy, c, hflip, shadow);
    } else if (h->owner >= 0 && h->owner < kPlayerCount) {
        if (h->heroClass < 0 || h->heroClass >= kHeroClassCount) return void(++v.undefined);
        DrawHeroLike(v, w, s.flags[size_t(h->owner)], seq, sx, sy, c, hflip, shadow);
        DrawHeroLike(v, w, s.heroes[size_t(h->heroClass)], seq, sx, sy, c, hflip, shadow);
    }
}

// advManager::drawBoatPart GOG 0x410760 and drawBoatPartShadow GOG 0x4109b0 (shadow): boat::getStandSequence
// (StandSequence), getCell of the boat's location (CellOfPoint).
void DrawBoatPart(AdvMapView& v, const AdvMapWorld& w, int part, const DrawParts& dp, const CellClip& c, bool shadow) {
    // Inlined here: NewfullMap::zCell GOG 0x408770 (getCell's cell index, inlined in the original: CellOfPoint).
    const map::Boat* b = BoatById(w, dp.id);
    if (!b || uint8_t(b->subtype) >= kBoatTypeCount) return void(++v.undefined);
    const int boatCellY = part % 3, boatCellX = part / 3;
    const int sx = c.tilex + (2 - boatCellY) * 32;
    const int sy = c.tiley - boatCellX * 32 + 32;
    const int seq = StandSequence(int8_t(b->unknown1b));
    const bool hflip = int8_t(b->unknown1b) > 4;
    const map::MapCell* cell = CellOfPoint(w, BoatLocation(*b));
    if (!cell) return void(++v.undefined);
    const AdvMapSprites& s = *w.sprites;
    if (!(cell->flags & kCellBeachBorder)) DrawHeroLike(v, w, s.froth[b->subtype], seq, sx, sy, c, hflip, shadow);
    DrawHeroLike(v, w, s.boats[b->subtype], seq, sx, sy, c, hflip, shadow);
}

void DrawFoundParts(AdvMapView& v, const AdvMapWorld& w, const std::array<DrawParts, kHeroBoatParts>& heroes,
               const std::array<DrawParts, kHeroBoatParts>& boats, int low, int high, const CellClip& c, bool shadow,
               const std::function<void()>& beforePart) {
    for (int part = low; part <= high; ++part) {
        if (heroes[size_t(part)].valid) {
            if (beforePart) beforePart();
            DrawHeroPart(v, w, part, heroes[size_t(part)], c, shadow);
        }
        if (boats[size_t(part)].valid) {
            if (beforePart) beforePart();
            DrawBoatPart(v, w, part, boats[size_t(part)], c, shadow);
        }
    }
}

// SoD_SP's hidden events (LoHooks 0x411203 .. 0x4112f6, handler 0x10013650; the save's FindMe state, 1 half shown, 2
// shown): its picture on an event's cell, under each part of a hero, a boat or the cursor drawn there. The map maker's
// feature 0 keeps them hidden.
bool ShowsHiddenEvents(const AdvMapWorld& w, const map::MapCell& cell) {
    return w.eventPicture && cell.objectType == Raw(ObjectType::Event) && !w.drawingPuzzle && mod::SodSpLoaded() &&
           mod::SodSpSessionState().findMe != 0 && !mod::SodSpFeature(mod::kFeatureNoFindMe);
}

// FUN_10038e00: the picture's pixels but index 0 mixed with the screen's, (picture | screen) / 2 by channels.
void DrawPcx8Mixed(const res::Pcx8& p, int sx, int sy, int width, int height, Bitmap16& screen, int x, int y,
                   uint16_t half) {
    // SoD_SP bounds the source and the size by the screen's size, not the picture's.
    const auto bound = [](int size, int& from, int& length, int& to) {
        from = std::min(std::max(from, 0), size - 1);
        length = std::min(std::max(length, 0), size - from);
        to = std::max(to, 0);
        if (to > size) to = size - 1;
        if (from + length > size - to) length = size - from - to;
    };
    bound(screen.Width(), sx, width, x);
    bound(screen.Height(), sy, height, y);
    screen.WithPixels([&](auto type) {
        using P = decltype(type);
        const P* const colors = p.pal16.Colors<P>();
        const uint32_t mask = res::kDeepPixel<P> ? res::kDeepHalf : half;
        for (int row = 0; row < height; ++row) {
            const uint8_t* const from = &p.pixels[size_t(sy + row) * size_t(p.scanline) + size_t(sx)];
            P* const to = screen.Row<P>(x, y + row);
            for (int i = 0; i < width; ++i)
                if (from[i]) to[i] = P(((uint32_t(colors[from[i]]) | uint32_t(to[i])) >> 1 & mask) |
                                       (res::kDeepPixel<P> ? res::kOpaque : 0));
        }
    });
}

void DrawHiddenEvent(const AdvMapWorld& w, const map::MapCell& cell, const CellClip& c, int destX, int destY) {
    if (!ShowsHiddenEvents(w, cell)) return;
    const res::Pcx8& p = *w.eventPicture;
    const int sx = c.tilew != p.width && destX == 0 ? p.width - c.tilew : 0;
    const int sy = c.tileh != p.height && destY == 0 ? p.height - c.tileh : 0;
    if (mod::SodSpSessionState().findMe == 1)
        DrawPcx8Mixed(p, sx, sy, c.tilew, c.tileh, *w.screen, c.baseX, c.baseY + 8, w.blend.half);
    else if (mod::SodSpSessionState().findMe == 2)
        DrawPcx8(p, sx, sy, c.tilew, c.tileh, *w.screen, c.baseX, c.baseY + 8, true);
}

// The cursor's cells: the view columns around the centre (8..10) of its row and the row above (7 and 8).
bool CursorRow(const AdvMapWorld& w, int destY) { return destY == w.layout.viewCY - 1 || destY == w.layout.viewCY; }
void CursorAt(AdvMapView& v, const AdvMapWorld& w, int destX, int destY, bool shadow) {
    if (!v.drawCursor || w.drawingPuzzle) return;
    const int row = destY == w.layout.viewCY - 1 ? 0 : 1, column = destX - (w.layout.viewCX - 1);
    if (column < 0 || column > 2) return;
    if (shadow)
        DrawCursorShadow(v, w, column, row);
    else
        DrawCursor(v, w, column, row);
}

}  // namespace

Point Point::Make(int x, int y, int z) {
    Point p;
    p.x = int16_t(int16_t(uint16_t(x) << 6) >> 6);
    p.y = int16_t(int16_t(uint16_t(y) << 6) >> 6);
    p.z = int16_t(int16_t(uint16_t(z) << 12) >> 12);
    return p;
}

// hasFlag GOG 0x40fca0.
bool HasFlag(int objType) {
    switch (objType) {
    case Raw(ObjectType::CreatureGenerator1): case Raw(ObjectType::CreatureGenerator4):
    case Raw(ObjectType::Garrison): case Raw(ObjectType::Lighthouse): case Raw(ObjectType::Mine):
    case Raw(ObjectType::RandomTown): case Raw(ObjectType::Shipyard): case Raw(ObjectType::Town):
        return true;
    default:
        return false;
    }
}

// advManager::drawGround GOG 0x412900.
void DrawGround(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    CellClip c;
    Clip(v, w, destX, destY, 0, c);
    if (!Visible(c)) return;
    if (InMap(w, srcX, srcY)) {
        if (!cell || cell->terrain >= kTerrainCount || !w.sprites->ground[cell->terrain]) return void(++v.undefined);
        DrawTileFrame(v, w, *w.sprites->ground[cell->terrain], int8_t(cell->terrainSprite), c.tilex, c.tiley, c.tilew,
                      c.tileh, c.baseX, c.baseY + 8, cell->flags & 1, (cell->flags >> kGroundFlipVShift) & 1, false);
        return;
    }
    int frame = -1;
    if (srcX == -1) {
        if (srcY == -1)
            frame = 16;
        else if (srcY == w.mapHeight)
            frame = 19;
        else if (srcY >= 0 && srcY < w.mapHeight)
            frame = 32 + (srcY & 3);
    } else if (srcX == w.mapWidth) {
        if (srcY == -1)
            frame = 17;
        else if (srcY == w.mapHeight)
            frame = 18;
        else if (srcY >= 0 && srcY < w.mapHeight)
            frame = 24 + (srcY & 3);
    } else if (srcY == -1) {
        if (srcX >= 0 && srcX < w.mapWidth) frame = 20 + (srcX & 3);
    } else if (srcY == w.mapHeight) {
        if (srcX >= 0 && srcX < w.mapHeight) frame = 28 + (srcX & 3);  // the original compares x with the height
    }
    if (frame == -1) frame = (srcX + w.layout.BorderBiasX()) % 4 + 4 * ((srcY + w.layout.BorderBiasY()) % 4);
    if (!w.sprites->border) return void(++v.undefined);
    DrawTileFrame(v, w, *w.sprites->border, frame, c.tilex, c.tiley, c.tilew, c.tileh, c.baseX, c.baseY + 8, false,
                  false, false);
}

// advManager::drawRiver GOG 0x411b80.
void DrawRiver(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    if (!InMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!cell) return void(++v.undefined);
    const int set = int8_t(cell->river);
    if (!set) return;
    CellClip c;
    Clip(v, w, destX, destY, 0, c);
    if (!Visible(c)) return;
    if (set < 1 || set > 4 || !w.sprites->river[size_t(set)]) return void(++v.undefined);
    DrawTileFrame(v, w, *w.sprites->river[size_t(set)], int8_t(cell->riverSprite), c.tilex, c.tiley, c.tilew, c.tileh,
                  c.baseX, c.baseY + 8, (cell->flags >> kRiverFlipHShift) & 1, (cell->flags >> kRiverFlipVShift) & 1,
                  false);
}

// advManager::drawRoad GOG 0x411d60.
void DrawRoad(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    if (!InMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!cell) return void(++v.undefined);
    const int set = int8_t(cell->road);
    if (!set) return;
    CellClip c;
    Clip(v, w, destX, destY, 16, c);
    if (srcY == w.mapHeight - 1) c.tileh -= 16;
    if (!Visible(c)) return;
    if (set < 1 || set > 3 || !w.sprites->road[size_t(set)]) return void(++v.undefined);
    DrawTileFrame(v, w, *w.sprites->road[size_t(set)], int8_t(cell->roadSprite), c.tilex, c.tiley, c.tilew, c.tileh,
                  c.baseX, c.baseY + 8, (cell->flags >> kRoadFlipHShift) & 1, (cell->flags >> kRoadFlipVShift) & 1,
                  false);
}

// advManager::drawUnderlay GOG 0x412470 (a flagged object's colour: FlagColor -> FindTrigger).
void DrawUnderlay(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    // Inlined here: NewfullMap::zCell GOG 0x408770 (getCell's cell index, inlined in the original: CellOfPoint).
    if (!InMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!cell) return void(++v.undefined);
    CellClip c;
    Clip(v, w, destX, destY, 0, c);
    if (!Visible(c)) return;
    for (const map::ObjectDraw& d : cell->draws) {
        ObjectPart p;
        if (!PartOf(v, w, d, p)) continue;
        if (!p.type->flat) continue;
        DrawObjectPart(v, w, p, c, HasFlag(p.type->type), z);
    }
}

// advManager::drawAdvObjShadow GOG 0x411590.
void DrawAdvObjShadow(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    // Inlined here: NewfullMap::zCell GOG 0x408770 (getCell's cell index, inlined in the original: CellOfPoint).
    if (!InMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!cell) return void(++v.undefined);
    CellClip c;
    Clip(v, w, destX, destY, 0, c);
    if (!Visible(c)) return;
    std::array<DrawParts, kHeroBoatParts> heroes{}, boats{};
    const bool foundHero = ScanForHeroOrBoat(w, srcX, srcY, z, kObjectHero, heroes);
    const bool foundBoat = ScanForHeroOrBoat(w, srcX, srcY, z, kObjectBoat, boats);
    for (const map::ObjectDraw& d : cell->draws) {
        ObjectPart p;
        if (!PartOf(v, w, d, p)) continue;
        bool bit = false;
        if (!MaskBit(v, p.type->shadow, p, bit)) continue;
        if (!bit || p.type->flat) continue;
        if (w.drawingPuzzle && !PuzzleObject(p.type->type)) continue;
        const int sx = c.tilex + (int8_t(p.type->width) - p.cellX - 1) * 32;
        const int sy = c.tiley + (int8_t(p.type->height) - p.cellY - 1) * 32;
        if (!w.drawingPuzzle && d.object == v.movingObjectIndex) {
            if (!w.sprites->movingObject) {
                ++v.undefined;
                continue;
            }
            DrawAdvObjShadowFrame(v, w, *w.sprites->movingObject, v.movingObjectSequence * 2 + v.movingObjectFrame, sx,
                                  sy, c.tilew, c.tileh, c.baseX, c.baseY + 8);
            continue;
        }
        const int frame = ObjectFrame(v, p);
        if (frame < 0) continue;
        DrawAdvObjShadowFrame(v, w, *p.sprite, frame, sx, sy, c.tilew, c.tileh, c.baseX, c.baseY + 8);
    }
    if (CursorRow(w, destY)) CursorAt(v, w, destX, destY, true);
    if (foundHero || foundBoat) DrawFoundParts(v, w, heroes, boats, 0, 5, c, true, nullptr);
}

// advManager::drawAdvObj GOG 0x410c00 (NewfullMap::cell of the point: CellOf; a flagged object's colour: FlagColor
// -> FindTrigger).
void DrawAdvObj(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    if (!InMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOf(w, srcX, srcY, z);
    if (!cell) return void(++v.undefined);
    CellClip c;
    Clip(v, w, destX, destY, 0, c);
    if (!Visible(c)) return;
    std::array<DrawParts, kHeroBoatParts> heroes{}, boats{};
    const bool foundHero = ScanForHeroOrBoat(w, srcX, srcY, z, kObjectHero, heroes);
    const bool foundBoat = ScanForHeroOrBoat(w, srcX, srcY, z, kObjectBoat, boats);
    const auto event = [&] { DrawHiddenEvent(w, *cell, c, destX, destY); };
    const bool cursorHere = v.drawCursor && !w.drawingPuzzle && destX >= w.layout.viewCX - 1 && destX <= w.layout.viewCX + 1;
    if (!cell->draws.empty()) {
        for (int row = 0; row <= 6; ++row) {
            for (const map::ObjectDraw& d : cell->draws) {
                if (int8_t(d.layer) != row) continue;
                ObjectPart p;
                if (!PartOf(v, w, d, p)) continue;
                bool bit = false;
                if (!MaskBit(v, p.type->colors, p, bit)) continue;
                if (!bit || p.type->flat) continue;
                if (w.drawingPuzzle) {
                    if (!PuzzleObject(p.type->type)) continue;
                    DrawObjectPart(v, w, p, c, false, z);
                } else if (HasFlag(p.type->type)) {
                    DrawObjectPart(v, w, p, c, true, z);
                } else if (d.object == v.movingObjectIndex) {
                    if (!w.sprites->movingObject) {
                        ++v.undefined;
                        continue;
                    }
                    DrawAdvObjFrame(v, w, *w.sprites->movingObject, v.movingObjectSequence * 2 + v.movingObjectFrame,
                                    c.tilex + (int8_t(p.type->width) - p.cellX - 1) * 32,
                                    c.tiley + (int8_t(p.type->height) - p.cellY - 1) * 32, c.tilew, c.tileh, c.baseX,
                                    c.baseY + 8, 0);
                } else {
                    DrawObjectPart(v, w, p, c, false, z);
                }
            }
            if (foundHero || foundBoat) {
                if (row == 1)
                    DrawFoundParts(v, w, heroes, boats, 0, 2, c, false, event);
                else if (row == 2)
                    DrawFoundParts(v, w, heroes, boats, 3, 5, c, false, event);
                else
                    continue;
            }
            if ((row == 2 && destY == w.layout.viewCY - 1) || (row == 1 && destY == w.layout.viewCY)) {
                if (cursorHere) event();
                CursorAt(v, w, destX, destY, false);
            }
        }
        const bool layered = std::any_of(cell->draws.begin(), cell->draws.end(), [](const map::ObjectDraw& d) { return d.layer != 0; });
        if (!foundHero && !foundBoat && !(cursorHere && CursorRow(w, destY)) && layered) event();
        return;
    }
    event();
    if (foundHero || foundBoat) DrawFoundParts(v, w, heroes, boats, 0, 5, c, false, nullptr);
    if (CursorRow(w, destY)) CursorAt(v, w, destX, destY, false);
}

// advManager::drawArrowShadow GOG 0x411f50.
// Its getCell(point) is read for nothing (the cell is discarded, no effect):
// not ported: type_point::isValid GOG 0x4b1330 of that discarded lookup.
void DrawArrowShadow(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    if (!InMap(w, srcX, srcY)) return;
    const int arrow = RouteAt(v, w, srcX, srcY, z);
    if (!arrow) return;
    CellClip c;
    Clip(v, w, destX, destY, 0, c);
    if (!Visible(c)) return;
    if (!w.sprites->arrow) return void(++v.undefined);
    DrawTileFrame(v, w, *w.sprites->arrow, arrow - 1, c.tilex, c.tiley, c.tilew, c.tileh, c.baseX, c.baseY + 8, false,
                  false, true);
}

// advManager::drawArrow GOG 0x4120b0.
// Its getCell(point) is discarded as in drawArrowShadow:
// not ported: type_point::isValid GOG 0x4b1330 of that discarded lookup.
void DrawArrow(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    if (!InMap(w, srcX, srcY)) return;
    const int arrow = RouteAt(v, w, srcX, srcY, z);
    if (!arrow) return;
    CellClip c;
    Clip(v, w, destX, destY, 0, c);
    if (!Visible(c)) return;
    if (!w.sprites->arrow) return void(++v.undefined);
    DrawTileFrame(v, w, *w.sprites->arrow, arrow - 1, c.tilex, c.tiley, c.tilew, c.tileh, c.baseX, c.baseY + 8, false,
                  false, false);
}

// advManager::getCloudLookup GOG 0x40f8c0 (getMapExtra: MapExtra).
int CloudLookup(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z) {
    int lookup = 0;
    if (srcX < 1)
        lookup = kCloudWestEdge;
    else if (srcX >= w.mapWidth - 1)
        lookup = kCloudEastEdge;
    if (srcY < 1)
        lookup |= kCloudNorthEdge;
    else if (srcY >= w.mapHeight - 1)
        lookup |= kCloudSouthEdge;
    struct Neighbour {
        int bit, dx, dy;
    };
    static const Neighbour kNeighbours[8] = {{1, 0, -1},   {2, 1, 0},     {4, 0, 1},   {8, -1, 0},
                                             {0x10, 1, -1}, {0x20, 1, 1}, {0x40, -1, 1}, {0x80, -1, -1}};
    for (const Neighbour& n : kNeighbours)
        if (!(lookup & n.bit) && !Seen(v, w, srcX + n.dx, srcY + n.dy, z)) lookup |= n.bit;
    return w.cloudType[lookup];
}

// advManager::drawShroud GOG 0x412220 (getMapExtra: MapExtra).
// Its getCell(point) is discarded:
// not ported: type_point::isValid GOG 0x4b1330 of that discarded lookup.
void DrawShroud(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    if (srcX < 0 || srcY < 0 || srcX >= w.mapWidth) return;
    if (srcY >= w.mapHeight && !w.completeDrawAllCells) return;
    CellClip c;
    Clip(v, w, destX, destY, 0, c);
    if (!Visible(c)) return;
    if (!w.completeDrawAllCells && Seen(v, w, srcX, srcY, z)) return;
    if (!w.completeDrawAllCells) {
        int lookup = CloudLookup(v, w, srcX, srcY, z);
        if (lookup) {
            bool hflip = false;
            if (lookup >= 100) {
                hflip = true;
                lookup -= 100;
            }
            if ((lookup == 1 || lookup == 5) && (srcX & 1)) ++lookup;
            if (lookup == 3 && (srcY & 1)) lookup = 4;
            if (!w.sprites->cloud) return void(++v.undefined);
            DrawShroudFrame(v, w, *w.sprites->cloud, lookup - 1, c.tilex, c.tiley, c.tilew, c.tileh, c.baseX,
                            c.baseY + 8, hflip);
            return;
        }
    }
    const int frame = ((srcX * 85 ^ srcY * 85) / 64) & 3;
    if (!w.sprites->star) return void(++v.undefined);
    DrawShroudFrame(v, w, *w.sprites->star, frame, c.tilex, c.tiley, c.tilew, c.tileh, c.baseX, c.baseY + 8, false);
}

// advManager::drawCursor GOG 0x47f860 (getHeroBoat: HeroBoat; getCell: CellOfPoint).
void DrawCursor(AdvMapView& v, const AdvMapWorld& w, int cellX, int cellY) {
    if (!w.completeDrawEnabled || w.specialHideCursor) return;
    const int refX = (cellX + w.layout.viewCX - 1) * 32, refY = (cellY + w.layout.viewCY - 1) * 32 + 8;
    const game::HeroState* h = HeroById(w, w.currentHero);
    if (!h) return;
    const bool hflip = uint8_t(h->unk47) > 4;
    const AdvMapSprites& s = *w.sprites;
    const int sx = cellX * 32, sy = cellY * 32;
    if (const map::Boat* b = nullptr; HeroDrawnInBoat(w, *h, b)) {
        if (!b || uint8_t(b->subtype) >= 3 || uint8_t(b->owner) >= kPlayerCount) return void(++v.undefined);
        const map::MapCell* cell = CellOfPoint(w, Point::Make(h->x, h->y, h->z));
        if (!cell) return void(++v.undefined);
        if (!(cell->flags & kCellBeachBorder))
            DrawHeroChecked(v, w, s.froth[b->subtype], v.cursorSequence, v.cursorFrameCount, sx, sy, 32, 32, refX, refY,
                            hflip);
        DrawHeroChecked(v, w, s.boatFlags[b->subtype][b->owner], v.cursorSequence, (v.animCtr + v.cursorFrameCount) % 8,
                        sx, sy, 32, 32, refX, refY, hflip);
        DrawHeroChecked(v, w, s.boats[b->subtype], v.cursorSequence, v.cursorFrameCount, sx, sy, 32, 32, refX, refY,
                        hflip);
    } else {
        if (h->owner < 0 || h->owner >= kPlayerCount || h->heroClass < 0 || h->heroClass >= kHeroClassCount)
            return void(++v.undefined);
        DrawHeroChecked(v, w, s.flags[size_t(h->owner)], v.cursorSequence, (v.animCtr + v.cursorFrameCount) % 8, sx, sy,
                        32, 32, refX, refY, hflip);
        DrawHeroChecked(v, w, s.heroes[size_t(h->heroClass)], v.cursorSequence, v.cursorFrameCount, sx, sy, 32, 32, refX,
                        refY, hflip);
    }
}

// advManager::drawCursorShadow GOG 0x47fb40 (getHeroBoat: HeroBoat).
void DrawCursorShadow(AdvMapView& v, const AdvMapWorld& w, int cellX, int cellY) {
    if (!w.completeDrawEnabled || w.specialHideCursor) return;
    const int refX = (cellX + w.layout.viewCX - 1) * 32, refY = (cellY + w.layout.viewCY - 1) * 32 + 8;
    const game::HeroState* h = HeroById(w, w.currentHero);
    if (!h) return;
    const bool hflip = uint8_t(h->unk47) > 4;
    const AdvMapSprites& s = *w.sprites;
    if (const map::Boat* b = nullptr; HeroDrawnInBoat(w, *h, b)) {
        if (!b || uint8_t(b->subtype) >= kBoatTypeCount) return void(++v.undefined);
        DrawHeroShadowChecked(v, w, s.boats[b->subtype], v.cursorSequence, v.cursorFrameCount, cellX * 32, cellY * 32,
                              32, 32, refX, refY, hflip);
    } else {
        if (h->heroClass < 0 || h->heroClass >= kHeroClassCount) return void(++v.undefined);
        DrawHeroShadowChecked(v, w, s.heroes[size_t(h->heroClass)], v.cursorSequence, v.cursorFrameCount, cellX * 32,
                              cellY * 32, 32, 32, refX, refY, hflip);
    }
}

// advManager::drawCursorAlpha GOG 0x47fc80 (getHeroBoat: HeroBoat).
void DrawCursorAlpha(AdvMapView& v, const AdvMapWorld& w) {
    if (!w.completeDrawEnabled || w.specialHideCursor) return;
    const int left = w.layout.viewCX - 1, top = w.layout.viewCY - 1;  // the hero's 3 x 2 cells in the view
    int refX = left * 32, refY = top * 32 + 8, clipx = 0, clipy = 0, rightClip = 0, bottomClip = 0;
    if (v.radarOrigin.x + left < 0) {
        clipx = std::abs((v.radarOrigin.x + left) * 32) + v.scrollX;
        refX += clipx;
    }
    // HD's patches of ENG 0x47f619 and 0x47f622 write the view's centre + 1 where the original's number is the centre + 2
    // (three cells from `left`): a hero at the map's right edge is not cut there, and what its picture has past the edge
    // (a boat's) shows over the border.
    const int past = w.layout.Plain() ? 3 : 2;
    if (v.radarOrigin.x + left + past >= w.mapWidth)
        rightClip = std::abs((w.mapWidth - v.radarOrigin.x - left - past) * 32);
    if (v.radarOrigin.y + top < 0) {
        clipy = std::abs((v.radarOrigin.y + top) * 32) + v.scrollY;
        refY += clipy;
    }
    if (v.radarOrigin.y + top + 2 >= w.mapHeight) bottomClip = std::abs((w.mapHeight - v.radarOrigin.y - top - 2) * 32);
    const game::HeroState* h = HeroById(w, w.currentHero);
    if (!h) return void(++v.undefined);  // the original dereferences the null hero
    const bool hflip = uint8_t(h->unk47) > 4;
    const AdvMapSprites& s = *w.sprites;
    const int sw = 96 - rightClip - clipx, sh = 64 - bottomClip - clipy;
    if (h->owner < 0 || h->owner >= kPlayerCount) return void(++v.undefined);
    if (const map::Boat* b = nullptr; HeroDrawnInBoat(w, *h, b)) {
        if (!b || uint8_t(b->subtype) >= kBoatTypeCount) return void(++v.undefined);
        DrawHeroAlphaChecked(v, w, s.boatFlags[b->subtype][size_t(h->owner)], v.cursorSequence,
                             (v.animCtr + v.cursorFrameCount) % 8, clipx, clipy, sw, sh, refX, refY, hflip);
        DrawHeroAlphaChecked(v, w, s.boats[b->subtype], v.cursorSequence, v.cursorFrameCount, clipx, clipy, sw, sh,
                             refX, refY, hflip);
    } else {
        if (h->heroClass < 0 || h->heroClass >= kHeroClassCount) return void(++v.undefined);
        DrawHeroAlphaChecked(v, w, s.flags[size_t(h->owner)], v.cursorSequence, (v.animCtr + v.cursorFrameCount) % 8,
                             clipx, clipy, sw, sh, refX, refY, hflip);
        DrawHeroAlphaChecked(v, w, s.heroes[size_t(h->heroClass)], v.cursorSequence, v.cursorFrameCount, clipx, clipy,
                             sw, sh, refX, refY, hflip);
    }
    // left out: soundManager::stopSample GOG 0x599e80 and soundManager::memorySample GOG 0x59a210 - g_newWalkSample's
    // switch at the wrapped frame 0 is the host's (Game::AnimateMove's walkFrame right after this draw:
    // WalkSampleStart(set, true) stops g_walkSample and starts the new one).
    if (v.heroMoving)
        v.cursorFrameCount = (v.cursorFrameCount + 1) % 8;
    else
        v.cursorFrameCount = 0;
}

// advManager::drawAdventureMapGems GOG 0x40f2f0.
void DrawAdventureMapGems(const AdvMapWorld& w) {
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (w.localPlayer, filled by the host).
    const int right = 556 + w.layout.dx, bottom = 508 + w.layout.dy;
    const int kAt[4][2] = {{6, 6}, {right, 6}, {6, bottom}, {right, bottom}};
    for (int i = 0; i < 4; ++i)
        if (const res::Def* d = w.sprites->gems[size_t(i)])
            SpriteDraw(*d, w.blend, 0, w.localPlayer, 0, 0, 46, 46, *w.screen, kAt[i][0], kAt[i][1], false, true);
}

// HD.UI.MapGrid's handler (HD_SOD 0x01037ce0, LoHook 0x40f509 on completeDraw): with HD.DrawMapGrid set, the map
// view's 32-pixel grid darkened into the screen by Bitmap16::Darken (H3LoadedPcx16::DrawShadow ENG 0x44e2c0): the
// rows y = 40, 72, .. below dy + 552 from x 8, dx + 592 wide, then the columns x = 32, 64, .. below dx + 600 from y 8,
// dy + 544 high. dx / dy are HD's growth of the view past 800x600 (HD_SOD 0x01116b2c / 0x011168a4; 0 at 800x600).
void DrawMapGrid(Bitmap16& screen, int dx, int dy) {
    if (!mod::HdDrawMapGrid()) return;
    const int width = dx + 0x250, height = dy + 0x220;
    for (int y = 0x28; y < height + 8; y += 0x20) screen.Darken(8, y, width, 1);
    for (int x = 0x20; x < width + 8; x += 0x20) screen.Darken(x, 8, 1, height);
}

// HD's completeDraw HiHook 0x40f350 (HD_SOD 0x01015c50) after the original, whether it drew or returned early, on a
// screen larger than 800x600 with HD.DimDoor.ShowRect set: the cells Dimension Door and Scuttle Boat cannot reach are
// darkened twice, the edge of the reachable rectangle (0x260 x 0x240 pixels) by a line, and the gems drawn again (as
// HD computes it: the left and top lines start at the rectangle's own x and y). Then ShowRect is cleared when the
// original drew nothing for want of forceDraw, or a network popup blocks the view (HD reads no puzzle flag there).
void DrawDimDoorRect(const AdvMapWorld& w, bool forceDraw) {
    if (!mod::HdDimDoorRect() || !w.screen || (w.layout.dx <= 0 && w.layout.dy <= 0)) return;
    constexpr int kView = 8, kReachW = 0x260, kReachH = 0x240;
    const int x = (w.layout.viewCX - 9) * 32, y = (w.layout.viewCY - 8) * 32 + kView;
    const int mapW = w.layout.dx + 0x250, mapH = w.layout.dy + 0x220;
    const int top = std::max(y + 1, kView), left = std::max(x + 1, kView);
    const int innerH = std::min(mapH, kReachH - 1), innerW = std::min(mapW, kReachW - 1);
    Bitmap16& screen = *w.screen;
    for (int pass = 0; pass < 2; ++pass) {
        screen.Darken(kView, kView, mapW, std::max(y - 7, 0));
        screen.Darken(kView, y + kReachH, mapW, mapH + kView - (y + kReachH));
        screen.Darken(kView, top, x - 7, innerH);
        screen.Darken(x + kReachW, top, mapW + kView - (x + kReachW), innerH);
    }
    screen.Darken(left, y, innerW, 1);
    screen.Darken(std::min(x + kReachW, mapW + kView), top, 1, innerH);
    screen.Darken(x, top, 1, innerH);
    screen.Darken(left, std::min(y + kReachH, mapH + kView), innerW, 1);
    DrawAdventureMapGems(w);
    if (!forceDraw && !w.completeDrawEnabled && !w.remoteOn) mod::HdDimDoorRect() = false;
    if (w.remoteOn && w.netPopupBlocks && w.netPopupBlocks() && !(w.messageBypass && *w.messageBypass))
        mod::HdDimDoorRect() = false;
}

namespace {
// advManager::completeDraw GOG 0x40f3f0 (startX, startY, z, forceDraw, updateBottomView).
// host: netPopupBlocks — CDPlayHeroes::getNetMsgHandler GOG 0x5537a0 (and the handler's isInPopup)
// host: showFps — GameTime::get GOG 0x4f82e0 (the FPS line of m_debugShowFps)
// host: updateBottomView — advManager::updBottomView GOG 0x415de0 (updBottomView(0, 1, 1))
void CompleteDrawOriginal(AdvMapView& v, const AdvMapWorld& w, int startX, int startY, int z, bool forceDraw,
                          bool updateBottomView) {
    if (w.pollSound) w.pollSound();
    if (!forceDraw && !w.completeDrawEnabled && !w.remoteOn) return;
    // advManager::completeDraw: a network popup blocks the view unless the message bypass or the puzzle map is on.
    if (w.remoteOn && w.netPopupBlocks && w.netPopupBlocks() && !(w.messageBypass && *w.messageBypass) &&
        !w.drawingPuzzle)
        return;
    if (w.completeDrawAllCells) startX = startY = 0;
    v.cursorDrawn = 0;
    if (!w.drawingPuzzle && w.hidden && w.hidden()) {
        if (w.currentHero == -1) v.drawCursor = 0;
        constexpr int kWalkFrames = 8;
        if (v.drawCursor && w.completeDrawEnabled && !w.specialHideCursor) v.cursorFrameCount = v.heroMoving ? (v.cursorFrameCount + 1) % kWalkFrames : 0;
        if (updateBottomView && w.updateBottomView) w.updateBottomView();
        return;
    }
    using Pass = void (*)(AdvMapView&, const AdvMapWorld&, int, int, int, int, int);
    auto pass = [&](Pass f) {
        for (int y = -1; y <= w.layout.viewH; ++y)
            for (int x = -1; x <= w.layout.viewW; ++x) f(v, w, startX + x, startY + y, z, x, y);
    };
    pass(&DrawGround);
    if (!w.drawingPuzzle) {
        pass(&DrawRiver);
        pass(&DrawRoad);
        pass(&DrawUnderlay);
    }
    // HD.UI.MapGrid: HD's LoHook at the join of the puzzle map's skip (ENG 0x40f509).
    if (mod::Current().hd.mapGrid && w.screen) DrawMapGrid(*w.screen, w.layout.dx, w.layout.dy);
    pass(&DrawAdvObjShadow);
    if (v.showRoute && !w.drawingPuzzle) pass(&DrawArrowShadow);
    pass(&DrawAdvObj);
    if (v.showRoute && !w.drawingPuzzle) pass(&DrawArrow);
    if (w.currentHero == -1) v.drawCursor = 0;
    if (v.drawCursor) DrawCursorAlpha(v, w);
    if (!w.drawingPuzzle) pass(&DrawShroud);
    DrawAdventureMapGems(w);
    // not ported: CChatManager::clearChat GOG 0x5540b0 and CChatManager::addChat GOG 0x553840 - the chat's FPS line of
    // m_debugShowFps, a debug flag the retail exe never sets (only the constructor's 0; the host's showFps is empty).
    if (v.debugShowFps && w.showFps) w.showFps();
    if (w.pollSound) w.pollSound();
    if (!w.drawingPuzzle && w.drawChat) w.drawChat();
    if (updateBottomView && w.updateBottomView) w.updateBottomView();
}
}  // namespace

void CompleteDraw(AdvMapView& v, const AdvMapWorld& w, int startX, int startY, int z, bool forceDraw,
                  bool updateBottomView) {
    CompleteDrawOriginal(v, w, startX, startY, z, forceDraw, updateBottomView);
    DrawDimDoorRect(w, forceDraw);  // HD's HiHook
}

// advManager::completeDraw GOG 0x40f870 (forceDraw): from the radar origin, with the bottom view.
void CompleteDraw(AdvMapView& v, const AdvMapWorld& w, bool forceDraw) {
    CompleteDraw(v, w, v.radarOrigin.x, v.radarOrigin.y, v.radarOrigin.z, forceDraw, true);
}

void PuzzleDraw(AdvMapView& v, AdvMapWorld& w, int startX, int startY, int z, int ultX, int ultY) {
    w.drawingPuzzle = 1;
    const ScreenLayout& l = w.layout;
    if (l.Original()) {
        CompleteDraw(v, w, startX, startY, z, false, false);
    } else {
        // HD_SOD 0x01013080 (the call 0x41a89b): the view is drawn over the whole surface, and what it drew outside the
        // puzzle's window goes back. game::getPuzzleOrigin's constants are the larger view's centre there (ENG 0x4ce744,
        // 0x4ce762); ours (adv::PuzzleOrigin) stay the original's.
        startX -= l.viewCX - ScreenLayout::kBaseCX;
        startY -= l.viewCY - ScreenLayout::kBaseCY;
        Bitmap16& screen = *w.screen;
        Bitmap16 saved(l.w, l.h), board(ScreenLayout::kBaseW, ScreenLayout::kPuzzleH);
        saved.Grab(screen, 0, 0);
        CompleteDraw(v, w, startX, startY, z, false, false);
        board.Grab(screen, l.PuzzleX(), l.PuzzleY());
        saved.Draw(0, 0, l.w, l.h, screen, 0, 0, false);
        board.Draw(0, 0, ScreenLayout::kBaseW, ScreenLayout::kPuzzleH, screen, l.PuzzleX(), l.PuzzleY(), false);
    }
    w.drawingPuzzle = 0;
    if (!w.sprites->arrow) return void(++v.undefined);
    const res::Def& d = *w.sprites->arrow;
    // (32 - width) / 2 as the original's CDQ / SUB / SAR: a division rounding toward zero.
    const int dx = (ultX - startX) * 32 + (32 - int32_t(d.width)) / 2;
    const int dy = (ultY - startY) * 32 + (32 - int32_t(d.height)) / 2;
    DrawTileFrame(v, w, d, 0, 0, 0, 32, 32, dx, dy, false, false, false);
}

// ---- the view-world screen ----

namespace {

constexpr int32_t kObjectArtifact = Raw(ObjectType::Artifact), kObjectRandomHero = Raw(ObjectType::RandomHero);
constexpr int32_t kObjectResource = Raw(ObjectType::Resource), kObjectRandomResource = Raw(ObjectType::RandomResource);

bool VwInMap(const AdvMapWorld& w, int x, int y) { return InMap(w, x, y); }

// The world drawing into the scratch bitmap instead of the screen.
AdvMapWorld Scratch(const AdvMapWorld& w, const ViewWorldState& s) {
    AdvMapWorld m = w;
    m.screen = s.memoryBuffer;
    return m;
}

void ClearScratch(const ViewWorldState& s) {
    Bitmap16& b = *s.memoryBuffer;
    std::memset(b.Bytes(0, 0), 0, size_t(b.Height()) * size_t(b.Pitch()));
}

// vwClipScaleToScreenBuffer GOG 0x5f9d90: the copy for a cell that reaches past the frame's inside (x 8..600, y 8..552;
// wider and higher by the layout's growth, HD_SOD 0x0103f0a0's patches). The source
// row is the one the previous drawn row left (row 0 first, then scaleLine[y - 1]): the original advances it at the
// end of each row, and skipped rows leave both rows where they were.
// advManager::vwClipScaleToScreenBuffer GOG 0x5f9d90.
void VwClipScale(const AdvMapWorld& w, const ViewWorldState& s, int destX, int destY) {
    const int right = 600 + w.layout.dx, bottom = 552 + w.layout.dy;
    if (destX + s.scale < 8 || destX >= right) return;
    if (destY + s.scale < 8 || destY >= bottom) return;
    Bitmap16& mem = *s.memoryBuffer;
    Bitmap16& screen = *w.screen;
    int screenX = destX, screenY = destY;
    if (screenX < 8)
        screenX = 8;
    else if (screenX > right)
        screenX = right;
    if (screenY < 8)
        screenY = 8;
    else if (screenY > bottom)
        screenY = bottom;
    screen.WithPixels([&](auto type) {
        using P = decltype(type);
        int sourceRow = 0;
        for (int y = 0; y < s.scale; ++y) {
            if (destY + y < 8 || destY + y >= bottom) continue;
            P* out = screen.Row<P>(screenX, screenY++);
            const P* const sourceLine = mem.Row<P>(0, sourceRow);
            for (int x = 0; x < s.scale; ++x) {
                if (destX + x >= 8 && destX + x < right) {
                    const P pixel = sourceLine[s.scaleLine[size_t(x)]];
                    if (pixel) *out = pixel;
                    ++out;
                }
            }
            sourceRow = s.scaleLine[size_t(y)];
        }
    });
}

// vwScaleToScreenBuffer (GOG inlines it in the passes): the scratch cell at scale x scale pixels onto the screen,
// colour 0 transparent (in 32 bits the scratch's cleared pixels only: an opaque black has its alpha, as in HD).
void VwScale(const AdvMapWorld& w, const ViewWorldState& s, int destX, int destY) {
    if (destX < 8 || destX + s.scale >= 600 + w.layout.dx || destY < 8 || destY + s.scale >= 552 + w.layout.dy) {
        VwClipScale(w, s, destX, destY);
        return;
    }
    Bitmap16& mem = *s.memoryBuffer;
    Bitmap16& screen = *w.screen;
    screen.WithPixels([&](auto type) {
        using P = decltype(type);
        int sourceRow = 0;
        for (int y = 0; y < s.scale; ++y) {
            P* const out = screen.Row<P>(destX, destY + y);
            const P* const sourceLine = mem.Row<P>(0, sourceRow);
            for (int x = 0; x < s.scale; ++x) {
                const P pixel = sourceLine[s.scaleLine[size_t(x)]];
                if (pixel) out[x] = pixel;
            }
            sourceRow = s.scaleLine[size_t(y)];
        }
    });
}

int VwBaseX(const ViewWorldState& s, int destX) { return destX * s.scale + s.centerOffsetW; }
int VwBaseY(const ViewWorldState& s, int destY) { return destY * s.scale + s.centerOffsetH; }

// The local player's vision bit of the cell (1 << getLocalPlayerGamePos & getMapExtra).
int PlayerBit(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z) {
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (w.localPlayer, filled by the host).
    return (1 << w.localPlayer) & MapExtra(v, w, srcX, srcY, z);
}

bool Decoration(const ViewWorldState& s, int32_t type) {
    return s.decorations && type >= 0 && size_t(type) < s.decorations->size() && (*s.decorations)[size_t(type)];
}

const res::Def* HeroLikeFrame(AdvMapView& v, const res::Def* d, int& frame) {
    if (!HeroFrame(v, d, frame)) return nullptr;
    return d;
}

void VwHeroLike(AdvMapView& v, const AdvMapWorld& m, const res::Def* d, int seq, int sx, int sy, bool hflip, bool shadow) {
    int frame = 0;
    if (!HeroLikeFrame(v, d, frame)) return;
    if (shadow)
        DrawHeroShadowFrame(v, m, *d, seq, frame, sx, sy, 32, 32, 0, 0, hflip);
    else
        DrawHeroFrame(v, m, *d, seq, frame, sx, sy, 32, 32, 0, 0, hflip);
}

// vwDrawHeroPart / vwDrawHeroPartShadow: the part of the hero (its boat, froth and flag in a boat; else its flag and
// body) into the scratch bitmap at (0, 0).
// advManager::vwDrawHeroPart GOG 0x5f7500 and vwDrawHeroPartShadow GOG 0x5f7900 (shadow): getHeroBoat (HeroBoat),
// getCell (CellOfPoint), hero::getStandSequence (StandSequence).
void VwHeroPart(AdvMapView& v, const AdvMapWorld& m, int part, const DrawParts& dp, bool shadow) {
    const game::HeroState* h = HeroById(m, dp.id);
    if (!h) return void(++v.undefined);
    const int heroCellY = part % 3, heroCellX = part / 3;
    const int sx = (3 - heroCellY - 1) * 32, sy = (2 - heroCellX - 1) * 32;
    const int seq = StandSequence(int8_t(h->unk47));
    const bool hflip = uint8_t(h->unk47) > 4;
    const AdvMapSprites& sp = *m.sprites;
    if (h->flags & kHeroInBoat) {
        const map::Boat* b = HeroBoat(m, h->id, true);
        if (!b || uint8_t(b->subtype) >= 3 || uint8_t(b->owner) >= kPlayerCount) return void(++v.undefined);
        const map::MapCell* cell = CellOfPoint(m, Point::Make(h->x, h->y, h->z));
        if (!cell) return void(++v.undefined);
        if (!(cell->flags & kCellBeachBorder)) VwHeroLike(v, m, sp.froth[b->subtype], seq, sx, sy, hflip, shadow);
        VwHeroLike(v, m, sp.boatFlags[b->subtype][b->owner], seq, sx, sy, hflip, shadow);
        VwHeroLike(v, m, sp.boats[b->subtype], seq, sx, sy, hflip, shadow);
    } else {
        if (h->owner < 0 || h->owner >= kPlayerCount || h->heroClass < 0 || h->heroClass >= kHeroClassCount)
            return void(++v.undefined);
        VwHeroLike(v, m, sp.flags[size_t(h->owner)], seq, sx, sy, hflip, shadow);
        VwHeroLike(v, m, sp.heroes[size_t(h->heroClass)], seq, sx, sy, hflip, shadow);
    }
}

// vwDrawBoatPart / vwDrawBoatPartShadow.
// advManager::vwDrawBoatPart GOG 0x5f7d00 and vwDrawBoatPartShadow GOG 0x5f7ef0 (shadow): boat::getStandSequence
// (StandSequence), getCell (CellOfPoint).
void VwBoatPart(AdvMapView& v, const AdvMapWorld& m, int part, const DrawParts& dp, bool shadow) {
    const map::Boat* b = BoatById(m, dp.id);
    if (!b || uint8_t(b->subtype) >= kBoatTypeCount) return void(++v.undefined);
    const int boatCellY = part % 3, boatCellX = part / 3;
    const int sx = (2 - boatCellY) * 32, sy = -boatCellX * 32 + 32;
    const int seq = StandSequence(int8_t(b->unknown1b));
    const bool hflip = int8_t(b->unknown1b) > 4;
    const map::MapCell* cell = CellOfPoint(m, BoatLocation(*b));
    if (!cell) return void(++v.undefined);
    const AdvMapSprites& sp = *m.sprites;
    if (!(cell->flags & kCellBeachBorder)) VwHeroLike(v, m, sp.froth[b->subtype], seq, sx, sy, hflip, shadow);
    VwHeroLike(v, m, sp.boats[b->subtype], seq, sx, sy, hflip, shadow);
}

// An object part of the cell into the scratch bitmap at its template cell.
void VwObjectPart(AdvMapView& v, const AdvMapWorld& m, const ObjectPart& p, bool flagged, int z) {
    const int sx = (int8_t(p.type->width) - p.cellX - 1) * 32;
    const int sy = (int8_t(p.type->height) - p.cellY - 1) * 32;
    uint16_t color = 0;
    if (flagged && !FlagColor(v, m, p, z, color)) return;
    const int frame = ObjectFrame(v, p);
    if (frame < 0) return;
    DrawAdvObjFrame(v, m, *p.sprite, frame, sx, sy, 32, 32, 0, 0, color);
}

// vwDrawSprite GOG 0x5f73b0: a symbol of VWsymbol.def in the owner's colour row (19 frames a row; row 8 for no owner), clipped
// to the frame's inside, the destination left where it was.
// vwDrawSprite GOG 0x5f73b0.
void VwDrawSprite(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, const map::MapCell& cell, int frame,
                  int x, int y) {
    const int offset = static_cast<int>((32.0f - s.scaleFloat) / 2.0f);
    const int drawX = x - offset, drawY = y - offset;
    int tilex = 0, tiley = 0, tilew = 32, tileh = 32, baseX = drawX, baseY = drawY;
    if (baseX < 8) {
        tilex += 8 - baseX;
        tilew -= 8 - baseX;
        baseX = 8;
    }
    if (baseY < 0) {
        tiley -= baseY;
        tileh += baseY;
        baseY = 0;
    }
    const int right = 600 + w.layout.dx, bottom = 544 + w.layout.dy;
    if (baseX + tilew > right) tilew = right - baseX;
    if (baseY + tileh > bottom) tileh = bottom - baseY;
    if (tilew <= 0 || tileh <= 0) return;
    int owner = -1;
    if (cell.objectType == kObjectHero) {
        const game::HeroState* h = HeroById(w, int32_t(cell.setup));
        if (!h) return void(++v.undefined);
        owner = h->owner;
    } else if (HasFlag(cell.objectType)) {
        if (!FlaggedObjectOwner(w, cell, owner)) return void(++v.undefined);
    }
    frame += owner >= 0 ? owner * 19 : 8 * 19;
    if (!s.icons || frame >= SpriteFrameCount(*s.icons, 0)) return void(++v.undefined);
    // SoD_SP's LoHook 0x5f788c: the clipped symbol starts at the frame's inside (the original's lies over the frame).
    constexpr int kInside = 8;
    const int toX = mod::SodSpLoaded() ? std::max(kInside, drawX) : drawX;
    const int toY = mod::SodSpLoaded() ? std::max(kInside, drawY) : drawY;
    SpriteDraw(*s.icons, w.blend, 0, frame, tilex, tiley, tilew, tileh, *w.screen, toX, toY, false, true);
}

}  // namespace

void ViewWorldReveal(ViewWorldState& s, int whatToDraw, int level) {
    s.viewArtifacts = s.viewTowns = s.viewHeroes = s.viewResources = s.terrains = s.viewMines = false;
    // The spells' ids (SPELL_VIEW_EARTH 3, SPELL_VIEW_AIR 5: the exe's sub eax, 3 / sub eax, 2); the adventure options'
    // viewWorld(0, 0) reveals nothing.
    if (whatToDraw == 3) {  // View Earth
        if (level == 2) {
            s.viewMines = s.viewResources = true;
        } else if (level == 3) {
            s.terrains = s.viewMines = s.viewResources = true;
        } else {
            s.viewResources = true;
        }
    } else if (whatToDraw == 5) {  // View Air
        if (level == 2) {
            s.viewHeroes = s.viewArtifacts = true;
        } else if (level == 3) {
            s.viewTowns = s.viewHeroes = s.viewArtifacts = true;
        } else {
            s.viewArtifacts = true;
        }
    }
}

void ViewWorldInit(ViewWorldState& s, const AdvMapWorld& w, Point center, ViewWorldLayout& out) {
    const int fieldW = 608 + w.layout.dx, fieldH = 544 + w.layout.dy;
    out.viewableWidth = fieldW / s.scale;
    out.viewableHeight = fieldH / s.scale;
    const float skipLevel = 32.0f / s.scaleFloat;
    for (int i = 0; i < s.scale && i < 32; i++)
        s.scaleLine[size_t(i)] = static_cast<int32_t>(std::nearbyint(double(static_cast<float>(i) * skipLevel)));
    if (out.viewableWidth > w.mapWidth) out.viewableWidth = w.mapWidth;
    if (out.viewableHeight > w.mapHeight) out.viewableHeight = w.mapHeight;
    s.halfWidth = out.viewableWidth >> 1;
    s.halfHeight = out.viewableHeight >> 1;
    int ox = 0, oy = 0;
    if (out.viewableWidth != w.mapWidth) {
        ox = center.x - (out.viewableWidth >> 1);
        if (ox < 0) ox = 0;
        if (ox + out.viewableWidth >= w.mapWidth) ox = w.mapWidth - out.viewableWidth;
    }
    if (out.viewableHeight != w.mapHeight) {
        oy = center.y - (out.viewableHeight >> 1);
        if (oy < 0) oy = 0;
        if (oy + out.viewableHeight >= w.mapHeight) oy = w.mapHeight - out.viewableHeight;
    }
    out.origin = Point::Make(ox, oy, center.z);
    s.centerOffsetW = (fieldW - out.viewableWidth * s.scale) >> 1;
    s.centerOffsetH = (fieldH - out.viewableHeight * s.scale) >> 1;
}

// advManager::vwDrawGround GOG 0x5fa1e0.
void VwDrawGround(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                  int destY) {
    if (!VwInMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!PlayerBit(v, w, srcX, srcY, z) && !s.terrains) return;
    const int baseX = VwBaseX(s, destX), baseY = VwBaseY(s, destY);
    const AdvMapWorld m = Scratch(w, s);
    ClearScratch(s);
    if (!cell || cell->terrain >= kTerrainCount || !w.sprites->ground[cell->terrain]) return void(++v.undefined);
    DrawTileFrame(v, m, *w.sprites->ground[cell->terrain], int8_t(cell->terrainSprite), 0, 0, 32, 32, 0, 0,
                  cell->flags & 1, (cell->flags >> kGroundFlipVShift) & 1, false);
    VwScale(w, s, baseX, baseY + 8);
}

// advManager::vwDrawRiver GOG 0x5f9220.
// Inlined here: Bitmap16Bit::GetMap GOG 0x4efff0 (the scratch buffer it clears: ClearScratch).
void VwDrawRiver(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                 int destY) {
    if (!VwInMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!PlayerBit(v, w, srcX, srcY, z) && !s.terrains) return;
    if (!cell) return void(++v.undefined);
    const int set = int8_t(cell->river);
    if (!set) return;
    const int baseX = VwBaseX(s, destX), baseY = VwBaseY(s, destY);
    ClearScratch(s);
    if (set < 1 || set > 4 || !w.sprites->river[size_t(set)]) return void(++v.undefined);
    DrawTileFrame(v, Scratch(w, s), *w.sprites->river[size_t(set)], int8_t(cell->riverSprite), 0, 0, 32, 32, 0, 0,
                  (cell->flags >> kRiverFlipHShift) & 1, (cell->flags >> kRiverFlipVShift) & 1,
                  false);
    VwScale(w, s, baseX, baseY + 8);
}

// advManager::vwDrawRoad GOG 0x5f95b0.
// Inlined here: Bitmap16Bit::GetMap GOG 0x4efff0 (the scratch buffer it clears: ClearScratch).
void VwDrawRoad(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                int destY) {
    if (!VwInMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!PlayerBit(v, w, srcX, srcY, z) && !s.terrains) return;
    if (!cell) return void(++v.undefined);
    const int set = int8_t(cell->road);
    if (!set) return;
    const int baseX = VwBaseX(s, destX), baseY = VwBaseY(s, destY);
    ClearScratch(s);
    if (set < 1 || set > 3 || !w.sprites->road[size_t(set)]) return void(++v.undefined);
    DrawTileFrame(v, Scratch(w, s), *w.sprites->road[size_t(set)], int8_t(cell->roadSprite), 0, 0, 32, 32, 0, 0,
                  (cell->flags >> kRoadFlipHShift) & 1, (cell->flags >> kRoadFlipVShift) & 1,
                  false);
    VwScale(w, s, baseX, baseY + 8);
}

// advManager::vwDrawUnderlay GOG 0x5f9ed0.
void VwDrawUnderlay(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                    int destY) {
    if (!VwInMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!PlayerBit(v, w, srcX, srcY, z) && !s.terrains) return;
    if (!cell) return void(++v.undefined);
    const int baseX = VwBaseX(s, destX), baseY = VwBaseY(s, destY);
    ClearScratch(s);
    const AdvMapWorld m = Scratch(w, s);
    bool drewSomething = false;
    for (const map::ObjectDraw& d : cell->draws) {
        ObjectPart p;
        if (!PartOf(v, w, d, p)) continue;
        if (!p.type->flat) continue;
        drewSomething = true;
        VwObjectPart(v, m, p, false, z);
    }
    if (drewSomething) VwScale(w, s, baseX, baseY + 8);
}

// advManager::vwDrawAdvObjShadow GOG 0x5f8be0.
void VwDrawAdvObjShadow(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z,
                        int destX, int destY) {
    if (!VwInMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!cell) return void(++v.undefined);
    const int playerBit = PlayerBit(v, w, srcX, srcY, z);
    const int baseY = VwBaseY(s, destY), baseX = VwBaseX(s, destX);
    std::array<DrawParts, kHeroBoatParts> heroes{}, boats{};
    const bool foundHero = ScanForHeroOrBoat(w, srcX, srcY, z, kObjectHero, heroes);
    const bool foundBoat = ScanForHeroOrBoat(w, srcX, srcY, z, kObjectBoat, boats);
    bool drewSomething = false;
    ClearScratch(s);
    const AdvMapWorld m = Scratch(w, s);
    for (const map::ObjectDraw& d : cell->draws) {
        ObjectPart p;
        if (!PartOf(v, w, d, p)) continue;
        if (!playerBit && (!s.terrains || !Decoration(s, p.type->type))) continue;
        bool bit = false;
        if (!MaskBit(v, p.type->shadow, p, bit)) continue;
        if (!bit || p.type->flat) continue;
        drewSomething = true;
        const int frame = ObjectFrame(v, p);
        if (frame < 0) continue;
        DrawAdvObjShadowFrame(v, m, *p.sprite, frame, (int8_t(p.type->width) - p.cellX - 1) * 32,
                              (int8_t(p.type->height) - p.cellY - 1) * 32, 32, 32, 0, 0);
    }
    if ((destY == 7 || destY == 8) && v.drawCursor && playerBit && destX >= 8 && destX <= 10)
        DrawCursorShadow(v, w, destX - 8, destY - 7);
    if (foundHero && playerBit)
        for (int part = 0; part <= kHeroBoatParts - 1; ++part)
            if (heroes[size_t(part)].valid) {
                drewSomething = true;
                VwHeroPart(v, m, part, heroes[size_t(part)], true);
            }
    if (foundBoat && playerBit)
        for (int part = 0; part <= kHeroBoatParts - 1; ++part)
            if (boats[size_t(part)].valid) {
                drewSomething = true;
                VwBoatPart(v, m, part, boats[size_t(part)], true);
            }
    if (drewSomething) VwScale(w, s, baseX, baseY + 8);
}

// advManager::vwDrawAdvObj GOG 0x5f82e0 (a flagged object's colour: FlagColor -> FindTrigger).
void VwDrawAdvObj(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                  int destY) {
    if (!VwInMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!cell) return void(++v.undefined);
    const int playerBit = PlayerBit(v, w, srcX, srcY, z);
    const int baseX = VwBaseX(s, destX), baseY = VwBaseY(s, destY);
    std::array<DrawParts, kHeroBoatParts> heroes{}, boats{};
    const bool foundHero = ScanForHeroOrBoat(w, srcX, srcY, z, kObjectHero, heroes);
    const bool foundBoat = ScanForHeroOrBoat(w, srcX, srcY, z, kObjectBoat, boats);
    ClearScratch(s);
    const AdvMapWorld m = Scratch(w, s);
    bool drewSomething = false;
    auto cursorRow = [&](int row) {
        if (destX == 8) DrawCursor(v, w, 0, row);
        if (destX == 9) DrawCursor(v, w, 1, row);
        if (destX == 10) DrawCursor(v, w, 2, row);
    };
    if (!cell->draws.empty()) {
        for (int row = 0; row < 6; ++row) {
            for (const map::ObjectDraw& d : cell->draws) {
                if (int8_t(d.layer) != row) continue;
                ObjectPart p;
                if (!PartOf(v, w, d, p)) continue;
                if (!playerBit && (!s.terrains || !Decoration(s, p.type->type))) continue;
                bool bit = false;
                if (!MaskBit(v, p.type->colors, p, bit)) continue;
                if (!bit || p.type->flat) continue;
                drewSomething = true;
                VwObjectPart(v, m, p, HasFlag(p.type->type), z);
            }
            if (foundHero && playerBit) {
                int low, high;
                if (row == 1)
                    low = 0, high = 2;
                else if (row == 2)
                    low = 3, high = 5;
                else
                    continue;
                for (int part = low; part <= high; ++part)
                    if (heroes[size_t(part)].valid) {
                        drewSomething = true;
                        VwHeroPart(v, m, part, heroes[size_t(part)], false);
                    }
            }
            if (foundBoat && playerBit) {
                int low, high;
                if (row == 1)
                    low = 0, high = 2;
                else if (row == 2)
                    low = 3, high = 5;
                else
                    continue;
                for (int part = low; part <= high; ++part)
                    if (boats[size_t(part)].valid) {
                        drewSomething = true;
                        VwBoatPart(v, m, part, boats[size_t(part)], false);
                    }
            }
            if (row == 2 && destY == 7 && v.drawCursor && !w.drawingPuzzle) cursorRow(0);
            if (row == 1 && destY == 8 && v.drawCursor && !w.drawingPuzzle) cursorRow(1);
        }
    } else {
        if (foundHero && playerBit)
            for (int part = 0; part <= kHeroBoatParts - 1; ++part)
                if (heroes[size_t(part)].valid) {
                    drewSomething = true;
                    VwHeroPart(v, m, part, heroes[size_t(part)], false);
                }
        if (foundBoat && playerBit)
            for (int part = 0; part <= kHeroBoatParts - 1; ++part)
                if (boats[size_t(part)].valid) {
                    drewSomething = true;
                    VwBoatPart(v, m, part, boats[size_t(part)], false);
                }
        if (destY == 7 && v.drawCursor && playerBit) cursorRow(0);
        if (destY == 8 && v.drawCursor && playerBit) cursorRow(1);
    }
    if (drewSomething) VwScale(w, s, baseX, baseY + 8);
}

// advManager::vwDrawShroud GOG 0x5f9940 (getMapExtra: MapExtra; the local player: PlayerBit).
// Its getCell(point) is discarded (no effect; the read past the vision words is checked below):
// not ported: advManager::getCell GOG 0x412bd0 of that discarded lookup.
// Inlined here: Bitmap16Bit::GetMap GOG 0x4efff0 (the scratch buffer it clears: ClearScratch).
void VwDrawShroud(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                  int destY) {
    if (srcX < 0 || srcY < 0 || srcX >= w.mapWidth) return;
    if (srcY >= w.mapHeight && !w.completeDrawAllCells) return;
    if (srcY >= w.mapHeight) {
        // All cells: the row below the map reads the vision words of the next level, or past them.
        const size_t idx = (size_t(z) * size_t(w.mapHeight) + size_t(srcY)) * size_t(w.mapWidth) + size_t(srcX);
        if (idx * 2 + 1 >= w.game->map.map.body.tileVision.size()) return void(++v.undefined);
    }
    if (!PlayerBit(v, w, srcX, srcY, z) && !s.terrains) return;
    const int baseX = VwBaseX(s, destX), baseY = VwBaseY(s, destY);
    int lookup = 0;
    bool hflip = false;
    bool drawShroud;
    if (!w.completeDrawAllCells && (Seen(v, w, srcX, srcY, z) || w.drawingPuzzle)) {
        drawShroud = false;
    } else {
        drawShroud = true;
        lookup = w.completeDrawAllCells ? 0 : CloudLookup(v, w, srcX, srcY, z);
        if (!lookup) {
            ClearScratch(s);
            if (!w.sprites->star) return void(++v.undefined);
            DrawShroudFrame(v, Scratch(w, s), *w.sprites->star, ((srcX * 85 ^ srcY * 85) / 64) & 3, 0, 0, 32, 32, 0, 0,
                            false);
            VwScale(w, s, baseX, baseY + 8);
            return;
        }
        if (lookup >= 100) {
            hflip = true;
            lookup -= 100;
        }
        if ((lookup == 1 || lookup == 5) && (srcX & 1)) ++lookup;
        if (lookup == 3 && (srcY & 1)) lookup = 4;
    }
    if (w.drawingPuzzle) return;
    if (!drawShroud) return;
    ClearScratch(s);
    if (!w.sprites->cloud) return void(++v.undefined);
    DrawShroudFrame(v, Scratch(w, s), *w.sprites->cloud, lookup - 1, 0, 0, 32, 32, 0, 0, hflip);
    VwScale(w, s, baseX, baseY + 8);
}

// advManager::vwDrawSymbols GOG 0x5f80e0.
void VwDrawSymbols(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                   int destY) {
    if (!VwInMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!cell) return void(++v.undefined);
    if (!(cell->flags & kCellTrigger)) return;
    const bool explored = Seen(v, w, srcX, srcY, z) != 0;
    const int baseX = VwBaseX(s, destX), baseY = VwBaseY(s, destY);
    switch (cell->objectType) {
    case kObjectArtifact:
    case Raw(ObjectType::RandomArt): case Raw(ObjectType::RandomTreasureArt): case Raw(ObjectType::RandomMinorArt):
    case Raw(ObjectType::RandomMajorArt): case Raw(ObjectType::RandomRelicArt):
        if (s.viewArtifacts || explored) VwDrawSprite(v, w, s, *cell, 2, baseX, baseY + 8);
        break;
    case kObjectHero:
    case kObjectRandomHero:
        if (s.viewHeroes || explored) VwDrawSprite(v, w, s, *cell, 1, baseX, baseY + 8);
        break;
    case kObjectMine:
        if (s.viewMines || explored) VwDrawSprite(v, w, s, *cell, cell->objectSubtype + 5, baseX, baseY + 8);
        break;
    case kObjectRandomResource:
    case kObjectResource:
        if (s.viewResources || explored) VwDrawSprite(v, w, s, *cell, cell->objectSubtype + 12, baseX, baseY + 8);
        break;
    case kObjectRandomTown:
    case kObjectTown:
        if (s.viewTowns || explored) VwDrawSprite(v, w, s, *cell, 0, baseX, baseY + 8);
        break;
    // SoD_SP (0x5f857f and its writes into the switch's tables): the monoliths and the subterranean gates, shown as the
    // artifacts are.
    case Raw(ObjectType::MonolithOneWayEntrance):
    case Raw(ObjectType::MonolithTwoWay):
    case Raw(ObjectType::SubterraneanGate):
        if (mod::SodSpLoaded() && (s.viewArtifacts || explored))
            VwDrawSprite(v, w, s, *cell, cell->objectType == Raw(ObjectType::SubterraneanGate) ? 4 : 3, baseX, baseY + 8);
        break;
    }
}

// advManager::vwCompleteDraw GOG 0x5fc4c0.
void VwCompleteDraw(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int startX, int startY, int z,
                    int drawwidth, int drawheight) {
    w.screen->FillRect(8, 8, 592 + w.layout.dx, 544 + w.layout.dy, 0);
    using Pass = void (*)(AdvMapView&, const AdvMapWorld&, const ViewWorldState&, int, int, int, int, int);
    auto pass = [&](Pass f) {
        for (int row = -1; row <= drawheight; row++)
            for (int col = -1; col <= drawwidth; col++) f(v, w, s, startX + col, startY + row, z, col, row);
    };
    pass(&VwDrawGround);
    pass(&VwDrawRiver);
    pass(&VwDrawRoad);
    pass(&VwDrawUnderlay);
    pass(&VwDrawAdvObjShadow);
    pass(&VwDrawAdvObj);
    if (!s.terrains) pass(&VwDrawShroud);
    pass(&VwDrawSymbols);
    DrawAdventureMapGems(w);
}

}  // namespace h3::ui::advmap
