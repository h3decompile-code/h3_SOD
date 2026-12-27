#pragma once
// The platform layer of h3_game: the window, the 16-bit surface's output (h3::ui::Layout's size, 800x600 in the original), the Windows message pump feeding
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
// ours on Direct3D 11 (GpuOutput: the frame as a texture scaled by a shader, vsync on/off). Both scale the frame into
// the same window: resizable or borderless over the monitor (Alt+Enter), aware of the monitor's DPI, so its pixels are
// the monitor's. The D3D11 output falls back to GDI when its device cannot be made.
//
// ApplyOutput changes everything of the settings but the surface at once. The surface (h3::ui::Layout's size,
// Bitmap16::deep's pixels) belongs to the windows drawn into it: App rebuilds it where none is open (App::
// RebuildScreen); until then the old one is shown scaled.
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "app/gpu_layout.h"
#include "app/hd_window.h"
#include "app/pointer_lag.h"
#include "app/system_cursor.h"
#include "h3/res/def.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/input.h"
#include "h3/ui/layout.h"
#include "h3/ui/menubar.h"

namespace app {

// Thrown out of the pump when the window was closed (or the script quits): the loops of the game unwind to main.
struct QuitRequested {};
// HD's L, HD.UI.Ext.CombatOptionsDlg and SoD_SP's Shift + F9 leave a battle and its game for a command of oldmain (HD_SOD 0x01008490 puts back the
// stack kept at ENG 0x4f0506 and jumps to 0x4f051b): thrown by the closed battle, caught by the game's loop.
struct LeaveGame {
    int command;
};
class GpuOutput;

// Where the window is when it is no full screen, and whether it is maximized now.
struct WindowPlacing {
    int x = 0, y = 0, w = 0, h = 0;
    bool maximized = false;
};

struct ScriptStep {
    enum Kind { kWait, kMove, kClick, kRightClick, kKey, kShot, kQuit, kLog, kRightDown, kRightUp, kMenu, kShotBuffer, kWheel, kHold,
                kDoubleClick, kMiddleClick, kUntil, kLag, kSettled } kind = kWait;
    int x = 0, y = 0;    // kMove/kClick: the client position; kKey: x the scan code; kMenu: x the menu command;
                         // kWheel: x the wheel notches (positive: away from the player)
    int ms = 0;          // kWait
    std::string text;    // kShot / kShotBuffer: the file; kLog: the line; kUntil: the places; kSettled: its name in the log, none: the sums begin
};

class Platform {
public:
    Platform();
    ~Platform();
    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;

    // The window (WindowClient of the chosen size) and the screen buffer the window manager draws into.
    // The output follows `output` (set before Create).
    bool Create(const char* title, bool visible);
    // Its format is Bitmap16::deep's when the platform's surfaces were made.
    h3::ui::Bitmap16& Buffer() { return *pixels_; }
    std::string PointerText() const;  // whose it is and where, for the checks
    uint16_t* Pixels() { return pixels_->Map(0, 0); }  // a 16-bit buffer's
    // The surface's size: h3::ui::Layout()'s when the platform was made.
    int Width() const { return width_; }
    int Height() const { return height_; }
    // The part of the surface the mouse positions given to the game belong to (WindowManager's canvas): positions
    // outside it are taken to its edge, as the original's windows never see one past 799 or 599.
    void SetCanvas(int x, int y, int w, int h, bool beyond) {
        canvasX_ = x, canvasY_ = y, canvasW_ = w, canvasH_ = h, canvasBeyond_ = beyond;
    }

