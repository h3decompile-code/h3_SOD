// HD Mod's own windows over the hero's screen and the town as whole pictures (hd_picture.h), which had only their widgets
// compared (HdWin_Popups in hd_diff_hero_windows.cpp, HdTown_BuyAll in hd_diff_town_panel.cpp):
//   HdPicture_Backpack_*        the whole backpack (HD_SOD 0x01034120) with and without its shadow: empty to full, scrolls,
//                               the name under the pointer, a cell taken, a right click.
//   HdPicture_SlotArtifacts_*   the backpack's artifacts that fit a worn slot (0x01010ea0), at every place of the screen, past
//                               its edges too.
//   HdPicture_BuyAll_*          the creatures of all the town's dwellings bought at once (0x0100e1c0): the sliders, the
//                               buttons, the creatures' animation, the amounts' fields.
//   HdPicture_SaveName_SodSp    SoD_SP's window of the quick saves' name (Ctrl + F9; SoD_SP 0x10008920).
#include <windows.h>
#undef DialogBox

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/hd_picture.h"
#include "difftest/screen_stand.h"
#include "difftest/ui_stand.h"
#include "h3/core/random.h"
#include "h3/game/hero_state.h"
#include "h3/ui/layout.h"
#include "h3/ui/screens/hd_backpack.h"
#include "h3/ui/screens/hd_buy_all_window.h"
#include "h3/ui/screens/sodsp_save_name.h"
#include "test.h"

