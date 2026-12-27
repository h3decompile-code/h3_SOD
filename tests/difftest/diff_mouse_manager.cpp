// The mouse manager (h3/ui/advmap/mouse_manager.h, GOG only): the image's mouseManager and ours over stand-in
// DirectDraw surfaces (the primary, the pointer, save and scratch surfaces as memory bitmaps whose Blt copies
// rectangles with the source colour key) and trapped USER32 calls (the cursor position, the window's origin on the
// screen, IsIconic, ShowCursor, the thread test). Random sequences of open, close, setPointer over every pointer set,
// update, hide/show, checkUpdate on the test clock (the spell set's animation), mouseCoords and showSystemCursor run on
// both; after each the surfaces' pixels, the blits and calls in order, the object's fields and the module's statics
// are compared.
#include <windows.h>

#include <ddraw.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/ui/advmap/mouse_manager.h"
#include "test.h"

using namespace h3::ui::advmap;

namespace {

namespace mm {  // GOG addresses
constexpr uistand::GogAddr kCtor = 0x50cb50, kOpen = 0x50cbf0, kClose = 0x50cc40, kSetPointer = 0x50cca0, kUpdate = 0x50cd90;
constexpr uistand::GogAddr kReset = 0x50cc80;  // mouseManager::reset (its callers: the window manager's set-up, the pointer's re-creation)
constexpr uistand::GogAddr kMouseCoords = 0x50d500, kHide = 0x50d540, kShow = 0x50d5b0, kCheckUpdate = 0x50d680;
constexpr uistand::GogAddr kLoadFrame = 0x50d8b0, kShowSystemCursor = 0x50da20;
constexpr uistand::GogAddr kPrimary = 0x6aacbc, kPointer = 0x6aacc4, kSave = 0x6aacc8, kScratch = 0x6aaccc;
constexpr uistand::GogAddr kHwnd = 0x699600, kTimersA = 0x69ca18, kTimersB = 0x69ca1c, kGuard = 0x69ca20;
constexpr uistand::GogAddr kSetBusy = 0x69ca21, kInUpdate = 0x69ca22, kHotSpots = 0x67ff50;
constexpr uistand::GogAddr kRedMask = 0x68c860, kGreenMask = 0x68c868, kBlueMask = 0x68c864;
constexpr uistand::GogAddr kTimeGetTimeImport = 0x63a354;
}  // namespace mm

constexpr uint16_t kKey = 0x07ff;

struct Surface {
    int w = 0, h = 0;
    std::vector<uint16_t> px;
};

// One side's four surfaces and log.
struct Side {
    Surface s[4];
    std::vector<std::string> log;
};

// The test's outside world, the same for both sides.
struct World {
    int cursorX = 0, cursorY = 0, originX = 0, originY = 0, primaryW = 800, primaryH = 600;
    bool iconic = false, ownThread = true;
};
World g_world;
Side g_ref, g_my;
bool g_active = false;

std::string RectStr(const MouseRect& r) {
    return std::to_string(r.left) + "," + std::to_string(r.top) + "," + std::to_string(r.right) + "," +
           std::to_string(r.bottom);
}

void DoBlit(Side& side, int dst, const MouseRect& d, int src, const MouseRect& sr, bool key) {
    side.log.push_back("blt " + std::to_string(dst) + " " + RectStr(d) + " " + std::to_string(src) + " " + RectStr(sr) +
                       (key ? " key" : ""));
    Surface& D = side.s[dst];
    const Surface& S = side.s[src];
    const int w = d.right - d.left, h = d.bottom - d.top;
    std::vector<uint16_t> copy;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int sx = sr.left + x, sy = sr.top + y, dx = d.left + x, dy = d.top + y;
            if (sx < 0 || sy < 0 || sx >= S.w || sy >= S.h || dx < 0 || dy < 0 || dx >= D.w || dy >= D.h) continue;
            const uint16_t p = S.px[size_t(sy) * size_t(S.w) + size_t(sx)];
            if (key && p == kKey) continue;
            D.px[size_t(dy) * size_t(D.w) + size_t(dx)] = p;
        }
}

