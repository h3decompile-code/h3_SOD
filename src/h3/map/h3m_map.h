#pragma once
// .h3m map body: NewfullMap (H3API H3MainSetup) and NewfullMap::read 0x4fdce0 (0x4fda00). Implemented so far:
// NewfullMap::init 0x4fdb40 (0x4fd860), readMapLayer 0x4fe870 (0x4fe590) and readObjectType 0x503dd0 (0x503ac0), all
// checked against the instructions; spec — re/notes/h3m.md §4, §5.
#include <cstdint>
#include <string>
#include <vector>

#include "h3/game/adventure_data.h"
#include "h3/map/h3m_io.h"
#include "h3/res/lodset.h"

namespace h3::map {

constexpr size_t kCellSize = 0x26;

// One cell of an object's picture in a cell's drawing list (H3API H3ObjectDraw, 4 bytes), inserted by
// H3MainSetup::DrawItem 0x505880 (0x505570); see h3m_place.h.
struct ObjectDraw {
    uint16_t object = 0;  // +0: index of the object (CObject, NewfullMap+0x10; H3API calls it "sprite")
    uint8_t tile = 0;     // +2: the cell inside the template, (dy << 4) | dx, counted from the bottom right corner
    uint8_t layer = 0;    // +3: the object's height in that cell (generateHeightMap), compared as a signed byte
    bool operator==(const ObjectDraw& o) const { return object == o.object && tile == o.tile && layer == o.layer; }
};

// NewmapCell (H3API H3MapItem), constructor 0x4fdca0 (0x4fd9c0).
struct MapCell {
    uint32_t setup = 0;            // +00: object data
    uint8_t terrain = 0;           // +04: 0 dirt ... 8 water, 9 rock
    uint8_t terrainSprite = 0;     // +05
    uint8_t river = 0;             // +06
    uint8_t riverSprite = 0;       // +07
    uint8_t road = 0;              // +08
    uint8_t roadSprite = 0;        // +09
                                   // +0A..+0B: not initialized by the original
    uint16_t flags = 0;            // +0C: mirror bits and canDig/animated (low byte), access (high byte)
    std::vector<ObjectDraw> draws; // +0E: VC6 vector of the object parts drawn in the cell, in drawing order
    int32_t objectType = 0;        // +1E (H3API: i16 + 2 bytes; written as i32)
    int16_t objectSubtype = -1;    // +22
    uint16_t drawnObject = 0xFFFF; // +24: index of the top drawn object
};

struct MapBody {
    int32_t size = 0;                  // +D4
    uint8_t underground = 0;           // +D8
    std::vector<MapCell> cells;        // +D0: level 0 then level 1, each row by row (index = (level·size + y)·size + x)
    std::vector<uint8_t> tileVision;   // global pH3TileVision 0x698a48 (0x697a68): 2 bytes per cell
};

// NewfullMap::init GOG 0x4fd4f0 (size, underground): (underground ? 2 : 1)·size² fresh cells and a zeroed visibility
// array. false: |size| above 1024 (the original's allocation size wraps or fails). Not modelled yet: the deletion of
// the quests in +B0 (they belong to the objects).
bool InitMapBody(MapBody& m, int32_t size, uint8_t underground);

// readMapLayer(file, size, level) with the size stored by InitMapBody: 7 bytes per cell, each read checked (only a
// result of 0 fails; -1 passes, and the byte then keeps its previous value: the level argument's stack slot is the
// buffer). Returns size² or -1.
int ReadMapLayer(MapFile& f, MapBody& m, int32_t level);

constexpr int kTemplateNoMask = 100;  // readObjectType: no .msk for the name, default.msk was used
constexpr int kNotReproduced = -2;    // corrupt data the original handles with undefined behaviour

// CObjectType (H3API H3ObjectAttributes, 0x44): an object template of the map. The masks are bitset<48> in 8 bytes; the
// readers set bits 0..47 only.
struct ObjectTemplate {
    std::string defName;       // +00
    uint8_t width = 0;         // +10, from the .msk
    uint8_t height = 0;        // +11, from the .msk
    uint64_t colors = 0;       // +14, from the .msk
    uint64_t passability = 0;  // +1C, from the file
    uint64_t shadow = 0;       // +24, from the .msk
    uint64_t entrances = 0;    // +2C, from the file
    uint32_t terrains = 0;     // +34: bitset<10>, not filled by the map reader
    int32_t type = 0;          // +38, after the objectID remap
    int32_t subtype = 0;       // +3C
    uint8_t flat = 0;          // +40
    uint16_t index = 0;        // +42: set for library templates only (rebuildObjectTypeIndex)
};

struct TemplateContext {
    const res::LodSet* lods = nullptr;  // the .msk is looked up in the sprite list of the mode
    int mode = 3;
    const std::vector<game::ObjectTypeTraits>* types = nullptr;  // objectID remap (GlobalObjectSettings [0x660428])
    const std::vector<std::string>* objectNames = nullptr;       // objnames.txt (0x6a7a54), for the message
    std::vector<std::string>* messages = nullptr;                // MessageBoxA texts, in order
};

// readObjectType GOG 0x503780: 1, kTemplateNoMask, -1 (a failed checked read, or not even default.msk) or
// kNotReproduced (a name length of -1 or >= 100 — the original overruns its 100-byte stack buffer —, a type outside
// 0..231, or a .msk shorter than 14 bytes).
int ReadObjectTemplate(MapFile& f, ObjectTemplate& t, const TemplateContext& ctx);

}  // namespace h3::map
