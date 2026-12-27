// Block C1: the adventure screen at HD's sizes on the HD stand (docs/hires-layout.md, re/notes/hd_mod.md "Block C1").
// Run on stand copies with <UI.HiRezCore> = 1 and <Graphics.Resolution> 800x600, 1024x768 and 1707x1067
// (Reference/HD_Stand/game_c1_<size>); the layout under test is always the stand's own size.
//   HdLayout_Variables    HD.Rez / Stretch / Center / MapView against h3::ui::ScreenLayout.
//   HdLayout_Constants    what HD wrote into the image's code (map rectangle, centre cells, scroll edges, fizzle
//                         centre, bottom view...) against the numbers ours uses.
//   HdLayout_AdvWindow    HD's handler of the adventure window's constructor (0x401510 -> HD_SOD 0x01019190) run over
//                         the 800x600 window's widgets (ours: Diff_AdvWindow holds it equal to the image's) against
//                         ours built at the size: ids, rectangles, the edit's text box.
//   HdLayout_ResourceBar  HD's builder of the resource bar (0x0103ae30, mode 2), the image's constructors trapped,
//                         against ours' widgets.
//   HdLayout_LongLists    HD's 8 heroes and 7 towns (0x01019320 over the same widgets) against ours.
//   HdLayout_Pictures     HD's composed pictures (0x0101dc20) against ours, pixel by pixel.
//   HdLayout_Leftovers    the custom campaigns' window (handler 0x01014020 and its patches), the scenario information
//                         (its patches, handler 0x01013b50), the save transfer's video and HD's radar frame (0x0100c2c0)
//                         against ours.
#include <windows.h>
#undef DialogBox

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/hd_stand.h"
#include "h3/res/lodset.h"
#include "h3/res/resources.h"
#include "h3/ui/advmap/adv_window.h"
#include "h3/mod/options.h"
#include "h3/net/save_transfer.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/menu/custom_campaign.h"
#include "h3/res/loader.h"
#include "h3/res/overlay.h"
#include "h3/ui/hd_pictures.h"
#include "h3/ui/layout.h"
#include "h3/ui/screens/adv_popup.h"
#include "h3/ui/window.h"
#include "test.h"

namespace {

using h3::ui::ScreenLayout;

constexpr uint32_t kVarGetRva = 0x4b30, kVarStoreRva = 0x1167c4;
constexpr uint32_t kAdvWindowHandlerRva = 0x19190, kBarBuilderRva = 0x3ae30;
constexpr uint32_t kStretchXRva = 0x116b2c, kStretchYRva = 0x1168a4;
constexpr uint32_t kGetWidget = 0x5ff5b0;  // heroWindow::getWidget(id), thiscall
constexpr uint32_t kAdvManager = 0x6992b8;

uint8_t* HdSod() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")); }
int32_t HdVar(const char* name) {
    uint8_t* m = HdSod();
    using Get = int32_t*(__thiscall*)(void*, const char*);
    return *reinterpret_cast<Get>(m + kVarGetRva)(*reinterpret_cast<void**>(m + kVarStoreRva), name);
}
ScreenLayout StandLayout() { return ScreenLayout::Of(HdVar("HD.Rez.X"), HdVar("HD.Rez.Y")); }

bool Same(const char* test, const std::string& what, long long hd, long long ours) {
    if (hd == ours) return true;
    std::printf("%s: %s: HD %lld, ours %lld\n", test, what.c_str(), hd, ours);
    return false;
}

// The layout of a scope, the earlier one back at its end.
class LayoutScope {
public:
    LayoutScope(int w, int h) : w_(h3::ui::Layout().w), h_(h3::ui::Layout().h) { h3::ui::SetLayout(w, h); }
    ~LayoutScope() { h3::ui::SetLayout(w_, h_); }
    LayoutScope(const LayoutScope&) = delete;
    LayoutScope& operator=(const LayoutScope&) = delete;

private:
    int w_, h_;
};

struct Widget {
    int id, x, y, w, h;
};

// Our adventure window with the game's pictures, never shown.
struct Mine {
    h3::res::LodSet lods;
    h3::res::ResourceCache cache;
    h3::res::ResourceContext ctx;
    h3::ui::Ui ui;
    h3::res::Palette16 systemPalette{}, playerPalette{};
    h3::res::Palette888 playerPalette24{};
    h3::ui::screens::ScreenWorld sw;
    h3::ui::advmap::AdvWindowWorld world;
    std::unique_ptr<h3::ui::advmap::AdvWindow> window;
    std::vector<Widget> widgets;
    int boxX = 0, boxY = 0, boxW = 0, boxH = 0;
    h3::res::FileOverlay files;
    std::unique_ptr<h3::ui::HdPictures> pictures;

    // With HD's pictures: the window as the game has it with HD on.
    bool Build(bool hdPictures = false) {
        lods.Open(test::OriginalDir() + "/Data");
        if (!lods.Lod(0).IsOpen()) return false;
        ctx.cache = &cache;
        ctx.lods = &lods;
        ctx.mode = 3;
        ui.res = &ctx;
        ui.systemPalette = &systemPalette;
        ui.playerPalette = &playerPalette;
        ui.playerPalette24 = &playerPalette24;
        if (hdPictures) {
            files.AddFolder(hd::HdDir() + "\\_HD3_Data\\Common");
            ctx.overlay = &files;
            bool& on = h3::mod::Current().hd.commonFiles;
            const bool saved = on;
            on = true;
            pictures = h3::ui::HdPictures::Make(ctx, h3::ui::Layout());
            on = saved;
            ui.hd = pictures.get();
            if (!ui.hd) return false;
        }
        sw.ui = &ui;
        world.sw = &sw;
        window = std::make_unique<h3::ui::advmap::AdvWindow>(world);
        for (const h3::ui::Widget* w : window->widgets) widgets.push_back({w->id, w->x, w->y, w->width, w->height});
        boxX = window->chatEdit->boxX, boxY = window->chatEdit->boxY;
        boxW = window->chatEdit->boxWidth, boxH = window->chatEdit->boxHeight;
        return true;
    }
};

}  // namespace

