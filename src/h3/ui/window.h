#pragma once
// The window manager, windows and the widget base (homm3-decomp winmgr.cpp, window.cpp, widget.cpp; GOG addresses).
//
// widget (0x30 bytes): constructor 0x5fe340, destructor 0x5fe430, initialize 0x5fe480, open, main,
//   sendMessage 0x5fe7c0, dim 0x5fe800, setHelpText 0x5fe840, processHover 0x5fe930, enable 0x5fe940; the hover
//   latch widget::s_lastHoverWidget 0x6aac68.
// heroWindow (0x4c): constructor 0x5fe9f0, open, close, addWidget 0x5fecb0, removeWidget 0x5fed60,
//   broadcastMessage 0x5fede0 / 0x5fee40, widgetSetStatus 0x5feed0, widgetClearStatus 0x5fef60, getWidget 0x5feff0,
//   drawWindow 0x5ff020, saveBackground 0x5ff100, restoreBackground 0x5ff1c0, centerWindow 0x5ff240, findWidget
//   0x5ff3b0, findWidgetPtr 0x5ff3e0, doModal 0x5ff460, setFocus 0x5ff490, heroWindowHandler 0x5ff500,
//   deleteWidgets 0x5ff510, addWidgetsToMessageStream 0x5ff570, sleepAllWidgets 0x5ff5b0, onSleepChange 0x5ff5f0.
// CHeroWindowEx (0x50): constructor 0x5ff640, processHover 0x5ff6e0, processRightSelect 0x5ff790, windowHandler
//   0x5ff820, getRolloverWidget 0x5ff8d0, setHelpText 0x5ff8e0.
// heroWindowManager (0x60): constructor 0x602170, open, close, main (the opens, closes and mains claimed at their
//   definitions), convertToHover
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
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "h3/core/random.h"
#include "h3/res/def.h"
#include "h3/res/loader.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/input.h"
#include "h3/ui/layout.h"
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

// The canvas of a window made for the original's screen. On a larger surface such a window lives in an 800x600 area
// in the middle of it, in its own coordinates (WindowManager::screen; docs/hires-layout.md).
constexpr int kScreenWidth = ScreenLayout::kBaseW, kScreenHeight = ScreenLayout::kBaseH;
constexpr int kAllWidgetsLow = -0xffff, kAllWidgetsHigh = 0xffff;

// heroWindow::type flags.
enum WindowFlag : uint32_t { kWinFixedLayer = 1, kWinSaveBackground = 2, kWinShadowed = 0x10 };
// What HD.SoD draws around a window made for 800x600 on a larger screen (Window::hdLook; its own bits of the window's
// type, HD_SOD 0x0101f4a0 / 0x0101fa50, with their numbers there; re/notes/hd_mod.md "Block C1 part 2").
enum HdLook : uint32_t {
    kHdBorder = 8,        // the 4-pixel gold border outside the rectangle
    kHdShadow = 0x10,     // the shadow to the right and below, of the border too
    kHdFrame = 0x20,      // hd_frame.pcx over the whole screen: the picture behind a menu
    kHdDim = 0x40,        // the whole screen darkened first
    kHdQuietClose = 0x80,    // what lay under the window comes back without being shown
    kHdQuietOpen = 0x100,    // the window is drawn without being shown: its screen shows itself later
    kHdTightFrame = 0x1000,  // (ours) a screen with no room for a border: hd_frame.pcx instead
    kHdNoSave = 0x2000,      // (ours; HD's type without 2) nothing kept: the window's picture stays until the next one
    kHdMenu = kHdFrame | kHdNoSave,                                      // type 0x24
    kHdScreen = kHdBorder | kHdShadow | kHdDim | kHdTightFrame,          // the combat (0x5e)
    kHdTown = kHdScreen | kHdQuietOpen | kHdNoSave,                      // the town (0x15c)
    kHdPopup = kHdBorder | kHdShadow,                                    // the spell book, the thieves' guild (0x1e)
    kHdOverview = kHdPopup | kHdTightFrame | kHdQuietClose,              // the kingdom overview (0x9e, else 0x24)
};

