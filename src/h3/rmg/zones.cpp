#include "h3/rmg/zones.h"
#include "h3/rmg/rmg_ids.h"
#include "h3/core/crt.h"
#include "h3/mod/options.h"

#include <algorithm>
#include <cmath>

namespace h3::rmg {

MapCell ZeroedCell() {
    MapCell c;
    c.previousX = c.previousY = c.previousZ = 0;
    c.cost = c.zonePathCost = c.objectDistance = 0;
    c.zone = c.connectionZone = 0;
    c.terrain = c.frame = 0;
    c.passable = c.pathClearance = false;
    return c;
}

// TRmgZone::~TRmgZone GOG 0x532b50: the members' (the boundary, entrance and distance vectors).
Zone::~Zone() {}

// TRmgMapItem::TRmgMapItem GOG 0x530e90: the objects vector constructed, then clear over the new memory (what clear
// keeps - the previous tile's y and z, the guard colour, connectionVisited - is the heap's: zero, as the tests zero
// what operator new returns).
MapCell::MapCell() { Clear(); }

// type_progress_bar::type_progress_bar GOG 0x530e20 (total): the steps, none done.
ProgressBar::ProgressBar(int32_t totalSteps) : steps(totalSteps), done(0) {}

// type_progress_bar::~type_progress_bar GOG 0x530e70: nothing.
ProgressBar::~ProgressBar() {}

// type_progress_bar::setTotal GOG 0x530e80.
void ProgressBar::SetTotal(int32_t totalSteps) { steps = totalSteps; }

// type_random_map::type_random_map GOG 0x530fb0.
void CellGrid::Allocate(int32_t newWidth, int32_t newHeight, int32_t newLevels) {
    width = newWidth, height = newHeight, levels = newLevels;
    cells.assign(size_t(width) * size_t(height) * size_t(levels), MapCell{});
    phantom.clear();
}

// type_random_map::~type_random_map GOG 0x5310b0: the owned cell array deleted (each cell's objects vector).
CellGrid::~CellGrid() {}

// type_random_map::clear GOG 0x531140.
void CellGrid::ClearMap() {
    for (MapCell& c : cells) c.Clear();
}

void MapCell::Clear() {
    objects.clear();
    connectionPresent = false;
    terrain = kRmgTerrainWater, frame = kRmgWaterBaseFrame, riverType = 0, riverFrame = 0, roadType = 0, roadFrame = 0;
    blockedDirections = 0, connectionDirection = 0;
    flipX = flipY = riverFlipX = riverFlipY = roadFlipX = roadFlipY = false;
    coastal = objectEntrance = placementOutline = false;  // connectionVisited is kept
    passable = true, obstacleFill = false, pathClearance = true, paintZoneTerrain = false;
    riverJoinTarget = riverOutletTarget = nearRiver = false;
    cost = zonePathCost = objectDistance = 32700;
    zone = connectionZone = -1;
    previousX = -1;
}

namespace {

// rmg.txt zone sizes are plain atoi values (OORR-Q7-18): the original's imul / add / sub on them wrap as dwords.
int32_t Add32(int32_t a, int32_t b) { return int32_t(uint32_t(a) + uint32_t(b)); }
int32_t Sub32(int32_t a, int32_t b) { return int32_t(uint32_t(a) - uint32_t(b)); }
int32_t Mul32(int32_t a, int32_t b) { return int32_t(uint32_t(a) * uint32_t(b)); }

constexpr int32_t kTerrainDirt = 0, kTerrainSubterranean = 6, kTerrainLava = 7, kTerrainWater = 8;
constexpr int32_t kTownInferno = 3, kTownNecropolis = 4, kTownDungeon = 5;

const double kCosines[kRmgRadialDirectionCount] = {1.0,     0.9807,  0.9239,  0.8315,  0.7071,  0.5556,  0.3827,  0.1951,
                             0.0,     -0.1951, -0.3827, -0.5556, -0.7071, -0.8315, -0.9239, -0.9807,
                             -1.0,    -0.9807, -0.9239, -0.8315, -0.7071, -0.5556, -0.3827, -0.1951,
                             0.0,     0.1951,  0.3827,  0.5556,  0.7071,  0.8315,  0.9239,  0.9807};
const double kSines[kRmgRadialDirectionCount] = {0.0,     0.1951,  0.3827,  0.5556,  0.7071,  0.8315,  0.9239,  0.9807,
                           1.0,     0.9807,  0.9239,  0.8315,  0.7071,  0.5556,  0.3827,  0.1951,
                           0.0,     -0.1951, -0.3827, -0.5556, -0.7071, -0.8315, -0.9239, -0.9807,
                           -1.0,    -0.9807, -0.9239, -0.8315, -0.7071, -0.5556, -0.3827, -0.1951};
// g_rmgTownNativeTerrains: grass, grass, snow, lava, dirt, dirt, rough, swamp, grass.
const int32_t kTownNativeTerrains[kRmgTownTypeCount] = {2, 2, 3, 7, 0, 0, 5, 4, 2};
// g_rmgTerrainTownChoices: per terrain (dirt .. water) up to four town types (-1 ends the list).
constexpr int kTerrainTownChoiceCount = 4;  // RMG_TERRAIN_TOWN_CHOICE_COUNT
const int32_t kTerrainTownChoices[kRmgTerrainRock][kTerrainTownChoiceCount] = {{0, 1, 4, -1}, {6, -1, 0, 0}, {0, 1, -1, 0}, {2, -1, 0, 0}, {7, 4, -1, 0},
                                           {6, 8, -1, 0}, {5, 3, 4, -1}, {3, -1, 0, 0}, {-1, 0, 0, 0}};

int32_t SelectAllowedTown(const TemplateZone& slot, Random& rng) {
    int32_t available = 0;
    for (int t = 0; t < kRmgTownTypeCount; ++t)
        if (slot.allowedTowns[t]) ++available;
    if (!available) return -1;
    // rng: GOG 0x532a5b (selectAllowedTown inlined in TRmgZone::TRmgZone)
    int32_t selected = rng.Next() % available;
    for (int t = 0; t < kRmgTownTypeCount; ++t)
        if (slot.allowedTowns[t] && --selected < 0) return t;
    return -1;
}

struct Placer {
    ZoneLayout& l;
    Random& rng;

