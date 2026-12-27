// Block A7: HD's RMG / replay fixes and HD.SoD's always-on logic hooks (h3/mod/options.h, h3/mod/hd_sod.h). The
// behaviour is diff-tested on the HD stand (Diff_E2E_* with H3_HD_OPTIONS, H3_HD_REPLAY_BIAS); here the helpers.
#include <cstdint>
#include <cstring>

#include "h3/adv/ownership.h"
#include "h3/map/newmap.h"
#include "h3/mod/hd_sod.h"
#include "h3/mod/options.h"
#include "h3/rmg/generator.h"
#include "test.h"

namespace mod = h3::mod;

namespace {
// The options for one block of checks; the previous ones back at the end.
struct HdState {
    mod::Options saved = mod::Current();
    HdState() { mod::Current() = mod::Options(); }
    ~HdState() { mod::Current() = saved; }
};
}  // namespace

TEST(Hd_A7_Defaults_Original) {
    HdState s;
    CHECK(!mod::RmgCatchUnknownErrors());
    CHECK(!mod::SodReplay());
    for (int p : {0, 7, 8, 0x7f, 0x80, 0xff}) {
        CHECK(!mod::ReplaySkips(uint8_t(p), true));
        CHECK(!mod::ReplaySkips(uint8_t(p), false));
    }
    for (int level : {-1, 0, 1, 2, 3}) CHECK(!mod::TownPortalConfirm(level));
    CHECK(mod::HeroBoatOrDummy(nullptr, true) == nullptr);
}

TEST(Hd_A7_Replay_Skips) {
    {
        HdState s;
        mod::Current().hd.fixReplayAi7Days = true;  // the original body's LoHook: the three hero classes only
        CHECK(!mod::ReplaySkips(7, true));
        CHECK(mod::ReplaySkips(8, true));
        CHECK(mod::ReplaySkips(0xff, true));  // signed -1
        CHECK(mod::ReplaySkips(0x80, true));
        CHECK(!mod::ReplaySkips(8, false));   // another class: replayed (setPlayer refuses it in ours)
    }
    {
        HdState s;
        mod::Current().hd.sodReplay = true;  // HD.SoD's replacement: every class, unsigned byte
        mod::Current().hd.fixReplayAi7Days = true;
        CHECK(!mod::ReplaySkips(0, false));
        CHECK(!mod::ReplaySkips(7, true));
        CHECK(mod::ReplaySkips(8, false));
        CHECK(mod::ReplaySkips(0xff, false));
        CHECK(mod::SodReplay());
    }
}

TEST(Hd_A7_TownPortal_And_Rmg) {
    HdState s;
    mod::Current().hd.sodTownPortalConfirm = true;
    CHECK(mod::TownPortalConfirm(0));
    CHECK(mod::TownPortalConfirm(1));
    CHECK(mod::TownPortalConfirm(-5));  // a hacked level below 0 is below 2 as well (signed)
    CHECK(!mod::TownPortalConfirm(2));
    CHECK(!mod::TownPortalConfirm(3));
    mod::Current().hd.fixRmgAnyUnknownErrors = true;
    CHECK(mod::RmgCatchUnknownErrors());
}

TEST(Hd_A7_HeroBoatDummy) {
    HdState s;
    h3::map::Boat real;
    CHECK(mod::HeroBoatOrDummy(&real, true) == &real);
    mod::Current().hd.sodHeroBoatDummy = true;
    CHECK(mod::HeroBoatOrDummy(&real, true) == &real);
    CHECK(mod::HeroBoatOrDummy(nullptr, false) == nullptr);  // only getHeroBoat(hero, occupied = 1)
    h3::map::Boat* d = mod::HeroBoatOrDummy(nullptr, true);
    CHECK(d != nullptr);
    CHECK_EQ(int(d->unknown24), 1);
    CHECK_EQ(int(d->active), 0);
    CHECK_EQ(d->hero, 0);
    d->active = 1;  // kept: one dummy for the process
    CHECK(mod::HeroBoatOrDummy(nullptr, true) == d);
    CHECK_EQ(int(d->active), 1);
    d->active = 0;
}

