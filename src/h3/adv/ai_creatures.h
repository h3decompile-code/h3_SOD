#pragma once
// The adventure AI's creature swapper and purchaser: how much an army gains from taking creatures from another army
// (a garrison, a friendly hero, a town) or from buying them (a dwelling, a town, a refugee camp). Reference is the
// original English GOG exe (the same addresses in ENG HD; RUS not checked); ported from homm3-decomp's source
// (src/ai_player.cpp), confirmed by the asm and Diff_AiValueOfEvent:
//  - type_AI_creature_swapper: the constructor 0x42c040, getAlignments 0x42c060, addCreatures 0x42c130 (with the inlined
//    moveCreatures), doBestSwap 0x42c280, getSwapValue 0x42c4a0, dumpExtraCreature 0x42c5b0, chooseWeakestArmy
//    0x42c690, valueOfAddingArmy 0x42c830;
//  - type_AI_creature_purchaser: the constructors from a generator 0x42cb70, a town 0x42ce30 (set 0x42d1b0) and a
//    creature 0x42cf50, doBestPurchase 0x42d420 (with its trades), doPurchase 0x42d690, getPurchaseValue 0x42d780;
//    aiConsolidateArmy 0x42d870;
//  - armyGroup::add 0x44ace0, dismiss 0x44ab60, getAlignments 0x44abb0, getMorale 0x44ae60 (h3/combat/morale_luck.h),
//    getAngelicAllianceAlignments 0x44a460 (towns 0, 1, 2, 6, 7), getMonsterCost 0x54e7c0, aiResourceCost(player)
//    0x526cc0.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/combat/auto_combat.h"
#include "h3/combat/combat_ids.h"
#include "h3/combat/morale_luck.h"
#include "h3/game/combat_data.h"
#include "h3/game/hero_state.h"