    // robAppBlit: the rectangle [left, right) x [top, bottom) of the buffer to the displayed surface (as the original
    // blits only that rectangle from the back buffer to the primary surface: the rest of the display keeps what an
    // earlier blit put there), then the display shown with the pointer drawn over it.
    void Present(int left, int top, int right, int bottom);
    // The displayed surface shown again (the pointer moved, shown, hidden or changed): no part of the buffer is taken.
    void Refresh();
    // The tests': whether what was presented last is what the game and the viewer show now; `why` says what is still owed.
    bool Settled(std::string& why);
    bool sumsShown = false;  // set: Settled has something to compare
    void ShowOwed();  // a picture that waits for the output is made and given to it now
    void PresentBoard();  // the board as it is, with what was drawn on it since: the game's own picture is not taken
    // While one lives the display is not shown: what is presented meanwhile appears at the next present after it, whole.
    class Hold {
    public:
        explicit Hold(Platform& p) : p_(p) { ++p_.holds_; }
        ~Hold() { --p_.holds_; }
        Hold(const Hold&) = delete;
        Hold& operator=(const Hold&) = delete;

    private:
        Platform& p_;
    };
    // process1WindowsMessage: every pending Windows message dispatched (input goes to `input`); the script advanced.
    // Throws QuitRequested once the window is closed.
    void Pump();
    uint32_t Time() const;  // timeGetTime
    int RefreshPeriod() const;  // ms between two pictures of the display
    void MouseCoords(int& x, int& y) const;  // in the canvas
    int Qualifiers() const;  // getCurrQuals: Shift 1, Ctrl 4, Alt 0x20
    bool KeyHeld(int virtualKey) const;  // GetKeyState's down bit (headless: only what `qualifiers` says)
    // The held keys the game may ask for: Qualifiers' bits and kHeldA; without what `recordedKeys` says.
    static constexpr int kHeldA = 0x100;  // the letter A (SoD_SP's upgrade by a click in a town)
    int HeldNow() const;

    // The software pointer: the frame of the DEF (null: none) with its hot spot.
    void SetPointerImage(const h3::res::Def* def, const h3::res::BlendMasks& masks, int frame, int hotX, int hotY);
    void ShowPointer(bool on);
    // The pointer as Windows' cursor (OutputSettings::systemCursor), but not one drawn at a place of its own (DrawPointerAt). As HD's it stays while the game hides its pointer (a
    // walk, a video) and is gone under a quick view only.
    bool SystemCursor() const { return hwnd_ != nullptr && (lent_ || (output.systemCursor && !pointerApart_)); }
    // The pointer as it looks now is Windows' for a while, whatever the setting and the game say: it follows the hand while the program is busy.
    void LendPointer(bool on);
    void QuickViewPointer(bool on);
    // For the checks: the cursor's picture as Windows has it now (null: none).
    void* CursorHandle() const { return SystemCursor() && !quickView_ ? cursor_ : nullptr; }
    // What Windows shows over the picture. The viewer's own comes first: a change of the game's pointer must not take it away
    // until the mouse moves again (it blinked, the more the faster a recording was played).
    void SetCursorNow() const;  // over the game's picture only
    void* WindowCursor() const { return viewerCursor ? viewerCursor : CursorHandle(); }

    // A screenshot as a 24-bit BMP: what the window shows (the presented frame with the pointer), or with buffer the
    // game's screen buffer (what the next present of any area shows: the scripted checks of the drawing under windows).
    bool SaveBmp(const std::string& path, bool buffer = false);

    OutputSettings output;
    // The output in use (D3D11 only when its device was made).
    bool GpuActive() const { return gpu_ != nullptr; }
    bool Fullscreen() const { return fullscreen_; }
    // The whole of `s` but its surface (resolution, deep) in force; `output` is then what is really in use (an output
    // that cannot be made leaves GDI: false, and `error` says why).
    bool ApplyOutput(const OutputSettings& s, std::string* error = nullptr);
    void SetDisplay(DisplayMode d);
    void SetFullscreen(bool on) { SetDisplay(on ? DisplayMode::kFull : DisplayMode::kWindow); }
    // Alt+Enter has changed the display mode (output.display): App stores it.
    std::function<void()> displayToggled;
    // The player gave the window another size (output.window): App stores it and makes the surface for it.
    std::function<void()> windowSized;
    // Ctrl with + (1) or - (-1) of the numeric pad, as with HD Mod's HD.MCR: the next or the previous scaling filter.
    std::function<void(int step)> filterStep;
    // A line over the picture for a second and a half (HD's message box closes by itself after as long).
    void Note(const std::string& text);
    std::function<void(h3::ui::Bitmap16& picture, const std::string& text)> drawNote;
    // The frame counter over the picture (output.fps); `fps` 0: not measured yet.
    std::function<void(h3::ui::Bitmap16& picture, int fps)> drawCounter;
    // Whether the D3D11 output can be made on this computer (tried once with a device of its own).
    bool GpuAvailable();
    // The monitor the window is on: its size in pixels and its DPI (96: the desktop is not scaled).
    Size Monitor() const;
    Desktop CurrentDesktop() const;
    static Desktop PrimaryDesktop();  // before the window is made: it opens there
    int MonitorDpi() const;
    // The surface `s` asks for on that monitor.
    Size SurfaceFor(const OutputSettings& s) const;
    // New buffers at h3::ui::Layout()'s size with Bitmap16::deep's pixels, black; the window follows the size. The
    // window manager's canvases still show the old ones: App::RebuildScreen.
    void RebuildSurfaces();
    // The client area's size (0x0 without a window or minimised).
    Size Client() const;

