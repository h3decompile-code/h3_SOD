#pragma once
// The campaign start bonuses applied to the game (the chosen bonus of a TCampaignStartBonusOption, applied by
// ScenarioStruct::giveCrossoverArtifacts at the end of game::newMap): getCampaignBonusHero GOG 0x4840d0 (ENG
// 0x483c00), the eight TCampaign*Bonus::apply (GOG: spell 0x4840a0, spell scroll 0x4842d0, creature 0x484310,
// building 0x484650, artifact 0x484860, primary skills 0x484b90, secondary skill 0x484ca0, resources 0x484e20; each
// its own function in campaign_bonus.cpp) and TCampaignStartBonusOption::apply 0x485380. Spec: re/notes/campaign.md.
#include <cstdint>
#include <functional>

#include "h3/campaign/campaign_file.h"
#include "h3/game/hero_state.h"
#include "h3/map/newmap.h"

namespace h3::campaign {

constexpr int kNotReproduced = -1;

// What the bonuses read beside the game.
struct BonusContext {
    const game::HeroTables* tables = nullptr;
    bool rus = false;                // HeroWorldOf's build (giveArtifact)
    // g_game->m_campaign and the map: the creature bonus's town scenarios (1/0 and 3/1) and the building bonus's
    // every-town scenario (1/3).
    int32_t currentCampaign = kNoCampaign;
    int8_t currentMap = -1;
    // town::buildBuilding GOG 0x5bede0 (town, b, 0, 0) (h3/adv/town_buy.h's BuildBuilding with its context): 0 or
    // kNotReproduced; unset: kNotReproduced when a building bonus is applied.
    std::function<int(int32_t town, int32_t building)> buildBuilding;
};

// armyGroup::add(type, count, -1) 0x44ace0 on a hero's army: the slot holding that type, else the first empty one;
// a negative count there starts from 0. false: no slot.
bool HeroArmyAdd(game::HeroState& h, int32_t type, int32_t count);

// getCampaignBonusHero GOG 0x4840d0 (selector, player): -3 the player's strongest hero (heroPower, the first of
// equals), -2 its first hero, -1 none, else that hero when the player owns it. Null: none. ok false: not reproduced (a
// player or hero id outside the arrays).
game::HeroState* CampaignBonusHero(map::NewMapGame& g, int32_t selector, int32_t player, bool& ok);

// TCampaign*Bonus::apply(player). 0 or kNotReproduced (an index outside the arrays, giveArtifact's unmodelled
// branches, a refused buildBuilding).
int ApplyBonus(map::NewMapGame& g, const Bonus& b, int32_t player, const BonusContext& c);

// TCampaignStartBonusOption::apply GOG 0x485380: the bonus the briefing chose (m_briefingChoice as unsigned, past the list: none).
int ApplyStartOption(map::NewMapGame& g, const StartOption& o, int32_t briefingChoice, const BonusContext& c);

}  // namespace h3::campaign
