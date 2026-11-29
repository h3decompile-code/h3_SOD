#pragma once
// The window manager, windows and the widget base (homm3-decomp winmgr.cpp, window.cpp, widget.cpp; GOG addresses).
//
// widget (0x30 bytes): constructor 0x5fe340, destructor 0x5fe430, initialize 0x5fe480, open 0x5fe4d0, main 0x5fe4f0,
//   sendMessage 0x5fe7c0, dim 0x5fe800, setHelpText 0x5fe840, processHover 0x5fe930, enable 0x5fe940; the hover
//   latch widget::s_lastHoverWidget 0x6aac68.
// heroWindow (0x4c): constructor 0x5fe9f0, open 0x5feae0, close 0x5fec60, addWidget 0x5fecb0, removeWidget 0x5fed60,
//   broadcastMessage 0x5fede0 / 0x5fee40, widgetSetStatus 0x5feed0, widgetClearStatus 0x5fef60, getWidget 0x5feff0,
//   drawWindow 0x5ff020, saveBackground 0x5ff100, restoreBackground 0x5ff1c0, centerWindow 0x5ff240, findWidget
//   0x5ff3b0, findWidgetPtr 0x5ff3e0, doModal 0x5ff460, setFocus 0x5ff490, heroWindowHandler 0x5ff500,
//   deleteWidgets 0x5ff510, addWidgetsToMessageStream 0x5ff570, sleepAllWidgets 0x5ff5b0, onSleepChange 0x5ff5f0.
// CHeroWindowEx (0x50): constructor 0x5ff640, processHover 0x5ff6e0, processRightSelect 0x5ff790, windowHandler
//   0x5ff820, getRolloverWidget 0x5ff8d0, setHelpText 0x5ff8e0.
// heroWindowManager (0x60): constructor 0x602170, open 0x6021b0, close 0x6022d0, main 0x602320, convertToHover
//   0x602360, broadcastMessage 0x602370, addWindow 0x6023b0, removeWindow 0x6024a0, doDialog 0x602520, doDialogDraw
//   0x6027a0, doQuickView 0x602a40, updateScreen 0x602bd0, fadeScreen 0x602c50, saveFizzleSourceX 0x602cc0,
//   fizzleForwardX 0x602dc0, releaseFizzleSource 0x6030c0, fadeToBlack 0x6030e0, fadeFromBlack 0x6032e0.
//
// The game's globals these functions use (g_windowManager, g_inputManager, g_timers, widget::s_lastHoverWidget,
// g_inDialog, ...) are the fields of Ui. Everything outside the window system (DirectDraw's robAppBlit, timeGetTime,
// the sound poll, the Windows message pump, the mouse manager, video, menus, the help popup) goes through UiHost.
// Not reproduced: the exception paths of doDialog/doDialogDraw/doQuickView (the original rethrows after undoing
// each step; the port has no exceptions in these loops), the network checks of doQuickView (g_remoteOn) and the
// combat-over branch DC's broadcastMessage had (absent in the reference).
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "h3/core/random.h"
#include "h3/res/def.h"
#include "h3/res/loader.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/input.h"
#include "h3/ui/menubar.h"
#include "h3/ui/message.h"