// The part of the surface a window's coordinates belong to (docs/hires-layout.md): the centred 800x600, the whole
// surface, or the combat screen's place (ScreenLayout::battleX, battleY).
enum class Canvas : uint8_t { kCentred, kWhole, kBattle };

class HdPictures;  // h3/ui/hd_pictures.h

class UiHost : public InputHost {
public:
    virtual uint32_t Time() = 0;                       // GameTime::get 0x4f82e0 (timeGetTime)
    virtual void Blit(int left, int top, int right, int bottom) { (void)left, (void)top, (void)right, (void)bottom; }  // robAppBlit 0x5ffe70
    // The canvas the messages' mouse positions belong to changed: its origin and size on the surface.
    // `beyond`: they may lie outside it (the battle's canvas, Window::mouseOutside); false: held at its edge.
    virtual void CanvasChanged(int x, int y, int w, int h, bool beyond) { (void)x, (void)y, (void)w, (void)h, (void)beyond; }
    virtual void MouseMain(Message& msg) { (void)msg; }  // mouseManager::main (the drag loops of buttons and sliders)
    virtual void SetPointer(int frame) { (void)frame; }  // mouseManager::setPointer(frame, DEFAULT_SET)
    virtual void ShowPointer(bool on) { (void)on; }    // mouseManager::showPointer
    virtual void HidePointer() {}
    virtual int TakeWheel() { return 0; }  // the wheel's notches since the last call, positive away from the player
    virtual void QuickViewPointer(bool on) { (void)on; }  // HD_SCX2's HiHook 0x603000 (a system cursor hidden under it)
    virtual bool VideoPlaying() { return false; }      // 0x597990
    virtual void VideoDrawCurrentFrame() {}            // 0x597740
    virtual void SetNoDialogMenus(int on) { (void)on; }  // setNoDialogMenus GOG 0x4f81e0 (h3/ui/menubar.h)
    // The window's menu bar (h3/ui/menubar.h): its globals (g_dfltMenu, g_gameMenu, g_currMenu, g_activeMenu; null: no
    // menu bar, as in the tests), kbChangeMenu GOG 0x4f8180 and CheckMenuItem(g_activeMenu, id, flags).
    virtual MenuBarState* MenuBar() { return nullptr; }
    virtual void KbChangeMenu(uint32_t menu) { (void)menu; }
    virtual void CheckMenuItem(uint32_t id, uint32_t flags) { (void)id, (void)flags; }
    // HD.UI.Ext.TextEditBox: the clipboard's text in the ANSI code page, at most maxChars characters of it (false: no
    // text there), and the text put there (false: not set).
    virtual bool ReadClipboard(std::string& text, int maxChars) { return (void)text, (void)maxChars, false; }
    virtual bool WriteClipboard(const std::string& text) { return (void)text, false; }
    // HD+ (HD_SOD 0x01076000): a web address in a text was clicked. The game's window is minimized and the system opens
    // the address, which starts with http:// or https://.
    virtual void OpenWebAddress(const std::string& address) { (void)address; }
    virtual void ClickSound() {}                       // button::select's click sample (button::s_clickSample)
    // CHeroWindowEx::processRightSelect: normalDialog(text, 4, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0).
    virtual void HelpPopup(const char* text) { (void)text; }
    // A window takes a click for the second of a double one (`byClock`: by the time between them), or not. The answer is what it goes by: a repeat of a
    // recorded game gives its clicks at another pace, and the recording says what the game made of them.
    virtual bool DoubleClick(bool byClock) { return byClock; }
    // The player whose colour the dialogs' frames take (game::getLocalPlayerGamePos GOG 0x4cea20).
    virtual int DialogPlayer() { return 0; }
    // type_normal_dialog_frame::handleClick: the popup describing a message box icon (luck, morale, artifact, ...).
    virtual void ResourceHelp(int resource, int qualifier) { (void)resource, (void)qualifier; }
    // An observer (no behaviour): the next Blit shows pixels the original takes from uninitialized heap memory (a
    // missile's saved-pixels bitmap drawn back without a grab; ours: zeros). The diff stands keep that blit's rectangle
    // and leave its pixels out.
    virtual void UnsetPixels() {}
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
    const HdPictures* hd = nullptr;                 // HD's pictures of a larger screen (null: not in use)
    // HD.UI.Ext.SpellScroll's "def.SpScrArt" (h3/ui/hd_spell_scroll.h HdSpellScrollArt), made at its first use for the
    // screen's depth then
    std::shared_ptr<res::Def> hdSpellScroll;
    bool hdSpellScrollDeep = false;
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
    bool darkTransitions = true;                    // HD Mod's UI.DarkTransitions (WindowManager::FadeScreen)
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
    // Nobody sees the battle now (a replay played ahead): its frames take their time but are not drawn.
    bool skipBattleFrames = false;
    // Nor the map: it is not drawn either, and is owed once a window is to open over it.
    struct {
        bool put = false, owed = false;
    } mapOff;
    // A replay is watched: the battle's animations go at this one of the combat speeds, not at the one it was played with (-1).
    int watchedBattleSpeed = -1;
    // Played fast: whether a battle's frame comes too soon after the last drawn one. It takes its time and is not drawn; the
    // next drawn one is whole.
    std::function<bool()> passBattleFrame;
    bool battleFrameMissed = false;
    bool delaying = false;  // the same call from DelayTil: an animation's or a fade's wait

