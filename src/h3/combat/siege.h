#pragma once
// Bombarding the town walls in a hidden (quick combat) battle. Reference is the original English GOG exe (ENG HD and
// RUS addresses in parentheses); ported from homm3-decomp's source of these functions, confirmed by the diff test:
//  - combatManager::getTargetWallIndex GOG 0x465970 (ENG 0x465550, RUS 0x465b00), combatManager::damageWall 0x465990
//    (0x465570, 0x465b20), combatManager::validWallTarget 0x476440 (0x475d70, 0x4763d0);
//  - army::attackWall(hex) 0x445d30 (0x445a50, 0x4462d0), army::attackWall(wall, ballistics) 0x445ec0 (0x445be0,
//    0x446460), army::attackWall(wall, levels) 0x445fd0 (0x445cf0, 0x446570) — the hidden path only (the visible
//    one animates the missile and applies the damage on the explosion's fifth frame).
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "h3/combat/battle.h"
#include "h3/core/random.h"
#include "h3/game/combat_data.h"

namespace h3::combat {

constexpr int kWallTargetCount = 8;
// The wall targets (s_wallTargets rows; the wall section each one damages in parentheses).
enum WallTargetIndex : int32_t {
    kTargetUpperTower = 0,     // the upper arrow tower (5)
    kTargetUpperWall = 1,      // (6)
    kTargetMidUpperWall = 2,   // (8)
    kTargetGate = 3,           // the drawbridge (9)
    kTargetMidLowerWall = 4,   // (10)
    kTargetLowerWall = 5,      // (12)
    kTargetLowerTower = 6,     // the lower arrow tower (13)
    kTargetKeep = 7,           // the keep (14)
};
// combatManager::s_wallTargets (GOG 0x63be60, 0xc each): the hex a shot aims at, the castle wall row whose wall hex
// opens when the section falls (-1: none), the impact point, the wall section.
struct WallTarget {
    int16_t targetHex, blockedRow, hitX, hitY;
    int32_t wall;
};
extern const std::array<WallTarget, kWallTargetCount> kWallTargets;
// The targets a shot is re-aimed at: all eight (GOG 0x63b820), and after a miss the four walls 1, 2, 5, 4 (0x63b840).
extern const std::array<int32_t, kWallTargetCount> kAllWallTargets;
extern const std::array<int32_t, 4> kMissWallTargets;

// getTargetWallIndex GOG 0x465970 (hex): the target aiming at the hex, -1 if none.
int32_t TargetWallIndex(int32_t hex);
// validWallTarget(wall): the towers (0, 6) need a castle (fortification 3), the keep (7) a citadel (2); then the
// section must still stand. nullopt: a wall outside 0..7.
std::optional<bool> ValidWallTarget(const Battle& b, int32_t wall);

// The towers' texts (genrltxt.txt lines through general).
using GeneralText = std::function<std::string(int32_t line)>;
// combatManager::getTowerString GOG 0x47a2d0 (wall, archers, skill): the section destroyed (general 155 with its name,
// m_wallLevel <= 0) or its status (general 156: name, skill, damage archers * 2 - archers * 3); the names are
// s_wallTraits[town type][wall] (walls.txt). nullopt: no town, or a town type or wall past the table (the original
// reads past s_wallTraits or through the null town).
std::optional<std::string> TowerString(const Battle& b, int32_t wall, int32_t archers, int32_t skill,
                                       const std::vector<game::WallSection>& walls, const GeneralText& general);
// combatManager::viewCastleBallista GOG 0x47a380 (isQuickInfo): below a citadel nothing (false); else the keep's
// string (town::calcNumLevelArchers' archers and level) and, in a castle, the two towers' with (archers + 1) / 2 each:
// the text of normalDialog(text, isQuickInfo ? 4 : 1). nullopt: refused as TowerString.
std::optional<bool> ViewCastleBallistaText(const Battle& b, const std::vector<game::WallSection>& walls,
                                           const GeneralText& general, std::string& text);
// damageWall(wall, damage): the section loses damage levels (at least 0); a section brought down opens its wall hex
// (1, 2, 4, 5: obstacle bit 1 cleared on the row's wall column), drops the drawbridge (3: siegeKind 0) or silences its
// arrow tower (0: wall 17 and the upper archer, 6: wall 16 and the lower one, 7: wall 15 and the keep; its stack in
// army[1] gets flag 21 and the wall frame 0); the section's frame is 0 when down, else 1. nullopt: outside the tables.
bool DamageWall(Battle& b, int32_t wall, int32_t damage, const uint8_t (&wallColumns)[kHexRows]);

// army::attackWall(hex): the selector and highlighter off; the target at the hex; the ballistics level (the catapult:
// its controlling hero's Ballistics skill; cyclops 1; cyclops kings 2); that many shots (the row's shots), each
// re-aimed at the nearest standing section once its target falls (ties by Range(1, 100) > 50 keep the earlier one),
// stopping when none stands; the selector back on the stack. One shot: Range(1, 100) less the no-damage and one-damage
// chances gives 0, 1 or 2 levels; Range(1, 100) above the target's hit chance (towers, keep, drawbridge, walls) re-aims
// it at the nearest standing wall of 1, 2, 5, 4; then damageWall. nullopt: not reproduced (a visible battle, a stack
// that is not a catapult or cyclops, a catapult without a controlling hero, a level outside the table, a target -1).
std::optional<bool> AttackWall(Battle& b, StackRef self, int32_t hex, const std::vector<game::BallisticsLevel>& ballistics,
                               const uint8_t (&wallColumns)[kHexRows], Random& rng);

}  // namespace h3::combat
