#include "app/platform.h"

#include "h3/ui/window.h"

#include "app/gpu_output.h"
#include "app/win.h"
#include <mmsystem.h>

#include <cstdio>
#include <cstring>

#include "h3/ui/sprite.h"
#include "h3/content/text.h"

namespace app {

namespace {
constexpr uint16_t kPointerKey = 0x07ff;  // rgBto16(0, 255, 255): the original pointer surface's colour key
Platform* g_platform = nullptr;
const h3::ui::RegisterWindowGlobal kRegisterPlatform(&g_platform);
const char kClassName[] = "H3GameWindow";

// Per-monitor DPI awareness for the calling thread (Windows 10 1703+, looked up at run time): returns the DPI the
// window will start with (96 when the system has no such awareness).
using SetThreadDpiFn = void*(WINAPI*)(void*);
void* g_prevDpiContext = nullptr;
bool g_dpiAware = false;
SetThreadDpiFn ThreadDpiFn() {
    return reinterpret_cast<SetThreadDpiFn>(GetProcAddress(GetModuleHandleA("user32.dll"), "SetThreadDpiAwarenessContext"));
}
int EnterDpiAwareness() {
    SetThreadDpiFn set = ThreadDpiFn();
    if (!set) return 96;
    void* prev = set(reinterpret_cast<void*>(intptr_t(-4)));  // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    if (!prev) return 96;
    g_prevDpiContext = prev;
    g_dpiAware = true;
    using GetDpiFn = UINT(WINAPI*)();
    auto get = reinterpret_cast<GetDpiFn>(GetProcAddress(GetModuleHandleA("user32.dll"), "GetDpiForSystem"));
    return get ? int(get()) : 96;
}
void LeaveDpiAwareness() {
    if (!g_dpiAware) return;
    if (SetThreadDpiFn set = ThreadDpiFn()) set(g_prevDpiContext);
    g_dpiAware = false;
}
}  // namespace

Platform::Platform()
    : pixels_(size_t(kWidth) * kHeight, 0), primary_(size_t(kWidth) * kHeight, 0), frame_(size_t(kWidth) * kHeight, 0) {
    g_platform = this;
    timeBeginPeriod(1);
}

// appExit GOG 0x4f7fa0's role: the window and the timer period released.
// not ported: cleanUpWinGraphics GOG 0x601890 (DirectDraw) — the platform's output. cleanUpMenus GOG 0x4f4b50 is App's
// (before the window goes).
Platform::~Platform() {
    gpu_.reset();
    if (hwnd_) DestroyWindow(static_cast<HWND>(hwnd_));
    LeaveDpiAwareness();
    timeEndPeriod(1);
    g_platform = nullptr;
}

bool Platform::Create(const char* title, int scale, bool visible) {
    scale_ = scale < 1 ? 1 : scale;
    if (headless) return true;  // no window at all
    WNDCLASSA wc{};
    wc.lpfnWndProc = reinterpret_cast<WNDPROC>(&Platform::WndProc);
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.hCursor = nullptr;  // the game draws its own pointer
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = kClassName;
    wc.style = CS_DBLCLKS;
    RegisterClassA(&wc);
    const DWORD gdiStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    auto makeWindow = [&](DWORD style, int dpi) -> HWND {
        RECT r{0, 0, kWidth * scale_ * dpi / 96, kHeight * scale_ * dpi / 96};
        AdjustWindowRect(&r, style, FALSE);
        return CreateWindowA(kClassName, title, style, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left,
                             r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr);
    };
    HWND h = nullptr;
    if (output.mode == OutputMode::kD3D11) {
        // The D3D11 output scales to any client size: a resizable window, aware of the monitor's DPI (Windows would
        // stretch an unaware one's picture once more, blurred, past the output's own filter). The window takes the
        // thread's awareness when it is created; the thread keeps it for the window's messages and sizes.
        const int dpi = EnterDpiAwareness();
        h = makeWindow(WS_OVERLAPPEDWINDOW, dpi);
        std::string error = h ? "" : "no window";
        if (h) {
            hwnd_ = h;
            auto out = std::make_unique<GpuOutput>();
            if (out->Create(h, output, error)) gpu_ = std::move(out);
        }
        if (gpu_) {
            if (log) log("output: " + Describe(output) + " (" + gpu_->Info() + ", dpi " + std::to_string(dpi) + ")");
        } else {
            // The fallback: the GDI output in its fixed, DPI-unaware window as without the option.
            if (log) log(h3::content::CoreText("output.d3d11Unavailable", {{"error", error}}));
            output.mode = OutputMode::kGdi;
            if (h) DestroyWindow(h);
            hwnd_ = h = nullptr;
            LeaveDpiAwareness();
        }
    }
    if (!h) {
        h = makeWindow(gdiStyle, 96);
        if (!h) return false;
        hwnd_ = h;
        if (log && output.mode == OutputMode::kGdi) log("output: gdi");
    }
    if (gpu_ && output.fullscreen) SetFullscreen(true);
    if (visible) {
        ShowWindow(h, SW_SHOWNORMAL);
        UpdateWindow(h);
    }
    return true;
}

uint32_t Platform::Time() const { return clock ? clock() : timeGetTime(); }

int Platform::Qualifiers() const {
    if (headless) return qualifiers;
    int q = 0;
    if (GetKeyState(VK_SHIFT) & 0x8000) q |= 1;
    if (GetKeyState(VK_CONTROL) & 0x8000) q |= 4;
    if (GetKeyState(VK_MENU) & 0x8000) q |= 0x20;
    return q;
}

void Platform::SetPointerImage(const h3::res::Def* def, const h3::res::BlendMasks& masks, int frame, int hotX, int hotY) {
    pointerValid_ = false;
    if (!def) return;
    const h3::res::DefFrame* f = h3::ui::SpriteFrame(*def, 0, frame);
    if (!f) return;
    // The pointer surface: 64 x 64 filled with the colour key, the frame drawn over it (DrawPointer).
    pointer_ = std::make_unique<h3::ui::Bitmap16>(64, 64);
    pointer_->FillRect(0, 0, 64, 64, kPointerKey);
    h3::ui::SpriteDrawPointer(*def, masks, frame, *pointer_, 0, 0, false);
    hotX_ = hotX;
    hotY_ = hotY;
    pointerValid_ = true;
    Refresh();
}

void Platform::ShowPointer(bool on) {
    if (pointerOn_ == on) return;
    pointerOn_ = on;
    Refresh();
}

// robAppBlit GOG 0x5ffe70 copies only the rectangle from the back buffer to the primary surface. Copying the whole
// buffer showed what the game had drawn outside the rectangle but not blitted: during a combat attack powEffect's
// drawFrame redraws the bare background into the whole buffer (drawBackground after setupAnimation) and the stacks,
// obstacles and grid only inside the effect's extent, then updates only the extent - every stack and the grid vanished
// from the display until the animation ended (a hand playtest, 2026-11-20).
void Platform::Present(int left, int top, int right, int bottom) {
    const int l = left < 0 ? 0 : left, t = top < 0 ? 0 : top;
    const int r = right > kWidth ? kWidth : right, b = bottom > kHeight ? kHeight : bottom;
    for (int y = t; y < b && l < r; ++y)
        std::memcpy(primary_.data() + size_t(y) * kWidth + size_t(l), pixels_.data() + size_t(y) * kWidth + size_t(l),
                    size_t(r - l) * 2);
    Show();
    if (presented) presented(left, top, right, bottom);
}

void Platform::Refresh() { Show(); }

void Platform::Show() {
    std::memcpy(frame_.data(), primary_.data(), frame_.size() * 2);
    if (pointerOn_ && pointerValid_) {
        const int x0 = mouseX_ - hotX_, y0 = mouseY_ - hotY_;
        for (int y = 0; y < 64; ++y) {
            const int sy = y0 + y;
            if (sy < 0 || sy >= kHeight) continue;
            const uint16_t* row = pointer_->Map(0, y);
            for (int x = 0; x < 64; ++x) {
                const int sx = x0 + x;
                if (sx < 0 || sx >= kWidth || row[x] == kPointerKey) continue;
                frame_[size_t(sy) * kWidth + size_t(sx)] = row[x];
            }
        }
    }
    if (output.fps) DrawFpsCounter();
    LARGE_INTEGER t0, t1, freq;
    QueryPerformanceCounter(&t0);
    if (gpu_) {
        gpu_->Present(frame_.data(), kWidth, kHeight, kWidth * 2, SurfaceFormat::kRgb565);
    } else if (hwnd_) {
        HDC dc = GetDC(static_cast<HWND>(hwnd_));
        Paint();
        (void)dc;
        ReleaseDC(static_cast<HWND>(hwnd_), dc);
    }
    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&freq);
    if (output.fps) CountPresent(double(t1.QuadPart - t0.QuadPart) * 1000.0 / double(freq.QuadPart));
}

