#pragma once
// The UI stand (GOG only): the image's window system runs against stand-in globals - a heroWindowManager whose screen
// bitmap is a memory buffer, a real inputManager the test fills, a mouse manager whose main does nothing - with the
// outside world trapped: robAppBlit records rectangles, timeGetTime is a test clock, the sound poll, the Windows
// message pump, video, the dialog menus and the mouse pointer calls do nothing, normalDialog records its text. The
// port's Ui gets the same through UiStandHost. Both sides load resources from the same LODs (the image through its own
// resource manager).
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/res/loader.h"
#include "h3/res/lodset.h"
#include "h3/ui/input.h"
#include "h3/ui/window.h"

namespace uistand {

namespace g {  // GOG addresses
constexpr uint32_t kWindowManager = 0x699280, kInputManager = 0x6994e0, kMouseManager = 0x699260, kAdvManager = 0x699268;
constexpr uint32_t kTimers = 0x698998, kSystemPalette = 0x6aacb0, kPlayerPalette = 0x6aaca8, kPlayerPalette24 = 0x6aacac;
constexpr uint32_t kLastHover = 0x6aac68, kClickSample = 0x694da4, kButtonLeftRight = 0x694da8;
constexpr uint32_t kSliderLeftRight = 0x69fdd4, kTextEntryEscaped = 0x697780;
constexpr uint32_t kInDialog = 0x6989cc, kSendMouseMove = 0x698a1c, kDialogNest = 0x6aad20, kCompleteDraw = 0x6989c0;
constexpr uint32_t kRedMask = 0x694d68, kGreenMask = 0x694d60, kBlueMask = 0x694d64;
constexpr uint32_t kPollSound = 0x4ed490, kProcessMessage = 0x4f7fb0, kTimeGetTimeImport = 0x63a354, kRobAppBlit = 0x5ffe70;
constexpr uint32_t kVideoPlaying = 0x597990, kVideoDrawFrame = 0x597740, kNoDialogMenus = 0x4f81e0;
constexpr uint32_t kSetPointer = 0x50cca0, kHidePointer = 0x50d540, kShowPointer = 0x50d5b0, kNormalDialog = 0x4f6570;
constexpr uint32_t kMouseCoords = 0x50d500;
constexpr uint32_t kInputCtor = 0x4ec460, kInputOpen = 0x4ec4d0, kReturnZero4 = 0x4ec560;
constexpr uint32_t kWmCtor = 0x602170;
}  // namespace g

// The DEF decoders' format-1 raw-segment byte (written by a C++ initializer the stand does not run; three decoders
// latch it on their first call - the latches are reset) and the image's pixel format (565). As diff_def.cpp does.
void PrepareImageDecoders();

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
// A checksum (FNV-1a) of a 800 x 600 screen's pixels in [l, r) x [t, b), clipped.
uint32_t ScreenSum(const std::vector<uint16_t>& screen, int l, int t, int r, int b);

// The qualifier keys held (getCurrQuals' bits: Shift 1, Ctrl 4, Alt 0x20) for the port's CurrentQualifiers; a test that
// sets them hooks the image's GetKeyState to answer the same (UI round 9: the save name's keys). 0 - nothing held.
inline int g_qualifiers = 0;

class UiStandHost : public h3::ui::UiHost {
public:
    uint32_t Time() override { return ClockTime(); }
    int CurrentQualifiers() override { return g_qualifiers; }
    void Blit(int l, int t, int r, int b) override {
        blits.push_back({l, t, r, b, sumScreen ? ScreenSum(*sumScreen, l, t, r, b) : 0});
        if (shots && sumScreen) shots->push_back(*sumScreen);
    }
    void SetPointer(int frame) override { pointers.push_back(frame); }
    void ClickSound() override { ++clickSounds; }  // button::select's click (Ui::clickSample set by the test)
    // videoPlaying 0x597990 / videoDrawCurrentFrame 0x597740: no video unless a test sets it (the image's then
    // patched alike; uitest8: heroWindow::open's video arm).
    bool VideoPlaying() override { return videoPlaying; }
    void VideoDrawCurrentFrame() override { ++videoFrames; }
    bool videoPlaying = false;
    int videoFrames = 0;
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
    UiStandHost host;
    h3::ui::Ui ui;
    std::unique_ptr<h3::ui::InputManager> input;
    std::unique_ptr<h3::ui::WindowManager> wm;
    std::vector<uint16_t> myScreen;
    h3::res::Palette16 systemPalette{}, playerPalette{};
    h3::res::Palette888 playerPalette24{};

    // The image's resource manager loaders (fastcall, ECX = name).
    static void* RefGetFont(const char* name);

private:
    bool ok_ = false;
    std::vector<std::unique_ptr<BytePatch>> patches_;
};

Stand* Current();  // the stand the image's trapped calls report to

// The shared stand, armed for the session's lifetime.
class Session {
public:
    explicit Session(bool trapNormalDialog = true);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    Stand& st;
};

}  // namespace uistand
