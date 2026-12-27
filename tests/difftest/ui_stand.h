#pragma once
// The UI stand (GOG; on the HD stand the ENG HD image, with HD undone: hd::OriginalWith or an option run before the
// Session): the image's window system runs against stand-in globals - a heroWindowManager whose screen
// bitmap is a memory buffer, a real inputManager the test fills, a mouse manager whose main does nothing - with the
// outside world trapped: robAppBlit records rectangles, timeGetTime is a test clock, the sound poll, the Windows
// message pump, video, the dialog menus and the mouse pointer calls do nothing, normalDialog records its text. The
// port's Ui gets the same through UiStandHost. Both sides load resources from the same LODs (the image through its own
// resource manager).
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/res/loader.h"
#include "h3/res/lodset.h"
#include "h3/res/overlay.h"
#include "h3/ui/hd_pictures.h"
#include "h3/ui/input.h"
#include "h3/ui/window.h"

namespace uistand {

// An address written for the GOG image; converts to the loaded build's (ENG HD on the HD stand).
uint32_t ImageAddress(uint32_t gog);
// The same of an ENG address.
uint32_t EngAddress(uint32_t eng);
struct GogAddr {
    uint32_t gog;
    constexpr GogAddr(uint32_t address) : gog(address) {}
    operator uint32_t() const { return ImageAddress(gog); }
};

// A function as the game reaches it: in the whole-picture runs the target of the call at `call` (ENG), for the hooks HD
// puts on a call and not on the function.
uint32_t CalledAt(uint32_t call, uint32_t function);

namespace g {  // GOG addresses
constexpr GogAddr kWindowManager = 0x699280, kInputManager = 0x6994e0, kMouseManager = 0x699260, kAdvManager = 0x699268;
constexpr GogAddr kTimers = 0x698998, kSystemPalette = 0x6aacb0, kPlayerPalette = 0x6aaca8, kPlayerPalette24 = 0x6aacac;
constexpr GogAddr kLastHover = 0x6aac68, kClickSample = 0x694da4, kButtonLeftRight = 0x694da8;
constexpr GogAddr kSliderLeftRight = 0x69fdd4, kTextEntryEscaped = 0x697780;
constexpr GogAddr kInDialog = 0x6989cc, kSendMouseMove = 0x698a1c, kDialogNest = 0x6aad20, kCompleteDraw = 0x6989c0;
constexpr GogAddr kRedMask = 0x694d68, kGreenMask = 0x694d60, kBlueMask = 0x694d64;
constexpr GogAddr kPollSound = 0x4ed490, kProcessMessage = 0x4f7fb0, kTimeGetTimeImport = 0x63a354, kRobAppBlit = 0x5ffe70;
constexpr GogAddr kVideoPlaying = 0x597990, kVideoDrawFrame = 0x597740, kNoDialogMenus = 0x4f81e0;
constexpr GogAddr kSetPointer = 0x50cca0, kHidePointer = 0x50d540, kShowPointer = 0x50d5b0, kNormalDialog = 0x4f6570;
constexpr GogAddr kMouseCoords = 0x50d500;
constexpr GogAddr kInputCtor = 0x4ec460, kInputOpen = 0x4ec4d0;
constexpr GogAddr kWmCtor = 0x602170;
}  // namespace g

// The DEF decoders' format-1 raw-segment byte (written by a C++ initializer the stand does not run; three decoders
// latch it on their first call - the latches are reset) and the image's pixel format (565). As diff_def.cpp does.
void PrepareImageDecoders();

// The surface of a run at HD's sizes (H3_HD_OPTIONS=hires=1, hd_main.cpp; set before the first Session): the image
// draws with HD.SoD's combat hooks on a surface this large, ours on the combat canvas of one alike; every screen, blit
// and mouse position the tests compare or post is then the surface's. `hd`: so too at 800x600; without it that is the original's.
struct Surface {
    int w = 800, h = 600, battleX = 0, battleY = 0;
    bool hd = false;
    // The whole-picture tests (hd_picture.h): the game's own palettes, the combat canvas only for the battle's, 32-bit
    // pixels when deep (HD.True32: refScreen and myScreen then hold two words a pixel).
    bool picture = false, deep = false, battle = false;
    bool Large() const { return hd || w != 800 || h != 600; }
    int Pitch() const { return w * (deep ? 4 : 2); }
    size_t Words() const { return size_t(w) * size_t(h) * (deep ? 2 : 1); }
};
inline Surface g_surface;
// Where ours' 800x600 canvas stands on the surface of a whole-picture run: HD.SoD's windows have the surface's
// coordinates, ours the canvas's.
inline int CanvasX() { return g_surface.picture ? (g_surface.w - 800) / 2 : 0; }
inline int CanvasY() { return g_surface.picture ? (g_surface.h - 600) / 2 : 0; }
// The whole-picture tests: called at each blit of either side with its rectangle.
inline void (*g_onBlit)(bool image, int l, int t, int r, int b) = nullptr;
// The stand copy's _HD3_Data\Common (a large surface with Options::Hd::commonFiles): HD's pictures for ours.
inline std::string hdFolder;
// An option run with TextEditBox: the image asks Windows for the keyboard layout's characters, so ours does too.
inline bool g_layoutKeys = false;

// How many pixels of two screens differ (of 32 bits the colour's 24 count: nothing shows the top byte), and where.
struct Differing {
    int count = 0, l = 0, t = 0, r = -1, b = -1;
};
Differing DifferentPixels(const std::vector<uint16_t>& a, const std::vector<uint16_t>& b);

// The image's TCombatWindow(placement) constructed at `window`. On a large surface it stands at the battle's place, as
// HD.SoD's constructor hook (0x010218b0) leaves it; what the constructor drew before that, at the 800x600 place, is
// taken back (in the game the battle's first frame covers it).
void MakeImageBattleWindow(std::vector<uint16_t>& screen, uint8_t* window, uint32_t placement);

// A stand-in Bitmap16Bit over a buffer.
struct RefBitmap {
    alignas(4) uint8_t raw[0x40] = {};
    void Set(int w, int h, int pitch, void* map) {
        std::memcpy(raw + 0x24, &w, 4);
        std::memcpy(raw + 0x28, &h, 4);
        std::memcpy(raw + 0x2c, &pitch, 4);
        std::memcpy(raw + 0x30, &map, 4);
    }
};

// The image's message record.
struct RefMessage {
    int32_t id = 0, codeX = 0, codeY = 0, qualifier = 0, mouseX = 0, mouseY = 0, extra = 0;
    uint32_t window = 0;
};
static_assert(sizeof(RefMessage) == 32, "message");

RefMessage ToRef(const h3::ui::Message& m, uint32_t window);

template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(static_cast<uintptr_t>(a));
}

