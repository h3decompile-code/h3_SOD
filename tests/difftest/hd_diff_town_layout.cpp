// Block C2: the town screens at HD's sizes (docs/hires-layout.md, re/notes/hd_mod.md "Block C2"). Run on the stand
// copies with <UI.HiRezCore> = 1 (Reference/HD_Stand/game_c1_<size>); the size under test is the stand's own.
//   HdLayout_TownWindow     HD's hook of the town window's constructor (0x5c38d0 -> HD_SOD 0x0101fd90): the place, the
//                           picture and the status line, the creature panel's rectangles.
//   HdLayout_TownMageGuild  the hook of the mage guild's constructor (0x5ccd80 -> 0x010153d0).
//   HdLayout_TownDialogs    the hook of the windows' constructors (0x01013b50) at each of the town's call sites.
//   HdLayout_TownConstants  every number and picture name HD wrote into the town screens' code.
//   HdLayout_TownDraws      the hooks that move the town's redraws, fades and pictures.
//   HdLayout_TownMouse      the hook before the town's mouse moves (0x5d3848 -> 0x01020240).
//   HdLayout_TownBars       the resource bar of the town and of its pages (0x0103ac30 by the code that makes it).
#include "difftest/hd_town_stand.h"

#include <functional>
#include <memory>

#include "h3/res/overlay.h"
#include "h3/town/recruit.h"
#include "h3/ui/hd_pictures.h"
#include "h3/ui/layout.h"
#include "h3/ui/screens/castle_window.h"
#include "h3/ui/screens/hall.h"
#include "h3/ui/screens/mage_guild.h"
#include "h3/ui/screens/thieves_guild.h"

namespace {
using h3::ui::HdStatusLine;
using h3::ui::ScreenLayout;

constexpr uint32_t kTownWindowRva = 0x1fd90, kGuildRva = 0x153d0, kPlaceRva = 0x13b50, kRectsRva = 0x11a1d4, kBarHookRva = 0x3ac30;
constexpr uint32_t kGetWidget = 0x5ff5b0, kGetBitmap816 = 0x55aa10, kGetBitmap16 = 0x55b1e0;

ScreenLayout StandLayout() { return ScreenLayout::Of(*HdVar("HD.Rez.X"), *HdVar("HD.Rez.Y")); }
bool HiRez() { return HdSod() && *HdVar("HD.UI.HiRezCore") != 0; }
// Room for the borders: HD's pictures of a larger screen (0x328 x 0x260).
bool Large(const ScreenLayout& l) { return l.w >= 0x328 && l.h >= 0x260; }

bool Same(const char* test, const std::string& what, long long hd, long long ours) {
    if (hd == ours) return true;
    std::printf("%s: %s: HD %lld, ours %lld\n", test, what.c_str(), hd, ours);
    return false;
}
bool SameText(const char* test, const std::string& what, const std::string& hd, const std::string& ours) {
    if (_stricmp(hd.c_str(), ours.c_str()) == 0) return true;
    std::printf("%s: %s: HD '%s', ours '%s'\n", test, what.c_str(), hd.c_str(), ours.c_str());
    return false;
}
std::string Name(uint32_t p) { return p ? std::string(reinterpret_cast<const char*>(uintptr_t(p)), strnlen(reinterpret_cast<const char*>(uintptr_t(p)), 32)) : ""; }

// Our screens at the stand's size with HD's pictures, over one random game.
struct Big {
    ScreenLayout layout;
    OursOnly* o = Ours();  // the process's one: the database's texts live in its cache
    h3::res::FileOverlay files;
    h3::mod::Options saved = h3::mod::Current();
    std::unique_ptr<h3::ui::HdPictures> pictures;
    std::unique_ptr<Contexts> ctx;
    const h3::res::FileOverlay* savedOverlay = nullptr;
    int w0 = h3::ui::Layout().w, h0 = h3::ui::Layout().h;
    bool ok = false;
    explicit Big(int townType = -1) : layout(StandLayout()) {
        h3::ui::SetLayout(layout.w, layout.h);
        h3::mod::Current().hd.extTownMgr = h3::mod::Current().hd.commonFiles = true;
        if (!o) return;
        files.AddFolder(hd::HdDir() + "\\_HD3_Data\\Common");
        savedOverlay = o->st.ctx.overlay;
        o->st.ctx.overlay = &files;
        std::mt19937 r(6200);
        do RandomGame(r, *o, 0);
        while (o->game.towns[0].owner != 0);
        if (townType >= 0) o->game.towns[0].type = uint8_t(townType);
        o->world.localPlayer = o->world.watchPlayer = o->world.currentPlayer = 0;
        o->world.townToView = 0;
        ctx = std::make_unique<Contexts>(*o, 0, 0);
        pictures = h3::ui::HdPictures::Make(o->st.ctx, layout);
        o->st.ui.hd = pictures.get();
        ok = pictures != nullptr;
    }
    ~Big() {
        if (o) o->st.ui.hd = nullptr;
        ctx.reset();
        pictures.reset();
        if (o) o->st.ctx.overlay = savedOverlay;
        h3::mod::Current() = saved;
        h3::ui::SetLayout(w0, h0);
    }
};

// Widgets for HD's constructor hooks: found by their ids, their pictures released and asked for anew by name.
struct Fakes {
    calltrap::Traps traps;
    std::map<int, std::array<uint32_t, 0x20>> widgets;
    std::array<uint32_t, 4> oldPicture{};
    std::vector<void*> vt;
    std::map<uint32_t, std::string> names;
    std::vector<std::unique_ptr<std::array<uint32_t, 0x20>>> made;
    alignas(4) uint8_t window[0x100] = {};
    Fakes() : vt(16, nullptr) {
        for (void*& v : vt) v = traps.Thunk(0, Conv::Callee, [](const Call&) { return 0u; });
        oldPicture[0] = U(vt.data());
        traps.Add(kGetWidget, 1, Conv::Callee, [this](const Call& c) {
            const auto it = widgets.find(c.I(0));
            return it == widgets.end() ? 0u : U(it->second.data());
        });
        const auto picture = [this](const Call& c) {
            made.push_back(std::make_unique<std::array<uint32_t, 0x20>>());
            const uint32_t p = U(made.back()->data());
            names[p] = Name(c.ecx);
            return p;
        };
        traps.Add(kGetBitmap816, 0, Conv::Callee, picture);
        traps.Add(kGetBitmap16, 0, Conv::Callee, picture);
    }
    void AddWidget(int id, int x, int y, int w, int h) {
        auto& q = widgets[id];
        q.fill(0);
        q[4] = uint32_t(id);
        q[0x30 / 4] = q[0x50 / 4] = U(oldPicture.data());
        const int16_t at[4] = {int16_t(x), int16_t(y), int16_t(w), int16_t(h)};
        std::memcpy(&q[0x18 / 4], at, 8);
    }
    int At(int id, int k) {
        int16_t at[4];
        std::memcpy(at, &widgets[id][0x18 / 4], 8);
        return at[k];
    }
    int32_t& W(uint32_t off) { return *reinterpret_cast<int32_t*>(window + off); }
};
bool SamePlace(const char* t, Fakes& f, int id, const h3::ui::Widget* w) {
    if (!w) return Same(t, "widget " + std::to_string(id), 1, 0);
    const int ours[4] = {w->x, w->y, w->width, w->height};
    static const char* const kNames[] = {" x", " y", " width", " height"};
    bool ok = true;
    for (int k = 0; k < 4; ++k) ok &= Same(t, "widget " + std::to_string(id) + kNames[k], f.At(id, k), ours[k]);
    return ok;
}
int32_t Code32(uint32_t at) {
    int32_t v;
    std::memcpy(&v, reinterpret_cast<const void*>(uintptr_t(at)), 4);
    return v;
}
int Code8(uint32_t at) { return *reinterpret_cast<const int8_t*>(uintptr_t(at)); }
}  // namespace

