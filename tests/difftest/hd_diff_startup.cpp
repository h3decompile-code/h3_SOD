// The game's start, its DirectDraw surfaces and oldmain's own drawing with HD Mod's code in the image (re/notes/hd_mod.md
// "Menus, start-up and single rows"). Run by themselves, once per stand copy, like the other HdPicture_ tests:
//   HdPicture_System    WinMain's window, the saved window place, ddInitGraphics, ddRestoreFrontBuffer and the switch of
//                       the full screen: every size that reaches Windows or DirectDraw against our surface's.
//   HdPicture_Manager   heroWindowManager::open and updateScreen, heroWindow::centerWindow, and leaving a battle for a
//                       command of the main menu (0x4f0506).
//   HdPicture_OldMain   the pictures and updates oldmain and its inlined functions make themselves.
#include <windows.h>
#undef DialogBox

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "app/gpu_layout.h"
#include "difftest/call_trap.h"
#include "difftest/hd_options.h"
#include "difftest/hd_picture.h"
#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/ui/screens/hd_quest_log.h"
#include "h3/mod/sodsp_state.h"
#include "h3/adv/adv_spells.h"
#include "h3/res/loader.h"
#include "h3/res/lod.h"
#include "h3/rmg/generator.h"
#include "h3/ui/advmap/adv_cells.h"
#include "h3/ui/layout.h"
#include "h3/ui/menu/progress_bar.h"
#include "h3/ui/sodsp_frames.h"
#include "h3/ui/sprite.h"
#include "h3/ui/window.h"
#include "test.h"

namespace {

using calltrap::Call;
using calltrap::Conv;
using Log = std::vector<std::string>;

uint32_t& Word(uint32_t at) { return *reinterpret_cast<uint32_t*>(uintptr_t(at)); }
uint32_t U(const void* p) { return uint32_t(uintptr_t(p)); }
std::string N(long long v) { return std::to_string(v); }

// Globals and import slots of the image, put back when the scope ends.
class Slots {
public:
    ~Slots() {
        while (!saved_.empty()) saved_.pop_back();
    }
    void Set(uint32_t at, uint32_t value) {
        std::vector<uint8_t> b(4);
        std::memcpy(b.data(), &value, 4);
        saved_.push_back(std::make_unique<uistand::BytePatch>(at, b));
    }

private:
    std::vector<std::unique_ptr<uistand::BytePatch>> saved_;
};

// A piece of a function of the image, run as it stands there: from `from` with the registers and a frame given, until
// it reaches `to`.
struct Registers {
    uint32_t eax = 0, ebx = 0, ecx = 0, edx = 0, esi = 0, edi = 0;
};
uint32_t g_from, g_stack, g_frame;
Registers g_registers;
__declspec(naked) void PieceEnd() {
    __asm {
        mov g_registers.eax, eax
        mov g_registers.esi, esi
        mov g_registers.edi, edi
        mov esp, g_stack
        popad
        ret
    }
}
__declspec(naked) void PieceStart() {
    __asm {
        pushad
        mov g_stack, esp
        mov ebp, g_frame
        mov eax, g_registers.eax
        mov ebx, g_registers.ebx
        mov ecx, g_registers.ecx
        mov edx, g_registers.edx
        mov esi, g_registers.esi
        mov edi, g_registers.edi
        jmp g_from
    }
}
alignas(16) uint8_t g_locals[0x1000];
constexpr size_t kFrameAt = 0xc00;  // ebp: the locals below it, the arguments above
uint32_t RunPiece(uint32_t from, uint32_t to, const Registers& r) {
    const uistand::BytePatch stop(to, uistand::Jump(to, reinterpret_cast<const void*>(&PieceEnd)));
    g_from = from, g_registers = r, g_frame = U(g_locals + kFrameAt);
    PieceStart();
    return g_registers.eax;
}

bool SameLog(const std::string& what, const Log& hd, const Log& ours) {
    if (hd == ours) return true;
    std::printf("  %s:\n", what.c_str());
    for (size_t i = 0; i < std::max(hd.size(), ours.size()); ++i)
        std::printf("    %s | %s\n", i < hd.size() ? hd[i].c_str() : "-", i < ours.size() ? ours[i].c_str() : "-");
    return false;
}

#define START_STAGE(name)                                               \
    hdpicture::Stage::Setup setup;                                      \
    setup.plain = true;                                                 \
    setup.soundManager = true;                                          \
    setup.without = "HD.MCR"; /* its output's hooks share HD.SoD's calls */ \
    hdpicture::Stage stage(name, hdpicture::Mods::kHd, setup);          \
    if (!stage.Problem().empty()) SKIP(stage.Problem());                \
    bool ok = true

// --- the start and DirectDraw ---

namespace dd {
constexpr uint32_t kDirectDraw = 0x6aad20, kPrimary = 0x6aad24, kBack = 0x6aad28, kClipper = 0x6aad38, kBusy = 0x6aad1c;
constexpr uint32_t kFullScreen = 0x698808, kWindow = 0x699650, kDesktopBpp = 0x68c8c0, kDesktopW = 0x68c8c4, kDesktopH = 0x68c8c8;
constexpr uint32_t kCreateThunk = 0x603ac2, kError = 0x600ca0, kWindowManager = 0x6992d0, kMouse = 0x6992b0;
constexpr uint32_t kInit = 0x601ab0, kRestoreFront = 0x600980, kSetFull = 0x601f60, kSwitch = 0x601fc0;
constexpr uint32_t kUpdateScreen = 0x603190, kGrab = 0x44e0c0, kDraw = 0x44df80;
constexpr uint32_t kSetMapSurface = 0x44df20;  // Bitmap16Bit::reference(w, h, pitch, pixels)
constexpr uint32_t kDescW = 12, kDescH = 8, kDescCaps = 0x68, kPrimaryCaps = 0x200;
}  // namespace dd

// DirectDraw as the image sees it: every interface call logged with what our side has a counterpart for.
class FakeDirectDraw {
public:
    FakeDirectDraw(calltrap::Traps& traps, Log& log) : log_(log) {
        void* nothing[8];
        for (int n = 1; n < 8; ++n) nothing[n] = traps.Thunk(n, Conv::Callee, [](const Call&) { return 0u; });
        for (void*& v : draw_) v = nothing[1];
        for (void*& v : surface_) v = nothing[1];
        draw_[4] = traps.Thunk(4, Conv::Callee, [this](const Call& c) { return Out(c.A(2)); });  // CreateClipper
        draw_[6] = traps.Thunk(4, Conv::Callee, [this](const Call& c) {                          // CreateSurface
            const auto field = [&](uint32_t at) { return Word(c.A(1) + at); };
            if (field(dd::kDescCaps) & dd::kPrimaryCaps) log_.push_back("primary surface");
            else log_.push_back("surface " + N(field(dd::kDescW)) + "x" + N(field(dd::kDescH)));
            return Out(c.A(2));
        });
        draw_[19] = nothing[1];  // RestoreDisplayMode
        draw_[20] = nothing[3];  // SetCooperativeLevel
        draw_[21] = traps.Thunk(4, Conv::Callee, [this](const Call& c) {  // SetDisplayMode
            log_.push_back("mode " + N(c.I(1)) + "x" + N(c.I(2)));
            return 0u;
        });
        surface_[8] = nothing[3];   // IDirectDrawClipper::SetHWnd
        surface_[21] = nothing[2];  // GetPixelFormat
        surface_[25] = traps.Thunk(5, Conv::Callee, [](const Call& c) {  // Lock
            Word(c.A(2) + 0x24) = 0, Word(c.A(2) + 0x10) = 0;
            return 0u;
        });
        surface_[27] = nothing[1];  // Restore
        surface_[28] = nothing[2];  // SetClipper
        surface_[29] = nothing[3];  // SetColorKey
    }
    uint32_t Draw() const { return U(drawObject_); }
    uint32_t Surface() const { return U(surfaceObject_); }

private:
    uint32_t Out(uint32_t at) {
        Word(at) = Surface();
        return 0;
    }
    Log& log_;
    void *draw_[40], *surface_[40];
    void *drawObject_[1] = {draw_}, *surfaceObject_[1] = {surface_};
};

std::string OurSurface() { return N(h3::ui::Layout().w) + "x" + N(h3::ui::Layout().h); }
// The client area Platform::FitWindow asks for a surface of this size, on a monitor with room for it.
std::string OurClient() {
    constexpr int kRoom = 10000;
    app::OutputSettings settings;
    app::TakeGameSize(settings, {h3::ui::Layout().w, h3::ui::Layout().h}, {{kRoom, kRoom}, {kRoom, kRoom}});
    const app::Size s = app::WindowClient(settings.window, {kRoom, kRoom});
    return N(s.w) + "x" + N(s.h);
}
}  // namespace