// Bytes over the entry of an image function, restored on destruction.
class BytePatch {
public:
    BytePatch(uint32_t at, std::vector<uint8_t> bytes);
    ~BytePatch();
    BytePatch(const BytePatch&) = delete;
    BytePatch& operator=(const BytePatch&) = delete;

private:
    uint8_t* p_;
    std::vector<uint8_t> saved_;
};
std::vector<uint8_t> Jump(uint32_t from, const void* to);

// The test clock: every read advances it by 7 ms (both sides start from the same value). It stands in for the
// timeGetTime import (stdcall, no arguments).
extern uint32_t g_clock;
extern std::vector<uint32_t>* g_clockCallers;
extern uint32_t g_clockReads, g_clockReadLimit;  // set: each clock read appends its return address
uint32_t __stdcall ClockTime();

struct Blit {
    int l, t, r, b;
    uint32_t sum = 0;  // the screen's pixels in the rectangle at the blit (Stand::sumBlits), else 0
    bool operator==(const Blit& o) const { return l == o.l && t == o.t && r == o.r && b == o.b && sum == o.sum; }
};
// A checksum (FNV-1a) of the screen's pixels in [l, r) x [t, b), clipped.
uint32_t ScreenSum(const std::vector<uint16_t>& screen, int l, int t, int r, int b);

// The qualifier keys held (getCurrQuals' bits: Shift 1, Ctrl 4, Alt 0x20) for the port's CurrentQualifiers; a test that
// sets them hooks the image's GetKeyState to answer the same (UI round 9: the save name's keys). 0 - nothing held.
inline int g_qualifiers = 0;
// The virtual key held (SoD_SP's upgrade click: A).
inline int g_heldKey = 0;

