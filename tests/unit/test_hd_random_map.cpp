// The random map setup of HD Mod (h3/ui/menu/hd_random_map.h, h3/rmg/hd_setup.h) without the mod: what its functions
// promise. The comparison with HD's own code: HdRandomMap_* (tests/difftest/hd_diff_random_map.cpp).
#include <array>
#include <ctime>
#include <string>
#include <vector>

#include "h3/core/random.h"
#include "h3/res/text.h"
#include "h3/rmg/hd_setup.h"
#include "h3/ui/menu/hd_random_map.h"
#include "test.h"

using namespace h3::ui::menu;

namespace {
h3::res::TextTable Table(const std::string& text) {
    h3::res::TextTable t;
    t.Parse(reinterpret_cast<const uint8_t*>(text.data()), text.size());
    return t;
}
std::tm Date() {
    std::tm utc{};
    utc.tm_year = 2026 - 1900, utc.tm_mon = 11, utc.tm_mday = 5, utc.tm_hour = 7, utc.tm_min = 3;
    return utc;
}
const HdLocalDate kSameDate = [](std::array<int, 5>&) {};
}  // namespace

TEST(HdRandomMap_ReadsATemplatesLimits) {
    // Three heading rows, then the zones: the template's limits stand in its first zone's row, x marks a player's zone.
    const h3::res::TextTable t = Table("a\r\nb\r\nc\r\nName\t4\t18\t\tx\r\n\t\t\t\tx\r\n\t\t\t\t\r\nOther\t9\t32\t\tx\r\n");
    const HdTemplateInfo land = ReadHdTemplate(t, false);
    CHECK_EQ(land.players, 2);
    CHECK_EQ(land.minSize, 4);
    CHECK_EQ(land.maxSize, 32);
    CHECK_EQ(ReadHdTemplate(t, true).minSize, 8);
    CHECK(HdTemplateLine("Name", {8, 4, 16}) == "Name {{{(8p; M - XL)}}}");
}

TEST(HdRandomMap_SizesBothWays) {
    for (int side : {36, 72, 108, 144})
        for (int levels : {0, 1}) {
            const HdMapSide back = HdSideOf(HdSizeOf(side, levels != 0));
            CHECK_EQ(HdSizeOf(back.side, back.underground != 0), HdSizeOf(side, levels != 0));
        }
    CHECK(HdSizeName(1) == "S");
    CHECK(HdSizeName(2) == "S+U");
}

TEST(HdRandomMap_NamesAndPaths) {
    const HdRandomMapNames names = NameHdRandomMap({"Anna", "Bo?b"}, Date(), "Jebus");
    CHECK(names.file == "Anna,Bo_b 2026.12.05 07;03 Jebus");
    CHECK(HdTitleInPath(names.title, true, "anna", kSameDate) == "Random\\Bo-b\\2026.12.05 07;03 Jebus");
    CHECK(HdTitleInPath(names.title, false, "Me", kSameDate) == " Anna,Bo-b 2026.12.05 07;03");
    CHECK(HdTitleInPath("A map: one", true, "Me", kSameDate) == "A map_ one");
}

TEST(HdRandomMap_TeamsAndRoads) {
    HdTeams teams = {5, 2, 5, 7, 0, 0, 0, 0};
    NormalizeHdTeams(teams, 4);
    CHECK((teams == HdTeams{1, 0, 1, 2, 0, 0, 0, 0}));
    h3::Random rng;
    for (int i = 0; i < 50; ++i) {
        CHECK_EQ(h3::rmg::DrawRoadType({false, false, false}, rng), h3::rmg::HdMapSetup::kNoRoads);
        CHECK_EQ(h3::rmg::DrawRoadType({false, true, false}, rng), 2);
        const int two = h3::rmg::DrawRoadType({true, false, true}, rng);
        CHECK(two == 1 || two == 3);
    }
}
