#pragma once
// The platform layer of h3_game: the window, the 16-bit 800x600 surface's output, the Windows message pump feeding
// the UI's input manager, the clock and the software pointer. This is our own code, not a port: the original's
// DirectDraw primary surface (wingraph.cpp) becomes a GDI blit of the same RGB565 buffer (StretchDIBits with
// BI_BITFIELDS), so the logic above it (heroWindowManager::updateScreen -> robAppBlit) stays the original's.
//
// What the original's window procedure does with input (kbwin.cpp: WM_KEY* to inputManager's keyboard handler,
// WM_MOUSE* to its mouse handler) is kept: Pump() hands the messages to h3::ui::InputManager::KeyboardMessage /
// MouseMessage, which are the ported handlers.
//
// A script (Platform::Script) can stand in for the player: timed clicks, keys, screenshots and the quit, so the game can
// be checked unattended (h3_game --script file).
//
// The output is chosen at run time (OutputSettings, gpu_layout.h; re/notes/gpu-output.md): the GDI blit above, or
// ours on Direct3D 11 (GpuOutput: the frame as a texture scaled to a resizable window, borderless fullscreen by
// Alt+Enter, vsync on/off). The D3D11 output falls back to GDI when its device cannot be made.
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "app/gpu_layout.h"
#include "h3/res/def.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/input.h"
#include "h3/ui/menubar.h"

namespace app {

// Thrown out of the pump when the window was closed (or the script quits): the loops of the game unwind to main.
struct QuitRequested {};
class GpuOutput;

struct ScriptStep {
    enum Kind { kWait, kMove, kClick, kRightClick, kKey, kShot, kQuit, kLog, kRightDown, kRightUp, kMenu } kind = kWait;
    int x = 0, y = 0;    // kMove/kClick: the client position; kKey: x the scan code; kMenu: x the menu command
    int ms = 0;          // kWait
    std::string text;    // kShot: the file; kLog: the line
};

class Platform {
public:
    Platform();
    ~Platform();
    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;

    // The window (800x600 client area; `scale` 1 or 2) and the screen buffer the window manager draws into.
    // The output follows `output` (set before Create).
    bool Create(const char* title, int scale, bool visible);
    uint16_t* Pixels() { return pixels_.data(); }
    static constexpr int kWidth = 800, kHeight = 600;

    // robAppBlit: the rectangle [left, right) x [top, bottom) of the buffer to the displayed surface (as the original
    // blits only that rectangle from the back buffer to the primary surface: the rest of the display keeps what an
    // earlier blit put there), then the display shown with the pointer drawn over it.
    void Present(int left, int top, int right, int bottom);
    // The displayed surface shown again (the pointer moved, shown, hidden or changed): no part of the buffer is taken.
    void Refresh();
    // process1WindowsMessage: every pending Windows message dispatched (input goes to `input`); the script advanced.
    // Throws QuitRequested once the window is closed.
    void Pump();
    uint32_t Time() const;  // timeGetTime
    void MouseCoords(int& x, int& y) const { x = mouseX_, y = mouseY_; }
    int Qualifiers() const;  // getCurrQuals: Shift 1, Ctrl 4, Alt 0x20

    // The software pointer: the frame of the DEF (null: none) with its hot spot.
    void SetPointerImage(const h3::res::Def* def, const h3::res::BlendMasks& masks, int frame, int hotX, int hotY);
    void ShowPointer(bool on);

    // A screenshot of the buffer as a 24-bit BMP.
    bool SaveBmp(const std::string& path) const;

    OutputSettings output;
    // The output in use (D3D11 only when its device was made).
    bool GpuActive() const { return gpu_ != nullptr; }
    bool Fullscreen() const { return fullscreen_; }
    void SetFullscreen(bool on);  // borderless on the window's monitor (both outputs; GDI letterboxed, aspect kept)

    h3::ui::InputManager* input = nullptr;
    // The F1/F4 condition of the keyboard handler (the window manager is open, the chat line has no focus).
    std::function<bool()> windowManagerOpen;
    std::vector<ScriptStep> script;
    // The control API's input (app/control): a step queued after the script's, run the same way.
    void QueueInput(const ScriptStep& s) { script.push_back(s); }
    size_t ScriptPending() const { return script.size() - scriptAt_; }
    // Called at the end of every Pump, before the quit check (the control API's safe point: between messages). Unset
    // unless h3_game runs with --control.
    std::function<void()> onPump;
    std::function<void(const std::string&)> log;
    bool quit = false;
    // appWndProc's WM_CLOSE (the close box, Alt+F4): asked once the pending messages are dispatched (the original asks
    // inside the window procedure; a modal dialog there would pump in a callback). true: the window closes (quit).
    // Unset: it closes at once. App::CloseQuestion: gameUnsaved GOG 0x4f4310's "quit?" box.
    std::function<bool()> closeQuestion;