namespace h3::ui {

// The original's window globals (g_mainMenu, g_singleSelectionWindow, g_multiPlayerWindow, ...): each module registers
// its pointer here. A test that runs two games in one process (tests/difftest/diff_net_e2e.cpp) swaps their values
// with the game it switches to.
std::vector<void**>& WindowGlobals();
struct RegisterWindowGlobal {
    template <class T>
    explicit RegisterWindowGlobal(T** p) {
        WindowGlobals().push_back(reinterpret_cast<void**>(p));
    }
};

class Widget;
class Window;
class WindowManager;
class TextWidget;

constexpr int kScreenWidth = 800, kScreenHeight = 600;
constexpr int kAllWidgetsLow = -0xffff, kAllWidgetsHigh = 0xffff;

// heroWindow::type flags.
enum WindowFlag : uint32_t { kWinFixedLayer = 1, kWinSaveBackground = 2, kWinShadowed = 0x10 };

class UiHost : public InputHost {
public:
    virtual uint32_t Time() = 0;                       // GameTime::get 0x4f82e0 (timeGetTime)
    virtual void Blit(int left, int top, int right, int bottom) { (void)left, (void)top, (void)right, (void)bottom; }  // robAppBlit 0x5ffe70
    virtual void MouseMain(Message& msg) { (void)msg; }  // mouseManager::main (the drag loops of buttons and sliders)
    virtual void SetPointer(int frame) { (void)frame; }  // mouseManager::setPointer(frame, DEFAULT_SET)
    virtual void ShowPointer(bool on) { (void)on; }    // mouseManager::showPointer
    virtual void HidePointer() {}
    virtual bool VideoPlaying() { return false; }      // 0x597990
    virtual void VideoDrawCurrentFrame() {}            // 0x597740
    virtual void SetNoDialogMenus(int on) { (void)on; }  // setNoDialogMenus GOG 0x4f81e0 (h3/ui/menubar.h)
    // The window's menu bar (h3/ui/menubar.h): its globals (g_dfltMenu, g_gameMenu, g_currMenu, g_activeMenu; null: no
    // menu bar, as in the tests), kbChangeMenu GOG 0x4f8180 and CheckMenuItem(g_activeMenu, id, flags).
    virtual MenuBarState* MenuBar() { return nullptr; }
    virtual void KbChangeMenu(uint32_t menu) { (void)menu; }
    virtual void CheckMenuItem(uint32_t id, uint32_t flags) { (void)id, (void)flags; }
    virtual void ClickSound() {}                       // button::select's click sample (button::s_clickSample)
    // CHeroWindowEx::processRightSelect: normalDialog(text, 4, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0).
    virtual void HelpPopup(const char* text) { (void)text; }
    // type_normal_dialog_frame::handleClick: the popup describing a message box icon (luck, morale, artifact, ...).
    virtual void ResourceHelp(int resource, int qualifier) { (void)resource, (void)qualifier; }
};

// The global state of the window system.
struct Ui {
    UiHost* host = nullptr;
    res::ResourceContext* res = nullptr;
    res::BlendMasks blend = res::BlendMasks::FromFormat(res::PixelFormat::Rgb565());
    const res::Palette16* systemPalette = nullptr;  // g_systemPalette (game.pal in 16 bits)
    const res::Palette16* playerPalette = nullptr;  // g_playerPalette 0x6aaca8 (32 colours per player)
    const res::Palette888* playerPalette24 = nullptr;  // g_playerPalette24 0x6aacac
    Random* rng = nullptr;                          // the game's rand (iconWidget::nextRandomFrame)
    WindowManager* wm = nullptr;                    // g_windowManager
    InputManager* input = nullptr;                  // g_inputManager
    uint32_t timers[10] = {};                       // g_timers 0x698998 (slot 2: the button repeat)
    Widget* lastHoverWidget = nullptr;              // widget::s_lastHoverWidget
    bool clickSample = false;                       // button::s_clickSample loaded
    int buttonLeftRightSave = 0;                    // 0x694da8
    int sliderLeftRightSave = 0;                    // 0x69fdd4
    int textEntryEscaped = 0;                       // 0x697780
    int inDialog = 0;                               // 0x6989cc
    int sendMouseMoveMessages = 0;                  // 0x698a1c
    int dialogNestCount = 0;                        // 0x6aad20
    int completeDrawEnabled = 1;                    // 0x6989c0
    // The reference reads a font's negative-margin entries with a signed index (font.h); fonts loaded by widgets get
    // this setting.
    bool signedFontIndex = true;
    // Text drawings the port stopped (font.h: the signed index reading before the font object, the endless loops).
    int textNotReproduced = 0;
    // Draws where the original faults: an icon widget without a sprite (a DEF name the resource manager does not find,
    // e.g. an edited objects.txt's empty monster DEF in the high scores): iconWidget::draw GOG 0x4eae6f reads the NULL
    // sprite's type. Ours draws nothing and counts it (a refusal of the case).
    int faultedDraws = 0;
    // True while a modal loop waits for its next message (IdlePoll): a host that drives the game from a script (the
    // end-to-end test) knows the previous input was handled. Not the original's state.
    bool idlePoll = false;

    uint32_t Time() { return host->Time(); }
    // process1WindowsMessage of a loop that waits for input (doDialog, doDialogDraw, the quick view, the executive's
    // mainLoop): the same call, with idlePoll set around it.
    void IdlePoll();
    long ElapsedSince(uint32_t t) { return static_cast<long>(Time() - t); }
    bool IsPast(uint32_t t) { return ElapsedSince(t) >= 0; }
    void DelayTil(uint32_t t);  // GameTime::delayTil 0x4f82f0
    void Delay(int interval);   // GameTime::delay 0x4f83c0
    Bitmap16& Screen();         // g_windowManager->m_screenBitmap

    // ResourceManager::GetSprite / GetBitmap816 / GetBitmap16 / GetFont and Dispose.
    res::Def* GetSprite(const char* name);
    res::Pcx8Resource* GetBitmap816(const char* name);
    res::Pcx16Resource* GetBitmap16(const char* name);
    res::Font* GetFont(const char* name);
    void Dispose(res::ResourceItem* item);
};

class Widget {
public:
    Widget(Ui& ui, int x, int y, int w, int h, int id, int style);
    virtual ~Widget();
    Widget(const Widget&) = delete;
    Widget& operator=(const Widget&) = delete;