    bool CanPlaceZone(const Zone& zone) const { return rmg::CanPlaceZone(l, zone); }

    void AppendZonePositions(const Zone& center, Zone& zone, std::vector<MapPosition>& out) const {
        int32_t radius = center.templateZone->size + zone.templateZone->size;
        const MapPosition p = center.levelPosition;
        for (int d = 0; d < kRmgRadialDirectionCount; ++d) {
            const int32_t y = int32_t(p.y + radius * kSines[d]);
            const int32_t x = int32_t(p.x + radius * kCosines[d]);
            zone.levelPosition = {x, y, p.z};
            if (CanPlaceZone(zone)) out.push_back(zone.levelPosition);
        }
        if (l.levels == 1) return;
        const int32_t level = 1 - p.z;
        zone.levelPosition = {p.x, p.y, level};
        if (CanPlaceZone(zone)) out.push_back(zone.levelPosition);
        radius = std::max(center.templateZone->size, zone.templateZone->size);
        for (int d = 0; d < kRmgRadialDirectionCount; ++d) {
            const int32_t y = int32_t(p.y + radius * kSines[d]);
            const int32_t x = int32_t(p.x + radius * kCosines[d]);
            zone.levelPosition = {x, y, level};
            if (CanPlaceZone(zone)) out.push_back(zone.levelPosition);
        }
    }

