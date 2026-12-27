// HD.Fix.RMG.StartingHeroInPrison (h3/rmg/generator.h SelectPrisonHeroFrom, PrisonExclusionFrom; the lobby's
// LobbyRecordedHero) and SoD_SP's save seed switch (h3/mod/sodsp_state.h). The diff test against the image is the HD
// stand's HdStand_RmgPrisonHero.
#include <cstdint>
#include <cstring>

#include "h3/mod/sodsp_state.h"
#include "h3/rmg/generator.h"
#include "h3/ui/menu/lobby.h"
#include "test.h"

using namespace h3;

TEST(HdRmg_PrisonHero_Exclusion) {
    std::array<int32_t, rmg::kRmgPlayerCount> record;
    record.fill(-1);
    uint8_t excluded[rmg::kRmgHeroCount];
    CHECK_EQ(rmg::PrisonExclusionFrom(record, excluded), 0);
    for (uint8_t e : excluded) CHECK_EQ(int(e), 0);
    record.fill(0);  // the start-up record: hero 0 counts as chosen
    rmg::PrisonExclusionFrom(record, excluded);
    CHECK_EQ(int(excluded[0]), 1);
    CHECK_EQ(int(excluded[1]), 0);
    record = {5, -1, 155, 156, -2, 7, -1, 5};
    CHECK_EQ(rmg::PrisonExclusionFrom(record, excluded), 2);  // 156 and -2: outside HD's array
    CHECK_EQ(int(excluded[5]) + int(excluded[155]) + int(excluded[7]), 3);
}

TEST(HdRmg_PrisonHero_Choice) {
    uint8_t disabled[rmg::kRmgHeroCount] = {}, excluded[rmg::kRmgHeroCount] = {};
    // One candidate left: no draw (Range(0, 0)), the hero is disabled.
    std::memset(disabled, 1, sizeof disabled);
    disabled[40] = 0;
    Random rng;
    rng.Seed(77);
    CHECK_EQ(rmg::SelectPrisonHeroFrom(disabled, rmg::kMapSod, rng, excluded), 40);
    CHECK_EQ(int(rng.State()), 77);
    CHECK_EQ(int(disabled[40]), 1);
    CHECK_EQ(rmg::SelectPrisonHeroFrom(disabled, rmg::kMapSod, rng, excluded), -1);
    // The excluded hero is never chosen; ascending order: r = Range(0, n - 1) picks the r-th free hero from 0.
    std::memset(disabled, 1, sizeof disabled);
    disabled[3] = disabled[9] = disabled[150] = 0;
    excluded[9] = 1;
    rng.Seed(1);
    Random copy;
    copy.Seed(1);
    const int r = copy.Range(0, 1);
    CHECK_EQ(rmg::SelectPrisonHeroFrom(disabled, rmg::kMapRoe, rng, excluded), r == 0 ? 3 : 150);
    // The original over the first 128 heroes (RoE), chosen from the top.
    std::memset(disabled, 1, sizeof disabled);
    disabled[3] = disabled[150] = 0;
    CHECK_EQ(rmg::SelectPrisonHeroFrom(disabled, rmg::kMapRoe, rng, nullptr), 3);
}

TEST(HdRmg_LobbyRecordedHero) {
    ui::menu::LobbyPlayer p;
    int32_t hero = 0;
    CHECK(ui::menu::LobbyRecordedHero(p, hero));  // heroIndex -1
    CHECK_EQ(hero, -1);
    for (int i = 0; i < 16; ++i) p.availableHeroes[size_t(i)] = 100 + i;
    p.heroIndex = 15;
    CHECK(ui::menu::LobbyRecordedHero(p, hero));
    CHECK_EQ(hero, 115);
    p.heroIndex = 16;  // past the 16 heroes: the record's next field (startBonusIndex)
    p.startBonusIndex = 2;
    CHECK(ui::menu::LobbyRecordedHero(p, hero));
    CHECK_EQ(hero, 2);
    p.heroIndex = 20;  // past the record
    CHECK(!ui::menu::LobbyRecordedHero(p, hero));
}

TEST(SodSp_SaveSeed) {
    const mod::SodSpSaveSeedSwitch saved = mod::SodSpSaveSeed();
    const uint32_t state = mod::SodSpRandState();
    mod::SodSpRandState() = 5;
    mod::SodSpBeginSave();  // unset: the rand goes on
    CHECK_EQ(int(mod::SodSpRandState()), 5);
    mod::SodSpSaveSeed() = {true, 0x1229ab};
    mod::SodSpBeginSave();
    CHECK_EQ(int(mod::SodSpRandState()), 0x1229ab);
    mod::SodSpSaveSeed() = saved;
    mod::SodSpRandState() = state;
}
