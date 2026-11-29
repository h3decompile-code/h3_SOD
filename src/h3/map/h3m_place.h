#pragma once
// Object placement on the map cells: what NewfullMap::read 0x4fdce0 (0x4fda00) does after the objects and events are
// read and the random dwellings resolved (h3m_resolve.h): NewfullMap::placeObject(i, 1) for every object, then
// NewfullMap::initializeShipyardBoatPositions. Checked against the instructions; spec — re/notes/h3m.md §4.4.
//
// Every cell keeps the list of object parts drawn in it (MapCell::draws, H3MainSetup::DrawItem) and, from that list,
// the object it "belongs" to (calcCellExtra): the object type and subtype, the drawn object index, the object data and
// the access flags (0x1000 entrance, 0x100 blocked, 0x40 can dig, 0x80 animated).
//
// Not reproduced (kNotReproduced): templates larger than the 8×6 mask (the original throws std::out_of_range from
// bitset<48>::test or writes past its 48-byte height map), a template index past the list, a cell outside the cell
// array, a hero in a cell without PlaceContext::heroes (while a map is read no hero stands on it), a boat index past the
// boat list, a town entrance under a boat (the original writes into the town), a template without a DEF (the original
// dereferences NULL).
#include <cstdint>
#include <functional>
#include <vector>

#include "h3/game/hero_state.h"

#include "h3/map/h3m_map.h"
#include "h3/map/h3m_objects.h"

namespace h3::map {

// The objects (s.objects), their templates (s.templates) and the templates' DEFs (s.templateDefs, NewfullMap+0x20; the
// animation flag) come from MapObjects as readMapObjects leaves them; the boats (s.boats) are lifted and put back.
struct PlaceContext {
    MapBody* body = nullptr;              // NewfullMap+0xD0 (cells), +0xD4 (size), +0xD8 (underground)
    int32_t mapWidth = 0, mapHeight = 0;  // globals 0x6783c8, 0x6783cc (the map size)
    // A hero in a cell (objects placed during the game, H3Main::PlaceObjectOnMap): pH3Main->heroes and the hero's
    // type_obscuring_object::restoreCell (obscure false) / obscureCell(HERO, id) (obscure true), which return 0 or
    // kNotReproduced (h3/adv/pathfinder.h). Without them a hero cell is not reproduced.
    std::vector<game::HeroState>* heroes = nullptr;
    std::function<int(game::HeroState& hero, bool obscure)> heroCell;
};

// NewfullMap::placeObject 0x506170 (0x505e60)(index, flag): spreads object `index` over the cells of its template
// (dx columns left of and dy rows above its position, inside the map). Grails, heroes, random heroes, hero placeholders
// and boats (types 36, 34, 70, 214, 8) are skipped; an event (26) writes itself into the cells of its entrances (type
// 26, its data, flags 0x100 and 0x1000 cleared); any other object gets an ObjectDraw in each cell (DrawItem) and the
// cell is recalculated (CalculateCellExtra with `flag`). 0 or kNotReproduced.
int PlaceObject(uint32_t index, uint8_t flag, MapObjects& s, const PlaceContext& ctx);

// NewfullMap::calculateCellExtra 0x506060 (0x505d50)(cell, flag): nothing for an event cell (also under a boat or a
// visible hero); otherwise a hero in the cell is lifted (restoreCell), then a boat in the cell (RestoreCell), the cell
// is recalculated from its drawing list (calcCellExtra 0x505c60 (0x505950)) and the hero (obscureCell(34, its id)) and
// the boat (ObscureCell(8, its index)) are put back. With `flag` the cell data
// is first written back into the object drawn in the cell before, and the data of the object found is copied into the
// cell. 0 or kNotReproduced.
int CalculateCellExtra(MapCell& c, uint8_t flag, MapObjects& s, const PlaceContext& ctx);

// NewfullMap::initializeShipyardBoatPositions 0x501430 (0x501150): for every shipyard entrance cell (flag 0x1000,
// type 87) the first of 12 positions around it (table 0x67faf8 (0x67eb00)) that is inside the map and is water,
// accessible and either no entrance or a boat becomes the boat position: bits 8..15 (x) and 16..23 (y) of the data of
// the shipyard cells (type 87) from x−1 to x+1 in the entrance's row. 0 or kNotReproduced (a cell outside the array).
int InitializeShipyardBoatPositions(MapBody& m, int32_t mapWidth, int32_t mapHeight);

// PlaceObject(i, 1) for every object in order, then InitializeShipyardBoatPositions. 0 or kNotReproduced (the state is
// then not meaningful).
int PlaceObjects(MapObjects& s, const PlaceContext& ctx);

}  // namespace h3::map