TEST(HdLayout_Variables) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (!HdVar("HD.UI.HiRezCore")) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const ScreenLayout l = StandLayout();
    const char* t = "HdLayout_Variables";
    bool ok = Same(t, "Stretch.X", HdVar("HD.Stretch.X"), l.dx);
    ok &= Same(t, "Stretch.Y", HdVar("HD.Stretch.Y"), l.dy);
    ok &= Same(t, "Center.X", HdVar("HD.Center.X"), l.centerX);
    ok &= Same(t, "Center.Y", HdVar("HD.Center.Y"), l.centerY);
    ok &= Same(t, "Battle.X", HdVar("HD.Battle.X"), l.battleX);
    ok &= Same(t, "Battle.Y", HdVar("HD.Battle.Y"), l.battleY);
    ok &= Same(t, "MapView.Width", HdVar("HD.MapView.Width"), l.viewW);
    ok &= Same(t, "MapView.Height", HdVar("HD.MapView.Height"), l.viewH);
    ok &= Same(t, "MapView.CX", HdVar("HD.MapView.CX"), l.viewCX);
    ok &= Same(t, "MapView.CY", HdVar("HD.MapView.CY"), l.viewCY);
    ok &= Same(t, "PuzzDlg.X", HdVar("HD.PuzzDlg.X"), l.PuzzleX());
    ok &= Same(t, "PuzzDlg.Y", HdVar("HD.PuzzDlg.Y"), l.PuzzleY());
    ok &= Same(t, "CampInfo.X", HdVar("HD.CampInfo.X"), l.GuildX());
    ok &= Same(t, "CampInfo.Y", HdVar("HD.CampInfo.Y"), l.GuildY());
    std::printf("HdLayout_Variables: %dx%d, view %dx%d cells, centre %d, %d\n", l.w, l.h, l.viewW, l.viewH, l.viewCX,
                l.viewCY);
    CHECK(ok);
}

TEST(HdLayout_Constants) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (!HdVar("HD.UI.HiRezCore")) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const ScreenLayout l = StandLayout();
    const int fizzleX = (l.viewW * 32 - 0xe0) / 2, fizzleY = (l.viewH * 32 - 0xe0) / 2;
    struct Row {
        uint32_t at;
        int size;
        int ours;
        const char* what;
    };
    std::vector<Row> rows = {
        {0x40a227, 4, l.dy + 0x220, "the map's update: height"},
        {0x40a22c, 4, l.dx + 0x260, "the map's update: width"},
        {0x40a100, 1, l.viewCX, "setInitialMapOrigin: the centre column"},
        {0x40a11a, 1, -l.viewCY, "setInitialMapOrigin: the centre row"},
        {0x40f40f, 1, l.viewW, "completeDraw: columns"},
        {0x40f41b, 1, l.viewH, "completeDraw: rows"},
        {0x40f2bb, 4, l.dx + 0x22c, "completeDraw: the right gems"},
        {0x40f2ec, 4, l.dy + 0x1fc, "completeDraw: the bottom gems"},
        {0x410c4a, 4, l.dx + 600, "a cell's clip: right"},
        {0x410c5f, 4, l.dy + 0x220, "a cell's clip: height"},
        {0x41665a, 4, l.dx + 799, "scrolling: the right edge"},
        {0x41669f, 4, l.dy + 599, "scrolling: the bottom edge"},
        {0x4172cd, 4, l.w - 8, "scroll cursor: the right edge"},
        {0x417317, 4, l.h - 8, "scroll cursor: the bottom edge"},
        {0x4174b0, 4, l.h, "redrawAdvScreen: height"},
        {0x4174b5, 4, l.w, "redrawAdvScreen: width"},
        {0x41cc84, 1, l.viewW, "summonBoat: the view's columns"},
        {0x41ccb9, 1, l.viewH, "summonBoat: the view's rows"},
        {0x41dc9f, 1, l.viewCX, "teleportTo: the centre column"},
        {0x41dcc2, 1, l.viewCY, "teleportTo: the centre row"},
        {0x41dd9b, 4, l.dy + 0x220, "teleportTo's fizzle: height"},
        {0x41dda0, 4, l.dx + 0x250, "teleportTo's fizzle: width"},
        {0x47fbee, 1, l.viewCX, "handleStopOnTrigger: the centre column"},
        {0x47fc0d, 1, l.viewCY, "handleStopOnTrigger: the centre row"},
        {0x4aaa0b, 1, l.viewCX, "eraseObj: the centre column"},
        {0x4aaa21, 1, l.viewCY, "eraseObj: the centre row"},
        {0x49e3e3, 4, fizzleY, "an event's fizzle: top"},
        {0x49e3e8, 4, fizzleX, "an event's fizzle: left"},
        {0x405d4b, 4, l.dx + 0x267, "help and quick views: the right limit"},
        {0x405d5f, 4, l.dy + 0x227, "help and quick views: the bottom limit"},
        {0x450ade, 4, l.dx + 0x266, "the bottom view: left"},
    };
    ScreenLayout hdScreen = l;
    hdScreen.hd = true;
    rows.push_back({0x412ad0, 1, hdScreen.BorderBiasX(), "the border's tiles: columns"});
    rows.push_back({0x412ac0, 1, hdScreen.BorderBiasY(), "the border's tiles: rows"});
    if (h3::ui::HdPictures::RoomForBorders(l)) {  // the status lines of HD's own pictures
        constexpr int kX = 4, kY = 0x242;
        rows.push_back({0x5c942c, 4, kY, "thieves' guild: the status picture's y"});
        rows.push_back({0x5c9431, 1, kX, "thieves' guild: the status picture's x"});
        rows.push_back({0x5c95b3, 4, kY, "thieves' guild: the status text's y"});
        rows.push_back({0x5c95b8, 1, kX, "thieves' guild: the status text's x"});
        rows.push_back({0x5c9ce2, 4, kY, "thieves' guild: the status line's update"});
        rows.push_back({0x5ccb0d, 4, kY, "hall: the status picture's y"});
        rows.push_back({0x5ccb61, 4, kY, "hall: the status text's y"});
        rows.push_back({0x5ce759, 4, kY, "hall: the status line's update"});
        rows.push_back({0x5dce23, 4, kY, "castle: the status picture's y"});
        rows.push_back({0x5dce77, 4, kY, "castle: the status text's y"});
        rows.push_back({0x5dd236, 4, kY, "castle: the status line's update"});
    }
    bool ok = true;
    for (const Row& r : rows) {
        const uint8_t* p = reinterpret_cast<const uint8_t*>(uintptr_t(r.at));
        int32_t hd = 0;
        if (r.size == 1)
            hd = int8_t(*p);
        else
            std::memcpy(&hd, p, 4);
        ok &= Same("HdLayout_Constants", r.what, hd, r.ours);
    }
    CHECK(ok);
}