// ---- the image's DirectDraw surfaces ----

struct FakeSurface {
    const void* const* vtbl;
    int id;
};
int __stdcall SurfBlt(FakeSurface* self, RECT* d, FakeSurface* src, RECT* s, DWORD flags, DDBLTFX* fx) {
    if (flags & DDBLT_COLORFILL) {
        g_ref.log.push_back("fill " + std::to_string(self->id) + " " + std::to_string(fx ? fx->dwFillColor : 0));
        std::fill(g_ref.s[self->id].px.begin(), g_ref.s[self->id].px.end(), uint16_t(fx ? fx->dwFillColor : 0));
        return 0;
    }
    DoBlit(g_ref, self->id, MouseRect{d->left, d->top, d->right, d->bottom}, src->id,
           MouseRect{s->left, s->top, s->right, s->bottom}, (flags & DDBLT_KEYSRC) != 0);
    return 0;
}
int __stdcall SurfGetDesc(FakeSurface* self, DDSURFACEDESC* d) {
    d->dwWidth = DWORD(g_ref.s[self->id].w);
    d->dwHeight = DWORD(g_ref.s[self->id].h);
    return 0;
}
int __stdcall SurfIsLost(FakeSurface*) { return 0; }
int __stdcall SurfLock(FakeSurface* self, RECT*, DDSURFACEDESC* d, DWORD, HANDLE) {
    Surface& s = g_ref.s[self->id];
    d->dwWidth = DWORD(s.w);
    d->dwHeight = DWORD(s.h);
    d->lPitch = s.w * 2;
    d->lpSurface = s.px.data();
    g_ref.log.push_back("lock " + std::to_string(self->id));
    return 0;
}
int __stdcall SurfUnlock(FakeSurface* self, void*) {
    g_ref.log.push_back("unlock " + std::to_string(self->id));
    return 0;
}
int __stdcall SurfUnexpected(FakeSurface* self) {
    std::fprintf(stderr, "  [unexpected surface call on %d]\n", self->id);
    return 0;
}
struct FakeVtable {
    const void* slots[40];
    FakeVtable() {
        for (const void*& s : slots) s = reinterpret_cast<const void*>(&SurfUnexpected);
        slots[5] = reinterpret_cast<const void*>(&SurfBlt);
        slots[22] = reinterpret_cast<const void*>(&SurfGetDesc);
        slots[24] = reinterpret_cast<const void*>(&SurfIsLost);
        slots[25] = reinterpret_cast<const void*>(&SurfLock);
        slots[32] = reinterpret_cast<const void*>(&SurfUnlock);
    }
};
FakeVtable g_vtable;
FakeSurface g_surfaces[4] = {{g_vtable.slots, 0}, {g_vtable.slots, 1}, {g_vtable.slots, 2}, {g_vtable.slots, 3}};

// ---- the image's USER32 calls ----

BOOL WINAPI HookGetCursorPos(LPPOINT p) {
    if (!g_active) return GetCursorPos(p);
    p->x = g_world.cursorX, p->y = g_world.cursorY;
    g_ref.log.push_back("cursor");
    return TRUE;
}
BOOL WINAPI HookScreenToClient(HWND h, LPPOINT p) {
    if (!g_active) return ScreenToClient(h, p);
    p->x -= g_world.originX, p->y -= g_world.originY;
    return TRUE;
}
BOOL WINAPI HookClientToScreen(HWND h, LPPOINT p) {
    if (!g_active) return ClientToScreen(h, p);
    p->x += g_world.originX, p->y += g_world.originY;
    return TRUE;
}
BOOL WINAPI HookIsIconic(HWND h) {
    if (!g_active) return IsIconic(h);
    return g_world.iconic;
}
int WINAPI HookShowCursor(BOOL show) {
    if (!g_active) return ShowCursor(show);
    g_ref.log.push_back(show ? "showCursor" : "hideCursor");
    return 0;
}
DWORD WINAPI HookThreadId(HWND h, LPDWORD pid) {
    if (!g_active) return GetWindowThreadProcessId(h, pid);
    return g_world.ownThread ? GetCurrentThreadId() : GetCurrentThreadId() + 1;
}