TEST(HdLayout_TownWindow) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (!HiRez()) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const char* t = "HdLayout_TownWindow";
    Big big;
    if (!big.o) SKIP("no game data");
    CHECK(big.ok);
    if (!big.ok) return;
    const ScreenLayout& l = big.layout;
    const bool large = Large(l);
    // The original's window: what HD's hook is given.
    h3::ui::SetLayout(800, 600);
    std::map<int, std::array<int, 4>> before;
    {
        const h3::ui::HdPictures* hd = big.o->st.ui.hd;
        big.o->st.ui.hd = nullptr;
        sc::TownScreenWindow w(big.o->world, 0);
        for (const h3::ui::Widget* wd : w.widgets)
            if (wd->id < sc::TownScreenWindow::kHdChatText)  // the chat line is HD's own, not in the window its hook gets
                before[wd->id] = {wd->x, wd->y, wd->width, wd->height};
        big.o->st.ui.hd = hd;
    }
    h3::ui::SetLayout(l.w, l.h);
    h3::ui::SetHdLayout(true);
    sc::TownScreenWindow ours(big.o->world, 0);
    Fakes f;
    for (const auto& [id, p] : before) f.AddWidget(id, p[0], p[1], p[2], p[3]);
    const int32_t savedMgr = *HdVar("HD.UI.Ext.TownMgr");
    *HdVar("HD.UI.Ext.TownMgr") = 1;
    FakeHook hook(f.traps, f.traps.Thunk(0, Conv::Callee, [](const Call& c) { return c.ecx; }));
    reinterpret_cast<int32_t(__stdcall*)(void*, void*)>(HdSod() + kTownWindowRva)(&hook, f.window);
    *HdVar("HD.UI.Ext.TownMgr") = savedMgr;
    bool ok = Same(t, "x", f.W(0x18), l.centerX + ours.x);
    ok &= Same(t, "y", f.W(0x1c), l.centerY + ours.y);
    ok &= Same(t, "type", f.W(0x10), large ? 0x15c : 0x124);
    int compared = 0;
    for (const auto& [id, p] : before) ok &= SamePlace(t, f, id, ours.GetWidget(id)), ++compared;
    if (large) {
        const auto picture = [&](int id, int at) { return f.names[f.widgets[id][size_t(at / 4)]]; };
        auto* bottom = static_cast<h3::ui::BitmapBorder*>(ours.GetWidget(sc::TownScreenWindow::kBottom));
        ok &= bottom->image == big.o->st.ui.GetBitmap816(picture(sc::TownScreenWindow::kBottom, 0x30).c_str());
        ok &= SameText(t, "the bottom's picture", picture(sc::TownScreenWindow::kBottom, 0x30), "hd_towns.pcx");
        auto* status = static_cast<h3::ui::BitmapBackedTextWidget*>(ours.GetWidget(sc::TownScreenWindow::kStatusText));
        ok &= status->image == big.o->st.ui.GetBitmap816(picture(sc::TownScreenWindow::kStatusText, 0x50).c_str());
        ok &= SameText(t, "the status line's picture", picture(sc::TownScreenWindow::kStatusText, 0x50), "hd_tstat.pcx");
    }
    // The creature panel's rectangles of HD's list (four numbers each) in the window, against ours by their corners.
    const int32_t* list = reinterpret_cast<const int32_t*>(uintptr_t(HdAt(kRectsRva)));
    const int count = int(HdAt(kRectsRva + 4));
    ok &= Same(t, "the panel's rectangles", count, 9);
    for (int i = 0; i < count; ++i) {
        const int32_t* q = list + 4 * i;
        const int x = q[0] - f.W(0x18), y = q[1] - f.W(0x1c);
        const std::string at = "rectangle " + std::to_string(i);
        for (const auto& [px, py] : {std::pair{x, y}, {x + q[2], y + q[3]}, {x + q[2], y}, {x, y + q[3]}})
            ok &= Same(t, at, i, ours.hdPanel.Find(px, py));
        for (const auto& [px, py] : {std::pair{x - 1, y}, {x, y - 1}, {x + q[2] + 1, y}, {x, y + q[3] + 1}})
            ok &= Same(t, at + " beside", 0, ours.hdPanel.Find(px, py) == i);
    }
    std::printf("%s: %dx%d, %d widgets, %d rectangles\n", t, l.w, l.h, compared, count);
    CHECK(ok);
}

