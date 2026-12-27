// The order of the AI valuations' products (re/tasks/combat.md AI-11): type_AI_spellcaster::getDefenseBoostValue GOG
// 0x4387c0 ends with sqrt(increase), fsub 1.0, fmul total, fmul scale, _ftol (0x4388e8..0x4388fc). The products round
// differently in the other order; h3/combat/ai_enchant.cpp Valuer::DefenseBoost evaluates them as the asm does.
#include <cmath>

#include "h3/core/crt.h"
#include "test.h"

namespace {
int32_t Original(double increase, double total, double scale) {
    return h3::Ftol((std::sqrt(increase) - 1.0) * total * scale);
}
int32_t Reordered(double increase, double total, double scale) {
    return h3::Ftol(scale * total * (std::sqrt(increase) - 1.0));
}
}  // namespace

TEST(AiDefenseBoost_ProductOrder) {
    const double third = 1.0 / 3.0;  // Duration(duration, false) with duration 1 of 3 rounds left
    CHECK_EQ(Original(6.25, 14, third), 7);
    CHECK_EQ(Reordered(6.25, 14, third), 6);
    CHECK_EQ(Original(16, 7, third), 7);
    CHECK_EQ(Reordered(16, 7, third), 6);
    CHECK_EQ(Original(3.0625, 28, third), 7);
    CHECK_EQ(Reordered(3.0625, 28, third), 6);
}