// --- the frame counter (not the original's: a tool to compare the outputs) ---

void Platform::CountPresent(double outputMs) {
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    if (fpsWindowStart_ == 0) fpsWindowStart_ = now.QuadPart;
    ++fpsPresents_;
    fpsOutputMs_ += outputMs;
    const double elapsed = double(now.QuadPart - fpsWindowStart_) / double(freq.QuadPart);
    if (elapsed < 1.0) return;
    fpsShown_ = int(fpsPresents_ / elapsed + 0.5);
    fpsShownMs_ = fpsOutputMs_ / fpsPresents_;
    fpsWindowStart_ = now.QuadPart;
    fpsPresents_ = 0;
    fpsOutputMs_ = 0;
}

namespace {
// A 3x5 pixel font for the counter: the digits, '.', and the letters it uses.
const char* FpsGlyph(char c) {
    switch (c) {
    case '0': return "111101101101111";
    case '1': return "010110010010111";
    case '2': return "111001111100111";
    case '3': return "111001111001111";
    case '4': return "101101111001001";
    case '5': return "111100111001111";
    case '6': return "111100111101111";
    case '7': return "111001001001001";
    case '8': return "111101111101111";
    case '9': return "111101111001111";
    case '.': return "000000000000010";
    case 'F': return "111100110100100";
    case 'P': return "111101111100100";
    case 'S': return "111100111001111";
    case 'M': return "101111111101101";
    case '-': return "000000111000000";
    default: return "000000000000000";
    }
}
}  // namespace