TEST(HdLayout_TownMageGuild) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (!HiRez()) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const char* t = "HdLayout_TownMageGuild";
    Big big;
    if (!big.o) SKIP("no game data");
    CHECK(big.ok);
    if (!big.ok) return;
    const ScreenLayout& l = big.layout;
    Fakes f;
    h3::ui::SetLayout(800, 600);
    size_t own = 0;
    {
        const h3::ui::HdPictures* hd = big.o->st.ui.hd;
        big.o->st.ui.hd = nullptr;
        sc::MageGuildWindow w(big.o->world);
        for (const h3::ui::Widget* wd : w.widgets) f.AddWidget(wd->id, wd->x, wd->y, wd->width, wd->height);
        own = w.widgets.size();
        big.o->st.ui.hd = hd;
    }
    h3::ui::SetLayout(l.w, l.h);
    h3::ui::SetHdLayout(true);
    sc::MageGuildWindow ours(big.o->world);
    // The bar and the title HD adds.
    struct Added {
        int x, y, w, h, id;
        std::string text;
        int color = 0, justify = 0;
    };
    std::vector<Added> added;
    std::array<uint32_t, 0x20> object{};
    f.traps.Add(0x617492, 0, Conv::Cdecl, [&](const Call&) { return U(object.data()); });
    f.traps.Add(0x44ffa0, 7, Conv::Callee, [&](const Call& c) {
        added.push_back({c.I(0), c.I(1), c.I(2), c.I(3), c.I(4), Name(c.A(5))});
        return c.ecx;
    });
    f.traps.Add(0x5bc6a0, 11, Conv::Callee, [&](const Call& c) {
        added.push_back({c.I(0), c.I(1), c.I(2), c.I(3), c.I(7), Name(c.A(4)), c.I(6), c.I(8)});
        return c.ecx;
    });
    f.traps.Add(0x5fe2d0, 3, Conv::Callee, [](const Call&) { return 0u; });
    f.traps.Add(0x5ff270, 2, Conv::Callee, [](const Call&) { return 0u; });
    int player = -1;
    f.traps.Add(0x4501d0, 1, Conv::Callee, [&](const Call& c) { return player = c.I(0), 0u; });
    f.traps.Add(0x4ce6e0, 0, Conv::Callee, [](const Call&) { return 0u; });
    std::vector<std::string> lines;
    std::vector<const char*> pointers;
    for (int i = 0; i < 40; ++i) pointers.push_back(sc::TextLine(big.o->port->db.texts, h3::game::TextFileId::TownCommand, i));
    alignas(4) uint8_t text[0x40] = {};
    const uint32_t range[2] = {U(pointers.data()), U(pointers.data() + pointers.size())};
    std::memcpy(text + 0x20, range, 8);
    const uint32_t savedText = At<uint32_t>(0x6a62f8);
    At<uint32_t>(0x6a62f8) = U(text);
    FakeHook hook(f.traps, f.traps.Thunk(0, Conv::Callee, [](const Call& c) { return c.ecx; }));
    reinterpret_cast<void(__stdcall*)(void*, void*)>(HdSod() + kGuildRva)(&hook, f.window);
    At<uint32_t>(0x6a62f8) = savedText;
    bool ok = Same(t, "x", f.W(0x18), l.centerX + ours.x);
    ok &= Same(t, "y", f.W(0x1c), l.centerY + ours.y);
    if (Large(l)) {
        for (auto& [id, q] : f.widgets) ok &= SamePlace(t, f, id, ours.GetWidget(id));
        ok &= Same(t, "widgets added", long(added.size()), long(ours.widgets.size() - own));
        for (const Added& a : added) {
            const h3::ui::Widget* w = ours.GetWidget(a.id);
            const std::string at = "added " + std::to_string(a.id);
            if (!w) {
                ok &= Same(t, at, 1, 0);
                continue;
            }
            ok &= Same(t, at + " x", a.x, w->x) & Same(t, at + " y", a.y, w->y) & Same(t, at + " width", a.w, w->width) &
                  Same(t, at + " height", a.h, w->height);
            if (auto* x = dynamic_cast<const h3::ui::TextWidget*>(w))
                ok &= SameText(t, at, a.text, x->text) & Same(t, at + " colour", a.color, x->color) & Same(t, at + " place", a.justify, x->justify);
            else
                ok &= static_cast<const h3::ui::BitmapBorder*>(w)->image == big.o->st.ui.GetBitmap816(a.text.c_str());
        }
        ok &= SameText(t, "the room", f.names[f.widgets[0][0x30 / 4]], "hd_tpmag.pcx");
        ok &= SameText(t, "the status line", f.names[f.widgets[2][0x30 / 4]], "hd_tstat.pcx");
        ok &= Same(t, "the bar's player", player, 0);
    }
    std::printf("%s: %dx%d, %d widgets, %d added\n", t, l.w, l.h, int(f.widgets.size()), int(added.size()));
    CHECK(ok);
}