    // HD's pictures are in use and the screen has room for its borders (817 x 617 and more wherever HD asks again): the
    // town's screens, the overview and the guilds take HD's own pictures, places and looks. Everything else of HD's is
    // the same at every size, 800x600 too: `hd`, HdPictureAnySize.
    bool HdScreens() const;
    // HD's picture on such a screen, when its file is there; else the game's.
    const char* HdPicture(const char* own, const char* hdName) const;
    const char* HdPictureAnySize(const char* own, const char* hdName) const;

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
    // The window asks for the wheel's turns itself: the dialog loop leaves them to it.
    virtual bool OwnWheel() const { return false; }

    // A window the mod version lays out in another way than the original, or fills with rows of its own: whose a point (on the
    // window's canvas) is. kMoved: it becomes the same thing's point in the original's window; kOwn: nothing of the original's.
    // A recording keeps the original's points, so that the original can play it too.
    enum class Whose { kSame, kMoved, kOwn };
    virtual Whose OriginalPlace(int&, int&) const { return Whose::kSame; }
    virtual void PlaceHere(int&, int&) const {}  // back: from the original's point to ours
    // It keeps its own size on a surface of another one; false: it is laid out by the surface's.
    virtual bool StaysAtNewSize() const;
    // What it shows past its own rectangle, in its coordinates.
    struct Part {
        int x, y, width, height;
    };
    virtual std::vector<Part> PartsBeside() const { return {}; }
    // A point recorded on a screen of another size over a window that stands on the whole surface (fullScreen): the same thing's
    // point here. The base's: a window in the screen's middle.
    virtual void PlaceFrom(const ScreenLayout& was, int& x, int& y) const;

    // A window whose height goes by the screen's, while a recording made at another size is watched (RulesLayout): where it stood and
    // how high it was there, on the canvas it had. From `bottomFrom` down its widgets keep to the lower edge, above it to the upper one.
    struct Played {
        int x = 0, y = 0, height = 0, bottomFrom = 0;
    };
    std::optional<Played> played;
    // From a point given to it there to the same widget's point here.
    void PlacePlayed(int& px, int& py) const;

