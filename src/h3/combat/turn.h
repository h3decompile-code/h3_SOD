#pragma once
// The battle loop's bookkeeping of a hidden (quick combat) battle: who acts first, the morale and fear rolls, the
// start of a round and of a stack's turn, and the end of the battle. Reference is ENG SoD 3.2 HD (RUS in
// parentheses); every function is ported from the instructions of both builds (identical code):
//  - H3CombatCreature::GetStackSpeed 0x4489f0 (0x449270): StackSpeed;
//  - combatManager::actsBefore 0x464b30 (0x4650e0): ActsBefore; combatManager::isWinner 0x465490 (0x465a40): IsWinner;
//  - combatManager::checkApplyGoodMorale 0x464500 (0x464ab0), checkApplyBadMorale 0x464720 (0x464cd0),
//    applyAzureDragonFear 0x464920 (0x464ed0);
//  - army::newTurn 0x446b50 (0x4473d0), army::resetRound 0x446e40 (0x4476c0).
// UI-only parts not ported (skipped in a hidden battle): the morale, fear, regeneration and poison sounds, hints and
// animations; combatManager::updateGrid (returns at once in a hidden battle) and Refresh after good morale.
#include <cstdint>
#include <optional>

#include "h3/combat/battle.h"
#include "h3/core/random.h"

namespace h3::combat {

constexpr int32_t kAzureDragon = Raw(CreatureId::AzureDragon);
constexpr int32_t kCatapult = Raw(CreatureId::Catapult);
constexpr int32_t kGriffin = Raw(CreatureId::Griffin), kRoyalGriffin = Raw(CreatureId::RoyalGriffin);
constexpr int32_t kWight = Raw(CreatureId::Wight), kWraith = Raw(CreatureId::Wraith), kTroll = Raw(CreatureId::Troll);
constexpr int32_t kElixirOfLife = Raw(ArtifactId::ElixirOfLife);

// Stack flag bits (army +0x84) the loop sets and tests.
enum TurnFlag : uint32_t {
    kGoodMorale = 1u << 24,   // good morale: the stack moves again; actsBefore puts such a stack first
    kWaiting = 1u << 25,      // cleared each round with 24 and 26
    kSkipsTurn = 1u << 26,    // done this round: bad morale and azure dragon fear set it (the turn is lost)
    kDefending = 1u << 27,    // +0x4dc defense until the stack's next turn
};

// army::getSpeed GOG 0x448cd0 (GetStackSpeed): the speed (+0xc4); slowed (spell 54): a siege weapon 0, else ftol(float(speed) * slow effect), at
// least 1.
int32_t StackSpeed(const BattleStack& s);

// combatManager::actsBefore(a, c): a stack with good morale (bit 24) against one without first; then the arrow tower,
// then the catapult first; then the faster one (the slower one in the wait phase); then, on different sides, a when its
// side is not the current stack's side; else the lower index.
bool ActsBefore(const Battle& b, const BattleStack& a, const BattleStack& c);

// combatManager::isWinner(side): false if none of the side's 20 stacks is alive (type −1, the flags 22, 6 and 21 count
// as gone); true if the enemy's +0x132b2 or +0x132b0 is set or none of its stacks is alive (type −1, flags 21 and 6).
// nullopt: a side outside 0..1.
std::optional<bool> IsWinner(const Battle& b, int32_t side);

// combatManager::checkApplyGoodMorale GOG 0x464920 (side, index): not in the tactics phase, not defending, not already
// moved again, a positive count: Range(1, 24) ≤ morale (clamped −3..3) gives bit 24 (and clears bit 26). false: not
// reproduced (a visible battle, a stack outside the arrays; negative arguments return at once).
bool CheckGoodMorale(Battle& b, int32_t side, int32_t index, Random& rng);
// combatManager::checkApplyBadMorale GOG 0x464b40 (side, index): Range(1, 12) ≤ −morale (clamped), then for a computer
// side a Range(1, 4) of 1 spares it; else bit 26 and true. nullopt: not reproduced.
std::optional<bool> CheckBadMorale(Battle& b, int32_t side, int32_t index, Random& rng);
// combatManager::applyAzureDragonFear GOG 0x464d40 (stack): not for a stack without morale (flag 17) or an azure
// dragon; the enemy of its controlling side has azure dragons (the counts of its stacks of type 132 summed over
// stackCount): rand() % 10 of 0 gives bit 26 and true. nullopt: not reproduced.
std::optional<bool> AzureDragonFear(Battle& b, StackRef self, Random& rng);

// army::newTurn: once per round (+0x4f0): a defending stack loses its defense bonus; then, outside the tactics phase,
// wights, wraiths, trolls and living creatures (the creature table's flag) of a hero with the Elixir of Life regain up
// to 50 lost health of the top creature; frenzy runs down (its last round cancels it). false: not reproduced.
bool NewTurn(Battle& b, StackRef self, const CombatContext& c);
// army::resetRound: a living stack (count > 0) clears bits 24..26 and +0x4f0, gets its retaliations (griffins 2, royal
// griffins 5000; + counterstrike; siege weapons 0); outside the tactics phase every spell but frenzy runs down (the
// last round cancels it), a clone's lifetime too, poison takes a step (lost hit points mark the stack hurt and run
// powEffect) and a clone at 0 dies. false: not reproduced.
bool ResetRound(Battle& b, StackRef self, const CombatContext& c, Random& rng);

}  // namespace h3::combat