TEST(HdLayout_TownDialogs) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (!HiRez()) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const char* t = "HdLayout_TownDialogs";
    const ScreenLayout l = StandLayout();
    // The windows' base constructor (heroWindow 0x5fe..., advPopup 0x41afa0) at the town's sites, each through the hook.
    const std::pair<uint32_t, const char*> sites[] = {
        {0x449497, "split a stack"}, {0x4e76e3, "hill fort"},  {0x54ec87, "recruit"},    {0x551c3a, "quick recruit"}, {0x5c1ee6, "town gate"},
        {0x5c85c3, "thieves"},       {0x5ca015, "hall"},       {0x5cec63, "garrison"},   {0x5d179b, "blacksmith"},    {0x5d2326, "ship"},
        {0x5d59f7, "building"},      {0x5d74e9, "tavern"},     {0x5d8b23, "castle"}};
    bool ok = true;
    for (const auto& [at, name] : sites) {
        // HD's hook leaves a call into its own memory there: the original calls the image's constructor.
        const uint32_t target = at + 5 + uint32_t(Code32(at + 1));
        ok &= Same(t, std::string(name) + ": the site is hooked", *reinterpret_cast<const uint8_t*>(uintptr_t(at)) == 0xe8 && target > 0x700000, 1);
    }
    calltrap::Traps traps;
    int got[5] = {};
    FakeHook hook(traps, traps.Thunk(5, Conv::Callee, [&](const Call& c) {
        for (int k = 0; k < 5; ++k) got[k] = c.I(k);
        return c.ecx;
    }));
    const auto place = reinterpret_cast<void*(__stdcall*)(void*, void*, int, int, int, int, int)>(HdSod() + kPlaceRva);
    std::mt19937 r(6201);
    alignas(4) uint8_t window[0x80] = {};
    for (int k = 0; k < 400; ++k) {
        const int in[5] = {int(r() % 900) - 50, int(r() % 700) - 50, int(r() % 801), int(r() % 601), int(r() % 0x200)};
        place(&hook, window, in[0], in[1], in[2], in[3], in[4]);
        // Ours: the same place on the canvas, whose corner is the layout's centre.
        ok &= Same(t, "x", got[0], l.centerX + in[0]) & Same(t, "y", got[1], l.centerY + in[1]) & Same(t, "width", got[2], in[2]) &
              Same(t, "height", got[3], in[3]) & Same(t, "type", got[4], in[4]);
    }
    // Our quick look at a creature to recruit: its own place in HD, at every size.
    ok &= Same(t, "quick recruit: x", Code32(0x551c34), 336) & Same(t, "quick recruit: y", Code8(0x551c32), 96);
    std::printf("%s: %d sites, 400 places\n", t, int(std::size(sites)));
    CHECK(ok);
}

