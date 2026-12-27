#pragma once
// The end-of-game scores: game::getLocalPlayerGamePos GOG 0x4cea20 (ENG 0x4ce6e0), game::getBaseMapScore 0x4f3e30
// (0x4f44c0), game::getMapScore 0x4f3eb0 (0x4f4540), highScoreManager::getMonType 0x4e9830 (0x4e9910; the creature
// that names the rating), SCampaign::getScore 0x48b200 (0x48ad40) and SCampaign::getTotalTime 0x48b280 (0x48adc0).
// The high-score table itself (addScoreToHighScore with its name dialog, the HiScore.dat file) and the congratulation
// screen are UI. Spec: re/notes/campaign.md.
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/game/game_ids.h"

namespace h3::res {
class ExeImage;
}

namespace h3::campaign {

constexpr int kDifficultyCount = 5;      // the setup's difficulties 0..4 (easy .. impossible)
constexpr int kScoreCreatureRows = 118;  // g_highScoreCreatureTable's rows

// Static exe data (ENG addresses; Rus() for RUS).
struct ScoreExeData {
    uint32_t difficultyFactors = 0x67f5b4;  // float[5] g_mapScoreDifficultyFactor
    uint32_t creatureTable = 0x67f1fc;      // i16[118][2] g_highScoreCreatureTable: (score limit, creature)
    static ScoreExeData Rus();
};
// DI-Q7-10: getMapScore and showCongrats index the factor table with the setup's signed difficulty byte unchecked.
// The dwords a byte reaches (index -128..127, 512 bytes on either side) lie in the exe's .data, among constants: GOG
// 0x67f358..0x67f757 holds the high-score creature tables, string literals, g_defaultGameContext (3) and
// g_townBuildingSpriteNames (pointers). The only dwords written at run time, g_highMemBuffer (index 6: 5 in the file,
// 8000 after oldmain's checkMem) and g_colorCyclingEnabled (index 7: 1 or 0), are denormal floats either way, so
// both products truncate to 0 whichever value the game holds: the exe file's bytes stand for the running game's.
constexpr int kDifficultyWindow = 256, kDifficultyWindowZero = 128;  // a signed byte: index = difficulty + 128

struct ScoreConstants {
    std::array<float, kDifficultyCount> difficultyFactors{};
    std::array<float, kDifficultyWindow> difficultyWindow{};  // the dwords at the table + 4 * (-128..127)
    bool hasDifficultyWindow = false;  // false: the exe has no data around the table (out-of-range refused)
    std::array<std::array<int16_t, 2>, kScoreCreatureRows> creatureTable{};
};
bool LoadScoreConstants(const res::ExeImage& exe, const ScoreExeData& d, ScoreConstants& out);

// What the scores read from the game (the global game: getBaseMapScore takes the player from g_game, not `this`).
struct ScoreGame {
    uint16_t day = 1, week = 1, month = 1;  // game +0x1f63e, +0x1f640, +0x1f642
    int8_t difficulty = 0;                  // game +0x1f6d8: the setup's difficulty (a signed byte index)
    std::array<uint8_t, game::kPlayerCount> human{};  // player +0xe2
    std::array<int8_t, game::kPlayerCount> towns{};   // player +0x3e: the number of towns
    int32_t netProtocol = 0;                // g_mpNetProtocol GOG 0x6989f0: 3 hot seat
    int32_t netLocalGamePos = 0;            // g_netLocalGamePos GOG 0x69cca8
    int32_t localGamePos = 0;               // g_localGamePos GOG 0x699554
    int32_t grailOwner = -1;                // g_grailOwner GOG 0x69950c: the player who dug up the Grail
    uint8_t normalVictory = 0;              // g_normalVictory GOG 0x69951c
};

// game::getLocalPlayerGamePos GOG 0x4cea20: in a hot-seat game g_netLocalGamePos when it is a human player 0..7, else
// the last human (getLastHuman: 7 down to 0, else 0); otherwise g_localGamePos.
int32_t LocalPlayerGamePos(const ScoreGame& g);

// game::getCurrentTurn: day + (week - 1) * 7 + (month - 1) * 28 in 16 bits.
int16_t CurrentTurn(const ScoreGame& g);

// game::getBaseMapScore GOG 0x4f3e30: 200 + 25 for the Grail's owner + 25 for a normal victory - (turn + 10) / (towns +
// 5), in 16 bits. nullopt: the local player outside 0..7 (the player record read outside the array) or a division by
// zero.
std::optional<int16_t> BaseMapScore(const ScoreGame& g);

// game::getMapScore GOG 0x4f3eb0: ftol(float(base) * factor[difficulty]) in 16 bits (the x87 product, not rounded to a
// float). nullopt: as BaseMapScore, or a difficulty outside 0..4.
std::optional<int16_t> MapScore(const ScoreGame& g, const ScoreConstants& k);

// The factor the original reads for a difficulty byte: the table for 0..4, the exe's dwords around it otherwise
// (ScoreConstants::difficultyWindow); nullopt outside a signed byte or without the window.
std::optional<float> DifficultyFactor(int32_t difficulty, const ScoreConstants& k);

// showCongrats' rating of a scenario (GOG 0x4f4085..0x4f40a6): _ftol(fld float factor[difficulty]; fmul float 100.0f),
// the x87 product unrounded (Hard: 1.2999999523 * 100 = 129.99999523 gives 129, a float product 130). A hacked
// difficulty byte reads the exe's dwords around the table (DifficultyFactor); nullopt where DifficultyFactor is.
std::optional<int32_t> DifficultyRating(int32_t difficulty, const ScoreConstants& k);

// highScoreManager::getMonType GOG 0x4e9830 (score, type) (__fastcall): a scenario score (type 1) as it is, a campaign
// score (type 0) divided by 5; the first table row whose limit is not below it gives the creature. nullopt: the search
// runs past the table.
std::optional<int32_t> MonType(int32_t score, int32_t type, const ScoreConstants& k);

// CampaignScenarioInfo (0x14): +0 completed, +4 days, +8 score, +0xc crossover pool index, +0x10 completion order.
struct ScenarioResult {
    bool completed = false;
    int32_t days = 0;
    int32_t score = 0;
    int32_t index = -1;
    int32_t completeOrder = 0;
};

// SCampaign::getScore GOG 0x48b200: the rounded mean of the completed scenarios' scores that are not negative, times 5
// (0 without any).
int32_t CampaignScore(const std::vector<ScenarioResult>& results);
// SCampaign::getTotalTime GOG 0x48b280: the days of the completed scenarios.
int32_t CampaignTotalTime(const std::vector<ScenarioResult>& results);

}  // namespace h3::campaign
