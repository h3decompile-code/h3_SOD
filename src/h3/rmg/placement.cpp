// The generator's object placement: towns, mines, treasure groups with their guards, seer huts for quest artifacts,
// keymaster tents with their border guards, prisons. Reference: GOG HEROES3.EXE (homm3-decomp src/rmg.cpp).
#include <algorithm>
#include <cmath>
#include "h3/core/crt.h"

#include "h3/mod/options.h"
#include "h3/rmg/generator.h"
#include "h3/rmg/rmg_ids.h"

namespace h3::rmg {

int32_t RmgGuardValue(int32_t value, int32_t strength);  // connections.cpp

namespace {

using O = content::ObjectType;
constexpr int32_t kTerrainWater = kRmgTerrainWater;
constexpr int32_t kObjArtifact = content::Raw(O::Artifact), kObjBorderGuard = content::Raw(O::BorderGuard),
                  kObjMine = content::Raw(O::Mine), kObjMonster = content::Raw(O::Monster),
                  kObjResource = content::Raw(O::Resource), kObjSeer = content::Raw(O::SeerHut),
                  kObjTown = content::Raw(O::Town);
// A starting mine's squared distance from the town: never within 4 tiles; any site within 12 ranks as 12
// (ERmgStartingMineDistance).
constexpr int32_t kStartingMineMinimumDistance = 4 * 4, kStartingMineNearDistance = 12 * 12;
// Below this many unused quest artifacts no more seer huts are offered (RMG_LOW_QUEST_ARTIFACT_COUNT).
constexpr int32_t kLowQuestArtifactCount = 20;

}  // namespace

// --- Towns --------------------------------------------------------------------------------------------------------

void Generator::PlacePrimaryTown(Zone& zone) {
    const TemplateZone& slot = *zone.templateZone;
    const int32_t alignment = zone.alignment;
    const int32_t player = PlayerIndexAt(slot.playerIndex + 1);
    if (slot.townPlacement[kPlayerCastles] > 0 && TryPlacePrimaryTown(zone, alignment, player, true)) return;
    if (slot.townPlacement[kPlayerTowns] > 0 && TryPlacePrimaryTown(zone, alignment, player, false)) return;
    if (slot.townPlacement[kNeutralCastles] > 0 && TryPlacePrimaryTown(zone, alignment, -1, true)) return;
    if (slot.townPlacement[kNeutralTowns] > 0) TryPlacePrimaryTown(zone, alignment, -1, false);
}

void Generator::PlaceAdditionalTowns(Zone& zone) {
    const TemplateZone& slot = *zone.templateZone;
    const int32_t alignment = zone.alignment;
    const int32_t player = PlayerIndexAt(slot.playerIndex + 1);
    bool skipPrimary = true;
    const struct {
        int32_t countSlot, player;
        bool fort;
    } fixed[kTownCategories] = {{kPlayerCastles, player, true}, {kPlayerTowns, player, false},
                                {kNeutralCastles, -1, true}, {kNeutralTowns, -1, false}};
    for (int k = 0; k < kTownCategories; ++k) {
        const int32_t count = slot.townPlacement[fixed[k].countSlot];
        if (count <= 0) continue;
        for (int32_t i = skipPrimary ? 1 : 0; i < count; ++i)
            TryPlaceAdditionalTown(zone, alignment, fixed[k].player, fixed[k].fort, 0);
        skipPrimary = false;
    }
    int32_t totalDensity = 0, product = 1;
    const int32_t densities[kTownCategories] = {
        slot.townPlacement[kPlayerCastleDensity], slot.townPlacement[kPlayerTownDensity],
        slot.townPlacement[kNeutralCastleDensity], slot.townPlacement[kNeutralTownDensity]};
    int32_t counts[kTownCategories] = {slot.townPlacement[kPlayerCastles], slot.townPlacement[kPlayerTowns],
                                       slot.townPlacement[kNeutralCastles], slot.townPlacement[kNeutralTowns]};
    int32_t steps[kTownCategories] = {};
    bool finished[kTownCategories];
    for (int c = 0; c < kTownCategories; ++c) {
        if (densities[c] <= 0) {
            finished[c] = true;
        } else {
            totalDensity += densities[c];
            finished[c] = false;
            product *= densities[c];
        }
    }
    if (!totalDensity) return;
    const int32_t spacing = int32_t(std::sqrt(double(82944 / totalDensity)));
    for (int c = 0; c < kTownCategories; ++c)
        if (densities[c] > 0) {
            steps[c] = product / densities[c];
            counts[c] *= steps[c];
        }
    while (true) {
        int32_t selected = -1, lowest = 0;
        for (int c = 0; c < kTownCategories; ++c)
            if (!finished[c] && (selected == -1 || counts[c] < lowest)) lowest = counts[c], selected = c;
        if (selected == -1) break;
        counts[selected] += steps[selected];
        if (!TryPlaceAdditionalTown(zone, alignment, fixed[selected].player, fixed[selected].fort, spacing))
            finished[selected] = true;
    }
}

bool Generator::TryPlaceAdditionalTown(Zone& zone, int32_t alignment, int32_t player, bool hasFort, int32_t spacing) {
    const TemplateZone& slot = *zone.templateZone;
    if ((player == -1 && !slot.neutralTownsMatchZone) || alignment == -1) {
        int32_t available = 0;
        for (int t = 0; t < kRmgTownTypeCount; ++t)
            if (slot.allowedTowns[t]) ++available;
        alignment = -1;
        if (available) {
            int32_t selected = rng.Next() % available;
            for (int t = 0; t < kRmgTownTypeCount; ++t)
                if (slot.allowedTowns[t] && --selected < 0) {
                    alignment = t;
                    break;
                }
        }
        if (alignment == -1) {
            const int32_t townCount = mapVersion >= kMapAb ? kRmgTownTypeCount : kRmgRoeTownTypeCount;
            alignment = rng.Next() % townCount;
        }
    }
    if (!zone.hasPrimaryTown) return TryPlacePrimaryTown(zone, alignment, player, hasFort);
    std::vector<MapPosition> candidates;
    const int32_t zoneIndex = slot.zoneIndex;
    Prototype* p = At(prototypes[kObjTown], size_t(alignment));
    const map::ObjectTypeRecord& t = *p->type;
    MapPosition position = zone.levelPosition;
    ZoneBounds b = zone.bounds;
    b.minimumY += t.height;
    b.minimumX += t.width;
    for (position.y = b.minimumY; position.y < b.maximumY; ++position.y)
        for (position.x = b.minimumX; position.x < b.maximumX; ++position.x) {
            const MapPosition entrance{position.x - t.entranceX, position.y - t.entranceY, position.z};
            const MapCell& c = Item(entrance);
            if (c.zone != zoneIndex) continue;
            const int32_t score = c.objectDistance;
            if (score < spacing || !CanPlaceObject(p, position, zone)) continue;
            const ZoneBounds n{std::max(entrance.x - 1, 0), std::max(entrance.y - 1, 0),
                               std::min(entrance.x + 2, width), std::min(entrance.y + 2, height)};
            bool valid = true;
            for (int32_t y = n.minimumY; y < n.maximumY; ++y)
                for (int32_t x = n.minimumX; x < n.maximumX; ++x) {
                    const int32_t other = Item(x, y, entrance.z).zone;
                    if (other < 0 || other != zoneIndex) valid = false;
                }
            if (!valid) continue;
            if (score > spacing) {
                spacing = score;
                candidates.clear();
            }
            candidates.push_back(position);
        }
    if (candidates.empty()) return false;
    Object* town = NewObject(p, ObjectKind::Town);
    town->objectId = nextObjectId++;
    town->player = player;
    town->hasFort = hasFort;
    position = candidates[size_t(rng.Next()) % candidates.size()];
    AddObject(town, position);
    MapPosition entrance{position.x - t.entranceX, position.y - t.entranceY, position.z};
    roadTargets.push_back(entrance);
    ++entrance.y;
    Item(entrance).SetPathClearance(true);
    return true;
}

bool Generator::TryPlacePrimaryTown(Zone& zone, int32_t alignment, int32_t player, bool hasFort) {
    if (alignment == -1) return false;
    std::vector<MapPosition> candidates;
    const int32_t zoneIndex = zone.templateZone->zoneIndex;
    MapPosition position = zone.levelPosition;
    Prototype* p = At(prototypes[kObjTown], size_t(alignment));
    const map::ObjectTypeRecord& t = *p->type;
    int32_t bestDistance = 32000;
    MapPosition n;
    n.z = position.z;
    const ZoneBounds b = zone.bounds;
    for (n.y = b.minimumY; n.y < b.maximumY; ++n.y)
        for (n.x = b.minimumX; n.x < b.maximumX; ++n.x) {
            if (Item(n).zone != zoneIndex) continue;
            const int32_t dy = n.y - position.y, dx = n.x - position.x;
            const int32_t distance = dx * dx + dy * dy;
            if (distance <= bestDistance && CanPlaceObject(p, n, zone)) {
                if (distance < bestDistance) {
                    bestDistance = distance;
                    candidates.clear();
                }
                candidates.push_back(n);
            }
        }
    if (candidates.empty()) return false;
    Object* town = NewObject(p, ObjectKind::Town);
    town->objectId = nextObjectId++;
    town->player = player;
    town->hasFort = hasFort;
    position = candidates[size_t(rng.Next()) % candidates.size()];
    AddObject(town, position);
    position.x -= t.entranceX, position.y -= t.entranceY;
    zone.primaryTownEntrance = position;
    zone.hasPrimaryTown = true;
    roadTargets.push_back(position);
    ++position.y;
    Item(position).SetPathClearance(true);
    return true;
}

// --- Mines --------------------------------------------------------------------------------------------------------

int32_t Generator::ZoneGuardValue(const Zone& zone, int32_t value) const {
    int32_t strength = zone.templateZone->monsterStrength;
    if (!strength) return 0;
    strength += monsterStrength - 3;
    if (strength > kRmgStrongestGuardStrength) strength = kRmgStrongestGuardStrength;
    if (strength < 0) strength = 0;
    return RmgGuardValue(value, strength);
}

bool Generator::PlaceMineSite(Object* object, Zone& zone, bool startingMine, int32_t spacing) {
    Prototype* p = object->properties;
    const map::ObjectTypeRecord& t = *p->type;
    std::vector<MapPosition> candidates;
    ZoneBounds b = zone.bounds;
    int32_t bestObstacleFillCount = 0, bestDistance = 40000;
    const int32_t zoneIndex = zone.templateZone->zoneIndex;
    MapPosition target{0, 0, 0};
    if (startingMine) target = {zone.primaryTownEntrance.x + t.entranceX, zone.primaryTownEntrance.y + t.entranceY,
                                zone.primaryTownEntrance.z};
    b.minimumY += t.height - 1;
    b.minimumX += t.width - 1;
    MapPosition position = zone.levelPosition;
    p->BuildOutline();
    for (position.y = b.minimumY; position.y < b.maximumY; ++position.y)
        for (position.x = b.minimumX; position.x < b.maximumX; ++position.x) {
            const MapCell& c = Item(position);
            if (c.zone != zoneIndex || !CanPlaceObject(p, position, zone)) continue;
            if (startingMine) {
                const int32_t dy = position.y - target.y, dx = position.x - target.x;
                int32_t distance = dx * dx + dy * dy;
                if (distance > bestDistance || distance < kStartingMineMinimumDistance) continue;
                if (distance < kStartingMineNearDistance) distance = kStartingMineNearDistance;
                if (distance < bestDistance) {
                    bestDistance = distance;
                    bestObstacleFillCount = 0;
                    spacing = 0;
                    candidates.clear();
                }
            }
            const int32_t score = c.objectDistance;
            if (score < spacing) continue;
            int32_t obstacleFillCount = 0;
            for (const Point& o : p->outline) {
                const int32_t x = position.x + o.x, y = position.y + o.y;
                if (x < 0 || x >= width || y < 0 || y >= height || y > position.y) continue;
                const MapCell& n = Item(x, y, position.z);
                if (n.IsPassable() && n.obstacleFill) ++obstacleFillCount;
            }
            if (obstacleFillCount > 5) obstacleFillCount = 5;
            if (obstacleFillCount < bestObstacleFillCount) continue;
            if (obstacleFillCount > bestObstacleFillCount) {
                candidates.clear();
                bestObstacleFillCount = obstacleFillCount;
            }
            if (score > spacing) {
                spacing = score;
                candidates.clear();
            }
            candidates.push_back(position);
        }
    if (candidates.empty()) return false;
    position = candidates[size_t(rng.Next()) % candidates.size()];
    AddObject(object, position);
    return true;
}

bool Generator::TryPlaceMine(Zone& zone, int32_t resource, bool startingMine, int32_t spacing) {
    std::vector<Prototype*> candidates;
    const int32_t terrain = zone.terrain;
    const std::vector<Prototype*>& mines = prototypes[kObjMine];
    const map::ObjectTypeRecord* last = nullptr;  // the original keeps the last scanned prototype (retail bug)
    for (Prototype* p : mines) {
        last = p->type;
        if (p->type->subtype == resource && IsRecommendedTerrain(*p->type, terrain)) candidates.push_back(p);
    }
    if (candidates.empty())
        for (Prototype* p : mines) {
            last = p->type;
            if (p->type->subtype == resource) candidates.push_back(p);
        }
    if (candidates.empty()) return false;
    Prototype* p = candidates[size_t(rng.Next()) % candidates.size()];
    Object* mine = NewObject(p, ObjectKind::Flaggable);
    if (!PlaceMineSite(mine, zone, startingMine, spacing)) {
        DeleteObject(mine);
        return false;
    }
    int32_t value;
    switch (resource) {
    case kRmgWood:
    case kRmgOre:
        value = 1500;
        break;
    case kRmgGold:
        value = 7000;
        break;
    default:
        value = 3500;
        break;
    }
    const int32_t guardValue = ZoneGuardValue(zone, value);
    const MapPosition entrance{mine->position.x - last->entranceX, mine->position.y + 1 - last->entranceY,
                               mine->position.z};
    Item(entrance).SetPathClearance(true);
    if (guardValue > 0) PlaceGuard(guardValue, entrance);
    int32_t placed = 0;
    Prototype* resourceProperties = SelectObjectPrototype(terrain, kObjResource, resource);
    if (!resourceProperties) return true;
    MapPosition position = mine->position;
    const ZoneBounds b{std::max(position.x - last->width, 0), std::max(position.y + 1, 0),
                       std::min(position.x + 2, width), std::min(position.y + 2, height)};
    for (position.y = b.minimumY; position.y < b.maximumY; ++position.y)
        for (position.x = b.minimumX; position.x < b.maximumX && placed <= 2; ++position.x)
            if (rng.Next() % 2 == 0 && CanPlaceObject(resourceProperties, position, zone)) {
                ++placed;
                AddObject(NewObject(resourceProperties, ObjectKind::ResourceLump), position);
            }
    return true;
}

void Generator::PlaceExtraMines(Zone& zone) {
    const TemplateZone& slot = *zone.templateZone;
    bool exhausted[kRmgResourceCount];
    int32_t total = 0, product = 1;
    for (int r = 0; r < kRmgResourceCount; ++r) {
        const int32_t weight = slot.mineDensities[r];
        if (weight <= 0) {
            exhausted[r] = true;
        } else {
            total += weight;
            exhausted[r] = false;
            product *= weight;
        }
    }
    if (!total) return;
    const int32_t spacing = int32_t(std::sqrt(double(82944 / total)));
    int32_t increment[kRmgResourceCount] = {}, score[kRmgResourceCount] = {};
    for (int r = 0; r < kRmgResourceCount; ++r)
        if (slot.mineDensities[r] > 0) {
            increment[r] = product / slot.mineDensities[r];
            score[r] = slot.mineCounts[r] * increment[r];
        }
    while (true) {
        int32_t selected = -1, best = 0;
        for (int r = 0; r < kRmgResourceCount; ++r)
            if (!exhausted[r] && (selected == -1 || score[r] < best)) best = score[r], selected = r;
        if (selected == -1) break;
        score[selected] += increment[selected];
        if (!TryPlaceMine(zone, selected, false, spacing)) exhausted[selected] = true;
    }
}

void Generator::PlaceMines() {
    for (auto& zp : zones) {
        Zone& zone = *zp;
        const TemplateZone& slot = *zone.templateZone;
        for (int32_t resource = 0; resource <= kRmgGold; ++resource) {
            bool startingMine = (resource == kRmgWood || resource == kRmgOre) &&
                                (slot.kind == kZoneHuman || slot.kind == kZoneComputer) && zone.hasPrimaryTown;
            for (int32_t mine = 0; mine < slot.mineCounts[resource]; ++mine) {
                if (!TryPlaceMine(zone, resource, startingMine, 0)) break;
                startingMine = false;
            }
        }
        PlaceExtraMines(zone);
    }
    Advance(3900);
}

Prototype* Generator::SelectObjectPrototype(int32_t terrain, int32_t objectType, int32_t subtype) {
    std::vector<Prototype*> candidates;
    for (Prototype* p : prototypes[size_t(objectType)]) {
        const map::ObjectTypeRecord& t = *p->type;
        if (t.subtype != subtype) continue;
        if (t.group == 4 || t.group == 5) {
            if (terrain == kTerrainWater) continue;
        } else if (!IsRecommendedTerrain(t, terrain)) {
            continue;
        }
        candidates.push_back(p);
    }
    if (candidates.empty()) return nullptr;
    return candidates[size_t(rng.Next()) % candidates.size()];
}

// --- Treasures ----------------------------------------------------------------------------------------------------

Object* Generator::CreateTreasureObject(Zone& zone, int32_t minimum, int32_t maximum, int32_t* value, bool primary,
                                        bool allowLinkedPlacement, bool compact, MapPosition position) {
    const int32_t zoneIndex = zone.templateZone->zoneIndex;
    int32_t totalWeight = 0, bestValuePerCell = 0;
    std::vector<Definition*> candidates;
    std::vector<Prototype*> properties;
    for (Definition* d : objectGenerators) {
        const int32_t objectType = d->objectType;
        const game::ObjectTypeTraits& traits = Traits(objectType);
        if (!primary && traits.cannotEnter && !traits.canBeRemoved) continue;
        if (!allowLinkedPlacement && RequiresLinkedPlacement(*d)) continue;
        if (objectCountByType[objectType] >= mapObjectLimits[objectType]) continue;
        if (zone.objectCountByType[objectType] >= zoneObjectLimits[objectType]) continue;
        const int32_t objectValue = DefinitionValue(*d, zone);
        if (objectValue < 0 || objectValue < minimum || objectValue > maximum) continue;
        Prototype* candidate = SelectObjectPrototype(zone.terrain, d->objectType, d->subtype);
        if (!candidate) continue;
        if (position.x >= 0 && IsPlacementBlocked(*this, candidate, position, zoneIndex, true)) continue;
        if (compact) {
            const map::ObjectTypeRecord& t = *candidate->type;
            int32_t occupied = 0;
            for (uint32_t x = 0; x < uint32_t(t.width); ++x)
                for (uint32_t y = 0; y < uint32_t(t.height); ++y)
                    if (!IsPassableCell(t, x, y) || IsTriggerCell(t, x, y)) ++occupied;
            const int32_t valuePerCell = objectValue / occupied;
            if (valuePerCell < 3 * bestValuePerCell / 4) continue;
            if (bestValuePerCell < 3 * valuePerCell / 4) {
                totalWeight = 0;
                candidates.clear();
                properties.clear();
                bestValuePerCell = valuePerCell;
            }
        }
        totalWeight += d->density;
        candidates.push_back(d);
        properties.push_back(candidate);
    }
    if (candidates.empty()) return nullptr;
    int32_t selected = rng.Next() % totalWeight;
    size_t i;
    for (i = 0; i < candidates.size(); ++i) {
        selected -= candidates[i]->density;
        if (selected < 0) break;
    }
    Definition& d = *At(candidates, i);
    *value = DefinitionValue(d, zone);
    return GenerateObject(d, properties[i], zone);
}

void Generator::ResetGroup(TreasureGroup& g) {
    g.objects.clear();
    g.outline.clear();
    for (MapCell& c : g.map.cells) c.Clear();
    g.hasGuard = false;
    g.ready = false;
    for (MapCell& c : g.map.cells) c.terrain = 0, c.frame = 0, c.flipX = false, c.flipY = false;
}

void Generator::DiscardGroup(TreasureGroup& g) {
    for (Object* o : g.objects) {
        ReleaseReservation(o);
        DeleteObject(o);
    }
    ResetGroup(g);
}

void Generator::MarkPlacementOutline(TreasureGroup& g) {
    g.ready = true;
    for (const Point& p : g.outline) g.map.Item(p.x, p.y, 0).placementOutline = true;
}

bool Generator::ObjectsAllowEntrances(const TreasureGroup& g) const {
    for (const Object* o : g.objects)
        if (!Traits(Type(o).type).canBeRemoved) return false;
    return true;
}

void Generator::GroupAddObject(TreasureGroup& g, Object* object, Point point) {
    g.objects.push_back(object);
    MapAddObject(g.map, *object, {point.x, point.y, 0});
}

bool Generator::AddGuard(TreasureGroup& g, Object* guard) {
    TraceOutline(g);
    const map::ObjectTypeRecord* last = nullptr;  // the last object's prototype is used after the loop
    for (Object* o : g.objects) {
        last = &Type(o);
        const MapPosition entrance{o->position.x - last->entranceX, o->position.y - last->entranceY, o->position.z};
        uint32_t direction = Traits(last->type).exitTop ? kRmgDirectionCount : kRmgDirectionNorthWest;
        while (direction--) {
            const MapPosition p{entrance.x + kRmgDirections[direction][0], entrance.y + kRmgDirections[direction][1],
                                entrance.z};
            MapCell& c = g.map.Item(p);
            if (c.objectEntrance || !c.IsPassable()) continue;
            c.SetObstacleFill(true);
            for (int32_t x = p.x - 1; x <= p.x + 1; ++x)
                for (int32_t y = p.y - 1; y <= p.y + 1; ++y) {
                    MapCell& n = g.map.Item(x, y, 0);
                    if (n.IsPassable() && !n.objectEntrance) n.SetPathClearance(false);
                }
        }
    }
    Prototype* guardProperties = guard->properties;
    for (size_t i = g.outline.size(); i--;) {
        const Point p = g.outline[i];
        if (!g.map.Item(p.x, p.y, 0).obstacleFill || !CanFitObject(g, guardProperties, {p.x, p.y, 0}))
            g.outline.erase(g.outline.begin() + ptrdiff_t(i));
    }
    if (g.outline.empty()) return false;
    if (!last) throw NotReproduced{"guard of an empty group"};
    Point guardPosition = g.outline[size_t(rng.Next()) % g.outline.size()];
    GroupAddObject(g, guard, guardPosition);
    guardPosition.x -= last->entranceX;
    guardPosition.y -= last->entranceY;
    const int32_t guardType = guardProperties->type->type;
    for (int32_t d = 0; d < kRmgDirectionCount; ++d) {
        const Point p{kRmgDirections[d][0] + guardPosition.x, kRmgDirections[d][1] + guardPosition.y};
        MapCell& c = g.map.Item(p.x, p.y, 0);
        if (!c.IsPassable()) continue;
        if (guardType == kObjBorderGuard && c.obstacleFill) continue;
        c.SetPathClearance(true);
        int32_t fan;
        uint32_t count;
        if (d & 1) fan = (d - 1) & kRmgDirectionMask, count = 3;
        else fan = d, count = 1;
        while (count--) {
            const Point n{kRmgDirections[fan][0] + p.x, kRmgDirections[fan][1] + p.y};
            if (n.x >= 0 && n.x < g.map.width && n.y >= 0 && n.y < g.map.height) {
                MapCell& next = g.map.Item(n.x, n.y, 0);
                if (!next.obstacleFill && !next.pathClearance && next.IsPassable()) next.SetPathClearance(true);
            }
            fan = (fan + 1) & kRmgDirectionMask;
        }
    }
    g.guardPosition = guardPosition;
    g.hasGuard = true;
    g.outline.clear();
    UpdateBounds(g);
    TraceOutline(g);
    return true;
}

bool Generator::CanFitObject(TreasureGroup& g, Prototype* p, MapPosition position) {
    const map::ObjectTypeRecord& t = *p->type;
    const int32_t objectType = t.type;
    const Point origin{position.x - t.entranceX, position.y - t.entranceY};
    auto at = [&](int32_t d) -> MapCell& {
        return g.map.Item(kRmgDirections[d][0] + origin.x, kRmgDirections[d][1] + origin.y, 0);
    };
    if (!Traits(objectType).exitTop)
        for (int32_t d = kRmgDirectionNorthWest; d < kRmgDirectionCount; ++d)
            if (at(d).objectEntrance) return false;
    for (int32_t d = 0; d < kRmgDirectionNorthWest; ++d) {
        const MapCell& c = at(d);
        if (c.objectEntrance) {
            if (c.objects.empty()) throw NotReproduced{"entrance without object"};
            const game::ObjectTypeTraits& n = Traits(Type(c.objects[0]).type);
            if (!n.canBeRemoved || !n.exitTop) return false;
        }
    }
    if (objectType != kObjMonster && objectType != kObjBorderGuard) {
        if (IsPlacementBlocked(g.map, p, position, -1, true)) return false;
    } else {
        if (IsPlacementBlocked(g.map, p, position, -1, false)) return false;
        int32_t d;
        for (d = 0; d < kRmgDirectionCount; ++d) {
            const MapCell& c = at(d);
            if (!c.objectEntrance && c.IsPassable() && !c.obstacleFill) break;
        }
        if (d == kRmgDirectionCount) return false;
    }
    return true;
}

bool Generator::TryAddObject(TreasureGroup& g, Object* object) {
    Prototype* p = object->properties;
    const map::ObjectTypeRecord& t = *p->type;
    const ZoneBounds b{t.width + 2, t.height + 2, g.map.width - 3, g.map.height - 3};
    std::vector<MapPosition> candidates;
    for (Object* existing : g.objects) {
        const map::ObjectTypeRecord& e = Type(existing);
        const MapPosition entrance{existing->position.x - e.entranceX, existing->position.y - e.entranceY,
                                   existing->position.z};
        int32_t end, first;
        if (Traits(e.type).exitTop) end = kRmgDirectionCount, first = 0;
        else end = 4, first = 1;
        for (int32_t d = end; d-- > first;) {
            const MapPosition position{entrance.x + kRmgDirections[d][0] + t.entranceX,
                                       entrance.y + kRmgDirections[d][1] + t.entranceY, entrance.z};
            if (position.x >= b.minimumX && position.x < b.maximumX && position.y >= b.minimumY &&
                position.y < b.maximumY && CanFitObject(g, p, position))
                candidates.push_back(position);
        }
    }
    if (candidates.empty()) return false;
    const MapPosition position = candidates[size_t(rng.Next()) % candidates.size()];
    GroupAddObject(g, object, {position.x, position.y});
    return true;
}

void Generator::UpdateBounds(TreasureGroup& g) {
    g.bounds = {32000, 32000, -32000, -32000};
    for (int32_t y = 0; y < g.map.height; ++y)
        for (int32_t x = 0; x < g.map.width; ++x) {
            const MapCell& c = g.map.Item(x, y, 0);
            if (!c.IsPassable() || c.objectEntrance || !c.pathClearance) {
                g.bounds.minimumX = std::min(g.bounds.minimumX, x);
                g.bounds.maximumX = std::max(g.bounds.maximumX, x + 1);
                g.bounds.minimumY = std::min(g.bounds.minimumY, y);
                g.bounds.maximumY = std::max(g.bounds.maximumY, y + 1);
            }
        }
}

void Generator::TraceOutline(TreasureGroup& g) {
    if (!g.outline.empty()) return;
    Point p{0, 0};
    for (p.y = 0; p.y < g.map.height; ++p.y) {
        for (p.x = 0; p.x < g.map.width; ++p.x) {
            const MapCell& c = g.map.Item(p.x, p.y, 0);
            if (c.objectEntrance || !c.IsPassable() || !c.pathClearance) break;
        }
        if (p.x < g.map.width) break;
    }
    if (p.x == g.map.width) return;
    --p.y;
    const Point start = p;
    int32_t direction = kRmgDirectionSouth;
    do {
        g.outline.push_back(p);
        int32_t attempts = 0;
        do {
            direction = (direction - kRmgCardinalStep) & kRmgDirectionMask;
            const Point n{p.x + kRmgDirections[direction][0], p.y + kRmgDirections[direction][1]};
            if (n.x < 0 || n.x >= g.map.width || n.y < 0 || n.y >= g.map.height) break;
            const MapCell& c = g.map.Item(n.x, n.y, 0);
            if (!c.objectEntrance && c.IsPassable() && c.pathClearance) break;
        } while (++attempts < kRmgDirectionCount / kRmgCardinalStep);
        p.x += kRmgDirections[direction][0], p.y += kRmgDirections[direction][1];
        direction = (direction - kRmgHalfTurn) & kRmgDirectionMask;
    } while (start != p);
}

void Generator::NoteTreasure(const Object* o, Stage stage) const {
    if (checkpoint) Note(stage, o ? Type(o).type << 16 | (Type(o).subtype & 0xffff) : -1);
}

int32_t Generator::FillTreasureGroup(Zone& zone, TreasureGroup& group, bool compact, int32_t value) {
    int32_t objectValue = 0, total;
    {
        Object* selected = nullptr;
        const MapPosition none{-1, -1, -1};
        for (int attempts = 0; attempts < 3; ++attempts) {
            selected = CreateTreasureObject(zone, value / 4, value, &objectValue, true, true, compact, none);
            NoteTreasure(selected);
            if (selected) break;
        }
        if (!selected) return 0;
        const map::ObjectTypeRecord& t = Type(selected);
        const Point position{int32_t((uint32_t(group.map.width) + uint32_t(t.width)) / 2),
                             int32_t((uint32_t(group.map.height) + uint32_t(t.height)) / 2)};
        GroupAddObject(group, selected, position);
        total = objectValue;
    }
    while (total < value) {
        const int32_t remainder = value - total;
        if (remainder < 1500 && remainder < total / 2) break;
        Object* next = nullptr;
        for (int attempts = 0;;) {
            for (int creation = 0; creation < 3; ++creation) {
                next = CreateTreasureObject(zone, remainder / 4, 5 * remainder / 4, &objectValue, false, true, compact,
                                            {-1, -1, -1});
                NoteTreasure(next);
                if (next) break;
            }
            if (!next) break;
            const bool added = TryAddObject(group, next);
            Note(Stage::TryAddObject, added);
            if (added) break;
            ReleaseReservation(next);
            DeleteObject(next);
            if (++attempts >= 3) {
                next = nullptr;
                break;
            }
        }
        if (!next) break;
        total += objectValue;
    }
    UpdateBounds(group);
    return total;
}

bool Generator::AssembleTreasureGroup(Zone& zone, TreasureGroup& group, bool compact, int32_t minimum,
                                      int32_t maximum) {
    // skips TRmgTreasureGroup::reset's TRmgMapItem::setTerrain GOG 0x546940 (dirt on the group's scratch map): only its
    // objects are copied out; Diff_RmgGenerate compares the generated map byte for byte.
    ResetGroup(group);
    const int32_t value = maximum <= minimum ? maximum : rng.Next() % (maximum - minimum) + minimum;
    const int32_t totalValue = FillTreasureGroup(zone, group, compact, value);
    if (!totalValue) return false;
    const int32_t guardValue = ZoneGuardValue(zone, totalValue);
    if (guardValue > 0) {
        Object* guard = CreateGuard(guardValue, zone);
        NoteTreasure(guard, Stage::CreateGuard);
        if (guard) {
            const bool added = AddGuard(group, guard);
            Note(Stage::AddGuard, added);
            if (!added) {
                DiscardGroup(group);
                DeleteObject(guard);
                return false;
            }
        }
    }
    TraceOutline(group);
    MarkPlacementOutline(group);
    return true;
}

void Generator::CommitTreasureGroup(TreasureGroup& group, MapPosition position) {
    group.position = position;
    for (size_t i = 0; i < group.objects.size(); ++i) {
        Object* o = group.objects[i];
        AddObject(o, {o->position.x + position.x, o->position.y + position.y, position.z});
    }
    const ZoneBounds b{std::max(0, -position.x), std::max(0, -position.y),
                       std::min(group.map.width, width - position.x), std::min(group.map.height, height - position.y)};
    for (int32_t y = b.minimumY; y < b.maximumY; ++y)
        for (int32_t x = b.minimumX; x < b.maximumX; ++x) {
            MapCell& destination = Item(position.x + x, position.y + y, position.z);
            const bool obstacleFill = destination.obstacleFill, pathClearance = destination.pathClearance;
            MapCell& source = group.map.Item(x, y, 0);
            if (destination.terrain != kTerrainWater && !source.pathClearance && source.IsPassable() &&
                !source.objectEntrance && destination.IsPassable() && !destination.objectEntrance) {
                destination.SetPathClearance(false);
                if (source.obstacleFill) destination.SetObstacleFill(true);
            }
            source.SetObstacleFill(obstacleFill);
            source.SetPathClearance(pathClearance);
        }
    for (size_t i = 0; i < group.objects.size(); ++i) CompletePlacement(group.objects[i]);
}

bool Generator::CanPlaceTreasureGroup(TreasureGroup& group, MapPosition position, Zone& zone) {
    const ZoneBounds bounds = group.bounds;
    const int32_t zoneIndex = zone.templateZone->zoneIndex;
    for (Object* o : group.objects) {
        const MapPosition placed{o->position.x + position.x, o->position.y + position.y, position.z};
        if (IsPlacementBlocked(*this, o->properties, placed, zoneIndex, true)) return false;
    }
    if (group.hasGuard) {
        const MapPosition guard{position.x + group.guardPosition.x, position.y + group.guardPosition.y, position.z};
        if (guard.x < 1 || guard.x + 1 >= width || guard.y < 1 || guard.y + 1 >= height) return false;
        for (int32_t x = guard.x - 1; x <= guard.x + 1; ++x)
            for (int32_t y = guard.y - 1; y <= guard.y + 1; ++y) {
                const MapCell& c = Item(x, y, guard.z);
                if (c.objectEntrance) {
                    if (c.objects.empty()) throw NotReproduced{"entrance without object"};
                    if (Type(c.objects[0]).type == kObjMonster) return false;
                }
            }
    }
    int32_t firstDirection = 0, lastDirection = kRmgDirectionCount;
    const bool waterZone = zone.terrain == kTerrainWater;
    if (group.objects.empty()) throw NotReproduced{"empty group"};
    const Object* lastObject = group.objects.back();
    const map::ObjectTypeRecord& t = Type(lastObject);
    const Point entrance{lastObject->position.x - t.entranceX, lastObject->position.y - t.entranceY};
    if (!Traits(t.type).exitTop) firstDirection = 1, lastDirection = 4;
    int32_t d;
    for (d = firstDirection; d < lastDirection; ++d) {
        Point p{kRmgDirections[d][0] + entrance.x, kRmgDirections[d][1] + entrance.y};
        const MapCell& source = group.map.Item(p.x, p.y, 0);
        if (!source.pathClearance || !source.IsPassable() || source.objectEntrance || !source.placementOutline) continue;
        p.x += position.x, p.y += position.y;
        if (p.x < 0 || p.x >= width || p.y < 0 || p.y >= height) continue;
        const MapCell& destination = Item(p.x, p.y, position.z);
        if ((destination.terrain == kTerrainWater) == waterZone && destination.IsPassable() &&
            !destination.objectEntrance && destination.pathClearance)
            break;
    }
    if (d == lastDirection) return false;
    const bool allowEntrances = ObjectsAllowEntrances(group) && !group.hasGuard;
    if (!HasConnectedOutline(group.outline, position, allowEntrances, zone, true)) return false;
    for (int32_t y = bounds.minimumY; y < bounds.maximumY; ++y)
        for (int32_t x = bounds.minimumX; x < bounds.maximumX; ++x) {
            const MapCell& source = group.map.Item(x, y, 0);
            if (!source.pathClearance) {
                const int32_t mx = x + position.x, my = y + position.y;
                if (mx < width && my < height && Item(mx, my, position.z).objectEntrance) return false;
            }
        }
    return true;
}

bool Generator::PlaceTreasureGroup(TreasureGroup& group, Zone& zone, int32_t spacing) {
    const int32_t zoneIndex = zone.templateZone->zoneIndex;
    std::vector<MapPosition> candidates;
    ZoneBounds b = zone.bounds;
    const ZoneBounds g = group.bounds;
    b.minimumY -= g.minimumY;
    MapPosition position = zone.levelPosition;
    position.y = b.minimumY;
    b.maximumX += 1 - g.maximumX;
    b.maximumY += 1 - g.maximumY;
    b.minimumX -= g.minimumX;
    const Point center{(g.minimumX + g.maximumX) / 2, (g.minimumY + g.maximumY) / 2};
    for (; position.y < b.maximumY; ++position.y)
        for (position.x = b.minimumX; position.x < b.maximumX; ++position.x) {
            const MapCell& c = Item(position.x + center.x, position.y + center.y, position.z);
            // asm 0x5471f6..0x5471fd and 0x547225..0x547233: the 16-bit distance and the spacing compare unsigned.
            if (c.zone == zoneIndex && uint32_t(c.objectDistance) >= uint32_t(spacing) &&
                CanPlaceTreasureGroup(group, position, zone)) {
                if (uint32_t(c.objectDistance) > uint32_t(spacing)) {
                    spacing = c.objectDistance;
                    candidates.clear();
                }
                candidates.push_back(position);
            }
        }
    if (candidates.empty()) return false;
    position = candidates[size_t(rng.Next()) % candidates.size()];
    CommitTreasureGroup(group, position);
    return true;
}

void Generator::PlaceZoneTreasures(Zone& zone) {
    // skips TRmgTreasureGroup::reset's TRmgMapItem::setTerrain GOG 0x546940 (dirt on the group's scratch map): only its
    // objects are copied out; Diff_RmgGenerate compares the generated map byte for byte.
    const TemplateZone& slot = *zone.templateZone;
    TreasureGroup group;
    bool finished[kRmgTreasureBands];
    int32_t density = 0, product = 1;
    for (int band = 0; band < kRmgTreasureBands; ++band) {
        if (slot.treasure[band].maximum >= 100 && slot.treasure[band].density > 0) {
            finished[band] = false;
            // (a custom rmg.txt's densities can overflow both: the image's add / imul wrap)
            density = int32_t(uint32_t(density) + uint32_t(slot.treasure[band].density));
            product = int32_t(uint32_t(product) * uint32_t(slot.treasure[band].density));
        } else {
            finished[band] = true;
        }
    }
    if (density == 0) return;
    // sqrt 0x617b94, then _ftol 0x6179d4 (FISTP m64, the low dword): a wrapped negative density gives sqrt's NaN,
    // which is 0 here (DI2-Q7-1).
    const int32_t spacing = zone.terrain == kTerrainWater ? Ftol(std::sqrt(double(1600 / density)))
                                                          : Ftol(std::sqrt(double(800 / density)));
    int32_t count[kRmgTreasureBands] = {0, 0, 0}, step[kRmgTreasureBands] = {0, 0, 0};
    for (int band = 0; band < kRmgTreasureBands; ++band)
        if (slot.treasure[band].maximum >= 100 && slot.treasure[band].density > 0)
            step[band] = product / slot.treasure[band].density;
    for (;;) {
        int32_t selected = -1, minimumCount = 0;
        for (int band = 0; band < kRmgTreasureBands; ++band)
            if (!finished[band] && (selected == -1 || count[band] < minimumCount))
                minimumCount = count[band], selected = band;
        if (selected == -1) break;
        count[selected] = int32_t(uint32_t(count[selected]) + uint32_t(step[selected]));
        auto attempt3 = [&](bool compact) {
            int attempt;
            for (attempt = 0; attempt < 3; ++attempt) {
                const bool assembled = AssembleTreasureGroup(zone, group, compact, slot.treasure[selected].minimum,
                                                             slot.treasure[selected].maximum);
                Note(Stage::AssembleTreasureGroup, assembled);
                if (assembled) {
                    const bool placed = PlaceTreasureGroup(group, zone, spacing);
                    Note(Stage::PlaceTreasureGroup, placed);
                    if (placed) break;
                    DiscardGroup(group);
                }
            }
            return attempt;
        };
        int attempt = attempt3(false);
        if (attempt < 3) continue;
        attempt = attempt3(true);
        if (attempt == 3) finished[selected] = true;
    }
}

// --- Prisons, seer huts, keymaster tents ---------------------------------------------------------------------------

int32_t SelectPrisonHeroFrom(uint8_t (&disabled)[kRmgHeroCount], int32_t mapVersion, Random& rng,
                             const uint8_t* excluded) {
    int32_t available = 0, hero;
    if (excluded) {
        for (hero = 0; hero < kRmgHeroCount; ++hero)
            if (!disabled[hero] && !excluded[hero]) ++available;
        if (available > 0) {
            int32_t r = rng.Range(0, available - 1);
            for (hero = 0; hero < kRmgHeroCount; ++hero)
                if (!disabled[hero] && !excluded[hero]) {
                    if (r < 1) {
                        disabled[hero] = 1;
                        return hero;
                    }
                    --r;
                }
        }
        return -1;
    }
    const int32_t count = mapVersion >= kMapAb ? 145 : 128;
    for (hero = count - 1; hero >= 0; --hero)
        if (!disabled[hero]) ++available;
    if (!available) return -1;
    int32_t selected = rng.Next() % available;
    for (hero = count - 1; hero >= 0; --hero)
        if (!disabled[hero] && --selected < 0) break;
    disabled[hero] = 1;
    return hero;
}

int32_t PrisonExclusionFrom(const std::array<int32_t, kRmgPlayerCount>& record, uint8_t (&excluded)[kRmgHeroCount]) {
    int32_t outside = 0;
    for (uint8_t& e : excluded) e = 0;
    for (const int32_t hero : record) {
        if (hero == -1) continue;
        if (hero < 0 || hero >= kRmgHeroCount) {
            ++outside;
            continue;
        }
        excluded[hero] = 1;
    }
    return outside;
}

int32_t Generator::SelectPrisonHero() {
    const bool fixed = mod::Current().hd.fixRmgStartingHeroInPrison;
    return SelectPrisonHeroFrom(disabledHeroes, mapVersion, rng, fixed ? prisonExcluded : nullptr);
}

void Generator::CalculateQuestZoneDistances(Zone& origin) {
    std::vector<Zone*> pending;
    for (auto& z : zones) z->questPlacementScore = 20000;
    origin.questPlacementScore = 0;
    pending.push_back(&origin);
    while (!pending.empty()) {
        Zone* current = pending.back();
        pending.pop_back();
        const int32_t distance = current->questPlacementScore + 1;
        for (const ZoneConnection& c : current->templateZone->connections) {
            Zone* next = &ZoneAt(c.destination->zoneIndex);
            if (next->questPlacementScore > distance) {
                next->questPlacementScore = distance;
                size_t first = 0, last = pending.size(), middle;
                while (true) {
                    middle = (first + last) >> 1;
                    if (first >= last) break;
                    if (next->questPlacementScore < pending[middle]->questPlacementScore) first = middle + 1;
                    else last = middle;
                }
                pending.insert(pending.begin() + ptrdiff_t(middle), next);
            }
        }
    }
}

bool Generator::PlaceQuestGroup(TreasureGroup& group, Zone& origin) {
    std::vector<Zone*> candidates;
    CalculateQuestZoneDistances(origin);
    for (auto& z : zones) {
        const int32_t distance = z->questPlacementScore;
        if (distance == 1) z->questPlacementScore = 1000 + rng.Next() % 10;
        else z->questPlacementScore = distance * 10 + rng.Next() % 10;
    }
    for (auto& zp : zones) {
        Zone* z = zp.get();
        if (z == &origin || z->templateZone->kind == kZoneJunction || z->questPlacementScore > 2000 ||
            z->terrain == kTerrainWater)
            continue;
        size_t insertion = 0;
        while (insertion < candidates.size() && z->questPlacementScore >= candidates[insertion]->questPlacementScore)
            ++insertion;
        candidates.insert(candidates.begin() + ptrdiff_t(insertion), z);
    }
    for (Zone* z : candidates)
        if (PlaceTreasureGroup(group, *z, 1)) return true;
    return false;
}

bool Generator::PlaceSeerHutForArtifact(Object* object) {
    Object* seerHut = object->seerHut;
    const std::vector<game::ArtifactInfo>& arts = *data.artifacts;
    auto eligible = [&](int32_t a) {
        return !arts[size_t(a)].disabled && !usedQuestArtifacts[a] && (arts[size_t(a)].artClass & map::kArtClassTreasure);
    };
    int32_t available = 0, artifact;
    for (artifact = 0; artifact < kRmgArtifactCount; ++artifact)
        if (eligible(artifact)) ++available;
    if (available < kLowQuestArtifactCount) questArtifactPoolLow = true;
    if (!available) return false;
    int32_t selected = rng.Next() % available;
    for (artifact = 0; artifact < kRmgArtifactCount; ++artifact)
        if (eligible(artifact) && selected-- <= 0) break;
    seerHut->artifact = artifact;
    std::vector<Prototype*>& artifacts = prototypes[kObjArtifact];
    size_t index = 0;
    while (index < artifacts.size() && artifacts[index]->type->subtype != artifact) ++index;
    Prototype* properties = At(artifacts, index);
    --object->properties->refCount;
    object->properties = properties;
    ++properties->refCount;
    Zone& origin = ZoneAt(Item(object->position).zone);
    // Inlined here: TRmgTreasureGroup::reset GOG 0x535040 (in TreasureGroup's constructor)
    // covers: type_random_map::type_random_map GOG 0x530fb0 via TreasureGroup::TreasureGroup -> CellGrid::Allocate
    TreasureGroup group;
    const map::ObjectTypeRecord& t = Type(seerHut);
    const Point position{int32_t((uint32_t(group.map.width) + uint32_t(t.width)) / 2),
                         int32_t((uint32_t(group.map.height) + uint32_t(t.height)) / 2)};
    GroupAddObject(group, seerHut, position);
    UpdateBounds(group);
    TraceOutline(group);
    MarkPlacementOutline(group);
    const bool placed = PlaceQuestGroup(group, origin);
    Note(Stage::PlaceQuestGroupForSeerHut, placed);
    if (!placed) {
        const int32_t value = DefinitionValue(*object->definition, origin);
        ReplaceObjectWithTreasure(object, value);
        return false;
    }
    usedQuestArtifacts[artifact] = 1;
    nextSeerHutPrototypeIndex = int32_t(size_t(nextSeerHutPrototypeIndex + 1) % prototypes[kObjSeer].size());
    return true;
}

bool Generator::PlaceKeyTentGuard(Object* object, int32_t maxValue) {
    const int32_t color = Type(object).subtype;
    std::vector<Prototype*>& guards = prototypes[kObjBorderGuard];
    size_t index = 0;
    while (index < guards.size() && guards[index]->type->subtype != color) ++index;
    if (index == guards.size()) return false;
    Zone& origin = ZoneAt(Item(object->position).zone);
    Prototype* properties = guards[index];
    // covers: type_random_map::type_random_map GOG 0x530fb0 via TreasureGroup::TreasureGroup -> CellGrid::Allocate
    TreasureGroup group;
    Object* guard = NewObject(properties);
    auto nextColor = [&]() {
        nextKeyTentColor = 0;
        while (size_t(nextKeyTentColor) < disabledKeyTents.size() && disabledKeyTents[size_t(nextKeyTentColor)])
            ++nextKeyTentColor;
    };
    At(disabledKeyTents, size_t(color)) = 1;
    nextColor();
    bool placed = false;
    bool filled = FillTreasureGroup(origin, group, false, maxValue) != 0;
    if (filled) {
        filled = AddGuard(group, guard);
        Note(Stage::AddGuardForKeyTent, filled);
    }
    if (filled) {
        UpdateBounds(group);
        TraceOutline(group);
        MarkPlacementOutline(group);
        placed = PlaceQuestGroup(group, origin);
        Note(Stage::PlaceQuestGroupForKeyTent, placed);
    } else {
        DeleteObject(guard);
    }
    if (placed) return true;
    DiscardGroup(group);
    disabledKeyTents[size_t(color)] = 0;
    nextColor();
    return false;
}

void Generator::RemoveObject(Object* object) {
    const map::ObjectTypeRecord& t = Type(object);
    const MapPosition position = object->position;
    auto found = std::find(objects.begin(), objects.end(), object);
    if (found == objects.end()) throw NotReproduced{"removing an object not on the map"};
    objects.erase(found);
    --objectCountByType[t.type];
    const int32_t zone = Item(position.x - t.entranceX, position.y - t.entranceY, position.z).zone;
    if (zone >= 0) --ZoneAt(zone).objectCountByType[t.type];
    if (t.type == kObjBorderGuard) {
        At(disabledKeyTents, size_t(t.subtype)) = 0;
        nextKeyTentColor = 0;
        while (size_t(nextKeyTentColor) < disabledKeyTents.size() && disabledKeyTents[size_t(nextKeyTentColor)])
            ++nextKeyTentColor;
    }
    for (int32_t cy = 0; cy < t.height; ++cy) {
        const int32_t y = position.y - cy;
        if (y < 0 || y >= height) continue;
        for (int32_t cx = 0; cx < t.width; ++cx) {
            const int32_t x = position.x - cx;
            if (x < 0 || x >= width) continue;
            if (!IsPassableCell(t, uint32_t(cx), uint32_t(cy)) || IsTriggerCell(t, uint32_t(cx), uint32_t(cy))) {
                MapCell& c = Item(x, y, position.z);
                auto entry = std::find(c.objects.begin(), c.objects.end(), object);
                if (entry == c.objects.end()) throw NotReproduced{"removing an object not in its cell"};
                c.objects.erase(entry);
                if (c.objects.empty()) c.objectEntrance = false, c.passable = true;
                c.objectDistance = 32700;
            }
        }
    }
}

void Generator::ReplaceObjectWithTreasure(Object* object, int32_t value) {
    const MapPosition position = object->position;
    RemoveObject(object);
    Zone& zone = ZoneAt(Item(position).zone);
    int32_t actualValue;
    Object* replacement = CreateTreasureObject(zone, value, value * 3 / 2, &actualValue, false, false, false, position);
    if (replacement) AddObject(replacement, position);
}

}  // namespace h3::rmg