TEST(HdLayout_TownConstants) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (!HiRez()) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const char* t = "HdLayout_TownConstants";
    bool ok = true;
    int count = 0;
    const auto value = [&](const std::string& what, uint32_t at, int ours) { ok &= Same(t, what, Code32(at), ours), ++count; };
    const auto byte = [&](const std::string& what, uint32_t at, int ours) { ok &= Same(t, what, Code8(at), ours), ++count; };
    const auto name = [&](const std::string& what, uint32_t at, const char* ours) {
        ok &= SameText(t, what, Name(uint32_t(Code32(at))), ours), ++count;
    };
    ScreenLayout l;
    {
        Big big;
        if (!big.o) SKIP("no game data");
        CHECK(big.ok);
        if (!big.ok) return;
        l = big.layout;
        h3::ui::Ui& ui = big.o->st.ui;
        // Widget 0 is the first one made: other widgets of a window may have the id 0 too.
        const auto image = [&](const h3::ui::Window& w, int id) {
            if (id == 0) return static_cast<h3::ui::BitmapBorder*>(w.widgets.front())->image;
            return static_cast<h3::ui::BitmapBorder*>(const_cast<h3::ui::Window&>(w).GetWidget(id))->image;
        };
        const auto picture = [&](const std::string& what, uint32_t at, const h3::ui::Window& w, int id) {
            const std::string n = Name(uint32_t(Code32(at)));
            const auto* hd = ui.GetBitmap816(n.c_str());
            if (!hd || hd != image(w, id)) std::printf("%s: %s: HD '%s', ours another\n", t, what.c_str(), n.c_str()), ok = false;
            ++count;
        };
        if (Large(l)) {
            // The hall of each town type, in the order of its constructor's cases.
            const uint32_t halls[9] = {0x5ca92d, 0x5cab73, 0x5cadbb, 0x5caffd, 0x5cb245, 0x5cb48d, 0x5cb81d, 0x5cc07d, 0x5cc8dd};
            for (int type = 0; type < 9; ++type) {
                big.o->game.towns[0].type = uint8_t(type);
                sc::TownManagerState state;
                sc::HallWindow w(big.o->world, state, type);
                picture("hall " + std::to_string(type), halls[type], w, 0);
                if (type) continue;
                picture("hall: the status line", 0x5ccafc, w, sc::HallWindow::kRolloverFirst);
                value("hall: the status line's y", 0x5ccb0d, w.GetWidget(sc::HallWindow::kRolloverFirst)->y);
                value("hall: the status text's y", 0x5ccb61, w.GetWidget(sc::HallWindow::kRolloverText)->y);
            }
            {
                sc::ThievesGuildWindow w(big.o->world, 1);
                byte("thieves: type", 0x5c85af, 0x1e);
                byte("thieves: y", 0x5c85bd, w.y - l.centerY);
                byte("thieves: x", 0x5c85bf, w.x - l.centerX);
                picture("thieves: the table", 0x5c8683, w, 0);
                std::vector<const h3::ui::Widget*> lines;
                for (const h3::ui::Widget* wd : w.widgets)
                    if (wd->y == HdStatusLine::kY) lines.push_back(wd);
                ok &= Same(t, "thieves: the status line's widgets", 2, long(lines.size()));
                if (lines.size() == 2) {
                    ok &= static_cast<const h3::ui::BitmapBorder*>(lines[0])->image == ui.GetBitmap816(Name(uint32_t(Code32(0x5c941e))).c_str());
                    value("thieves: the status line's y", 0x5c942c, lines[0]->y);
                    byte("thieves: the status line's x", 0x5c9431, lines[0]->x);
                    value("thieves: the status text's y", 0x5c95b3, lines[1]->y);
                    byte("thieves: the status text's x", 0x5c95b8, lines[1]->x);
                }
                value("thieves: the redraw's y", 0x5c9ce2, HdStatusLine::kY);
            }
            for (bool portal : {false, true}) {
                h3::game::TownState& tw = big.o->game.towns[0];
                tw.type = 5;
                const uint64_t bit = h3::game::BuildingBit(22);
                tw.built = portal ? tw.built | bit : tw.built & ~bit;
                tw.builtIncluded = portal ? tw.builtIncluded | bit : tw.builtIncluded & ~bit;
                tw.portalCreature = 3;
                sc::TownManagerState state;
                sc::CastleWindow w(big.o->world, state, big.ctx->rw);
                ok &= Same(t, "castle: eight creatures", portal, w.use8);
                picture(portal ? "castle of eight" : "castle of seven", portal ? 0x5d8c57 : 0x5d8cb0, w, 0);
                std::vector<const h3::ui::Widget*> lines;
                for (const h3::ui::Widget* wd : w.widgets)
                    if (wd->y == HdStatusLine::kY) lines.push_back(wd);
                ok &= Same(t, "castle: the status line's widgets", 2, long(lines.size()));
                if (portal || lines.size() != 2) continue;
                ok &= static_cast<const h3::ui::BitmapBorder*>(lines[0])->image == ui.GetBitmap816(Name(uint32_t(Code32(0x5dce12))).c_str());
                value("castle: the status line's y", 0x5dce23, lines[0]->y);
                value("castle: the status text's y", 0x5dce77, lines[1]->y);
            }
            value("hall: the redraw's y", 0x461b87, HdStatusLine::kY);
            value("mage guild: the redraw's y", 0x5ce759, HdStatusLine::kY);
            value("castle: the redraw's y", 0x5dd236, HdStatusLine::kY);
        }
    }
    // The whole screen's redraws; ours redraws its canvas and keeps the border around it.
    for (uint32_t at : {0x5cebc6u, 0x5d2caeu, 0x5d5914u}) value("whole redraw: height", at, l.h);
    for (uint32_t at : {0x5cebcbu, 0x5d2cb3u, 0x5d5919u}) value("whole redraw: width", at, l.w);
    // Places on the whole screen: ours are the original's ones on the canvas (the arguments of the original's calls).
    struct {
        const char* what;
        uint32_t x, y;
        int baseX, baseY;
    } const places[] = {
        {"quick hero (garrison)", 0x5d44c1, 0x5d44cb, 0x140, 0x172}, {"quick hero (visitor)", 0x5d453e, 0x5d4548, 0x140, 0x172},
        {"quick town", 0x5d4691, 0x5d469b, 0x208, 0x172},            {"tavern's video", 0x5d8719, 0x5d8714, 0xf1, 0x1e3},
        {"tavern's video", 0x5d87ad, 0x5d87a8, 0xf1, 0x1e3},         {"tavern's video", 0x5d882e, 0x5d8829, 0xf1, 0x1e3},
        {"marketplace", 0x5ea577, 0x5ea581, 100, 3},                 {"university", 0x5ef956, 0x5ef95d, 0x87, 0xce}};
    for (const auto& p : places) {
        value(std::string(p.what) + ": x", p.x, l.centerX + p.baseX);
        value(std::string(p.what) + ": y", p.y, l.centerY + p.baseY);
    }
    value("the quick windows' right edge", 0x531191, l.w - 1);
    value("the quick windows' lower edge", 0x5311c9, l.h - 1);
    name("garrison: the status line", 0x5d0006, "hd_tstat.pcx");
    std::printf("%s: %dx%d, %d values\n", t, l.w, l.h, count);
    CHECK(ok);
}