// The counter in the top left corner, 2x scaled, white on black: "<presents per second> FPS <ms> MS", the
// values of the last whole second ("-" before the first). The game presents only when the screen changes, so the
// rate is that of the animation being shown; the milliseconds are the output's own cost per present.
void Platform::DrawFpsCounter() {
    char text[48];
    if (fpsShown_ < 0) std::snprintf(text, sizeof text, "- FPS - MS");
    else std::snprintf(text, sizeof text, "%d FPS %.2f MS", fpsShown_, fpsShownMs_);
    const int scale = 2, pad = 3;
    const int len = int(std::strlen(text));
    const int w = len * 4 * scale + pad * 2 - scale, h = 5 * scale + pad * 2;
    for (int y = 0; y < h && y < kHeight; ++y)
        for (int x = 0; x < w && x < kWidth; ++x) frame_[size_t(y) * kWidth + size_t(x)] = 0;
    for (int i = 0; i < len; ++i) {
        const char* g = FpsGlyph(text[i]);
        for (int gy = 0; gy < 5; ++gy)
            for (int gx = 0; gx < 3; ++gx) {
                if (g[gy * 3 + gx] != '1') continue;
                for (int sy = 0; sy < scale; ++sy)
                    for (int sx = 0; sx < scale; ++sx) {
                        const int x = pad + i * 4 * scale + gx * scale + sx, y = pad + gy * scale + sy;
                        if (x < kWidth && y < kHeight) frame_[size_t(y) * kWidth + size_t(x)] = 0xffff;
                    }
            }
    }
}

