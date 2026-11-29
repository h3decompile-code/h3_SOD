#pragma once
// A computer player's hero meeting a hero of its own side on the map. Reference is the original English GOG exe (GOG
// addresses; the ENG HD ones in parentheses); ported from homm3-decomp's source (src/philai.cpp) and checked against
// the instructions and the diff test Diff_AiFriendlyHeroMeeting (tests/difftest/diff_ai_enter_town.cpp):
//  - aiFriendlyHeroMeeting 0x525dc0 (0x5262a0) (fastcall, the two heroes; advManager::doEventHero 0x4a2800 calls it
//    after exchangeSpells, h3/game/hero_meeting.h) with hero::getPrimarySkillTotal 0x4e5960,
//    playerData::hasGivenArtifact, type_AI_creature_swapper::doSwap (h3/adv/ai_creatures.h) and aiSwapArtifacts
//    (h3/adv/ai_equip.h).
#include "h3/adv/ai_creatures.h"
#include "h3/adv/ai_equip.h"

namespace h3::adv {

// aiFriendlyHeroMeeting(current, second): the hero of the higher primary skill total (hero::getPrimarySkillTotal) takes
// the other's creatures (doSwap with the other as the second hero, the Angelic Alliance as its owner has it given);
// equal totals swap nothing. Then aiSwapArtifacts both ways (current to second, second to current). 0 or
// kNotReproduced (the callees' refusals; the heroes are then partly changed).
int AiFriendlyHeroMeeting(map::NewMapGame& g, game::HeroState& current, game::HeroState& second,
                          const AiCreatureWorld& creatures, const EquipWorld& equip, const game::HeroTables& t);

}  // namespace h3::adv
