#pragma once
// Names the adventure AI files (src/h3/adv/ai_*) share: the original's fixed counts as they read them, the hero's and
// the map cell's flag bits they test, and content ids (src/h3/content/ids.h) brought down to the raw ints the records
// keep. How modules convert: re/notes/content-enums.md. Nothing here clamps or range-checks a value.
#include <cstdint>

#include "h3/combat/combat_ids.h"
#include "h3/content/ids.h"
#include "h3/game/artifacts.h"
#include "h3/game/heroes.h"
#include "h3/map/h3m_heroes.h"
#include "h3/model/ids.h"

namespace h3::adv {

// Counts (model::Limits holds the same numbers as data; these code paths use the classic arrays).
constexpr int32_t kAiResourceCount = model::kClassicResourceCount;  // 7: wood .. gold
constexpr int32_t kAiLastResource = kAiResourceCount - 1;           // 6: gold, the last resource index
constexpr int32_t kAiArmySlots = combat::kHeroArmySlots;            // 7: a hero's / town's / guard's army slots
constexpr int32_t kAiPlayerCount = map::kPlayerCount;               // 8: the player colours
constexpr int32_t kAiLastPlayer = kAiPlayerCount - 1;               // 7: pink, the last player index
constexpr int32_t kAiPrimarySkillCount = content::IdTraits<content::PrimarySkill>::kOriginalCount;  // 4
constexpr int32_t kAiTownTypeCount = content::IdTraits<content::TownType>::kOriginalCount;          // 9
constexpr int32_t kAiLastTownType = kAiTownTypeCount - 1;           // 8: Conflux
constexpr int32_t kAiCreatureCount = content::IdTraits<content::CreatureId>::kOriginalCount;        // 150
constexpr int32_t kAiObjectTypeCount = content::IdTraits<content::ObjectType>::kOriginalCount;      // 232
constexpr int32_t kAiSecondarySkillCount = content::IdTraits<content::SecondarySkill>::kOriginalCount;  // 28
constexpr int32_t kAiPrimarySkillCap = 99;  // a primary skill counts as at most 99
constexpr int32_t kAiDwellingLevels = 7;                          // a town's dwellings 30..36 (upgraded 37..43)
constexpr int32_t kAiTownCreatureLevels = 2 * kAiDwellingLevels;  // 14: g_dwellingType / recruits, base then upgraded
// The four elementals (air 0x70 .. water 0x73), which the RoE map kind treats apart.
constexpr int32_t kAiFirstElemental = content::Raw(content::CreatureId::AirElemental);
constexpr int32_t kAiLastElemental = content::Raw(content::CreatureId::WaterElemental);

// hero +0x105 flags (H3API H3Hero::flags): mostly what the hero visited this day / week.
constexpr uint32_t kHeroFlagWell = 0x1;                 // visited a Magic Well
constexpr uint32_t kHeroFlagStables = 0x2;
constexpr uint32_t kHeroFlagBuoy = 0x4;
constexpr uint32_t kHeroFlagSwanPond = 0x8;
constexpr uint32_t kHeroFlagIdolMorale = 0x10;          // Idol of Fortune on days 1..6: +1 morale
constexpr uint32_t kHeroFlagFountainLuckMinus1 = 0x20;  // Fountain of Fortune: -1 luck
constexpr uint32_t kHeroFlagWateringHole = 0x40;
constexpr uint32_t kHeroFlagOasis = 0x80;
constexpr uint32_t kHeroFlagTemple = 0x100;             // Temple on days 1..6: +1 morale
constexpr uint32_t kHeroFlagPyramid = 0x1000;
constexpr uint32_t kHeroFlagFaerieRing = 0x2000;
constexpr uint32_t kHeroFlagFountainOfYouth = 0x4000;
constexpr uint32_t kHeroFlagMermaid = 0x8000;
constexpr uint32_t kHeroFlagRallyFlag = 0x10000;
constexpr uint32_t kHeroFlagInBoat = 0x40000;
constexpr int kHeroFlagInBoatShift = 18;
constexpr uint32_t kHeroFlagIdolLuck = 0x2000000;       // Idol of Fortune: +1 luck
constexpr uint32_t kHeroFlagTempleDay7 = 0x4000000;     // Temple on day 7: +2 morale
constexpr uint32_t kHeroFlagFountainLuck1 = 0x8000000;  // Fountain of Fortune: +1 luck
constexpr uint32_t kHeroFlagFountainLuck2 = 0x10000000;
constexpr uint32_t kHeroFlagFountainLuck3 = 0x20000000;

// NewmapCell +0x0c cellFlags (homm3-decomp mapcell.h; H3API H3MapItem).
constexpr uint16_t kCellFlagTrigger = 0x1000;  // bit 12: the object's entrance (H3API entranceTile)

// hero +0x57 visitedObjects[10]: one bit per object of each kind (the object's setup holds its index).
enum AiVisitedKind : int32_t {
    kVisitedLearningStone = 0,
    kVisitedMarlettoTower = 1,
    kVisitedGardenOfRevelation = 2,
    kVisitedMercenaryCamp = 3,
    kVisitedStarAxis = 4,
    kVisitedTreeOfKnowledge = 5,
    kVisitedLibrary = 6,
    kVisitedArena = 7,
    kVisitedSchoolOfMagic = 8,
    kVisitedSchoolOfWar = 9,
};

// Body artifact slots (hero +0x12d bodyArtifacts[19]; game::kArtifactSlotCount).
constexpr int32_t kAiSpellbookSlot = 17;

}  // namespace h3::adv