    void Initialize(int x, int y, int w, int h, int id, int style);
    virtual int Open(int newPriority, Window* parent);
    void Close() {}
    // widget::main; derived mains call it as their default.
    virtual int Main(Message& msg);
    virtual void Draw() const {}
    virtual int RealHeight() const { return height; }
    virtual int RealWidth() const { return width; }
    virtual void ProcessHover();
    virtual void Dim() const;
    virtual void Enable(bool on);
    virtual void OnSetFocus() {}
    virtual void OnKillFocus() {}
    virtual void OnSleepChange(int on) { (void)on; }

    void SetHelpText(const char* text, const char* rclick, bool copyText);
    int SendMessage(int command, int extra);
    const char* HelpText() const { return rollOver_; }
    const char* RclickText() const { return rightClick_ ? rightClick_ : rollOver_; }
    // The nest counter of the retail sleep (header inline expanded in heroWindow::onSleepChange).
    void Sleep(bool on) {
        if (on) {
            if (sleepCount++ == 0) OnSleepChange(1);
        } else {
            if (--sleepCount == 0) OnSleepChange(0);
        }
    }

    Ui& ui;
    Window* parent = nullptr;
    Widget* prev = nullptr;
    Widget* next = nullptr;
    int16_t id = 0;
    int16_t priority = -1;
    int16_t style = 0;
    int16_t status = kStActive | kStDrawn;
    int16_t x = 0, y = 0, width = 0, height = 0;
    int sleepCount = 0;

protected:
    // Hit test of a mouse message in the parent's coordinates (the 16-bit locals of the originals).
    bool Hit(int16_t mx, int16_t my) const { return mx >= x && my >= y && mx < x + width && my < y + height; }
    int ScreenX() const;
    int ScreenY() const;

private:
    const char* rollOver_ = nullptr;
    const char* rightClick_ = nullptr;
    bool freeText_ = false;
    std::string ownRollOver_, ownRightClick_;
};

class Window {
public:
    Window(Ui& ui, int x, int y, int w, int h, uint32_t type);
    virtual ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    virtual int Open(int newPriority, bool update);
    virtual void Close(bool update);
    virtual int HandleMessage(Message& msg) { (void)msg; return 0; }
    virtual void HandleWidgetHover(Widget* w) { (void)w; }
    virtual void DrawWindow(bool update, int lowId, int highId);
    virtual void DoModal(bool fadeIn);
    virtual void AddWidgetsToMessageStream();
    virtual void OnSleepChange(bool on);

    void CenterWindow(int cx, int cy);
    // Helpers without a body of their own in the reference (DC window.cpp; inlined where the game uses them).
    void EnableAllWidgets(bool enable);
    void RemoveAndDeleteWidget(int id);
    int BroadcastMessage(Message& msg);
    int BroadcastMessage(int id, int codeX, int codeY, int extra);
    int WidgetSetStatus(int id, int st) { return BroadcastMessage(kMsgWidget, kCmdSetStatus, id, st); }
    int WidgetClearStatus(int id, int st) { return BroadcastMessage(kMsgWidget, kCmdClearStatus, id, st); }
    Widget* FindWidgetPtr(int mx, int my) const;
    int FindWidget(int mx, int my) const;
    void AddWidget(Widget* w, int newPriority);
    void RemoveWidget(Widget* w);
    Widget* GetWidget(int id);
    void SetFocus(int id);
    void SleepAllWidgets(bool sleep);
    // heroWindow::deleteWidgets: destroys the widgets of the vector.
    void DeleteWidgets();
    // Puts a widget the window owns into its vector (the m_widgets.push_back(new ...) of the originals).
    template <class T>
    T* Own(std::unique_ptr<T> w) {
        T* p = w.get();
        owned_.push_back(std::move(w));
        widgets.push_back(p);
        return p;
    }
    // Keeps a widget alive with the window without putting it into the vector (widgets a caller adds itself).
    template <class T>
    T* Keep(std::unique_ptr<T> w) {
        T* p = w.get();
        owned_.push_back(std::move(w));
        return p;
    }
    // heroWindowHandler 0x5ff500: the dialog handler doModal passes to doDialog.
    static int Handler(Message& msg);