    // A check of how long the pointer waits; its report goes to the log (Pump).
    void MeasurePointer(PointerLag::Way way) { lag_ = std::make_unique<PointerLag>(hwnd_, way); }
    bool MeasuresPointer() const { return lag_ != nullptr; }
    void MoveKept() { if (lag_) lag_->Kept(); }  // a move of the mouse is put aside, to be sent again

    // --- the replay viewer (app/replay): the game's picture as a part of a larger one, with the viewer's panel beside
    // it --- The larger picture: its size and the place of the game's picture in it; {0, 0}: the game's picture alone
    // again. It has the game's pixels and stays black where nobody draws.
    void SetBoard(Size whole, int gameX, int gameY);
    // The board for the surface as it is: with the viewer's column at the right, when the surface was made without it; a surface that
    // waits to be made anew stands in the middle.
    void FitBoard();
    std::function<int(Size whole)> column;  // how much of the picture's width is the viewer's, not the game's (SurfaceFor)
    std::function<void(h3::ui::Bitmap16& board)> overBoard;  // draws over the game's picture on it
    int GameX() const { return gameX_; }
    int GameY() const { return gameY_; }
    h3::ui::Bitmap16* Board() { return board_.get(); }
    Size Shown() const { return board_ ? Size{board_->Width(), board_->Height()} : Size{width_, height_}; }
    void ClientToShown(int cx, int cy, int& x, int& y) const;  // a client point to the shown picture's pixel
    void ShownToClient(int x, int y, int& cx, int& cy) const;  // and back: a point inside that pixel
    // A window message as if Windows had sent it (the viewer's test commands).
    void Receive(unsigned msg, uintptr_t wp, intptr_t lp) { Handle(msg, wp, lp); }
    void FeedMouse(unsigned winMsg, int x, int y);  // at a point of the surface: the canvas has its own coordinates
    // Where the pointer is drawn, whatever the game believes (the viewer shows it on its way to the next click).
    void DrawPointerAt(int x, int y) { drawnX_ = x, drawnY_ = y, PointerApart(true); }
    bool pointerStays = false;  // also while the game hides it: in a replay played fast each walk hides it for a moment, and it would blink
    void DrawPointerAtMouse() { PointerApart(false); }
    std::function<bool(unsigned msg, uintptr_t wp, intptr_t lp)>
        onWindowMessage;           // true: taken, the game sees nothing of it
    bool ownKeysOnly = false;      // the keyboard's held keys are heldByScript's alone
    bool unattended = false;       // a hidden run: the same, always; the keys someone holds in another program are not its
    bool showNothing = false;      // no picture goes to the window (played ahead at full speed)
    int showEvery = 0;             // ms at least between two pictures; what is presented meanwhile comes with the next one
    bool noSleep = false;          // and the idle loops do not rest
    bool sound = true;             // false: nothing new is heard
    void* viewerCursor = nullptr;  // the window's own cursor (HCURSOR) while the game draws its pointer
    bool DispatchMessages();       // the pending Windows messages, nothing else of Pump; true: there were some
    // The window's place (the frame included), as another copy of the program gives and takes it.
    void PlaceWindow(const WindowPlacing& p);
    WindowPlacing Placing() const;
    void Maximize(bool on);
    // What the card's output shows, read back from its own buffer (the tests).
    // What the window itself shows (its inside, scaled, with the bars) as a BMP, with either output, and how it stands in words.
    bool SaveShown(const std::string& path);
    std::string WindowText() const;
    bool PresentedPicture(std::vector<uint32_t>& pixels, Size& size);
    void ShowWindowNow();