// ---- the port's display ----

class Display : public MouseDisplay {
public:
    uint32_t Time() override { return uistand::ClockTime(); }
    void Blit(MouseSurface dst, const MouseRect& d, MouseSurface src, const MouseRect& s, bool key) override {
        DoBlit(g_my, dst, d, src, s, key);
    }
    void Fill(MouseSurface s, uint32_t color) override {
        g_my.log.push_back("fill " + std::to_string(int(s)) + " " + std::to_string(color));
        std::fill(g_my.s[s].px.begin(), g_my.s[s].px.end(), uint16_t(color));
    }
    h3::ui::Bitmap16* Lock(MouseSurface s) override {
        g_my.log.push_back("lock " + std::to_string(int(s)));
        locked.Reference(g_my.s[s].w, g_my.s[s].h, g_my.s[s].w * 2, g_my.s[s].px.data());
        return &locked;
    }
    void Unlock(MouseSurface s) override { g_my.log.push_back("unlock " + std::to_string(int(s))); }
    void PrimarySize(int& w, int& h) override { w = g_my.s[0].w, h = g_my.s[0].h; }
    void CursorPos(int& x, int& y) override {
        x = g_world.cursorX, y = g_world.cursorY;
        g_my.log.push_back("cursor");
    }
    void ScreenToClient(int& x, int& y) override { x -= g_world.originX, y -= g_world.originY; }
    void ClientOrigin(int& x, int& y) override { x = g_world.originX, y = g_world.originY; }
    bool Iconic() override { return g_world.iconic; }
    void ShowCursor(bool show) override { g_my.log.push_back(show ? "showCursor" : "hideCursor"); }
    bool OwnThread() override { return g_world.ownThread; }
    // The five pointer DEFs, loaded once (no references counted: the trials share them).
    h3::res::Def* GetSprite(const char* name) override {
        for (int i = 0; i < 5; ++i)
            if (std::strcmp(name, MouseManager::kSetSprites[i]) == 0) return sprites[i];
        return nullptr;
    }
    void Dispose(h3::res::Def*) override {}
    h3::res::Def* sprites[5] = {};
    h3::ui::Bitmap16 locked;
};

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }
template <class T>
T& GlobalAt(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}
template <class T>
T Rd(const uint8_t* p, int off) {
    T v;
    std::memcpy(&v, p + off, sizeof v);
    return v;
}

