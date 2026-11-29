#pragma once
// Names for the combat code's numbers (re/notes/enums-combat.md): the content ids the battle uses, brought into
// h3::combat, and the battle's own fixed counts and codes. The records keep their raw int fields (the layout-true
// storage); code compares them with Raw(Id::Name). Ids stay open: nothing here clamps or range-checks a value.
#include <cstdint>

#include "h3/content/ids.h"

namespace h3::combat {

using content::ArtifactId;
using content::BattleAction;
using content::BuildingId;
using content::CreatureId;
using content::FromRaw;  // Raw(id) is found by ADL (a `using` would hide the test stands' own Raw<T>(va))
using content::HeroClass;
using content::MagicAnimation;
using content::ObjectType;
using content::PrimarySkill;
using content::SecondarySkill;
using content::SecondarySkillLevel;
using content::SpecialtyType;
using content::SpellId;
using content::Terrain;
using content::TownType;

// The battle's fixed counts (model::Limits holds the engine's counts; the combat manager's arrays are the classic
// ones, so these stay compile-time here until the battle reads Limits).
constexpr int32_t kSides = 2;            // 0 attacker, 1 defender
constexpr int32_t kSideStacks = 20;      // the stacks most logic loops over per side (kStacksPerSide is the 21 records)
constexpr int32_t kHexRows = 11;         // 11 rows x 17 columns (kHexColumns, kHexCount in battle_stack.h)
constexpr int32_t kHeroArmySlots = 7;    // a hero's / town's army slots (model::Limits::armySlots)
constexpr int32_t kMasteryLevels = content::IdTraits<SecondarySkillLevel>::kOriginalCount;  // 4: none..expert
// The skill tables in the constants (archery, offense... [level + 128]) are indexed by a signed byte.
constexpr int32_t kSignedByteBias = 128;

// Spell schools (SpellInfo::school bits).
enum SpellSchool : uint32_t {
    kSchoolAir = 1,
    kSchoolFire = 2,
    kSchoolWater = 4,
    kSchoolEarth = 8,
    kSchoolAll = 15,
};

// The battlefield's special terrain (BattleField::specialTerrain; the background and its effects), set by the
// adventure object under the battle site.
enum SpecialTerrain : int32_t {
    kSpecialNone = 0,
    kSpecialMagicPlains = 1,
    kSpecialCursedGround = 2,
    kSpecialHolyGround = 3,
    kSpecialEvilFog = 4,
    kSpecialCloverField = 5,
    kSpecialLucidPools = 6,
    kSpecialFieryFields = 7,
    kSpecialRocklands = 8,
    kSpecialMagicClouds = 9,
};

// BattleField::siege: the town's fortification (0 none, 1 fort, 2 citadel, 3 castle).
enum SiegeLevel : int32_t {
    kSiegeNone = 0,
    kSiegeFort = 1,
    kSiegeCitadel = 2,
    kSiegeCastle = 3,
};

// BattleField::siegeKind: the drawbridge (the gate hexes 94..96 count as moat / block sight while it is up).
enum DrawbridgeState : int32_t {
    kDrawbridgeGone = 0,  // the gate wall destroyed (or no gate)
    kDrawbridgeDown = 1,  // open
    kDrawbridgeUp = 3,    // closed
};

// The siege's gate hexes (row 5): the drawbridge 96, the gate 95, and 94 in a Fortress (its second moat row).
constexpr int32_t kDrawbridgeHex = 96, kGateHex = 95, kFortressGateHex = 94;

constexpr int32_t kPercentMax = 100;  // rng.Range(1, 100) rolls and x / 100 percentages

// A raw spell field / argument is the content id (any value, out of range included).
constexpr bool IsSpell(int32_t spell, SpellId id) { return spell == Raw(id); }

}  // namespace h3::combat
