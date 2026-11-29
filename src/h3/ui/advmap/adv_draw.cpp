#include "h3/ui/advmap/adv_view.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "h3/content/ids.h"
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

// The view's drawing area: x 8..600, y 0..544 of the cells, drawn 8 pixels lower.
struct CellClip {
    int baseX = 0, baseY = 0, tilex = 0, tiley = 0, tilew = 32, tileh = 32;
};

// The clipping every pass repeats; false: nothing of the cell is in the view.
bool Clip(const AdvMapView& v, int destX, int destY, int yOffset, CellClip& c) {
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
    if (c.baseX + c.tilew > 600) c.tilew = 600 - c.baseX;
    if (c.baseY + c.tileh > 544) c.tileh = 544 - c.baseY;
    return true;
}

bool Visible(const CellClip& c) { return c.tilew > 0 && c.tileh > 0; }

bool InMap(const AdvMapWorld& w, int x, int y) { return x >= 0 && y >= 0 && x < w.mapWidth && y < w.mapHeight; }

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

bool ScanForHeroOrBoat(const AdvMapWorld& w, int srcX, int srcY, int z, int32_t type, std::array<DrawParts, kHeroBoatParts>& parts) {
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

void DrawHeroPart(AdvMapView& v, const AdvMapWorld& w, int part, const DrawParts& dp, const CellClip& c, bool shadow) {
    const game::HeroState* h = HeroById(w, dp.id);
    if (!h) return void(++v.undefined);
    const int heroCellY = part % 3, heroCellX = part / 3;
    const int sx = c.tilex + (3 - heroCellY - 1) * 32;
    const int sy = c.tiley + (2 - heroCellX - 1) * 32;
    const int seq = StandSequence(int8_t(h->unk47));
    const bool hflip = uint8_t(h->unk47) > 4;
    const AdvMapSprites& s = *w.sprites;
    if (h->flags & kHeroInBoat) {
        if (shadow && (h->owner < 0 || h->owner >= kPlayerCount)) return;
        const map::Boat* b = HeroBoat(w, h->id, true);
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

void DrawBoatPart(AdvMapView& v, const AdvMapWorld& w, int part, const DrawParts& dp, const CellClip& c, bool shadow) {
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
               const std::array<DrawParts, kHeroBoatParts>& boats, int low, int high, const CellClip& c, bool shadow) {
    for (int part = low; part <= high; ++part) {
        if (heroes[size_t(part)].valid) DrawHeroPart(v, w, part, heroes[size_t(part)], c, shadow);
        if (boats[size_t(part)].valid) DrawBoatPart(v, w, part, boats[size_t(part)], c, shadow);
    }
}

// The cursor's cells: view columns 8..10 of rows 7 and 8.
void CursorAt(AdvMapView& v, const AdvMapWorld& w, int destX, int destY, bool shadow) {
    if (!v.drawCursor || w.drawingPuzzle) return;
    const int row = destY == 7 ? 0 : 1;
    if (destX < 8 || destX > 10) return;
    if (shadow)
        DrawCursorShadow(v, w, destX - 8, row);
    else
        DrawCursor(v, w, destX - 8, row);
}

}  // namespace

Point Point::Make(int x, int y, int z) {
    Point p;
    p.x = int16_t(int16_t(uint16_t(x) << 6) >> 6);
    p.y = int16_t(int16_t(uint16_t(y) << 6) >> 6);
    p.z = int16_t(int16_t(uint16_t(z) << 12) >> 12);
    return p;
}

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

void DrawGround(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    CellClip c;
    Clip(v, destX, destY, 0, c);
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
    if (frame == -1) frame = (srcX + 16) % 4 + 4 * ((srcY + 16) % 4);
    if (!w.sprites->border) return void(++v.undefined);
    DrawTileFrame(v, w, *w.sprites->border, frame, c.tilex, c.tiley, c.tilew, c.tileh, c.baseX, c.baseY + 8, false,
                  false, false);
}

void DrawRiver(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    if (!InMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!cell) return void(++v.undefined);
    const int set = int8_t(cell->river);
    if (!set) return;
    CellClip c;
    Clip(v, destX, destY, 0, c);
    if (!Visible(c)) return;
    if (set < 1 || set > 4 || !w.sprites->river[size_t(set)]) return void(++v.undefined);
    DrawTileFrame(v, w, *w.sprites->river[size_t(set)], int8_t(cell->riverSprite), c.tilex, c.tiley, c.tilew, c.tileh,
                  c.baseX, c.baseY + 8, (cell->flags >> kRiverFlipHShift) & 1, (cell->flags >> kRiverFlipVShift) & 1,
                  false);
}

void DrawRoad(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    if (!InMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!cell) return void(++v.undefined);
    const int set = int8_t(cell->road);
    if (!set) return;
    CellClip c;
    Clip(v, destX, destY, 16, c);
    if (srcY == w.mapHeight - 1) c.tileh -= 16;
    if (!Visible(c)) return;
    if (set < 1 || set > 3 || !w.sprites->road[size_t(set)]) return void(++v.undefined);
    DrawTileFrame(v, w, *w.sprites->road[size_t(set)], int8_t(cell->roadSprite), c.tilex, c.tiley, c.tilew, c.tileh,
                  c.baseX, c.baseY + 8, (cell->flags >> kRoadFlipHShift) & 1, (cell->flags >> kRoadFlipVShift) & 1,
                  false);
}

void DrawUnderlay(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    if (!InMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!cell) return void(++v.undefined);
    CellClip c;
    Clip(v, destX, destY, 0, c);
    if (!Visible(c)) return;
    for (const map::ObjectDraw& d : cell->draws) {
        ObjectPart p;
        if (!PartOf(v, w, d, p)) continue;
        if (!p.type->flat) continue;
        DrawObjectPart(v, w, p, c, HasFlag(p.type->type), z);
    }
}

void DrawAdvObjShadow(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    if (!InMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!cell) return void(++v.undefined);
    CellClip c;
    Clip(v, destX, destY, 0, c);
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
    if (destY == 7 || destY == 8) CursorAt(v, w, destX, destY, true);
    if (foundHero || foundBoat) DrawFoundParts(v, w, heroes, boats, 0, 5, c, true);
}

void DrawAdvObj(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    if (!InMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOf(w, srcX, srcY, z);
    if (!cell) return void(++v.undefined);
    CellClip c;
    Clip(v, destX, destY, 0, c);
    if (!Visible(c)) return;
    std::array<DrawParts, kHeroBoatParts> heroes{}, boats{};
    const bool foundHero = ScanForHeroOrBoat(w, srcX, srcY, z, kObjectHero, heroes);
    const bool foundBoat = ScanForHeroOrBoat(w, srcX, srcY, z, kObjectBoat, boats);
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
                    DrawFoundParts(v, w, heroes, boats, 0, 2, c, false);
                else if (row == 2)
                    DrawFoundParts(v, w, heroes, boats, 3, 5, c, false);
                else
                    continue;
            }
            if (row == 2 && destY == 7)
                CursorAt(v, w, destX, destY, false);
            else if (row == 1 && destY == 8)
                CursorAt(v, w, destX, destY, false);
        }
        return;
    }
    if (foundHero || foundBoat) DrawFoundParts(v, w, heroes, boats, 0, 5, c, false);
    if (destY == 7 || destY == 8) CursorAt(v, w, destX, destY, false);
}