namespace {
namespace sc = h3::ui::screens;
using h3::game::HeroArtifact;
using h3::game::HeroState;

uint8_t* HdSod() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")); }
uint32_t U(const void* p) { return uint32_t(uintptr_t(p)); }
void Put(uint8_t* at, uint32_t v) { std::memcpy(at, &v, 4); }

struct Popups {
    scrstand::Screens& s;
    std::mt19937& r;
    int Between(int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }
    void Local() {
        const int local = int(r() % 8);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        s.game.players[size_t(local)].human = 1;
        s.SetPlayers(local, local, local);
    }
    void Begin() {
        s.SyncGame();
        s.Reset(uint32_t(r()));
        s.world.refused = false;
        h3::ui::Message lost;  // the dialog's loop throws the first message away
        lost.id = h3::ui::kMsgMouseMove;
        s.Post(lost);
        s.escapeWhenDone = true;
    }
    // x, y: on the surface; the stand counts from the centred 800x600.
    void At(int id, int x, int y) {
        h3::ui::Message m;
        m.id = id;
        m.mouseX = m.codeX = x - uistand::CanvasX(), m.mouseY = m.codeY = y - uistand::CanvasY();
        s.Post(m);
    }
    void Click(int x, int y) {
        At(h3::ui::kMsgMouseMove, x, y), At(h3::ui::kMsgLeftDown, x, y), At(h3::ui::kMsgLeftUp, x, y);
    }
    // HD's windows over the backpack know no key: a click on their edge closes them (what is left of the script is dropped).
    void CloseByClicks(int x, int y) {
        for (int k = 0; k < 6; ++k) Click(x + 4, y + 4);
    }
    // A hero with `count` artifacts in the backpack, some of them scrolls, and a few worn.
    HeroState& Hero(int id, int count) {
        HeroState& h = s.game.heroes[size_t(id)];
        h = HeroState();
        h.id = id;
        h.owner = int8_t(s.world.localPlayer);
        const auto any = [&] {
            HeroArtifact a;
            a.id = Between(7, 128), a.extra = -1;
            if (r() % 5 == 0) a.id = 1, a.extra = Between(0, 69);
            return a;
        };
        const h3::game::HeroWorld hw = s.world.HeroWorld();
        for (int k = Between(0, 6); k > 0; --k) h3::game::EquipArtifact(h, any(), -1, s.port.heroTables, hw);
        for (int k = 0; k < count; ++k) h.backpack[k] = any();
        h.backpackCount = decltype(h.backpackCount)(count);
        return h;
    }
};

struct Tally {
    int bad = 0, cases = 0;
    void Take(scrstand::Screens& s, const std::string& what, std::string d = std::string()) {
        ++cases;
        if (d.empty()) d = s.Refused() ? "a text ours does not draw" : s.Compare();
        if (d.empty()) d = s.CompareHeroes();
        if (!d.empty() && ++bad) test::Fail(__FILE__, __LINE__, "case " + std::to_string(cases - 1) + ", " + what + ": " + d);
    }
};

void Backpack(const char* name, hdpicture::Mods mods) {
    constexpr uint32_t kBackpackRva = 0x34120;
    hdpicture::Stage stage(name, mods);
    if (!stage.Problem().empty()) SKIP(stage.Problem());
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    std::mt19937 r(0x34120);
    Popups p{s, r};
    Tally t;
    int taken = 0;
    const int n = test::Cases(120);
    for (int it = 0; it < n && t.bad < 4; ++it) {
        static const int kCounts[] = {0, 1, 7, 9, 20, 63, 64};
        p.Local();
        const int id = p.Between(0, h3::game::kHeroCount - 1), count = kCounts[it % 7];
        HeroState& h = p.Hero(id, count);
        p.Begin();
        using W = sc::HdBackpackWindow;
        const int x = p.Between(0, uistand::g_surface.w - W::kBoxW - 1), y = p.Between(0, uistand::g_surface.h - W::kBoxH - 1);
        const bool shadow = it % 3 != 0;
        const auto cell = [&](int* at) { at[0] = x + 0x14 + p.Between(0, 7) * 0x2e + p.Between(0, 0x2b), at[1] = y + 0x33 + p.Between(0, 7) * 0x2e + p.Between(0, 0x2b); };
        int at[2];
        for (int k = p.Between(0, 10); k > 0; --k) cell(at), p.At(h3::ui::kMsgMouseMove, at[0], at[1]);
        const int end = int(r() % 4);
        cell(at);
        if (end < 2) p.Click(at[0], at[1]);
        if (end == 2) p.At(h3::ui::kMsgRightDown, at[0], at[1]);
        p.CloseByClicks(x, y);
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        const int theirs = reinterpret_cast<int(__stdcall*)(int, int, void*, int, int)>(HdSod() + kBackpackRva)(x, y, s.RefHero(id), 1, shadow);
        uistand::g_clock = clock0;
        const int ours = sc::RunHdBackpack(s.world, h, x, y, shadow);
        taken += ours >= 0;
        t.Take(s, std::to_string(count) + " artifacts, the end " + std::to_string(end),
               (theirs >= 0) != (ours >= 0) ? "returns " + std::to_string(theirs) + " / " + std::to_string(ours) : std::string());
    }
    std::printf("  %d backpacks, %d cells taken, %d differ\n", t.cases, taken, t.bad);
    stage.Print();
    CHECK(stage.Compared() > t.cases && taken > 0);
    CHECK_EQ(t.bad, 0);
}

void SlotArtifacts(const char* name, hdpicture::Mods mods) {
    constexpr uint32_t kSlotRva = 0x10ea0;
    hdpicture::Stage stage(name, mods);
    if (!stage.Problem().empty()) SKIP(stage.Problem());
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    std::mt19937 r(0x10ea0);
    Popups p{s, r};
    Tally t;
    int opened = 0, none = 0;
    const int n = test::Cases(160);
    for (int it = 0; it < n && t.bad < 4; ++it) {
        p.Local();
        const int id = p.Between(0, h3::game::kHeroCount - 1);
        HeroState& h = p.Hero(id, p.Between(1, 64));
        const int slot = p.Between(0, 18), x = p.Between(-20, uistand::g_surface.w + 20), y = p.Between(-20, uistand::g_surface.h + 20);
        p.Begin();
        const std::vector<int8_t> cells = sc::HdSlotArtifacts::Fitting(s.world, h, slot);
        ++(cells.empty() ? none : opened);
        if (!cells.empty()) {
            int box[4];
            {
                sc::HdSlotArtifacts probe(s.world, h, slot, cells, x, y);
                box[0] = probe.boxX, box[1] = probe.boxY, box[2] = probe.boxW, box[3] = probe.boxH;
            }
            const auto inside = [&](int msg) { p.At(msg, box[0] + p.Between(0, box[2] - 1), box[1] + p.Between(0, box[3] - 1)); };
            for (int k = p.Between(0, 4); k > 0; --k) inside(h3::ui::kMsgMouseMove);
            const int end = int(r() % 4);
            if (end < 2) p.Click(box[0] + 0x14 + p.Between(0, 0x2b), box[1] + 0x14 + p.Between(0, 0x2b));
            if (end == 2) p.At(h3::ui::kMsgRightDown, box[0] + 0x14 + p.Between(0, 0x2b), box[1] + 0x14 + p.Between(0, 0x2b));
            p.CloseByClicks(box[0], box[1]);
        }
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        reinterpret_cast<void(__stdcall*)(int, int, void*, int)>(HdSod() + kSlotRva)(x, y, s.RefHero(id), slot);
        uistand::g_clock = clock0;
        sc::RunHdSlotArtifacts(s.world, h, slot, x, y);
        t.Take(s, "slot " + std::to_string(slot) + ", " + std::to_string(cells.size()) + " artifacts");
    }
    std::printf("  %d windows, %d slots nothing fits, %d differ\n", opened, none, t.bad);
    stage.Print();
    CHECK(stage.Compared() > opened && opened > 0);
    CHECK_EQ(t.bad, 0);
}

void BuyAll(const char* name, hdpicture::Mods mods) {
    namespace buy = h3::town::hdbuy;
    constexpr uint32_t kBuyAllRva = 0xe1c0;
    constexpr ref::Addr kSrand{0x61841f, 0};
    // The image's town manager: the town, the garrison's strip with its army, the dwellings shown.
    constexpr uint32_t kTown = 0x38, kGarrisonStrip = 0x11c, kDwellings = 0x1cc, kStripArmy = 0x6c, kTownArmy = 0xe0;
    hdpicture::Stage stage(name, mods);
    if (!stage.Problem().empty()) SKIP(stage.Problem());
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    std::mt19937 r(0xe1c0);
    Popups p{s, r};
    Tally t;
    h3::Random rng;  // the creatures' animations
    s.st.ui.rng = &rng;
    int bought = 0;
    const int n = test::Cases(120);
    for (int it = 0; it < n && t.bad < 4; ++it) {
        p.Local();
        const int local = s.world.localPlayer;
        s.game.towns.assign(1, h3::game::TownState());
        s.game.playerTowns = {};
        h3::game::TownState& town = s.game.towns[0];
        town.type = uint8_t(it % 9), town.owner = int8_t(local);
        buy::Buyer buyer;
        for (int level = 0; level < buy::kLevels; ++level) {
            const bool upgraded = r() % 2 != 0;
            buyer.dwelling[size_t(level)] = uint8_t(upgraded ? level + buy::kLevels : level);
            if (it % 5 == 0 || r() % 3)
                for (int b : {level, upgraded ? level + buy::kLevels : level}) {
                    town.built |= h3::game::BuildingBit(buy::Buyer::kFirstDwelling + b);
                    town.builtIncluded |= h3::game::BuildingBit(buy::Buyer::kFirstDwelling + b);
                }
            const int16_t stock = int16_t(r() % 4 == 0 ? 0 : p.Between(1, 60));
            town.recruits[level] = town.recruits[level + buy::kLevels] = stock;
        }
        for (int k = 0; k < 7; ++k)
            if (r() % 4 == 0) town.garrisonTypes[k] = p.Between(0, 111), town.garrisonCounts[k] = p.Between(1, 99);
        const bool rich = r() % 2 != 0;
        for (int k = 0; k < 7; ++k)
            s.game.players[size_t(local)].resources[size_t(k)] = int32_t(k == 6 ? r() % (rich ? 200000 : 9000) : r() % (rich ? 300 : 20));
        p.Begin();
        buyer.town = &town;
        buyer.creatures = &s.port.db.creatures;
        buyer.resources = s.game.players[size_t(local)].resources.data();
        buyer.army = h3::town::ArmyRef{town.garrisonTypes, town.garrisonCounts};
        std::vector<int> list;
        if (!buyer.Valid() || !buy::BuyAllOrder(buyer).Resources(list)) continue;  // HD reads the text pointers as costs there
        struct Place {
            int x, y, w, h, id;
        };
        std::vector<Place> places;
        {
            const h3::ui::ScreenLayout& l = h3::ui::Layout();
            sc::HdBuyAllWindow probe(s.world, buyer);
            for (const h3::ui::Widget* w : probe.widgets)
                if (w->width > 0 && w->height > 0) places.push_back({probe.x + l.centerX + w->x, probe.y + l.centerY + w->y, w->width, w->height, w->id});
        }
        const auto over = [&](int* at) {
            const Place& w = places[r() % places.size()];
            at[0] = w.x + p.Between(0, w.w - 1), at[1] = w.y + p.Between(0, w.h - 1);
        };
        int at[2];
        for (int k = p.Between(2, 14); k > 0; --k) {
            over(at);
            if (r() % 3) p.Click(at[0], at[1]);
            else p.At(h3::ui::kMsgMouseMove, at[0], at[1]);
        }
        if (r() % 3 == 0)
            for (const Place& w : places)
                if (w.id == sc::HdBuyAllWindow::kBuy) p.Click(w.x + w.w / 2, w.y + w.h / 2);
        for (int k = 0; k < 6; ++k)  // no key closes this one either
            for (const Place& w : places)
                if (w.id == sc::HdBuyAllWindow::kCancel) p.Click(w.x + w.w / 2, w.y + w.h / 2);
        std::vector<uint8_t> manager(0x200), strip(0x100);
        Put(&manager[kTown], U(s.RefTown(0)));
        Put(&manager[kGarrisonStrip], U(strip.data()));
        Put(&strip[kStripArmy], U(s.RefTown(0) + kTownArmy));
        std::copy(buyer.dwelling.begin(), buyer.dwelling.end(), &manager[kDwellings]);
        const uint32_t clock0 = uint32_t(r()), seed = uint32_t(r());
        uistand::g_clock = clock0;
        uistand::At<uint32_t>(uistand::g::kTimers) = clock0;
        ref::CallCdecl<void>(kSrand, seed);
        reinterpret_cast<void(__stdcall*)(void*)>(HdSod() + kBuyAllRva)(manager.data());
        uistand::g_clock = clock0;
        s.st.ui.timers[0] = clock0;
        rng.Seed(seed);
        const std::array<int32_t, 7> before = [&] { std::array<int32_t, 7> v; std::copy_n(buyer.resources, 7, v.begin()); return v; }();
        sc::RunHdBuyAll(s.world, buyer);
        bought += !std::equal(before.begin(), before.end(), buyer.resources);
        t.Take(s, "town type " + std::to_string(int(town.type)));
    }
    s.st.ui.rng = nullptr;
    std::printf("  %d windows, %d purchases, %d differ\n", t.cases, bought, t.bad);
    stage.Print();
    CHECK(stage.Compared() > t.cases && bought > 0);
    CHECK_EQ(t.bad, 0);
}
}  // namespace