TEST(HdLayout_AdvWindow) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (!HdVar("HD.UI.HiRezCore")) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const ScreenLayout l = StandLayout();
    std::vector<Widget> base, mine;
    int box[4], myBox[4];
    {
        LayoutScope scope(800, 600);
        Mine m;
        if (!m.Build()) SKIP("game data only");
        base = m.widgets;
        box[0] = m.boxW, box[1] = m.boxH, box[2] = m.boxX, box[3] = m.boxY;
    }
    {
        LayoutScope scope(l.w, l.h);
        Mine m;
        m.Build();
        mine = m.widgets;
        myBox[0] = m.boxW, myBox[1] = m.boxH, myBox[2] = m.boxX, myBox[3] = m.boxY;
        CHECK_EQ(m.window->width, l.w);
        CHECK_EQ(m.window->height, l.h);
    }
    CHECK_EQ(base.size(), mine.size());
    if (base.size() != mine.size()) return;

    // The image's widgets: next +0x0c, id +0x10, x / y / width / height +0x18.., the edit's box +0x5c..+0x62; the
    // window's list head +0x28.
    struct Fake {
        alignas(4) uint8_t raw[0x80] = {};
    };
    std::vector<Fake> fakes(base.size());
    alignas(4) uint8_t window[0x80] = {};
    for (size_t i = 0; i < base.size(); ++i) {
        uint8_t* p = fakes[i].raw;
        const uint32_t next = i + 1 < base.size() ? uint32_t(uintptr_t(fakes[i + 1].raw)) : 0;
        const int16_t id = int16_t(base[i].id);
        const int16_t r[4] = {int16_t(base[i].x), int16_t(base[i].y), int16_t(base[i].w), int16_t(base[i].h)};
        std::memcpy(p + 0xc, &next, 4), std::memcpy(p + 0x10, &id, 2), std::memcpy(p + 0x18, r, 8);
        if (base[i].id == 0x26)
            for (int k = 0; k < 4; ++k) {
                const int16_t v = int16_t(box[k]);
                std::memcpy(p + 0x5c + 2 * k, &v, 2);
            }
    }
    const uint32_t head = uint32_t(uintptr_t(fakes[0].raw));
    std::memcpy(window + 0x28, &head, 4);
    std::string bad;
    {
        calltrap::Traps traps;
        void* original = traps.Thunk(0, calltrap::Conv::Callee, [&](const calltrap::Call&) { return uint32_t(uintptr_t(window)); });
        // The patcher's hook methods take their object on the stack; the original is a constructor without arguments.
        void* getDefault =
            traps.Thunk(1, calltrap::Conv::Callee, [original](const calltrap::Call&) { return uint32_t(uintptr_t(original)); });
        traps.Add(kGetWidget, 1, calltrap::Conv::Callee, [&](const calltrap::Call& c) -> uint32_t {
            for (size_t i = 0; i < base.size(); ++i)
                if (base[i].id == c.I(0)) return uint32_t(uintptr_t(fakes[i].raw));
            bad += "no widget " + std::to_string(c.I(0)) + "; ";
            static Fake none;
            return uint32_t(uintptr_t(none.raw));
        });
        void* vtable[0x20] = {};
        for (void*& v : vtable) v = getDefault;
        void* hook[4] = {vtable};
        uint32_t& adv = *reinterpret_cast<uint32_t*>(uintptr_t(kAdvManager));
        const uint32_t savedAdv = adv;
        adv = 0;
        using Handler = void*(__stdcall*)(void*, void*);
        reinterpret_cast<Handler>(HdSod() + kAdvWindowHandlerRva)(hook, window);
        adv = savedAdv;
    }
    bool ok = bad.empty();
    if (!ok) std::printf("HdLayout_AdvWindow: %s\n", bad.c_str());
    for (size_t i = 0; i < base.size(); ++i) {
        int16_t r[4];
        std::memcpy(r, fakes[i].raw + 0x18, 8);
        const std::string at = "widget " + std::to_string(mine[i].id) + " ";
        ok &= Same("HdLayout_AdvWindow", at + "id", base[i].id, mine[i].id);
        ok &= Same("HdLayout_AdvWindow", at + "x", r[0], mine[i].x);
        ok &= Same("HdLayout_AdvWindow", at + "y", r[1], mine[i].y);
        ok &= Same("HdLayout_AdvWindow", at + "width", r[2], mine[i].w);
        ok &= Same("HdLayout_AdvWindow", at + "height", r[3], mine[i].h);
        if (base[i].id == 0x26)
            for (int k = 0; k < 4; ++k) {
                int16_t v;
                std::memcpy(&v, fakes[i].raw + 0x5c + 2 * k, 2);
                ok &= Same("HdLayout_AdvWindow", "the edit's text box " + std::to_string(k), v, myBox[k]);
            }
    }
    std::printf("HdLayout_AdvWindow: %dx%d, %d widgets\n", l.w, l.h, int(base.size()));
    CHECK(ok);
}

