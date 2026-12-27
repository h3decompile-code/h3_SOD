#include "app/platform.h"

#include "h3/ui/window.h"

#include "app/gpu_output.h"
#include "app/win.h"
#include <mmsystem.h>

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <utility>

#include "h3/ui/sprite.h"
#include "h3/content/text.h"

namespace app {

namespace {
constexpr int kKeyIsDown = 0x8000;  // GetKeyState
// WM_KEYDOWN's lParam: Alt held, the key was down before; both top bits set in WM_KEYUP's.
constexpr LPARAM kAltDown = 1 << 29, kWasDown = 1 << 30;
constexpr unsigned kKeyReleased = 0xc0000000u;
constexpr uint16_t kPointerKey = 0x07ff;  // rgBto16(0, 255, 255): the original pointer surface's colour key
Platform* g_platform = nullptr;
const h3::ui::RegisterWindowGlobal kRegisterPlatform(&g_platform);
const char kClassName[] = "H3GameWindow", kGpuClassName[] = "H3GamePicture";
// Between the program's window and a copy's child in it. To the program: these are done with the window. To the copy: what
// Windows told the window.
constexpr UINT kHostDisplay = WM_APP + 0x60, kHostFit = WM_APP + 0x61, kHostMaximize = WM_APP + 0x62;
constexpr UINT kToldSize = WM_APP + 0x68, kToldDrag = WM_APP + 0x69, kToldActive = WM_APP + 0x6a, kToldAll = WM_APP + 0x6b;
constexpr uint32_t kRgbOfPixel = 0xffffff;  // without the alpha of a 32-bit pixel
constexpr WORD kDibBits = 32;  // the screen shot's own DIB
constexpr UINT kHostWait = 5000;  // ms
constexpr UINT kWmDpiChanged = 0x02E0;  // WM_DPICHANGED (Windows 8.1)

// Per-monitor DPI awareness for the calling thread (Windows 10 1703+, looked up at run time): the window's pixels are
// the monitor's, whatever the desktop's scale is. Without it Windows gives the program scaled sizes and stretches the
// picture itself.
using SetThreadDpiFn = void*(WINAPI*)(void*);
void* g_prevDpiContext = nullptr;
bool g_dpiAware = false;
template <class Fn>
Fn User32(const char* name) {
    return reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleA("user32.dll"), name));
}
void EnterDpiAwareness() {
    const auto set = User32<SetThreadDpiFn>("SetThreadDpiAwarenessContext");
    if (g_dpiAware || !set) return;
    void* prev = set(reinterpret_cast<void*>(intptr_t(-4)));  // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    if (!prev) return;
    g_prevDpiContext = prev;
    g_dpiAware = true;
}
void LeaveDpiAwareness() {
    if (!g_dpiAware) return;
    if (const auto set = User32<SetThreadDpiFn>("SetThreadDpiAwarenessContext")) set(g_prevDpiContext);
    g_dpiAware = false;
}

int RectW(const RECT& r) { return r.right - r.left; }
int RectH(const RECT& r) { return r.bottom - r.top; }
MONITORINFO MonitorOf(void* hwnd) {
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoA(MonitorFromWindow(static_cast<HWND>(hwnd), MONITOR_DEFAULTTONEAREST), &mi);
    return mi;
}
// The room of a window's inside in the work area. (GetSystemMetrics' and AdjustWindowRect's frame is the main monitor's;
// with the frame of the monitor's own DPI where Windows has the function.)
Size InsideOf(const RECT& work, int dpi) {
    RECT frame{0, 0, 0, 0};
    const auto adjust = User32<BOOL(WINAPI*)(RECT*, DWORD, BOOL, DWORD, UINT)>("AdjustWindowRectExForDpi");
    if (!adjust || !adjust(&frame, WS_OVERLAPPEDWINDOW, FALSE, 0, UINT(dpi))) AdjustWindowRect(&frame, WS_OVERLAPPEDWINDOW, FALSE);
    return {RectW(work) - RectW(frame), RectH(work) - RectH(frame)};
}
// Every place of the window is set without taking the focus: the window has it already, or it is hidden.
constexpr UINT kPlace = SWP_NOACTIVATE | SWP_NOOWNERZORDER;
constexpr DWORD kWindowStyle = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
constexpr DWORD kCopyStyle = WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
constexpr DWORD kGpuStyle = WS_CHILD | WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS;  // disabled: the mouse is its parent's
constexpr DWORD kFullscreenStyle = WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;  // the task bar's button still minimises it
}  // namespace

void Platform::MakeSurfaces() {
    width_ = canvasW_ = h3::ui::Layout().w;
    height_ = canvasH_ = h3::ui::Layout().h;
    for (auto* s : {&pixels_, &primary_}) *s = std::make_unique<h3::ui::Bitmap16>(width_, height_);
    frameRows_ = std::make_unique<h3::ui::Bitmap16>(width_ + width_ % 2, height_);
    frame_ = std::make_unique<h3::ui::Bitmap16>();
    frame_->ReferencePart(*frameRows_, 0, 0, width_, height_);
}

Platform::Platform() {
    MakeSurfaces();
    g_platform = this;
    timeBeginPeriod(1);
}

// appExit GOG 0x4f7fa0's role: the window and the timer period released.
// not ported: cleanUpWinGraphics GOG 0x601890 (DirectDraw) — the platform's output. cleanUpMenus GOG 0x4f4b50 is App's
// (before the window goes).
Platform::~Platform() {
    gpu_.reset();
    if (hwnd_) DestroyWindow(static_cast<HWND>(hwnd_));
    DestroyCursor(cursor_);
    for (void* icon : icons_)
        if (icon) DestroyIcon(static_cast<HICON>(icon));
    LeaveDpiAwareness();
    timeEndPeriod(1);
    g_platform = nullptr;
}

bool Platform::Create(const char* title, bool visible) {
    MakeSurfaces();  // the player's resolution is known by now
    if (headless) return true;  // no window at all
    title_ = title;
    WNDCLASSA wc{};
    wc.lpfnWndProc = reinterpret_cast<WNDPROC>(&Platform::WndProc);
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.hCursor = nullptr;  // the game draws its own pointer
    wc.hIcon = LoadIconA(wc.hInstance, MAKEINTRESOURCEA(1));  // our own icon (src/app/res/h3_game.rc), if any
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = kClassName;
    wc.style = CS_DBLCLKS;
    RegisterClassA(&wc);
    wc.lpfnWndProc = reinterpret_cast<WNDPROC>(&Platform::GpuProc);
    wc.lpszClassName = kGpuClassName;
    wc.style = 0;
    RegisterClassA(&wc);
    EnterDpiAwareness();  // the thread keeps it for the window's messages and sizes
    if (!MakeWindow()) return false;
    FitWindow();
    std::string error;
    if (output.mode == OutputMode::kD3D11 && !StartGpu(error)) {
        if (log) log(h3::content::CoreText("output.d3d11Unavailable", {{"error", error}}));
        output.mode = OutputMode::kGdi;
        gpuAvailable_ = 0;
    }
    // The tests' own desktop has no text services: Windows waits two seconds for them at each change of the focus between programs.
    if (std::getenv("H3_NO_IME"))
        if (const HMODULE imm = LoadLibraryA("imm32.dll"))
            if (const auto off = reinterpret_cast<BOOL(WINAPI*)(DWORD)>(GetProcAddress(imm, "ImmDisableIME"))) off(0);  // this thread
    if (host) fullscreen_ = output.Fullscreen();  // as the window is: its copy was started so
    SetDisplay(output.display);
    if (log)
        log("output: " + Describe(output) + " (" + (gpu_ ? gpu_->Info() + ", " : "") + "surface " +
            SizeText({width_, height_}) + ", client " + SizeText(Client()) + ", dpi " + std::to_string(MonitorDpi()) + ")");
    if (visible) {
        ShowWindow(static_cast<HWND>(hwnd_), SW_SHOWNORMAL);
        UpdateWindow(static_cast<HWND>(hwnd_));
    }
    return true;
}

