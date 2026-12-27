#include "h3/map/h3m_place.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <optional>

#include "h3/map/map_ids.h"
#include "h3/mod/options.h"
#include "h3/res/def.h"

namespace h3::map {

namespace {

using O = content::ObjectType;
using content::Raw;

constexpr int32_t kBoat = Raw(O::Boat), kEvent = Raw(O::Event), kHero = Raw(O::Hero), kGrail = Raw(O::Grail),
                  kRandomHero = Raw(O::RandomHero), kShipyard = Raw(O::Shipyard), kHole = Raw(O::Hole),
                  kHeroPlaceholder = Raw(O::HeroPlaceholder);

// bitset<48>::test(47 − (dy·8 + dx)) of a template mask: the cell dx columns left of and dy rows above the bottom right
// corner (byte 5 − dy, bit 7 − dx of the file's mask). The callers pass dy·8 + dx in 0..47 only (Fits).
bool MaskBit(uint64_t mask, int32_t dx, int32_t dy) {
    return (mask >> (kTemplateMaskCells - 1 - (dy * kTemplateMaskWidth + dx))) & 1;
}

// The same for an ObjectDraw's tile byte: dy and dx are its high and low nibbles read as signed (SAR). A save's draw
// records are loaded raw, so the bit index 47 − (dy·8 + dx) can leave 0..47: there bitset<48>::test throws
// out_of_range (`cmp esi,30h; jb`, else _Xran GOG 0x41b410) and the game dies - nullopt (ADV-F08).
std::optional<bool> TileBit(uint64_t mask, uint8_t tile) {
    const int32_t dy = int8_t(tile) >> 4, dx = int8_t(uint8_t(tile << 4)) >> 4;
    const uint32_t pos = uint32_t(kTemplateMaskCells - 1 - (dy * kTemplateMaskWidth + dx));
    if (pos >= uint32_t(kTemplateMaskCells)) return std::nullopt;
    return MaskBit(mask, dx, dy);
}

// Width and height (signed bytes) inside the 8×6 mask. With more, bitset<48>::test throws out_of_range (_Xran
// 0x41b370) or the 48-byte height map overflows.
bool Fits(const ObjectTemplate& t) {
    return int8_t(t.width) <= kTemplateMaskWidth && int8_t(t.height) <= kTemplateMaskHeight;
}

// game::hasFlag 0x40fc00 (0x40fd00): the objects that can carry a player's flag (a byte table over types 17..98).
bool Flaggable(int32_t type) {
    switch (type) {
    case Raw(O::CreatureGenerator1):
    case Raw(O::CreatureGenerator4):
    case Raw(O::Garrison):
    case Raw(O::Lighthouse):
    case Raw(O::Mine):
    case Raw(O::RandomTown):
    case Raw(O::Shipyard):
    case Raw(O::Town): return true;
    default: return false;
    }
}

// NewfullMap::generateHeightMap 0x5056b0 (0x5053a0)(obj, heights): the object's height in each cell of its template,
// heights[dx·6 + dy]; all zero for a flat template. In every column the height starts at 1 at the bottom and grows by
// one per row; a blocked cell above a passable one starts again at 1, and a passable cell whose right neighbour is
// blocked takes the neighbour's height. (RUS has JBE where ENG has JLE in the "dy > 0" test: the same for dy ≥ 0.)
void GenerateHeightMap(const ObjectTemplate& t, int8_t heights[kTemplateMaskCells]) {
    std::memset(heights, 0, kTemplateMaskCells);
    if (t.flat) return;
    const int32_t w = int8_t(t.width), h = int8_t(t.height);
    for (int32_t dx = 0; dx < w; ++dx) {
        int32_t v = 1;
        for (int32_t dy = 0; dy < h; ++dy) {
            if (dy > 0 && !MaskBit(t.passability, dx, dy) && MaskBit(t.passability, dx, dy - 1)) v = 1;
            if (dx > 0 && MaskBit(t.passability, dx, dy) && !MaskBit(t.passability, dx - 1, dy))
                v = heights[(dx - 1) * kTemplateMaskHeight + dy];
            heights[dx * kTemplateMaskHeight + dy] = int8_t(v);
            ++v;
        }
    }
}

struct Rect {
    int32_t left, top, right, bottom;
};

// USER32 IntersectRect (the import [0x63a31c]): all zero when either rectangle is empty or they do not overlap.
Rect Intersect(const Rect& a, const Rect& b) {
    if (a.left >= a.right || a.top >= a.bottom || b.left >= b.right || b.top >= b.bottom || a.left >= b.right ||
        b.left >= a.right || a.top >= b.bottom || b.top >= a.bottom)
        return {0, 0, 0, 0};
    return {std::max(a.left, b.left), std::max(a.top, b.top), std::min(a.right, b.right), std::min(a.bottom, b.bottom)};
}

// The cells an object's template covers on the map: [x − width + 1, x] × [y − height + 1, y] as a RECT.
Rect Footprint(const MapObject& o, const ObjectTemplate& t) {
    return {o.x - int8_t(t.width) + 1, o.y - int8_t(t.height) + 1, o.x + 1, o.y + 1};
}

MapCell* CellAt(MapBody& m, int64_t index) {
    return index >= 0 && index < int64_t(m.cells.size()) ? &m.cells[size_t(index)] : nullptr;
}

// H3MainSetup::DrawItem 0x505880 (0x505570)(cell, draw): inserts the record into the cell's drawing list. Going back
// from the end, the record goes right after the first record that has a lower layer, or the same layer and nowhere in
// the overlap of the two objects' footprints (clamped to the map) a height above the new object's height there; if
// there is none, at the front. The new object's height map is computed anew for every call.
int DrawItem(MapCell& c, const ObjectDraw& d, const MapObjects& s, const PlaceContext& ctx) {
    const std::vector<ObjectTemplate>& templates = s.templates;
    const MapObject& o = s.objects[d.object];
    const ObjectTemplate& t = templates[o.templateIndex];
    int8_t heights[kTemplateMaskCells];
    GenerateHeightMap(t, heights);
    MapBody& m = *ctx.body;
    size_t it = c.draws.size();
    while (it != 0) {
        const ObjectDraw prev = c.draws[it - 1];
        if (int8_t(d.layer) > int8_t(prev.layer)) break;
        if (d.layer == prev.layer) {
            const MapObject& po = s.objects[prev.object];
            Rect r = Intersect(Footprint(o, t), Footprint(po, templates[po.templateIndex]));
            r.left = std::max(r.left, 0);
            r.top = std::max(r.top, 0);
            r.right = std::min(r.right, ctx.mapWidth);
            r.bottom = std::min(r.bottom, ctx.mapHeight);
            bool higher = false;  // the earlier object is higher than the new one somewhere in the overlap
            for (int32_t x = r.left; x < r.right && !higher; ++x)
                for (int32_t y = r.top; y < r.bottom; ++y) {
                    // The earlier object's record in that cell (on the new object's level); the original searches
                    // without an end check.
                    const MapCell* oc = CellAt(m, (int64_t(o.z) * m.size + y) * m.size + x);
                    if (!oc) return kNotReproduced;
                    auto f = std::find_if(oc->draws.begin(), oc->draws.end(),
                                          [&](const ObjectDraw& e) { return e.object == prev.object; });
                    if (f == oc->draws.end()) return kNotReproduced;
                    if (int8_t(f->layer) > heights[(o.x - x) * kTemplateMaskHeight + (o.y - y)]) {
                        higher = true;
                        break;
                    }
                }
            if (!higher) break;
        }
        --it;
    }
    c.draws.insert(c.draws.begin() + ptrdiff_t(it), d);
    return 0;
}

// The object a cell shows: drawn object index, type, subtype and (with flag) the object's data.
void TakeObject(MapCell& c, const ObjectDraw& d, const MapObject& o, const ObjectTemplate& t, uint8_t flag) {
    c.drawnObject = d.object;
    c.objectType = t.type;
    c.objectSubtype = int16_t(t.subtype);
    if (flag) c.setup = o.setup;
}

// NewfullMap::calcCellExtra 0x505c60 (0x505950)(cell, flag).
int CalcCellExtra(MapCell& c, uint8_t flag, MapObjects& s) {
    const std::vector<ObjectTemplate>& templates = s.templates;
    for (const ObjectDraw& d : c.draws) {  // every record's DEF is read below (NULL: the original crashes)
        const uint16_t ti = s.objects[d.object].templateIndex;
        if (ti >= s.templateDefs.size() || !s.templateDefs[ti]) return kNotReproduced;
    }
    // With flag the cell's data goes back into the object it showed so far (index checked: signed ≥ 0, below the count).
    if (flag && int16_t(c.drawnObject) >= 0 && size_t(int16_t(c.drawnObject)) < s.objects.size())
        s.objects[size_t(int16_t(c.drawnObject))].setup = c.setup;
    c.flags &= kCellFlagsAll & ~kCellBlocked;
    c.drawnObject = 0xFFFF;
    if (c.terrain == kTerrainRock) c.flags |= kCellBlocked;
    c.objectType = 0;
    c.flags = uint16_t((c.flags & (kCellFlagsAll & ~kCellEntrance)) | kCellCanDig);  // also on rock
    if ((c.flags & kCellCoast) && c.terrain != kTerrainWater) c.objectType = kCoastObject;
    // Animated (never cleared here): an object whose DEF's group 0 is active and has more than one frame.
    for (size_t k = c.draws.size(); k-- > 0;) {
        const res::Def& def = *s.templateDefs[s.objects[c.draws[k].object].templateIndex];
        if (!def.groups.empty() && def.groups[0].active && def.groups[0].frames.size() > 1) c.flags |= kCellAnimated;
    }
    // From the top of the drawing list down: an entrance, then a blocked cell of an object that can carry a flag, then
    // any blocked cell, then a hole.
    for (size_t k = c.draws.size(); k-- > 0;) {
        const ObjectDraw& d = c.draws[k];
        const MapObject& o = s.objects[d.object];
        const ObjectTemplate& t = templates[o.templateIndex];
        const std::optional<bool> entrance = TileBit(t.entrances, d.tile);  // the trigger test (GOG 0x505758)
        if (!entrance) return kNotReproduced;
        if (*entrance) {
            const int16_t subtype = c.objectSubtype;
            TakeObject(c, d, o, t, flag);
            // HD+ (LoHook 0x505e15, handler 0x0109d750): without flag the entrance keeps the cell's subtype too.
            if (!flag && mod::HdMapRules()) c.objectSubtype = subtype;
            c.flags |= kCellEntrance;
            return 0;
        }
    }
    for (int pass = 0; pass < 2; ++pass)
        for (size_t k = c.draws.size(); k-- > 0;) {
            const ObjectDraw& d = c.draws[k];
            const MapObject& o = s.objects[d.object];
            const ObjectTemplate& t = templates[o.templateIndex];
            if (pass == 0 && !Flaggable(t.type)) continue;  // hasFlag before the test (GOG 0x50583c, 0x505914)
            const std::optional<bool> passable = TileBit(t.passability, d.tile);
            if (!passable) return kNotReproduced;
            if (!*passable) {
                TakeObject(c, d, o, t, flag);
                c.flags = uint16_t((c.flags & (kCellFlagsAll & ~kCellCanDig)) | kCellBlocked);  // cannot dig
                return 0;
            }
        }
    for (size_t k = c.draws.size(); k-- > 0;) {
        const ObjectDraw& d = c.draws[k];
        const MapObject& o = s.objects[d.object];
        const ObjectTemplate& t = templates[o.templateIndex];
        if (t.type == kHole) {
            TakeObject(c, d, o, t, flag);
            return 0;
        }
    }
    return 0;
}

int32_t Signed10(int32_t v) {
    return int32_t(uint32_t(v & kPointCoordMask) << (32 - kPointCoordBits)) >> (32 - kPointCoordBits);
}
int32_t Signed4(int32_t v) { return int32_t(uint32_t(v & kPointZMask) << (32 - kPointZBits)) >> (32 - kPointZBits); }

// Table 0x67faf8 (0x67eb00): {dx, dy} of the boat positions tried around a shipyard's entrance (i32 pairs read as
// words).
constexpr int32_t kShipyardBoatOffsets[12][2] = {{-2, 0}, {2, 0},  {-2, 1},  {2, 1},   {-1, 1},  {1, 1},
                                                 {0, 1},  {-2, -1}, {2, -1}, {-1, -1}, {1, -1}, {0, -1}};

}  // namespace

int CalculateCellExtra(MapCell& c, uint8_t flag, MapObjects& s, const PlaceContext& ctx) {
    const int32_t type = c.objectType;
    int32_t under = type;  // the object type under a boat or a hero
    game::HeroState* hero = nullptr;
    if (type == kHero) {
        // Data −1 or past the heroes: the original dereferences NULL or reads past them.
        if (!ctx.heroes || !ctx.heroCell || c.setup >= ctx.heroes->size()) return kNotReproduced;
        hero = &(*ctx.heroes)[c.setup];
        under = hero->isVisible ? hero->objectTypeUnder : 0;
    } else if (type == kBoat) {
        if (c.setup >= s.boats.size()) return kNotReproduced;  // read past the boat list
        const Boat& b = s.boats[c.setup];
        under = b.obscuring ? b.cellObjectType : 0;
    }
    if (under == kEvent) return 0;
    if (hero && ctx.heroCell(*hero, false) != 0) return kNotReproduced;
    Boat* boat = nullptr;
    if (c.objectType == kBoat) {  // read again after the hero left the cell
        if (c.setup >= s.boats.size()) return kNotReproduced;
        boat = &s.boats[c.setup];
        if (!RestoreCell(*boat, *ctx.body)) return kNotReproduced;
    }
    const int r = CalcCellExtra(c, flag, s);
    if (r != 0) return r;
    if (hero && ctx.heroCell(*hero, true) != 0) return kNotReproduced;
    if (boat && !ObscureCell(*boat, kBoat, boat->index, *ctx.body)) return kNotReproduced;
    return 0;
}

int PlaceObject(uint32_t index, uint8_t flag, MapObjects& s, const PlaceContext& ctx) {
    if (index >= s.objects.size()) return kNotReproduced;
    const MapObject& o = s.objects[index];
    if (o.templateIndex >= s.templates.size()) return kNotReproduced;  // read past the template list
    const ObjectTemplate& t = s.templates[o.templateIndex];
    if (!Fits(t)) return kNotReproduced;
    int8_t heights[kTemplateMaskCells];
    GenerateHeightMap(t, heights);
    MapBody& m = *ctx.body;
    const int32_t type = t.type;
    for (int32_t dx = 0; dx < int8_t(t.width); ++dx) {
        if (o.x - dx < 0 || o.x - dx >= ctx.mapWidth) continue;
        for (int32_t dy = 0; dy < int8_t(t.height); ++dy) {
            if (o.y - dy < 0 || o.y - dy >= ctx.mapHeight) continue;
            if (type == kGrail || type == kHero || type == kRandomHero || type == kHeroPlaceholder || type == kBoat) continue;
            const int64_t cell = (int64_t(o.z) * m.size + o.y - dy) * m.size + o.x - dx;
            if (type == kEvent) {
                if (!MaskBit(t.entrances, dx, dy)) continue;
                MapCell* c = CellAt(m, cell);
                if (!c) return kNotReproduced;
                c->flags &= kCellFlagsAll & ~(kCellEntrance | kCellBlocked);
                c->objectType = kEvent;
                c->setup = o.setup;
                continue;
            }
            MapCell* c = CellAt(m, cell);
            if (!c) return kNotReproduced;
            const ObjectDraw d{uint16_t(index), uint8_t((dy << 4) | (dx & 0xF)),
                               uint8_t(heights[dx * kTemplateMaskHeight + dy])};
            if (DrawItem(*c, d, s, ctx) != 0) return kNotReproduced;
            if (CalculateCellExtra(*c, flag, s, ctx) != 0) return kNotReproduced;
        }
    }
    return 0;
}

int InitializeShipyardBoatPositions(MapBody& m, int32_t mapWidth, int32_t mapHeight) {
    for (int32_t z = 0; z < int32_t(m.underground) + 1; ++z)
        for (int32_t y = 0; y < mapHeight; ++y)
            for (int32_t x = 0; x < mapWidth; ++x) {
                const MapCell* c = CellAt(m, (int64_t(z) * m.size + y) * m.size + x);
                if (!c) return kNotReproduced;
                if (!(c->flags & kCellEntrance) || c->objectType != kShipyard) continue;
                // A type_point {x:10, y:10, z:4}; type_point::isValid 0x4b1090 (0x4b1160): x and y as signed 10-bit
                // fields, 0 ≤ x < width, 0 ≤ y < height.
                int32_t bx = 0, by = 0;
                bool found = false;
                for (const auto& off : kShipyardBoatOffsets) {
                    bx = Signed10(x + off[0]);
                    by = Signed10(y + off[1]);
                    // Inlined here: type_point::isValid GOG 0x4b1330 (the bounds test below)
                    if (bx < 0 || bx >= mapWidth || by < 0 || by >= mapHeight) continue;
                    const MapCell* w = CellAt(m, (int64_t(Signed4(z)) * m.size + by) * m.size + bx);
                    if (!w) return kNotReproduced;
                    if (w->terrain == kTerrainWater && !(w->flags & kCellBlocked) &&
                        (!(w->flags & kCellEntrance) || w->objectType == kBoat)) {
                        found = true;
                        break;
                    }
                }
                if (!found) continue;
                for (int32_t sx = x - 1; sx <= x + 1; ++sx) {
                    if (sx < 0 || sx >= mapWidth) continue;
                    MapCell* sc = CellAt(m, (int64_t(z) * m.size + y) * m.size + sx);
                    if (!sc) return kNotReproduced;
                    if (sc->objectType != kShipyard) continue;
                    sc->setup = (sc->setup & 0xFF0000FFu) | uint32_t(bx & 0xFF) << 8 | uint32_t(by & 0xFF) << 16;
                }
            }
    return 0;
}

int PlaceObjects(MapObjects& s, const PlaceContext& ctx) {
    for (uint32_t i = 0; i < s.objects.size(); ++i)
        if (PlaceObject(i, 1, s, ctx) != 0) return kNotReproduced;
    return InitializeShipyardBoatPositions(*ctx.body, ctx.mapWidth, ctx.mapHeight);
}

}  // namespace h3::map