// Block A7b: HD.SoD's restoreCell / obscureCell guards and newMap(path)'s second clear (load_game.cpp's setupShipyards
// hook and the generator's town names are diff-tested: Diff_LoadGame_Errors, the newMap stand on the HD stand).
TEST(Hd_A7b_CellGuards) {
    HdState s;
    h3::map::MapBody body;
    CHECK(h3::map::InitMapBody(body, 36, 1));
    CHECK(!mod::HdCellOutside(36, 0, 0, body));  // off: never
    mod::Current().hd.sodCellGuards = true;
    CHECK(!mod::HdCellOutside(0, 0, 0, body));
    CHECK(!mod::HdCellOutside(35, 35, 1, body));
    for (int32_t v : {-1, 36, 511, -512}) {
        CHECK(mod::HdCellOutside(v, 0, 0, body));
        CHECK(mod::HdCellOutside(0, v, 0, body));
    }
    CHECK(mod::HdCellOutside(0, 0, 2, body));
    CHECK(mod::HdCellOutside(0, 0, -1, body));
    body.underground = 0;
    CHECK(mod::HdCellOutside(0, 0, 1, body));
    body.underground = 0x80;  // read as a signed char: -128, no level passes
    CHECK(mod::HdCellOutside(0, 0, 0, body));
    // A boat's restoreCell at a saved location past the edge: nothing done with the guard, the cell it indexes
    // written without.
    body.underground = 1;
    for (const bool guard : {false, true}) {
        mod::Current().hd.sodCellGuards = guard;
        h3::map::MapBody b2;
        CHECK(h3::map::InitMapBody(b2, 36, 1));
        h3::map::Boat boat;
        boat.obscuring = 1;
        boat.px = 36;  // x 36, y 0: the cell array's (0, 1)
        boat.py = 0;
        boat.pz = 0;
        boat.cellObjectType = 5;
        CHECK(h3::map::RestoreCell(boat, b2));
        CHECK_EQ(int(boat.obscuring), guard ? 1 : 0);
        CHECK_EQ(b2.cells[36].objectType, guard ? 0 : 5);
    }
}

// The adventure code's hero restoreCell (adv/ownership.cpp, hero::deallocate's inlined copy): a visible hero whose
// packed location is past the cell array is refused without the guard (the original writes outside the cells) and
// left as it is with it.
TEST(Hd_A7b_HeroRestoreGuard) {
    HdState s;
    for (const bool guard : {false, true}) {
        mod::Current().hd.sodCellGuards = guard;
        h3::map::NewMapGame g;
        CHECK(h3::map::InitMapBody(g.map.map.body, 36, 0));
        h3::game::HeroState h;
        h.isVisible = 1;
        h.mixedPosition = 35u | 40u << 16;  // x 35, y 40: past the last row
        CHECK_EQ(h3::adv::RestoreHeroCell(g, h), guard);
        CHECK_EQ(int(h.isVisible), 1);
    }
}

TEST(Hd_A7b_NewMapClearRecords) {
    HdState s;
    h3::map::NewMapGame g;
    g.shroudRecords.resize(3);
    g.showHeroRecords.resize(2);
    g.playRecords.push_back(h3::map::PlayRecord{});
    g.playRecords.before = 5;
    h3::map::ClearNewMapRecords(g);
    CHECK(g.shroudRecords.empty());
    CHECK(g.showHeroRecords.empty());
    CHECK(g.playRecords.empty());
    CHECK_EQ(g.playRecords.before, size_t(0));
}

TEST(Hd_A7b_RmgTownChoiceName) {
    HdState s;
    namespace rmg = h3::rmg;
    CHECK(std::strcmp(rmg::TownChoiceName(0, 5), "castle") == 0);  // the original: by the player
    CHECK(std::strcmp(rmg::TownChoiceName(3, 0x7fffffff), "inferno") == 0);
    mod::Current().sodsp.loaded = true;
    CHECK(std::strcmp(rmg::TownChoiceName(0, 5), "dungeon") == 0);
    CHECK(std::strcmp(rmg::TownChoiceName(7, 8), "conflux") == 0);
    CHECK(std::strcmp(rmg::TownChoiceName(2, 0x102), "tower") == 0);  // the low byte only
    for (int32_t c : {9, 0x7f, 0xff, 0x80, -2}) {
        bool refused = false;
        try {
            rmg::TownChoiceName(0, c);
        } catch (const rmg::NotReproduced&) {
            refused = true;
        }
        CHECK(refused);
    }
}