bool Platform::MakeWindow() {
    if (host) {
        RECT inside{};
        GetClientRect(static_cast<HWND>(TopWindow()), &inside);
        hwnd_ = CreateWindowA(kClassName, title_.c_str(), kCopyStyle, 0, 0, inside.right, inside.bottom, static_cast<HWND>(TopWindow()), nullptr,
                              GetModuleHandleA(nullptr), nullptr);
        return hwnd_ != nullptr;
    }
    hwnd_ = CreateWindowA(kClassName, title_.c_str(), kWindowStyle, CW_USEDEFAULT, CW_USEDEFAULT, width_, height_,
                          nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
    return hwnd_ != nullptr;
}

bool Platform::StartGpu(std::string& error) {
    RECT inside{};
    GetClientRect(static_cast<HWND>(hwnd_), &inside);
    gpuWindow_ = CreateWindowA(kGpuClassName, "", kGpuStyle, 0, 0, std::max(1L, inside.right), std::max(1L, inside.bottom), static_cast<HWND>(hwnd_), nullptr,
                               GetModuleHandleA(nullptr), nullptr);
    auto out = std::make_unique<GpuOutput>();
    if (!gpuWindow_ || !out->Create(gpuWindow_, output, error)) {
        out.reset();
        DropGpu();
        return false;
    }
    gpu_ = std::move(out);
    return true;
}

void Platform::DropGpu() {
    gpu_.reset();
    if (void* const window = std::exchange(gpuWindow_, nullptr)) DestroyWindow(static_cast<HWND>(window));
}

intptr_t __stdcall Platform::GpuProc(void* hwnd, unsigned msg, uintptr_t wp, intptr_t lp) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT && g_platform && g_platform->gpuWindow_ == hwnd && g_platform->gpu_) g_platform->gpu_->Redraw();
    return intptr_t(DefWindowProcA(static_cast<HWND>(hwnd), msg, wp, lp));
}

// --- one window for the program and its copies ---

bool Platform::AskHost(unsigned what, uintptr_t wp, intptr_t lp) {
    if (!host) return false;
    DWORD_PTR result = 0;
    SendMessageTimeoutA(static_cast<HWND>(TopWindow()), what, wp, lp, SMTO_ABORTIFHUNG, kHostWait, &result);
    // The answer: the size of the window's inside when it is no full screen, which may be another now.
    if (const Size window{LOWORD(result), HIWORD(result)}; window.w && window != output.window) {
        output.window = window;
        if (windowSized) windowSized();
    }
    return true;
}

void Platform::SetCopy(uintptr_t child) {
    if (copy_ == child || !hwnd_) return;
    const HWND own = static_cast<HWND>(hwnd_), before = reinterpret_cast<HWND>(copy_), now = reinterpret_cast<HWND>(child);
    copy_ = child;
    if (log) log(std::string("window: ") + (child ? "a copy's picture" : "its own picture") + " at " + std::to_string(GetTickCount64()) + " ms");
    if (now) {
        RECT inside{};
        GetClientRect(own, &inside);
        SetWindowPos(now, HWND_TOP, 0, 0, inside.right, inside.bottom, SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_ASYNCWINDOWPOS);
        // The player may have made the window another one while this copy was on its way.
        PostMessageA(now, kToldAll, MAKELONG(output.window.w, output.window.h), MAKELONG(int(output.display), maximized_));
        if (gpuWindow_) ShowWindow(static_cast<HWND>(gpuWindow_), SW_HIDE);  // a swap chain's picture may lie over a sibling's
    } else {
        if (gpuWindow_) ShowWindow(static_cast<HWND>(gpuWindow_), SW_SHOWNA);
        Repaint();
    }
    if (before && IsWindow(before)) ShowWindowAsync(before, SW_HIDE);
    if (const HWND has = GetFocus(); has == own || (has && has == before) || GetForegroundWindow() == own) SetFocus(now ? now : own);
}

bool Platform::CopyMessage(unsigned msg, uintptr_t wp, intptr_t lp) {
    if (msg == kHostDisplay || msg == kHostFit || msg == kHostMaximize) {
        if (msg == kHostDisplay) {
            SetDisplay(DisplayMode(wp));
            if (displayToggled) displayToggled();
        } else if (msg == kHostFit) {
            output.window = {int(wp), int(lp)};
            if (windowSized) windowSized();
            FitWindow();
        } else {
            Maximize(wp != 0);
        }
        return true;
    }
    const HWND copy = reinterpret_cast<HWND>(copy_);
    if (!copy) return false;
    switch (msg) {
    case WM_SIZE:
        if (wp == SIZE_MINIMIZED) return false;
        SetWindowPos(copy, nullptr, 0, 0, LOWORD(lp), HIWORD(lp), SWP_NOACTIVATE | SWP_NOZORDER | SWP_ASYNCWINDOWPOS);  // it may be busy
        PostMessageA(copy, kToldSize, wp, fullscreen_);
        return false;  // our own picture follows too
    case WM_ENTERSIZEMOVE:
        PostMessageA(copy, kToldDrag, msg, 0);
        return false;
    case WM_EXITSIZEMOVE:
        PostMessageA(copy, kToldDrag, msg, clientBeforeDrag_.w && Client() != clientBeforeDrag_);
        return false;
    case WM_ACTIVATEAPP:
        PostMessageA(copy, kToldActive, wp, 0);
        return false;
    case WM_SETFOCUS:
        SetFocus(copy);
        return true;
    case WM_CLOSE:
        PostMessageA(copy, WM_CLOSE, 0, 0);
        return true;
    default:
        return false;
    }
}

