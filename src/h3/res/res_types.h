#pragma once
// The resource types of the original's resource manager (resource::resType; homm3-decomp resrce.h RESOURCE_TYPE_*).
// The LOD entries carry the same numbers. Phase 2 of docs/architecture-plan.md: names only, the values are the
// original's.

namespace h3::res::res_type {

constexpr int kNone = 0x00;
constexpr int kData = 0x01;
constexpr int kText = 0x02;
constexpr int kBitmap = 0x10;        // 8-bit bitmap ("bitmap8")
constexpr int kBitmap24 = 0x11;
constexpr int kBitmap16 = 0x12;
constexpr int kBitmap565 = 0x13;
constexpr int kBitmap555 = 0x14;
constexpr int kBitmap1555 = 0x15;
constexpr int kSfx = 0x20;           // a sample (WAV)
constexpr int kMidi = 0x30;
constexpr int kSprite = 0x40;        // a DEF frame
constexpr int kSpriteDefinition = 0x41;
constexpr int kCreature = 0x42;
constexpr int kAdventureObject = 0x43;
constexpr int kHero = 0x44;
constexpr int kTileset = 0x45;
constexpr int kPointer = 0x46;
constexpr int kInterface = 0x47;
constexpr int kSpriteFrame = 0x48;
constexpr int kCombatHero = 0x49;
constexpr int kAdventureMask = 0x4f;
constexpr int kFont = 0x50;
constexpr int kPalette = 0x60;

}  // namespace h3::res::res_type