void Platform::Paint() {
    if (!hwnd_) return;
    struct {
        BITMAPINFOHEADER h;
        DWORD masks[3];
    } bi{};
    bi.h.biSize = sizeof(BITMAPINFOHEADER);
    bi.h.biWidth = kWidth;
    bi.h.biHeight = -kHeight;
    bi.h.biPlanes = 1;
    bi.h.biBitCount = 16;
    bi.h.biCompression = BI_BITFIELDS;
    bi.masks[0] = 0xf800;
    bi.masks[1] = 0x07e0;
    bi.masks[2] = 0x001f;
    HDC dc = GetDC(static_cast<HWND>(hwnd_));
    if (fullscreen_) {
        // Borderless fullscreen: the screen centred with its aspect kept, black bars around it.
        RECT rc;
        GetClientRect(static_cast<HWND>(hwnd_), &rc);
        const Viewport v = FitViewport(rc.right - rc.left, rc.bottom - rc.top, kWidth, kHeight, true);
        HBRUSH black = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        const RECT bars[4] = {{0, 0, rc.right, v.y},
                              {0, v.y + v.h, rc.right, rc.bottom},
                              {0, v.y, v.x, v.y + v.h},
                              {v.x + v.w, v.y, rc.right, v.y + v.h}};
        for (const RECT& b : bars)
            if (b.right > b.left && b.bottom > b.top) FillRect(dc, &b, black);
        SetStretchBltMode(dc, COLORONCOLOR);
        StretchDIBits(dc, v.x, v.y, v.w, v.h, 0, 0, kWidth, kHeight, frame_.data(), reinterpret_cast<BITMAPINFO*>(&bi),
                      DIB_RGB_COLORS, SRCCOPY);
    } else {
        StretchDIBits(dc, 0, 0, kWidth * scale_, kHeight * scale_, 0, 0, kWidth, kHeight, frame_.data(),
                      reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, SRCCOPY);
    }
    ReleaseDC(static_cast<HWND>(hwnd_), dc);
}

void Platform::ClientToSurface(int cx, int cy, int& x, int& y) const {
    if (gpu_) {
        // The letterboxed viewport of the D3D11 output (the surface's size from the frame; kWidth x kHeight before it).
        const int w = gpu_->SurfaceWidth() ? gpu_->SurfaceWidth() : kWidth;
        const int h = gpu_->SurfaceHeight() ? gpu_->SurfaceHeight() : kHeight;
        RECT rc;
        GetClientRect(static_cast<HWND>(hwnd_), &rc);
        MapToSurface(FitViewport(rc.right - rc.left, rc.bottom - rc.top, w, h, output.keepAspect), w, h, cx, cy, x, y);
        return;
    }
    if (fullscreen_) {  // the GDI output's letterboxed screen (Paint)
        RECT rc;
        GetClientRect(static_cast<HWND>(hwnd_), &rc);
        MapToSurface(FitViewport(rc.right - rc.left, rc.bottom - rc.top, kWidth, kHeight, true), kWidth, kHeight, cx, cy,
                     x, y);
        return;
    }
    x = cx / scale_, y = cy / scale_;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= kWidth) x = kWidth - 1;
    if (y >= kHeight) y = kHeight - 1;
}

