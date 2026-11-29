#pragma once
// The game module's names for the original's fixed counts (model::Limits holds the same numbers as data for the model
// facade) and the content ids its files use (src/h3/content/ids.h; how modules convert: re/notes/content-enums.md).
#include <cstdint>

#include "h3/content/ids.h"

namespace h3::game {

constexpr int kPlayerCount = content::IdTraits<content::PlayerColor>::kOriginalCount;  // 8: the player colours
constexpr int kResourceCount = content::IdTraits<content::Resource>::kOriginalCount;   // 7: wood .. gold
constexpr int kPrimarySkillCount = content::IdTraits<content::PrimarySkill>::kOriginalCount;  // 4: attack .. knowledge
constexpr int kTownTypeCount = content::IdTraits<content::TownType>::kOriginalCount;          // 9: Castle .. Conflux
constexpr int kSkillMasteryCount = content::Raw(content::SecondarySkillLevel::Expert);       // 3: basic .. expert
constexpr int kArmySlotCount = 7;       // a hero's / town's / monster's army slots (model::Limits::armySlots)
constexpr int kDwellingLevelCount = 7;  // creature levels: dwellings 30..36, upgraded 37..43
constexpr int kTownCreatureCount = 2 * kDwellingLevelCount;  // 14: a town type's creatures, base then upgraded
constexpr int kMaxMapSize = 144;        // the largest map side (XL)

}  // namespace h3::game