    h3::ui::InputManager* input = nullptr;
    // HD Mod's options in the window procedure (the double click, the middle button, the pointer kept in the window).
    HdWindow hd{WindowsSystem([this] { return hwnd_; })};
    // The F1/F4 condition of the keyboard handler (the window manager is open, the chat line has no focus).
    std::function<bool()> windowManagerOpen;
    std::vector<ScriptStep> script;
    // The control API's input (app/control): a step queued after the script's, run the same way.
    void QueueInput(const ScriptStep& s) { script.push_back(s); }
    size_t ScriptPending() const { return script.size() - scriptAt_; }
    // Called at the end of every Pump, before the quit check (the control API's safe point: between messages). Unset
    // unless h3_game runs with --control.
    std::function<void()> onPump;
    // Every input message on its way to the game (the recorder's gate): true: kept back. Unset in a normal game.
    std::function<bool(unsigned winMsg, long lParam)> onInput;
    std::function<void()> onWheel;  // the wheel was turned (the recorder's)
    // Where the game waits for the player (recorder.h, WaitPlace::kind; 0: it does not, or inputs are still kept back). Set by
    // the recorder: the script then gives no input before the last one was taken, and "until MT" waits for the map or a town.
    std::function<char()> waitPlace;
    std::function<void()> afterInput;  // in every Pump, once the messages and the script's step are in
    std::function<void(const std::string&)> log;
    bool quit = false;
    // appWndProc's WM_CLOSE (the close box, Alt+F4): asked once the pending messages are dispatched (the original asks
    // inside the window procedure; a modal dialog there would pump in a callback). true: the window closes (quit).
    // Unset: it closes at once. App::CloseQuestion: gameUnsaved GOG 0x4f4310's "quit?" box.
    std::function<bool()> closeQuestion;
    // appWndProc's WM_ACTIVATEAPP: another program comes to the front (false) or ours again (true).
    std::function<void(bool active)> appActivated;

    // The window's menu bar (h3/ui/menubar.h): its Windows calls on this window. Setting or removing the menu keeps the
    // client area's size (the window grows or shrinks by the bar). Headless: no window, the menus' own calls only.
    h3::ui::MenuApi& Menus() { return menus_; }
    void* Hwnd() const { return hwnd_; }
    // One window for the program and the copies of it that show a recording: the program's own stays from its start to its
    // end, a copy has a child window over the whole of its inside (`host`, the program's window; set before Create). Windows
    // gives the mouse and the keys to the child; what belongs to the window itself (its size, the display mode, the
    // activation, the closing) is asked of the program or told by it.
    uintptr_t host = 0;
    void* TopWindow() const { return host ? reinterpret_cast<void*>(host) : hwnd_; }  // the one Windows brings forward
    // The program's side: the copy's child that covers our picture now; 0: ours is seen again.
    void SetCopy(uintptr_t child);
    uintptr_t Copy() const { return copy_; }
    void* GpuWindow() const { return gpuWindow_; }  // the tests'
    // appWndProc's WM_COMMAND (appCommand GOG 0x4f8060): the menu command's wParam, run by Pump once the pending
    // messages are dispatched (as the close question: its dialogs and windows pump themselves).
    std::function<void(unsigned wParam)> command;
    void PostCommand(unsigned wParam) { commands_.push_back(wParam); }  // a command run as WM_COMMAND's
    // setFullScreenStatus's kbChangeMenu(0) (wingraph.cpp): called with the new state before the switch to fullscreen
    // (the windowed rectangle then has no menu) and after the switch back.
    std::function<void(bool fullscreen)> fullscreenChanged;
    // The menu bar on the window (h3_game --menu): off by default. The menus are loaded and every menu call still
    // runs (the items' state, kbChangeMenu); only SetMenu leaves the window without the bar.
    bool showMenuBar = false;
    // The window's icons: the class has our own (h3_game's resource 1); the installed game's exe (its module loaded
    // as a data file, as the menus) gives its first icon group when it has one.
    void SetWindowIcons(void* exeModule);

