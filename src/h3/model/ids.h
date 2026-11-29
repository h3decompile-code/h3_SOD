#pragma once
// The identifiers the model pilot's facade takes (re/notes/model-facade-pilot.md). Phase 2's content enums
// (src/h3/content) are the long-term home of these; when they land, these become aliases of them.
#include <cstdint>

namespace h3::model {

// The seven resources (the order of playerData +0x9c resources and +0x108 income).
enum class Resource : int32_t { Wood = 0, Mercury = 1, Ore = 2, Sulfur = 3, Crystal = 4, Gems = 5, Gold = 6 };
constexpr int32_t kClassicResourceCount = 7;

// A player's tavern heroes (playerData +0x28, +0x2c): content of the tavern, not a limit.
constexpr int32_t kTavernHeroSlots = 2;
// A town's dwellings come in two grades (base, upgraded): its recruits and dwelling bonuses hold two rows of
// Limits::armySlots (classic 14).
constexpr int32_t kDwellingGrades = 2;

// Town buildings by their bit in town +0x150 / +0x158 (bitset<64>; the masks at 0x66cdf0..). Only the ones the pilot
// tests.
enum class Building : int32_t {
    TownHall = 11, CityHall = 12, Capitol = 13, ResourceSilo = 15, MysticPond = 17, Treasury = 22, Grail = 26,
};

// Secondary skills by their index in hero +0xc9 (the ones the pilot reads).
enum class SecondarySkill : int32_t { Logistics = 2, Navigation = 5, Mysticism = 8, Estates = 13, Intelligence = 24 };

// Hero flags by their bit in hero +0x105.
enum class HeroFlag : int32_t { Stables = 1, InBoat = 18, SpeedCheat = 24 };

// A hero specialty's kind (HeroSpecialty::type).
enum class SpecialtyKind : int32_t { SecondarySkill = 0, Creature = 1, Resource = 2 };

}  // namespace h3::model