    int32_t CountPlacedZoneConnections(const Zone& zone) const {
        int32_t result = 0;
        for (const ZoneConnection& c : zone.templateZone->connections) {
            const int32_t dest = c.destination->zoneIndex;
            if (uint32_t(dest) < l.zones.size() && l.zones[size_t(dest)]->CanConnect(zone)) ++result;
        }
        return result;
    }

    void FilterZonePositions(Zone& zone, std::vector<MapPosition>& c, int32_t mapSize) const {
        int32_t bestConnections = 0;
        if (l.levels > 1) {
            bool occupied[kRmgMapLevelCount] = {false, false};
            for (const auto& other : l.zones)
                if (other.get() != &zone) occupied[other->levelPosition.z] = true;
            if (!occupied[0] || !occupied[1]) {
                int32_t i = int32_t(c.size());
                while (i--)
                    if (!occupied[c[size_t(i)].z]) break;
                if (i > 0) {  // the original keeps everything when only the first candidate is on a free level
                    i = int32_t(c.size());
                    while (i--)
                        if (occupied[c[size_t(i)].z]) c.erase(c.begin() + i);
                }
            }
        }
        for (const MapPosition& p : c) {
            zone.levelPosition = p;
            bestConnections = std::max(bestConnections, CountPlacedZoneConnections(zone));
        }
        for (int32_t i = int32_t(c.size()) - 1; i >= 0; --i) {
            zone.levelPosition = c[size_t(i)];
            if (CountPlacedZoneConnections(zone) < bestConnections) c.erase(c.begin() + i);
        }
        int32_t bestSize = 32000, minimumY = 0, minimumX = 0, maximumY = 0, maximumX = 0;
        for (const auto& other : l.zones) {
            if (other.get() == &zone) continue;
            const MapPosition p = other->levelPosition;
            const int32_t size = other->templateZone->size;
            minimumY = std::min(minimumY, Sub32(p.y, size));
            minimumX = std::min(minimumX, Sub32(p.x, size));
            maximumY = std::max(maximumY, Add32(Add32(p.y, size), 1));
            maximumX = std::max(maximumX, Add32(Add32(p.x, size), 1));
        }
        const int32_t size = zone.templateZone->size;
        auto extent = [&](const MapPosition& p) {
            const int32_t y0 = std::min(minimumY, Sub32(p.y, size)), x0 = std::min(minimumX, Sub32(p.x, size));
            const int32_t y1 = std::max(maximumY, Add32(Add32(p.y, size), 1)), x1 = std::max(maximumX, Add32(Add32(p.x, size), 1));
            return std::max(std::max(mapSize, Sub32(y1, y0)), Sub32(x1, x0));
        };
        for (const MapPosition& p : c) bestSize = std::min(bestSize, extent(p));
        for (int32_t i = int32_t(c.size()) - 1; i >= 0; --i)
            if (bestSize < extent(c[size_t(i)])) c.erase(c.begin() + i);
    }

