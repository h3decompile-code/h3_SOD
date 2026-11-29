#pragma once
// Names shared by the adventure-map files of h3/adv (the non-AI ones): the map cell's and the hero's flag bits and the
// content ids (src/h3/content/ids.h) they compare as raw ints. How modules convert: re/notes/content-enums.md.
#include <cstdint>

#include "h3/content/ids.h"
#include "h3/game/game_ids.h"

namespace h3::adv {

// NewmapCell +0x0c cellFlags (homm3-decomp mapcell.h, the Dreamcast bit positions; H3API H3MapItem): the low byte
// holds the six mirror bits, passable and animated, the high byte the access bits.
namespace cell_flag {
constexpr uint16_t kPassable = 0x40;       // bit 6: m_passable ("can dig"; a flier pays min(ground, flight) here)
constexpr uint16_t kAnimated = 0x80;       // bit 7: river, water or lava terrain
constexpr uint16_t kBlocked = 0x100;       // bit 8: m_isBlocked (H3API cannotAccess)
constexpr uint16_t kBeachBorder = 0x200;   // bit 9: m_isBeachBorder (H3API waterEdge)
constexpr uint16_t kCanBuildShip = 0x800;  // bit 11: m_canBuildShip (a shipyard's dock: a boat can be bought there)
constexpr uint16_t kTrigger = 0x1000;      // bit 12: m_isTrigger, the object's entrance (H3API entranceTile)
constexpr int kTriggerShift = 12;
}  // namespace cell_flag

// hero +0x105 flags (H3API H3Hero::flags): mostly what the hero visited this day / week.
namespace hero_flag {
constexpr uint32_t kWell = 0x1;                // visited a Magic Well
constexpr uint32_t kStables = 0x2;
constexpr uint32_t kBuoy = 0x4;
constexpr uint32_t kSwanPond = 0x8;
constexpr uint32_t kIdolMorale = 0x10;         // Idol of Fortune on days 1..6: +1 morale
constexpr uint32_t kFountainLuckMinus1 = 0x20; // Fountain of Fortune: -1 luck
constexpr uint32_t kWateringHole = 0x40;
constexpr uint32_t kOasis = 0x80;
constexpr uint32_t kTemple = 0x100;            // Temple on days 1..6: +1 morale
constexpr uint32_t kShipwreck = 0x200;         // morale penalty
constexpr uint32_t kCrypt = 0x400;             // morale penalty
constexpr uint32_t kDerelictShip = 0x800;      // morale penalty
constexpr uint32_t kPyramid = 0x1000;          // morale penalty
constexpr uint32_t kFaerieRing = 0x2000;
constexpr uint32_t kFountainOfYouth = 0x4000;
constexpr uint32_t kMermaid = 0x8000;
constexpr uint32_t kRallyFlag = 0x10000;
constexpr uint32_t kInTavern = 0x20000;
constexpr uint32_t kInBoat = 0x40000;
constexpr int kInBoatShift = 18;
constexpr uint32_t kSirens = 0x100000;
constexpr uint32_t kWarriorsTomb = 0x200000;   // morale penalty
constexpr uint32_t kLuckCheat = 0x400000;
constexpr uint32_t kMoraleCheat = 0x800000;
constexpr uint32_t kSpeedCheat = 0x1000000;
constexpr uint32_t kIdolLuck = 0x2000000;      // Idol of Fortune: +1 luck
constexpr uint32_t kTempleDay7 = 0x4000000;    // Temple on day 7: +2 morale
constexpr uint32_t kFountainLuck1 = 0x8000000; // Fountain of Fortune: +1 luck
constexpr uint32_t kFountainLuck2 = 0x10000000;
constexpr uint32_t kFountainLuck3 = 0x20000000;
}  // namespace hero_flag

// Terrains compared as raw ints (NewmapCell +0x04).
constexpr int32_t kTerrainWater = content::Raw(content::Terrain::Water);
constexpr int32_t kTerrainRock = content::Raw(content::Terrain::Rock);

// The last valid index of the players and the resources (the original's checks: owner > 7, resource > 6).
constexpr int32_t kLastPlayer = game::kPlayerCount - 1;      // 7: pink
constexpr int32_t kLastResource = game::kResourceCount - 1;  // 6: gold

// The four base elementals (creatures 112..115: air, earth, fire, water), town-less on RoE maps.
constexpr int32_t kAirElemental = content::Raw(content::CreatureId::AirElemental);
constexpr int32_t kWaterElemental = content::Raw(content::CreatureId::WaterElemental);

}  // namespace h3::adv
