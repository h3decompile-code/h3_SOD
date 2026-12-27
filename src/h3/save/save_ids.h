#pragma once
// Named ids of the save format that no shared content enum covers (phase 2 of docs/architecture-plan.md). The values
// are the original's numbers as the save stores them.
#include <cstdint>

#include "h3/content/ids.h"

namespace h3::save {

// type_quest's class (createQuest's type byte, map::Quest::type; H3API H3Quest's eQuestType). 0 is "no quest".
namespace quest_type {
constexpr int32_t kExperience = 1;     // type_experience_quest: a hero level
constexpr int32_t kPrimarySkills = 2;  // type_skill_quest: the four primary skills
constexpr int32_t kDefeatHero = 3;     // type_defeat_hero_quest
constexpr int32_t kDefeatMonster = 4;  // type_monster_quest
constexpr int32_t kArtifacts = 5;      // type_artifact_quest
constexpr int32_t kCreatures = 6;      // type_creature_quest
constexpr int32_t kResources = 7;      // type_resource_quest
constexpr int32_t kBeHero = 8;         // type_be_hero_quest
constexpr int32_t kBePlayer = 9;       // type_belong_to_player_quest
constexpr int32_t kLast = kBePlayer;   // createQuest makes no quest for a type above it
}  // namespace quest_type

// The save format's version game::save writes (SavedGameHeader's version; game::load takes 16..18 and 25..42).
constexpr int32_t kSaveVersionCurrent = 42;
// From this version the header holds the map kind (before it follows the version) and a campaign record of the
// current layout (before it, ReadLegacyCampaign).
constexpr int32_t kSaveVersionMapKind = 40;
constexpr int32_t kSaveVersionCampaign = 28;

// The game version a save was made by (game+0x1f698, NewMapGame::mapKind).
constexpr int32_t kSaveMapKindRoe = 0;
constexpr int32_t kSaveMapKindAb = 1;
constexpr int32_t kSaveMapKindSod = 2;

// The hero pool below save version 25 (loadHeroPool reads 128 heroes; the rest keep their values).
constexpr int32_t kLegacyHeroPoolSize = 128;
// loadHeroId's remap below save version 25: the two ids after that pool become these campaign heroes.
constexpr int32_t kLegacyHeroCatherine = 0x80;
constexpr int32_t kLegacyHeroGeneralKendal = 0x81;
constexpr int32_t kHeroCatherine = content::Raw(content::HeroId::Catherine);          // 0x92
constexpr int32_t kHeroGeneralKendal = content::Raw(content::HeroId::GeneralKendal);  // 0x9c

}  // namespace h3::save
