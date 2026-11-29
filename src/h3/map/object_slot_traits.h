#pragma once
// The object slot traits of objecttype.cpp (homm3-decomp src/objecttype.cpp): which objects.txt records belong to a
// palette slot of the map editor (h3maped's object palette: one slot per terrain, one for the objects recommended on
// more than three terrains, one per slot category 1..5). The game builds the fifteen traits objects statically and
// never asks them; they are ported for completeness over ObjectTypeRecord (TObjectType, h3m_library.h): the slot
// category is `group` (+0x24), the recommended terrain mask `editorTerrains` (+0x18, VC6 bitset<10>).
//
// VC6's bitset<10>::count counts every set bit of the 32-bit word (the loop ends when the word is zero), and
// operator[] checks the index against 10 (std::_Xran: an exception). A terrain past 9 is refused here.
#include <cstdint>
#include <optional>

#include "h3/map/h3m_library.h"

namespace h3::map {

// VC6 bitset<10>::count over the whole word (the nibble table at GOG 0x67729c).
int SlotTraitsBitCount(uint32_t mask);

// The traits object: its vtable (the kind) and its one field (the release build drops the constructors' asserts: any
// value is kept).
struct ObjectSlotTraits {
    enum class Kind { kTerrain, kAllTerrain, kCategory, kDestroyed };
    Kind kind = Kind::kAllTerrain;
    int32_t value = 0;  // the terrain (+4) or the category (+4); none for kAllTerrain
};
// TTerrainSlotTraits::TTerrainSlotTraits(terrainType) GOG 0x5142a0: vtable 0x6402c4, the terrain at +4.
ObjectSlotTraits MakeTerrainSlotTraits(int32_t terrainType);
// TAllTerrainSlotTraits::TAllTerrainSlotTraits GOG 0x5144b0: vtable 0x6402d4 only.
ObjectSlotTraits MakeAllTerrainSlotTraits();
// TCategorySlotTraits::TCategorySlotTraits(category) GOG 0x514510: vtable 0x6402dc, the category at +4.
ObjectSlotTraits MakeCategorySlotTraits(int32_t category);
// TObjectSlotTraits::~TObjectSlotTraits GOG 0x514530: the base's vtable 0x6402cc back (the field stays).
void DestroySlotTraits(ObjectSlotTraits& traits);

// TTerrainSlotTraits::contains GOG 0x5141b0: category 0, the slot's terrain recommended and at most three terrains.
// nullopt: the terrain is past bitset<10> (std::_Xran in the original).
std::optional<bool> TerrainSlotContains(int32_t terrainType, const ObjectTypeRecord& objectType);
// TAllTerrainSlotTraits::contains GOG 0x514220: category 0 and more than three recommended terrains.
bool AllTerrainSlotContains(const ObjectTypeRecord& objectType);
// TCategorySlotTraits::contains GOG 0x514260: the record's slot category is the slot's.
bool CategorySlotContains(int32_t category, const ObjectTypeRecord& objectType);
// The virtual contains of the traits' kind.
std::optional<bool> SlotContains(const ObjectSlotTraits& traits, const ObjectTypeRecord& objectType);

}  // namespace h3::map