    void CenterWindow(int cx, int cy);
    // Helpers without a body of their own in the reference (DC window.cpp; inlined where the game uses them).
    void EnableAllWidgets(bool enable);
    void HdMoveWidget(Widget* w, bool first);  // a widget to the front or the end of the window's lists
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
    void Awaken();  // however many had put it to sleep: they were left by an exception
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
    // The window is laid out for the whole surface (Layout()); false: for the centred 800x600 canvas. Not the
    // original's; set before the window is opened.
    bool fullScreen = false;
    // On a larger surface the mouse beside the centred canvas has its real place, outside the window; false: it is
    // held at the canvas's edge. Not the original's; set before the window is opened.
    bool mouseOutside = false;
    bool inBattle = false;  // laid out from the combat screen's corner (not with fullScreen)
    Canvas OwnCanvas() const { return fullScreen ? Canvas::kWhole : inBattle ? Canvas::kBattle : Canvas::kCentred; }
    // HdLook bits, with HD's pictures only (Ui::hd); set before the window is opened.
    uint32_t hdLook = 0;
    // The look's shadow reaches this much further to the left and right (SoD_SP's panels beside the battle).
    int shadowLeft = 0, shadowRight = 0;

private:
    friend class WindowManager;
    bool lookOpen_ = false;
    std::unique_ptr<Bitmap16> underLook_;  // the whole surface under hdLook's drawing
    int SaveBackground();
    void DarkenShadow();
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
    // CHeroWindowEx::CHeroWindowEx GOG 0x5ff640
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
    // TSubWindow::TSubWindow GOG 0x5aa340 (the member initializers)
    SubWindow() = default;
    // TSubWindow::TSubWindow GOG 0x5aa3c0
    SubWindow(int x, int y, int w, int h, Window* parent) : x(x), y(y), width(w), height(h), parent(parent) {}
    // TSubWindow::initialize GOG 0x5aa470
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
    // It reaches past the parent's 800x600 canvas (HD's panels beside the combat's field): drawn, saved and restored on
    // the whole surface.
    bool beside = false;

protected:
    // updateScreen of the subwindow's rectangle, w x h large.
    void UpdateScreen(int w, int h);

private:
    class Place;
};

using DialogHandler = int (*)(Message& msg);

class WindowManager {
public:
    explicit WindowManager(Ui& ui);
    ~WindowManager();
    WindowManager(const WindowManager&) = delete;
    WindowManager& operator=(const WindowManager&) = delete;

    // open: the screen bitmap references the primary surface (here: the caller's buffer), cleared black and
    // blitted; the default pointer is shown.
    int Open(int newPriority, int w, int h, int pitch, uint16_t* pixels);
    int Open(int newPriority, Bitmap16& surface);  // the same over a surface of either format
    void Close();
    // The surface has another size while windows are open (not the original's): the canvases in its new middle, the windows laid out for the whole
    // surface where they would stand on it. What is drawn on it is the caller's.
    void Resize(Bitmap16& surface, int wasW, int wasH);
    // The picture of every window over the first, bottom up, without what lies over it. A window does not always draw all of itself (a town's
    // view is its manager's): moved to another surface it is put there as it was.
    using Picture = std::vector<std::unique_ptr<Bitmap16>>;  // the window's and those of its PartsBeside
    std::vector<Picture> Pictures() const;
    void PutPicture(const Window& w, const Picture& picture);
    // An open window over a picture that was drawn anew: what is drawn around it when it opens and what comes back when it closes.
    void OpenAgain(Window& w);
    // `was` was taken out from under the other windows and `now` put there: the same window for whoever remembers it (active, last: the
    // manager's activeWindow and lastActive before that).
    void Replaced(const Window* was, Window* now, Window* active, Window* last);
    int Main(Message& msg);
    // convertToHover GOG 0x602360: codeY becomes the id of the widget under the mouse. With no widget there the
    // message keeps its place, and the original's screens take that y for a widget's id: with HD the whole screen's y.
    int ConvertToHover(Message& msg);
    int BroadcastMessage(int msgId, int codeX, int codeY, int extra);
    // HD Mod's place of the next window opened, on the surface (HD_SOD 0x01013b50): a window of another screen over the
    // adventure map (an army's stack, the split).
    std::optional<std::pair<int, int>> placeNext;
    void AddWindow(Window* w, int newPriority, bool update);
    void RemoveWindow(Window* w);
    // The code that opened the other windows was left by an exception: they are gone, only `live` stay, in their order.
    void KeepOnly(const std::vector<Window*>& live);
    // A window that draws itself before AddWindow (the puzzle map): its look first, once.
    void ShowLookFirst(Window& w);
    // What lies under an open window was drawn anew, over its look: that again, and what comes back when it closes.
    void LookAgain(Window& w);
    bool LookOverAnother() const;  // a window above the first has one
    int DoDialog(Window* dialog, DialogHandler handler, int fadeIn);
    void PostWheel();                      // the wheel's turns into the input queue (HD's message 0x20a)
    void PostWheel(const Window& dialog);  // the same, unless the dialog reads the wheel itself
    bool TakeWheelMessage(Message& msg);
    int DoDialogDraw(Window* dialog, DialogHandler handler, DialogHandler drawHandler, int fadeIn);
    void DoQuickView(Window* w);
    // A network game's handler inside quick views: checkHandleNet(1, 0), true when its message aborts popups.
    std::function<bool()> quickViewNet;
    void SleepAllWindows(bool sleep);
    void UpdateScreen(int x, int y, int w, int h);
    void UpdateScreen() { UpdateScreen(0, 0, canvasW_, canvasH_); }
    // Everything around the canvas too, where HD Mod's patches show its whole surface; without HD the canvas.
    void UpdateSurface();
    std::function<void()> beforeAddWindow;  // the picture below is kept from here on
    // Before any window is drawn (heroWindow::drawWindow's hook of HD.Af; h3/adv/hd_map_repair.h).
    std::function<void(Window&)> beforeDrawWindow;
    int CanvasX() const { return canvasX_; }
    int CanvasY() const { return canvasY_; }
    // The mouse on the whole surface: the host gives it on the topmost window's canvas, whatever canvas is drawn on.
    void MouseOnSurface(int& x, int& y) const;
    // The canvas the mouse is given on, and a position on it on the whole surface.
    void FromInputCanvas(int& x, int& y) const;
    Canvas InputCanvas() const { return inputCanvas_; }
    // The whole surface; the canvas's point (x, y) becomes the surface's. For what HD draws past the canvas's edge.
    Bitmap16& Surface(int& x, int& y) {
        x += canvasX_, y += canvasY_;
        return Whole();
    }