TEST(HdLayout_ResourceBar) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (!HdVar("HD.UI.HiRezCore")) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const ScreenLayout l = StandLayout();
    std::vector<Widget> hd;
    int bar[4] = {};
    uint32_t dateAlign = 0;
    {
        // operator new, the subwindow's constructor and initialize, the picture, the text / border / picture
        // constructors, the player's colours, addWidget (which moves a widget by the bar's place).
        calltrap::Traps traps;
        std::vector<std::unique_ptr<uint8_t[]>> memory;
        std::map<uint32_t, Widget> made;
        auto fresh = [&] {
            memory.push_back(std::make_unique<uint8_t[]>(0x100));
            std::memset(memory.back().get(), 0, 0x100);
            return uint32_t(uintptr_t(memory.back().get()));
        };
        auto ctor = [&](int idAt) {
            return [&made, idAt](const calltrap::Call& c) {
                made[c.ecx] = {c.I(idAt), c.I(0), c.I(1), c.I(2), c.I(3)};
                return c.ecx;
            };
        };
        traps.Add(0x617492, 1, calltrap::Conv::Cdecl, [&](const calltrap::Call&) { return fresh(); });
        traps.Add(0x5aa650, 0, calltrap::Conv::Callee, [](const calltrap::Call& c) { return c.ecx; });
        traps.Add(0x5aa780, 5, calltrap::Conv::Callee, [&](const calltrap::Call& c) {
            for (int k = 0; k < 4; ++k) bar[k] = c.I(k);
            return 0u;
        });
        traps.Add(0x55aa10, 0, calltrap::Conv::Callee, [&](const calltrap::Call&) { return fresh(); });
        traps.Add(0x5bc6a0, 11, calltrap::Conv::Callee, [&](const calltrap::Call& c) {
            made[c.ecx] = {c.I(7), c.I(0), c.I(1), c.I(2), c.I(3)};
            if (c.I(7) == 0x3f0) dateAlign = c.A(8);
            return c.ecx;
        });
        traps.Add(0x44fbe0, 6, calltrap::Conv::Callee, ctor(4));
        traps.Add(0x44ffa0, 7, calltrap::Conv::Callee, ctor(4));
        traps.Add(0x4ce6e0, 0, calltrap::Conv::Callee, [](const calltrap::Call&) { return 0u; });
        traps.Add(0x4501d0, 1, calltrap::Conv::Callee, [](const calltrap::Call&) { return 0u; });
        traps.Add(0x5aa7b0, 2, calltrap::Conv::Callee, [&](const calltrap::Call& c) {
            Widget w = made[c.A(0)];
            w.x += bar[0], w.y += bar[1];
            hd.push_back(w);
            return 0u;
        });
        alignas(4) uint8_t self[0x100] = {}, small = 0;
        void* that = self;
        void* parent = nullptr;
        // The builder is a lambda: its captures are the display, the "small" flag and the parent, each by reference.
        void* captures[3] = {&that, &small, &parent};
        using Builder = void(__thiscall*)(void*, int);
        reinterpret_cast<Builder>(HdSod() + kBarBuilderRva)(captures, 2);
    }
    LayoutScope scope(l.w, l.h);
    Mine m;
    if (!m.Build(true)) SKIP("game data only");
    const h3::ui::screens::ResourceDisplay& d = *m.window->resourceDisplay;
    const char* t = "HdLayout_ResourceBar";
    bool ok = Same(t, "x", bar[0], d.x);
    ok &= Same(t, "y", bar[1], d.y);
    ok &= Same(t, "width", bar[2], d.width);
    ok &= Same(t, "height", bar[3], d.height);
    std::vector<const h3::ui::Widget*> ours = {d.background.get()};
    for (int i = 0; i < 7; ++i) ours.push_back(d.resources[size_t(i)].get()), ours.push_back(d.icons[size_t(i)].get());
    ours.push_back(d.day.get());
    CHECK_EQ(hd.size(), ours.size());
    for (size_t i = 0; i < hd.size() && i < ours.size(); ++i) {
        const std::string at = "widget " + std::to_string(hd[i].id) + " ";
        ok &= Same(t, at + "id", hd[i].id, ours[i]->id);
        ok &= Same(t, at + "x", hd[i].x, ours[i]->x);
        ok &= Same(t, at + "y", hd[i].y, ours[i]->y);
        if (i == 0) continue;  // the picture: HD's own file has its own size
        ok &= Same(t, at + "width", hd[i].w, ours[i]->width);
        ok &= Same(t, at + "height", hd[i].h, ours[i]->height);
    }
    ok &= Same(t, "the date's alignment", dateAlign, d.day->justify);
    CHECK(ok);
}

