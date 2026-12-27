#pragma once
// The running campaign (SCampaign, game +0x1f458, 0x7c bytes) and what happens when a scenario is won:
// SCampaign::completeCurrentMap GOG 0x489820 (ENG 0x489360) with pruneCrossoverHeroes 0x489e20 (0x489960),
// campaignComplete 0x4897d0, CrossoverHeroStronger 0x483f80 with heroPower 0x483f50 and hero::getPrimarySkillTotal,
// the crossover pool queries of the start options (getCrossoverPoolIndex 0x484f80, canUseCrossoverPool 0x485000, the
// crossover option's own 0x4859b0 / 0x4859e0, ScenarioStruct::prerequisitesMet), and
// CampaignHeaderStruct::getAvailableScenarios 0x488f00. Spec: re/notes/campaign.md.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "h3/campaign/campaign_file.h"
#include "h3/campaign/score.h"
#include "h3/game/game_ids.h"
#include "h3/game/hero_state.h"
#include "h3/game/heroes.h"
#include "h3/map/player_record.h"

namespace h3::campaign {

// A hero record as the original copies it. Bytes +0x3da..+0x3e9 are hero::m_customName, a std::string that the
// original's copies duplicate: the model keeps the bytes as they are and the content apart in `biography`.
struct HeroBytes : std::array<uint8_t, game::kHeroStateSize> {
    std::string biography;
};

// SCampaign.
struct CampaignState {
    uint8_t isCheater = 0;                 // +0x00
    uint8_t secretActive = 0;              // +0x01: the secret campaign unlocked
    int8_t currentMap = -1;                // +0x02
    int32_t currentCampaign = kNoCampaign;  // +0x04 (21: none)
    int32_t numMapRegions = -1;            // +0x08
    int8_t crossoverIndex = -1;            // +0x0c: the crossover pool of the scenario won last
    int32_t briefingChoice = -1;           // +0x10
    std::string fileName;                  // +0x14
    std::array<uint8_t, kCampaignMapCount> completed{};  // +0x24: the campaigns completed
    std::vector<std::vector<HeroBytes>> heroPools;                  // +0x3c: the crossover heroes by pool
    std::vector<std::vector<game::HeroArtifact>> artifactPools;     // +0x4c: the crossover artifacts by pool
    std::vector<ScenarioResult> results;                            // +0x5c: by scenario
    std::vector<int32_t> assigned;                                  // +0x6c: the heroes placed on the current map
};

// What completeCurrentMap reads from the game.
struct CampaignGame {
    ScoreGame score;  // the date and the map score (and the players' human flags)
    struct Player {
        int8_t numHeroes = 0;                 // +0x01
        std::array<int32_t, map::kHeroListSize> heroes{};  // +0x08
        int8_t numTowns = 0;                  // +0x3e
        std::array<int8_t, map::kTownListSize> towns{};    // +0x40
    };
    std::array<Player, game::kPlayerCount> players;
    const std::vector<HeroBytes>* heroes = nullptr;  // game +0x21620: the 156 heroes
    std::vector<int32_t> townGarrisons;              // game +0x21614: each town's garrison hero (+0x0c)
};

// CrossoverHeroStronger: by heroPower (getPrimarySkillTotal — each primary skill capped at 99, below 1 counting 0
// for attack and defense and 1 for power and knowledge — plus the secondary skill levels), then that plus the
// experience, then the id, all descending.
bool CrossoverHeroStronger(const HeroBytes& a, const HeroBytes& b);

// The start option's getPlayer(which) (the crossover option takes choice 0 for -1). nullopt: no option, or a choice
// outside its list.
std::optional<int32_t> OptionPlayer(const StartOption& o, int32_t which);
int32_t OptionCount(const StartOption& o);
// The option's getStartingHeroId(which): the hero option's hero of the choice, -1 for the others. nullopt: no option
// or a choice outside the hero list.
std::optional<int32_t> OptionStartingHeroId(const StartOption& o, int32_t which);
// ScenarioStruct::markCrossoverHeroes GOG 0x487e10. false: a placeholder outside the 156 entries.
bool MarkCrossoverHeroes(const Scenario& sc, std::array<bool, game::kHeroCount>& wanted);
// getCrossoverPoolIndex GOG 0x484f80 (scenario, which): the crossover option's pool of the choice's scenario; the
// others the campaign's crossover pool (+0xc) when the scenario carries artifacts, has placeholders or crossover heroes
// for the option's player, else -1. nullopt: an index outside the arrays.
std::optional<int32_t> CrossoverPoolIndex(const Scenario& sc, int32_t which, const CampaignState& s);

// The playback of a scenario's prologue or epilogue: CampaignHeaderStruct::playScenarioText (expanded in GOG):
// soundManager::stopAllSamples(1), then ScenarioStruct::playText, the text's MapTextStruct::play when the scenario has
// one. The video, the music and the subtitles are the host's (MapTextStruct::play is not cloned:
// re/audit/not_planned.csv).
class ScenarioTextHost {
public:
    virtual ~ScenarioTextHost() = default;
    virtual void StopAllSamples() = 0;                                            // soundManager::stopAllSamples(1)
    virtual void PlayMapText(int32_t scenario, bool epilogue, const MapText& t) = 0;  // MapTextStruct::play
};
// SCampaign::playScenarioPrologue GOG 0x48a270: the current scenario's prologue. false: not reproduced (the current
// map outside the scenarios).
bool PlayScenarioPrologue(const CampaignState& s, const Campaign& c, ScenarioTextHost& host);
// SCampaign::playScenarioEpilogue GOG 0x48a2a0: the current scenario's epilogue; in campaign 2 with scenarios 0 and 1
// won and 2 not, scenario 2's prologue after it. false: not reproduced (a scenario or result outside its vector).
bool PlayScenarioEpilogue(const CampaignState& s, const Campaign& c, ScenarioTextHost& host);

// SCampaign::campaignComplete: every scenario completed.
bool CampaignComplete(const CampaignState& s);

// SCampaign::getCurrentScenario GOG 0x57c780 (&m_mapScores[m_currentMap]: the signed byte unchecked, movsx) and its
// m_completed. A hacked save's current map outside the scores reads the heap around the vector's buffer: nullopt (the
// read leaves the modelled memory: not reproduced).
std::optional<bool> CurrentScenarioCompleted(const CampaignState& s);

// ScenarioStruct::usesCrossoverPool(pool) (hasMap and the option's canUseCrossoverPool) and getMaxCrossoverHeroes.
// nullopt: a read the original makes outside its arrays (no start option, a player or scenario index outside them).
std::optional<bool> UsesCrossoverPool(const Scenario& sc, int32_t pool, const CampaignState& s);
std::optional<int32_t> MaxCrossoverHeroes(const Scenario& sc);

// CampaignHeaderStruct::getAvailableScenarios GOG 0x488f00: a scenario without a map is unavailable and marked
// completed; one whose prerequisites are not all completed is unavailable. nullopt: a prerequisite past the results.
std::optional<std::vector<uint8_t>> AvailableScenarios(const Campaign& c, CampaignState& s);

// SCampaign::pruneCrossoverHeroes(header). nullopt: not reproduced (an index outside the arrays).
bool PruneCrossoverHeroes(CampaignState& s, const Campaign& c);

// SCampaign::completeCurrentMap(header): the scenario's days, score and completion order, its crossover pool (a new
// one the first time), the assigned heroes out of the pools, the first human player's heroes and town garrisons into
// the pool (and the five scripted heroes of campaigns 7 and 18), the pool's artifacts cleared, the campaign completed
// (the secret campaign for a score of 350 on campaigns 7..12 without cheats), then pruneCrossoverHeroes. false: not
// reproduced.
bool CompleteCurrentMap(CampaignState& s, const Campaign& c, const CampaignGame& g, const ScoreConstants& k);

}  // namespace h3::campaign
