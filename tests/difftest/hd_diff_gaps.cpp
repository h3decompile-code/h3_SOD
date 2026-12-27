// The test ledger's gaps (re/patchmap/hd_test_ledger.csv, re/notes/hd_mod.md "The test ledger"): HD / SoD_SP parts that
// had been looked at only by eye, compared here with the running modules on the HD stand.
//   HdAdv_DimDoorRect   HD's completeDraw HiHook 0x40f350 (HD_SOD 0x01015c50, HD.DimDoor.ShowRect) over random screens
//                       and flags against ours (ui/advmap/adv_draw.cpp DrawDimDoorRect): pixels and the flag after it.
//   HdAdv_Menu          HD's popup menu of the adventure map (HD_SOD 0x0101b490, HD.UI.Ext.AdvMgr bit 1) run over random
//                       clicks against ours (ui/screens/hd_adv_menu.*): screens, the choice's action and the switches.
//   HdSodSp_AiMinimap   SoD_SP's AIMinimap handlers (showHeroesLogo's HiHook 0x4ca440 -> 0x10017770, and 0x100177e0)
//                       in both option states, single player and not, against ours (ui/advmap/adv_radar.cpp).
//   HdSodSp_MapHeroSlots  readHeroData's count of worn slots (0x502b94..0x502ba9 of the image with SoD_SP's LoHook
//                       0x502b9c in it) over header versions and map kinds against ours.
//   HdSodSp_ComputerTurnRadar  HD's whole updateRadar (HD_SOD 0x01016790) on a computer's turn with SoD_SP's hook inside
//                       it (HD_SOD +0x16d56 in its 16-bit part, +0x17e63 in its 32-bit part): the pictures against ours.
//                       The part follows the stand's colour depth (Reference/HD_Stand/game_c1_800x600: 16 bits, game_tc32: 32).
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "difftest/advmap_stand.h"
#include "difftest/call_trap.h"
#include "difftest/h3m_stand.h"
#include "difftest/hd_options.h"
#include "difftest/hd_stand.h"
#include "difftest/screen_stand.h"
#include "difftest/ui_stand.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_map.h"
#include "h3/res/gzip.h"
#include "h3/res/loader.h"
#include "h3/res/overlay.h"
#include "h3/ui/advmap/adv_view.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/hd_pictures.h"
#include "h3/ui/layout.h"
#include "h3/ui/screens/hd_adv_menu.h"
#include "test.h"

namespace {

namespace ui = h3::ui;
using calltrap::Call;
using calltrap::Conv;

// ENG addresses.
constexpr uint32_t kWindowManager = 0x6992d0, kScreenAt = 0x40;
constexpr uint32_t kCompleteDrawEnabled = 0x698a10, kRemoteOn = 0x69959c, kDPlay = 0x69d858, kBypass = 0x696a54;
constexpr uint32_t kDrawGems = 0x40f250;
// HD_SOD.dll.
constexpr uint32_t kVarGetRva = 0x4b30, kVarStoreRva = 0x1167c4, kDimDoorDrawRva = 0x15c50;
constexpr uint32_t kResXRva = 0x1167e0, kResYRva = 0x116ae8, kGrowXRva = 0x116b2c, kGrowYRva = 0x1168a4;

uint8_t* HdSod() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")); }
int32_t* HdVar(const char* name) {
    uint8_t* m = HdSod();
    using Get = int32_t*(__thiscall*)(void*, const char*);
    return reinterpret_cast<Get>(m + kVarGetRva)(*reinterpret_cast<void**>(m + kVarStoreRva), name);
}
template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(static_cast<uintptr_t>(a));
}
template <class T>
T& HdAt(uint32_t rva) {
    return *reinterpret_cast<T*>(HdSod() + rva);
}
uint32_t U(const void* p) { return uint32_t(uintptr_t(p)); }

struct Keep {
    std::vector<std::pair<int32_t*, int32_t>> saved;
    void Set(int32_t* p, int32_t v) { saved.push_back({p, *p}), *p = v; }
    ~Keep() {
        for (auto it = saved.rbegin(); it != saved.rend(); ++it) *it->first = it->second;
    }
};

// The HiHook's original: completeDraw (thiscall, 5 arguments) as a stub; the hook object's slot 0x2c hands it out.
void __fastcall CompleteDrawStub(void*, void*, int, int, int, int, int) { }
void* __fastcall OriginalOf(void*) { return reinterpret_cast<void*>(&CompleteDrawStub); }

}  // namespace