// Borderless fullscreen: the window without its frame over the whole monitor it is on; back to the saved rectangle.
// Both outputs (the D3D11 one scales its texture, the GDI one stretches in Paint).
void Platform::SetFullscreen(bool on) {
    if (!hwnd_ || on == fullscreen_) return;
    HWND h = static_cast<HWND>(hwnd_);
    if (on && fullscreenChanged) fullscreenChanged(true);  // the menu removed while windowed
    if (on) {
        RECT wr;
        GetWindowRect(h, &wr);
        windowedRect_[0] = wr.left, windowedRect_[1] = wr.top, windowedRect_[2] = wr.right, windowedRect_[3] = wr.bottom;
        windowedStyle_ = GetWindowLongA(h, GWL_STYLE);
        MONITORINFO mi{};
        mi.cbSize = sizeof mi;
        GetMonitorInfoA(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi);
        SetWindowLongA(h, GWL_STYLE, LONG((windowedStyle_ & ~WS_OVERLAPPEDWINDOW) | WS_POPUP));
        SetWindowPos(h, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    } else {
        SetWindowLongA(h, GWL_STYLE, windowedStyle_);
        SetWindowPos(h, HWND_NOTOPMOST, windowedRect_[0], windowedRect_[1], windowedRect_[2] - windowedRect_[0],
                     windowedRect_[3] - windowedRect_[1], SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    }
    fullscreen_ = on;
    output.fullscreen = on;
    if (!on && fullscreenChanged) fullscreenChanged(false);  // the menu back on the windowed window
    if (gpu_)
        gpu_->Redraw();
    else
        InvalidateRect(h, nullptr, TRUE);
}

// The menu bar's Windows calls (h3/ui/menubar.h's MenuApi) on this window.
void Platform::MenuCalls::SetMenu(uint32_t menu) {
    HWND h = static_cast<HWND>(p_.hwnd_);
    if (!h) return;
    RECT before{};
    GetClientRect(h, &before);
    ::SetMenu(h, reinterpret_cast<HMENU>(uintptr_t(menu)));
    if (p_.fullscreen_ || IsIconic(h)) return;
    // The client area keeps its size: the GDI window's fixed one, the D3D11 window's current one.
    const int wantW = p_.gpu_ ? before.right : kWidth * p_.scale_, wantH = p_.gpu_ ? before.bottom : kHeight * p_.scale_;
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
    if (!input) return;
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
// not ported: WM_CREATE's srand(GameTime::get) — the app seeds its game's rand itself (deterministic runs)
// WM_CLOSE: gameUnsaved GOG 0x4f4310's question (normalDialog GENERAL_TEXT_QUIT with videoPause / videoResume) is
// `closeQuestion`'s, asked by Pump after the dispatch.
// not ported: WM_MOVE's window position into g_config and writePrefs GOG 0x50c1b0 — h3_game does not write the prefs
// not ported: WM_ACTIVATE's mouseManager::reset; WM_MOVE's immMouseWindowMoved GOG 0x4b6950 — the platform's pointer
// not ported: soundManager::pauseSamples GOG 0x599c40 / resumeSamples GOG 0x599b90 / resumeStream GOG 0x59ac00 / musicPlaying GOG 0x59a3f0 — sound
// not ported: videoPause GOG 0x5977a0 / videoResume GOG 0x597850 on WM_ACTIVATEAPP — the platform keeps playing
// not ported: mouseManager::showSystemCursor GOG 0x50da20 — the platform hides the system cursor itself
// not ported: WM_QUIT's shutDown — App::Run ends the game
// WM_COMMAND: appCommand GOG 0x4f8060 (h3/ui/menubar.h), `command`'s, run by Pump after the dispatch.
intptr_t Platform::Handle(unsigned msg, uintptr_t wp, intptr_t lp) {
    switch (msg) {
    case WM_CLOSE:
        closePending_ = true;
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
        if (gpu_) return 1;  // the swap chain covers the whole client area
        break;
    case WM_SIZE:
        if (gpu_ && wp != SIZE_MINIMIZED) gpu_->Resize(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_GETMINMAXINFO:
        if (gpu_) {  // not smaller than a quarter of the surface
            MINMAXINFO* mm = reinterpret_cast<MINMAXINFO*>(lp);
            RECT g{0, 0, kWidth / 2, kHeight / 2};
            AdjustWindowRect(&g, WS_OVERLAPPEDWINDOW, FALSE);
            mm->ptMinTrackSize.x = g.right - g.left;
            mm->ptMinTrackSize.y = g.bottom - g.top;
            return 0;
        }
        break;
    case 0x02E0:  // WM_DPICHANGED: the window moved to a monitor of another DPI; take the suggested rectangle
        if (gpu_ && !fullscreen_) {
            const RECT* r = reinterpret_cast<const RECT*>(lp);
            SetWindowPos(static_cast<HWND>(hwnd_), nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        break;
    case WM_SYSCHAR:
        if (gpu_ && wp == VK_RETURN) return 0;  // Alt+Enter without the menu beep
        break;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            SetCursor(nullptr);
            return TRUE;
        }
        break;
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
        if (wp == VK_F4 && (msg == WM_SYSKEYDOWN) && (lp & (1 << 29))) {  // Alt+F4: DefWindowProc's SC_CLOSE, WM_CLOSE
            closePending_ = true;
            return 0;
        }
        // Alt+Enter: windowed / borderless fullscreen (D3D11 output; the key does not reach the game).
        if (gpu_ && wp == VK_RETURN && msg == WM_SYSKEYDOWN && (lp & (1 << 29))) {
            if (!(lp & (1 << 30))) SetFullscreen(!fullscreen_);
            return 0;
        }
        Feed(msg == WM_SYSKEYDOWN ? WM_KEYDOWN : msg == WM_SYSKEYUP ? WM_KEYUP : msg, long(lp));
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
        Feed(msg, long(MAKELPARAM(x, y)));
        if (moved && pointerOn_ && pointerValid_) Refresh();
        return 0;
    }
    default:
        break;
    }
    return intptr_t(DefWindowProcA(static_cast<HWND>(hwnd_), msg, wp, lp));
}

void Platform::RunScript() {
    while (scriptAt_ < script.size()) {
        if (scriptWaitUntil_ && int32_t(Time() - scriptWaitUntil_) < 0) return;
        scriptWaitUntil_ = 0;
        // Each step waits until the game drained the input queue (the previous events were taken).
        if (input && input->head != input->tail) return;
        const ScriptStep s = script[scriptAt_++];
        switch (s.kind) {
        case ScriptStep::kWait:
            scriptWaitUntil_ = Time() + uint32_t(s.ms);
            return;
        case ScriptStep::kMove:
            mouseX_ = s.x, mouseY_ = s.y;
            Feed(WM_MOUSEMOVE, long(MAKELPARAM(s.x, s.y)));
            break;
        case ScriptStep::kClick:
        case ScriptStep::kRightClick: {
            const bool right = s.kind == ScriptStep::kRightClick;
            mouseX_ = s.x, mouseY_ = s.y;
            Feed(WM_MOUSEMOVE, long(MAKELPARAM(s.x, s.y)));
            Feed(right ? WM_RBUTTONDOWN : WM_LBUTTONDOWN, long(MAKELPARAM(s.x, s.y)));
            Feed(right ? WM_RBUTTONUP : WM_LBUTTONUP, long(MAKELPARAM(s.x, s.y)));
            return;
        }
        case ScriptStep::kRightDown:  // the right button held (a quick view stays up until rup)
        case ScriptStep::kRightUp:
            mouseX_ = s.x, mouseY_ = s.y;
            Feed(WM_MOUSEMOVE, long(MAKELPARAM(s.x, s.y)));
            Feed(s.kind == ScriptStep::kRightDown ? WM_RBUTTONDOWN : WM_RBUTTONUP, long(MAKELPARAM(s.x, s.y)));
            return;
        case ScriptStep::kKey: {
            const long lp = long(1 | (unsigned(s.x) << 16));
            Feed(WM_KEYDOWN, lp);
            Feed(WM_KEYUP, lp | long(0xc0000000u));
            return;
        }
        case ScriptStep::kShot:
            Refresh();
            if (log) log(std::string("shot ") + s.text + (SaveBmp(s.text) ? "" : " (failed)"));
            break;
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

void Platform::Pump() {
    if (headless) {
        if (feeder) feeder();
        if (onPump) onPump();
        if (quit) throw QuitRequested{};
        return;
    }
    MSG m;
    bool any = false;
    while (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) {
        any = true;
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
    RunScript();
    if (gpu_) gpu_->Flush();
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
    if (!any && (!input || input->head == input->tail)) Sleep(1);
}

bool Platform::SaveBmp(const std::string& path) const {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const int rowBytes = kWidth * 3;
    const uint32_t dataSize = uint32_t(rowBytes * kHeight);
    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{};
    fh.bfType = 0x4d42;
    fh.bfOffBits = sizeof fh + sizeof ih;
    fh.bfSize = fh.bfOffBits + dataSize;
    ih.biSize = sizeof ih;
    ih.biWidth = kWidth;
    ih.biHeight = kHeight;
    ih.biPlanes = 1;
    ih.biBitCount = 24;
    ih.biSizeImage = dataSize;
    std::fwrite(&fh, sizeof fh, 1, f);
    std::fwrite(&ih, sizeof ih, 1, f);
    std::vector<uint8_t> row(size_t(rowBytes), 0);
    for (int y = kHeight - 1; y >= 0; --y) {
        for (int x = 0; x < kWidth; ++x) {
            const uint16_t p = frame_[size_t(y) * kWidth + size_t(x)];
            const int r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
            row[size_t(x) * 3 + 0] = uint8_t(b * 255 / 31);
            row[size_t(x) * 3 + 1] = uint8_t(g * 255 / 63);
            row[size_t(x) * 3 + 2] = uint8_t(r * 255 / 31);
        }
        std::fwrite(row.data(), 1, row.size(), f);
    }
    std::fclose(f);
    return true;
}

}  // namespace app