    // --- the canvases (docs/hires-layout.md; at 800x600 both are the whole screen at 0, 0) ---
    // `screen` as the canvas of the window for the scope's life: the whole surface or the centred 800x600.
    class CanvasScope {
    public:
        CanvasScope(WindowManager* wm, bool whole) : CanvasScope(wm, whole ? Canvas::kWhole : Canvas::kCentred) {}
        CanvasScope(WindowManager* wm, Canvas canvas);
        ~CanvasScope();
        CanvasScope(const CanvasScope&) = delete;
        CanvasScope& operator=(const CanvasScope&) = delete;

    private:
        WindowManager* wm_;
        Canvas saved_ = Canvas::kCentred;
    };
    // A screen made for 800x600 that draws before it has a window of its own: the centred canvas for the scope's life,
    // whatever window is on top.
    class CentredScope {
    public:
        explicit CentredScope(WindowManager& wm);
        ~CentredScope();
        CentredScope(const CentredScope&) = delete;
        CentredScope& operator=(const CentredScope&) = delete;

    private:
        WindowManager& wm_;
    };
    // The combat screen, which draws before it has a window: its canvas until a window opens over what lay below.
    class BattleScope {
    public:
        explicit BattleScope(WindowManager& wm);
        ~BattleScope();
        BattleScope(const BattleScope&) = delete;
        BattleScope& operator=(const BattleScope&) = delete;