TEST(HdAdv_DimDoorRect) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    // The image's Darken (0x44e2c0) as the 16-bit original: HD.True32's and SoD_SP's hooks on it undone.
    hd::OriginalWith original({0x40f350});
    uistand::PrepareImageDecoders();  // the 565 masks
    std::mt19937 r(0xd1dd);
    struct Size {
        int w, h;
    };
    const Size sizes[] = {{800, 600}, {1024, 768}, {1707, 1067}, {1920, 1080}, {1280, 600}, {800, 720}};
    int bad = 0, drawn = 0, cleared = 0, cases = 0;
    const bool savedShow = h3::mod::HdDimDoorRect();
    const int n = test::Cases(400);
    for (int c = 0; c < n && bad < 6; ++c) {
        const Size sz = sizes[size_t(c) % std::size(sizes)];
        const ui::ScreenLayout l = ui::ScreenLayout::Of(sz.w, sz.h);
        const bool show = r() % 4 != 0, force = r() % 2, enabled = r() % 3 != 0, remote = r() % 3 == 0;
        const bool popup = remote && r() % 2, bypass = r() % 3 == 0;
        std::vector<uint16_t> theirs(size_t(sz.w) * size_t(sz.h));
        for (uint16_t& p : theirs) p = uint16_t(r());
        const std::vector<uint16_t> before = theirs;
        ui::Bitmap16 mine(sz.w, sz.h);
        for (int y = 0; y < sz.h; ++y) std::memcpy(mine.Map(0, y), &before[size_t(y) * size_t(sz.w)], size_t(sz.w) * 2);

        // HD.
        uistand::RefBitmap screen;
        screen.Set(sz.w, sz.h, sz.w * 2, theirs.data());
        std::vector<uint8_t> manager(0x80, 0);
        const uint32_t screenAt = U(screen.raw);
        std::memcpy(&manager[kScreenAt], &screenAt, 4);
        std::vector<uint8_t> handler(0x10, 0), dplay(0x100, 0);
        handler[4] = uint8_t(popup);
        const uint32_t handlerAt = U(handler.data());
        std::memcpy(&dplay[0xf0], &handlerAt, 4);
        int gems = 0;
        {
            Keep keep;
            keep.Set(&At<int32_t>(kWindowManager), int32_t(U(manager.data())));
            keep.Set(&HdAt<int32_t>(kResXRva), sz.w), keep.Set(&HdAt<int32_t>(kResYRva), sz.h);
            keep.Set(&HdAt<int32_t>(kGrowXRva), l.dx), keep.Set(&HdAt<int32_t>(kGrowYRva), l.dy);
            // HD's start-up values of the reach (re/notes/hd_mod.md "Block C1 part 1"): CX - 10, CY - 9.
            keep.Set(HdVar("HD.DimDoor.CX0"), l.viewCX - 10), keep.Set(HdVar("HD.DimDoor.CY0"), l.viewCY - 9);
            keep.Set(HdVar("HD.DimDoor.ShowRect"), show);
            keep.Set(&At<int32_t>(kCompleteDrawEnabled), enabled), keep.Set(&At<int32_t>(kRemoteOn), remote);
            keep.Set(&At<int32_t>(kDPlay), int32_t(U(dplay.data())));
            uint8_t& bypassByte = At<uint8_t>(kBypass);
            const uint8_t savedBypass = bypassByte;
            bypassByte = uint8_t(bypass);
            calltrap::Traps traps;
            traps.Add(kDrawGems, 0, Conv::Callee, [&](const Call&) { return ++gems, 0u; });
            void* vtable[16] = {};
            vtable[0x2c / 4] = reinterpret_cast<void*>(&OriginalOf);
            void* hook[4] = {vtable};
            uint8_t advManager[0x400] = {};
            using Handler = void(__stdcall*)(void*, void*, int, int, int, int, int);
            reinterpret_cast<Handler>(HdSod() + kDimDoorDrawRva)(hook, advManager, 3, 4, 0, force, 1);
            bypassByte = savedBypass;
            // read before Keep restores it
            const int hdShow = *HdVar("HD.DimDoor.ShowRect");
            // Ours.
            h3::ui::advmap::AdvMapSprites sprites{};
            h3::ui::advmap::AdvMapWorld w;
            w.screen = &mine;
            w.sprites = &sprites;
            w.layout = l;
            w.completeDrawEnabled = enabled, w.remoteOn = remote;
            const uint8_t bypassOurs = uint8_t(bypass);
            w.messageBypass = &bypassOurs;
            w.netPopupBlocks = [&] { return popup; };
            h3::mod::HdDimDoorRect() = show;
            h3::ui::advmap::DrawDimDoorRect(w, force);
            const bool ourShow = h3::mod::HdDimDoorRect();
            ++cases;
            const bool changed = theirs != before;
            drawn += changed, cleared += show && !hdShow;
            std::string d;
            int rows = 0;
            for (int y = 0; y < sz.h; ++y)
                rows += std::memcmp(mine.Map(0, y), &theirs[size_t(y) * size_t(sz.w)], size_t(sz.w) * 2) != 0;
            if (rows) d = std::to_string(rows) + " rows differ";
            if (d.empty() && (hdShow != 0) != ourShow) d = "ShowRect " + std::to_string(hdShow) + "/" + std::to_string(ourShow);
            // HD draws the gems again whenever it draws the rectangle; ours (DrawAdventureMapGems) has none to draw here.
            if (d.empty() && (gems != 0) != changed) d = "gems " + std::to_string(gems);
            if (!d.empty() && ++bad)
                test::Fail(__FILE__, __LINE__,
                           "case " + std::to_string(c) + " " + std::to_string(sz.w) + "x" + std::to_string(sz.h) +
                               " show " + std::to_string(show) + " force " + std::to_string(force) + " enabled " +
                               std::to_string(enabled) + " remote " + std::to_string(remote) + " popup " +
                               std::to_string(popup) + " bypass " + std::to_string(bypass) + ": " + d);
        }
    }
    h3::mod::HdDimDoorRect() = savedShow;
    std::printf("HdAdv_DimDoorRect: %d screens, %d darkened, %d times the flag cleared, %d differ\n", cases, drawn, cleared,
                bad);
    CHECK_EQ(bad, 0);
    CHECK(drawn > 20 && cleared > 5);
}

