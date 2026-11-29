#pragma once
// The morale and luck descriptions (the boxes of the hero screen's and the creature window's morale and luck icons):
// what adds to the value, line by line, as the original writes them. Reference is the original English GOG exe;
// ported from homm3-decomp's src/hero.cpp and src/armygrp.cpp, confirmed by Diff_MoraleTexts:
//  - hero::getMoraleDescription GOG 0x4dc320, hero::getLuckDescription GOG 0x4dcac0;
//  - armyGroup::getMoraleDescription GOG 0x44b960, armyGroup::getLuckDescription GOG 0x44c1c0 (both non-exact in
//    homm3-decomp, 97.3 and 95.2: register and inlining residue; the luck one checked against the asm).
// The boxes game::showMoraleInfo GOG 0x4f32a0 and game::showLuckInfo GOG 0x4f3540 show (MoraleInfoBox, LuckInfoBox,
// confirmed by Diff_MoraleInfoBoxes); the creature window is the host's.
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "h3/combat/morale_luck.h"

namespace h3::ui::screens {

struct ScreenWorld;

// The texts the descriptions read. Every accessor returns the original's pointer's text ("" for an empty one).
struct MoraleTexts {
    std::function<const char*(int line)> moraleInfo;  // g_moraleInfo GOG 0x6a57bc (Arraytxt's cMoraleInfo, 42)
    std::function<const char*(int line)> luckInfo;    // g_luckInfo GOG 0x6a532c (Arraytxt's cLuckInfo, 25)
    std::function<const char*(int line)> general;     // genrltxt.txt (g_generalText)
    std::function<const char*(int townType, int building)> buildingName;  // getBuildingName GOG 0x4610e0
    std::function<const char*(int creature, int count)> armyName;         // getArmyName GOG 0x440100
    std::function<const char*(int artifact)> artifactName;                // akArtifactTraits[].m_name
};
// The game's texts of a screen world.
MoraleTexts MoraleTextsOf(const ScreenWorld& world);

// hero::getMoraleDescription GOG 0x4dc320: the cheat's maximum (flag 0x800000: assigned, +500), the morale artifacts
// (Pendant of Courage +3, Still Eye of the Dragon, Badge of Courage, Crest of Valor, Glyph of Gallantry +1), the visit
// flags (0x2000000, 0x4, 0x80, 0x100, 0x40, 0x10000, 0x4000 +1; 0x4000000 +2; 0x400, 0x200, 0x800 -1; 0x200000 -3),
// Leadership at exactly basic, advanced or expert, an owned Castle with the Grail (the first one; "\n%s +2"), then the
// rest of hero::getMorale(0, 0, 0) as "other modifiers" (line 24 below the sum, 25 above). nullopt: what
// HeroMoraleBonus refuses (an owner past the 8 players, a town entry -1 or past the towns), a formatted line past
// formatString's 512 bytes.
std::optional<std::string> HeroMoraleDescription(const game::HeroState& h, const MoraleTexts& t,
                                                 const combat::CombatContext& c, const combat::LuckMoraleWorld& w);
// hero::getLuckDescription GOG 0x4dcac0: as the morale one with the luck cheat (0x400000), the luck artifacts (Pendant
// of Courage +3, Still Eye, Clover of Fortune, Cards of Prophecy, Ladybird of Luck +1), the flags (0x8 +2, 0x10 +1;
// 0x20, 0x8000000, 0x10000000, 0x20000000 line 10 with "-1", "+1", "+2", "+3"; 0x1000 -2; 0x2000, 0x8000, 0x10000
// +1), Luck at exactly basic, advanced, expert, an owned Rampart with the Grail, the rest of getLuck(0, 0, 0)
// (lines 19, 20).
std::optional<std::string> HeroLuckDescription(const game::HeroState& h, const MoraleTexts& t,
                                               const combat::CombatContext& c, const combat::LuckMoraleWorld& w);

// armyGroup::getMoraleDescription GOG 0x44b960 (creature, morale, ownerHero, ownerTown, otherHero, otherGroup,
// magicTerrain, groupAlignments): cursed ground (2) line 27, a creature without morale line 28; else the hero's
// description, holy ground (3) and evil fog (4) by the creature's alignment (good towns 0..2, evil 3..5), the mixed
// alignments (grouped as getMorale groups them), undead, angels, the enemy's bone or ghost dragons, the town's tavern
// and a Castle's building 22, the minotaurs' minimum of 1, the Spirit of Oppression (replaces the text), then the
// rest: morale less getMorale(.., 0, groupAlignments, 0). types: this group's. nullopt: a creature past the table, a
// GroupMorale refusal, a line past 512 bytes.
std::optional<std::string> GroupMoraleDescription(const int32_t types[7], int32_t creature, int32_t morale,
                                                  const game::HeroState* ownerHero,
                                                  const combat::TownBuildings* ownerTown,
                                                  const game::HeroState* otherHero, const int32_t* otherTypes,
                                                  int32_t magicTerrain, bool groupAlignments, const MoraleTexts& t,
                                                  const combat::CombatContext& c, const combat::LuckMoraleWorld& w);
// armyGroup::getLuckDescription GOG 0x44c1c0 (creature, luck, ourHero, ourTown, enemyHero, enemyGroup,
// magicTerrain): cursed ground line 22, the Hourglass of the Evil Hour on either hero line 23; else the hero's
// description, the clover field (5) for Stronghold, Fortress and Conflux creatures, the enemy's devils (the morale
// text's line 33), a Rampart's building 21, the halflings' minimum of 1, then the rest: luck less getLuck(.., 0, 0).
std::optional<std::string> GroupLuckDescription(int32_t creature, int32_t luck, const game::HeroState* ourHero,
                                                const combat::TownBuildings* ourTown,
                                                const game::HeroState* enemyHero, const int32_t* enemyTypes,
                                                int32_t magicTerrain, const MoraleTexts& t,
                                                const combat::CombatContext& c, const combat::LuckMoraleWorld& w);

// The box of game::showMoraleInfo / showLuckInfo: the text and the icon of normalDialog(text, mbType, -1, 28, icon, 0,
// -1, 0, -1, 0, -1, 0).
struct InfoBox {
    std::string text;
    int32_t icon = 0;
};
// game::showMoraleInfo GOG 0x4f32a0 (hero, mbType): hero::getMorale(0, 0, 1) above 0: formatString(line 3, line 0),
// icon 14; 0: line 1, icon 15; below 0: line 2, icon 16; then the description, or line 23 when it is empty. nullopt:
// what HeroMoraleBonus or the description refuses, a text past formatString's 512 bytes.
std::optional<InfoBox> MoraleInfoBox(const game::HeroState& h, const MoraleTexts& t, const combat::CombatContext& c,
                                     const combat::LuckMoraleWorld& w);
// game::showLuckInfo GOG 0x4f3540 (hero, mbType): as the morale box with getLuck(0, 0, 1), the luck lines 0..3 and 18,
// icons 11, 12, 13; the text is sprintf'd into g_text and the description strcat'ed (nullopt past its 768 bytes).
std::optional<InfoBox> LuckInfoBox(const game::HeroState& h, const MoraleTexts& t, const combat::CombatContext& c,
                                   const combat::LuckMoraleWorld& w);

}  // namespace h3::ui::screens
