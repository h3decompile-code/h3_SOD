#pragma once
// HD.SoD's always-on logic hooks that need the game's types (block A7; the flags are mod::Options::Hd).
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_objects.h"
#include "h3/mod/options.h"

namespace h3::mod {

// HD.SoD's HiHook 0x4ce5c0 on game::getHeroBoat (handler 0x010486a0): HD's one dummy boat for the whole process,
// allocated on the first miss as operator new(0x28) zeroed with +0x24 = 1, then kept with whatever its callers wrote
// into it (never reset, never in the game's boats).
inline map::Boat& HdDummyBoatStorage() {
    static map::Boat dummy = [] {
        map::Boat b;
        b.x = b.y = b.z = 0;
        b.hero = 0;
        b.unknown24 = 1;
        return b;
    }();
    return dummy;
}
// getHeroBoat(hero, occupied) found nothing (`found` null): with the hook in force (occupied only) the dummy, else
// null as the original.
inline map::Boat* HeroBoatOrDummy(map::Boat* found, bool occupied) {
    if (found || !occupied || !Current().hd.sodHeroBoatDummy) return found;
    NoteChange("HD.SoD: getHeroBoat's dummy boat");
    return &HdDummyBoatStorage();
}

// HD.SoD's restoreCell / obscureCell guards (sodCellGuards): true when the guard is in force and the location is
// outside the map (x or y outside 0..size - 1, z below 0 or above the underground byte, read as a signed char): the
// call does nothing at all. x, y, z as the guard reads them: the packed location's sign-extended 10 / 10 / 4 bits for
// restoreCell, the object's own shorts for obscureCell.
inline bool HdCellOutside(int32_t x, int32_t y, int32_t z, const map::MapBody& body) {
    if (!Current().hd.sodCellGuards) return false;
    if (x >= 0 && x < body.size && y >= 0 && y < body.size && z >= 0 && z <= int8_t(body.underground)) return false;
    NoteChange("HD.SoD: restoreCell / obscureCell outside the map");
    return true;
}

}  // namespace h3::mod