TEST(HdAdv_Menu) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    using h3::ui::Message;
    using Menu = h3::ui::screens::HdAdvMenu;
    constexpr uint32_t kMenuRva = 0x1b490, kMarketRva = 0xca980, kGuildRva = 0xcab00, kReplayRva = 0x49f80,
                       kRecordRva = 0x1ba30;
    constexpr uint32_t kQuickCombat = 0x6987cc, kSaveConfig = 0x50c370, kRedraw = 0x417380, kEventRecords = 0x54d2b0;
    // The buttons' pictures are files of HD's Common folder: HD's loader hooks stay, as in HdAdv_TownPortalWindow.
    constexpr uint32_t kSetPath = 0x55a800, kPathString = 0x69e528;
    const bool pictures = scrstand::Screens::pictures != nullptr;  // (whole pictures: the stage has HD's code and files)
    std::optional<hd::OriginalWith> original;
    if (!pictures) original.emplace(std::vector<uint32_t>{0x55aa10, 0x55b22a, 0x55ca26, 0x619691});
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    const std::string common = hd::HdDir() + "\\_HD3_Data\\Common", noFolder = common + "\\no such folder\\";
    h3::res::FileOverlay overlay;
    for (const char* folder : {"\\Common", "\\Common\\Fix.Cosmetic", "\\Common\\Rus.Fonts", "\\Compability\\#sod_en",
                               "\\Packs\\ExchangeHeroesCastle", "\\Packs\\SoD_SP"})
        overlay.AddFolder(hd::HdDir() + "\\_HD3_Data" + folder);
    struct DiskMode {
        h3::res::ResourceContext& ctx;
        h3::res::ResourceContext saved = ctx;
        uint8_t path[16];
        ~DiskMode() {
            ref::SetRefMode(saved.mode);
            std::memcpy(reinterpret_cast<void*>(uintptr_t(kPathString)), path, 16);
            ctx = saved;
        }
    } disk{s.st.ctx};
    std::memcpy(disk.path, reinterpret_cast<void*>(uintptr_t(kPathString)), 16);
    if (!pictures) {
        std::memset(reinterpret_cast<void*>(uintptr_t(kPathString + 4)), 0, 12);
        ref::CallFast<void>(kSetPath, noFolder.c_str());
        ref::SetRefMode(3);
        s.st.ctx.mode = 3, s.st.ctx.diskPrefix = noFolder, s.st.ctx.overlay = &overlay;
    }
    const int screenW = pictures ? uistand::g_surface.w : 800, screenH = pictures ? uistand::g_surface.h : 600;
    const h3::mod::Options savedOptions = h3::mod::Current();
    const bool savedGrid = h3::mod::HdDrawMapGrid(), savedRect = h3::mod::HdDimDoorRect();
    h3::mod::Current().hd.extAdvMgr = h3::mod::Current().hd.commonFiles = true;
    std::vector<std::string> theirs;
    for (uint32_t rva : {kMarketRva, kGuildRva, kReplayRva, kRecordRva}) {  // the DLL's code is not writable
        DWORD old = 0;
        VirtualProtect(HdSod() + rva, 16, PAGE_EXECUTE_READWRITE, &old);
    }
    calltrap::Traps traps;
    traps.Add(U(HdSod() + kMarketRva), 1, Conv::Callee, [&](const Call& c) { return theirs.push_back("market " + std::to_string(c.I(0))), 0u; });
    traps.Add(U(HdSod() + kGuildRva), 0, Conv::Callee, [&](const Call&) { return theirs.push_back("guild"), 0u; });
    traps.Add(U(HdSod() + kReplayRva), 4, Conv::Callee, [&](const Call&) { return theirs.push_back("replay"), 0u; });
    static uint32_t record[2] = {};
    traps.Add(U(HdSod() + kRecordRva), 2, Conv::Callee, [&](const Call&) { return U(record); });
    traps.Add(kEventRecords, 0, Conv::Callee, [&](const Call&) { return 0u; });
    traps.Add(kSaveConfig, 0, Conv::Cdecl, [&](const Call&) { return theirs.push_back("save config"), 0u; });
    traps.Add(kRedraw, 2, Conv::Callee, [&](const Call& c) {
        return theirs.push_back("redraw " + std::to_string(c.I(0)) + " " + std::to_string(c.I(1))), 0u;
    });
    std::mt19937 r(0x3e4b);
    auto between = [&](int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); };
    int bad = 0, cases = 0, refused = 0;
    int chosen[16] = {};
    const int n = test::Cases(240);
    for (int c = 0; c < n && bad < 6; ++c) {
        const int local = int(r() % 8), current = r() % 3 ? local : int(r() % 8);
        const bool grid = r() % 3 != 0, replay = r() % 3 != 0, gridOn = r() % 2, quick = r() % 2;
        Keep keep;
        keep.Set(HdVar("HD.UI.MapGrid"), grid), keep.Set(HdVar("HD.UI.ReplayOwnTurn"), replay);
        keep.Set(HdVar("HD.DrawMapGrid"), gridOn), keep.Set(HdVar("HD.DimDoor.ShowRect"), 0);
        keep.Set(&At<int32_t>(kQuickCombat), quick);
        // The stand's screen: HD's size too (above 800x600 HD adds the Dimension Door button, as ours does).
        keep.Set(&HdAt<int32_t>(kResXRva), screenW), keep.Set(&HdAt<int32_t>(kResYRva), screenH);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        // The local player is human (game::getLocalPlayerGamePos falls back to the last human otherwise).
        s.game.players[size_t(local)].human = 1;
        s.SetPlayers(local, local, current);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        if (!pictures) {
            std::mt19937 colours(uint32_t(0xc0105 + local));
            for (int i = 0; i < 256; ++i) s.st.playerPalette[size_t(i)] = uint16_t(colours());
            for (auto& b : s.st.playerPalette24) b = uint8_t(colours());
            std::memcpy(s.st.refPlayerPalette + 0x1c, s.st.playerPalette.data(), 0x200);
            std::memcpy(s.st.refPlayerPalette24 + 0x1c, s.st.playerPalette24.data(), 0x300);
        }
        const int px = between(0, screenW - 1), py = between(0, screenH - 1);
        const int x0 = std::min(px, screenW - 0x70), y0 = std::min(py, screenH - 0xf6);
        Message lost;
        lost.id = h3::ui::kMsgMouseMove;
        s.Post(lost);
        for (int i = between(1, 6); i > 0; --i) {
            Message m;
            const int what = int(r() % 10);
            if (what < 6)
                m.mouseX = x0 + between(0x10, 0x58), m.mouseY = y0 + between(0x10, 0xe0);
            else
                m.mouseX = between(0, screenW - 1), m.mouseY = between(0, screenH - 1);
            m.mouseX -= uistand::CanvasX(), m.mouseY -= uistand::CanvasY();  // (the stand counts from the canvas)
            m.codeX = m.mouseX, m.codeY = m.mouseY;
            if (what == 9) {  // the right or the middle button's release closes the menu
                m.id = h3::ui::kMsgHdMouse, m.codeX = r() % 2 ? 0x205 : 0x208;
                s.Post(m);
                continue;
            }
            for (int id : {h3::ui::kMsgMouseMove, h3::ui::kMsgLeftDown, h3::ui::kMsgLeftUp}) m.id = id, s.Post(m);
        }
        {  // HD's menu ignores Esc: the right button's release always ends the script
            Message close;
            close.id = h3::ui::kMsgHdMouse, close.codeX = 0x205;
            s.Post(close);
        }
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        theirs.clear();
        reinterpret_cast<void(__stdcall*)(int, int)>(HdSod() + kMenuRva)(px, py);
        const int hdQuick = At<int32_t>(kQuickCombat), hdGrid = *HdVar("HD.DrawMapGrid"), hdRect = *HdVar("HD.DimDoor.ShowRect");
        uistand::g_clock = clock0;
        s.world.refused = false;
        h3::mod::Current().hd.mapGrid = grid, h3::mod::Current().hd.replayOwnTurn = replay;
        h3::mod::HdDrawMapGrid() = gridOn, h3::mod::HdDimDoorRect() = false;
        int32_t ourQuick = quick;
        std::vector<std::string> ours;
        int choice;
        {
            Menu::Setup setup;
            setup.x = px, setup.y = py, setup.quickCombat = quick, setup.ownTurn = local == current;
            setup.asHd = true;
            choice = Menu(s.world, setup).Run();
        }
        ours.push_back("redraw 1 0");  // the caller's gm.Redraw() (HD: redrawAdvScreen(1, 0))
        h3::ui::screens::HdAdvMenuActions actions;
        actions.marketplace = [&] { ours.push_back("market 0"); };
        actions.thievesGuild = [&] { ours.push_back("guild"); };
        actions.saveConfig = [&] { ours.push_back("save config"); };
        actions.replayOwnTurn = [&] { ours.push_back("replay"); };
        actions.quickCombat = &ourQuick;
        h3::ui::screens::DoHdAdvMenuChoice(choice, actions);
        if (s.Refused()) {
            ++refused;
            continue;
        }
        ++cases, ++chosen[choice < 0 ? 0 : choice];
        std::string d = s.Compare();
        auto join = [](const std::vector<std::string>& v) {
            std::string j;
            for (const std::string& e : v) j += (j.empty() ? "" : "; ") + e;
            return j;
        };
        if (d.empty() && theirs != ours) d = "calls [" + join(theirs) + "] / [" + join(ours) + "]";
        if (d.empty() && hdQuick != ourQuick) d = "quick combat";
        if (d.empty() && (hdGrid != 0) != h3::mod::HdDrawMapGrid()) d = "the grid's switch";
        if (d.empty() && (hdRect != 0) != h3::mod::HdDimDoorRect()) d = "Dimension Door's switch";
        if (!d.empty() && ++bad)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " at " + std::to_string(px) + ", " +
                                               std::to_string(py) + " grid " + std::to_string(grid) + " replay " +
                                               std::to_string(replay) + " own " + std::to_string(local == current) +
                                               " choice " + std::to_string(choice) + ": " + d);
    }
    h3::mod::Current() = savedOptions;
    h3::mod::HdDrawMapGrid() = savedGrid, h3::mod::HdDimDoorRect() = savedRect;
    std::printf("HdAdv_Menu: %d menus (%d not reproduced), closed without a choice %d, marketplace %d, guild %d, quick "
                "combat %d, replay %d, grid %d; %d differ\n",
                cases, refused, chosen[0], chosen[10], chosen[11], chosen[13], chosen[14], chosen[15], bad);
    CHECK_EQ(bad, 0);
    CHECK(cases > 40 && chosen[10] && chosen[13] && chosen[15]);
}

