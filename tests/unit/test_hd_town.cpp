// Block C2: recruiting from HD's creature panel (h3/town/hd_buy_all.h) and its click rectangles. Compared with HD's own
// functions on the stand (HdTown_RecruitMax, HdTown_Panel, HdTown_BuyAll); here fixed cases on every platform.
#include <array>
#include <cstdint>
#include <vector>

#include "h3/game/town_data.h"
#include "h3/town/hd_buy_all.h"
#include "h3/ui/hd_click_rects.h"
#include "test.h"

namespace buy = h3::town::hdbuy;

namespace {
struct Case {
    h3::game::TownState town;
    std::vector<h3::game::CreatureInfo> creatures = std::vector<h3::game::CreatureInfo>(size_t(h3::game::kCreatureCount));
    std::array<int32_t, 7> resources{};
    std::array<int32_t, 7> types, counts{};
    buy::Buyer b;
    Case() {
        types.fill(-1);
        for (auto& c : creatures) c.cost[6] = 100;
        b.town = &town;
        b.creatures = &creatures;
        b.resources = resources.data();
        b.army.types = types.data();
        b.army.counts = counts.data();
        for (int i = 0; i < buy::kLevels; ++i) b.dwelling[size_t(i)] = uint8_t(i);
    }
    void Dwelling(int level, int16_t stock) {
        town.builtIncluded |= h3::game::BuildingBit(buy::Buyer::kFirstDwelling + level);
        town.recruits[level] = stock;
    }
};
}  // namespace

TEST(Hd_Town_RecruitMax) {
    Case c;
    CHECK(c.b.Valid());
    CHECK_EQ(buy::RecruitMax(c.b, 0, true), int32_t(buy::kNoDwelling));
    c.Dwelling(0, 0);
    CHECK_EQ(buy::RecruitMax(c.b, 0, true), int32_t(buy::kNoStock));
    c.town.recruits[0] = 10;
    CHECK_EQ(buy::RecruitMax(c.b, 0, true), int32_t(buy::kTooDear));
    c.resources[6] = 750;
    CHECK_EQ(buy::RecruitMax(c.b, 0, true), 7);
    CHECK_EQ(c.resources[6], 50);
    CHECK_EQ(int(c.town.recruits[0]), 3);
    CHECK_EQ(c.counts[0], 7);
    CHECK_EQ(c.types[0], h3::game::kTownCreatures[c.town.type][0]);
    c.resources[6] = 1000;
    c.types.fill(140);
    CHECK_EQ(buy::RecruitMax(c.b, 0, true), int32_t(buy::kNoSlot));
    CHECK_EQ(c.resources[6], 1000);
}

TEST(Hd_Town_BuyAllOrder) {
    Case c;
    c.Dwelling(0, 10), c.Dwelling(6, 4);
    c.resources[6] = 900;
    buy::BuyAllOrder o(c.b);  // the last level first
    CHECK_EQ(o.amount[6], 4);
    CHECK_EQ(o.amount[0], 5);
    CHECK_EQ(o.left[6], 0);
    o.SetAmount(6, 1);
    CHECK_EQ(o.Max(0), 8);
    o.SetAmount(0, 100);
    CHECK_EQ(o.amount[0], 8);
    o.Pay(c.b);
    CHECK_EQ(c.resources[6], 0);
    CHECK_EQ(int(c.town.recruits[0]), 2);
    CHECK_EQ(int(c.town.recruits[6]), 3);
}

TEST(Hd_Town_ClickRects) {
    h3::ui::HdClickRects r;
    CHECK_EQ(r.Find(0, 0), -1);
    r.Add(14, 458, 48, 34);
    r.Add(69, 458, 48, 34);
    CHECK_EQ(r.Find(14, 458), 0);
    CHECK_EQ(r.Find(62, 492), 0);  // the right and the lower edge count in
    CHECK_EQ(r.Find(63, 458), -1);
    CHECK_EQ(r.Find(69, 470), 1);
    r.Clear();
    CHECK_EQ(r.Find(14, 458), -1);
}
