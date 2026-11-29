#pragma once
// The battlefield pathfinder of a hidden (quick combat) battle. Reference is ENG SoD 3.2 HD (RUS in parentheses);
// every function is ported from the instructions of both builds (identical code):
//  - searchArray::findCombatPath 0x4b3160 (0x4b3230) with searchArray::pushCombatPoint 0x4b3910 (0x4b39e0),
//    searchArray::setMoat 0x4b2ff0 (0x4b30c0), searchArray::getTravelTime 0x4b3c80 (0x4b3d50);
//  - army::findPath 0x523ec0 (0x523d00), army::validPath 0x523f60 (0x523da0), army::canFit 0x446960 (0x4471e0);
//  - combatManager::hexIsBlocked 0x4695f0 (0x469ba0), combatManager::getDistance 0x469250 (0x469800),
//    oppositeDirection 0x5243b0 (0x5241f0), army::getTotalHitPoints 0x442da0 (0x443620).
// The search runs on the adventure pathfinder's object (pH3Pathfinder): its cell array (the first 187 records of
// 0x1e bytes), its open list and its path vector, and a byte per hex of "moat" (+0x68: cells where a walker stops).
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/combat/battle.h"
#include "h3/res/exe_image.h"

namespace h3::combat {

// Exe tables (ENG addresses; Rus() for RUS).
struct PathExeData {
    uint32_t moat = 0x63bce8;        // u8[11]: the moat hexes
    uint32_t moatSecond = 0x63bcf4;  // u8[11]: the second moat row (+0x53a9)
    uint32_t siegeHitPoints = 0x63bd18;  // int32 by town type (signed char index): the AI's moat rule
    static PathExeData Rus();
};
struct PathConstants {
    std::array<uint8_t, kHexRows> moat{}, moatSecond{};
    std::array<int32_t, 256> siegeHitPoints{};  // index town type + 128
};
bool LoadPathConstants(const res::ExeImage& exe, const PathExeData& data, PathConstants& out);

// pathCell (0x1e) as the combat search writes it. The original builds each record on the stack and copies all 30
// bytes: the bits outside the ones named here (pos bits 10..15 and 26..31, flags bits 1..11 and 16..25, +0x08..+0x17
// except the found cell's parent, +0x1a..+0x1d) are stack garbage; here they are 0.
struct CombatPathCell {
    uint32_t pos = 0;     // +0x00: bits 0..9 the hex
    uint32_t flags = 0;   // +0x04: bit 0 reached, bits 12..15 the direction it was reached in, 26..31 flight steps
    uint32_t parent = 0;  // +0x08: only on the destination found next to an enemy: the pos of the cell before it
    uint16_t cost = 0;    // +0x18: movement points from the start
};
constexpr uint32_t kCombatCellReached = 0x1;
constexpr uint32_t kCombatCellHexMask = 0x3ff;                          // pos bits 0..9
constexpr uint32_t kCombatCellDirShift = 12, kCombatCellDirMask = 0xf;  // flags bits 12..15
constexpr uint32_t kCombatCellStepsShift = 26;                          // flags bits 26..31: the flight steps
constexpr uint32_t kCombatCellStepsBits = 0xfc000000u;

// What findCombatPath keeps in the searchArray.
struct CombatSearch {
    std::array<CombatPathCell, kHexCount> cells{};  // +0x24 (the first 187 records)
    std::vector<CombatPathCell> open;               // +0x38: cost descending; the next is the last
    std::vector<int32_t> path;                      // +0x48: the cells' hexes (the original keeps pointers)
    std::array<uint8_t, kHexCount> moat{};          // +0x68
};

// combatManager::getDistance GOG 0x469670 (a, b): the hex distance.
int32_t HexDistance(int32_t a, int32_t b);
// oppositeDirection(d): (d + 3) % 6 for 0..5, else 6 + (d == 6).
int32_t OppositeDirection(int32_t d);
// army::getTotalHitPoints GOG 0x443080 (_, false): 1 for a clone, else hit points · count − lost health.
int32_t TotalHitPoints(const BattleStack& s);
// combatManager::hexIsBlocked GOG 0x469a10 (hex): in a siege the gate hexes 95 and 96 are blocked (only with siegeKind
// 3) unless the defender acts and nothing (alive or dead) stands on 94 and 95; any other hex by its obstacle bit 1.
// nullopt: a hex outside the squares.
std::optional<bool> HexBlocked(const Battle& b, int32_t hex);
// army::canFit(hex, 0, null): inside the field (not the edge columns), not blocked, empty or the stack itself; a
// double-wide stack also needs its tail (right for orientation 1, else left) to fit. nullopt: as HexBlocked.
std::optional<bool> CanFit(const Battle& b, StackRef self, int32_t hex);
// army::canFit(hex, 1, &newHex): as CanFit, but a double-wide stack whose tail cell is on the field and not free
// shifts to the cell on the other side of the head (free, or the acting stack's: combatManager +0x132b8/+0x132bc);
// newHex is the hex it fits on (hex when it does not fit).
std::optional<bool> CanFitShifting(const Battle& b, StackRef self, int32_t hex, int32_t& newHex);
// searchArray::setMoat(stack): walkers (not flyers or devils 54/55) stop on the moat hexes (both rows; the gate hex
// 5 of each row is open unless siegeKind 3 and the stack's controlling side is the attacker) and on the triggered or
// own-side quicksand/landmine cells (obstacle bit 2); never on the stack's own hexes. nullopt: an obstacle index past
// the vector, a hex outside the squares.
bool SetMoat(const Battle& b, CombatSearch& s, StackRef self, const PathConstants& k);

// searchArray::findCombatPath(stack, side, dest, tactics, maxCost, speed) in a hidden battle: a cheapest-first search
// from the stack's hex (speed −1: GetStackSpeed; tactics: 1000 for both; no speed or bound: maxCost 0); the squares'
// +0x4a mark enemies it could reach and attack (with the cost into their cells); a cell next to an enemy at dest ends
// the search; flyers and devils pass over occupied cells up to their speed in steps. Walkers spend a whole turn's
// speed to cross a moat. Returns whether a path exists (the path is in s.path, from the end back). nullopt: not
// reproduced (an index outside the arrays, a town type outside the table). A visible battle avoids the moat only for
// stacks the computer controls (isComputerAction(stack)).
std::optional<bool> FindCombatPath(Battle& b, CombatSearch& s, StackRef self, int32_t side, int32_t dest, bool tactics,
                                   int32_t maxCost, int32_t speed, const PathConstants& k);
// army::findPath(dest, _, anySpeed, _): the search with the stack's speed (99 in the tactics phase or with anySpeed; 0
// when bound) for its controlling side.
std::optional<bool> FindPath(Battle& b, CombatSearch& s, StackRef self, int32_t dest, bool anySpeed,
                             const PathConstants& k);
// army::validPath(dest): the same with the speed (99 in the tactics phase); on success +0x1c = dest.
std::optional<bool> ValidPath(Battle& b, CombatSearch& s, StackRef self, int32_t dest, const PathConstants& k);
// searchArray::getTravelTime GOG 0x4b3f20 (stack, hex): the turns to reach the hex, (cost − 1 + speed) / speed, at
// least 1. nullopt: speed 0 (a division by zero) or a hex outside the cells.
std::optional<int32_t> TravelTime(const CombatSearch& s, const BattleStack& st, int32_t hex);

}  // namespace h3::combat