// SoD_SP's AIMinimap: game::showHeroesLogo's HiHook (handler 0x10017770, stdcall(hook, this)) calls the original only in
// a network game or with the option off; its other handler 0x100177e0 (stdcall(hook, context)) sets the context's
// first dword (the radar's "human" term) to 1 in single player with the option on. Ours: RadarInComputerTurn, and
// ShowHeroesLogo going on to the logo or not.
TEST(HdSodSp_AiMinimap) {
    uint8_t* dll = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
    if (!dll) SKIP("SoD_SP.dll not loaded");
    constexpr uint32_t kLogoHandlerRva = 0x17770, kRadarHandlerRva = 0x177e0, kOptionRva = 0x66688 + 0x1d;
    constexpr uint32_t kIsMultiplayer = 0x4ce950;
    hd::OriginalWith original({});
    calltrap::Traps traps;
    bool multiplayer = false;
    hdopt::OwnMode mode;
    traps.Add(kIsMultiplayer, 0, Conv::Callee, [&](const Call&) { return uint32_t(multiplayer); });
    int originals = 0;
    void* originalLogo = traps.Thunk(0, Conv::Callee, [&](const Call&) { return ++originals, 0u; });
    void* getDefault = traps.Thunk(1, Conv::Callee, [&](const Call&) { return U(originalLogo); });
    void* vtable[16] = {};
    vtable[0x2c / 4] = getDefault;
    const h3::mod::Options saved = h3::mod::Current();
    const bool savedMp = h3::mod::Multiplayer();
    const uint8_t savedByte = dll[kOptionRva];
    int bad = 0, cases = 0, skipped = 0;
    for (int option = 0; option < 2; ++option)
        for (int mp = 0; mp < 2; ++mp)
            for (int human = 0; human < 2; ++human) {
                dll[kOptionRva] = uint8_t(option), multiplayer = mp != 0;
                void* hook[16] = {vtable};
                originals = 0;
                reinterpret_cast<void(__stdcall*)(void*, void*)>(dll + kLogoHandlerRva)(hook, nullptr);
                uint32_t context[9] = {uint32_t(human)};
                const int ret = reinterpret_cast<int(__stdcall*)(void*, uint32_t*)>(dll + kRadarHandlerRva)(hook, context);
                h3::mod::Current().sodsp.loaded = true, h3::mod::Current().sodsp.aiMinimap = option != 0;
                h3::mod::Multiplayer() = mp != 0;
                h3::ui::advmap::AdvMapView view;
                h3::ui::advmap::AdvMapWorld world;  // no resources: going on to the logo counts an undefined read
                h3::ui::advmap::ShowHeroesLogo(view, world);
                const bool ourLogo = view.heroLogoShowing != 0;
                const bool ourHuman = human != 0 || h3::ui::advmap::RadarInComputerTurn();
                ++cases, skipped += ourLogo ? 0 : 1;
                if (ourLogo != (originals == 1) || ourHuman != (context[0] != 0) || ret != 1) {
                    ++bad;
                    test::Fail(__FILE__, __LINE__, "option " + std::to_string(option) + " multiplayer " + std::to_string(mp) +
                                                       " human " + std::to_string(human) + ": logo " +
                                                       std::to_string(originals) + " vs " + std::to_string(ourLogo) +
                                                       ", radar " + std::to_string(context[0]) + " vs " + std::to_string(ourHuman));
                }
            }
    dll[kOptionRva] = savedByte;
    h3::mod::Current() = saved;
    h3::mod::Multiplayer() = savedMp;
    std::printf("HdSodSp_AiMinimap: %d states, the logo skipped in %d; %d differ\n", cases, skipped, bad);
    CHECK_EQ(bad, 0);
    CHECK_EQ(skipped, 2);
}

