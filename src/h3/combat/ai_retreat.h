#pragma once
// The combat AI's retreat and surrender decision and its spell turn, in a hidden (quick combat) battle. Reference is
// the original English GOG exe (ENG HD and RUS addresses in parentheses); ported from homm3-decomp's source, confirmed
// by Diff_CombatAi_Retreat:
//  - combatManager::failedSiege GOG 0x41e440, combatManager::aiCheckRetreat GOG 0x41e570 (ENG 0x41e1f0, RUS 0x41e120),
//    combatManager::getSurrenderCost GOG 0x477a00 with hero::getSurrenderCostFactor GOG 0x4e4580;
//  - combatManager::doSpellAI GOG 0x422da0.
// aiGetValueOfArtifact (adventure AI, GOG 0x433aa0) is an input here (RetreatWorld::artifactValue), filled with
// adv::AiValueOfArtifactForPlayer (h3/adv/ai_artifact.h) from the adventure state.
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/combat/battle.h"
#include "h3/combat/combat_path.h"
#include "h3/core/random.h"
#include "h3/game/hero_state.h"

namespace h3::combat {

// The game state aiCheckRetreat reads besides the combat manager.
struct RetreatWorld {
    int32_t difficulty = 0;          // game +0x1f6d8
    int8_t victoryType = -1;         // game +0x1f89c (5: defeat a hero)
    int32_t victoryHeroId = -1;      // game +0x1f8d0
    int32_t gold = 0;                // the acting hero's owner's gold (player +0xb4)
    int32_t playerId = -1;           // combatManager +0x54a8[side]: the player aiGetValueOfArtifact values for
    // The owner's towns (player +0x3e count, +0x40 ids): the town's full building mask (+0x158, which hasBuilding
    // reads), whether it is the defending town (+0x53c8); a missing town (id -1) is a null read in the original.
    struct Town {
        bool exists = true;
        uint64_t built = 0;
        bool defending = false;
    };
    uint64_t defendingBuilt = 0;     // the defending town's full building mask (+0x158)
    std::vector<Town> towns;
    // aiGetValueOfArtifact GOG 0x433aa0 (artifact, player) (adv::AiValueOfArtifactForPlayer with the adventure state;
    // nullopt: not reproduced).
    std::function<std::optional<int32_t>(const game::HeroArtifact&, int32_t)> artifactValue;
    // Fills the fields above for the side whose hero is about to be judged: the original reads them at that moment, and
    // one step of the battle's loop can hand the turn to the other side first. Empty: they are given as they stand.
    std::function<void(int32_t side)> prepare;
};

// failedSiege: the attacker's turn in a siege with the drawbridge up, none of its stacks flying, the catapult or able
// to shoot, the four walls 1, 2, 4, 5 standing and every enemy (not an arrow tower) in the castle.
std::optional<bool> FailedSiege(const Battle& b, const CombatContext& c);
// hero::getSurrenderCostFactor GOG 0x4e4580: 1 − Diplomacy's factor (times 1 + 0.05 per level with the Diplomacy
// specialty, +0.1 for each of the Statesman's Medal, Diplomat's Ring, Ambassador's Sash; at most 0.9), the x87 value.
std::optional<double> SurrenderCostFactor(const game::HeroState& h, const CombatContext& c);
// getSurrenderCost GOG 0x477a00: half the gold cost of the current side's creatures beyond those resurrected in the
// battle (slots 0..19, not summoned), times the hero's factor.
std::optional<int32_t> SurrenderCost(const Battle& b, const CombatContext& c);
// aiCheckRetreat: whether the current side's hero gives up — the human side or a computer at difficulty 1 and up (one
// in two at 1), no Shackles of War, not the hero the map must defeat; the owner has a tavern town elsewhere than the
// besieged one (a defending Stronghold needs its special building); then a failed siege, or with artifacts worth
// 1000 or 2000 experience: simulateCombat(side, surrender) leaving none of its stacks alive, or (gold enough to pay
// and 2500 more) the side's fight values below a threshold of the total. nullopt: not reproduced.
std::optional<bool> AiCheckRetreat(Battle& b, CombatSearch& s, const RetreatWorld& w, const PathConstants& k,
                                   const CombatContext& c, Random& rng);
// doSpellAI's early exits: true when the current side's hero cast this round, in tactics, for a siege weapon or when
// the side cannot cast (doSpellAI then returns 0 at once).
std::optional<bool> SpellAiSkips(const Battle& b, const CombatContext& c);
// doSpellAI: next action 0; nothing when the side's hero cast this round, in tactics, for a siege weapon or when it
// cannot cast; else type_AI_spellcaster(side) and castSpell(aiCheckRetreat()). Returns whether a spell is cast.
std::optional<bool> DoSpellAi(Battle& b, CombatSearch& s, const RetreatWorld& w, const PathConstants& k,
                              const CombatContext& c, Random& rng);

}  // namespace h3::combat
