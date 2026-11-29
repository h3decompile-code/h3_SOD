#pragma once
// Moving stacks on the battlefield of a hidden (quick combat) battle: the grid bookkeeping, the castle gate, one
// step of a walk. Reference is ENG SoD 3.2 HD (RUS in parentheses); every function is ported from the instructions
// of both builds (identical code):
//  - combatManager::placeArmyInGrid 0x4683a0 (0x468950), removeArmyFromGrid 0x468310 (0x4688c0);
//  - combatManager::shouldLowerDoor 0x466d10 (0x4672c0), lowerDoor 0x466da0 (0x467350), testRaiseDoor 0x466ec0
//    (0x467470), searchArray::lowerDoor 0x4b3c70 (0x4b3d40);
//  - combatManager::beginObstacleTraversal 0x46a100 (0x46a6b0); army::walk 0x43edd0 (0x43f650);
//  - army::removeAura 0x43e970 (0x43f1f0);
//  - combatManager::checkObstacleAttacks 0x46a150 (0x46a700) with checkFireWall 0x59ffe0 (0x5a0120), checkLandmine
//    0x59fe50 (0x59ff90), applyMoatDamage 0x469a30 (0x469fe0), removeObstacle 0x466710 (0x466cc0), checkRebirth
//    0x469020 (0x4695d0), H3CombatManager::ResurrectTarget 0x5a7870 (0x5a79b0), removeCorpse 0x5a7630 (0x5a7770).
// UI-only parts not ported (skipped in a hidden battle): the drawbridge sound and animation (the gate state goes
// straight to its end), the walk animation, sounds and the animation globals 0x660868..0x660874 (set during a step
// and reset to -1 after it) and 0x6938a8 (0).
#include <cstdint>
#include <optional>

#include "h3/combat/battle.h"
#include "h3/combat/combat_path.h"
#include "h3/core/random.h"