void DrawArrowShadow(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    if (!InMap(w, srcX, srcY)) return;
    const int arrow = RouteAt(v, w, srcX, srcY, z);
    if (!arrow) return;
    CellClip c;
    Clip(v, destX, destY, 0, c);
    if (!Visible(c)) return;
    if (!w.sprites->arrow) return void(++v.undefined);
    DrawTileFrame(v, w, *w.sprites->arrow, arrow - 1, c.tilex, c.tiley, c.tilew, c.tileh, c.baseX, c.baseY + 8, false,
                  false, true);
}

void DrawArrow(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    if (!InMap(w, srcX, srcY)) return;
    const int arrow = RouteAt(v, w, srcX, srcY, z);
    if (!arrow) return;
    CellClip c;
    Clip(v, destX, destY, 0, c);
    if (!Visible(c)) return;
    if (!w.sprites->arrow) return void(++v.undefined);
    DrawTileFrame(v, w, *w.sprites->arrow, arrow - 1, c.tilex, c.tiley, c.tilew, c.tileh, c.baseX, c.baseY + 8, false,
                  false, false);
}

int CloudLookup(const AdvMapWorld& w, int srcX, int srcY, int z) {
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
        if (!(lookup & n.bit) && !(MapExtra(w, srcX + n.dx, srcY + n.dy, z) & w.visibilityBit)) lookup |= n.bit;
    return w.cloudType[lookup];
}