    // The headless mode (the end-to-end test drives the game in its own process: tests/difftest/diff_e2e_menu.cpp):
    // no window is created; Pump() calls `feeder` instead of the Windows message loop and the script, the clock is
    // `clock`, the qualifiers `qualifiers`, and every Present goes to `presented` (the rectangle). The feeder hands
    // input to the game through Feed (the window procedure's handlers) and may switch to its controller.
    bool headless = false;
    std::function<void()> feeder;
    std::function<uint32_t()> clock;
    int qualifiers = 0;
    // The recorder's: the keys held when the input that is being handled was given (HeldNow's bits), whatever the keyboard
    // says by the time the game asks; -1: the keyboard itself.
    int recordedKeys = -1;
    int heldByScript = 0;  // the script's "hold N": these keys (Qualifiers bits) are down until the next one
    int heldKeyByScript = 0;  // and this virtual key, a letter's (input.hold)
    std::function<void(int, int, int, int)> presented;
    // The window procedure's handling of one input message (WM_KEY*, WM_MOUSE*: the client position in lParam), as
    // a real message would reach InputManager's handlers; the pointer position follows the mouse messages.
    void Feed(unsigned winMsg, long lParam);
    Size Mouse() const { return {mouseX_, mouseY_}; }
    void SetMouse(int x, int y) { mouseX_ = x, mouseY_ = y; }
    // The mouse wheel (WM_MOUSEWHEEL; the original has none): the turned distance not taken yet, in WHEEL_DELTA units
    // of 120 per notch, positive away from the player. Our own windows take whole notches (TakeWheelNotches); the
    // original's windows never read it.
    int wheelDelta = 0;
    void Wheel(int delta);  // turned: kept, or given to HD's window that is open
    int TakeWheelNotches() {
        const int n = wheelDelta / kWheelNotch;
        wheelDelta -= n * kWheelNotch;
        return n;
    }
    static constexpr int kWheelNotch = 120;  // WHEEL_DELTA
    // What the player sees: the presented frame with the pointer over it, whoever draws it.
    const h3::ui::Bitmap16& Frame();
    std::function<void()> shown;  // after every frame given to the output (the control API's ui.record)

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
    void DrawPointer(h3::ui::Bitmap16& to) const;
    void UpdateCursor();  // cursor_ made again: another pointer or another scale
    bool MakeWindow();  // hwnd_, hidden
    static intptr_t __stdcall GpuProc(void* hwnd, unsigned msg, uintptr_t wp, intptr_t lp);  // WNDPROC
    // Direct3D 11 draws into a child window without any input: what a swap chain has drawn into shows no GDI drawing any more,
    // and the window itself is to stay the same.
    void DropGpu();
    bool CopyMessage(unsigned msg, uintptr_t wp, intptr_t lp);  // of the program's window while a copy covers it; true: taken
    bool AskHost(unsigned what, uintptr_t wp, intptr_t lp = 0);
    void TakeSizeKind(uintptr_t kind);  // WM_SIZE's
    uintptr_t copy_ = 0;
    void* gpuWindow_ = nullptr;
    bool StartGpu(std::string& error);
    // The window of the chosen size (WindowClient) in the middle of where it was, inside the work area.
    void FitWindow();
    void CoverMonitor();  // over the whole monitor
    void Repaint();
    int holds_ = 0;  // Hold objects alive
    uint32_t shownAt_ = 0;  // showEvery's
    bool late_ = false;
    void Show();  // what is on the displayed surface to the output: now, or once the output has room for it
    void Compose();  // frame_ from primary_ with the pointer (and the frame counter), and the board
    uint32_t composedAt_ = 0;
    uint64_t shownSum_ = 0;
    bool owed_ = false;  // the output had no room: the picture is made when it has, once for all that was presented meanwhile
    void Paint();
    void PaintOn(void* dc);  // HDC
    std::vector<uint8_t> scaled_;  // PaintOn's
    void CountPresent();  // for the frame counter (output.fps)
    // A client point (window pixels) to the surface's pixel, for the output in use.
    void ClientToSurface(int cx, int cy, int& x, int& y) const;

