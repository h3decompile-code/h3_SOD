// Block B3 part 1: the adventure screen's SoD_SP and HD options.
#include "h3/adv/sodsp_adv_input.h"
#include "h3/adv/hd_map_repair.h"
#include "h3/mod/number_text.h"
#include "h3/mod/options.h"
#include "test.h"

using namespace h3;

TEST(SodSpNumbers_Text) {
    // FUN_100376c0: commas from the right, a minus kept apart.
    CHECK(mod::SodSpCommas(1000) == "1,000");
    CHECK(mod::SodSpCommas(999999) == "999,999");
    CHECK(mod::SodSpCommas(1234567) == "1,234,567");
    CHECK(mod::SodSpCommas(INT32_MAX) == "2,147,483,647");
    CHECK(mod::SodSpCommas(-1000) == "-1,000");
    CHECK(mod::SodSpCommas(-123456) == "-123,456");
    CHECK(mod::SodSpCommas(-999) == "-999");
    // The handler 0x1000ae20's four ranges at their ends.
    CHECK(mod::SodSpBarNumber(1000) == "1,000");
    CHECK(mod::SodSpBarNumber(999999) == "999,999");
    CHECK(mod::SodSpBarNumber(1000000) == "1,000{k}");
    CHECK(mod::SodSpBarNumber(99999999) == "99,999{k}");
    CHECK(mod::SodSpBarNumber(100000000) == "100{M}");
    CHECK(mod::SodSpBarNumber(999999999) == "999{M}");
    CHECK(mod::SodSpBarNumber(1000000000) == "1,000{M}");
    CHECK(mod::SodSpBarNumber(INT32_MAX) == "2,147{M}");
}

TEST(SodSpNumbers_SinglePlayerOnly) {
    const mod::Options saved = mod::Current();
    const bool multiplayer = mod::Multiplayer();
    mod::Multiplayer() = false;
    mod::Current() = {};
    CHECK(!mod::SodSpNumbers());
    mod::Current().sodsp.resourcesFormat = true;
    CHECK(!mod::SodSpNumbers());  // the pack is not loaded
    mod::Current().sodsp.loaded = true;
    CHECK(mod::SodSpNumbers());
    mod::Multiplayer() = true;
    CHECK(!mod::SodSpNumbers());
    mod::Current() = saved;
    mod::Multiplayer() = multiplayer;
}

// SoD_SP's quick saves (0x10006250): the date in the name, a number per day, the player's prefix with its own numbers.
TEST(SodSpQuickSaves_Names) {
    adv::SodSpQuickSaves s;
    CHECK(s.Next("Quick", 1, 1, 1) == "Quick_1_1_1_000");
    CHECK(s.Next("Quick", 1, 1, 1) == "Quick_1_1_1_001");
    CHECK(s.Next("Quick", 1, 1, 2) == "Quick_1_1_2_000");
    CHECK(s.Next("Quick", 2, 1, 1) == "Quick_2_1_1_000");
    s.SetPrefix("mine");
    CHECK(s.Next("Quick", 1, 1, 1) == "mine_1_1_1_000");
    s.SetPrefix("mine");
    CHECK(s.Next("Quick", 1, 1, 1) == "mine_1_1_1_001");
    s.SetPrefix("other");
    CHECK(s.Next("Quick", 1, 1, 1) == "other_1_1_1_000");
    s.SetPrefix("");
    CHECK(s.Next("Quick", 1, 1, 1) == "Quick_1_1_1_002");  // the default's numbers are kept
    // the last day with a number of its own: 1999 = 71 months of 28 days + 11
    CHECK(s.Next("Quick", 72, 2, 5) == "Quick_72_2_5_000");
    CHECK(s.Next("Quick", 72, 2, 6).empty());
    CHECK(s.Next("Quick", 200, 1, 1).empty());
}

TEST(SodSpQuickSaves_Characters) {
    std::string name = "a\"b*c.d/e<f>g?h\\i|j";
    CHECK(adv::SodSpQuickSaves::Strip(name));
    CHECK(name == "abcdefghij");
    CHECK(!adv::SodSpQuickSaves::Strip(name));
    std::string russian = "\xcc\xee\xb8 1";
    CHECK(!adv::SodSpQuickSaves::Strip(russian));
}

// When HD repairs the map (HD_SOD 0x01004930, 0x01004890): the adventure window's first drawing after another window,
// in the player's own turn; after the replay, which repairs itself, not once more.
TEST(HdAdventure_MapRepairTimes) {
    constexpr bool kAdventure = true, kOtherWindow = false, kOwnTurn = true, kOthersTurn = false;
    h3::adv::HdMapRepairLatch latch;
    CHECK(!latch.BeforeDraw(kAdventure, kOthersTurn));
    CHECK(latch.BeforeDraw(kAdventure, kOwnTurn));
    CHECK(!latch.BeforeDraw(kAdventure, kOwnTurn));
    CHECK(!latch.BeforeDraw(kOtherWindow, kOwnTurn));
    CHECK(latch.BeforeDraw(kAdventure, kOwnTurn));
    CHECK(!latch.BeforeDraw(kOtherWindow, kOwnTurn));
    latch.Repaired();
    CHECK(!latch.BeforeDraw(kAdventure, kOwnTurn));
}