void DrawShroud(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY) {
    if (srcX < 0 || srcY < 0 || srcX >= w.mapWidth) return;
    if (srcY >= w.mapHeight && !w.completeDrawAllCells) return;
    CellClip c;
    Clip(v, destX, destY, 0, c);
    if (!Visible(c)) return;
    if (!w.completeDrawAllCells && (MapExtra(w, srcX, srcY, z) & w.visibilityBit)) return;
    if (!w.completeDrawAllCells) {
        int lookup = CloudLookup(w, srcX, srcY, z);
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

void DrawCursor(AdvMapView& v, const AdvMapWorld& w, int cellX, int cellY) {
    if (!w.completeDrawEnabled || w.specialHideCursor) return;
    const int refX = (cellX + 8) * 32, refY = cellY * 32 + 232;
    const game::HeroState* h = HeroById(w, w.currentHero);
    if (!h) return;
    const bool hflip = uint8_t(h->unk47) > 4;
    const AdvMapSprites& s = *w.sprites;
    const int sx = cellX * 32, sy = cellY * 32;
    if (h->flags & kHeroInBoat) {
        const map::Boat* b = HeroBoat(w, h->id, true);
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

void DrawCursorShadow(AdvMapView& v, const AdvMapWorld& w, int cellX, int cellY) {
    if (!w.completeDrawEnabled || w.specialHideCursor) return;
    const int refX = (cellX + 8) * 32, refY = cellY * 32 + 232;
    const game::HeroState* h = HeroById(w, w.currentHero);
    if (!h) return;
    const bool hflip = uint8_t(h->unk47) > 4;
    const AdvMapSprites& s = *w.sprites;
    if (h->flags & kHeroInBoat) {
        const map::Boat* b = HeroBoat(w, h->id, true);
        if (!b || uint8_t(b->subtype) >= kBoatTypeCount) return void(++v.undefined);
        DrawHeroShadowChecked(v, w, s.boats[b->subtype], v.cursorSequence, v.cursorFrameCount, cellX * 32, cellY * 32,
                              32, 32, refX, refY, hflip);
    } else {
        if (h->heroClass < 0 || h->heroClass >= kHeroClassCount) return void(++v.undefined);
        DrawHeroShadowChecked(v, w, s.heroes[size_t(h->heroClass)], v.cursorSequence, v.cursorFrameCount, cellX * 32,
                              cellY * 32, 32, 32, refX, refY, hflip);
    }
}

void DrawCursorAlpha(AdvMapView& v, const AdvMapWorld& w) {
    if (!w.completeDrawEnabled || w.specialHideCursor) return;
    int refX = 256, refY = 232, clipx = 0, clipy = 0, rightClip = 0, bottomClip = 0;
    if (v.radarOrigin.x + 8 < 0) {
        clipx = std::abs((v.radarOrigin.x + 8) * 32) + v.scrollX;
        refX += clipx;
    }
    if (v.radarOrigin.x + 11 >= w.mapWidth) rightClip = std::abs((w.mapWidth - v.radarOrigin.x - 11) * 32);
    if (v.radarOrigin.y + 7 < 0) {
        clipy = std::abs((v.radarOrigin.y + 7) * 32) + v.scrollY;
        refY += clipy;
    }
    if (v.radarOrigin.y + 9 >= w.mapHeight) bottomClip = std::abs((w.mapHeight - v.radarOrigin.y - 9) * 32);
    const game::HeroState* h = HeroById(w, w.currentHero);
    if (!h) return void(++v.undefined);  // the original dereferences the null hero
    const bool hflip = uint8_t(h->unk47) > 4;
    const AdvMapSprites& s = *w.sprites;
    const int sw = 96 - rightClip - clipx, sh = 64 - bottomClip - clipy;
    if (h->owner < 0 || h->owner >= kPlayerCount) return void(++v.undefined);
    if (h->flags & kHeroInBoat) {
        const map::Boat* b = HeroBoat(w, h->id, true);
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
    if (v.heroMoving)
        v.cursorFrameCount = (v.cursorFrameCount + 1) % 8;  // the walk sample's switch at frame 0 is the host's
    else
        v.cursorFrameCount = 0;
}

void DrawAdventureMapGems(const AdvMapWorld& w) {
    static const int kAt[4][2] = {{6, 6}, {556, 6}, {6, 508}, {556, 508}};
    for (int i = 0; i < 4; ++i)
        if (const res::Def* d = w.sprites->gems[size_t(i)])
            SpriteDraw(*d, w.blend, 0, w.localPlayer, 0, 0, 46, 46, *w.screen, kAt[i][0], kAt[i][1], false, true);
}

void CompleteDraw(AdvMapView& v, const AdvMapWorld& w, int startX, int startY, int z, bool forceDraw,
                  bool updateBottomView) {
    if (w.pollSound) w.pollSound();
    if (!forceDraw && !w.completeDrawEnabled && !w.remoteOn) return;
    if (w.remoteOn && w.netPopupBlocks && w.netPopupBlocks()) return;
    if (w.completeDrawAllCells) startX = startY = 0;
    v.cursorDrawn = 0;
    using Pass = void (*)(AdvMapView&, const AdvMapWorld&, int, int, int, int, int);
    auto pass = [&](Pass f) {
        for (int y = -1; y <= 17; ++y)
            for (int x = -1; x <= 19; ++x) f(v, w, startX + x, startY + y, z, x, y);
    };
    pass(&DrawGround);
    if (!w.drawingPuzzle) {
        pass(&DrawRiver);
        pass(&DrawRoad);
        pass(&DrawUnderlay);
    }
    pass(&DrawAdvObjShadow);
    if (v.showRoute && !w.drawingPuzzle) pass(&DrawArrowShadow);
    pass(&DrawAdvObj);
    if (v.showRoute && !w.drawingPuzzle) pass(&DrawArrow);
    if (w.currentHero == -1) v.drawCursor = 0;
    if (v.drawCursor) DrawCursorAlpha(v, w);
    if (!w.drawingPuzzle) pass(&DrawShroud);
    DrawAdventureMapGems(w);
    if (v.debugShowFps && w.showFps) w.showFps();
    if (w.pollSound) w.pollSound();
    if (!w.drawingPuzzle && w.drawChat) w.drawChat();
    if (updateBottomView && w.updateBottomView) w.updateBottomView();
}

void CompleteDraw(AdvMapView& v, const AdvMapWorld& w, bool forceDraw) {
    CompleteDraw(v, w, v.radarOrigin.x, v.radarOrigin.y, v.radarOrigin.z, forceDraw, true);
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
    std::memset(b.Map(0, 0), 0, size_t(b.Height()) * size_t(b.Pitch()));
}

// vwClipScaleToScreenBuffer: the copy for a cell that reaches past the frame's inside (x 8..600, y 8..552). The source
// row is the one the previous drawn row left (row 0 first, then scaleLine[y - 1]): the original advances it at the
// end of each row, and skipped rows leave both rows where they were.
void VwClipScale(const AdvMapWorld& w, const ViewWorldState& s, int destX, int destY) {
    if (destX + s.scale < 8 || destX >= 600) return;
    if (destY + s.scale < 8 || destY >= 552) return;
    Bitmap16& mem = *s.memoryBuffer;
    Bitmap16& screen = *w.screen;
    const int mwidth = mem.Width(), swidth = screen.Width();
    int screenX = destX, screenY = destY;
    if (screenX < 8)
        screenX = 8;
    else if (screenX > 600)
        screenX = 600;
    if (screenY < 8)
        screenY = 8;
    else if (screenY > 552)
        screenY = 552;
    uint16_t* screenLine = screen.Map(screenX, screenY);
    const uint16_t* sourceLine = mem.Map(0, 0);
    for (int y = 0; y < s.scale; ++y) {
        if (destY + y < 8 || destY + y >= 552) continue;
        uint16_t* out = screenLine;
        for (int x = 0; x < s.scale; ++x) {
            if (destX + x >= 8 && destX + x < 600) {
                const uint16_t pixel = sourceLine[s.scaleLine[size_t(x)]];
                if (pixel) *out = pixel;
                ++out;
            }
        }
        sourceLine = mem.Map(0, 0) + mwidth * s.scaleLine[size_t(y)];
        screenLine += swidth;
    }
}

// vwScaleToScreenBuffer: the scratch cell at scale x scale pixels onto the screen, colour 0 transparent.
void VwScale(const AdvMapWorld& w, const ViewWorldState& s, int destX, int destY) {
    if (destX < 8 || destX + s.scale >= 600 || destY < 8 || destY + s.scale >= 552) {
        VwClipScale(w, s, destX, destY);
        return;
    }
    Bitmap16& mem = *s.memoryBuffer;
    Bitmap16& screen = *w.screen;
    const int mwidth = mem.Width(), swidth = screen.Width();
    uint16_t* screenLine = screen.Map(destX, destY);
    const uint16_t* sourceLine = mem.Map(0, 0);
    for (int y = 0; y < s.scale; ++y) {
        uint16_t* out = screenLine;
        for (int x = 0; x < s.scale; ++x) {
            const uint16_t pixel = sourceLine[s.scaleLine[size_t(x)]];
            if (pixel) *out = pixel;
            ++out;
        }
        sourceLine = mem.Map(0, 0) + mwidth * s.scaleLine[size_t(y)];
        screenLine += swidth;
    }
}

int VwBaseX(const ViewWorldState& s, int destX) { return destX * s.scale + s.centerOffsetW; }
int VwBaseY(const ViewWorldState& s, int destY) { return destY * s.scale + s.centerOffsetH; }

// The local player's vision bit of the cell (1 << getLocalPlayerGamePos & getMapExtra).
int PlayerBit(const AdvMapWorld& w, int srcX, int srcY, int z) {
    return (1 << w.localPlayer) & MapExtra(w, srcX, srcY, z);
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

// vwDrawSprite: a symbol of VWsymbol.def in the owner's colour row (19 frames a row; row 8 for no owner), clipped
// to the frame's inside, the destination left where it was.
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
    if (baseX + tilew > 600) tilew = 600 - baseX;
    if (baseY + tileh > 544) tileh = 544 - baseY;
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
    SpriteDraw(*s.icons, w.blend, 0, frame, tilex, tiley, tilew, tileh, *w.screen, drawX, drawY, false, true);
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
    out.viewableWidth = 608 / s.scale;
    out.viewableHeight = 544 / s.scale;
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
    s.centerOffsetW = (608 - out.viewableWidth * s.scale) >> 1;
    s.centerOffsetH = (544 - out.viewableHeight * s.scale) >> 1;
}

void VwDrawGround(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                  int destY) {
    if (!VwInMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!PlayerBit(w, srcX, srcY, z) && !s.terrains) return;
    const int baseX = VwBaseX(s, destX), baseY = VwBaseY(s, destY);
    const AdvMapWorld m = Scratch(w, s);
    ClearScratch(s);
    if (!cell || cell->terrain >= kTerrainCount || !w.sprites->ground[cell->terrain]) return void(++v.undefined);
    DrawTileFrame(v, m, *w.sprites->ground[cell->terrain], int8_t(cell->terrainSprite), 0, 0, 32, 32, 0, 0,
                  cell->flags & 1, (cell->flags >> kGroundFlipVShift) & 1, false);
    VwScale(w, s, baseX, baseY + 8);
}

void VwDrawRiver(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                 int destY) {
    if (!VwInMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!PlayerBit(w, srcX, srcY, z) && !s.terrains) return;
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

void VwDrawRoad(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                int destY) {
    if (!VwInMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!PlayerBit(w, srcX, srcY, z) && !s.terrains) return;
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

void VwDrawUnderlay(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                    int destY) {
    if (!VwInMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!PlayerBit(w, srcX, srcY, z) && !s.terrains) return;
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

void VwDrawAdvObjShadow(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z,
                        int destX, int destY) {
    if (!VwInMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!cell) return void(++v.undefined);
    const int playerBit = PlayerBit(w, srcX, srcY, z);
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

void VwDrawAdvObj(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                  int destY) {
    if (!VwInMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!cell) return void(++v.undefined);
    const int playerBit = PlayerBit(w, srcX, srcY, z);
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

void VwDrawShroud(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                  int destY) {
    if (srcX < 0 || srcY < 0 || srcX >= w.mapWidth) return;
    if (srcY >= w.mapHeight && !w.completeDrawAllCells) return;
    if (srcY >= w.mapHeight) {
        // All cells: the row below the map reads the vision words of the next level, or past them.
        const size_t idx = (size_t(z) * size_t(w.mapHeight) + size_t(srcY)) * size_t(w.mapWidth) + size_t(srcX);
        if (idx * 2 + 1 >= w.game->map.map.body.tileVision.size()) return void(++v.undefined);
    }
    if (!PlayerBit(w, srcX, srcY, z) && !s.terrains) return;
    const int baseX = VwBaseX(s, destX), baseY = VwBaseY(s, destY);
    int lookup = 0;
    bool hflip = false;
    bool drawShroud;
    if (!w.completeDrawAllCells && ((MapExtra(w, srcX, srcY, z) & w.visibilityBit) || w.drawingPuzzle)) {
        drawShroud = false;
    } else {
        drawShroud = true;
        lookup = w.completeDrawAllCells ? 0 : CloudLookup(w, srcX, srcY, z);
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

void VwDrawSymbols(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                   int destY) {
    if (!VwInMap(w, srcX, srcY)) return;
    const map::MapCell* cell = CellOfPoint(w, Point::Make(srcX, srcY, z));
    if (!cell) return void(++v.undefined);
    if (!(cell->flags & kCellTrigger)) return;
    const bool explored = (MapExtra(w, srcX, srcY, z) & w.visibilityBit) != 0;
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
    }
}

void VwCompleteDraw(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int startX, int startY, int z,
                    int drawwidth, int drawheight) {
    w.screen->FillRect(8, 8, 592, 544, 0);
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