class UiStandHost : public h3::ui::UiHost {
public:
    uint32_t Time() override { return ClockTime(); }
    int CurrentQualifiers() override { return g_qualifiers; }
    bool VirtualKeyHeld(int key) override { return key == g_heldKey; }
    void UnsetPixels() override { unsetNext = true; }
    void Blit(int l, int t, int r, int b) override {
        if (unsetNext) unsetBlits.push_back(blits.size());
        unsetNext = false;
        if (g_onBlit) g_onBlit(false, l, t, r, b);
        blits.push_back({l, t, r, b, sumScreen ? ScreenSum(*sumScreen, l, t, r, b) : 0});
        if (shots && sumScreen) shots->push_back(*sumScreen);
    }
    void CanvasChanged(int x, int y, int, int, bool) override { inputX = x, inputY = y; }
    // A mouse message of a script (its places are the centred 800x600's, as ToRef gives them to the image) on the
    // topmost window's canvas, as the application's window gives it.
    h3::ui::Message OnCanvas(h3::ui::Message m) const {
        if (!g_surface.picture || !g_surface.Large()) return m;
        const int dx = (g_surface.w - h3::ui::kScreenWidth) / 2 - inputX, dy = (g_surface.h - h3::ui::kScreenHeight) / 2 - inputY;
        m.mouseX += dx, m.mouseY += dy;
        if (m.id == h3::ui::kMsgMouseMove || (m.id >= h3::ui::kMsgLeftDown && m.id <= h3::ui::kMsgRightUp))
            m.codeX += dx, m.codeY += dy;
        return m;
    }
    int inputX = 0, inputY = 0;
    // The image's mouseCoords gives the centred 800x600's corner.
    void MouseCoords(int& x, int& y) override {
        const h3::ui::Message at = OnCanvas({});
        x = at.mouseX, y = at.mouseY;
    }
    // HD's own code asks Windows for the current keyboard layout's character: ours the same way.
    int LayoutCharacter(int virtualKey, bool shift) override;
    void SetPointer(int frame) override { pointers.push_back(frame); }
    void ClickSound() override { ++clickSounds; }  // button::select's click (Ui::clickSample set by the test)
    // videoPlaying 0x597990 / videoDrawCurrentFrame 0x597740: no video unless a test sets it (the image's then
    // patched alike; uitest8: heroWindow::open's video arm).
    bool VideoPlaying() override { return videoPlaying; }
    void VideoDrawCurrentFrame() override { ++videoFrames; }
    bool videoPlaying = false;
    int videoFrames = 0;
    // pollSound GOG 0x4ed490: recorded as "poll" into effects when a test sets it (TH-F4: the town screen's polls).
    void PollSound() override {
        if (effects) effects->push_back("poll");
    }
    std::vector<std::string>* effects = nullptr;
    // kbChangeMenu GOG 0x4f8180: recorded as "menu <blits so far>" into effects when a test sets it (TH-T6: the
    // recruit window changes the menu after it is added and drawn).
    void KbChangeMenu(uint32_t) override {
        if (effects) effects->push_back("menu " + std::to_string(blits.size()));
    }
    int clickSounds = 0;
    void HelpPopup(const char* text) override {
        help.push_back(text ? text : "");
        if (onHelp) onHelp(help.back().c_str());
    }
    void (*onHelp)(const char*) = nullptr;  // the screens' stand: the popup is the image's normalDialog(text, 4)
    void ProcessWindowsMessage() override {
        if (pump) pump();
    }
    void (*pump)() = nullptr;  // a test's input feeder (the port's process1WindowsMessage)
    const std::vector<uint16_t>* sumScreen = nullptr;  // set: the blits carry the screen's checksum
    std::vector<std::vector<uint16_t>>* shots = nullptr;  // set: a copy of the screen at each blit (debugging)
    std::vector<uistand::Blit> blits;
    // UnsetPixels: the indexes in blits whose pixels came from the original's uninitialized memory.
    std::vector<size_t> unsetBlits;
    bool unsetNext = false;
    std::vector<int> pointers;
    std::vector<std::string> help;
};

// One stand per process: the image's resource manager keeps the original's leaked references between tests, so the
// port's cache must live as long. The traps are armed only while a test uses the stand (Session).
class Stand {
public:
    Stand();
    ~Stand();
    bool Ok() const { return ok_; }
    // The traps and the image's global pointers; trapNormalDialog: normalDialog only records its text.
    void Arm(bool trapNormalDialog = true);
    void Disarm();  // restores the image's code and data
    // A test's own patch or global, undone by Disarm.
    void Patch(uint32_t at, std::vector<uint8_t> bytes);
    void SetGlobal(uint32_t at, uint32_t value);

