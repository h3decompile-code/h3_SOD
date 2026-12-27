#include "h3/campaign/score.h"

#include <cmath>
#include <cstring>

#include "h3/core/crt.h"
#include "h3/res/exe_image.h"

namespace h3::campaign {

namespace {

constexpr int32_t kNetHotSeat = 3;  // g_mpNetProtocol: hot seat
constexpr int32_t kLastPlayer = game::kPlayerCount - 1;
constexpr int kDaysPerWeek = 7, kDaysPerMonth = 28;
constexpr int8_t kLastDifficulty = kDifficultyCount - 1;

}  // namespace

ScoreExeData ScoreExeData::Rus() {
    ScoreExeData d;
    d.difficultyFactors = 0x67e5d4;
    d.creatureTable = 0x67e21c;
    return d;
}

bool LoadScoreConstants(const res::ExeImage& exe, const ScoreExeData& d, ScoreConstants& out) {
    const uint8_t* f = exe.At(d.difficultyFactors, sizeof out.difficultyFactors);
    const uint8_t* t = exe.At(d.creatureTable, sizeof out.creatureTable);
    if (!f || !t) return false;
    std::memcpy(out.difficultyFactors.data(), f, sizeof out.difficultyFactors);
    std::memcpy(out.creatureTable.data(), t, sizeof out.creatureTable);
    const uint32_t windowAt = d.difficultyFactors - uint32_t(sizeof(float)) * kDifficultyWindowZero;
    const uint8_t* w = exe.At(windowAt, sizeof out.difficultyWindow);
    out.hasDifficultyWindow = w != nullptr;
    if (w) std::memcpy(out.difficultyWindow.data(), w, sizeof out.difficultyWindow);
    return true;
}

int32_t LocalPlayerGamePos(const ScoreGame& g) {
    if (g.netProtocol == kNetHotSeat) {
        const int32_t pos = g.netLocalGamePos;
        if (pos >= 0 && pos < game::kPlayerCount && g.human[size_t(pos)]) return pos;
        for (int32_t i = kLastPlayer; i >= 0; --i)
            if (g.human[size_t(i)]) return i;
        return 0;
    }
    return g.localGamePos;
}

int16_t CurrentTurn(const ScoreGame& g) {
    return int16_t(g.day + (g.week - 1) * kDaysPerWeek + (g.month - 1) * kDaysPerMonth);
}

std::optional<int16_t> BaseMapScore(const ScoreGame& g) {
    const int32_t pos = LocalPlayerGamePos(g);
    if (pos < 0 || pos > kLastPlayer) return std::nullopt;  // &players[pos] outside the array
    const int32_t divisor = int32_t(g.towns[size_t(pos)]) + 5;
    if (divisor == 0) return std::nullopt;
    const int32_t turn = CurrentTurn(g);
    const int32_t v = (g.grailOwner == pos ? 25 : 0) - (turn + 10) / divisor + (g.normalVictory ? 25 : 0) + 200;
    return int16_t(v);
}

std::optional<int16_t> MapScore(const ScoreGame& g, const ScoreConstants& k) {
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (retail inlines getBaseMapScore: BaseMapScore's players[pos])
    const std::optional<int16_t> base = BaseMapScore(g);
    if (!base) return std::nullopt;
    const std::optional<float> factor = DifficultyFactor(g.difficulty, k);  // the signed byte unchecked
    if (!factor) return std::nullopt;
    // fild / fstp float / fld / fmul float / _ftol: the product of two floats is exact in the x87's 64-bit mantissa.
    const double product = double(float(*base)) * double(*factor);
    return int16_t(Ftol(product));
}

std::optional<float> DifficultyFactor(int32_t difficulty, const ScoreConstants& k) {
    if (difficulty >= 0 && difficulty <= kLastDifficulty) return k.difficultyFactors[size_t(difficulty)];
    if (!k.hasDifficultyWindow || difficulty < -kDifficultyWindowZero ||
        difficulty >= kDifficultyWindow - kDifficultyWindowZero)
        return std::nullopt;
    return k.difficultyWindow[size_t(difficulty + kDifficultyWindowZero)];
}

std::optional<int32_t> DifficultyRating(int32_t difficulty, const ScoreConstants& k) {
    const std::optional<float> factor = DifficultyFactor(difficulty, k);
    if (!factor) return std::nullopt;
    constexpr float kRatingScale = 100.0f;
    return Ftol(double(*factor) * double(kRatingScale));
}

std::optional<int32_t> MonType(int32_t score, int32_t type, const ScoreConstants& k) {
    if (!type) score /= 5;
    size_t i = 0;
    while (score > k.creatureTable[i][0])
        if (++i >= k.creatureTable.size()) return std::nullopt;
    return k.creatureTable[i][1];
}

int32_t CampaignScore(const std::vector<ScenarioResult>& results) {
    int32_t total = 0, count = 0;
    for (const ScenarioResult& r : results)
        if (r.completed && r.score >= 0) {
            total += r.score;
            ++count;
        }
    if (!count) return 0;
    return (total + count / 2) / count * 5;
}

int32_t CampaignTotalTime(const std::vector<ScenarioResult>& results) {
    int32_t total = 0;
    for (const ScenarioResult& r : results)
        if (r.completed) total += r.days;
    return total;
}

}  // namespace h3::campaign