    void PositionZone(Zone& zone, int32_t mapSize) const {
        std::vector<MapPosition> c;
        if (l.zones.empty()) {
            zone.levelPosition = {0, 0, 0};
            c.push_back(zone.levelPosition);
            if (l.levels > 1) {
                zone.levelPosition = {0, 0, 1};
                if (CanPlaceZone(zone)) c.push_back(zone.levelPosition);
            }
        } else {
            for (const ZoneConnection& conn : zone.templateZone->connections) {
                const int32_t dest = conn.destination->zoneIndex;
                if (uint32_t(dest) < l.zones.size()) AppendZonePositions(*l.zones[size_t(dest)], zone, c);
            }
            if (c.empty())
                for (const auto& other : l.zones) AppendZonePositions(*other, zone, c);
            FilterZonePositions(zone, c, mapSize);
        }
        const uint32_t selected = uint32_t(rng.Next()) % uint32_t(c.size());  // c.size() == 0: the original faults
        zone.levelPosition = c[selected];
    }
};

}  // namespace

bool CanPlaceZone(const ZoneLayout& l, const Zone& zone) {
    const TemplateZone& slot = *zone.templateZone;
    const MapPosition p = zone.levelPosition;
    if ((slot.kind == kZoneHuman || slot.kind == kZoneComputer) && p.z == 1 && zone.alignment != kTownInferno &&
        zone.alignment != kTownNecropolis && zone.alignment != kTownDungeon)
        return false;
    for (const auto& other : l.zones) {
        if (other->levelPosition.z != p.z || other->templateZone->zoneIndex == slot.zoneIndex) continue;
        const int32_t d = RmgDistance(other->levelPosition.x, other->levelPosition.y, p.x, p.y);
        // GOG 0x53ae4d..0x53ae5c: `lea eax,[eax+eax*4]; shl eax,1` and `add edx,esi; shl edx,3`, a signed compare of
        // the wrapped dwords (rmg.txt sizes are plain atoi values: OORR-Q7-18's 1 + 268435454 makes 8 * sum wrap).
        const int32_t near = int32_t(10u * uint32_t(d));
        const int32_t keep = int32_t(8u * (uint32_t(other->templateZone->size) + uint32_t(slot.size)));
        if (near < keep) return false;
    }
    return true;
}

// getRmgDistance (inlined in canPlaceZone GOG 0x53ae12..0x53ae43): the dword differences and squares wrap (IMUL),
// FILD of the sum, sqrt 0x617b94, _ftol 0x6179d4 - a sum that wrapped negative gives NaN and _ftol's indefinite 0.
int32_t RmgDistance(int32_t x1, int32_t y1, int32_t x2, int32_t y2) {
    const uint32_t dx = uint32_t(x1) - uint32_t(x2), dy = uint32_t(y1) - uint32_t(y2);
    return Ftol(std::sqrt(double(int32_t(dx * dx + dy * dy))));
}

Zone::Zone(TemplateZone* slot, Random& rng) : templateZone(slot) {
    alignment = SelectAllowedTown(*slot, rng);
    scaledSize = slot->size;
    bounds = {32000, 32000, -32000, -32000};
}

void Zone::ChooseTerrain(Random& rng) {
    if (templateZone->useNativeTerrain && alignment != -1) {
        terrain = kTownNativeTerrains[alignment];
    } else {
        auto allowed = [&](int t) {
            return templateZone->allowedTerrain[t] && (t != kTerrainSubterranean || levelPosition.z == 1);
        };
        int32_t count = 0;
        for (int t = 0; t < kTerrainWater; ++t)
            if (allowed(t)) ++count;
        if (!count) {
            terrain = kTerrainDirt;
        } else {
            int32_t selected = rng.Next() % count;
            int t;
            for (t = 0; t < kTerrainWater; ++t)
                if (allowed(t) && selected-- <= 0) break;
            terrain = t;
        }
    }
    if (levelPosition.z == 1 && terrain != kTerrainLava) terrain = kTerrainSubterranean;
}

// The scan stops at a -1 entry only when not expanded and the entry is not 8 either: with expanded (every map
// version) all four entries count, -1 included.
void Zone::ChooseCreatureTownType(bool expanded, Random& rng) {
    if (alignment != -1) {
        creatureTownType = alignment;
        return;
    }
    int32_t count = 0;
    if (mod::Current().hd.randomMapRules) {
        // HD+: the scan stops at the first -1 (0x53c47f: `je` where the original has `jne`), and one zone in ten gets
        // no town, by a draw of its own (LoHook 0x53c4b0, HD_SOD 0x01098750).
        while (count < kTerrainTownChoiceCount && kTerrainTownChoices[terrain][count] != -1) ++count;
        const bool none = count == 0 || rng.Next() % 10 == 9;
        creatureTownType = none ? -1 : kTerrainTownChoices[terrain][rng.Next() % count];
        mod::NoteChange("HD+: the creatures' town of a random map's zone");
        return;
    }
    while (count < kTerrainTownChoiceCount && (kTerrainTownChoices[terrain][count] != -1 || expanded ||
                         kTerrainTownChoices[terrain][count] != 8))
        ++count;
    // rng: GOG 0x53bfc0 (chooseCreatureTownType inlined in initializeZones)
    creatureTownType = count == 0 ? -1 : kTerrainTownChoices[terrain][rng.Next() % count];
}

bool Zone::CanConnect(const Zone& other) const {
    const int32_t distance =
        RmgDistance(levelPosition.x, levelPosition.y, other.levelPosition.x, other.levelPosition.y);
    const int32_t thisSize = templateZone->size, otherSize = other.templateZone->size;
    const int32_t combined = thisSize + otherSize;
    if (other.levelPosition.z != levelPosition.z) {
        if (combined < distance) return false;
        const int32_t minimum = std::min(thisSize, otherSize);
        return combined - distance > minimum / 2;
    }
    return 11 * combined >= 10 * distance;
}

void InitializeZones(ZoneLayout& l, const Template& t, Random& rng) {
    l.zones.clear();
    int32_t minimumSize = 32000;
    for (const auto& slot : t.zones) minimumSize = std::min(minimumSize, slot->size);
    int32_t mapSize = std::min(Mul32(minimumSize, l.width), Mul32(minimumSize, l.height));
    switch (l.waterContent) {
    case kWaterNone: mapSize /= 5; break;
    case kWaterNormal: mapSize /= 6; break;
    default: mapSize /= 7; break;
    }
    const Placer placer{l, rng};
    for (const auto& slotPtr : t.zones) {
        TemplateZone* slot = slotPtr.get();
        auto zone = std::make_unique<Zone>(slot, rng);
        if (slot->townPlacement[kPlayerTowns] + slot->townPlacement[kPlayerCastles] > 0 && slot->playerIndex >= 0 &&
            l.PlayerIndexAt(slot->playerIndex + 1) >= 0 && l.TownChoiceAt(l.PlayerIndexAt(slot->playerIndex + 1)) != -1)
            zone->alignment = l.TownChoiceAt(l.PlayerIndexAt(slot->playerIndex + 1));
        placer.PositionZone(*zone, mapSize);
        l.zones.push_back(std::move(zone));
    }
    for (int pass = 0; pass < 2; ++pass)
        for (size_t i = 0; i < t.zones.size(); ++i) placer.PositionZone(*l.zones[i], mapSize);
    // Inlined here: type_random_map_generator::getInitialZoneBounds GOG 0x53b1f0 (the zones' extent)
    int32_t minimumY = 0, minimumX = 0, maximumY = 0, maximumX = 0;
    for (const auto& z : l.zones) {
        const MapPosition p = z->levelPosition;
        const int32_t size = z->templateZone->size;
        minimumY = std::min(minimumY, Sub32(p.y, size));
        minimumX = std::min(minimumX, Sub32(p.x, size));
        maximumY = std::max(maximumY, Add32(Add32(p.y, size), 1));
        maximumX = std::max(maximumX, Add32(Add32(p.x, size), 1));
    }
    const int32_t span = std::max(Sub32(maximumY, minimumY), Sub32(maximumX, minimumX));
    const int32_t size = std::max(l.width, l.height);
    minimumY = (minimumY - span + maximumY) / 2;
    minimumX = (minimumX - span + maximumX) / 2;
    for (const auto& z : l.zones) {
        MapPosition p = z->levelPosition;
        p.x = (p.x - minimumX) * size / span;
        p.y = (p.y - minimumY) * size / span;
        z->levelPosition = p;
        z->scaledSize = Mul32(z->templateZone->size, size) / span;
        z->ChooseTerrain(rng);
        z->ChooseCreatureTownType(l.mapVersion >= 0, rng);
    }
}

}  // namespace h3::rmg