namespace {
// HD's own pictures as the game loads them.
std::unique_ptr<h3::ui::HdPictures> MakePictures() {
    static h3::res::ResourceCache cache;
    static h3::res::ResourceContext ctx;
    static h3::res::FileOverlay files;
    static h3::res::LodSet lods;
    files.AddFolder(hd::HdDir() + "\\_HD3_Data\\Common");
    lods.Open(test::OriginalDir() + "/Data");
    ctx.lods = &lods, ctx.mode = 3, ctx.cache = &cache, ctx.overlay = &files;
    bool& on = h3::mod::Current().hd.commonFiles;
    const bool saved = on;
    on = true;
    std::unique_ptr<h3::ui::HdPictures> pictures = h3::ui::HdPictures::Make(ctx, h3::ui::ScreenLayout::Of(800, 600));
    on = saved;
    return pictures;
}
}  // namespace

TEST(HdSodSp_ComputerTurnRadar) {
    using namespace h3::ui::advmap;
    uint8_t* dll = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
    if (!dll || !HdSod()) SKIP("HD_SOD.dll or SoD_SP.dll not loaded");
    constexpr uint32_t kOptionRva = 0x66688 + 0x1d, kHook16Rva = 0x16d56, kHook32Rva = 0x17e63, kRadar = 0x412ba0, kLogo = 0x4ca440,
                       kPixelBytes = 0x5fa22b, kIsMultiplayer = 0x4ce950, kWidePalette = 0x218;
    constexpr int kW = 800, kH = 600;
    const bool deep = At<uint8_t>(kPixelBytes) == 4;
    // SoD_SP's hook is inside HD's function: a jump there.
    CHECK_EQ(int(HdSod()[deep ? kHook32Rva : kHook16Rva]), 0xe9);
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(test::OriginalDir());
    if (maps.empty()) SKIP("no maps");
    std::vector<uint32_t> keep = {kRadar, kLogo};
    if (deep)
        for (uint32_t site : hd::True32Injections()) keep.push_back(site);
    hd::OriginalWith original(keep);
    if (At<uint8_t>(kRadar) != 0xe9) SKIP("HD's radar is not installed on this stand");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    advstand::Stand as(s);
    CHECK(as.Ok());
    // The surface HD's radar is put together on and its frame, made at the game's start, which the stand does not pass.
    constexpr uint32_t kRadarSurfaceRva = 0x116af0, kRadarFrameRva = 0x1dba0;
    uistand::PrepareImageDecoders();
    if (!HdAt<void*>(kRadarSurfaceRva)) reinterpret_cast<void(__cdecl*)()>(HdSod() + kRadarFrameRva)();
    CHECK(HdAt<void*>(kRadarSurfaceRva) != nullptr);
    Keep keepSize;  // the frame's size follows HD's resolution; ours is the 800x600 screen
    keepSize.Set(&HdAt<int32_t>(kResXRva), kW), keepSize.Set(&HdAt<int32_t>(kResYRva), kH);
    calltrap::Traps traps;
    bool multiplayer = false;
    hdopt::OwnMode mode;
    traps.Add(kIsMultiplayer, 0, Conv::Callee, [&](const Call&) { return uint32_t(multiplayer); });
    const h3::mod::Options saved = h3::mod::Current();
    const bool savedMp = h3::mod::Multiplayer();
    const uint8_t savedByte = dll[kOptionRva];
    h3::mod::Current().sodsp.loaded = true;
    const size_t bytes = deep ? 4 : 2;
    std::vector<uint8_t> theirs(size_t(kW) * kH * bytes), mine(theirs.size());
    as.refBitmap.Set(kW, kH, int(kW * bytes), reinterpret_cast<uint16_t*>(theirs.data()));
    as.myBitmap->ReferenceBytes(kW, kH, int(kW * bytes), mine.data(), deep);
    h3::map::NewMapGame game;
    std::vector<uint16_t> route;
    const std::unique_ptr<h3::ui::HdPictures> pictures = MakePictures();
    CHECK(pictures && pictures->HasRadarFrame());
    std::string sizes;
    int bad = 0, radars = 0, drawnForComputer = 0, coveredForComputer = 0, mapsRun = 0;
    std::mt19937 r(0x16790);
    for (size_t mi = 0; mi < maps.size() && mapsRun < 6 && bad < 6; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan) continue;
        ++mapsRun;
        as.BindMap(game);
        AdvMapWorld& w = as.world;
        w.hd = pictures.get();
        sizes += " " + std::to_string(w.mapWidth);
        const int levels = game.map.map.body.underground ? 2 : 1;
        // The four kinds only HD draws dark are rare on maps: some of the impassable cells become them, on both sides.
        constexpr size_t kMapOfAdv = 0x5c, kCellsOfMap = 0xd0, kCellSize = 0x26, kTypeOfCell = 0x1e;
        constexpr int16_t kHdDark[] = {147, 161, 191, 205};
        constexpr int kPassable = 0x40, kTrigger = 0x1000;
        uint8_t* const imageCells = At<uint8_t*>(At<uint32_t>(uint32_t(uintptr_t(s.adv.data())) + kMapOfAdv) + kCellsOfMap);
        std::vector<h3::map::MapCell>& cells = game.map.map.body.cells;
        for (size_t i = 0; i < cells.size(); ++i) {
            int16_t type;
            std::memcpy(&type, imageCells + i * kCellSize + kTypeOfCell, 2);
            if (type != int16_t(cells[i].objectType)) {
                CHECK_EQ(int(type), int(cells[i].objectType));
                break;
            }
            if (cells[i].flags & (kPassable | kTrigger) || r() % 4) continue;
            type = kHdDark[r() % std::size(kHdDark)];
            cells[i].objectType = decltype(cells[i].objectType)(type);
            std::memcpy(imageCells + i * kCellSize + kTypeOfCell, &type, 2);
        }
        for (int c = 0; c < 24 && bad < 6; ++c) {
            AdvMapView v;
            v.radarOrigin = Point::Make(int(r() % uint32_t(w.mapWidth)) - 9, int(r() % uint32_t(w.mapHeight)) - 8, int(r() % uint32_t(levels)));
            v.routeArray = route.data(), v.routeCount = 0;
            v.heroLogoShowing = r() % 3 == 0;
            const int player = int(r() % 8);
            const bool human = r() % 4 == 0, option = r() % 3 != 0;
            multiplayer = r() % 6 == 0;
            w.localPlayer = player, w.currentHero = w.localHero = -1;
            w.currentPlayerHuman = human;
            w.visibilityBit = r() % 3 == 0 ? uint8_t(r()) : uint8_t(1u << (r() % 8));
            as.WriteWorld(w);
            uint8_t* record = nmtest::PlayerAt(s.ls->g, player);
            nmtest::Put32(record + 4, uint32_t(-1));
            constexpr size_t kHuman = 0xe2;
            const uint8_t humanWas = record[kHuman];
            record[kHuman] = human;
            uistand::At<uint32_t>(advstand::g::kCurrentPlayer) = uint32_t(uintptr_t(record));
            dll[kOptionRva] = option;
            h3::mod::Current().sodsp.aiMinimap = option, h3::mod::Multiplayer() = multiplayer;
            as.Reset(uint32_t(r()));
            for (uint32_t& p : as.palette.deep) p = 0xff000000u | (uint32_t(r()) & 0xffffff);
            void* const wide = as.palette.deep.data();
            if (deep) std::memcpy(as.refPalette + kWidePalette, &wide, 4);
            for (size_t i = 0; i < theirs.size(); ++i) theirs[i] = mine[i] = uint8_t(r());
            const std::vector<uint8_t> before = theirs;
            const bool update = r() % 2;
            AdvMapView ours = v;
            UpdateRadar(ours, w, v.radarOrigin, update, false, false, false, false);
            as.WriteView(v);
            const uint32_t point = (uint32_t(v.radarOrigin.x) & 0x3ff) | (uint32_t(v.radarOrigin.y) & 0x3ff) << 16 |
                                   (uint32_t(v.radarOrigin.z) & 0xf) << 26;
            ref::CallThis<void>(advstand::g::kUpdateRadar, static_cast<void*>(s.adv.data()), point, int(update), 0, 0, 0, 0);
            record[kHuman] = humanWas;
            AdvMapView image = v;
            as.ReadView(image);
            ++radars;

            const bool stays = option && !multiplayer;
            if (!human) (stays ? drawnForComputer : coveredForComputer) += theirs != before;
            std::string d;
            int differ = 0;
            for (size_t i = 0; i < theirs.size(); i += bytes) {
                const size_t compared = deep ? 3 : 2;  // not the unused fourth byte
                if (std::memcmp(&theirs[i], &mine[i], compared) == 0) continue;
                if (!differ++)
                    d = "pixel (" + std::to_string(i / bytes % kW) + ", " + std::to_string(i / bytes / kW) + ")";
            }
            if (differ) d += ", " + std::to_string(differ) + " differ";
            else if (image.heroLogoShowing != ours.heroLogoShowing) d = "the logo's flag";
            if (!d.empty() && ++bad)
                test::Fail(__FILE__, __LINE__, name + " case " + std::to_string(c) + (human ? " human" : " computer") +
                                                   (option ? " option" : "") + (multiplayer ? " multiplayer" : "") + ": " + d);
        }
    }
    dll[kOptionRva] = savedByte;
    h3::mod::Current() = saved, h3::mod::Multiplayer() = savedMp;
    std::printf("HdSodSp_ComputerTurnRadar: %d bits, %d maps (sizes%s), %d radars, on the computer's turn %d drawn, %d covered, %d differ\n",
                deep ? 32 : 16, mapsRun, sizes.c_str(), radars, drawnForComputer, coveredForComputer, bad);
    CHECK_EQ(bad, 0);
    CHECK(drawnForComputer > 10 && coveredForComputer > 5);
}