// HD.UI.Ext.AdvMgr bit 2 (0x01019320, over the widgets 0x01019190 has placed): the lists of 8 heroes and 7 towns, the
// moved buttons and HD's five small ones, in the order of the window's vector, against ours.
TEST(HdLayout_LongLists) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (!HdVar("HD.UI.HiRezCore")) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const ScreenLayout l = StandLayout();
    const char* t = "HdLayout_LongLists";
    if (l.h < h3::ui::AdvLists::kMinHeight) SKIP("HD has no long lists on so low a screen");
    LayoutScope scope(l.w, l.h);
    std::vector<Widget> base, mine;
    {
        Mine m;
        if (!m.Build()) SKIP("game data only");
        base = m.widgets;
    }
    h3::ui::SetLongLists(true);
    const h3::ui::AdvLists lists = h3::ui::Lists();
    {
        Mine m;
        m.Build();
        mine = m.widgets;
    }
    bool ok = Same(t, "heroes", HdVar("HD.AdvMgr.HeroList.L"), lists.heroes);
    ok &= Same(t, "towns", HdVar("HD.AdvMgr.TownList.L"), lists.towns);
    ok &= Same(t, "ID15", HdVar("HD.AdvMgr.ID15"), lists.portrait0);
    ok &= Same(t, "ID39", HdVar("HD.AdvMgr.ID39"), lists.locator0);
    ok &= Same(t, "ID20", HdVar("HD.AdvMgr.ID20"), lists.movement0);
    ok &= Same(t, "ID25", HdVar("HD.AdvMgr.ID25"), lists.mana0);
    ok &= Same(t, "ID32", HdVar("HD.AdvMgr.ID32"), lists.town0);

    struct Fake {
        alignas(4) uint8_t raw[0x100] = {};
    };
    std::vector<std::unique_ptr<Fake>> memory;
    std::vector<uint8_t*> order;  // the window's vector
    auto fill = [](uint8_t* p, const Widget& w) {
        const int16_t id = int16_t(w.id);
        const int16_t r[4] = {int16_t(w.x), int16_t(w.y), int16_t(w.w), int16_t(w.h)};
        std::memcpy(p + 0x10, &id, 2), std::memcpy(p + 0x18, r, 8);
    };
    auto fresh = [&] {
        memory.push_back(std::make_unique<Fake>());
        return memory.back()->raw;
    };
    alignas(4) uint8_t window[0x100] = {};
    {
        calltrap::Traps traps;
        void* destroy = traps.Thunk(1, calltrap::Conv::Callee, [](const calltrap::Call&) { return 0u; });
        void* widgetVtable[8];
        for (void*& v : widgetVtable) v = destroy;
        auto link = [&] {  // the window's list, for HD's walk
            uint32_t next = 0;
            for (size_t i = order.size(); i-- > 0; next = uint32_t(uintptr_t(order[i]))) std::memcpy(order[i] + 0xc, &next, 4);
            std::memcpy(window + 0x28, &next, 4);
        };
        for (const Widget& w : base) {
            uint8_t* p = fresh();
            const uint32_t v = uint32_t(uintptr_t(widgetVtable));
            std::memcpy(p, &v, 4);
            fill(p, w);
            order.push_back(p);
        }
        link();
        auto erase = [&](uint32_t w) {
            for (size_t i = 0; i < order.size(); ++i)
                if (uint32_t(uintptr_t(order[i])) == w) {
                    order.erase(order.begin() + ptrdiff_t(i));
                    break;
                }
            link();
        };
        auto ctor = [&](const calltrap::Call& c) {
            fill(reinterpret_cast<uint8_t*>(uintptr_t(c.ecx)), {c.I(4), c.I(0), c.I(1), c.I(2), c.I(3)});
            return c.ecx;
        };
        void* original = traps.Thunk(0, calltrap::Conv::Callee, [&](const calltrap::Call&) { return uint32_t(uintptr_t(window)); });
        void* getDefault =
            traps.Thunk(1, calltrap::Conv::Callee, [original](const calltrap::Call&) { return uint32_t(uintptr_t(original)); });
        traps.Add(kGetWidget, 1, calltrap::Conv::Callee, [&](const calltrap::Call& c) -> uint32_t {
            for (uint8_t* p : order)
                if (*reinterpret_cast<int16_t*>(p + 0x10) == c.I(0)) return uint32_t(uintptr_t(p));
            std::printf("%s: no widget %d\n", t, c.I(0));
            ok = false;
            return uint32_t(uintptr_t(fresh()));
        });
        const uint32_t sod = uint32_t(uintptr_t(HdSod()));
        DWORD old = 0;  // the traps write into HD's code
        VirtualProtect(HdSod() + 0xcb000, 0x1000, PAGE_EXECUTE_READWRITE, &old);
        traps.Add(sod + 0xcb4b0, 1, calltrap::Conv::Callee, [&](const calltrap::Call& c) { return erase(c.A(0)), 0u; });
        traps.Add(sod + 0xcb680, 2, calltrap::Conv::Callee, [&](const calltrap::Call& c) {
            erase(c.A(0));
            order.insert(order.begin() + c.I(1), reinterpret_cast<uint8_t*>(uintptr_t(c.A(0))));
            link();
            return 0u;
        });
        traps.Add(0x617492, 1, calltrap::Conv::Cdecl, [&](const calltrap::Call&) { return uint32_t(uintptr_t(fresh())); });
        traps.Add(0x44ffa0, 7, calltrap::Conv::Callee, ctor);
        traps.Add(0x4ea800, 11, calltrap::Conv::Callee, ctor);
        traps.Add(0x455bd0, 11, calltrap::Conv::Callee, ctor);
        traps.Add(0x5fe2d0, 3, calltrap::Conv::Callee, [&](const calltrap::Call& c) {
            order.push_back(reinterpret_cast<uint8_t*>(uintptr_t(*reinterpret_cast<uint32_t*>(uintptr_t(c.A(2))))));
            link();
            return 0u;
        });
        traps.Add(0x5ff270, 2, calltrap::Conv::Callee, [](const calltrap::Call&) { return 0u; });
        void* vtable[0x20] = {};
        for (void*& v : vtable) v = getDefault;
        void* hook[4] = {vtable};
        using Handler = void*(__stdcall*)(void*, void*);
        reinterpret_cast<Handler>(HdSod() + 0x19320)(hook, window);
    }
    CHECK_EQ(order.size(), mine.size());
    for (size_t i = 0; i < order.size() && i < mine.size(); ++i) {
        int16_t id, r[4];
        std::memcpy(&id, order[i] + 0x10, 2), std::memcpy(r, order[i] + 0x18, 8);
        const std::string at = "place " + std::to_string(i) + ", widget " + std::to_string(id) + " ";
        ok &= Same(t, at + "id", id, mine[i].id);
        ok &= Same(t, at + "x", r[0], mine[i].x);
        ok &= Same(t, at + "y", r[1], mine[i].y);
        ok &= Same(t, at + "width", r[2], mine[i].w);
        ok &= Same(t, at + "height", r[3], mine[i].h);
    }
    std::printf("%s: %dx%d, %d widgets\n", t, l.w, l.h, int(mine.size()));
    CHECK(ok);
}