TEST(HdPicture_System) {
    START_STAGE("System");
    uistand::Session session;
    h3::ui::SetLayout(uistand::g_surface.w, uistand::g_surface.h);
    h3::ui::SetHdLayout(true);
    const std::string surface = OurSurface(), client = OurClient();
    calltrap::Traps traps;
    Log log;
    FakeDirectDraw fake(traps, log);
    Slots slots;
    alignas(4) uint8_t manager[0x80] = {}, mouse[0x80] = {}, bitmap[0x38] = {};
    const uint32_t screen = U(bitmap);
    std::memcpy(manager + 0x40, &screen, 4);
    for (const auto& [at, value] : std::vector<std::pair<uint32_t, uint32_t>>{
             {dd::kWindowManager, U(manager)}, {dd::kMouse, U(mouse)}, {dd::kDirectDraw, fake.Draw()}, {dd::kPrimary, fake.Surface()},
             {dd::kBack, 0}, {dd::kClipper, 0}, {dd::kBusy, 0}, {dd::kFullScreen, 0}, {dd::kWindow, 0x1234},
             {dd::kDesktopBpp, 32}, {dd::kDesktopW, 5000}, {dd::kDesktopH, 4000}, {0x68c8b0, 0}, {0x68c8b4, 0}, {0x68c8b8, 0},
             {0x6aad2c, 0}, {0x6aad30, 0}, {0x6aad34, 0}, {0x69fed8, 0}, {0x698a4c, 0}, {0x698a24, 0}, {0x698800, 0}, {0x698804, 0},
             {0x694db0, 0}, {0x694db4, 0}, {0x694db8, 0}, {0x6995d0, 0}})
        slots.Set(at, value);
    // The system's calls.
    const auto import = [&](uint32_t slot, int args, std::function<uint32_t(const Call&)> fn) {
        slots.Set(slot, U(traps.Thunk(args, Conv::Callee, std::move(fn))));
    };
    int bpp = 32;
    const auto adjust = [&](const Call& c) {
        const uint32_t r = c.A(0);
        log.push_back("client " + N(int(Word(r + 8) - Word(r))) + "x" + N(int(Word(r + 12) - Word(r + 4))) +
                      (c.A(1) & WS_CAPTION ? " window" : " popup"));
        return 1u;
    };
    import(0x63a270, 3, adjust), import(0x63a2e4, 4, adjust);  // AdjustWindowRect, AdjustWindowRectEx
    import(0x63a274, 12, [&](const Call& c) {                  // CreateWindowExA
        log.push_back("window " + N(c.I(6)) + "x" + N(c.I(7)));
        return 0u;
    });
    import(0x63a2dc, 6, [&](const Call& c) {  // MoveWindow
        log.push_back("move " + N(c.I(3)) + "x" + N(c.I(4)));
        return 1u;
    });
    import(0x63a2ec, 1, [](const Call&) { return 1u; });  // GetDC
    import(0x63a2f0, 2, [](const Call&) { return 1u; });  // ReleaseDC
    import(0x63a030, 2, [&](const Call& c) { return c.I(1) == BITSPIXEL ? uint32_t(bpp) : c.I(1) == HORZRES ? 5000u : 4000u; });
    import(0x63a2e8, 3, [](const Call&) { return 0u; });  // SetWindowLongA
    import(0x63a308, 2, [](const Call&) { return 1u; });  // ScreenToClient
    import(0x63a29c, 3, [](const Call&) { return 1u; });  // OffsetRect
    import(0x63a0a8, 1, [](const Call&) { return 0u; });  // Sleep
    // The game's own functions on the way that have no size in them.
    traps.Add(dd::kCreateThunk, 3, Conv::Callee, [&](const Call& c) {
        Word(c.A(1)) = fake.Draw();
        return 0u;
    });
    traps.Add(dd::kError, 1, Conv::Callee, [&](const Call&) {
        log.push_back("a DirectDraw error");
        return 0u;
    });
    for (const auto& [at, args] : std::vector<std::pair<uint32_t, int>>{{dd::kSetMapSurface, 4}, {0x55a8f0, 1}, {0x598d40, 1}, {0x4f8810, 0},
                                                                        {0x597aa0, 0}, {0x597b50, 0}, {0x5974f0, 0}, {0x44de00, 1},
                                                                        {0x55a070, 0}, {0x50ce70, 0}, {0x50dab0, 1}, {0x50c370, 0},
                                                                        {0x50cf90, 1}, {0x4f3d20, 0}})
        traps.Add(at, args, Conv::Callee, [](const Call&) { return 0u; });
    std::vector<std::array<int, 2>> bitmaps;
    // Bitmap16Bit's copies of the screen while the surfaces are made again.
    traps.Add(dd::kGrab, 6, Conv::Callee, [&](const Call& c) {
        log.push_back("keep " + N(Word(c.ecx + 0x24)) + "x" + N(Word(c.ecx + 0x28)));
        return 0u;
    });
    traps.Add(dd::kDraw, 11, Conv::Callee, [&](const Call& c) {
        log.push_back("back " + N(c.I(2)) + "x" + N(c.I(3)));
        return 0u;
    });
    const auto check = [&](const std::string& what, const Log& ours) {
        ok &= SameLog(what, log, ours);
        log.clear();
    };

    // ddInitGraphics: the screen's mode, the primary and the back surface (our Platform::MakeSurfaces' buffers; we never
    // change the monitor's mode: the size asked for is the surface's).
    Word(dd::kFullScreen) = 1;
    ref::CallCdecl<void>(dd::kInit);
    check("ddInitGraphics, full screen", {"mode " + surface, "primary surface", "surface " + surface, "surface 64x64", "surface 64x64", "surface 128x128"});
    Word(dd::kFullScreen) = 0, Word(dd::kClipper) = 0;
    ref::CallCdecl<void>(dd::kInit);
    check("ddInitGraphics, a window", {"primary surface", "surface " + surface, "surface 64x64", "surface 64x64", "surface 128x128"});

    // ddRestoreFrontBuffer: in the full screen, and in a window whose desktop's colours have changed (it then takes the
    // whole screen) or not. HD.True32's three patches of its colour depth take the desktop's own for the game's.
    alignas(4) int32_t rect[4] = {};
    Word(dd::kFullScreen) = 1;
    ref::CallFast<void>(dd::kRestoreFront, static_cast<void*>(rect));
    check("ddRestoreFrontBuffer, full screen", {"mode " + surface});
    const int depth = uistand::g_surface.deep ? 32 : 16;
    Word(dd::kFullScreen) = 0, bpp = 48 - depth, Word(dd::kClipper) = fake.Surface();
    ref::CallFast<void>(dd::kRestoreFront, static_cast<void*>(rect));
    check("ddRestoreFrontBuffer, another desktop", {"mode " + surface, "primary surface"});

    // setFullScreenStatus with the switch itself: out of the window and back.
    traps.Add(dd::kUpdateScreen, 4, Conv::Callee, [&](const Call& c) {
        log.push_back("update " + N(c.I(0)) + " " + N(c.I(1)) + " " + N(c.I(2)) + "x" + N(c.I(3)));
        return 0u;
    });
    bpp = depth;
    for (const int full : {1, 0}) {
        Word(dd::kDirectDraw) = fake.Draw(), Word(dd::kPrimary) = fake.Surface(), Word(dd::kClipper) = 0, Word(dd::kFullScreen) = uint32_t(!full);
        ref::CallFast<int>(dd::kSetFull, full);
        Log ours = {"keep " + surface};
        if (full) ours.push_back("mode " + surface);
        for (const std::string& s : {std::string("primary surface"), "surface " + surface, std::string("surface 64x64"), std::string("surface 64x64"),
                                     std::string("surface 128x128"), "back " + surface})
            ours.push_back(s);
        if (!full) ours.push_back("client " + client + " window"), ours.push_back("move " + client);
        ours.push_back("update 0 0 " + surface);
        check(full ? "setFullScreenStatus(1)" : "setFullScreenStatus(0)", ours);
    }

    // WinMain from earlySetup on. The game's own colours on the desktop: HD starts in a window whatever the preferences
    // say unless the monitor has a mode of the surface's size (0x0100c360). Ours starts in the display mode of its own
    // output (h3/render, the decision of 2026-11-18): the client area is compared.
    bool monitorMode = false;
    DEVMODEA mode = {};
    mode.dmSize = sizeof mode;
    for (DWORD i = 0; EnumDisplaySettingsA(nullptr, i, &mode); ++i)
        monitorMode |= int(mode.dmPelsWidth) == uistand::g_surface.w && int(mode.dmPelsHeight) == uistand::g_surface.h;
    traps.Add(0x4edce0, 0, Conv::Callee, [](const Call&) { return 1u; });
    const int32_t* hdBpp = hdopt::HdVariable("HD.BPP");
    for (const uint32_t wasFull : {0u, 1u}) {
        Word(dd::kFullScreen) = wasFull, Word(dd::kDesktopBpp) = hdBpp ? uint32_t(*hdBpp) : uint32_t(depth);
        uint32_t* arguments = reinterpret_cast<uint32_t*>(g_locals + kFrameAt);
        arguments[2] = 0, arguments[3] = 1;  // hInstance; an earlier instance: no window class is made
        RunPiece(0x4f812e, 0x4f8284, Registers{});
        check("WinMain, the preferences' full screen " + N(wasFull), {"client " + client + (wasFull && monitorMode ? " popup" : " window"), "window " + client});
    }

    // readPrefsFromRegistry's last lines: the saved place moved until the window is on the desktop.
    std::mt19937 r(24121);
    for (int k = 0; k < 200; ++k) {
        const int w = 800 + int(r() % 4000), h = 600 + int(r() % 2600);
        const int x = int(r() % 6000) - 500, y = int(r() % 5000) - 500;
        Word(dd::kDesktopW) = uint32_t(w), Word(dd::kDesktopH) = uint32_t(h), Word(0x698800) = uint32_t(x), Word(0x698804) = uint32_t(y);
        RunPiece(0x50bf57, 0x50bfbb, Registers{});
        const int left = std::max(0, std::min(x, w - h3::ui::Layout().w)), top = std::max(0, std::min(y, h - h3::ui::Layout().h));
        ok &= SameLog("the window's place on " + N(w) + "x" + N(h), {N(int(Word(0x698800))), N(int(Word(0x698804)))}, {N(left), N(top)});
        if (!ok) break;
    }
    std::printf("  HdPicture_System %s: the client area %s\n", hdpicture::StandName().c_str(), client.c_str());
    CHECK(ok);
}