    Ui& ui;
    int priority = -1;
    Window* nextWindow = nullptr;
    Window* prevWindow = nullptr;
    uint32_t type = 0;
    int status = 0;
    int x = 0, y = 0, width = 0, height = 0;
    Widget* headWidget = nullptr;
    Widget* tailWidget = nullptr;
    std::vector<Widget*> widgets;  // m_widgets: hit testing (findWidgetPtr) and sleeping
    int focusId = -1;
    std::unique_ptr<Bitmap16> background;
    int sleepCount = 0;

private:
    int SaveBackground();
    void RestoreBackground(bool update);
    std::vector<std::unique_ptr<Widget>> owned_;
};

// CHeroWindowEx: a window with a rollover text line and right-click help.
struct HelpText {
    const char* text;
    const char* rclick;
};

class WindowEx : public Window {
public:
    WindowEx(Ui& ui, int x, int y, int w, int h, uint32_t type) : Window(ui, x, y, w, h, type) {}
    int HandleMessage(Message& msg) override { return WindowHandler(msg); }
    virtual int WindowHandler(Message& msg);
    virtual bool ProcessHover(int mouseX, int mouseY);
    virtual bool ProcessRightSelect(int id);
    void SetHelpText(const HelpText* help, int start, int stop, bool copyText);
    int rolloverId = -1;

protected:
    virtual int OnWidgetDeselect(int id, bool& exitFlag) { (void)id, (void)exitFlag; return 0; }
    virtual TextWidget* GetRolloverWidget() { return nullptr; }
};

// TSubWindow (0x34; GOG constructors 0x5aa340 / 0x5aa3c0, destructor 0x5aa410, initialize 0x5aa470, addWidget
// 0x5aa4a0, draw 0x5aa4f0, saveBackground 0x5aa560, restoreBackground 0x5aa610): a rectangle of a window whose widgets
// are placed relative to it and drawn by their id range.
class SubWindow {
public:
    SubWindow() = default;
    SubWindow(int x, int y, int w, int h, Window* parent) : x(x), y(y), width(w), height(h), parent(parent) {}
    void Initialize(int nx, int ny, int w, int h, Window* p) {
        x = nx;
        y = ny;
        width = w;
        height = h;
        parent = p;
    }
    // Moves the widget by the subwindow's origin, widens the id range and adds it to the parent window.
    void AddWidget(Widget* w, int newPriority);
    void RemoveWidget(Widget* w) { parent->RemoveWidget(w); }
    void Draw(bool update, int lowId, int highId);
    void SaveBackground();
    void RestoreBackground();  // updates one pixel wider than the subwindow (the original's)

    int x = 0, y = 0, width = 0, height = 0;
    Window* parent = nullptr;
    int lowId = 0xffff;
    int highId = static_cast<int>(0xffff0001u);
    std::unique_ptr<Bitmap16> background;
};

using DialogHandler = int (*)(Message& msg);

class WindowManager {
public:
    explicit WindowManager(Ui& ui);
    ~WindowManager();
    WindowManager(const WindowManager&) = delete;
    WindowManager& operator=(const WindowManager&) = delete;

    // open 0x6021b0: the screen bitmap references the primary surface (here: the caller's buffer), cleared black and
    // blitted; the default pointer is shown.
    int Open(int newPriority, int w, int h, int pitch, uint16_t* pixels);
    void Close();
    int Main(Message& msg);
    int ConvertToHover(Message& msg) { return Main(msg); }
    int BroadcastMessage(int msgId, int codeX, int codeY, int extra);
    void AddWindow(Window* w, int newPriority, bool update);
    void RemoveWindow(Window* w);
    int DoDialog(Window* dialog, DialogHandler handler, int fadeIn);
    int DoDialogDraw(Window* dialog, DialogHandler handler, DialogHandler drawHandler, int fadeIn);
    void DoQuickView(Window* w);
    // A network game's handler inside quick views: checkHandleNet(1, 0), true when its message aborts popups.
    std::function<bool()> quickViewNet;
    void SleepAllWindows(bool sleep);
    void UpdateScreen(int x, int y, int w, int h);
    void UpdateScreen() { UpdateScreen(0, 0, kScreenWidth, kScreenHeight); }
    void FadeScreen(int inOut, int speed, bool expectFadeIn);
    void FadeToBlack(int speed, bool expectFadeIn);
    void FadeFromBlack(int speed);
    void SaveFizzleSourceX(int x, int y, int w, int h);
    void FizzleForwardX(int x, int y, int w, int h, int fadeTime);
    void ReleaseFizzleSource() { fizzleSource.reset(); }

    Ui& ui;
    int status = 0;
    int priority = 0;
    int id = 0;
    int dialogReturn = -1;
    int lastHover = -1;
    std::unique_ptr<Bitmap16> screen;  // m_screenBitmap
    int colorCyclingOn = 0;
    bool waitingForFadeIn = false;
    std::unique_ptr<Bitmap16> fizzleSource;
    Window* headWindow = nullptr;
    Window* tailWindow = nullptr;
    Window* lastActive = nullptr;
    Window* activeWindow = nullptr;

private:
    void BlitToScreen(int x, int y, int w, int h);
};

}  // namespace h3::ui
