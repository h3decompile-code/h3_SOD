// Combat AI value arithmetic whose operation order decides the truncated result (AI-1).
#include <cstdint>

#include "h3/combat/ai_spellcaster.h"
#include "test.h"

// type_AI_spellcaster::getDefenseBoostValue GOG 0x4387c0 ends with fsqrt, fsub 1.0, fmul total, fmul scale
// (0x4388e7..0x4388f9). scale * total * (sqrt - 1) rounds one ulp lower at these values and truncates to one less.
TEST(AiValues_DefenseBoostGainOrder) {
    const double scale = 5.0 / 6.0;
    CHECK_EQ(h3::combat::DefenseBoostGain(scale, 198, 1.44), 33);
    CHECK_EQ(h3::combat::DefenseBoostGain(scale, 396, 1.44), 66);
    CHECK_EQ(h3::combat::DefenseBoostGain(scale, 792, 1.44), 132);
    CHECK_EQ(h3::combat::DefenseBoostGain(1.0, 100, 4.0), 100);
}