    void* hwnd_ = nullptr;
    static constexpr int kIconKinds = 2;  // WM_SETICON's ICON_BIG and ICON_SMALL
    void* icons_[kIconKinds] = {};  // the game's big and small icons, destroyed with the window
    std::string title_;
    int gpuAvailable_ = -1;  // GpuAvailable's answer; -1: not asked yet
    bool refit_ = false;     // the chosen size changed while the window was full screen
    void TakeWindowSize();   // the window's inside is the chosen size now
    bool maximized_ = false;
    bool maximizedHidden_ = false;  // Maximize of a hidden window; its other place is in windowedRect_
    Size clientBeforeDrag_;  // while the player moves or sizes the window
    std::unique_ptr<GpuOutput> gpu_;
    bool fullscreen_ = false;
    int windowedRect_[4] = {0, 0, 0, 0};  // the window's rectangle before fullscreen
    // A surface position to the canvas, and a mouse message at one handed to the game.
    void ToCanvas(int& x, int& y) const;


    std::unique_ptr<h3::ui::Bitmap16> board_, boardRows_;  // the picture, and its rows of whole dwords
    int gameX_ = 0, gameY_ = 0;  // the game's picture on it
    int drawnX_ = 0, drawnY_ = 0;
    bool pointerApart_ = false;
    bool lent_ = false;
    bool pointerMoved_ = false;  // and is to be drawn there, once for all the messages that wait
    void PointerApart(bool on);
    const h3::ui::Bitmap16& Whole() const { return board_ ? *board_ : *frame_; }

    void MakeSurfaces();  // the buffers at h3::ui::Layout()'s size

    int width_ = 0, height_ = 0;
    int canvasX_ = 0, canvasY_ = 0, canvasW_ = 0, canvasH_ = 0;
    bool canvasBeyond_ = false;  // positions outside the canvas are given as they are
    std::unique_ptr<h3::ui::Bitmap16> pixels_;   // the buffer
    std::unique_ptr<h3::ui::Bitmap16> primary_;  // the displayed surface: the rectangles of the buffer blitted so far
    std::unique_ptr<h3::ui::Bitmap16> frame_;    // the presented image: primary_ with the pointer; a part of frameRows_
    std::unique_ptr<h3::ui::Bitmap16> frameRows_;  // an even number of pixels in a row: GDI's rows are whole dwords
    std::string note_;
    unsigned long noteUntil_ = 0;  // GetTickCount
    // The frame counter's window: presents since windowStart; the shown value of the last window (0: none yet).
    long long fpsWindowStart_ = 0;
    int fpsPresents_ = 0;
    long long fpsLastPresent_ = 0;
    int fpsShown_ = 0;
    int mouseX_ = 0, mouseY_ = 0;
    // The pointer.
    std::unique_ptr<h3::ui::Bitmap16> pointer_;
    std::vector<uint8_t> pointerMask_;
    CursorPicture cursorPicture_;  // the pointer's, at the game's own size
    void* cursor_ = nullptr;       // HCURSOR
    bool quickView_ = false;
    mutable std::unique_ptr<h3::ui::Bitmap16> shot_;  // Frame's, with a system cursor
    int hotX_ = 0, hotY_ = 0;
    bool pointerOn_ = true;
    bool pointerValid_ = false;
    std::unique_ptr<PointerLag> lag_;
    void ReportLag();
    void FlushOutput();  // a picture the card had no room for
    // The script.
    size_t scriptAt_ = 0;
    uint32_t scriptWaitUntil_ = 0;
};

}  // namespace app
