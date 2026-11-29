#pragma once
// The computer player's turn (philai.cpp / ai_player.cpp). Reference is the original English GOG exe (ENG HD addresses
// in parentheses); ported from homm3-decomp's source, checked against the instructions:
//  - aiSetHeroBonuses 0x527760 (0x527c40): the hero's AI turn values with type_spellvalue (ai_spell_value.h; its
//    getValueOfIncrease is inlined) and valueOfExperience (auto_combat.h);
//  - philAI::getTurnAIVars 0x527960 (0x527e40): every hero of the current player, the average artifact value
//    (aiGetValueOfArtifact(artifact, player): ai_artifact.h) and type_AI_player::setAttackBonuses (inlined).
// Not ported (the adventure screen): the hourglass globals getTurnAIVars clears (g_curHourGlassPhase 0x691684,
// g_sandAnim 0x691680).
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/adv/ai_artifact.h"
#include "h3/map/player_record.h"
#include "h3/combat/auto_combat.h"
#include "h3/game/hero_state.h"

namespace h3::adv {

constexpr float kQuarter = 0.25f, kThreeQuarters = 0.75f;  // 0x64058c, 0x640588 (ENG 0x64059c, 0x640598)

// aiSetHeroBonuses(hero): +0x109 valueOfExperience of its army; with the type_spellvalue of the hero and the base
// best spell value (every class): +0x47e power = max(the gain of one more power and duration, 10), +0x482 duration =
// the gain of one more duration, +0x486 knowledge = max(the gain of 30 more mana / 3, 10); then with the hero's current
// mana as the valuer's (a new base): +0x48e well = the gain of the mana up to the maximum (0 when the hero has it),
// +0x48a spring = the gain of the mana up to twice the maximum (0 when it has that). magicTerrain: the magic ground
// under the hero (hero::getSpecialTerrain). false: not reproduced (valueOfExperience's or type_spellvalue's refusals).
bool AiSetHeroBonuses(game::HeroState& h, int32_t magicTerrain, const combat::AiCombatWorld& w,
                      const combat::CombatContext& c);

// What philAI::getTurnAIVars reads and writes.
struct TurnVarsWorld {
    AiArtifactWorld* artifacts = nullptr;             // aiGetValueOfArtifact, its combat context and the magic ground
    const combat::AiCombatWorld* combat = nullptr;    // valueOfExperience: the hero cost and the experience table
    std::vector<game::HeroState>* heroes = nullptr;   // game+0x21620
    int8_t heroCount = 0;                             // g_currentPlayer (0x69ccb0) +0x01
    std::array<int32_t, 8> heroIds{};                 // g_currentPlayer +0x08
    int32_t currentPlayer = 0;  // the index of g_currentPlayer (whose list heroCount / heroIds are; map::PlayerHeroAt)
    int8_t difficulty = 0;                            // game+0x1f6d8
    // Written: g_currentPlayer +0x164 (m_turnValueOfAvgArtifact) and type_AI_player's attack bonuses 0x6604f8
    // (computer) and 0x6604fc (human).
    float turnValueOfAvgArtifact = 0;
    float attackComputerBonus = 0, attackHumanBonus = 0;
};

// philAI::getTurnAIVars(player): aiSetHeroBonuses of each of the current player's heroes; the average of
// aiGetValueOfArtifact(artifact, player) over the artifacts 7..143 not disabled (as a float of the double quotient);
// the attack bonuses: difficulty 0 gives 1 (computer) and -0.4 (human), else 0.75 - d/4 and (d + 1)/4. false: not
// reproduced (a hero entry -1 or past the heroes — the original passes NULL —, or the valuations' refusals; the heroes
// may already have changed).
bool GetTurnAIVars(int32_t player, TurnVarsWorld& w);

}  // namespace h3::adv
