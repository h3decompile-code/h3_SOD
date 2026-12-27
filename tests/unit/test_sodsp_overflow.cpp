// SoD_SP's FixTurretBug and FixCreaturesOverflow (h3/mod/options.h, block A4 of docs/hd-options-plan.md): the formulas
// of the stubs SoD_SP writes into the exe (re/notes/hd-sodsp-handlers.md "The naked stubs"), in both option states. The
// diff tests against the image are HdSodSp_FixCreaturesOverflow_Swap (the HD stand), Diff_ArmyGroupSwap_Counts (GOG)
// and the option runs of the ordinary diff tests (H3_HD_OPTIONS=FixTurretBug=..., FixCreaturesOverflow=...).
#include <cmath>
#include <cstdint>
#include <memory>

#include "h3/adv/town_buy.h"
#include "h3/core/crt.h"
#include "h3/game/hero_skills.h"
#include "h3/mod/options.h"
#include "test.h"

using namespace h3;

namespace {

// One option state for a scope (the pack loaded), the defaults back at the end.
struct OptionState {
    OptionState(bool turret, bool creatures, bool loaded = true) {
        mod::Options o;
        o.sodsp.loaded = loaded;
        o.sodsp.fixTurretBug = turret;
        o.sodsp.fixCreaturesOverflow = creatures;
        mod::Current() = o;
    }
    ~OptionState() {
        mod::Current() = mod::Options{};
        mod::Multiplayer() = false;
    }
};

// The stub's two instructions after `call computeDefenderDamageReduction` (ST0 = the reduction, the damage in memory):
// `fmul m64` (FixTurretBug in single player) and `fdivr m64` (HD's regenerated exe).
double StubFmul(double damage, double reduction) { return reduction * damage; }
double StubFdivr(double damage, double reduction) { return damage / reduction; }

}  // namespace

// The arrow tower's damage: a product without the mods (the GOG exe) and with FixTurretBug in single player (the stub's
// `fmul`); the regenerated exe's `fdivr` with HD or SoD_SP on otherwise.
TEST(SodSp_FixTurretBug_Formula) {
    // computeDefenderDamageReduction's values: 1 (nothing), the Air Shield's effect, half with Stone Gaze, the
    // Armorer's factor (1 - 0.05 / 0.10 / 0.15, the specialty on top), and their products.
    const double reductions[] = {1.0, 0.75, 0.5, 0.25, 0.95, 0.9, 0.85, 0.75 * 0.5, 0.5 * 0.85, 0.25 * 0.5 * 0.85};
    int differ = 0;
    for (const bool multiplayer : {false, true})
        for (const int mods : {0, 1, 2, 3}) {  // no mod, HD alone, SoD_SP without and with the option
            OptionState state(mods == 3, false, mods >= 2);
            mod::Current().hd.loaded = mods == 1;
            mod::Multiplayer() = multiplayer;
            const bool product = mods == 0 || (mods == 3 && !multiplayer);
            for (int32_t sum = 2; sum <= 4000; sum += 37)
                for (const double r : reductions) {
                    const double ours = mod::TowerReducedDamage(double(sum), r);
                    CHECK(ours == (product ? StubFmul(double(sum), r) : StubFdivr(double(sum), r)));
                    if (Ftol(StubFdivr(double(sum), r)) != Ftol(StubFmul(double(sum), r))) {
                        ++differ;
                        CHECK(r != 1.0);
                    }
                }
        }
    CHECK(differ > 0);
    // An Air Shield (0.75) on 100 arrows' damage: 75 in the GOG exe and with FixTurretBug, 133 in HD's exe.
    CHECK_EQ(Ftol(mod::TowerReducedDamage(100.0, 0.75)), 75);
    CHECK_EQ(Ftol(StubFdivr(100.0, 0.75)), 133);
}

// The 16-bit count: sign-extended without the option or without the pack, whole with it (single player and
// multiplayer alike: no HD+ hook is modelled at the four sites).
TEST(SodSp_FixCreaturesOverflow_Count16) {
    const int32_t counts[] = {0, 1, 32766, 32767, 32768, 32769, 65535, 65536, 65537, 100000, -1, -32768, -32769,
                              INT32_MAX, INT32_MIN};
    for (const int32_t c : counts) {
        {
            OptionState off(false, false);
            CHECK_EQ(mod::CreatureCount16(c, "test"), int32_t(int16_t(c)));
        }
        {
            OptionState notLoaded(false, true, false);
            CHECK_EQ(mod::CreatureCount16(c, "test"), int32_t(int16_t(c)));
        }
        for (const bool multiplayer : {false, true}) {
            OptionState on(false, true);
            mod::Multiplayer() = multiplayer;
            CHECK_EQ(mod::CreatureCount16(c, "test"), c);
        }
    }
    {
        OptionState off(false, false);
        CHECK_EQ(mod::CreatureCount16(32768, "test"), -32768);
        CHECK_EQ(mod::CreatureCount16(65535, "test"), -1);
        CHECK_EQ(mod::CreatureCount16(65536, "test"), 0);
    }
}

// armyGroup::swap: the source's count reaches the destination through 16 bits; the destination's count is whole.
TEST(SodSp_FixCreaturesOverflow_Swap) {
    for (const bool on : {false, true}) {
        OptionState state(false, on);
        int32_t srcTypes[7] = {1, 2, -1, -1, -1, -1, -1}, srcCounts[7] = {65535, 40000, 0, 0, 0, 0, 0};
        int32_t destTypes[7] = {3, -1, -1, -1, -1, -1, -1}, destCounts[7] = {70000, 0, 0, 0, 0, 0, 0};
        game::ArmyGroupSwap(srcTypes, srcCounts, 0, destTypes, destCounts, 0);
        CHECK_EQ(srcTypes[0], 3);
        CHECK_EQ(destTypes[0], 1);
        CHECK_EQ(srcCounts[0], 70000);
        CHECK_EQ(destCounts[0], on ? 65535 : -1);
        game::ArmyGroupSwap(srcTypes, srcCounts, 1, destTypes, destCounts, 1);
        CHECK_EQ(destCounts[1], on ? 40000 : 40000 - 65536);
        CHECK_EQ(srcCounts[1], 0);
    }
}

// FixPrimaryOverflow and the towns' once-per-hero buildings: 127 stays 127 at the Tower's, the Inferno's and the Fortress's, but at the
// Stronghold's Hall of Valhalla the mod's hook looks at another register (0x5be143) and the attack becomes -128, as without it.
TEST(SodSp_FixPrimaryOverflow_TownBuildings) {
    constexpr int kFortressCage = 17, kSpecial = 23;
    const struct { int8_t type; int building, skill; bool kept; } kCases[] = {
        {content::Raw(content::TownType::Tower), kSpecial, 3, true}, {content::Raw(content::TownType::Inferno), kSpecial, 2, true},
        {content::Raw(content::TownType::Stronghold), kSpecial, 0, false}, {content::Raw(content::TownType::Fortress), kFortressCage, 1, true}};
    for (const bool on : {false, true})
        for (const auto& c : kCases) {
            OptionState state(false, false);
            mod::Current().sodsp.fixPrimaryOverflow = on;
            const auto g = std::make_unique<map::NewMapGame>();
            game::TownState t;
            t.type = c.type;
            t.built |= game::BuildingBit(c.building);
            game::HeroState h;
            h.primarySkill[c.skill] = 127;
            adv::TownBuyContext buy;
            CHECK(adv::ApplySpecialBuildingEffect(*g, t, h, buy) == 0);
            CHECK(h.primarySkill[c.skill] == (on && c.kept ? 127 : -128));
        }
}
