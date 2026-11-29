#pragma once
// The campaign's heroes placed by game::newMap: ScenarioStruct::placeCrossoverHeroes GOG 0x487290 (ENG 0x486db0) with
// its VC6 std::sort over HeroPlaceholderStronger (0x48eec0), SCampaign::findCrossoverHero (inlined),
// ScenarioStruct::initializeCrossoverHero 0x486590 (0x4860b0) and placeStartingHero 0x487020 (0x486b40); and the
// three campaign callbacks of map::NewMapContext (doPreLoadCustomization, placeCrossoverHeroes,
// giveCrossoverArtifacts) wired to the ported steps. Checked against the GOG instructions. Spec: re/notes/campaign.md.
#include <cstdint>

#include "h3/campaign/campaign_bonus.h"
#include "h3/campaign/campaign_start.h"
#include "h3/campaign/campaign_state.h"
#include "h3/map/newmap.h"

namespace h3::campaign {

// ScenarioStruct::initializeCrossoverHero(placeholder, source): the source hero's game record (by its id) takes the
// keep flags' parts of the source (experience and level; the primary skills around the first 16 worn artifacts;
// the secondary skills), the placeholder's trigger cell and owner, the source's class, name and portrait, no patrol;
// campaign 8 map 3 gives hero 151 portrait 153 and +4 attack and defense, campaigns 7 maps 6..7 give hero 155 a patrol
// of 10 around its cell; the army is the source's creatures in the crossover creature plane (campaign 9 maps 0..1
// clear the plane once map 0 or 1 is completed — on the scenario itself), else random troops; the spellbook (with the
// book artifact when artifacts are not kept), the worn and carried artifacts (all, or those in the crossover artifact
// plane), the gender and custom biography, spell points and movement, one step west off a town entrance, the owner's
// hero list, the cell obscured, heroOwner and heroMayBeHiredBy, the scouting radius revealed and the hero appended to
// the assigned heroes. 0 or kNotReproduced (the hero is partly changed).
int InitializeCrossoverHero(map::NewMapGame& g, Scenario& sc, CampaignState& s, const map::HeroPlaceholder& ph,
                            const HeroBytes& source, map::HeroPlacement& hp);

// ScenarioStruct::placeStartingHero(placeholder): a named placeholder's hero is re-homed (rehomeCampaignHeroSetup),
// an unnamed one takes getStartingHeroId(the owner's town type, owner); heroMaybe if unset; hero::initialize, the
// trigger cell and owner, random troops, movement (no spell points), one step west off a town entrance, the owner's
// list, the cell, heroOwner, heroMayBeHiredBy and the scouting radius. 0 or kNotReproduced.
int PlaceStartingHero(map::NewMapGame& g, const map::HeroPlaceholder& ph, map::HeroPlacement& hp,
                      const StartContext& c);

// ScenarioStruct::placeCrossoverHeroes: the chosen start option's player and crossover pool (written to the current
// scenario's result), the map's placeholders sorted by their power byte (signed, descending; VC6's sort) — the
// original's power byte of a named placeholder is uninitialized stack memory, the model's is 0 —; each named
// placeholder takes its hero out of the local copy of the pool and is given the campaign's pool record of that hero
// (the last pool first); the pool's remaining heroes go to the option player's unnamed placeholders in order; then a
// loss condition "lose hero" whose cell holds no hero gets placeStartingHero on the placeholder at that cell (and
// returns), and an option player still without heroes gets placeStartingHero on the last placeholder the loops looked
// at. 0 or kNotReproduced.
int PlaceCrossoverHeroes(map::NewMapGame& g, Scenario& sc, CampaignState& s, map::HeroPlacement& hp,
                         const StartContext& c);

// The three campaign callbacks of newMap for a scenario (newMap's ScenarioStruct* not NULL): campaignScenario set,
// doPreLoadCustomization, placeCrossoverHeroes and giveCrossoverArtifacts (with the chosen bonus). The objects must
// outlive the NewMap call; bc.currentCampaign / currentMap are taken from s.
void WireNewMapCampaign(map::NewMapContext& ctx, map::NewMapGame& g, Scenario& sc, CampaignState& s,
                        const StartContext& c, BonusContext& bc);

}  // namespace h3::campaign
