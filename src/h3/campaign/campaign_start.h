#pragma once
// The scenario start's campaign steps around game::newMap: SCampaign::doPreLoadCustomization GOG 0x486440 (ENG
// 0x485f60) with game::rehomeCampaignHeroSetup (expanded into it), ScenarioStruct::giveCrossoverArtifacts 0x487900
// (0x487420) with offerArtifactToPlayerHeroes and the chosen start option's apply (campaign_bonus.h), and
// SCampaign::applyBriefingChoice 0x48b2e0 (0x48ae20). placeCrossoverHeroes is in campaign_place.h. Spec:
// re/notes/campaign.md.
#include <array>
#include <cstdint>

#include "h3/campaign/campaign_bonus.h"
#include "h3/campaign/campaign_state.h"
#include "h3/map/newmap.h"

namespace h3::campaign {

constexpr uint8_t kTavernPool = 0x40;  // hero::HERO_AVAILABILITY_TAVERN_POOL (game +0x4df18 per hero)

// What the steps read beside the game and the campaign.
struct StartContext {
    const game::HeroTables* tables = nullptr;
    bool rus = false;
    int32_t resourceMode = 3;  // *[0x69928c] (getNewHeroId)
};

// game::rehomeCampaignHeroSetup GOG 0x486110 (hero): a map setup of a crossover hero that is placed (location x >= 0)
// moves to another free hero of the same class (getNewHeroId(owner, 18, native, class)): the setup copied with the new
// id (and portrait when it was the old hero's), the old setup's location x := -1, the new hero owned by the setup's
// owner, the old one back in the tavern pool; no free hero: the setup's x := -1. 0 or kNotReproduced.
int RehomeHeroSetup(map::NewMapGame& g, int32_t hero, const StartContext& c);

// SCampaign::doPreLoadCustomization: every crossover hero (pools and heroes from the last) into the tavern pool, then
// rehomeCampaignHeroSetup for each in the same order. 0 or kNotReproduced.
int DoPreLoadCustomization(map::NewMapGame& g, const CampaignState& s, const StartContext& c);

// ScenarioStruct::giveCrossoverArtifacts: with the chosen option's crossover pool, the pool's artifacts and those of
// its heroes still in the tavern pool (19 worn, 64 carried), each in the scenario's crossover artifact plane offered
// to the option player's heroes in turn (giveArtifact) until one takes it; then the option's apply. 0 or
// kNotReproduced.
int GiveCrossoverArtifacts(map::NewMapGame& g, const Scenario& sc, const CampaignState& s, const BonusContext& bc);

// SCampaign::applyBriefingChoice(option): the choice kept, the assigned heroes cleared; campaign 0 map 2 sets player
// 2's town type to Inferno, campaign 4 map 2 to Inferno (choice 0) or Dungeon (choice 1). townTypes: game +0x1f6b0.
void ApplyBriefingChoice(CampaignState& s, int32_t option, std::array<int32_t, game::kPlayerCount>& townTypes);

}  // namespace h3::campaign
