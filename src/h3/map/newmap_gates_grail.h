#pragma once
// Two steps of game::newMap 0x4bfb30 (0x4bfc30) after the random objects and events (processRandomObjects,
// randomizeEvents): game::matchUndergroundGates 0x4c0820 (0x4c0920) and game::randomizeHolyGrail 0x4c0530 (0x4c0630)
// with NewmapCell::isDiggable 0x4fd340 (0x4fd060). Checked against the instructions of both builds (identical code; HD
// Mod patches none of them, SoD_SP hooks the randomizeEvents call in newMap at 0x4bfcbe — not ported); spec —
// re/notes/h3m.md §13.
#include <cstdint>
#include <vector>

#include "h3/core/random.h"
#include "h3/game/hero_state.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_objects.h"

namespace h3::map {

// The subterranean gates of the game object (H3API subterraneanGatesDestination / subterraneanGatesID). game::
// randomizeEvents 0x4c0980 (0x4c0a80) fills them: for every entrance cell (flag 0x1000) of a gate (object type 103),
// level by level, row by row, the cell's data becomes the gate's index, `positions` gets the packed position (x bits
// 0..9, y bits 16..25, z bits 26..29; bits 10..15 and 30..31 are stack bits of randomizeEvents) and `exits` −1.
struct UndergroundGates {
    std::vector<uint32_t> positions;  // game+0x4e78c (VC6 vector: begin at +0x4e790)
    std::vector<int32_t> exits;       // game+0x4e79c (begin at +0x4e7a0): the index of the paired gate, < 0 none
};

// game::matchUndergroundGates: every gate i without a pair (exits[i] < 0; the last gate is never taken as i) is paired
// with the nearest later unpaired gate j on another level (z bits differ): the distance is
// _ftol(sqrt(double(dx² + dy²))) of the 10-bit signed x and y, the first of equal distances wins; then exits[i] = j and
// exits[j] = i. Gates without a candidate stay unpaired. 0, or kNotReproduced: `exits` is shorter than `positions` (the
// original reads past it).
int MatchUndergroundGates(UndergroundGates& g);

// What NewmapCell::isDiggable reads besides the cell, all through pH3Main.
struct DigContext {
    const MapObjects* objects = nullptr;  // objects and templates (holes, type 124), boats (+0x06 visible, +0x0C type)
    const std::vector<game::HeroState>* heroes = nullptr;  // pH3Main->heroes: only for a hero cell (type 34)
};

// NewmapCell::isDiggable: not on water (8) or rock (9), the "can dig" flag (0x40) set, and the cell's object — a
// visible hero's or boat's objectTypeUnder/objectType instead of 34/8 (an invisible one counts as 0) — is nothing (0),
// the grail (36) or type 3 without a hole (124) among the objects drawn in the cell. 1, 0, or kNotReproduced: a hero
// cell with data −1 (the original dereferences NULL) or past the heroes, a boat index past the boats, a drawn object or
// its template past the lists (the original reads without checks).
int IsDiggable(const MapCell& c, const DigContext& ctx);

// The grail fields of the game object (H3API H3Main::Grail): game::setupOrigData sets −1, −1, 0xFF, 0x7F, 0; a grail
// object (readObject, type 36) sets x, y, z and the radius.
struct GrailState {
    int16_t x = -1, y = -1;  // +0x1f690, +0x1f692
    uint8_t z = 0xFF;        // +0x1f694
    uint8_t radius = 0x7F;   // +0x1f695
    uint8_t present = 0;     // +0x1f696: the map has a grail
};

// The grail state after setupOrigData and loadMap: the grail object's x, y, z and radius over setupOrigData's values.
GrailState GrailAfterLoad(const Grail& g);

struct GrailContext {
    const MapBody* body = nullptr;        // NewfullMap +0xD0 (cells), +0xD4 (size), +0xD8 (underground)
    int32_t mapWidth = 0, mapHeight = 0;  // globals 0x6783c8, 0x6783cc (0x6773e8, 0x6773ec)
    int8_t obeliskCount = 0;              // game+0x4e3e8: randomizeEvents counts the obelisks (type 57)
    DigContext dig;
};

// game::randomizeHolyGrail. Radius 0 with a position (x != −1): present = 1. No position: nothing unless there are
// obelisks; then the centre (width / 2, height / 2), level Range(1, underground + 1) − 1, radius 0x7F. Then the square
// of cells within the radius, clamped to columns 10..width − 10 and rows 9..width − 9 (the width for both), is counted
// for diggable cells (IsDiggable); with none, the level flips (z = 1 − z) and the count is repeated, at most
// underground + 1 times in all. Then Range(0, count − 1) picks the cell (columns outer, rows inner) that becomes x, y
// with present = 1; with no diggable cell nothing is set (the level stays flipped). 0, or kNotReproduced: a cell read
// outside the cell array (a level past the map — e.g. the flip on a map without underground — or a size that does not
// match) or IsDiggable's cases.
int RandomizeHolyGrail(GrailState& g, const GrailContext& ctx, Random& rng);

}  // namespace h3::map