bool Platform::GpuAvailable() {
    if (gpu_) return true;
    if (gpuAvailable_ < 0) {  // on a window of its own: the game's one must stay drawable by GDI
        HWND h = CreateWindowA("STATIC", "", WS_POPUP, 0, 0, 8, 8, nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
        std::string error;
        gpuAvailable_ = h && GpuOutput().Create(h, output, error) ? 1 : 0;
        if (h) DestroyWindow(h);
    }
    return gpuAvailable_ == 1;
}

Size Platform::Monitor() const {
    if (!hwnd_) return {width_, height_};
    const MONITORINFO mi = MonitorOf(hwnd_);
    return {RectW(mi.rcMonitor), RectH(mi.rcMonitor)};
}

Desktop Platform::PrimaryDesktop() {
    EnterDpiAwareness();
    Desktop d;
    d.monitor = {GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    const auto dpi = User32<UINT(WINAPI*)()>("GetDpiForSystem");
    if (dpi && g_dpiAware) d.dpi = int(dpi());
    RECT work;
    d.room = d.monitor;
    if (SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0)) d.room = InsideOf(work, d.dpi);
    return d;
}

Desktop Platform::CurrentDesktop() const {
    Desktop d;
    d.dpi = MonitorDpi();
    d.monitor = Monitor();
    d.room = hwnd_ ? InsideOf(MonitorOf(hwnd_).rcWork, d.dpi) : d.monitor;
    return d;
}

int Platform::MonitorDpi() const {
    constexpr int kUnscaled = 96;
    if (!hwnd_ || !g_dpiAware) return kUnscaled;
    const auto get = User32<UINT(WINAPI*)(HWND)>("GetDpiForWindow");
    const int dpi = get ? int(get(static_cast<HWND>(hwnd_))) : 0;
    return dpi ? dpi : kUnscaled;
}

Size Platform::Client() const {
    if (!hwnd_ || IsIconic(static_cast<HWND>(TopWindow()))) return {};
    RECT rc;
    GetClientRect(static_cast<HWND>(hwnd_), &rc);
    return {rc.right, rc.bottom};
}

Size Platform::SurfaceFor(const OutputSettings& s) const {
    Size game = s.Game(Monitor());
    if (column) game.w -= column(game);
    return game;
}

void Platform::RebuildSurfaces() {
    const Size before{width_, height_};
    MakeSurfaces();
    if (board_) FitBoard();  // the old one would show the new picture's upper left part
    canvasX_ = canvasY_ = 0;
    canvasBeyond_ = false;
    pointerValid_ = false;  // made for the old pixels: App sets it again
    // The pointer stays where it is on the picture. Cut off at the new edge instead, it would scroll the map.
    mouseX_ = mouseX_ * width_ / before.w, mouseY_ = mouseY_ * height_ / before.h;
    if (hwnd_) InvalidateRect(static_cast<HWND>(hwnd_), nullptr, FALSE);
}

void Platform::FitWindow() {
    if (host) return;  // asked for by ApplyOutput alone: the window is there already
    HWND h = static_cast<HWND>(hwnd_);
    refit_ = fullscreen_;
    if (fullscreen_ || IsZoomed(h) || IsIconic(h)) return;
    RECT wr, cr;
    GetWindowRect(h, &wr);
    GetClientRect(h, &cr);
    const int frameW = RectW(wr) - cr.right, frameH = RectH(wr) - cr.bottom;  // with the menu bar
    const RECT work = MonitorOf(h).rcWork;
    const Size client = WindowClient(output.window, {RectW(work) - frameW, RectH(work) - frameH});
    const int w = client.w + frameW, hgt = client.h + frameH;
    const int x = std::max(int(work.left), std::min(int(wr.left + wr.right - w) / 2, int(work.right) - w));
    const int y = std::max(int(work.top), std::min(int(wr.top + wr.bottom - hgt) / 2, int(work.bottom) - hgt));
    SetWindowPos(h, nullptr, x, y, w, hgt, kPlace | SWP_NOZORDER);
}

uint32_t Platform::Time() const { return clock ? clock() : timeGetTime(); }

bool Platform::KeyHeld(int virtualKey) const {
    const int held = virtualKey == VK_SHIFT ? 1 : virtualKey == VK_CONTROL ? 4 : virtualKey == VK_MENU ? 0x20 : virtualKey == 'A' ? kHeldA : 0;
    if (headless) return (qualifiers & held) != 0;
    if (recordedKeys >= 0 && held) return (recordedKeys & held) != 0;
    if ((heldByScript & held) || (heldKeyByScript && virtualKey == heldKeyByScript)) return true;
    if (ownKeysOnly || unattended) return false;
    return (GetKeyState(virtualKey) & kKeyIsDown) != 0;
}

int Platform::Qualifiers() const {
    return (headless ? qualifiers : recordedKeys >= 0 ? recordedKeys : HeldNow()) & ~kHeldA;
}

int Platform::HeldNow() const {
    int q = heldByScript;
    if (heldKeyByScript == 'A') q |= kHeldA;
    if (ownKeysOnly || unattended) return q;
    if (GetKeyState(VK_SHIFT) & kKeyIsDown) q |= h3::ui::kModShift;
    if (GetKeyState(VK_CONTROL) & kKeyIsDown) q |= h3::ui::kModControl;
    if (GetKeyState(VK_MENU) & kKeyIsDown) q |= h3::ui::kModAlt;
    if (GetKeyState('A') & kKeyIsDown) q |= kHeldA;
    return q;
}

void Platform::SetPointerImage(const h3::res::Def* def, const h3::res::BlendMasks& masks, int frame, int hotX, int hotY) {
    pointerValid_ = false;
    cursorPicture_ = {};
    if (!def) return;
    const h3::res::DefFrame* f = h3::ui::SpriteFrame(*def, 0, frame);
    if (!f) return;
    constexpr int kPointerSide = 64;
    // The pointer surface: 64 x 64 filled with the colour key, the frame drawn over it (DrawPointer).
    pointer_ = std::make_unique<h3::ui::Bitmap16>(kPointerSide, kPointerSide);
    pointer_->FillColour(0, 0, kPointerSide, kPointerSide, kPointerKey);
    h3::ui::SpriteDrawPointer(*def, masks, frame, *pointer_, 0, 0, false);
    hotX_ = hotX;
    hotY_ = hotY;
    pointerValid_ = true;
    cursorPicture_ = CursorFromFrame(*def, masks, frame, hotX, hotY);
    if (lent_) return;  // it keeps its look
    UpdateCursor();
    if (!SystemCursor()) Refresh();
}

int Platform::RefreshPeriod() const {
    constexpr int kUsual = 60, kSecondMs = 1000;
    DEVMODEA mode{};
    mode.dmSize = sizeof(mode);
    // 0 and 1: the display's own rate, not named.
    const bool named = hwnd_ && EnumDisplaySettingsA(nullptr, ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 1;
    const int rate = named ? int(mode.dmDisplayFrequency) : kUsual;
    return std::max(1, (kSecondMs + rate / 2) / rate);
}

void Platform::MouseCoords(int& x, int& y) const {
    x = mouseX_, y = mouseY_;
    ToCanvas(x, y);
}

void Platform::ToCanvas(int& x, int& y) const {
    if (canvasW_ == width_ && canvasH_ == height_) return;
    x -= canvasX_, y -= canvasY_;
    if (canvasBeyond_) return;
    x = std::min(std::max(x, 0), canvasW_ - 1);
    y = std::min(std::max(y, 0), canvasH_ - 1);
}

void Platform::FeedMouse(unsigned winMsg, int x, int y) {
    ToCanvas(x, y);
    Feed(winMsg, long(MAKELPARAM(x, y)));
}

void Platform::ShowPointer(bool on) {
    if (pointerOn_ == on) return;
    pointerOn_ = on;
    if (!SystemCursor() && !pointerStays) Refresh();
}

void Platform::QuickViewPointer(bool on) {
    quickView_ = on;
    if (SystemCursor()) SetCursorNow();
}

// It goes from the picture to Windows or back. Windows' one is shown first and taken away last: where both are, they lie one over the other.
std::string Platform::PointerText() const {
    if (SystemCursor()) return quickView_ ? "none" : "windows";
    const bool seen = (pointerOn_ || pointerStays) && pointerValid_;
    return !seen ? "none" : std::string(pointerApart_ ? "apart " : "drawn ") + std::to_string(pointerApart_ ? drawnX_ : mouseX_) + "," + std::to_string(pointerApart_ ? drawnY_ : mouseY_);
}

void Platform::PointerApart(bool on) {
    if (std::exchange(pointerApart_, on) == on || !output.systemCursor || !hwnd_ || lent_) return;
    SetCursorNow();
    Refresh();
}

void Platform::LendPointer(bool on) {
    if (lent_ == on || !hwnd_) return;
    if (on) {
        const bool was = SystemCursor();
        lent_ = true;
        UpdateCursor();
        if (!was) Refresh();
        return;
    }
    lent_ = false;
    if (!SystemCursor()) Refresh();
    UpdateCursor();
}

void Platform::UpdateCursor() {
    void* const old = cursor_;
    cursor_ = nullptr;
    if (hwnd_ && (lent_ || output.systemCursor)) {
        const Size client = Client();
        const Viewport v = FitViewport(client.w, client.h, width_, height_);
        cursor_ = MakeCursor(ScaleCursor(cursorPicture_, {width_, height_}, {v.w, v.h}, output.filter));
    }
    SetCursorNow();
    DestroyCursor(old);
}

void Platform::SetCursorNow() const {
    POINT at;
    if (!hwnd_ || !GetCursorPos(&at) || WindowFromPoint(at) != hwnd_) return;
    RECT client;
    GetClientRect(static_cast<HWND>(hwnd_), &client);
    ScreenToClient(static_cast<HWND>(hwnd_), &at);
    if (PtInRect(&client, at)) SetCursor(static_cast<HCURSOR>(WindowCursor()));
}

// robAppBlit GOG 0x5ffe70 copies only the rectangle from the back buffer to the primary surface. Copying the whole
// buffer showed what the game had drawn outside the rectangle but not blitted: during a combat attack powEffect's
// drawFrame redraws the bare background into the whole buffer (drawBackground after setupAnimation) and the stacks,
// obstacles and grid only inside the effect's extent, then updates only the extent - every stack and the grid vanished
// from the display until the animation ended (a hand playtest, 2026-11-20).
void Platform::Present(int left, int top, int right, int bottom) {
    // drawing only: CSprite::Draw GOG 0x47bcf0 - robAppBlit's software pointer over the blit (the platform's pointer).
    // not ported: ddsd GOG 0x6006e0 - DirectDraw's error report, run only on a DDERR result (no DirectDraw here).
    // Inlined here: Bitmap16Bit::reference GOG 0x44e250 and ddBlit GOG 0x6001d0 (the surfaces are this platform's
    // arrays: the rectangle copied from the back buffer to the primary one)
    const int l = left < 0 ? 0 : left, t = top < 0 ? 0 : top;
    const int r = right > width_ ? width_ : right, b = bottom > height_ ? height_ : bottom;
    if (l < r && t < b) pixels_->Draw(l, t, r - l, b - t, *primary_, l, t, false);
    Show();
    if (presented) presented(left, top, right, bottom);
}

void Platform::Refresh() { Show(); }

void Platform::Note(const std::string& text) {
    constexpr DWORD kShownFor = 1500;
    note_ = text;
    noteUntil_ = GetTickCount() + kShownFor;
    Show();
}

namespace {
bool IsPointerKey(uint16_t c) { return c == kPointerKey; }
bool IsPointerKey(uint32_t c) { return h3::res::Narrow565(c) == kPointerKey; }
}  // namespace

// The pointer's pixels but its key, over the frame.
void Platform::DrawPointer(h3::ui::Bitmap16& to) const {
    const int x0 = (pointerApart_ ? drawnX_ : mouseX_) - hotX_, y0 = (pointerApart_ ? drawnY_ : mouseY_) - hotY_;
    to.WithPixels([&](auto type) {
        using P = decltype(type);
        for (int y = std::max(0, -y0); y < pointer_->Height() && y0 + y < height_; ++y) {
            const P* const row = pointer_->Row<P>(0, y);
            P* const out = to.Row<P>(0, y0 + y);
            for (int x = std::max(0, -x0); x < pointer_->Width() && x0 + x < width_; ++x)
                if (!IsPointerKey(row[x])) out[x0 + x] = row[x];
        }
    });
}

const h3::ui::Bitmap16& Platform::Frame() {
    ShowOwed();
    if (board_) return *board_;
    if (!SystemCursor() || quickView_ || !pointerValid_) return *frame_;
    if (!shot_ || shot_->Width() != width_ || shot_->Height() != height_ || shot_->Deep() != frame_->Deep())
        shot_ = std::make_unique<h3::ui::Bitmap16>(width_, height_);
    frame_->Draw(0, 0, width_, height_, *shot_, 0, 0, false);
    DrawPointer(*shot_);
    return *shot_;
}

void Platform::Show() {
    if (showNothing || holds_) return;
    if (showEvery) {
        const uint32_t now = timeGetTime();
        late_ = now - shownAt_ < uint32_t(showEvery);
        if (late_) return;
        shownAt_ = now;
    } else {
        late_ = false;
    }
    // A hover in a battle presents a dozen times between two pictures of the display: made whole for each, they held the game for a tenth of a second.
    owed_ = gpu_ && !gpu_->HasRoom();
    if (owed_) return;
    Compose();
    PresentBoard();
}

namespace {
uint64_t SumOf(const h3::ui::Bitmap16& b) {
    constexpr uint64_t kStart = 14695981039346656037ull, kMix = 1099511628211ull;
    uint64_t sum = kStart;
    const uint32_t seen = b.Deep() ? 0xffffff : 0xffffffff;
    const size_t bytes = size_t(b.Width()) * size_t(b.PixelBytes());
    for (int y = 0; y < b.Height(); ++y) {
        const uint8_t* const row = reinterpret_cast<const uint8_t*>(b.Bytes(0, y));
        for (size_t x = 0; x + sizeof(uint32_t) <= bytes; x += sizeof(uint32_t)) {
            uint32_t v;
            std::memcpy(&v, row + x, sizeof v);
            sum = (sum ^ (v & seen)) * kMix;
        }
    }
    return sum;
}
}  // namespace

bool Platform::Settled(std::string& why) {
    why = std::string(holds_ ? " held" : "") + (late_ ? " late" : "") + (owed_ ? " owed" : "") + (pointerMoved_ ? " pointer" : "");
    Compose();
    const bool same = SumOf(Whole()) == shownSum_;
    if (!same) why += " another picture";
    return same;
}

void Platform::ShowOwed() {
    const bool late = std::exchange(late_, false);
    if (!std::exchange(owed_, false) && !late) return;
    Compose();
    PresentBoard();
}

void Platform::Compose() {
    composedAt_ = timeGetTime();
    primary_->Draw(0, 0, width_, height_, *frame_, 0, 0, false);
    if ((pointerOn_ || pointerStays) && pointerValid_ && !SystemCursor()) DrawPointer(*frame_);
    if (!note_.empty() && drawNote) drawNote(*frame_, note_);
    if (output.fps && drawCounter) drawCounter(*frame_, fpsShown_);
    if (board_) frame_->Draw(0, 0, width_, height_, *board_, gameX_, gameY_, false);
    if (board_ && overBoard) overBoard(*board_);
}

void Platform::PresentBoard() {
    const h3::ui::Bitmap16& whole = Whole();
    if (sumsShown) shownSum_ = SumOf(whole);
    if (gpu_) {
        gpu_->Present(whole.Bytes(0, 0), whole.Width(), whole.Height(), whole.Pitch(),
                      whole.Deep() ? SurfaceFormat::kXrgb8888 : SurfaceFormat::kRgb565);
        if (const std::string error = gpu_->TakeFilterError(); !error.empty() && log) log(error);
    } else if (hwnd_) {
        Paint();
    }
    if (shown) shown();
    if (lag_ && !(gpu_ && gpu_->Waits())) lag_->Shown();
    if (output.fps) CountPresent();
}

// --- the frame counter (not the original's) ---

// Pictures a second while the screen moves. The game presents only when the screen changes, so a pause longer than the
// slowest animation's step is a still screen, not a slow game: the count begins anew after it.
void Platform::CountPresent() {
    constexpr double kWindow = 1.0, kStill = 0.3;  // seconds
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    const auto seconds = [&](long long since) { return double(now.QuadPart - since) / double(freq.QuadPart); };
    if (fpsWindowStart_ == 0 || seconds(fpsLastPresent_) > kStill) fpsWindowStart_ = now.QuadPart, fpsPresents_ = 0;
    else ++fpsPresents_;
    fpsLastPresent_ = now.QuadPart;
    const double elapsed = seconds(fpsWindowStart_);
    if (elapsed < kWindow) return;
    fpsShown_ = std::max(1, int(std::lround(fpsPresents_ / elapsed)));
    fpsWindowStart_ = now.QuadPart;
    fpsPresents_ = 0;
}

void Platform::Paint() {
    if (!hwnd_) return;
    HDC dc = GetDC(static_cast<HWND>(hwnd_));
    PaintOn(dc);
    ReleaseDC(static_cast<HWND>(hwnd_), dc);
}

void Platform::PaintOn(void* to) {
    HDC dc = static_cast<HDC>(to);
    struct {
        BITMAPINFOHEADER h;
        DWORD masks[3];
    } bi{};
    bi.h.biSize = sizeof(BITMAPINFOHEADER);
    const h3::ui::Bitmap16& whole = Whole();
    const Size picture = Shown();
    bi.h.biWidth = whole.Pitch() / whole.PixelBytes();
    bi.h.biHeight = -picture.h;
    bi.h.biPlanes = 1;
    bi.h.biBitCount = WORD(whole.PixelBytes() * 8);
    bi.h.biCompression = whole.Deep() ? BI_RGB : BI_BITFIELDS;  // a 32-bit DIB is B, G, R, unused as our pixels
    constexpr DWORD kMasks565[] = {0xf800, 0x07e0, 0x001f};
    std::copy(std::begin(kMasks565), std::end(kMasks565), bi.masks);
    const Size client = Client();
    if (client.w <= 0 || client.h <= 0) return;
    const Viewport v = FitViewport(client.w, client.h, picture.w, picture.h);
    HBRUSH black = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    const RECT bars[4] = {{0, 0, client.w, v.y},
                          {0, v.y + v.h, client.w, client.h},
                          {0, v.y, v.x, v.y + v.h},
                          {v.x + v.w, v.y, client.w, v.y + v.h}};
    for (const RECT& b : bars)
        if (b.right > b.left && b.bottom > b.top) FillRect(dc, &b, black);
    // GDI knows two ways to scale: whole pixels or a blend of them. A whole scale needs no blend.
    const bool exact = v.w % picture.w == 0 && v.h % picture.h == 0;
    const bool same = v.w == picture.w && v.h == picture.h;
    const bool blend = (output.filter == OutputFilter::kLinear && !same) ||
                       (output.filter == OutputFilter::kSharp && !exact);
    SetStretchBltMode(dc, blend ? HALFTONE : COLORONCOLOR);
    if (blend) SetBrushOrgEx(dc, 0, 0, nullptr);
    if (!blend && !same) {
        // GDI doubles other columns and rows in a window than in a bitmap of memory (SaveShown's, of a window not shown yet).
        constexpr int kRowUnit = 4;  // bytes: a DIB's rows
        const int stride = (v.w * whole.PixelBytes() + kRowUnit - 1) / kRowUnit * kRowUnit;
        scaled_.resize(size_t(stride) * size_t(v.h));
        ScaleNearest(whole.Bytes(0, 0), picture.w, picture.h, whole.Pitch(), whole.PixelBytes(), scaled_.data(), v.w, v.h, stride);
        bi.h.biWidth = stride / whole.PixelBytes(), bi.h.biHeight = -v.h;
        StretchDIBits(dc, v.x, v.y, v.w, v.h, 0, 0, v.w, v.h, scaled_.data(), reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, SRCCOPY);
        return;
    }
    StretchDIBits(dc, v.x, v.y, v.w, v.h, 0, 0, picture.w, picture.h, whole.Bytes(0, 0), reinterpret_cast<BITMAPINFO*>(&bi),
                  DIB_RGB_COLORS, SRCCOPY);
}

void Platform::ClientToShown(int cx, int cy, int& x, int& y) const {
    const Size client = Client(), picture = Shown();
    MapToSurface(FitViewport(client.w, client.h, picture.w, picture.h), picture.w, picture.h, cx, cy, x, y);
}

void Platform::ShownToClient(int x, int y, int& cx, int& cy) const {
    const Size client = Client(), picture = Shown();
    const Viewport v = FitViewport(client.w, client.h, picture.w, picture.h);
    cx = v.x + (2 * x + 1) * v.w / (2 * std::max(1, picture.w)),
    cy = v.y + (2 * y + 1) * v.h / (2 * std::max(1, picture.h));
}

void Platform::ClientToSurface(int cx, int cy, int& x, int& y) const {
    ClientToShown(cx, cy, x, y);
    if (!board_) return;
    x = std::min(std::max(x - gameX_, 0), width_ - 1);
    y = std::min(std::max(y - gameY_, 0), height_ - 1);
}

void Platform::SetBoard(Size whole, int gameX, int gameY) {
    board_.reset(), boardRows_.reset();
    if (whole.w > 0 && whole.h > 0) {
        boardRows_ = std::make_unique<h3::ui::Bitmap16>(whole.w + whole.w % 2, whole.h);  // GDI's rows are whole dwords
        board_ = std::make_unique<h3::ui::Bitmap16>();
        board_->ReferencePart(*boardRows_, 0, 0, whole.w, whole.h);
    }
    gameX_ = gameX, gameY_ = gameY;
}

void Platform::FitBoard() {
    const Size whole = output.Game(Monitor());
    const int beside = whole.h == height_ ? std::max(0, whole.w - width_) : 0;
    SetBoard({width_ + beside, height_}, column && column(whole) == beside ? 0 : beside / 2, 0);
}

void Platform::PlaceWindow(const WindowPlacing& p) {
    if (!hwnd_ || host || p.w <= 0 || p.h <= 0) return;
    HWND h = static_cast<HWND>(hwnd_);
    if (fullscreen_) {  // on the monitor of that window, which it is again after Alt+Enter
        const int rect[4] = {p.x, p.y, p.x + p.w, p.y + p.h};
        std::copy(std::begin(rect), std::end(rect), windowedRect_);
        SetWindowPos(h, nullptr, p.x, p.y, 0, 0, kPlace | SWP_NOZORDER | SWP_NOSIZE);
        CoverMonitor();
        refit_ = false;
        return;
    }
    Maximize(false);
    SetWindowPos(h, nullptr, p.x, p.y, p.w, p.h, kPlace | SWP_NOZORDER);
    if (p.maximized) Maximize(true);
}

WindowPlacing Platform::Placing() const {
    WindowPlacing p;
    RECT r{windowedRect_[0], windowedRect_[1], windowedRect_[2], windowedRect_[3]};
    if (hwnd_ && !fullscreen_) {
        HWND h = static_cast<HWND>(TopWindow());
        p.maximized = IsZoomed(h) != 0;
        WINDOWPLACEMENT normal{};
        normal.length = sizeof normal;
        if ((p.maximized || IsIconic(h)) && !maximizedHidden_ && GetWindowPlacement(h, &normal)) {
            const MONITORINFO mi = MonitorOf(hwnd_);  // that rectangle is told from the work area's corner
            r = normal.rcNormalPosition;
            OffsetRect(&r, mi.rcWork.left - mi.rcMonitor.left, mi.rcWork.top - mi.rcMonitor.top);
        } else if (!maximizedHidden_) {
            GetWindowRect(h, &r);
        }
    }
    p.x = r.left, p.y = r.top, p.w = RectW(r), p.h = RectH(r);
    return p;
}

// A hidden window is maximized without being shown: Windows knows no such thing, so ShowWindowNow does it anew.
void Platform::Maximize(bool on) {
    if (!hwnd_ || fullscreen_ || AskHost(kHostMaximize, on)) return;
    HWND h = static_cast<HWND>(hwnd_);
    if ((IsZoomed(h) != 0) == on) return;
    if (IsWindowVisible(h)) return void(ShowWindow(h, on ? SW_SHOWMAXIMIZED : SW_SHOWNOACTIVATE));
    const LONG style = GetWindowLongA(h, GWL_STYLE);
    if (on) {
        RECT r;
        GetWindowRect(h, &r);
        const int rect[4] = {r.left, r.top, r.right, r.bottom};
        std::copy(std::begin(rect), std::end(rect), windowedRect_);
        SetWindowLongA(h, GWL_STYLE, style | WS_MAXIMIZE);
        const RECT work = MonitorOf(hwnd_).rcWork;
        SetWindowPos(h, nullptr, work.left, work.top, RectW(work), RectH(work), kPlace | SWP_NOZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLongA(h, GWL_STYLE, style & ~LONG(WS_MAXIMIZE));
        SetWindowPos(h, nullptr, windowedRect_[0], windowedRect_[1], windowedRect_[2] - windowedRect_[0], windowedRect_[3] - windowedRect_[1],
                     kPlace | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
    maximized_ = maximizedHidden_ = on;
    TakeWindowSize();
}

bool Platform::PresentedPicture(std::vector<uint32_t>& pixels, Size& size) {
    ShowOwed();
    return gpu_ && gpu_->ReadBack(pixels, size);
}

void Platform::ShowWindowNow() {
    if (!hwnd_) return;
    HWND h = static_cast<HWND>(hwnd_);
    if (host) return;  // the program shows it, when it is told that all is ready
    if (maximizedHidden_) {
        Maximize(false);
        ShowWindow(h, SW_SHOWMAXIMIZED);
    }
    ShowWindow(h, IsZoomed(h) ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);  // the usual one would restore a maximized window
    SetForegroundWindow(h);
    UpdateWindow(h);
}

void Platform::CoverMonitor() {
    const RECT m = MonitorOf(hwnd_).rcMonitor;
    SetWindowPos(static_cast<HWND>(hwnd_), HWND_TOP, m.left, m.top, RectW(m), RectH(m), kPlace | SWP_FRAMECHANGED);
}

// Borderless fullscreen: the window without its frame over the whole monitor it is on; back to the saved rectangle.
void Platform::SetDisplay(DisplayMode d) {
    output.display = d;
    const bool on = output.Fullscreen();
    if (!hwnd_ || on == fullscreen_) return;
    if (host) {
        fullscreen_ = on;
        AskHost(kHostDisplay, uintptr_t(d));
        return Repaint();
    }
    HWND h = static_cast<HWND>(hwnd_);
    if (on && fullscreenChanged) fullscreenChanged(true);  // the menu removed while windowed
    if (on) {
        if (maximizedHidden_) Maximize(false);
        const bool zoomed = IsZoomed(h) != 0;
        if (zoomed || IsIconic(h)) ShowWindow(h, SW_RESTORE);
        if (zoomed) TakeWindowSize();  // the size the window comes back to
        RECT wr;
        GetWindowRect(h, &wr);
        windowedRect_[0] = wr.left, windowedRect_[1] = wr.top, windowedRect_[2] = wr.right, windowedRect_[3] = wr.bottom;
        SetWindowLongA(h, GWL_STYLE, LONG(kFullscreenStyle | (GetWindowLongA(h, GWL_STYLE) & WS_VISIBLE)));
        fullscreen_ = true;
        CoverMonitor();
    } else {
        SetWindowLongA(h, GWL_STYLE, LONG(kWindowStyle | (GetWindowLongA(h, GWL_STYLE) & WS_VISIBLE)));
        fullscreen_ = false;
        SetWindowPos(h, HWND_NOTOPMOST, windowedRect_[0], windowedRect_[1], windowedRect_[2] - windowedRect_[0],
                     windowedRect_[3] - windowedRect_[1], kPlace | SWP_FRAMECHANGED);
        if (refit_) FitWindow();
    }
    if (!on && fullscreenChanged) fullscreenChanged(false);  // the menu back on the windowed window
    Repaint();
}

void Platform::Repaint() {
    if (gpu_) gpu_->Redraw();
    else if (hwnd_) InvalidateRect(static_cast<HWND>(hwnd_), nullptr, FALSE);
}

void Platform::TakeWindowSize() {
    const Size client = Client();
    if (client.w < kSmallestWindow.w || client.h < kSmallestWindow.h || client == output.window) return;
    output.window = client;
    if (windowSized) windowSized();
}

bool Platform::ApplyOutput(const OutputSettings& s, std::string* error) {
    const OutputMode mode = output.mode;
    const Size window = output.window;
    output = s;
    output.mode = mode;
    bool made = true;
    if (s.mode != mode && hwnd_) {
        std::string why;
        if (s.mode == OutputMode::kD3D11) {
            output.mode = s.mode;
            made = StartGpu(why);
            if (!made) {
                output.mode = OutputMode::kGdi;
                gpuAvailable_ = 0;
            }
        } else {
            DropGpu();
            output.mode = s.mode;
        }
        if (log) log("output: " + Describe(output) + (made ? "" : " (" + why + ")"));
        if (error) *error = why;
    }
    if (gpu_) {
        gpu_->SetFilter(output.filter);
        gpu_->SetVsync(output.vsync);
    }
    SetDisplay(output.display);
    if (hwnd_ && output.window != window && !AskHost(kHostFit, uintptr_t(output.window.w), output.window.h)) FitWindow();
    UpdateCursor();
    Show();
    return made;
}

namespace {
// The first icon group's name: a number, or a string copied (the enumeration's pointer is valid in the callback only).
struct IconGroup {
    LPCSTR id = nullptr;
    std::string text;
    LPCSTR Name() const { return text.empty() ? id : text.c_str(); }
};
BOOL CALLBACK FirstIconGroup(HMODULE, LPCSTR, LPSTR name, LONG_PTR found) {
    IconGroup& g = *reinterpret_cast<IconGroup*>(found);
    if (IS_INTRESOURCE(name)) g.id = name;
    else g.text = name;
    return FALSE;
}
}  // namespace

void Platform::SetWindowIcons(void* exeModule) {
    HWND h = static_cast<HWND>(hwnd_);
    HMODULE m = static_cast<HMODULE>(exeModule);
    if (!h || !m || host) return;
    IconGroup group;
    EnumResourceNamesA(m, RT_GROUP_ICON, &FirstIconGroup, LONG_PTR(&group));
    if (!group.Name()) return;  // the class's icon (ours) stays
    // The icons are copies (no LR_SHARED): they outlive the module, freed at the game's end.
    struct Kind {
        WPARAM which;
        int width, height;
    };
    const Kind kinds[kIconKinds] = {{ICON_BIG, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON)},
                                    {ICON_SMALL, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON)}};
    for (int i = 0; i < kIconKinds; ++i) {
        HANDLE icon = LoadImageA(m, group.Name(), IMAGE_ICON, kinds[i].width, kinds[i].height, LR_DEFAULTCOLOR);
        if (!icon) continue;
        if (icons_[i]) DestroyIcon(static_cast<HICON>(icons_[i]));
        icons_[i] = icon;
        SendMessageA(h, WM_SETICON, kinds[i].which, LPARAM(icon));
    }
}

// The menu bar's Windows calls (h3/ui/menubar.h's MenuApi) on this window.
void Platform::MenuCalls::SetMenu(uint32_t menu) {
    HWND h = static_cast<HWND>(p_.hwnd_);
    if (!h || !p_.showMenuBar || p_.host) return;  // hidden by default (h3_game --menu shows it)
    RECT before{};
    GetClientRect(h, &before);
    ::SetMenu(h, reinterpret_cast<HMENU>(uintptr_t(menu)));
    if (p_.fullscreen_ || IsIconic(h)) return;
    const int wantW = before.right, wantH = before.bottom;  // the client area keeps its size
    RECT after{}, wr{};
    GetClientRect(h, &after);
    GetWindowRect(h, &wr);
    const int dw = wantW - after.right, dh = wantH - after.bottom;
    if (dw || dh)
        SetWindowPos(h, nullptr, 0, 0, wr.right - wr.left + dw, wr.bottom - wr.top + dh,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}
void Platform::MenuCalls::DrawMenuBar() {
    if (p_.hwnd_) ::DrawMenuBar(static_cast<HWND>(p_.hwnd_));
}
void Platform::MenuCalls::DestroyMenu(uint32_t menu) { ::DestroyMenu(reinterpret_cast<HMENU>(uintptr_t(menu))); }
int Platform::MenuCalls::GetMenuItemCount(uint32_t menu) {
    return ::GetMenuItemCount(reinterpret_cast<HMENU>(uintptr_t(menu)));
}
uint32_t Platform::MenuCalls::GetMenuItemID(uint32_t menu, int position) {
    return uint32_t(::GetMenuItemID(reinterpret_cast<HMENU>(uintptr_t(menu)), position));
}
uint32_t Platform::MenuCalls::GetSubMenu(uint32_t menu, int position) {
    return uint32_t(uintptr_t(::GetSubMenu(reinterpret_cast<HMENU>(uintptr_t(menu)), position)));
}
void Platform::MenuCalls::EnableMenuItem(uint32_t menu, uint32_t id, uint32_t flags) {
    ::EnableMenuItem(reinterpret_cast<HMENU>(uintptr_t(menu)), id, flags);
}
void Platform::MenuCalls::CheckMenuItem(uint32_t menu, uint32_t id, uint32_t flags) {
    ::CheckMenuItem(reinterpret_cast<HMENU>(uintptr_t(menu)), id, flags);
}

void Platform::Feed(unsigned winMsg, long lParam) {
    if (!input || (onInput && onInput(winMsg, lParam))) return;
    if (winMsg >= WM_KEYFIRST && winMsg <= WM_KEYLAST) {
        const bool open = windowManagerOpen ? windowManagerOpen() : true;
        input->KeyboardMessage(winMsg, lParam, open, false);
    } else {
        input->MouseMessage(winMsg, lParam);
    }
}

intptr_t __stdcall Platform::WndProc(void* hwnd, unsigned msg, uintptr_t wp, intptr_t lp) {
    if (g_platform && g_platform->hwnd_ == hwnd) return g_platform->Handle(msg, wp, lp);
    return intptr_t(DefWindowProcA(static_cast<HWND>(hwnd), msg, wp, lp));
}

// appWndProc GOG 0x4f7c00's role: the keyboard and mouse messages go to the input manager (keyboardMessageHandler
// GOG 0x4ec0e0, mouseMessageHandler GOG 0x4ec290: InputManager::KeyboardMessage / MouseMessage through Feed), the
// paint redraws the screen (appPaint GOG 0x601820's role: Paint), the close quits.
// WM_CREATE's srand(GameTime::get): App::Run seeds state.game.rng after the window and earlySetup (the site 0x4f7c40)
// WM_CLOSE: gameUnsaved GOG 0x4f4310's question (normalDialog GENERAL_TEXT_QUIT with videoPause / videoResume) is
// `closeQuestion`'s, asked by Pump after the dispatch.
// not ported: WM_MOVE's window position into g_config and writePrefs GOG 0x50c1b0 — h3_game does not write the prefs
// not ported: WM_ACTIVATE's mouseManager::reset; WM_MOVE's immMouseWindowMoved GOG 0x4b6950 — the platform's pointer
// WM_ACTIVATEAPP: the sound and the video stop while another program is in front (`appActivated`, App::Activated)
// not ported: mouseManager::showSystemCursor GOG 0x50da20 — the platform hides the system cursor itself
// not ported: WM_QUIT's shutDown — App::Run ends the game
// WM_COMMAND: appCommand GOG 0x4f8060 (h3/ui/menubar.h), `command`'s, run by Pump after the dispatch.
intptr_t Platform::Handle(unsigned msg, uintptr_t wp, intptr_t lp) {
    if (!host && CopyMessage(msg, wp, lp)) return msg >= kHostDisplay && msg <= kHostMaximize ? MAKELONG(output.window.w, output.window.h) : 0;
    if (lag_ && msg == WM_MOUSEMOVE) lag_->Taken(SystemCursor());
    if (onWindowMessage && onWindowMessage(msg, wp, lp)) return 0;
    if (msg == WM_LBUTTONDBLCLK && onInput && input && hd.DoubleClickIsEnter()) {
        // The same press of Enter by the way of the player's keys, so that a recording has it: posted beside them it would be in none.
        const long enter = long(1 | (h3::ui::kKeyEnter << 16));
        Feed(WM_KEYDOWN, enter);
        Feed(WM_KEYUP, long(unsigned(enter) | kKeyReleased));
        return 0;
    }
    if (hd.Before(msg, wp, input)) return 0;
    switch (msg) {
    case WM_CLOSE:
        closePending_ = true;
        return 0;
    case WM_ACTIVATEAPP:
        if (appActivated) appActivated(wp != 0);
        return 0;
    case WM_COMMAND:
        commands_.push_back(unsigned(wp));
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(static_cast<HWND>(hwnd_), &ps);
        EndPaint(static_cast<HWND>(hwnd_), &ps);
        if (gpu_) gpu_->Redraw();
        else Paint();
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;  // both outputs draw the whole client area
    case WM_SIZE:
        if (wp == SIZE_MINIMIZED) return 0;
        UpdateCursor();
        if (gpuWindow_) SetWindowPos(static_cast<HWND>(gpuWindow_), nullptr, 0, 0, LOWORD(lp), HIWORD(lp), SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOCOPYBITS);
        if (gpu_) gpu_->Resize(LOWORD(lp), HIWORD(lp));
        else InvalidateRect(static_cast<HWND>(hwnd_), nullptr, FALSE);
        if (!host) TakeSizeKind(wp);
        return 0;
    case kToldSize:
        fullscreen_ = lp != 0;
        TakeSizeKind(wp);
        return 0;
    case kToldDrag:
        // Busy, it hears of the whole drag at once: its inside is the new one by the drag's beginning.
        if (wp == WM_EXITSIZEMOVE && lp && clientBeforeDrag_ == Client()) clientBeforeDrag_ = output.window;
        return Handle(unsigned(wp), 0, 0);
    case kToldAll:
        output.window = {LOWORD(wp), HIWORD(wp)};
        output.display = DisplayMode(LOWORD(lp));
        fullscreen_ = output.Fullscreen();
        maximized_ = HIWORD(lp) != 0;
        return 0;
    case kToldActive:
        return Handle(WM_ACTIVATEAPP, wp, 0);
    case WM_DESTROY:
        if (host) quit = true;  // the program's window is gone, and ours with it
        return 0;
    // The window sized by its edges (or put to the screen's by dragging) is a window of that size from now on: while it
    // is dragged the picture is stretched, then the game draws one of the new size at the same scale.
    case WM_ENTERSIZEMOVE:
        clientBeforeDrag_ = Client();
        return 0;
    case WM_EXITSIZEMOVE:
        if (!fullscreen_ && !maximized_ && clientBeforeDrag_.w && Client() != clientBeforeDrag_) TakeWindowSize();
        clientBeforeDrag_ = {};
        return 0;
    case WM_GETMINMAXINFO: {  // not smaller than half of the original's screen each way
        MINMAXINFO* mm = reinterpret_cast<MINMAXINFO*>(lp);
        RECT g{0, 0, kSmallestWindow.w, kSmallestWindow.h};
        AdjustWindowRect(&g, kWindowStyle, FALSE);
        mm->ptMinTrackSize.x = RectW(g);
        mm->ptMinTrackSize.y = RectH(g);
        return 0;
    }
    case kWmDpiChanged:  // the window moved to a monitor of another DPI; take the suggested rectangle
        if (!fullscreen_) {
            const RECT* r = reinterpret_cast<const RECT*>(lp);
            SetWindowPos(static_cast<HWND>(hwnd_), nullptr, r->left, r->top, RectW(*r), RectH(*r), kPlace | SWP_NOZORDER);
            clientBeforeDrag_ = {};  // not the player's sizing
        }
        return 0;
    case WM_DISPLAYCHANGE:  // a monitor changed its mode, came or went: the full-screen window covers the one it is on now
        if (fullscreen_ && !host) CoverMonitor();
        return 0;
    case WM_SYSCHAR:
        if (wp == VK_RETURN) return 0;  // Alt+Enter without the menu beep
        break;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            SetCursor(static_cast<HCURSOR>(WindowCursor()));
            return TRUE;
        }
        break;
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
        if (wp == VK_F4 && (msg == WM_SYSKEYDOWN) && (lp & kAltDown)) {  // Alt+F4: DefWindowProc's SC_CLOSE, WM_CLOSE
            closePending_ = true;
            return 0;
        }
        // Alt+Enter: the window / the full screen (the key does not reach the game).
        if (wp == VK_RETURN && msg == WM_SYSKEYDOWN && (lp & kAltDown)) {
            if (!(lp & kWasDown)) {
                SetFullscreen(!fullscreen_);
                if (displayToggled) displayToggled();
            }
            return 0;
        }
        if ((wp == VK_ADD || wp == VK_SUBTRACT) && msg == WM_KEYDOWN && filterStep && KeyHeld(VK_CONTROL)) {
            filterStep(wp == VK_ADD ? 1 : -1);
            return 0;
        }
        Feed(msg == WM_SYSKEYDOWN ? WM_KEYDOWN : msg == WM_SYSKEYUP ? WM_KEYUP : msg, long(lp));
        return 0;
    case WM_MOUSEWHEEL:  // kept for our own windows (the Mods window's list): the original reads no wheel
        Wheel(int(GET_WHEEL_DELTA_WPARAM(wp)));
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK: {
        int x = 0, y = 0;
        ClientToSurface(int(short(LOWORD(lp))), int(short(HIWORD(lp))), x, y);
        const bool moved = x != mouseX_ || y != mouseY_;
        mouseX_ = x;
        mouseY_ = y;
        if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN) SetCapture(static_cast<HWND>(hwnd_));
        if (msg == WM_LBUTTONUP || msg == WM_RBUTTONUP) ReleaseCapture();
        FeedMouse(msg, x, y);
        // HD's messages carry the place on the 800x600 canvas, as the button's own message does.
        if (msg == WM_LBUTTONUP || msg == WM_RBUTTONUP) {
            ToCanvas(x, y);
            hd.AfterMouseButton(msg, x, y, input);
        }
        if (moved && pointerOn_ && pointerValid_ && !SystemCursor()) pointerMoved_ = true;
        return 0;
    }
    case WM_MBUTTONUP: {  // the original reads no middle button; HD's options do
        int x = 0, y = 0;
        MouseCoords(x, y);
        hd.AfterMouseButton(msg, x, y, input);
        break;
    }
    default:
        break;
    }
    return intptr_t(DefWindowProcA(static_cast<HWND>(hwnd_), msg, wp, lp));
}

void Platform::TakeSizeKind(uintptr_t kind) {
    if (kind != SIZE_MAXIMIZED && !maximized_) return;
    maximized_ = kind == SIZE_MAXIMIZED;
    if (!output.Fullscreen()) TakeWindowSize();
}

void Platform::Wheel(int delta) {
    if (onWheel) onWheel();
    wheelDelta += delta;
    if (!input || input->hdMouseWindows <= 0) return;
    int x = 0, y = 0;
    MouseCoords(x, y);
    HdWindow::Wheel(TakeWheelNotches(), x, y, input);
}

void Platform::RunScript() {
    while (scriptAt_ < script.size() && !lag_) {
        if (scriptWaitUntil_ && int32_t(Time() - scriptWaitUntil_) < 0) return;
        scriptWaitUntil_ = 0;
        // Each step waits until the game drained the input queue (the previous events were taken).
        if (input && input->head != input->tail) return;
        const ScriptStep s = script[scriptAt_];
        if (waitPlace && (s.kind == ScriptStep::kUntil || s.kind == ScriptStep::kClick || s.kind == ScriptStep::kDoubleClick || s.kind == ScriptStep::kKey)) {
            const char at = waitPlace();
            if (!at || (s.kind == ScriptStep::kUntil && s.text.find(at) == std::string::npos)) return;
        }
        ++scriptAt_;
        switch (s.kind) {
        case ScriptStep::kWait:
            scriptWaitUntil_ = Time() + uint32_t(s.ms);
            return;
        case ScriptStep::kUntil: break;
        case ScriptStep::kLag:
            MeasurePointer({s.ms, s.x, s.y});
            return;
        case ScriptStep::kMove:
            mouseX_ = s.x, mouseY_ = s.y;
            FeedMouse(WM_MOUSEMOVE, s.x, s.y);
            break;
        case ScriptStep::kClick:
        case ScriptStep::kRightClick: {
            const bool right = s.kind == ScriptStep::kRightClick;
            mouseX_ = s.x, mouseY_ = s.y;
            FeedMouse(WM_MOUSEMOVE, s.x, s.y);
            FeedMouse(right ? WM_RBUTTONDOWN : WM_LBUTTONDOWN, s.x, s.y);
            FeedMouse(right ? WM_RBUTTONUP : WM_LBUTTONUP, s.x, s.y);
            return;
        }
        case ScriptStep::kDoubleClick:  // as Windows sends it, through the window procedure's own handling (HdWindow)
            mouseX_ = s.x, mouseY_ = s.y;
            Feed(WM_MOUSEMOVE, long(MAKELPARAM(s.x, s.y)));
            Feed(WM_LBUTTONDOWN, long(MAKELPARAM(s.x, s.y)));
            Feed(WM_LBUTTONUP, long(MAKELPARAM(s.x, s.y)));
            Handle(WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELPARAM(s.x, s.y));
            Feed(WM_LBUTTONUP, long(MAKELPARAM(s.x, s.y)));
            return;
        case ScriptStep::kMiddleClick:
            mouseX_ = s.x, mouseY_ = s.y;
            Handle(WM_MBUTTONUP, 0, MAKELPARAM(s.x, s.y));
            return;
        case ScriptStep::kRightDown:  // the right button held (a quick view stays up until rup)
        case ScriptStep::kRightUp:
            mouseX_ = s.x, mouseY_ = s.y;
            FeedMouse(WM_MOUSEMOVE, s.x, s.y);
            FeedMouse(s.kind == ScriptStep::kRightDown ? WM_RBUTTONDOWN : WM_RBUTTONUP, s.x, s.y);
            return;
        case ScriptStep::kHold: heldByScript = s.x, heldKeyByScript = s.y; return;
        case ScriptStep::kKey: {
            const long lp = long(1 | (unsigned(s.x) << 16));
            Feed(WM_KEYDOWN, lp);
            Feed(WM_KEYUP, lp | long(kKeyReleased));
            return;
        }
        case ScriptStep::kSettled: {
            if (s.text.empty()) {
                sumsShown = true;
                Refresh();
                break;
            }
            std::string why;
            const bool all = Settled(why);
            if (log) log("settled " + s.text + (all ? ": yes" : ": NO,") + why);
            break;
        }
        case ScriptStep::kShot:
            Refresh();
            if (log) log(std::string("shot ") + s.text + (SaveBmp(s.text) ? "" : " (failed)"));
            break;
        case ScriptStep::kShotBuffer:
            if (log) log(std::string("shotbuf ") + s.text + (SaveBmp(s.text, true) ? "" : " (failed)"));
            break;
        case ScriptStep::kWheel:
            Wheel(s.x * kWheelNotch);
            return;
        case ScriptStep::kMenu:  // a menu command as the window gets it (WM_COMMAND, run by Pump)
            if (hwnd_) PostMessageA(static_cast<HWND>(hwnd_), WM_COMMAND, WPARAM(s.x), 0);
            return;
        case ScriptStep::kQuit:
            quit = true;
            return;
        case ScriptStep::kLog:
            if (log) log(s.text);
            break;
        }
    }
}

bool Platform::DispatchMessages() {
    MSG m;
    bool any = false;
    while (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) {
        any = true;
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
    if (std::exchange(pointerMoved_, false)) Refresh();
    if (late_) Show();
    FlushOutput();
    ReportLag();
    return any;
}

void Platform::ReportLag() {
    if (!lag_ || !lag_->Over()) return;
    if (log) log(lag_->Report());
    lag_.reset();
}

void Platform::FlushOutput() {
    if (!gpu_) return;
    // One picture is ready for the moment the card has room: made only then, it would be late for the display's next one. It is made again as long as it
    // waits, not for every message.
    constexpr uint32_t kFresh = 4;  // ms
    if (owed_ && !showNothing && !holds_ && (!gpu_->Waits() || gpu_->HasRoom() || timeGetTime() - composedAt_ >= kFresh)) return ShowOwed();
    gpu_->Flush();
    if (lag_ && !owed_ && !gpu_->Waits()) lag_->Shown();
}

void Platform::Pump() {
    if (headless) {
        if (feeder) feeder();
        if (afterInput) afterInput();
        if (onPump) onPump();
        if (quit) throw QuitRequested{};
        return;
    }
    const bool any = DispatchMessages();
    if (host && !IsWindow(static_cast<HWND>(TopWindow()))) quit = true;  // the program was ended
    if (late_) Show();
    RunScript();
    if (afterInput) afterInput();
    if (!note_.empty() && long(GetTickCount() - noteUntil_) >= 0) {
        note_.clear();
        Show();
    }
    FlushOutput();
    while (!commands_.empty()) {  // (a command's own windows pump here again)
        const unsigned wp = commands_.front();
        commands_.erase(commands_.begin());
        if (command) command(wp);
    }
    if (closePending_) {
        closePending_ = false;  // (the question's own dialog pumps here again)
        if (!closeQuestion || closeQuestion()) quit = true;
    }
    if (onPump) onPump();
    if (quit) throw QuitRequested{};
    // The game's loops poll; an idle round gives the processor back.
    if (!any && !noSleep && (!input || input->head == input->tail)) Sleep(1);
}

namespace {
// A 24-bit BMP; `rgb` gives a pixel as 0xrrggbb.
template <class Pixel>
bool WriteBmp(const std::string& path, int width, int height, Pixel rgb) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const int rowBytes = (width * 3 + 3) & ~3;  // a BMP's rows are multiples of four bytes
    const uint32_t dataSize = uint32_t(rowBytes * height);
    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{};
    constexpr WORD kBm = 0x4d42;  // "BM"
    constexpr int kPixelBytes = 3;
    fh.bfType = kBm;
    fh.bfOffBits = sizeof fh + sizeof ih;
    fh.bfSize = fh.bfOffBits + dataSize;
    ih.biSize = sizeof ih;
    ih.biWidth = width;
    ih.biHeight = height;
    ih.biPlanes = 1;
    ih.biBitCount = kPixelBytes * CHAR_BIT;
    ih.biSizeImage = dataSize;
    std::fwrite(&fh, sizeof fh, 1, f);
    std::fwrite(&ih, sizeof ih, 1, f);
    std::vector<uint8_t> row(size_t(rowBytes), 0);
    for (int y = height - 1; y >= 0; --y) {
        for (int x = 0; x < width; ++x) {
            const uint32_t c = rgb(x, y);
            for (int i = 0; i < kPixelBytes; ++i) row[size_t(x) * kPixelBytes + size_t(i)] = uint8_t(c >> (i * CHAR_BIT));
        }
        std::fwrite(row.data(), 1, row.size(), f);
    }
    std::fclose(f);
    return true;
}
}  // namespace

bool Platform::SaveBmp(const std::string& path, bool buffer) {
    ShowOwed();
    const h3::ui::Bitmap16& picture = buffer ? *pixels_ : board_ ? *board_ : Frame();
    return WriteBmp(path, picture.Width(), picture.Height(), [&](int x, int y) { return picture.PixelRgb(x, y); });
}

bool Platform::SaveShown(const std::string& path) {
    const Size client = Client();
    if (client.w <= 0 || client.h <= 0) return false;
    std::vector<uint32_t> pixels;
    Size size = client;
    ShowOwed();
    if (gpu_) {
        if (!gpu_->ReadBack(pixels, size)) return false;
        // Windows stretches a swap chain of another size over the window.
        return WriteBmp(path, client.w, client.h, [&](int x, int y) {
            return pixels[size_t(y * size.h / client.h) * size_t(size.w) + size_t(x * size.w / client.w)] & kRgbOfPixel;
        });
    }
    Paint();
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = client.w, bi.bmiHeader.biHeight = -client.h;
    bi.bmiHeader.biPlanes = 1, bi.bmiHeader.biBitCount = kDibBits;
    HDC window = GetDC(static_cast<HWND>(hwnd_)), memory = CreateCompatibleDC(window);
    void* bits = nullptr;
    HBITMAP picture = CreateDIBSection(window, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool done = false;
    if (memory && picture) {
        const HGDIOBJ was = SelectObject(memory, picture);
        // A hidden window keeps nothing: what would be drawn into it.
        if (IsWindowVisible(static_cast<HWND>(hwnd_))) BitBlt(memory, 0, 0, client.w, client.h, window, 0, 0, SRCCOPY);
        else PaintOn(memory);
        GdiFlush();
        const uint32_t* const p = static_cast<const uint32_t*>(bits);
        done = WriteBmp(path, client.w, client.h, [&](int x, int y) { return p[size_t(y) * size_t(client.w) + size_t(x)] & kRgbOfPixel; });
        SelectObject(memory, was);
    }
    if (picture) DeleteObject(picture);
    if (memory) DeleteDC(memory);
    ReleaseDC(static_cast<HWND>(hwnd_), window);
    return done;
}

std::string Platform::WindowText() const {
    const HWND h = static_cast<HWND>(TopWindow());
    RECT r{};
    if (h) GetWindowRect(h, &r);
    const auto n = [](int v) { return std::to_string(v); };
    return "output " + std::string(gpu_ ? "d3d11" : "gdi") + ", " + (fullscreen_ ? "full" : h && IsZoomed(h) ? "maximized" : "window") +
           " at " + n(r.left) + "," + n(r.top) + " " + SizeText({int(RectW(r)), int(RectH(r))}) + ", client " + SizeText(Client()) + ", surface " +
           SizeText({width_, height_}) + ", shown " + SizeText(Shown()) + ", " + (h3::ui::Bitmap16::deep ? "32" : "16") + "-bit, filter " +
           n(int(output.filter)) + ", scale " + ScaleText(output.Scale());
}

}  // namespace app