namespace {
constexpr uint32_t kSlotsFrom = 0x502b94, kSlotsTo = 0x502bad;
uint32_t g_slots = 0, g_slotsEsp = 0, g_slotsFrom = kSlotsFrom;
__declspec(naked) void SlotsDone() {
    __asm {
        mov g_slots, eax
        mov esp, g_slotsEsp
        popad
        ret
    }
}
__declspec(naked) void RunSlots() {
    __asm {
        pushad
        mov g_slotsEsp, esp
        jmp g_slotsFrom
    }
}
}  // namespace

TEST(HdSodSp_MapHeroSlots) {
    if (!GetModuleHandleA("SoD_SP.dll")) SKIP("SoD_SP.dll not loaded");
    constexpr uint32_t kGame = 0x699538, kVersion = 0x1f86c, kKind = 0x1f698, kSite = 0x502b9c;
    CHECK_EQ(int(At<uint8_t>(kSite)), 0xe9);  // SoD_SP's hook stands there
    hd::OriginalWith original({kSite});
    const uistand::BytePatch back(kSlotsTo, uistand::Jump(kSlotsTo, reinterpret_cast<void*>(&SlotsDone)));
    std::vector<uint8_t> game(0x20000, 0);
    const uint32_t gameWas = At<uint32_t>(kGame);
    const h3::mod::Options saved = h3::mod::Current();
    h3::mod::Current().sodsp.loaded = true;
    At<uint32_t>(kGame) = uint32_t(uintptr_t(game.data()));
    int bad = 0, byKind = 0;
    for (int32_t version : {0x0e, 0x15, 0x1c, 0x1f, 0x33})
        for (int32_t kind : {-1, 0, 1, 2, 3, 0x0e, 0x1c, 0x1e, 0x1f, 0x20, 0x11f, 0x7fffffff}) {
            std::memcpy(&game[kVersion], &version, 4), std::memcpy(&game[kKind], &kind, 4);
            RunSlots();
            const uint32_t ours = version == 0x1c || h3::mod::SodSpAllWornSlots(kind) ? 19 : 18;
            bad += g_slots != ours;
            byKind += g_slots == 19 && version != 0x1c;
        }
    At<uint32_t>(kGame) = gameWas;
    h3::mod::Current() = saved;
    std::printf("HdSodSp_MapHeroSlots: %d differ, %d times 19 slots by the map kind\n", bad, byKind);
    CHECK_EQ(bad, 0);
    CHECK_EQ(byKind, 4);
}