// SoD_SP's window of the quick saves' name: letters, the characters a file name cannot have, backspace, the arrows.
void SaveName(const char* name) {
    constexpr uint32_t kSaveNameRva = 0x8920, kPrefixRva = 0x67ac8;
    hdpicture::Stage stage(name, hdpicture::Mods::kHdSodSp);
    if (!stage.Problem().empty()) SKIP(stage.Problem());
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    uint8_t* const sodsp = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
    if (!sodsp) SKIP("SoD_SP.dll is not loaded");
    char* const theirs = reinterpret_cast<char*>(sodsp + kPrefixRva);
    std::mt19937 r(0x8920);
    Popups p{s, r};
    Tally t;
    int taken = 0;
    const int n = test::Cases(120);
    for (int it = 0; it < n && t.bad < 4; ++it) {
        static const char* const kPrefixes[] = {"", "a", "Quick save", "0123456789012345678901234567890"};
        std::string mine = kPrefixes[it % 4];
        std::strcpy(theirs, mine.c_str());
        p.Local();
        p.Begin();
        for (int k = p.Between(0, 12); k > 0; --k) {
            // a b 1 8 (* with Shift) space / \ . and backspace, the arrows
            static const int kScans[] = {0x1e, 0x30, 0x02, 0x09, 0x39, 0x35, 0x2b, 0x34, 0x0e, 0x4b, 0x4d};
            constexpr int kShift = 1;
            h3::ui::Message m;
            m.id = h3::ui::kMsgKeyDown;
            m.codeX = kScans[r() % (sizeof kScans / sizeof *kScans)];
            m.qualifier = r() % 3 ? 0 : kShift;
            s.Post(m);
        }
        const int x0 = (uistand::g_surface.w - 400) / 2, y0 = (uistand::g_surface.h - 200) / 2;
        const int end = int(r() % 4);
        if (end == 0) p.Click(x0 + 0x19 + 20, y0 + 200 - 0x32 + 10);
        if (end == 1) p.Click(x0 + 400 - 0x59 + 20, y0 + 200 - 0x32 + 10);
        if (end == 2) p.Click(x0 + p.Between(0x27, 0x160), y0 + 0x70);
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        reinterpret_cast<void(__cdecl*)()>(sodsp + kSaveNameRva)();
        uistand::g_clock = clock0;
        const bool ours = sc::SodSpSaveNameWindow(s.world, mine).Run(mine, 0, 0);
        taken += ours;
        // Every window of SoD_SP pauses the video while it is open.
        s.refCalls.erase(std::remove_if(s.refCalls.begin(), s.refCalls.end(),
                                        [](const std::string& call) { return call == "videoPause" || call == "videoResume"; }),
                         s.refCalls.end());
        t.Take(s, "the end " + std::to_string(end), mine != theirs ? "'" + std::string(theirs) + "' / '" + mine + "'" : std::string());
    }
    *theirs = 0;
    std::printf("  %d windows, %d names taken, %d differ\n", t.cases, taken, t.bad);
    stage.Print();
    CHECK(stage.Compared() > t.cases && taken > 0);
    CHECK_EQ(t.bad, 0);
}

TEST(HdPicture_SaveName_SodSp) { SaveName("SaveName_SodSp"); }
TEST(HdPicture_Backpack_Hd) { Backpack("Backpack_Hd", hdpicture::Mods::kHd); }
TEST(HdPicture_Backpack_SodSp) { Backpack("Backpack_SodSp", hdpicture::Mods::kHdSodSp); }
TEST(HdPicture_SlotArtifacts_Hd) { SlotArtifacts("SlotArtifacts_Hd", hdpicture::Mods::kHd); }
TEST(HdPicture_SlotArtifacts_SodSp) { SlotArtifacts("SlotArtifacts_SodSp", hdpicture::Mods::kHdSodSp); }
TEST(HdPicture_BuyAll_Hd) { BuyAll("BuyAll_Hd", hdpicture::Mods::kHd); }
TEST(HdPicture_BuyAll_SodSp) { BuyAll("BuyAll_SodSp", hdpicture::Mods::kHdSodSp); }