std::string Compare(const uint8_t* ref, const MouseManager& m) {
    for (int i = 0; i < 4; ++i)
        if (g_ref.s[i].px != g_my.s[i].px) {
            size_t p = 0, n = 0, last = 0;
            for (size_t k = 0; k < g_ref.s[i].px.size(); ++k)
                if (g_ref.s[i].px[k] != g_my.s[i].px[k]) {
                    if (!n++) p = k;
                    last = k;
                }
            std::string d = "surface " + std::to_string(i) + ": " + std::to_string(n) + " pixels from (" +
                            std::to_string(p % size_t(g_ref.s[i].w)) + "," + std::to_string(p / size_t(g_ref.s[i].w)) +
                            ") to (" + std::to_string(last % size_t(g_ref.s[i].w)) + "," +
                            std::to_string(last / size_t(g_ref.s[i].w)) + ")";
            if (std::getenv("H3_MM_LOG"))
                for (size_t k = 0; k < g_ref.log.size() || k < g_my.log.size(); ++k)
                    d += std::string(1, char(10)) + "    " + (k < g_ref.log.size() ? g_ref.log[k] : "-") + " | " +
                         (k < g_my.log.size() ? g_my.log[k] : "-");
            return d;
        }
    if (g_ref.log != g_my.log) {
        std::string d = "log " + std::to_string(g_ref.log.size()) + " vs " + std::to_string(g_my.log.size());
        for (size_t i = 0; i < g_ref.log.size() || i < g_my.log.size(); ++i) {
            const std::string a = i < g_ref.log.size() ? g_ref.log[i] : "-", b = i < g_my.log.size() ? g_my.log[i] : "-";
            if (a != b) return d + "; '" + a + "' vs '" + b + "'";
        }
        return d;
    }
    struct F {
        const char* name;
        int off;
        int64_t mine;
    };
    const F fields[] = {{"status", 0x34, m.status},       {"noChange", 0x38, m.noChangePointer},
                        {"saved.left", 0x3c, m.savedRect.left}, {"saved.top", 0x40, m.savedRect.top},
                        {"saved.right", 0x44, m.savedRect.right}, {"saved.bottom", 0x48, m.savedRect.bottom},
                        {"set", 0x4c, m.set},             {"frame", 0x50, m.frame},
                        {"imageX", 0x58, m.imageX},       {"imageY", 0x5c, m.imageY},
                        {"disable", 0x60, m.disableCount}, {"hide", 0x68, m.hideCount},
                        {"currentX", 0x6c, m.currentX},   {"currentY", 0x70, m.currentY},
                        {"busy", 0x74, m.busy},           {"id", 0x0c, m.id},
                        {"priority", 0x10, m.priority}};
    for (const F& f : fields)
        if (Rd<int32_t>(ref, f.off) != f.mine)
            return std::string(f.name) + " " + std::to_string(Rd<int32_t>(ref, f.off)) + " vs " + std::to_string(f.mine);
    if (ref[0x64] != m.systemPointerIsOn) return "systemPointerIsOn";
    if ((Rd<uint32_t>(ref, 0x54) != 0) != (m.sprite != nullptr)) return "sprite";
    if (GlobalAt<uint8_t>(mm::kSetBusy) != m.setPointerBusy || GlobalAt<uint8_t>(mm::kInUpdate) != m.inUpdate) return "latches";
    if (GlobalAt<uint8_t>(mm::kGuard) != m.timersGuard || GlobalAt<uint32_t>(mm::kTimersA) != m.updateTime ||
        GlobalAt<uint32_t>(mm::kTimersB) != m.animateTime)
        return "timers";
    return "";
}

}  // namespace