TEST(HdLayout_TownDraws) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (!HiRez()) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const char* t = "HdLayout_TownDraws";
    const ScreenLayout l = StandLayout();
    bool ok = true;
    std::mt19937 r(6202);
    // A hook with `n` arguments of the original's function; the two at `xAt`, xAt + 1 are the place on the screen.
    struct Hooked {
        uint32_t rva;
        int n, xAt;
        std::vector<uint32_t> sites;
    };
    const Hooked hooks[] = {
        {0x14060, 4, 0, {0x461b8d, 0x5ce75f, 0x5d3843, 0x5d6ddb, 0x5d6e70, 0x5d70d3, 0x5d71c0, 0x5dd23c}},
        {0x200b0, 5, 0, {0x5d7154, 0x5d723f}},
        {0x133d0, 14, 7, {0x5c3477, 0x5c34bb, 0x5c34ec, 0x5c352f, 0x5c35e0, 0x5c3623, 0x5c3688}},
        {0x1ed00, 8, 5, {0x5c36ca}},
        {0x20030, 4, 0, {0x5c833d}}};
    int sites = 0;
    for (const Hooked& h : hooks) {
        for (uint32_t at : h.sites) {
            const uint32_t target = at + 5 + uint32_t(Code32(at + 1));
            ok &= Same(t, "a site is hooked", *reinterpret_cast<const uint8_t*>(uintptr_t(at)) == 0xe8 && target > 0x700000, 1);
            ++sites;
        }
        calltrap::Traps traps;
        std::vector<int> got;
        FakeHook hook(traps, traps.Thunk(h.n, Conv::Callee, [&](const Call& c) {
            got.clear();
            for (int k = 0; k < h.n; ++k) got.push_back(c.I(k));
            return 0u;
        }));
        for (int k = 0; k < 50; ++k) {
            std::array<int32_t, 14> a{};
            for (int32_t& v : a) v = int32_t(r() % 800);
            uint8_t* fn = HdSod() + h.rva;
            void *hookAt = &hook, *self = nullptr;
            const int32_t* args = a.data();
            const int n = h.n;
            __asm {
                push esi
                mov esi, args
                mov ecx, n
            next:
                push dword ptr [esi + ecx * 4 - 4]
                dec ecx
                jnz next
                push self
                push hookAt
                call fn
                pop esi
            }
            // Ours: the town's status line is one place on a larger screen, the rest is the canvas's.
            std::vector<int> want(a.begin(), a.begin() + n);
            if (h.rva == 0x20030 && Large(l)) want = {HdStatusLine::kX, HdStatusLine::kY, HdStatusLine::kTownW, HdStatusLine::kH};
            want[size_t(h.xAt)] += l.centerX, want[size_t(h.xAt + 1)] += l.centerY;
            for (int j = 0; j < n; ++j) ok &= Same(t, "hook " + std::to_string(h.rva) + " argument " + std::to_string(j), got[size_t(j)], want[size_t(j)]);
        }
    }
    std::printf("%s: %d sites, 5 hooks\n", t, sites);
    CHECK(ok);
}