namespace h3::combat {

constexpr int32_t kGateOuter = kDrawbridgeHex, kGateInner = kGateHex, kGateFront = kFortressGateHex;  // 96, 95, 94
constexpr int kFortress = Raw(TownType::Fortress);  // the gate also needs hex 94 empty to close

// placeArmyInGrid GOG 0x4687c0 (stack, hex): the cell names the stack (side, index), its second-hex flag −1; a
// double-wide stack also takes hex + (orientation ? 1 : −1), the head flagged (orientation == 0) and the tail
// (orientation != 0). false: a cell outside the squares (the original writes past them).
bool PlaceInGrid(Battle& b, StackRef self, int32_t hex);
// removeArmyFromGrid GOG 0x468730 (stack): the stack's cells (position and, double-wide, its other half) get side,
// index and flag −1. false: a cell outside the squares.
bool RemoveFromGrid(Battle& b, StackRef self);
// shouldLowerDoor(stack, hex): the defender (controlling side 1) in a siege with the gate closed (siegeKind 3) steps
// on 94, 95 or 96 (a double-wide stack: or its tail does).
bool ShouldLowerDoor(const Battle& b, const BattleStack& s, int32_t hex);
// lowerDoor, hidden: siegeKind 1 (open). The visible path also clears the pathfinder's gate moat (searchArray::
// lowerDoor), the hidden one does not.
bool LowerDoor(Battle& b);
// testRaiseDoor, hidden: with a town and the gate open (siegeKind 1), nothing (alive or dead) on 96 and 95 (and 94 in
// a Fortress) closes it (siegeKind 3).
bool TestRaiseDoor(Battle& b);
// searchArray::lowerDoor: hexes 94 and 95 are no longer moat.
void SearchLowerDoor(CombatSearch& s);
// beginObstacleTraversal(stack): the traversed marks (+0x14031) cleared, the stack's hexes marked. false: a hex
// outside the squares.
bool BeginObstacleTraversal(Battle& b, StackRef self);
// army::walk(dir, last, initial): a stack facing away from the direction turns (army::turn), +0x48 = dir, it leaves
// its cells and takes the neighbour in that direction (HexRelativePosition), state 4 (3 or 7 during the step).
// Visible: the first step saves the battlefield, turns animated and starts moving (sequence 20, the walk sample), the
// step plays the walk sequence, the last one ends the walk (army::endWalk). false: not reproduced (a cell outside the
// squares).
bool Walk(Battle& b, StackRef self, int32_t dir, bool last = true, bool initial = true);
// army::turn(animate): TurnStack, in a visible battle with animate the turning sequences around it and one wait frame.
bool TurnShown(Battle& b, StackRef self, bool animate);
// army::endWalk: visible, the post-walk sample, the walk sample stopped, the stop sequence and one wait frame.
bool EndWalk(Battle& b, StackRef self);
// army::removeAura: the stack leaves the aura targets of its sources (the last entry naming it) and the sources of its
// targets; both lists are emptied. false: a link outside the stacks.
bool RemoveAura(Battle& b, StackRef self);

// removeCorpse(square, side, index): the cell's dead list loses the entry (side, index) — the later entries move down
// (the three 14-byte arrays of the square are one block: reading past one reads the next) and the last position gets
// side and index 0xFF; the count drops by one even when the entry is missing (that position is then the count's).
// false: a write past the block.
bool RemoveCorpse(Battle& b, int32_t hex, int32_t side, int32_t index);
// combatManager::resurrect(stack, hitPoints, temporary), hidden: the count from the living hit points plus hitPoints
// (at most the starting count, then no lost health); temporary: the creatures raised are added to +0x54 (at most the
// starting count); a dead stack comes back (aura, grid, its corpses removed); it turns to face the enemy (orientation
// 1 − side); "gone" (bit 21) cleared, +0x20 = 0. false: not reproduced (hit points 0, a cell outside the squares).
bool ResurrectTarget(Battle& b, StackRef self, int32_t hitPoints, bool temporary = false);
// combatManager::checkRebirth: every gone phoenix (131, not a clone) with spell charges left comes back with a fifth of
// its starting count (each of the other count % 5 creatures by rand() % 5 == 0), losing a charge and its turn (bit 26).
bool CheckRebirth(Battle& b, Random& rng);
// combatManager::removeObstacle(i): its cells (the template's offsets from the anchor, odd anchor rows shifting cells
// of even rows left) lose obstacle bits 0..5 and the index, the anchor its bit 0 and index; the DEF is released.
// false: not reproduced (an obstacle already removed, a cell outside the squares). Out of range: nothing.
bool RemoveObstacle(Battle& b, int32_t index);
// checkObstacleAttacks(stack, _): each of the stack's hexes not traversed yet is marked, then a fire wall (bit 4),
// a land mine (bit 3: not the owner's side, not yet triggered; removed after) and the moat (SoD maps, the town's
// damage) hurt it — spell damage through the resistance chance of the obstacle owner (p5 false) — each followed by
// powEffect and checkRebirth. Returns whether something hit it. nullopt: not reproduced. Visible: the damage
// messages, the mine's explosion; walking (a step of a walk that goes on) stops and restarts the walk sample.
std::optional<bool> CheckObstacleAttacks(Battle& b, StackRef self, const CombatContext& c, const PathConstants& k,
                                         Random& rng, bool walking = false);
// army::checkObstacleAttacks GOG 0x441f70 (isWalking): false for an arrow tower, else the combat manager's
// CheckObstacleAttacks.
std::optional<bool> ArmyCheckObstacleAttacks(Battle& b, StackRef self, const CombatContext& c, const PathConstants& k,
                                             Random& rng, bool walking = false);

// army::walkTo(dest, turnBack) 0x441cc0 (0x442540), hidden: the target is cleared (+0x10, +0x14 = −1); findPath (the
// stack's speed); the aura and binding links dropped; then the path's steps from the start, at most speed of them
// outside the tactics phase (+0x490 = their number): a gate hex lowers the door (after the first step the
// animation +0x3c = 2, +0x40 = 0); a moat hex or a quicksand/landmine cell (bit 2; its obstacle marked triggered) under
// the step (or the tail's) makes it the last; army::walk; checkObstacleAttacks (not for arrow towers); a dead stack
// stops. A living stack turns back (turnBack, the orientation changed), regains its aura, animation 2, frame 0. Then
// testRaiseDoor. Returns false when the path is missing or the walk was cut short. nullopt: not reproduced.
std::optional<bool> WalkTo(Battle& b, CombatSearch& s, StackRef self, int32_t dest, bool turnBack,
                           const CombatContext& c, const PathConstants& k, Random& rng);
// army::fly(hex) 0x4b47a0 (0x4b4870), hidden: a stack facing away (by the columns) turns, a
// double-wide one first shifts the hex by its tail offset; the gate is lowered for a defender landing on it; the stack
// is placed on the new hex — the hidden path does not take it off its old cells — and loses its type-0 spells.
bool Fly(Battle& b, StackRef self, int32_t hex);
// army::teleport(hex) 0x4b4c70 (0x4b4d40): as fly, without the gate, and the stack leaves its old cells.
bool Teleport(Battle& b, StackRef self, int32_t hex);
// army::flyTo(hex, turnBack) 0x4b4720 (0x4b47f0) / army::teleportTo 0x4b4bf0 (0x4b4cc0): the aura and binding
// dropped, the move, the aura back, a changed orientation turned back (turnBack), checkObstacleAttacks,
// testRaiseDoor. Hexes outside the field: nothing.
std::optional<bool> FlyTo(Battle& b, StackRef self, int32_t hex, bool turnBack, bool teleport, const CombatContext& c,
                          const PathConstants& k, Random& rng);
// army::validFlight(hex, ignoreTarget) 0x4b4420 (GOG 0x4b46c0): without a target (or ignoring it) the hex is within the speed (any
// distance in the tactics phase) and fits; with a target (+0x10 / +0x14) some cell next to the target (its head, then
// a double-wide target's other cell) is within the speed of the stack's head or tail and the stack fits there
// (findFlyerAttackCell; simpleMove clears the target first). nullopt: an index outside the arrays.
std::optional<bool> ValidFlight(const Battle& b, StackRef self, int32_t hex, bool ignoreTarget);
// army::simpleMove(hex, turnBack) [H3API MoveToHex] 0x445670 (0x445ef0), hidden: the target cleared; the hex must fit;
// the selector and highlighter off, beginObstacleTraversal; walkers walk, devils teleport and flyers fly (both after
// validFlight; +0x1c = hex); the selector back on the stack.
std::optional<bool> SimpleMove(Battle& b, CombatSearch& s, StackRef self, int32_t hex, bool turnBack,
                               const CombatContext& c, const PathConstants& k, Random& rng);

}  // namespace h3::combat