TEST(Diff_MouseManager) {
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("game data only");
    // The game's screen: 800x600, or the stand copy's under HD (HdPicture_Mouse_).
    const int W = uistand::g_surface.w, H = uistand::g_surface.h;
    st.Disarm();  // the stand traps the mouse manager itself; only the clock and our hooks here
    std::vector<std::unique_ptr<uistand::BytePatch>> patches;
    {
        const uint32_t clock = uint32_t(uintptr_t(&uistand::ClockTime));
        std::vector<uint8_t> slot(4);
        std::memcpy(slot.data(), &clock, 4);
        patches.push_back(std::make_unique<uistand::BytePatch>(mm::kTimeGetTimeImport, slot));
    }
    static bool hooked = false;
    if (!hooked) {
        hooked = ref::HookImport("USER32.dll", "GetCursorPos", reinterpret_cast<const void*>(&HookGetCursorPos)) &&
                 ref::HookImport("USER32.dll", "ScreenToClient", reinterpret_cast<const void*>(&HookScreenToClient)) &&
                 ref::HookImport("USER32.dll", "ClientToScreen", reinterpret_cast<const void*>(&HookClientToScreen)) &&
                 ref::HookImport("USER32.dll", "IsIconic", reinterpret_cast<const void*>(&HookIsIconic)) &&
                 ref::HookImport("USER32.dll", "ShowCursor", reinterpret_cast<const void*>(&HookShowCursor)) &&
                 ref::HookImport("USER32.dll", "GetWindowThreadProcessId", reinterpret_cast<const void*>(&HookThreadId));
    }
    if (!hooked) {
        test::Fail(__FILE__, __LINE__, "the USER32 hooks");
        return;
    }
    std::vector<std::unique_ptr<uistand::BytePatch>> saved;
    auto saveGlobal = [&](uint32_t at, size_t n) {
        std::vector<uint8_t> cur(n);
        std::memcpy(cur.data(), reinterpret_cast<void*>(uintptr_t(at)), n);
        saved.push_back(std::make_unique<uistand::BytePatch>(at, cur));  // restores the bytes when the test ends
    };
    for (uint32_t a : {mm::kPrimary, mm::kPointer, mm::kSave, mm::kScratch, mm::kHwnd, mm::kTimersA, mm::kTimersB,
                       mm::kGuard, mm::kRedMask, mm::kGreenMask, mm::kBlueMask})
        saveGlobal(a, 4);
    GlobalAt<uint32_t>(mm::kPrimary) = uint32_t(uintptr_t(&g_surfaces[0]));
    GlobalAt<uint32_t>(mm::kPointer) = uint32_t(uintptr_t(&g_surfaces[1]));
    GlobalAt<uint32_t>(mm::kSave) = uint32_t(uintptr_t(&g_surfaces[2]));
    GlobalAt<uint32_t>(mm::kScratch) = uint32_t(uintptr_t(&g_surfaces[3]));
    GlobalAt<uint32_t>(mm::kHwnd) = 0x1234;
    GlobalAt<uint32_t>(mm::kRedMask) = 0xf800;
    GlobalAt<uint32_t>(mm::kGreenMask) = 0x07e0;
    GlobalAt<uint32_t>(mm::kBlueMask) = 0x001f;
    // The hot spots (the exe's table).
    std::array<std::array<int32_t, 2>, 5 * 144> hotSpots{};
    std::memcpy(hotSpots.data(), reinterpret_cast<const void*>(uintptr_t(mm::kHotSpots)), sizeof hotSpots);

    Display display;
    for (int i = 0; i < 5; ++i) {
        display.sprites[i] = st.ui.GetSprite(MouseManager::kSetSprites[i]);
        if (!display.sprites[i]) {
            test::Fail(__FILE__, __LINE__, std::string("no ") + MouseManager::kSetSprites[i]);
            return;
        }
    }
    std::mt19937 r(9091);
    int bad = 0, cases = 0, ops = 0, undefinedCases = 0, draws = 0, animations = 0, overlaps = 0;
    const int n = test::Cases(200);
    g_active = true;
    for (int c = 0; c < n && bad < 8; ++c) {
        g_world.primaryW = r() % 3 ? W : Between(r, W, W + 480);
        g_world.primaryH = r() % 3 ? H : Between(r, H, H + 424);
        g_world.originX = r() % 3 ? 0 : Between(r, -50, g_world.primaryW - W + 100);
        g_world.originY = r() % 3 ? 0 : Between(r, -50, g_world.primaryH - H + 100);
        {  // uitest14, a stream of its own: on a third of the cases the window hangs past the primary's right and
           // bottom edges (an origin past primary width - 800 / height - 600): update's disjoint arm clips the old
           // rectangle there (0x50d40b, 0x50d429).
            std::mt19937 ro(uint32_t(c) * 2654435761u + 14u);
            if (ro() % 3 == 0) {
                g_world.originX = Between(ro, g_world.primaryW - W + 10, g_world.primaryW - W + 100);
                g_world.originY = Between(ro, g_world.primaryH - H + 10, g_world.primaryH - H + 100);
            }
        }
        const int sizes[4][2] = {{g_world.primaryW, g_world.primaryH}, {64, 64}, {64, 64}, {128, 128}};
        for (int i = 0; i < 4; ++i)
            for (Side* side : {&g_ref, &g_my}) {
                side->s[i].w = sizes[i][0];
                side->s[i].h = sizes[i][1];
                side->s[i].px.assign(size_t(sizes[i][0]) * size_t(sizes[i][1]), 0);
            }
        std::mt19937 noise{uint32_t(r())};
        for (size_t i = 0; i < g_ref.s[0].px.size(); ++i) g_ref.s[0].px[i] = g_my.s[0].px[i] = uint16_t(noise());
        g_ref.log.clear();
        g_my.log.clear();
        GlobalAt<uint32_t>(mm::kGuard) = 0;
        GlobalAt<uint32_t>(mm::kTimersA) = 0;
        GlobalAt<uint32_t>(mm::kTimersB) = 0;
        GlobalAt<uint8_t>(mm::kSetBusy) = 0;
        GlobalAt<uint8_t>(mm::kInUpdate) = 0;

        std::vector<uint8_t> refObj(0x100, 0);
        void* ro = refObj.data();
        ref::CallThis<void*>(mm::kCtor, ro);
        MouseManager mine(st.ui, display, hotSpots);
        static std::mt19937 resetStream(1212);
        std::string d;
        const int steps = Between(r, 5, 40);
        for (int k = 0; k < steps && d.empty(); ++k) {
            static const int kVar = std::getenv("H3_MM_VAR") ? std::atoi(std::getenv("H3_MM_VAR")) : 7;
            if (r() % 6 != 0 || k == 0 || !(kVar & 1)) {  // (else the pointer stays where it was: update's unchanged-position exit)
                const int edge = int(r() % 8);
                g_world.cursorX = r() % 5 == 0 ? Between(r, -100, W + 500) : Between(r, 0, W + 20);
                g_world.cursorY = r() % 5 == 0 ? Between(r, -100, H + 500) : Between(r, 0, H + 20);
                if (!(kVar & 2)) (void)0;
                else if (edge == 0) g_world.cursorX = Between(r, -40, 40);  // the pointer's rectangle clipped at an edge
                if (edge == 1) g_world.cursorX = Between(r, W - 40, W + 40);
                if (edge == 2) g_world.cursorY = Between(r, -40, 40);
                if (edge == 3) g_world.cursorY = Between(r, H - 40, H + 40);
            }
            g_world.iconic = r() % 12 == 0;
            g_world.ownThread = r() % 6 != 0;
            {  // uitest14, a stream of its own: the window moved between two steps (one in five) - the rectangle saved
               // inside the old screen position can pass the primary's right / bottom edge at the new origin, which
               // update's disjoint arm clips (0x50d40b, 0x50d429).
                std::mt19937 rw(uint32_t(c) * 7919u + uint32_t(k) * 104729u + 14u);
                if (k > 0 && rw() % 5 == 0) {
                    g_world.originX = Between(rw, g_world.primaryW - W, g_world.primaryW - W + 200);
                    g_world.originY = Between(rw, g_world.primaryH - H, g_world.primaryH - H + 200);
                }
            }
            if (r() % 3 == 0) uistand::g_clock += uint32_t(Between(r, 0, 300));
            const uint32_t clock0 = uistand::g_clock;
            // A trial on the port first: what the original does not define is not run on the image.
            const int op = k == 0 ? 0 : int(r() % 11);
            const int a = Between(r, -1, 30), setArg = r() % 6 == 0 ? -1 : int(r() % 5), b = int(r() % 2);
            std::function<void(MouseManager&)> myOp;
            std::function<void()> refOp;
            switch (op) {
            case 0:
                refOp = [&] { ref::CallThis<int>(mm::kOpen, ro, 3); };
                myOp = [&](MouseManager& m) { m.Open(3); };
                break;
            case 1:
                if (r() % 6) continue;
                refOp = [&] { ref::CallThis<void>(mm::kClose, ro); };
                myOp = [&](MouseManager& m) { m.Close(); };
                break;
            case 2:
            case 3:
                refOp = [&] { ref::CallThis<void>(mm::kSetPointer, ro, a, setArg); };
                myOp = [&](MouseManager& m) { m.SetPointer(a, setArg); };
                break;
            case 4:
                refOp = [&] { ref::CallThis<void>(mm::kUpdate, ro, b); };
                myOp = [&](MouseManager& m) { m.Update(b != 0); };
                break;
            case 5:
                refOp = [&] { ref::CallThis<void>(mm::kHide, ro); };
                myOp = [&](MouseManager& m) { m.HidePointer(); };
                break;
            case 6:
                refOp = [&] { ref::CallThis<void>(mm::kShow, ro, b); };
                myOp = [&](MouseManager& m) { m.ShowPointer(b != 0); };
                break;
            case 7:
            case 8:
                uistand::g_clock += uint32_t(Between(r, 0, 200));
                refOp = [&] { ref::CallThis<void>(mm::kCheckUpdate, ro); };
                myOp = [&](MouseManager& m) { m.CheckUpdate(); };
                break;
            case 9: {
                refOp = [&] {
                    int x = 0, y = 0;
                    ref::CallThis<void>(mm::kMouseCoords, ro, static_cast<void*>(&x), static_cast<void*>(&y));
                    g_ref.log.push_back("coords " + std::to_string(x) + " " + std::to_string(y));
                };
                myOp = [&](MouseManager& m) {
                    int x = 0, y = 0;
                    m.MouseCoords(x, y);
                    g_my.log.push_back("coords " + std::to_string(x) + " " + std::to_string(y));
                };
                break;
            }
            case 10:
                // uitest12: now and then mouseManager::reset GOG 0x50cc80 instead (open inlines it; its callers, the
                // window manager's set-up 0x4f7c00 and the pointer's re-creation 0x601a00, are not on the stand's
                // path), from a stream of its own.
                if (resetStream() % 4 == 0) {
                    refOp = [&] { ref::CallThis<void>(mm::kReset, ro); };
                    myOp = [&](MouseManager& m) { m.Reset(); };
                    break;
                }
                refOp = [&] { ref::CallThis<void>(mm::kShowSystemCursor, ro, b); };
                myOp = [&](MouseManager& m) { m.ShowSystemCursor(b != 0); };
                break;
            }
            const uint32_t clock1 = uistand::g_clock;
            {
                // The trial needs the port's surfaces as they are: run it on copies of everything.
                const Side keep = g_my;
                MouseManager trial = mine;
                trial.undefined = 0;
                myOp(trial);
                const bool undef = trial.undefined != 0;
                g_my = keep;
                uistand::g_clock = clock1;
                if (undef) {
                    ++undefinedCases;
                    continue;
                }
            }
            // Rarely the re-entry guard (an update interrupted by another) or a disabled pointer on both sides.
            const bool reentered = op == 4 && r() % 8 == 0 && (kVar & 4), disabled = op == 4 && r() % 8 == 0 && (kVar & 4);
            if (reentered) {
                GlobalAt<uint8_t>(mm::kInUpdate) = 1;
                mine.inUpdate = 1;
            }
            const int32_t keepDisable = mine.disableCount;
            if (disabled) {
                std::memcpy(refObj.data() + 0x60, &keepDisable, 4);
                const int32_t one = keepDisable + 1;
                std::memcpy(refObj.data() + 0x60, &one, 4);
                mine.disableCount = one;
            }
            const int sawBlits = int(g_ref.log.size());
            refOp();
            const uint32_t refEnd = uistand::g_clock;
            uistand::g_clock = clock1;
            myOp(mine);
            if (reentered) {
                GlobalAt<uint8_t>(mm::kInUpdate) = 0;
                mine.inUpdate = 0;
            }
            if (disabled) {
                std::memcpy(refObj.data() + 0x60, &keepDisable, 4);
                mine.disableCount = keepDisable;
            }
            if (uistand::g_clock != refEnd) d = "clock reads";
            for (size_t i = size_t(sawBlits); i < g_ref.log.size(); ++i) {
                if (g_ref.log[i].compare(0, 6, "blt 0 ") == 0) ++draws;
                if (g_ref.log[i].compare(0, 6, "blt 3 ") == 0 && g_ref.log[i].find(" 0 ") != std::string::npos) ++overlaps;
                if (op >= 7 && op <= 8 && g_ref.log[i].compare(0, 4, "lock") == 0) ++animations;
            }
            ++ops;
            (void)clock0;
            if (d.empty()) d = Compare(refObj.data(), mine);
            if (!d.empty()) d = "op " + std::to_string(k) + " (" + std::to_string(op) + "): " + d;
        }
        ref::CallThis<void>(mm::kClose, ro);
        mine.Close();
        DeleteCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(refObj.data() + 0x78));
        ++cases;
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    g_active = false;
    std::printf("  %d sequences, %d operations (%d undefined in the original, skipped), %d screen blits, %d overlapping "
                "moves, %d spell animations\n",
                cases, ops, undefinedCases, draws, overlaps, animations);
    CHECK(draws > 0);
    CHECK(overlaps > 0);
    CHECK(animations > 0);
    CHECK_EQ(bad, 0);
}