    // The window's menu bar (h3/ui/menubar.h): its Windows calls on this window. Setting or removing the menu keeps the
    // client area's size (the window grows or shrinks by the bar). Headless: no window, the menus' own calls only.
    h3::ui::MenuApi& Menus() { return menus_; }
    void* Hwnd() const { return hwnd_; }
    // appWndProc's WM_COMMAND (appCommand GOG 0x4f8060): the menu command's wParam, run by Pump once the pending
    // messages are dispatched (as the close question: its dialogs and windows pump themselves).
    std::function<void(unsigned wParam)> command;
    void PostCommand(unsigned wParam) { commands_.push_back(wParam); }  // a command run as WM_COMMAND's
    // setFullScreenStatus's kbChangeMenu(0) (wingraph.cpp): called with the new state before the switch to fullscreen
    // (the windowed rectangle then has no menu) and after the switch back.
    std::function<void(bool fullscreen)> fullscreenChanged;

    // The headless mode (the end-to-end test drives the game in its own process: tests/difftest/diff_e2e_menu.cpp):
    // no window is created; Pump() calls `feeder` instead of the Windows message loop and the script, the clock is
    // `clock`, the qualifiers `qualifiers`, and every Present goes to `presented` (the rectangle). The feeder hands
    // input to the game through Feed (the window procedure's handlers) and may switch to its controller.
    bool headless = false;
    std::function<void()> feeder;
    std::function<uint32_t()> clock;
    int qualifiers = 0;
    std::function<void(int, int, int, int)> presented;
    // The window procedure's handling of one input message (WM_KEY*, WM_MOUSE*: the client position in lParam), as
    // a real message would reach InputManager's handlers; the pointer position follows the mouse messages.
    void Feed(unsigned winMsg, long lParam);
    void SetMouse(int x, int y) { mouseX_ = x, mouseY_ = y; }
    // The presented frame (the screen with the pointer drawn over it).
    const std::vector<uint16_t>& Frame() const { return frame_; }

private:
    static intptr_t __stdcall WndProc(void* hwnd, unsigned msg, uintptr_t wp, intptr_t lp);  // WNDPROC
    class MenuCalls : public h3::ui::MenuApi {
    public:
        explicit MenuCalls(Platform& p) : p_(p) {}
        void SetMenu(uint32_t menu) override;
        void DrawMenuBar() override;
        void DestroyMenu(uint32_t menu) override;
        int GetMenuItemCount(uint32_t menu) override;
        uint32_t GetMenuItemID(uint32_t menu, int position) override;
        uint32_t GetSubMenu(uint32_t menu, int position) override;
        void EnableMenuItem(uint32_t menu, uint32_t id, uint32_t flags) override;
        void CheckMenuItem(uint32_t menu, uint32_t id, uint32_t flags) override;

    private:
        Platform& p_;
    };
    MenuCalls menus_{*this};
    std::vector<unsigned> commands_;  // WM_COMMAND's wParams not run yet
    bool closePending_ = false;  // a WM_CLOSE not asked yet
    intptr_t Handle(unsigned msg, uintptr_t wp, intptr_t lp);
    void RunScript();
    void Show();  // frame_ from primary_ with the pointer (and the frame counter) to the output
    void Paint();
    // The frame counter (output.fps): presents per second and the output's mean cost per present, drawn into frame_.
    void DrawFpsCounter();
    void CountPresent(double outputMs);
    // A client point (window pixels) to the surface's pixel, for the output in use.
    void ClientToSurface(int cx, int cy, int& x, int& y) const;

    void* hwnd_ = nullptr;
    int scale_ = 1;
    std::unique_ptr<GpuOutput> gpu_;
    bool fullscreen_ = false;
    long windowedStyle_ = 0;
    int windowedRect_[4] = {0, 0, 0, 0};  // the window's rectangle before fullscreen
    std::vector<uint16_t> pixels_;
    std::vector<uint16_t> primary_;  // the displayed surface: the rectangles of the buffer blitted so far
    std::vector<uint16_t> frame_;    // the presented image: primary_ with the pointer
    // The frame counter's window: presents and output time since windowStart; the shown values of the last window.
    long long fpsWindowStart_ = 0;
    int fpsPresents_ = 0;
    double fpsOutputMs_ = 0;
    int fpsShown_ = -1;
    double fpsShownMs_ = 0;
    int mouseX_ = 0, mouseY_ = 0;
    // The pointer.
    std::unique_ptr<h3::ui::Bitmap16> pointer_;
    std::vector<uint8_t> pointerMask_;
    int hotX_ = 0, hotY_ = 0;
    bool pointerOn_ = true;
    bool pointerValid_ = false;
    // The script.
    size_t scriptAt_ = 0;
    uint32_t scriptWaitUntil_ = 0;
};

}  // namespace app