TEST(HdLayout_TownMouse) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (!HiRez()) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const char* t = "HdLayout_TownMouse";
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    const ScreenLayout l = StandLayout();
    const auto hd = reinterpret_cast<int32_t(__stdcall*)(void*, void*)>(HdSod() + 0x20240);
    HdFields fields;
    std::mt19937 r(6203);
    do RandomGame(r, o, 0);
    while (o.game.towns[0].owner != 0);
    o.world.localPlayer = o.world.watchPlayer = o.world.currentPlayer = o.world.netLocalPlayer = 0;
    o.world.townToView = 0;
    Contexts ctx(o, 0, 0);
    sc::TownManager m(o.world, ctx.tw);
    m.Open();
    g_base = &m.Window();
    alignas(4) uint8_t window[0x80] = {}, manager[0x200] = {};
    const int32_t place[4] = {l.centerX, l.centerY, 800, 600};
    std::memcpy(window + 0x18, place, 16);
    const uint32_t at = U(window);
    std::memcpy(manager + 0x118, &at, 4);
    bool ok = true;
    int outside = 0;
    const int xs[] = {-l.centerX, -1, 0, 1, 400, 799, 800, 801, l.w - l.centerX - 1}, ys[] = {-l.centerY, -1, 0, 300, 599, 600, l.h - l.centerY - 1};
    for (int x : xs)
        for (int y : ys)
            for (int id : {4, 0x200, 1}) {
                int32_t msg[8] = {id, 0, 0, 0, x + l.centerX, y + l.centerY, 0, 0};
                uint32_t regs[12] = {};
                regs[3] = U(manager);
                regs[6] = U(msg);
                const int32_t runs = hd(nullptr, regs);
                const bool moved = id != 1;
                ok &= Same(t, "the window's x", msg[4], moved ? x : x + l.centerX) & Same(t, "the window's y", msg[5], moved ? y : y + l.centerY);
                if (runs == 0) ok &= Same(t, "where HD goes on", regs[8], 0x5d4617);
                if (id != 4) {
                    ok &= Same(t, "only mouse moves are left out", runs, 1);
                    continue;
                }
                Message move;
                move.id = h3::ui::kMsgMouseMove;
                move.mouseX = move.codeX = x, move.mouseY = move.codeY = y;
                m.state.lastHover = -7;  // no widget's: the original's branch stores another
                Access::MainOriginal(m, move);
                ok &= Same(t, "at " + std::to_string(x) + ", " + std::to_string(y), runs, m.state.lastHover != -7);
                outside += runs == 0;
            }
    m.Close();
    g_base = nullptr;
    o.world.netLocalPlayer = -1;
    std::printf("%s: %dx%d, %d places outside\n", t, l.w, l.h, outside);
    CHECK(ok && outside > 0);
}

