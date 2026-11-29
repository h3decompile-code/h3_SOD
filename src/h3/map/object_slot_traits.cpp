#include "h3/map/object_slot_traits.h"

#include "h3/content/ids.h"

namespace h3::map {

int SlotTraitsBitCount(uint32_t mask) {
    int n = 0;
    for (; mask; mask >>= 4) {
        static const int8_t kNibbleBits[16] = {0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4};
        n += kNibbleBits[mask & 0xf];
    }
    return n;
}

// TTerrainSlotTraits::TTerrainSlotTraits GOG 0x5142a0.
ObjectSlotTraits MakeTerrainSlotTraits(int32_t terrainType) { return {ObjectSlotTraits::Kind::kTerrain, terrainType}; }
// TAllTerrainSlotTraits::TAllTerrainSlotTraits GOG 0x5144b0.
ObjectSlotTraits MakeAllTerrainSlotTraits() { return {ObjectSlotTraits::Kind::kAllTerrain, 0}; }
// TCategorySlotTraits::TCategorySlotTraits GOG 0x514510.
ObjectSlotTraits MakeCategorySlotTraits(int32_t category) { return {ObjectSlotTraits::Kind::kCategory, category}; }
// TObjectSlotTraits::~TObjectSlotTraits GOG 0x514530.
void DestroySlotTraits(ObjectSlotTraits& traits) { traits.kind = ObjectSlotTraits::Kind::kDestroyed; }

// TTerrainSlotTraits::contains GOG 0x5141b0 (see the header).
std::optional<bool> TerrainSlotContains(int32_t terrainType, const ObjectTypeRecord& objectType) {
    if (objectType.group != 0) return false;
    const uint32_t t = uint32_t(terrainType);
    if (t >= content::IdTraits<content::Terrain>::kOriginalCount) return std::nullopt;  // std::_Xran GOG 0x404400: bitset::operator[]'s range check
    if (!(objectType.editorTerrains & (1u << (t & 31)))) return false;
    return SlotTraitsBitCount(objectType.editorTerrains) <= 3;
}

// TAllTerrainSlotTraits::contains GOG 0x514220 (see the header).
bool AllTerrainSlotContains(const ObjectTypeRecord& objectType) {
    return objectType.group == 0 && SlotTraitsBitCount(objectType.editorTerrains) > 3;
}

// TCategorySlotTraits::contains GOG 0x514260 (see the header).
bool CategorySlotContains(int32_t category, const ObjectTypeRecord& objectType) { return objectType.group == category; }

std::optional<bool> SlotContains(const ObjectSlotTraits& traits, const ObjectTypeRecord& objectType) {
    switch (traits.kind) {
    case ObjectSlotTraits::Kind::kTerrain:
        return TerrainSlotContains(traits.value, objectType);
    case ObjectSlotTraits::Kind::kAllTerrain:
        return AllTerrainSlotContains(objectType);
    case ObjectSlotTraits::Kind::kCategory:
        return CategorySlotContains(traits.value, objectType);
    case ObjectSlotTraits::Kind::kDestroyed:
        break;  // the base's contains is pure (_purecall)
    }
    return std::nullopt;
}

}  // namespace h3::map