// --- the window manager and oldmain ---

namespace {

// The two sides' surfaces and updates after the same step.
bool SameScreens(const std::string& what, uistand::Stand& st, bool updates = true) {
    bool same = true;
    const uistand::Differing d = uistand::DifferentPixels(st.refScreen, st.myScreen);
    if (d.count) {
        std::printf("  %s: %d pixels differ, (%d, %d)-(%d, %d)\n", what.c_str(), int(d.count), d.l, d.t, d.r, d.b);
        same = false;
    }
    if (updates && st.refBlits != st.host.blits) {
        const auto list = [](const std::vector<uistand::Blit>& blits) {
            Log out;
            for (const uistand::Blit& b : blits) out.push_back(N(b.l) + " " + N(b.t) + " " + N(b.r) + " " + N(b.b));
            return out;
        };
        SameLog(what + ", the updates", list(st.refBlits), list(st.host.blits));
        same = false;
    }
    return same;
}

template <class T>
T Field(const void* object, uint32_t at) {
    T v;
    std::memcpy(&v, static_cast<const uint8_t*>(object) + at, sizeof v);
    return v;
}
}  // namespace

TEST(HdPicture_Manager) {
    START_STAGE("Manager");
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("game data only");
    const h3::ui::ScreenLayout l = h3::ui::Layout();
    std::mt19937 r(24122);

    // heroWindowManager::open (ENG 0x602770): the whole surface black and shown.
    {
        st.Reset(r());
        Slots slots;
        slots.Set(0x6aacfc, uint32_t(uistand::g_surface.w)), slots.Set(0x6aad00, uint32_t(uistand::g_surface.h));
        slots.Set(0x6aad04, uint32_t(uistand::g_surface.Pitch())), slots.Set(0x6aad08, U(st.refScreen.data()));
        alignas(4) static uint8_t manager[0x80] = {};
        ref::CallThis<int>(0x602770, static_cast<void*>(manager), 1);
        h3::ui::WindowManager ours(st.ui);
        h3::ui::Bitmap16 surface;
        surface.ReferenceBytes(uistand::g_surface.w, uistand::g_surface.h, uistand::g_surface.Pitch(),
                               reinterpret_cast<uint8_t*>(st.myScreen.data()), uistand::g_surface.deep);
        ours.Open(1, surface);
        ok &= SameScreens("heroWindowManager::open", st);
    }
    // updateScreen: random rectangles around and over the edges.
    for (int k = 0; k < 2000 && ok; ++k) {
        st.Reset(1);
        const int x = int(r() % uint32_t(l.w + 200)) - 100, y = int(r() % uint32_t(l.h + 200)) - 100;
        const int w = int(r() % uint32_t(l.w + 100)) - 20, h = int(r() % uint32_t(l.h + 100)) - 20;
        ref::CallThis<void>(0x603190, static_cast<void*>(st.refWm), x, y, w, h);
        st.wm->UpdateFull(x, y, w, h);
        ok &= SameScreens("updateScreen " + N(x) + " " + N(y) + " " + N(w) + " " + N(h), st);
    }
    // HD holds the updates while it opens some windows (the campaign's briefing: 0x01015820), so that they show in one
    // piece: updateScreen shows nothing until the last hold is released. Ours opens those windows without updates.
    {
        const auto hold = reinterpret_cast<void(__stdcall*)(int, int)>(
            reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")) + 0xca1e0);
        st.Reset(1);
        Log hd;
        const auto update = [&] {
            const size_t before = st.refBlits.size();
            ref::CallThis<void>(0x603190, static_cast<void*>(st.refWm), 0, 0, 10, 10);
            hd.push_back(N(int(st.refBlits.size() - before)));
        };
        Slots manager;
        manager.Set(dd::kWindowManager, U(st.refWm));
        update(), hold(1, 0), update(), hold(1, 0), hold(0, 0), update(), hold(0, 0), update();
        ok &= SameLog("the updates while HD holds them", hd, {"1", "0", "0", "1"});
    }
    // heroWindow::drawWindow: what of the surface around the window goes to the screen with it, by HD's type of the window.
    // The surfaces hold something that is not on the screen yet.
    constexpr std::pair<uint32_t, uint32_t> kTypes[] = {  // HD's bits of the type, ours
        {0x1e, h3::ui::kHdPopup}, {0x16, h3::ui::kHdShadow}, {0x5e, h3::ui::kHdScreen}, {0x24, h3::ui::kHdMenu},
        {0xe, h3::ui::kHdBorder}, {0x15c, h3::ui::kHdTown}, {0x9e, h3::ui::kHdOverview}};
    for (int k = 0; k < 700 && ok; ++k) {
        st.Reset(1);
        const auto& [theirs, look] = kTypes[k % std::size(kTypes)];
        const bool update = r() % 8 != 0;
        const int w = 1 + int(r() % 800), h = 1 + int(r() % 600), x = int(r() % 800), y = int(r() % 600);
        const h3::ui::WindowManager::Rect at = st.wm->CanvasRect(h3::ui::Canvas::kCentred);
        // Where HD leaves the drawing to the original, the type's own bits (2: a shadow) count.
        if (l.w < 808 || l.h < 608) continue;
        alignas(4) uint8_t window[0x80] = {};
        const int32_t place[5] = {int32_t(theirs), 0, x + at.x, y + at.y, w};
        std::memcpy(window + 0x10, place, sizeof place), std::memcpy(window + 0x24, &h, 4);
        ref::CallThis<int>(0x5ff5e0, static_cast<void*>(window), int(update), int(0xffff0001), 0xffff);
        h3::ui::Window ours(st.ui, x, y, w, h, 0);
        ours.hdLook = look;
        ours.DrawWindow(update, h3::ui::kAllWidgetsLow, h3::ui::kAllWidgetsHigh);
        ok &= SameScreens("drawWindow of type " + N(int(theirs)) + ", " + N(w) + "x" + N(h) + " at " + N(x) + " " + N(y), st);
    }
    // showCongrats' beginning: the screen black with HD's frame, before the original (app::App::ShowCongrats).
    st.Reset(r());
    {
        Slots manager;
        manager.Set(dd::kWindowManager, U(st.refWm));
        RunPiece(0x4f45f0, 0x4f45fa, Registers{});
    }
    st.wm->HdFrame(true);
    ok &= SameScreens("showCongrats", st);
    // heroWindow::centerWindow without a kept background: the window's place on the surface.
    const h3::ui::WindowManager::Rect canvas = st.wm->CanvasRect(h3::ui::Canvas::kCentred);
    for (int k = 0; k < 2000 && ok; ++k) {
        const int w = 1 + int(r() % 800), h = 1 + int(r() % 600);
        const auto place = [&](int size) { return r() % 3 == 0 ? -1 : int(r() % uint32_t(size + 300)) - 100; };
        const int cx = place(l.w), cy = place(l.h);
        alignas(4) uint8_t window[0x80] = {};
        std::memcpy(window + 0x20, &w, 4), std::memcpy(window + 0x24, &h, 4);
        ref::CallThis<void>(0x5ff800, static_cast<void*>(window), cx, cy);
        h3::ui::Window ours(st.ui, 0, 0, w, h, 0);
        ours.CenterWindow(cx == -1 ? -1 : cx - canvas.x, cy == -1 ? -1 : cy - canvas.y);
        if ((cx != -1 && cx - canvas.x == -1) || (cy != -1 && cy - canvas.y == -1)) continue;  // -1 is "the middle"
        ok &= SameLog("centerWindow " + N(w) + "x" + N(h) + " at " + N(cx) + " " + N(cy),
                      {N(Field<int>(window, 0x18)), N(Field<int>(window, 0x1c))}, {N(ours.x + canvas.x), N(ours.y + canvas.y)});
    }
    // The dissolve of a boat that is summoned or sunk (GOG 0x41c7a0..): its cells within the map view's limits, which
    // the exe's start-up code 0x405d40 sets.
    {
        Slots limits;
        for (uint32_t at = 0x6912a0; at <= 0x6912ac; at += 4) limits.Set(at, 0);
        ref::CallCdecl<void>(0x405d40);
        uint8_t* frame = g_locals + kFrameAt;
        const auto local = [&](int at) -> int32_t& { return *reinterpret_cast<int32_t*>(frame + at); };
        for (int k = 0; k < 2000 && ok; ++k) {
            const int originX = int(r() % 150) - 9, originY = int(r() % 150) - 9;
            const int x = originX + int(r() % uint32_t(l.viewW)), y = originY + int(r() % uint32_t(l.viewH));
            local(-0x14) = x, local(-0x1c) = originX, local(8) = originY;
            Registers in;
            in.edx = uint32_t(y);
            RunPiece(0x41ccc2, 0x41cd31, in);
            const Log hd = {N(int(g_registers.esi)), N(int(g_registers.edi)), N(local(-0x1c)), N(local(8))};
            h3::adv::AdvContext adv;
            adv.radarOrigin = (uint32_t(originX) & 0x3ff) | (uint32_t(originY) & 0x3ff) << 16;
            h3::adv::HeroContextWorld world;
            world.adv = &adv;
            Log ours;
            world.areaFizzle = [&](const h3::adv::HeroContextWorld::FizzleArea& f) { ours = {N(f.x), N(f.y), N(f.width), N(f.height)}; };
            h3::adv::BoatFizzle(world, x, y, false);
            ok &= SameLog("a boat's dissolve", hd, ours);
        }
    }
    // oldmain's game loop left from inside a battle for a command of the main menu: HD keeps the stack at 0x4f0506 and
    // goes on at 0x4f051b with the command (app::LeaveGame: the loop's catch puts it into gameCommand and goes on
    // after the loop).
    {
        constexpr uint32_t kKeptStackRva = 0x1168b4, kLeaveRva = 0x8490, kGameCommand = 0x697728, kRestart = 107;
        uint8_t* dll = reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll"));
        Slots slots;
        slots.Set(kGameCommand, 0xffffffff), slots.Set(U(dll + kKeptStackRva), 0);
        calltrap::Traps traps;
        static Log log;
        log.clear();
        traps.Add(0x558130, 0, Conv::Callee, [](const Call&) { return 0u; });  // the turn's clock
        traps.Add(0x4b0ba0, 0, Conv::Callee, [&](const Call&) {                 // executive::mainLoop: the battle in it
            const uint32_t kept = *reinterpret_cast<const uint32_t*>(dll + kKeptStackRva);
            if (kept != g_stack) {  // oldmain's own stack: PieceStart pushes nothing after it
                log.push_back("the kept stack is not oldmain's");
                return 0u;
            }
            log.push_back("left");
            reinterpret_cast<void(__fastcall*)(uint32_t)>(dll + kLeaveRva)(kRestart);
            log.push_back("the loop goes on");
            return 0u;
        });
        RunPiece(0x4f0506, 0x4f051b, Registers{});
        log.push_back("command " + N(int(Word(kGameCommand))));
        ok &= SameLog("a battle left for the menu's command", log, {"left", "command 107"});
    }
    CHECK(ok);
}

TEST(HdPicture_OldMain) {
    START_STAGE("OldMain");
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("game data only");
    constexpr uint32_t kLoadPcx = 0x55b1e0;  // ResourceManager::GetBitmap16
    constexpr uint32_t kGameSelect = 0x699568, kMainBack = 0x699564, kLoadBar = 0x6995bc, kDrawDots = 0x4ed8c0, kVideoPlay = 0x5975d0;
    const auto image = [&](const char* name) { return uint32_t(ref::CallFast<uint32_t>(kLoadPcx, name)); };
    const uint32_t refSelect = image("GamSelBk.pcx"), refMain = image("mainmenu.pcx"), refBar = image("loadbar.pcx");
    h3::res::Pcx16Resource *select = st.ui.GetBitmap16("GamSelBk.pcx"), *mainBack = st.ui.GetBitmap16("mainmenu.pcx"),
                           *bar = st.ui.GetBitmap16("loadbar.pcx");
    CHECK(refSelect && refMain && refBar && select && mainBack && bar);
    if (!refSelect || !refMain || !refBar || !select || !mainBack || !bar) return;
    Slots slots;
    slots.Set(kGameSelect, refSelect), slots.Set(kMainBack, refMain), slots.Set(kLoadBar, refBar), slots.Set(0x699574, 0);
    calltrap::Traps traps;
    traps.Add(kDrawDots, 0, Conv::Callee, [](const Call&) { return 0u; });  // the segments: Diff_LoadingProgressBar
    std::vector<std::array<int, 5>> videos;
    const h3::ui::WindowManager::Rect canvas = st.wm->CanvasRect(h3::ui::Canvas::kCentred);
    traps.Add(kVideoPlay, 3, Conv::Callee, [&](const Call& c) {
        videos.push_back({int(c.ecx), int(c.edx), c.I(0), c.I(1), c.I(2)});
        return 1u;
    });
    const auto draw = [&](const h3::res::Pcx16Resource& p, int x) { h3::ui::DrawPcx16(p, p.width, p.height, st.ui.Screen(), x, 0); };
    constexpr int kCreditsX = 460;
    h3::ui::LoadingProgressBar loading;
    loading.loadBar = bar;
    struct Piece {
        const char* name;
        uint32_t from, to;
        Registers registers;
        std::function<void()> ours;
        bool updates = true;
    };
    Registers inEax, inEcx;
    inEax.eax = refBar, inEcx.ecx = refBar;
    const auto wholeBar = [&](bool frame) { h3::ui::ShowProgressBar(st.ui, loading, frame); };
    const auto step = [&] {  // a segment's update, the segments themselves trapped on the image's side
        st.ui.wm->UpdateScreen(h3::ui::kProgressStripPlaces[0].x, h3::ui::kProgressStripPlaces[0].y, 358, 16);
    };
    const Piece pieces[] = {
        {"the screen cleared at the start", 0x4eedf0, 0x4eee22, {}, [&] { st.wm->ClearAtStart(); }},
        {"the main menu's background", 0x4eef11, 0x4eef44, {}, [&] { draw(*select, 0); }},
        {"the lobby launch's update", 0x4eef83, 0x4eefa0, {}, [&] { st.wm->UpdateScreen(0, 0, 800, 600); }},
        {"doLoadGame's background", 0x4ef2d3, 0x4ef317, {}, [&] { draw(*select, 0); }},
        {"doNewGame's background", 0x4ef5fc, 0x4ef648, {}, [&] { draw(*select, 0); }},
        {"the background after the high scores", 0x4ef773, 0x4ef7a8, {}, [&] { draw(*select, 0); }},
        {"the credits' background", 0x4ef7b2, 0x4ef7f4, {}, [&] { draw(*mainBack, kCreditsX); }},
        {"the background after the credits", 0x4ef7fe, 0x4ef828, {}, [&] { draw(*mainBack, kCreditsX); }},
        {"the loading screen", 0x4ef885, 0x4ef8dd, inEax, [&] { wholeBar(true); }, false},  // (ours shows the picture, then all)
        {"the loading screen's step 1", 0x4ef905, 0x4ef921, {}, step},
        {"the loading screen's step 2", 0x4efbe8, 0x4efc04, {}, step},
        {"the loading screen's step 3", 0x4efd46, 0x4efd62, {}, step},
        {"the loading screen's step 4", 0x4efdbf, 0x4efddb, {}, step},
        {"the loading screen's step 5", 0x4efe47, 0x4efe63, {}, step},
        {"a scored scenario's loading screen", 0x4f0375, 0x4f03cf, inEcx, [&] { wholeBar(false); }},
        // The first frames of the videos played over the screen: Bink's update of the 800x600, Smacker's of everything.
        {"a Bink video's whole update", 0x44d956, 0x44d96d, {}, [&] { st.wm->UpdateScreen(0, 0, 800, 600); }},
        {"a Smacker video's whole update", 0x599328, 0x59933f, {}, [&] { st.wm->UpdateSurface(); }},
        // The whole screens the adventure map shows (Game::Redraw's and the new turn's UpdateFull in app/adventure.cpp).
        {"a new turn's update", 0x4cc57b, 0x4cc594, {}, [&] { st.wm->UpdateFull(0, 0, h3::ui::Layout().w, h3::ui::Layout().h); }},
        {"doCampaignWindow's first background", 0x4f073e, 0x4f077a, {}, [&] { draw(*select, 0); }},
        {"doCampaignWindow's next background", 0x4f0a95, 0x4f0acb, {}, [&] { draw(*select, 0); }},
    };
    for (const Piece& p : pieces) {
        st.Reset(p.from);
        RunPiece(p.from, p.to, p.registers);
        p.ours();
        ok &= SameScreens(p.name, st, p.updates);
    }
    // The start's videos: the Bink speed test and the first two of the intro.
    Slots start;
    start.Set(0x6987f8, 0);
    RunPiece(0x4eecdd, 0x4eecfa, Registers{});
    RunPiece(0x4eee46, 0x4eee78, Registers{});
    // HD centres them on the surface, ours on the 800x600 of its canvas (oldmain.cpp's VideoPlay calls): the same place
    // for every size a video has.
    Log places;
    for (const std::array<int, 5>& v : videos)
        for (int size = 2; size <= 640; size += 2) {
            const int hdX = v[1] + (v[3] - size) / 2, hdY = v[2] + (v[4] - size) / 2;
            if (hdX != canvas.x + (h3::ui::kScreenWidth - size) / 2 || (size <= 480 && hdY != canvas.y + (h3::ui::kScreenHeight - size) / 2))
                places.push_back(N(v[0]) + ": " + N(size) + " at " + N(hdX) + " " + N(hdY));
        }
    ok &= SameLog("the start's videos", places, {});
    ok &= videos.size() == 3 && videos[0][0] == 27 && videos[1][0] == 28 && videos[2][0] == 29;
    loading.loadBar = nullptr;
    CHECK(ok);
}

// --- the single rows ---

namespace {
constexpr uint32_t kSodSpEventPicture = 0x6577c;  // SoD_SP.dll: the picture of a hidden event

// A DEF's frame of both sides, field by field.
bool SameFrame(const std::string& what, uint32_t def, uint32_t frame, const h3::res::Def* mine) {
    const uint32_t record = Word(Word(def + 0x1c));
    const uint32_t* g = reinterpret_cast<const uint32_t*>(uintptr_t(record));
    if (!mine || mine->groups.empty() || g[0] != mine->groups[0].frames.size() || frame >= g[0]) {
        std::printf("  %s: %u frames, ours %d\n", what.c_str(), g[0], mine && !mine->groups.empty() ? int(mine->groups[0].frames.size()) : -1);
        return false;
    }
    const uint8_t* f = reinterpret_cast<const uint8_t*>(uintptr_t(Word(g[2] + 4 * frame)));
    const h3::res::DefFrame& m = *mine->groups[0].frames[frame];
    const Log hd = {N(Field<int>(f, 0x1c)), N(Field<int>(f, 0x24)), N(Field<int>(f, 0x28)), N(Field<int>(f, 0x2c)),
                    N(Field<int>(f, 0x30)), N(Field<int>(f, 0x34)), N(Field<int>(f, 0x38)), N(Field<int>(f, 0x3c))};
    const Log ours = {N(m.rawDataSize), N(m.comp), N(m.fullW), N(m.fullH), N(m.frameW), N(m.frameH), N(m.left), N(m.top)};
    if (!SameLog(what, hd, ours)) return false;
    return std::memcmp(reinterpret_cast<const void*>(uintptr_t(Field<uint32_t>(f, 0x44))), m.data.data(), m.data.size()) == 0;
}
}  // namespace

// HdPicture_Rows: game::getHeroBoat's dummy boat, the generator's town choice names, and what SoD_SP loads at oldmain's
// beginning, the DLLs' own hooks run where they stand in the image.
TEST(HdPicture_Rows) {
    hdpicture::Stage stage("Rows", hdpicture::Mods::kHdSodSp);
    if (!stage.Problem().empty()) SKIP(stage.Problem());
    bool ok = true;
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("game data only");
    std::mt19937 r(24123);

    // getHeroBoat(hero, occupied): the boat, NULL, or HD's one dummy, kept with what its callers write.
    {
        constexpr uint32_t kBoatSize = 0x28, kFirst = 0x4e3bc;
        std::vector<uint8_t> game(0x4e3d0, 0);
        auto ours = std::make_unique<h3::map::NewMapGame>();
        h3::ui::advmap::AdvMapWorld w;
        w.game = ours.get();
        int dummies = 0, found = 0;
        for (int k = 0; k < 4000 && ok; ++k) {
            const int n = int(r() % 4);
            std::vector<uint8_t> boats(size_t(n) * kBoatSize + 1, 0);
            auto& mine = ours->map.map.objects.boats;
            mine.assign(size_t(n), {});
            for (int i = 0; i < n; ++i) {
                uint8_t* b = &boats[size_t(i) * kBoatSize];
                const int hero = int(r() % 3);
                b[0x18] = uint8_t(r() % 2), b[0x24] = uint8_t(r() % 2), std::memcpy(b + 0x20, &hero, 4);
                mine[size_t(i)].active = b[0x18], mine[size_t(i)].unknown24 = b[0x24], mine[size_t(i)].hero = hero;
            }
            const uint32_t first = U(boats.data()), last = first + uint32_t(n) * kBoatSize;
            std::memcpy(&game[kFirst], &first, 4), std::memcpy(&game[kFirst + 4], &last, 4);
            const int hero = int(r() % 3), occupied = int(r() % 2);
            uint8_t* hd = ref::CallThis<uint8_t*>(0x4ce5c0, static_cast<void*>(game.data()), hero, occupied);
            const h3::map::Boat* my = h3::ui::advmap::HeroBoat(w, hero, occupied != 0);
            const auto name = [&](bool null, long long index) { return null ? std::string("none") : index >= 0 && index < n ? N(index) : "the dummy"; };
            const Log theirs = {name(!hd, hd ? (int64_t(U(hd)) - first) / int(kBoatSize) : 0), hd ? N(hd[0x18]) + " " + N(hd[0x24]) + " " + N(Field<int>(hd, 0x20)) : ""};
            const Log mineLog = {name(!my, my >= mine.data() && my < mine.data() + n ? my - mine.data() : -1),
                                 my ? N(my->active) + " " + N(my->unknown24) + " " + N(my->hero) : ""};
            ok &= SameLog("getHeroBoat", theirs, mineLog);
            const bool dummy = my && (n == 0 || my < mine.data() || my >= mine.data() + n);
            dummies += dummy, found += my && !dummy;
            if (dummy && hd && ok) {  // what a caller writes stays in it
                const uint8_t active = uint8_t(r() % 2);
                hd[0x18] = active, const_cast<h3::map::Boat*>(my)->active = active;
            }
        }
        std::printf("  getHeroBoat: %d boats, %d times the dummy\n", found, dummies);
        CHECK(found > 0 && dummies > 0);
    }

    // doQuestLog's gate (SoD_SP's HiHook 0x52e910, handler 0x10018020): the hook under it, HD's window, or with the map
    // maker's switch 8 the last hook's original, the game's own log.
    {
        constexpr uint32_t kHandler = 0x18020, kPlain = 0x69dfc, kFeatures = 0x666d8;
        uint8_t* dll = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
        const auto& row = h3::mod::SodSpSessionState();
        calltrap::Traps traps;
        std::string opened;
        void* hd = traps.Thunk(0, Conv::Callee, [&](const Call&) { return opened += "HD's window", 0u; });
        void* plain = traps.Thunk(0, Conv::Callee, [&](const Call&) { return opened += "the original", 0u; });
        void* slots[16] = {};
        slots[0x2c / 4] = traps.Thunk(1, Conv::Callee, [&](const Call&) { return U(hd); });
        void* hook[1] = {slots};
        Slots kept;
        kept.Set(U(dll) + kPlain, U(plain));
        uint8_t* features = dll + kFeatures;
        const std::vector<uint8_t> was(features, features + row.features.size());
        const std::array<uint8_t, h3::mod::SodSpSession::kFeatureCount> ourWas = row.features;
        CHECK(h3::mod::Current().sodsp.loaded);
        CHECK_EQ(int(*reinterpret_cast<const uint8_t*>(uintptr_t(0x52e910))), 0xe9);  // the hook is in the image: a jump
        for (int bits = 0; bits < 1 << int(row.features.size()); ++bits) {
            for (size_t i = 0; i < row.features.size(); ++i)
                features[i] = h3::mod::SodSpSessionState().features[i] = uint8_t(bits >> i & 1);
            opened.clear();
            reinterpret_cast<void(__stdcall*)(void*, void*)>(dll + kHandler)(hook, nullptr);
            ok &= SameLog("the quest log with the switches " + N(bits), {opened},
                          {h3::ui::screens::HdQuestLogOn(st.ui) ? "HD's window" : "the original"});
        }
        std::copy(was.begin(), was.end(), features);
        h3::mod::SodSpSessionState().features = ourWas;
    }

    // writeMapHeader's ", <colour> town choice is <town>": the strcat of the town's name, from the player's number to it.
    {
        int others = 0;
        for (int player = 0; player < 8; ++player)
            for (int choice = 0; choice < 9; ++choice)
                for (const int high : {0, 0x100, 0x7fffff00}) {
                    uint8_t* frame = g_locals + kFrameAt;
                    int32_t choices[8];
                    std::fill(std::begin(choices), std::end(choices), -1);
                    choices[player] = choice | high;
                    const uint32_t at = U(&choices[player]), offset = uint32_t(player) * 4;
                    std::memcpy(frame - 0x10, &at, 4), std::memcpy(frame + 8, &offset, 4);
                    char* text = reinterpret_cast<char*>(frame - 0x324);
                    std::strcpy(text, ", ");
                    RunPiece(0x54a49c, 0x54a4d8, Registers{});
                    const char* mine = h3::rmg::TownChoiceName(player, choices[player]);
                    ok &= SameLog("the town choice of player " + N(player), {text}, {std::string(", ") + mine});
                    others += player != choice;
                }
        CHECK(others > 0);
    }

    // oldmain's first instructions: SoD_SP's picture of a hidden event and its frames in two of the game's DEFs.
    {
        constexpr uint32_t kGetSprite = 0x55c9c0, kLodSets = 0x559396;
        constexpr int kMode = 1;
        uint8_t* dll = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
        const std::string archive = hdpicture::SodSpArchive();
        const int modeWas = ref::RefMode();
        // The pack's archive among the image's, as the game's start leaves it: in the place of the mode's first list of
        // pictures and of sprites.
        const uint32_t sets = *reinterpret_cast<const uint32_t*>(uintptr_t(kLodSets));
        std::vector<std::pair<uint8_t*, std::vector<uint8_t>>> was;
        const auto open = [&](h3::res::LodList list) {
            uint8_t* lod = reinterpret_cast<uint8_t*>(uintptr_t(sets + ref::addr::kLodStride * h3::res::LodSet::ListItem(kMode, list, 0)));
            was.emplace_back(lod, std::vector<uint8_t>(lod, lod + ref::addr::kLodStride));
            ref::CallThis<void*>(ref::addr::kLodCreate, lod, "SoD_SP.lod");
            ref::CallThis<int>(ref::addr::kLodLoad, lod + 4, archive.c_str(), 0);
        };
        open(h3::res::LodList::Bitmaps), open(h3::res::LodList::Sprites);
        ref::SetRefMode(kMode);
        Word(U(dll) + kSodSpEventPicture) = 0;
        RunPiece(0x4eea81, 0x4eea86, Registers{});
        const uint32_t small = ref::CallFast<uint32_t>(kGetSprite, "cprsmall.def"), version = ref::CallFast<uint32_t>(kGetSprite, "ScSelC.def");
        ref::SetRefMode(modeWas);
        while (!was.empty()) std::memcpy(was.back().first, was.back().second.data(), was.back().second.size()), was.pop_back();

        CHECK(h3::ui::AddSodSpFrames(*st.ui.res, archive));
        ok &= small && version;
        if (ok) {
            ok &= SameFrame("cprsmall.def's arrow tower", small, 0x97, st.ui.GetSprite("cprsmall.def"));
            ok &= SameFrame("ScSelC.def's SoD_SP icon", version, 3, st.ui.GetSprite("ScSelC.def"));
        }
        const uint32_t picture = Word(U(dll) + kSodSpEventPicture);
        h3::res::LodArchive lod;
        std::vector<uint8_t> bytes;
        h3::res::Pcx8 mine;
        CHECK(lod.Open(archive) && lod.Read(lod.FindIndex("FMEvent.pcx"), bytes) &&
              h3::res::ParsePcx8(bytes.data(), bytes.size(), "FMEvent.pcx", st.ui.res->format, mine));
        CHECK(picture != 0);
        if (picture) {
            const uint8_t* p = reinterpret_cast<const uint8_t*>(uintptr_t(picture));
            ok &= SameLog("FMEvent.pcx", {N(Field<int>(p, 0x24)), N(Field<int>(p, 0x28)), N(Field<int>(p, 0x2c))}, {N(mine.width), N(mine.height), N(mine.scanline)});
            ok &= std::memcmp(reinterpret_cast<const void*>(uintptr_t(Field<uint32_t>(p, 0x30))), mine.pixels.data(), mine.pixels.size()) == 0;
        }
    }
    CHECK(ok);
}