TEST(HdLayout_TownBars) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (!HiRez()) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const char* t = "HdLayout_TownBars";
    Big big;
    if (!big.o) SKIP("no game data");
    CHECK(big.ok);
    if (!big.ok) return;
    const ScreenLayout& l = big.layout;
    using Bar = sc::ResourceDisplay::HdBar;
    // The call of the display's constructor in: the town, the hall, the castle, the mage guild, the thieves' guild,
    // the overview.
    const struct {
        uint32_t site;
        Bar bar;
        const char* what;
    } sites[] = {{0x5c6967, Bar::kTown, "town"}, {0x5d2c5b, Bar::kTown, "hall"}, {0x5d3a01, Bar::kTown, "castle"},
                 {0x5ceb75, Bar::kNone, "a page without a bar"}, {0x5df23a, Bar::kNone, "a page without a bar"},
                 {0x51f02c, Bar::kOverview, "the overview"}};
    bool ok = true;
    for (const auto& s : sites) {
        std::string at = std::string(s.what) + " ";
        calltrap::Traps traps;
        std::vector<std::unique_ptr<std::array<uint32_t, 0x40>>> memory;
        struct W {
            int id, x, y, w, h;
            std::string picture;
        };
        std::map<uint32_t, W> made;
        std::vector<W> hd;
        int bar[4] = {};
        const auto fresh = [&] {
            memory.push_back(std::make_unique<std::array<uint32_t, 0x40>>());
            return U(memory.back()->data());
        };
        traps.Add(0x617492, 0, Conv::Cdecl, [&](const Call&) { return fresh(); });
        traps.Add(0x5aa650, 0, Conv::Callee, [](const Call& c) { return c.ecx; });
        traps.Add(0x5aa780, 5, Conv::Callee, [&](const Call& c) {
            for (int k = 0; k < 4; ++k) bar[k] = c.I(k);
            return 0u;
        });
        std::string last;
        traps.Add(kGetBitmap816, 0, Conv::Callee, [&](const Call& c) {
            last = Name(c.ecx);
            const uint32_t p = fresh();
            if (const auto* b = big.o->st.ui.GetBitmap816(last.c_str()))
                (*memory.back())[0x24 / 4] = uint32_t(b->pcx.width), (*memory.back())[0x28 / 4] = uint32_t(b->pcx.height);
            return p;
        });
        traps.Add(0x5bc6a0, 11, Conv::Callee, [&](const Call& c) {
            made[c.ecx] = {c.I(7), c.I(0), c.I(1), c.I(2), c.I(3), ""};
            return c.ecx;
        });
        const auto border = [&](const Call& c) {
            made[c.ecx] = {c.I(4), c.I(0), c.I(1), c.I(2), c.I(3), c.I(4) == 1000 ? last : ""};
            return c.ecx;
        };
        traps.Add(0x44fbe0, 6, Conv::Callee, border);
        traps.Add(0x44ffa0, 7, Conv::Callee, border);
        traps.Add(0x4ce6e0, 0, Conv::Callee, [](const Call&) { return 0u; });
        traps.Add(0x4501d0, 1, Conv::Callee, [](const Call&) { return 0u; });
        traps.Add(0x5fed80, 2, Conv::Callee, [](const Call&) { return 0u; });
        traps.Add(0x5aa7b0, 2, Conv::Callee, [&](const Call& c) { return hd.push_back(made[c.A(0)]), 0u; });
        FakeHook hook(traps, nullptr);
        hook.slots[0x34 / 4] = traps.Thunk(1, Conv::Callee, [&](const Call&) { return s.site + 5; });
        std::vector<void*> noop(32, traps.Thunk(0, Conv::Callee, [](const Call&) { return 0u; }));
        alignas(4) uint8_t display[0x100] = {}, parent[0x100] = {};
        reinterpret_cast<void*(__stdcall*)(void*, void*, void*, int)>(HdSod() + kBarHookRva)(&hook, display, parent, s.bar == Bar::kTown && s.site == 0x5c6967 ? 0 : 1);
        h3::ui::Window window(big.o->st.ui, 0, 0, 800, 600, 0);
        sc::ResourceDisplay ours(big.o->world, &window, s.site != 0x5c6967, s.bar);
        ok &= Same(t, at + "x", bar[0], ours.x) & Same(t, at + "y", bar[1], ours.y) & Same(t, at + "width", bar[2], ours.width) &
              Same(t, at + "height", bar[3], ours.height);
        std::vector<const h3::ui::Widget*> mine = {ours.background.get()};
        for (size_t i = 0; i < 7; ++i) mine.push_back(ours.resources[i].get()), mine.push_back(ours.icons[i].get());
        mine.push_back(ours.day.get());
        ok &= Same(t, at + "widgets", long(hd.size()), long(mine.size()));
        for (size_t i = 0; i < hd.size() && i < mine.size(); ++i) {
            const std::string w = at + "widget " + std::to_string(hd[i].id) + " ";
            ok &= Same(t, w + "id", hd[i].id, mine[i]->id) & Same(t, w + "x", hd[i].x, mine[i]->x - ours.x) & Same(t, w + "y", hd[i].y, mine[i]->y - ours.y) &
                  Same(t, w + "width", hd[i].w, mine[i]->width) & Same(t, w + "height", hd[i].h, mine[i]->height);
        }
        if ((s.bar != Bar::kNone || !Large(l)) && !hd.empty())
            ok &= ours.background->image == big.o->st.ui.GetBitmap816(hd[0].picture.c_str());
    }
    std::printf("%s: %dx%d, %d bars\n", t, l.w, l.h, int(std::size(sites)));
    CHECK(ok);
}