    // Clears the screens to the same random content and resets the globals of both sides.
    void Reset(uint32_t seed);

    // The image side.
    std::vector<uint16_t> refScreen;
    RefBitmap refScreenBitmap;
    alignas(4) uint8_t refWm[0x80] = {};
    alignas(4) uint8_t refInput[0x980] = {};
    alignas(4) uint8_t refMouse[0x80] = {};
    uint32_t refMouseVtable[8] = {};
    alignas(4) uint8_t refSystemPalette[0x220] = {};
    alignas(4) uint8_t refPlayerPalette[0x220] = {};
    alignas(4) uint8_t refPlayerPalette24[0x320] = {};
    uint32_t refSystemWide[256] = {}, refPlayerWide[256] = {};  // HD.True32's tables of the two 16-bit palettes
    std::vector<Blit> refBlits;
    // A hang guard: with a limit set, a blit of the image past refBlits' that size raises kRefBlitLimitCode (a caller
    // running the image under throwcatch::CallGuarded gets it as a fault). For calls that may loop for ever in the
    // original (doBolt with arguments the game never passes): the stand's records would run the process out of memory.
    size_t refBlitLimit = 0;
    static constexpr uint32_t kRefBlitLimitCode = 0xE0000B17;
    // The blits carry a checksum of what they show (both sides; the windows that close before the end restore the
    // screen, so the final screens do not show them).
    void SumBlits(bool on) {
        sumBlits_ = on;
        host.sumScreen = on ? &myScreen : nullptr;
    }
    bool sumBlits_ = false;
    // With H3_BLIT_SHOTS: the screens at each blit, to find where a checksum differs.
    std::vector<std::vector<uint16_t>> refShots, myShots;
    std::vector<int> refPointers;
    std::vector<std::string> refHelp;
    std::vector<size_t> refHelpBlits;  // refBlits' size at each refHelp entry (the box's moment among the redraws)
    // The image's error boxes (USER32 MessageBoxA, hooked for the whole process: no test shows a real dialog).
    std::vector<std::string> refErrors;
    void (*refPump)() = nullptr;  // a test's input feeder, called by the image's process1WindowsMessage
    void PostRef(const h3::ui::Message& m);
    int RefInputHead() const;
    int RefInputTail() const;

    // The port.
    h3::res::LodSet lods;
    h3::res::ResourceCache cache;
    h3::res::ResourceContext ctx;
    h3::res::FileOverlay hdFiles;                       // hdFolder
    std::unique_ptr<h3::ui::HdPictures> hdPictures;
    UiStandHost host;
    h3::ui::Ui ui;
    std::unique_ptr<h3::ui::InputManager> input;
    std::unique_ptr<h3::ui::WindowManager> wm;
    std::vector<uint16_t> myScreen;
    std::unique_ptr<h3::ui::WindowManager::BattleScope> battle;  // g_surface: ours draws the combat screen
    h3::res::Palette16 systemPalette{}, playerPalette{};
    h3::res::Palette888 playerPalette24{};

    // The image's resource manager loaders (fastcall, ECX = name).
    static void* RefGetFont(const char* name);

private:
    void SetPalettes(uint32_t seed);
    bool ok_ = false;
    std::vector<std::unique_ptr<BytePatch>> patches_;
};

Stand* Current();  // the stand the image's trapped calls report to
Stand* Built();    // the process's stand, or null before the first Session

// The shared stand, armed for the session's lifetime.
class Session {
public:
    explicit Session(bool trapNormalDialog = true);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    Stand& st;
    // Called by each session when set: what a run prepares on the armed stand (the whole pictures' HD art).
    static inline std::function<std::shared_ptr<void>(h3::res::ResourceContext&)> made;

private:
    std::shared_ptr<void> extra_;
};

// The reference counts the image's cached resources held when the latest Session began (an earlier test's fonts and
// pictures stay in the image's cache with its references; a fresh process starts with none): a test that compares a
// resource's count with ours compares what was added since (BaseRefs: 0 for one the cache did not hold then).
int32_t BaseRefs(uint32_t item);
// The same for the stand's own cache (it lives as long as the process, like the image's).
int32_t OurBaseRefs(const void* item);

}  // namespace uistand