    private:
        WindowManager& wm_;
        const Window* savedBelow_;
        bool saved_;
    };
    // The combat canvas's height: the combat window's (HD's taller bar reaches below the original's 600 lines).
    void SetBattleHeight(int h);
    // Where the canvas lies on the surface.
    struct Rect {
        int x, y, w, h;
    };
    Rect CanvasRect(Canvas canvas) const;
    Canvas CanvasInUse() const { return canvas_; }  // where `screen` points now
    // The whole surface (null before Open).
    Bitmap16* Full() { return full_.get(); }
    // updateScreen in the surface's coordinates, whatever the canvas is.
    void UpdateFull(int x, int y, int w, int h);
    // HD's picture around the menus over the whole surface (black under it when asked), shown at once: the loading
    // screen, the campaign's texts, the defeat. false: not in use (the original's screen, no pictures).
    bool HdFrame(bool black);
    // The update of a window drawn again, with what HD draws around it; false: nothing is around it.
    bool UpdateLook(const Window& w);
    // oldmain's start (GOG 0x4ee7a0): the screen black, with HD's pictures inside their frame (HiHook 0x4eee1d).
    void ClearAtStart();
    // HD's shadow of a rectangle of the surface (HD_SOD 0x01005880); left, right: SoD_SP's HiHook on its Darken calls
    // (0x44e2c0 -> SoD_SP 0x100167b0) with the battle's side panels.
    void HdShadow(int x, int y, int width, int height, int left = 0, int right = 0);
    // Its four strips, {x, y, width, height}.
    static std::array<std::array<int, 4>, 4> HdShadowParts(int x, int y, int width, int height, int left, int right);
    // On a screen with HD's pictures and room for its borders HD.SoD skips the fades (HD_SOD 0x0103b8f0) but for the
    // two of advManager::open: `always`.
    void FadeScreen(int inOut, int speed, bool expectFadeIn, bool always = false);
    void FadeToBlack(int speed, bool expectFadeIn);
    void FadeFromBlack(int speed);
    void FadeDeep(const Bitmap16& source, bool out);  // both on a 32-bit surface
    void SaveFizzleSourceX(int x, int y, int w, int h);
    void FizzleForwardX(int x, int y, int w, int h, int fadeTime);
    void ReleaseFizzleSource() { fizzleSource.reset(); }

    Ui& ui;
    int status = 0;
    int priority = 0;
    int id = 0;
    int dialogReturn = -1;
    int lastHover = -1;
    std::unique_ptr<Bitmap16> screen;  // m_screenBitmap: the canvas in use
    int colorCyclingOn = 0;
    bool waitingForFadeIn = false;
    std::unique_ptr<Bitmap16> fizzleSource;
    Window* headWindow = nullptr;
    Window* tailWindow = nullptr;
    Window* lastActive = nullptr;
    Window* activeWindow = nullptr;

private:
    void BlitToScreen(int x, int y, int w, int h);
    void BlitWhole();
    void SelectCanvas(Canvas canvas);  // points `screen` at the canvas
    void SelectTopCanvas();         // the topmost window's canvas, for the drawing and the mouse
    Canvas TopCanvas() const;
    // The picture around a centred full-size window until it closes.
    void PaintSurround(const Window* owner);
    void RestoreSurround(const Window* owner);
    // The same with HD's pictures: each window its own look (HdLook).
    void OpenLook(Window& w);
    void ShowLook(const Window& w, bool all);
    void CloseLook(Window& w);
    Bitmap16& Whole() { return full_ ? *full_ : *screen; }

    std::unique_ptr<Bitmap16> full_;
    Canvas canvas_ = Canvas::kCentred;       // the canvas in use
    Canvas inputCanvas_ = Canvas::kCentred;  // the mouse messages' canvas
    bool inputBeyond_ = false;               // they may lie outside it
    int battleH_ = kScreenHeight;
    int canvasX_ = 0, canvasY_ = 0, canvasW_ = kScreenWidth, canvasH_ = kScreenHeight;
    int canvasDepth_ = 0;  // open CanvasScopes
    int centred_ = 0;      // open CentredScopes
    bool battle_ = false;  // a BattleScope is open; the topmost window below it
    const Window* belowBattle_ = nullptr;
    // The surface under the surround, and the window it was painted for.
    std::unique_ptr<Bitmap16> underSurround_;
    const Window* surroundOwner_ = nullptr;
    Rect surroundRect_{};  // the canvas inside it
    bool lookDrawn_ = false;     // OpenLook drew something
    bool surroundKept_ = false;  // its window closed with nothing below: left for the next one
};

}  // namespace h3::ui
