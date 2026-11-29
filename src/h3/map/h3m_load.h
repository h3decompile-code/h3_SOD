#pragma once
// The map body and the whole map: NewfullMap::read 0x4fdce0 (0x4fda00) and game::loadMap 0x4c2110 (0x4c2210), checked
// against the instructions (identical in both builds); spec — re/notes/h3m.md §3.6, §4.2.
#include <cstdint>
#include <functional>
#include <vector>

#include "h3/map/h3m_events.h"
#include "h3/map/h3m_header.h"
#include "h3/map/h3m_library.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_objects.h"
#include "h3/map/h3m_scenario.h"

namespace h3::map {

// What NewfullMap::read fills: the cells, the templates and objects with the lists they feed (in NewfullMap and in the
// game object), the global timed events.
struct FullMap {
    MapBody body;                    // NewfullMap+0xD0..+0xD8 and pH3TileVision
    MapObjects objects;              // templateDefs carry over between reads, as NewfullMap+0x20 does
    std::vector<TimedEvent> events;  // NewfullMap+0x80

    // NewfullMap::NewfullMap GOG 0x4fd060: no cells (m_cellData 0) and every list empty (the members' constructors).
    FullMap();
    // NewfullMap::~NewfullMap GOG 0x4fd1e0: close (the cells and the map object data freed) and the sprites disposed;
    // the members' destructors free the rest. The DEF sprites are the resource cache's here.
    ~FullMap();
    FullMap(const FullMap&) = default;
    FullMap(FullMap&&) = default;
    FullMap& operator=(const FullMap&) = default;
    FullMap& operator=(FullMap&&) = default;
};

struct FullMapReadContext {
    // readMapObjects: objects.objects.body is set to the map's cells, objects.rebuildIndex to the library's index (when
    // there is a library); version and the map size of objects.objects are the caller's (loadMap: mapInfo's).
    MapObjectsReadContext objects;
    ObjectLibrary* library = nullptr;  // NewfullMap+0xDC: rebuildObjectTypeIndex, setObjectType
    std::function<void()> progress;    // incProgressBar(1) 0x4ed930 (0x4ed630) after the cells
};

// NewfullMap::read GOG 0x4fd690 (file, size, underground, version): init (fresh cells and visibility, the quests
// deleted), the cell layers, the lists cleared (all but the template DEFs +0x20 and the grail), readMapObjects,
// readTimedEventList, resolveRandomDwellings, placeObject(i, 1) for every object and initializeShipyardBoatPositions.
// 0, −1 (a failed read; the state is then partial, as in the original) or kNotReproduced (a size the allocation cannot
// hold, or a step that is not reproduced).
int ReadFullMap(MapFile& f, int32_t size, uint8_t underground, int32_t version, FullMap& m, FullMapReadContext& ctx);

// What game::loadMap fills.
struct LoadedMap {
    MapHeader header;        // mapInfo (game+0x1f86c)
    ScenarioState scenario;  // the data before the map body (§3)
    FullMap map;             // NewfullMap (game+0x1fb70) and the game lists
};

struct LoadMapContext {
    ScenarioReadContext scenario;
    // map.objects.objects: version, the map size, scenario, header and artifactBanned are set from what loadMap reads;
    // the rest (RNG, creatures, spells, towns, seer huts, the lobby, ...) is the caller's game state.
    FullMapReadContext map;
};

// game::loadMap(file): the header and the data before the map body (ReadScenario), the monster identifiers cleared
// (§3.6; the monolith vectors cleared there are not modelled), then NewfullMap::read with mapInfo's size, underground
// flag and version. 0 (true), −1 (false: a failed read) or kNotReproduced (ScenarioResult::Unsupported, or what
// ReadFullMap does not reproduce). game::newMap does not check the result.
int LoadMap(MapFile& f, LoadedMap& m, LoadMapContext& ctx);

}  // namespace h3::map
