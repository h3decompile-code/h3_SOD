#pragma once
// Library object templates and the template index of a map. Reference: ENG SoD 3.2 HD (RUS in parentheses); all
// checked against the instructions; spec — re/notes/h3m.md §4.1, §5.3.
//   NewfullMap::loadObjectTypeTemplates 0x5063f0 (0x5060e0) — once at startup (from 0x4edce0, after the text tables),
//     on pH3Main->mainSetup: objects.txt → 232 lists of CObjectType by object type at NewfullMap+0xDC;
//   TObjectTypeTable::load 0x514f90 (0x514c10) — ResourceManager::GetText, line 0 = count (atoi), lines 1..count each
//     through an istrstream and operator>>(istream&, TObjectType&) 0x514d90 (0x514a10), which uses
//     TObjectType::setImageName 0x514820 (0x5144a0) and TObjectType::_setTriggerMask 0x514c70 (0x5148f0);
//   CObjectType::CObjectType(const TObjectType&) 0x5066d0 (0x5063c0), TObjectType::getImageName 0x514b70 (0x5147f0);
//   NewfullMap::rebuildObjectTypeIndex 0x504910 (0x504600) — called by readMapObjects after the map's templates.
//
// A line of objects.txt is "name passability entrances terrains editorTerrains type subtype group flat": two strings of
// 48 '0'/'1', two of 9, four integers; the original reads it with the VC6 iostreams (string, bitset<48>, bitset<9>,
// int extractors). That stream behaviour is ported (white space of the C locale: 0x09..0x0D and the space).
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "h3/game/adventure_data.h"
#include "h3/map/h3m_map.h"
#include "h3/res/loader.h"
#include "h3/res/lodset.h"
#include "h3/res/text.h"

namespace h3::map {

// TObjectType (0x4C): one line of objects.txt after operator>>.
struct ObjectTypeRecord {
    uint32_t image = 0;            // +00: index of the DEF name in the image registry
    uint64_t passability = 0;      // +04: bitset<48>: the line's mask | every cell outside the .msk colours
    uint64_t entrances = 0;        // +0C: bitset<48>: the line's mask & ~passability
    uint32_t terrains = 0;         // +14: bitset<10> from the first 9-character field
    uint32_t editorTerrains = 0;   // +18: bitset<10> from the second one (CObjectType+0x34 takes this one)
    int32_t type = 0;              // +1C
    int32_t subtype = 0;           // +20
    int32_t group = 0;             // +24
    uint8_t flat = 0;              // +28: the fourth integer != 0
    uint8_t hasEntrance = 0;       // +29
    int32_t entranceX = 8;         // +2C: column of the first entrance counted from the right (8: none)
    int32_t entranceY = 6;         // +30: row of the first entrance counted from the bottom (6: none)
    int32_t width = 0, height = 0; // +34, +38: from the .msk (signed bytes)
    uint64_t colors = 0;           // +3C: bitset<48> from the .msk
    uint64_t shadow = 0;           // +44: bitset<48> from the .msk
    // How many of the four integers (type, subtype, group, flat) the line gave. The original takes the others from
    // uninitialized locals of operator>>; here they keep the values the record had.
    int definedInts = 4;
};

// The image registry of TObjectType, process-wide in the original (filled on first use, never cleared):
// TUniqueSet<std::string> 0x69cb08 (0x69bb38) numbers the DEF names (case-sensitive) in order of first appearance, and
// vector<TObjectType::_TImageInfo> 0x6abaf0 (0x6aab30) keeps what the name's .msk gave when it first appeared.
struct ObjectImageRegistry {
    struct Image {                      // _TImageInfo (0x18)
        int32_t width = 0, height = 0;  // +00, +04
        uint64_t colors = 0;            // +08: bitset<48>
        uint64_t shadow = 0;            // +10: bitset<48>
    };
    std::map<std::string, uint32_t> index;
    std::vector<std::string> names;  // by index
    std::vector<Image> images;       // by index
};

// NewfullMap+0xDC: 232 VC6 vectors of CObjectType (0x10 each), indexed by object type.
using ObjectLibrary = std::array<std::vector<ObjectTemplate>, game::kObjectTypeCount>;

// operator>> GOG 0x514b80 (istream&, TObjectType&) on one line. The .msk of a new name is looked up as
// PointToSpriteResource does (sprite list of the mode): the name with its extension (from the last '.') replaced by
// ".msk" (appended when there is no '.'), else default.msk, else zeros. 0 or kNotReproduced (a .msk entry shorter than
// 14 bytes: the original reads past it).
int ParseObjectType(const char* line, ObjectTypeRecord& rec, ObjectImageRegistry& images, const res::LodSet& lods,
                    int mode);

// TObjectTypeTable::load GOG 0x514d80 after GetText: count = atoi(line 0), lines 1..count parsed into count records. 0
// or kNotReproduced (no line 0, a negative count — about 4e9 records are allocated —, a count past the last line — the
// original reads past the line vector —, or a line that is not reproduced).
int ParseObjectTypeTable(const res::TextFile& text, std::vector<ObjectTypeRecord>& out, ObjectImageRegistry& images,
                         const res::LodSet& lods, int mode);

// TObjectType::getImageName GOG 0x514960: the registry's name, or "" for an index past it.
const std::string& ObjectImageName(const ObjectImageRegistry& images, uint32_t image);

// CObjectType(const TObjectType&): name, size (low bytes), masks (bits 0..47), terrains from +18, type, subtype, flat.
// The index (+42) is not set (stack garbage in the original until rebuildObjectTypeIndex); here it is 0.
ObjectTemplate MakeLibraryTemplate(const ObjectTypeRecord& rec, const ObjectImageRegistry& images);

// NewfullMap::loadObjectTypeTemplates: objects.txt through GetText (released afterwards), parsed, and every record is
// appended to library[type] (the lists are not cleared first). 0, -1 (no objects.txt: the original throws
// TRuntimeError) or kNotReproduced (as ParseObjectTypeTable, a line without all four integers, or a type outside
// 0..231: the original appends past the 232 lists).
int LoadObjectTypeTemplates(res::ResourceContext& rc, ObjectImageRegistry& images, ObjectLibrary& library);

// NewfullMap::rebuildObjectTypeIndex: every library template's index (+42) := 0xFFFF; then for each map template i of
// type t (+38), list t is searched from the end for the first entry with the same subtype (+3C) and the same name
// (bytes and length); that entry's index := i (low word). The map templates' own index is not touched. false: a map
// template type outside 0..231 (the original indexes past the 232 lists); the library is then partly updated.
bool RebuildObjectTypeIndex(const std::vector<ObjectTemplate>& templates, ObjectLibrary& library);

}  // namespace h3::map
