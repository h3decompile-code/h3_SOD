#pragma once
// The random map generator's names for content ids, flags and fixed counts (src/h3/content/ids.h, game/game_ids.h;
// how modules convert: re/notes/content-enums.md). Included by the module's headers and .cpp files. Names follow homm3-decomp's
// rmg.cpp enums (ERmgDirection, ERmgSpreadsheetLayout, ERmgTileFlags, ...) where it has one.
#include <cstdint>

#include "h3/content/ids.h"
#include "h3/game/adventure_data.h"
#include "h3/game/artifacts.h"
#include "h3/game/game_ids.h"
#include "h3/game/heroes.h"
#include "h3/game/spells.h"
#include "h3/map/map_ids.h"

namespace h3::rmg {

// Counts the generator loops over.
constexpr int32_t kRmgPlayerCount = game::kPlayerCount;        // 8
constexpr int32_t kRmgTownTypeCount = game::kTownTypeCount;    // 9
constexpr int32_t kRmgResourceCount = game::kResourceCount;    // 7
constexpr int32_t kRmgHeroCount = game::kHeroCount;            // 156
constexpr int32_t kRmgRoeHeroCount = 128;                      // an RoE map's hero bits
constexpr int32_t kRmgArtifactCount = game::kArtifactCount;    // 144
constexpr int32_t kRmgObjectTypeCount = game::kObjectTypeCount;  // 232
constexpr int32_t kRmgTerrainCount = content::IdTraits<content::Terrain>::kOriginalCount;  // 10
constexpr int32_t kRmgSecondarySkillCount = game::kSecondarySkillCount;  // 28
constexpr int32_t kRmgHeroSpellCount = game::kHeroSpellCount;            // 70
constexpr int32_t kRmgTreasureBands = 3;  // a zone's treasure tiers (TemplateZone::treasure)
constexpr int32_t kRmgRadialDirectionCount = 32;  // g_rmgDirectionCosines / Sines: k * 11.25 degrees from east
constexpr int32_t kRmgMapLevelCount = 2;          // the surface and the underground
constexpr int32_t kRmgRoeTownTypeCount = content::Raw(content::TownType::Conflux);  // 8: an RoE map has no Conflux

// TemplateZone::townPlacement (rmg.txt columns 14..21): the player's towns and castles, their densities, the same for
// the neutral ones.
constexpr int32_t kPlayerTowns = 0, kPlayerCastles = 1, kPlayerTownDensity = 2, kPlayerCastleDensity = 3,
                  kNeutralTowns = 4, kNeutralCastles = 5, kNeutralTownDensity = 6, kNeutralCastleDensity = 7;
constexpr int32_t kTownCategories = 4;  // player castles, player towns, neutral castles, neutral towns
constexpr int32_t kTownPlacementCount = 8;

// Guard strengths: the zone scale shifted by the map strength, from 0 up to the strongest (ERmgGuardStrengthLimits).
constexpr int32_t kRmgStrongestGuardStrength = 5;
constexpr int32_t kRmgGuardStrengthCount = kRmgStrongestGuardStrength + 1;
// TemplateZone::allowedMonsters and the guards' alignment index: neutral (alignment -1), then one per town type.
constexpr int32_t kRmgMonsterAlignments = kRmgTownTypeCount + 1;
constexpr int32_t kRmgGuardColorMask = 15;  // MapCell::guardColor: 4 bits

// The terrains.
constexpr int32_t kRmgTerrainDirt = content::Raw(content::Terrain::Dirt);
constexpr int32_t kRmgTerrainSand = content::Raw(content::Terrain::Sand);
constexpr int32_t kRmgTerrainSnow = content::Raw(content::Terrain::Snow);
constexpr int32_t kRmgTerrainSwamp = content::Raw(content::Terrain::Swamp);
constexpr int32_t kRmgTerrainRough = content::Raw(content::Terrain::Rough);
constexpr int32_t kRmgTerrainSubterranean = content::Raw(content::Terrain::Subterranean);
constexpr int32_t kRmgTerrainLava = content::Raw(content::Terrain::Lava);
constexpr int32_t kRmgTerrainWater = content::Raw(content::Terrain::Water);
constexpr int32_t kRmgTerrainRock = content::Raw(content::Terrain::Rock);
constexpr uint32_t kRmgTerrainMask = (1u << kRmgTerrainCount) - 1;  // 0x3ff: a bit per terrain
// TemplateZone::allowedTerrain: the land terrains (dirt .. lava; not water and rock).
constexpr int32_t kRmgLandTerrainCount = kRmgTerrainWater;

// The resources.
constexpr int32_t kRmgWood = content::Raw(content::Resource::Wood);
constexpr int32_t kRmgOre = content::Raw(content::Resource::Ore);
constexpr int32_t kRmgGold = content::Raw(content::Resource::Gold);

// g_rmgDirections (kRmgDirections), clockwise from east; y grows southward (ERmgDirection):
//   5 6 7
//   4 . 0
//   3 2 1
constexpr int32_t kRmgDirectionEast = 0, kRmgDirectionSouth = 2, kRmgDirectionWest = 4, kRmgDirectionNorthWest = 5,
                  kRmgDirectionNorth = 6;
constexpr int32_t kRmgDirectionCount = 8;
constexpr int32_t kRmgDirectionMask = kRmgDirectionCount - 1;  // the directions wrap: (d + k) & 7
constexpr int32_t kRmgCardinalStep = 2;                        // cardinal c is direction c * 2
constexpr int32_t kRmgHalfTurn = kRmgDirectionCount / 2;       // 4: the opposite direction

// An object's footprint (ObjectTypeRecord width x height, Prototype::overlapPriorities).
constexpr int32_t kRmgFootprintWidth = 8, kRmgFootprintHeight = 6;

// rmg.txt and rand_trn.txt rows start after three header rows (RMG_FIRST_DATA_ROW).
constexpr size_t kRmgFirstDataRow = 3;

// The object types an older map version lacks: Armageddon's Blade added 165.., Shadow of Death 222.. .
constexpr int32_t kRmgFirstAbObjectType = content::Raw(content::ObjectType::Brush2);       // 165
constexpr int32_t kRmgFirstSodObjectType = content::Raw(content::ObjectType::CloverField);  // 222
// Monolith subtypes, per kind, that maps before Shadow of Death may use (RMG_PRE_SOD_MONOLITH_SUBTYPE_COUNT).
constexpr int32_t kRmgPreSodMonolithSubtypes = 3;
// The creatures an RoE map knows (0..117; Conflux from 118) and an AB / SoD map (0..144; the war machines from 145).
constexpr int32_t kRmgRoeCreatureCount = content::Raw(content::CreatureId::Pixie);
constexpr int32_t kRmgCreatureCount = content::Raw(content::CreatureId::Catapult);
// Creature dwelling subtypes offered as treasures (RMG_DWELLING_SUBTYPE_COUNT / RMG_ROE_DWELLING_SUBTYPE_COUNT).
constexpr int32_t kRmgDwellingSubtypeCount = game::kDwellingSubtypeCount, kRmgRoeDwellingSubtypeCount = 58;

// The spell flag of spells the map loader disables on every map: never a generated reward
// (RMG_SPELL_DISABLED_BY_DEFAULT).
constexpr uint32_t kRmgSpellDisabledByDefault = 0x2000;

// Bits of the .h3m tile flag byte (ERmgTileFlags).
constexpr int32_t kRmgTileTerrainFlipX = 0x01, kRmgTileTerrainFlipY = 0x02, kRmgTileRiverFlipX = 0x04,
                  kRmgTileRiverFlipY = 0x08, kRmgTileRoadFlipX = 0x10, kRmgTileRoadFlipY = 0x20,
                  kRmgTileCoastal = 0x40;

// The first plain (shape 0) water frame (RMG_WATER_BASE_FRAME).
constexpr int32_t kRmgWaterBaseFrame = 21;

// An object limit that never binds (the limit tables' default).
constexpr int32_t kRmgNoObjectLimit = 32000;

}  // namespace h3::rmg
