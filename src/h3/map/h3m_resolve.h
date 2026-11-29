#pragma once
// After the objects are read: NewfullMap::setObjectType 0x506570 (0x506260) and NewfullMap::resolveRandomDwellings
// 0x5031b0 (0x502ea0), checked against the instructions (identical in both builds); spec — re/notes/h3m.md §6.13.
#include <cstdint>

#include "h3/map/h3m_library.h"
#include "h3/map/h3m_objects.h"
#include "h3/res/loader.h"

namespace h3::map {

// setObjectType(obj, type, subtype, terrain): the last library template of the type with that subtype (and, unless
// terrain is −1, that terrain bit) becomes the object's template; a library template not used by the map yet is first
// appended to the map's templates (its +42 index := the new position) with its DEF (GetSprite). 0 or kNotReproduced
// (no such library template — the original reads entry −1 —, or a terrain of 10 or more — bitset::test throws).
int SetObjectType(MapObject& o, int32_t type, int32_t subtype, int32_t terrain, MapObjects& s, ObjectLibrary& library,
                  res::ResourceContext& rc);

// resolveRandomDwellings: every random dwelling (216..218) becomes a creature dwelling. The faction comes from the
// linked town's setup (searched by identifier from the end) or pickAlignment over the faction mask; the level is
// Range(min, max); the creature kTownCreatures[faction][level] picks the dwelling (17 by its subtype in the exe table,
// or 20/1 for creature 32; none — the dwelling is left as it is). The object is moved right past the bottom-row cells of
// the new template that are passable and not entrances, then a generator is set up as readGeneratorData does. 0 or
// kNotReproduced (a missing linked town, faction·14 + level outside the table, a template wider than 48 cells whose
// bottom row is all passable, or what SetObjectType/InitDwelling do not reproduce). A temporary generator is reused
// across the loop in the original; every field it keeps is rewritten, so a fresh one per dwelling is equivalent.
int ResolveRandomDwellings(MapObjects& s, ObjectLibrary& library, res::ResourceContext& rc, const ObjectReadContext& ctx);

}  // namespace h3::map