// HD's own composition of its pictures (0x0101dc20, the resource cache's insertion trapped) against ours (HdPictures):
// every pixel index and both palettes.
TEST(HdLayout_Pictures) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (!HdVar("HD.UI.HiRezCore")) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const ScreenLayout l = StandLayout();
    const char* t = "HdLayout_Pictures";
    std::map<std::string, const uint8_t*> hd;
    alignas(4) uint8_t sliderPixels[16 * 16] = {};
    alignas(4) uint8_t slider[0x56c] = {}, dialog[0x56c] = {};
    std::string missing;
    // The game's archives: the frame of a screen without room for borders is made from the dialog background.
    h3::res::LodSet lods;
    h3::res::ResourceCache gameCache;
    h3::res::ResourceContext game;
    lods.Open(test::OriginalDir() + "/Data");
    game.lods = &lods, game.cache = &gameCache, game.mode = 3;
    h3::res::Pcx8Resource* const back = h3::res::LoadPcx8(game, "DiBoxBck.PCX");
    if (!back) SKIP("game data only");
    {
        calltrap::Traps traps;
        void* noop = traps.Thunk(0, calltrap::Conv::Callee, [](const calltrap::Call&) { return 0u; });
        void* vtable[8];
        for (void*& v : vtable) v = noop;
        const uint32_t head = uint32_t(uintptr_t(vtable)), at = uint32_t(uintptr_t(sliderPixels));
        const int32_t size[4] = {256, 16, 16, 16};
        std::memcpy(slider, &head, 4), std::memcpy(slider + 0x20, size, 16), std::memcpy(slider + 0x30, &at, 4);
        {
            const uint32_t pixels = uint32_t(uintptr_t(back->pcx.pixels.data()));
            const int32_t box[4] = {back->pcx.scanline * back->pcx.height, back->pcx.width, back->pcx.height, back->pcx.scanline};
            std::memcpy(dialog, &head, 4), std::memcpy(dialog + 0x20, box, 16), std::memcpy(dialog + 0x30, &pixels, 4);
            std::memcpy(dialog + 0x50, back->pcx.pal16.data(), 512), std::memcpy(dialog + 0x26c, back->pcx.pal888.data(), 768);
        }
        // GetBitmap816 (fastcall, the name in ecx): the dialog background, else the sliders' pictures, not used here.
        traps.Add(0x55aa10, 0, calltrap::Conv::Callee, [&](const calltrap::Call& c) {
            const bool box = _stricmp(reinterpret_cast<const char*>(uintptr_t(c.ecx)), "DiBoxBck.pcx") == 0;
            return uint32_t(uintptr_t(box ? dialog : slider));
        });
        traps.Add(0x55ddf0, 2, calltrap::Conv::Callee, [&](const calltrap::Call& c) {
            const uint32_t* pair = reinterpret_cast<const uint32_t*>(uintptr_t(c.A(1)));
            hd[std::string(reinterpret_cast<const char*>(pair), strnlen(reinterpret_cast<const char*>(pair), 12))] =
                reinterpret_cast<const uint8_t*>(uintptr_t(pair[4]));
            return c.A(0);
        });
        reinterpret_cast<void(__cdecl*)()>(HdSod() + 0x1dc20)();
    }
    hd["hd_frame.pcx"] = *reinterpret_cast<const uint8_t**>(HdSod() + 0x1168bc);

    LayoutScope scope(l.w, l.h);
    h3::res::ResourceCache cache;
    h3::res::ResourceContext ctx;
    h3::res::FileOverlay files;
    files.AddFolder(hd::HdDir() + "\\_HD3_Data\\Common");
    ctx.lods = &lods;
    ctx.mode = 3;
    ctx.cache = &cache;
    ctx.overlay = &files;
    bool& on = h3::mod::Current().hd.commonFiles;
    const bool saved = on;
    on = true;
    const std::unique_ptr<h3::ui::HdPictures> pictures = h3::ui::HdPictures::Make(ctx, l);
    on = saved;
    CHECK(pictures != nullptr);
    if (!pictures) return;
    bool ok = Same(t, "the long lists", HdVar("HD.AdvMgr.HeroList.L"), h3::ui::Lists().heroes);
    for (const char* name : {"AdvMap.pcx", "hd_aresb.pcx", "aresbar.pcx", "AdRollvr.pcx", "hd_frame.pcx"}) {
        const uint8_t* p = hd.count(name) ? hd[name] : nullptr;
        const h3::res::Pcx8* q = nullptr;
        if (std::string(name) == "hd_frame.pcx")
            q = &pictures->Frame();
        else if (auto* r = static_cast<h3::res::Pcx8Resource*>(cache.Find(name)))
            q = &r->pcx;
        if (!p || !q) {
            std::printf("%s: %s: HD %s, ours %s\n", t, name, p ? "yes" : "no", q ? "yes" : "no");
            ok = false;
            continue;
        }
        const int32_t* size = reinterpret_cast<const int32_t*>(p + 0x24);  // width, height, pitch
        ok &= Same(t, std::string(name) + " width", size[0], q->width);
        ok &= Same(t, std::string(name) + " height", size[1], q->height);
        if (size[0] != q->width || size[1] != q->height) continue;
        const uint8_t* pixels = *reinterpret_cast<uint8_t* const*>(p + 0x30);
        int differ = 0;
        for (int y = 0; y < q->height; ++y)
            for (int x = 0; x < q->width; ++x) {
                const uint8_t a = pixels[y * size[2] + x], b = q->pixels[size_t(y) * size_t(q->scanline) + size_t(x)];
                if (a != b && !differ++) std::printf("%s: %s: first at %d, %d: HD %d, ours %d\n", t, name, x, y, a, b);
            }
        ok &= Same(t, std::string(name) + " differing pixels", 0, differ);
        ok &= Same(t, std::string(name) + " 16-bit palette", 0, std::memcmp(p + 0x50, q->pal16.data(), 512) != 0);
        ok &= Same(t, std::string(name) + " 24-bit palette", 0, std::memcmp(p + 0x26c, q->pal888.data(), 768) != 0);
        std::printf("%s: %s %dx%d compared\n", t, name, q->width, q->height);
    }
    CHECK(ok);
}