namespace h3::adv {

// What the swapper and the purchaser read.
struct AiCreatureWorld {
    const combat::CombatContext* c = nullptr;           // the creature table (town, level, flags, cost, AI value, speed)
    const combat::LuckMoraleWorld* towns = nullptr;     // armyGroup::getMorale / hero::getMorale (the owners' towns)
    const game::MovementTable* movement = nullptr;      // movement.txt's land points by speed
    int32_t mapKind = 2;                                // game +0x1f698: Conflux elementals have no town on RoE maps
    // playerData +0x128 of each player: the AI's resource values (aiResourceCost(player, cost)).
    const std::array<std::array<double, 7>, 8>* resourceValues = nullptr;
    // doBestPurchase(true): g_aiPlayers[player].tradeResources(cost, number) GOG 0x42a470 before each paid source is
    // weighed (it may
    // change the funds when they are the player's resources). 0 or kNotReproduced; unset: kNotReproduced when called.
    std::function<int(int32_t player, const int32_t cost[7], int32_t number)> tradeResources;
};

// One source of creatures to buy (type_creature_source, 12 bytes); made by MakeCreatureSource.
struct AiCreatureSource {
    int32_t type = -1;
    int16_t number = 0;   // what is left to buy
    bool isFree = false;
    int16_t* source = nullptr;  // +0x04: where doPurchase writes the number left (a town's recruits)
};

// type_creature_source::type_creature_source GOG 0x4286b0 (type, amount*, isFree): the type, the pointer and the
// flag, the number read from *amount (here passed as number, the pointer set where the original's points at a town's
// recruits).
AiCreatureSource MakeCreatureSource(int32_t type, int16_t number, bool isFree, int16_t* source = nullptr);

// The swapper's and purchaser's state (type_AI_creature_swapper 0x20, type_AI_creature_purchaser 0x3c).
struct AiCreatureSwapper {
    combat::AiArmy* army = nullptr;           // +0x00
    combat::AiArmy* adjacent = nullptr;       // +0x04
    uint8_t hasAngelicAlliance = 0;           // +0x08
    int16_t morale = 0;                       // +0x0a
    int16_t alignmentCount = 0;               // +0x0c
    std::array<int8_t, 10> alignments{};      // +0x0e: by town + 1
    int32_t armyValueIncrease = 0;            // +0x18
    int16_t improvement = 0;                  // +0x1c
    // The purchaser's part.
    int32_t playerId = 0;                     // +0x20
    std::array<int32_t, 7>* funds = nullptr;  // +0x24
    uint8_t subtractCostMode = 1;             // +0x28
    std::vector<AiCreatureSource> creatures;  // +0x2c
    // Ours: set when doSwap's / getSwapValue's loop came back to a state of both armies it had before - the original's
    // loop never ends there (the game hangs); the call then reports not reproduced.
    bool endless = false;
};

// type_AI_creature_swapper::getSwapValue GOG 0x42c4a0 (hero, source, secondHero, angelicAlliance): on copies of the
// hero's army and of source, the value of the creatures the hero would take (doBestSwap until nothing more is worth
// it); swapper is left as the original leaves it (its army value increase, the armies pointing at nothing). nullopt:
// not reproduced (a creature past the table, a speed past movement.txt, the Angelic Alliance with a creature of no town
// — the original's bitset::test throws — or swapper.endless: two stacks trading places for ever on wrapped 32-bit
// values, where the original never returns; Diff_AiDoSwapSteps).
std::optional<int32_t> AiSwapValue(AiCreatureSwapper& swapper, const game::HeroState& hero, const combat::AiArmy& source,
                                   const game::HeroState* secondHero, uint8_t angelicAlliance, const AiCreatureWorld& w);

// The purchaser's constructors: a generator's creatures (the four types with their counts; level-0 creatures are free),
// a town's recruits (14 dwellings, the town type's creatures from the exe's table), one creature.
// type_AI_creature_purchaser::type_AI_creature_purchaser(player, generator) GOG 0x42cb70.
void AiPurchaserForDwelling(AiCreatureSwapper& p, int32_t player, const int32_t types[4], const int16_t counts[4],
                            const AiCreatureWorld& w);
// type_AI_creature_purchaser::type_AI_creature_purchaser(player, town) GOG 0x42ce30.
std::optional<bool> AiPurchaserForTown(AiCreatureSwapper& p, int32_t player, int32_t townType, const int16_t recruits[14],
                                       const game::HeroConstants& constants);
// The town constructor with the recruits a purchase may write back (doPurchase).
std::optional<bool> AiPurchaserForTown(AiCreatureSwapper& p, int32_t player, int32_t townType, int16_t recruits[14],
                                       const game::HeroConstants& constants);
// type_AI_creature_purchaser::type_AI_creature_purchaser(player, type, amount, isFree) GOG 0x42cf50.
void AiPurchaserForCreature(AiCreatureSwapper& p, int32_t player, int32_t type, int16_t amount, bool isFree);

// type_AI_creature_purchaser::getPurchaseValue GOG 0x42d780 (army, morale, adjacent, funds, angelicAlliance): on
// copies, the value of buying the best creatures while the funds last (doBestPurchase(false) until nothing is worth
// it). nullopt as AiSwapValue (or a player outside 0..7).
std::optional<int32_t> AiPurchaseValue(AiCreatureSwapper& p, const combat::AiArmy& army, int16_t morale,
                                       const combat::AiArmy* adjacent, const std::array<int32_t, 7>& funds,
                                       uint8_t angelicAlliance, const AiCreatureWorld& w);

// type_AI_creature_purchaser::doPurchase(army, morale, adjacent, funds, allowTrade, angelicAlliance) 0x42d690: on the
// army itself (consolidated, dumpExtraCreature), doBestPurchase(allowTrade) until nothing is worth it, paying from
// funds; then every source's number left is written back (AiCreatureSource::source). false: not reproduced (as
// AiPurchaseValue, or the trade's refusals; the army and funds are then partly changed).
bool AiDoPurchase(AiCreatureSwapper& p, combat::AiArmy& army, int16_t morale, combat::AiArmy* adjacent,
                  std::array<int32_t, 7>& funds, bool allowTrade, uint8_t angelicAlliance, const AiCreatureWorld& w);

// aiConsolidateArmy: later slots of a type already in the army join the first one.
void AiConsolidateArmy(combat::AiArmy& a);

// aiArrangeArmy 0x42d8e0: the stacks taken out and sorted by speed (VC6 sort, ascending); the shooters from the fastest
// into slots 0, 2, 4, 6, then 1, 3, 5; the others from the slowest into the first free slots (counts as 16-bit).
// false: a creature past the table.
bool AiArrangeArmy(combat::AiArmy& a, const AiCreatureWorld& w);

// splitArmy GOG 0x42dd70 (army, index, limit, openSlots): the stack is split into AI value × count / limit pieces (a
// 32-bit product; limit a short), at most openSlots + 1 and the count; with more than one piece the empty slots get
// count / pieces-left each in order, until one piece is left. The slots used (pieces − 1, or 0). nullopt: a creature
// past the table, limit 0 (the original divides by zero).
std::optional<int32_t> SplitArmy(combat::AiArmy& a, int32_t index, int16_t limit, int16_t openSlots,
                                 const AiCreatureWorld& w);

// aiArrangeArmyForCombat GOG 0x42db20 (hero, enemyHero, enemy) with the inlined splitArmies: the hero's army
// consolidated; with empty slots the enemy's stacks valued (count × AI value × the heroes' combat value ratio, a float:
// the enemy hero's getCombatValueModifier (1 without one) over the hero's), the hero's shooters split against 5 × the
// enemy's best stack; against enemy shooters worth more than the hero's, (enemy shooters − hero shooter value × that
// count / enemy shooter value + 1) / 2 − the hero's walkers walkers split against the best stack; aiArrangeArmy. false:
// not reproduced (the army is then partly changed).
bool AiArrangeArmyForCombat(game::HeroState& hero, const game::HeroState* enemyHero, const combat::AiArmy& enemy,
                            const AiCreatureWorld& w);

// type_AI_creature_swapper::doSwap(hero, source, secondHero, angelicAlliance) 0x42c3b0 (inlined in valueOfHiring) on the
// hero's own army: morale (hero::getMorale(0, 0, 1)) and the improvement (primary skill total, less the second hero's,
// not below 0), consolidated, dumpExtraCreature, doBestSwap while it gains, aiArrangeArmy; the army is written back to
// the hero. sourceIsArmy: the source is the hero's own army (a town's garrison hero buying in its town: town::getArmy
// is the hero's army), so both pointers of the swapper are one army and `source` is not used. false: not reproduced
// (as AiSwapValue; the armies are then partly changed; swapper.endless: the original's loop never ends here, the
// game hangs - a test save's player 5; HD Mod's HD+ hooks valueOfAddingArmy GOG 0x42c830, which is for the HD Mod block).
bool AiDoSwap(AiCreatureSwapper& swapper, game::HeroState& hero, combat::AiArmy& source, const game::HeroState* secondHero,
              uint8_t angelicAlliance, const AiCreatureWorld& w, bool sourceIsArmy = false);

// The swapper's steps on their own (diff tests step through doSwap's loop with them): dumpExtraCreature GOG 0x42c5b0
// and doBestSwap(canTakeAll) GOG 0x42c280 on swapper.army / swapper.adjacent. false / nullopt: not reproduced.
bool AiSwapperDumpExtraCreature(AiCreatureSwapper& swapper, const AiCreatureWorld& w);
// The loop after dumpExtraCreature on its own: doBestSwap while it gains, the sum of the values (nullopt: not
// reproduced; swapper.endless when a state repeats).
std::optional<int32_t> AiSwapperLoop(AiCreatureSwapper& swapper, const AiCreatureWorld& w);

// Ours (diagnostics): how many doSwap / getSwapValue loops were found endless in this process so far (a refusal that
// follows one is a place where the plain original hangs; h3_game's log says so).
int EndlessSwapCount();
// Ours (diagnostics): how many times the swapper refused where the original throws std::out_of_range (the Angelic
// Alliance's bitset::test of a creature of no town; uncaught, the plain game ends there; Diff_AiDoSwapSteps).
int SwapThrowCount();
// Ours (diagnostics): the last loop EndlessSwapCount counted: the state after each gaining doBestSwap (both armies'
// types then counts, the hero's army first: 4 x 7 values) up to and including the repeated one, and each step's value.
// Diff tests compare it with the image's own steps of the same loop (the image's loop never returns).
struct AiEndlessSwap {
    std::vector<std::array<int32_t, 4 * combat::kHeroArmySlots>> states;
    std::vector<int32_t> values;
};
const AiEndlessSwap& LastEndlessSwap();
std::optional<int32_t> AiSwapperDoBestSwap(AiCreatureSwapper& swapper, bool canTakeAll, const AiCreatureWorld& w);

}  // namespace h3::adv