TEST(HdLayout_Leftovers) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (!HdVar("HD.UI.HiRezCore")) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const ScreenLayout l = StandLayout();
    const char* t = "HdLayout_Leftovers";
    bool ok = true;
    auto i32 = [](uint32_t at) {
        int32_t v;
        std::memcpy(&v, reinterpret_cast<const void*>(uintptr_t(at)), 4);
        return v;
    };
    auto i8 = [](uint32_t at) { return int(*reinterpret_cast<const int8_t*>(uintptr_t(at))); };
    auto text = [&](uint32_t at) {
        const char* p = reinterpret_cast<const char*>(uintptr_t(uint32_t(i32(at))));
        return std::string(p, strnlen(p, 32));
    };
    // A window constructor's hook (stdcall: the patcher's hook object, the window, x, y, w, h, type), the original
    // heroWindow::heroWindow trapped.
    struct Rect {
        int x = 0, y = 0, w = 0, h = 0, type = 0;
    };
    auto run = [](uint32_t rva, Rect in) {
        Rect out;
        calltrap::Traps traps;
        void* original = traps.Thunk(5, calltrap::Conv::Callee, [&](const calltrap::Call& c) {
            out = {c.I(0), c.I(1), c.I(2), c.I(3), c.I(4)};
            return 0u;
        });
        void* getDefault =
            traps.Thunk(1, calltrap::Conv::Callee, [original](const calltrap::Call&) { return uint32_t(uintptr_t(original)); });
        void* vtable[0x20] = {};
        for (void*& v : vtable) v = getDefault;
        void* hook[4] = {vtable};
        alignas(4) uint8_t window[0x80] = {};
        using Handler = void*(__stdcall*)(void*, void*, int, int, int, int, int);
        reinterpret_cast<Handler>(HdSod() + rva)(hook, window, in.x, in.y, in.w, in.h, in.type);
        return out;
    };

    // The custom campaigns' window: TCustomCampaignWindow's constructor (0, 0, 800, 600, 0) at ENG 0x482102.
    using h3::ui::menu::CustomCampaignWindow;
    const CustomCampaignWindow::Place p = CustomCampaignWindow::HdPlace();
    const Rect cw = run(0x14020, {0, 0, 800, 600, 0});
    ok &= Same(t, "campaigns: x", cw.x, l.centerX + p.x);
    ok &= Same(t, "campaigns: y", cw.y, l.centerY + p.y);
    ok &= Same(t, "campaigns: width", cw.w, p.w);
    ok &= Same(t, "campaigns: height", cw.h, p.h);
    ok &= Same(t, "campaigns: type", cw.type, int(p.type));
    ok &= Same(t, "campaigns: the picture's height", i32(0x482158), p.h);
    ok &= Same(t, "campaigns: the picture's width", i32(0x48215d), p.w);
    ok &= Same(t, "campaigns: the picture drawn at once (jmp)", *reinterpret_cast<const uint8_t*>(uintptr_t(0x482191)), 0xeb);
    ok &= Same(t, "campaigns: Begin's y", i32(0x482242), p.buttonY);
    ok &= Same(t, "campaigns: Back's y", i32(0x4822a0), p.buttonY);
    ok &= Same(t, "campaigns: the counts' x", i8(0x482469), p.countX);
    ok &= Same(t, "campaigns: the slider's height", i32(0x482620), p.sliderH);
    ok &= Same(t, "campaigns: the slider's y", i8(0x482627), p.sliderY);
    ok &= Same(t, "campaigns: the picture", text(0x482152) == "hd_camcu.pcx", 1);

    // The scenario information: CScenarioInfoDlg's base constructor (0x12, 7, 763, 585, type) at ENG 0x567576; ours
    // keeps the place (scenario_info.cpp) and takes type 0x12 and hd_gselp.pcx at (0, 0, 763, 585).
    const int infoType = i8(0x567562);
    ok &= Same(t, "scenario information: type", infoType, 0x12);
    const Rect si = run(0x13b50, {0x12, 7, 0x2fb, 0x249, infoType});
    ok &= Same(t, "scenario information: x", si.x, l.centerX + 0x12);
    ok &= Same(t, "scenario information: y", si.y, l.centerY + 7);
    ok &= Same(t, "scenario information: the picture's width", i32(0x567632), 0x2fb);
    ok &= Same(t, "scenario information: the picture's x", i32(0x567639), 0);
    ok &= Same(t, "scenario information: the picture", text(0x567626) == "hd_gselp.pcx", 1);

    // The save transfer's video.
    {
        LayoutScope scope(l.w, l.h);
        h3::ui::SetLongLists(HdVar("HD.AdvMgr.HeroList.L") == 8);
        ok &= Same(t, "save transfer: x (sending)", i32(0x4cb06d), h3::net::SaveTransferVideoX());
        ok &= Same(t, "save transfer: x (receiving)", i32(0x4cbb79), h3::net::SaveTransferVideoX());
        ok &= Same(t, "save transfer: y (sending)", i32(0x4cb068), h3::net::SaveTransferVideoY());
        ok &= Same(t, "save transfer: y (receiving)", i32(0x4cbb74), h3::net::SaveTransferVideoY());
        h3::ui::SetLongLists(false);
    }

    // HD's radar frame: 0x0100c2c0 builds it in its bitmap (0x011168d8), radar_h / radar_v loaded at start-up by
    // 0x0101dba0 (run here when the stand did not: GetSprite of its default.def trapped).
    if (!*reinterpret_cast<uint8_t* const*>(HdSod() + 0x1168d8)) {
        calltrap::Traps traps;
        alignas(4) static uint8_t sprite[0x100] = {};
        traps.Add(0x55c9c0, 0, calltrap::Conv::Callee, [&](const calltrap::Call&) { return uint32_t(uintptr_t(sprite)); });
        reinterpret_cast<void(__cdecl*)()>(HdSod() + 0x1dba0)();
    }
    const uint8_t* frame = *reinterpret_cast<uint8_t* const*>(HdSod() + 0x1168d8);
    if (!frame) {
        std::printf("%s: the radar frame not compared (HD did not load it)\n", t);
    } else {
        LayoutScope scope(l.w, l.h);
        h3::res::ResourceCache cache;
        h3::res::ResourceContext ctx;
        h3::res::FileOverlay files;
        files.AddFolder(hd::HdDir() + "\\_HD3_Data\\Common");
        h3::res::LodSet lods;
        lods.Open(test::OriginalDir() + "/Data");
        ctx.lods = &lods;
        ctx.mode = 3;
        ctx.cache = &cache;
        ctx.overlay = &files;
        bool& on = h3::mod::Current().hd.commonFiles;
        const bool saved = on;
        on = true;
        const std::unique_ptr<h3::ui::HdPictures> pictures = h3::ui::HdPictures::Make(ctx, l);
        on = saved;
        CHECK(pictures && pictures->HasRadarFrame());
        if (!pictures || !pictures->HasRadarFrame()) return;
        const uint16_t* pal = reinterpret_cast<const uint16_t*>(frame + 0x50);
        constexpr uint16_t kUnder = 0x1234;
        int compared = 0;
        for (const auto& [w, h] : {std::pair{19, 18}, {104, 91}, {189, 128}, {288, 288}, {134, 134}, {1, 1}, {2, 288}}) {
            reinterpret_cast<void(__stdcall*)(int, int)>(HdSod() + 0xc2c0)(w, h);
            const int32_t* size = reinterpret_cast<const int32_t*>(frame + 0x24);  // width, height, pitch
            const uint8_t* pixels = *reinterpret_cast<uint8_t* const*>(frame + 0x30);
            h3::ui::Bitmap16 mine(size[0], size[1]);
            for (int y = 0; y < size[1]; ++y)
                for (int x = 0; x < size[0]; ++x) *mine.Map(x, y) = kUnder;
            pictures->DrawRadarFrame(mine, w, h, 0, 0, size[0], size[1], 0, 0);
            int differ = 0;
            for (int y = 0; y < size[1]; ++y)
                for (int x = 0; x < size[0]; ++x) {
                    const uint8_t c = pixels[y * size[2] + x];
                    const uint16_t want = c ? pal[c] : kUnder, got = *mine.Map(x, y);
                    if (want != got && !differ++)
                        std::printf("%s: radar frame %dx%d: first at %d, %d: HD %04x, ours %04x\n", t, w, h, x, y, want, got);
                }
            ok &= Same(t, "radar frame " + std::to_string(w) + "x" + std::to_string(h) + " differing pixels", 0, differ);
            ++compared;
        }
        std::printf("%s: %d radar frames compared\n", t, compared);
    }
    CHECK(ok);
}
