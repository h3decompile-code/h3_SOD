#include <intrin.h>
#include <cstdio>
#include <cstdlib>
#include "difftest/ui_stand.h"
#include "difftest/coverage.h"

#include <windows.h>

#include <random>

#include "test.h"

namespace uistand {

namespace {
Stand* g_current = nullptr;

void __fastcall RecBlit(const int32_t* rect) {
    if (g_current && g_current->refBlitLimit && g_current->refBlits.size() >= g_current->refBlitLimit)
        RaiseException(Stand::kRefBlitLimitCode, 0, 0, nullptr);
    if (g_current)
        g_current->refBlits.push_back({rect[0], rect[1], rect[2], rect[3],
                                       g_current->sumBlits_ ? ScreenSum(g_current->refScreen, rect[0], rect[1], rect[2], rect[3]) : 0});
    if (g_current && g_current->host.shots) g_current->refShots.push_back(g_current->refScreen);
}
void __fastcall RecSetPointer(void*, int, int frame, int set) {
    if (g_current) g_current->refPointers.push_back(frame | (set << 16));  // the default set is 0
}
int RecPump() {
    if (g_current && g_current->refPump) g_current->refPump();
    return 0;
}
int __stdcall RecMessageBox(void*, const char* text, const char*, unsigned) {
    if (g_current) g_current->refErrors.push_back(text ? text : "");
    return 1;  // IDOK
}
void __fastcall RecHelp(const char* text, int, int, int, int, int, int, int, int, int, int, int) {
    if (g_current) g_current->refHelp.push_back(text ? text : "");
}
}  // namespace

uint32_t g_clock = 0;
std::vector<uint32_t>* g_clockCallers = nullptr;  // debugging: the callers of each clock read
uint32_t g_clockReads = 0, g_clockReadLimit = 0;  // debugging: a limit of reads, then the caller and exit
uint32_t __stdcall ClockTime() {
    if (g_clockCallers) g_clockCallers->push_back(uint32_t(uintptr_t(_ReturnAddress())));
    if (g_clockReadLimit && ++g_clockReads > g_clockReadLimit) {
        std::fprintf(stderr, "[clock] read limit: caller %p, clock %u\n", _ReturnAddress(), g_clock);
        std::fflush(stderr);
        std::exit(3);
    }
    return g_clock += 7;
}

Stand* Current() { return g_current; }

RefMessage ToRef(const h3::ui::Message& m, uint32_t window) {
    RefMessage r;
    r.id = m.id;
    r.codeX = m.codeX;
    r.codeY = m.codeY;
    r.qualifier = m.qualifier;
    r.mouseX = m.mouseX;
    r.mouseY = m.mouseY;
    r.extra = m.text ? static_cast<int32_t>(reinterpret_cast<uintptr_t>(m.text)) : m.extra;
    r.window = window;
    return r;
}

BytePatch::BytePatch(uint32_t at, std::vector<uint8_t> bytes) : p_(reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(at))) {
    saved_.assign(p_, p_ + bytes.size());
    std::memcpy(p_, bytes.data(), bytes.size());
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    // The exe's own bytes written back (a stand's Restore over its recorder jump): the block starts there count again.
    cov::Rearm(at, bytes.size());
}

BytePatch::~BytePatch() {
    std::memcpy(p_, saved_.data(), saved_.size());
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
}

std::vector<uint8_t> Jump(uint32_t from, const void* to) {
    const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(to) - (from + 5));
    std::vector<uint8_t> b(5);
    b[0] = 0xE9;
    std::memcpy(b.data() + 1, &rel, 4);
    return b;
}

void PrepareImageDecoders() {
    constexpr ref::Addr kRawCode = {0x6968f6, 0x695916};
    constexpr ref::Addr kLatches[] = {{0x696907, 0x695927}, {0x696904, 0x695924}, {0x6968f7, 0x695917}};
    *reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(uint32_t(kRawCode))) = h3::res::kDefRawCode1;
    for (const ref::Addr& l : kLatches) *reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(uint32_t(l))) &= 0xFE;
    const h3::res::PixelFormat fmt = h3::res::PixelFormat::Rgb565();
    ref::CallFast<void>(ref::GogOf(0x55a8f0), fmt.rMask, fmt.gMask, fmt.bMask);
}

void* Stand::RefGetFont(const char* name) { return ref::CallFast<void*>(ref::GogOf(0x55bd10), name); }

Stand::Stand() : refScreen(800 * 600), myScreen(800 * 600) {
    if (ref::CurrentBuild() != ref::Build::Gog) return;
    const std::string dataDir = test::OriginalDir() + "/Data";
    lods.Open(dataDir);
    if (!lods.Lod(0).IsOpen()) return;
    ref::InitRefLods(dataDir);
    ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&RecMessageBox));
    ref::InitRefResourceManager();
    ref::SetRefMode(3);
    ctx.cache = &cache;
    ctx.lods = &lods;
    ctx.mode = 3;
    const h3::res::PixelFormat fmt = h3::res::PixelFormat::Rgb565();

    // The port.
    ui.host = &host;
    ui.res = &ctx;
    ui.blend = h3::res::BlendMasks::FromFormat(fmt);
    ui.systemPalette = &systemPalette;
    ui.playerPalette = &playerPalette;
    ui.playerPalette24 = &playerPalette24;
    input = std::make_unique<h3::ui::InputManager>(host);
    input->Open(1);
    ui.input = input.get();
    wm = std::make_unique<h3::ui::WindowManager>(ui);
    wm->screen = std::make_unique<h3::ui::Bitmap16>(0, 0);
    wm->screen->Reference(800, 600, 1600, myScreen.data());
    wm->status = 1;
    ui.wm = wm.get();
    ok_ = true;
}

void Stand::Arm(bool trapNormalDialog) {
    g_current = this;
    PrepareImageDecoders();
    const h3::res::PixelFormat fmt = h3::res::PixelFormat::Rgb565();
    At<uint32_t>(g::kRedMask) = fmt.rMask;
    At<uint32_t>(g::kGreenMask) = fmt.gMask;
    At<uint32_t>(g::kBlueMask) = fmt.bMask;
    h3::ui::Bitmap16::masks = {fmt.rMask, fmt.gMask, fmt.bMask};
    patches_.push_back(std::make_unique<BytePatch>(g::kPollSound, std::vector<uint8_t>{0xC3}));
    patches_.push_back(std::make_unique<BytePatch>(g::kProcessMessage, Jump(g::kProcessMessage, reinterpret_cast<const void*>(&RecPump))));
    // GameTime::get jumps through the timeGetTime import, and delayTil calls the import itself: the slot is replaced.
    {
        const uint32_t clock = uint32_t(uintptr_t(&ClockTime));
        std::vector<uint8_t> slot(4);
        std::memcpy(slot.data(), &clock, 4);
        patches_.push_back(std::make_unique<BytePatch>(g::kTimeGetTimeImport, slot));
    }
    patches_.push_back(std::make_unique<BytePatch>(g::kRobAppBlit, Jump(g::kRobAppBlit, reinterpret_cast<const void*>(&RecBlit))));
    patches_.push_back(std::make_unique<BytePatch>(g::kVideoPlaying, std::vector<uint8_t>{0x33, 0xC0, 0xC3}));
    patches_.push_back(std::make_unique<BytePatch>(g::kVideoDrawFrame, std::vector<uint8_t>{0xC3}));
    patches_.push_back(std::make_unique<BytePatch>(g::kNoDialogMenus, std::vector<uint8_t>{0xC3}));
    patches_.push_back(std::make_unique<BytePatch>(g::kSetPointer, Jump(g::kSetPointer, reinterpret_cast<const void*>(&RecSetPointer))));
    patches_.push_back(std::make_unique<BytePatch>(g::kHidePointer, std::vector<uint8_t>{0xC3}));
    // mouseManager::mouseCoords (GetCursorPos, read by inputManager::forceMouseMove): (0, 0) as the port's host gives.
    patches_.push_back(std::make_unique<BytePatch>(
        g::kMouseCoords, std::vector<uint8_t>{0x8B, 0x44, 0x24, 0x04, 0xC7, 0x00, 0, 0, 0, 0, 0x8B, 0x44, 0x24, 0x08,
                                              0xC7, 0x00, 0, 0, 0, 0, 0xC2, 0x08, 0x00}));
    patches_.push_back(std::make_unique<BytePatch>(g::kShowPointer, std::vector<uint8_t>{0xC2, 0x04, 0x00}));
    if (trapNormalDialog)
        patches_.push_back(std::make_unique<BytePatch>(g::kNormalDialog, Jump(g::kNormalDialog, reinterpret_cast<const void*>(&RecHelp))));

    // No adventure manager while the stand runs (the keyboard handler reads its chat line; earlier tests leave one).
    patches_.push_back(std::make_unique<BytePatch>(g::kAdvManager, std::vector<uint8_t>(4, 0)));

    // The image's managers.
    ref::CallThis<void*>(g::kInputCtor, static_cast<void*>(refInput));
    ref::CallThis<int>(g::kInputOpen, static_cast<void*>(refInput), 1);
    SetGlobal(g::kInputManager, uint32_t(uintptr_t(refInput)));
    for (uint32_t& v : refMouseVtable) v = g::kReturnZero4;
    const uint32_t vt = uint32_t(uintptr_t(refMouseVtable));
    std::memcpy(refMouse, &vt, 4);
    SetGlobal(g::kMouseManager, uint32_t(uintptr_t(refMouse)));
    ref::CallThis<void*>(g::kWmCtor, static_cast<void*>(refWm));
    refScreenBitmap.Set(800, 600, 1600, refScreen.data());
    const uint32_t sb = uint32_t(uintptr_t(refScreenBitmap.raw));
    std::memcpy(refWm + 0x40, &sb, 4);
    const int one = 1;
    std::memcpy(refWm + 0x34, &one, 4);
    SetGlobal(g::kWindowManager, uint32_t(uintptr_t(refWm)));
    SetGlobal(g::kSystemPalette, uint32_t(uintptr_t(refSystemPalette)));
    SetGlobal(g::kPlayerPalette, uint32_t(uintptr_t(refPlayerPalette)));
    SetGlobal(g::kPlayerPalette24, uint32_t(uintptr_t(refPlayerPalette24)));
    SetGlobal(g::kClickSample, 0);
    SetGlobal(g::kCompleteDraw, 1);
    SetGlobal(g::kLastHover, 0);
}

void Stand::Patch(uint32_t at, std::vector<uint8_t> bytes) {
    patches_.push_back(std::make_unique<BytePatch>(at, std::move(bytes)));
}

void Stand::SetGlobal(uint32_t at, uint32_t value) {
    std::vector<uint8_t> b(4);
    std::memcpy(b.data(), &value, 4);
    patches_.push_back(std::make_unique<BytePatch>(at, b));
}

void Stand::Disarm() {
    // The code bytes and the globals get their earlier values back, the last patch first (patches may overlap).
    while (!patches_.empty()) patches_.pop_back();
    g_current = nullptr;
}

Session::Session(bool trapNormalDialog) : st([]() -> Stand& {
      static Stand stand;
      return stand;
  }()) {
    if (st.Ok()) st.Arm(trapNormalDialog);
}

Session::~Session() {
    if (st.Ok()) st.Disarm();
}

Stand::~Stand() {
    if (g_current == this) g_current = nullptr;
}

void Stand::Reset(uint32_t seed) {
    std::mt19937 rng(seed);
    for (size_t i = 0; i < refScreen.size(); ++i) refScreen[i] = myScreen[i] = uint16_t(rng());
    for (int i = 0; i < 256; ++i) {
        systemPalette[i] = uint16_t(rng());
        playerPalette[i] = uint16_t(rng());
    }
    for (auto& c : playerPalette24) c = uint8_t(rng());
    std::memcpy(refSystemPalette + 0x1c, systemPalette.data(), 0x200);
    std::memcpy(refPlayerPalette + 0x1c, playerPalette.data(), 0x200);
    std::memcpy(refPlayerPalette24 + 0x1c, playerPalette24.data(), 0x300);
    refBlits.clear();
    refPointers.clear();
    refHelp.clear();
    refErrors.clear();
    refShots.clear();
    myShots.clear();
    host.shots = sumBlits_ && std::getenv("H3_BLIT_SHOTS") ? &myShots : nullptr;
    host.blits.clear();
    host.pointers.clear();
    host.help.clear();
    for (int i = 0; i < 10; ++i) At<uint32_t>(g::kTimers + 4 * i) = 0;
    for (uint32_t& t : ui.timers) t = 0;
    At<uint32_t>(g::kLastHover) = 0;
    ui.lastHoverWidget = nullptr;
    At<int>(g::kButtonLeftRight) = ui.buttonLeftRightSave = 0;
    At<int>(g::kSliderLeftRight) = ui.sliderLeftRightSave = 0;
    At<int>(g::kTextEntryEscaped) = ui.textEntryEscaped = 0;
    At<int>(g::kInDialog) = ui.inDialog = 0;
    At<int>(g::kSendMouseMove) = ui.sendMouseMoveMessages = 0;
    At<int>(g::kDialogNest) = ui.dialogNestCount = 0;
    std::memset(refInput + 0x838, 0, 8);  // head, tail
    input->head = input->tail = 0;
    // The window manager's fields: dialogReturn, lastHover, colour cycling, fade, fizzle, the window list.
    const int minus1 = -1;
    std::memcpy(refWm + 0x38, &minus1, 4);
    std::memcpy(refWm + 0x3c, &minus1, 4);
    std::memset(refWm + 0x44, 0, 4);
    refWm[0x48] = 0;
    std::memset(refWm + 0x50, 0, 0x10);
    wm->dialogReturn = -1;
    wm->lastHover = -1;
    wm->colorCyclingOn = 0;
    wm->waitingForFadeIn = false;
    wm->headWindow = wm->tailWindow = wm->lastActive = wm->activeWindow = nullptr;
}

void Stand::PostRef(const h3::ui::Message& m) {
    int head, tail;
    std::memcpy(&head, refInput + 0x838, 4);
    std::memcpy(&tail, refInput + 0x83c, 4);
    const RefMessage r = ToRef(m, 0);
    std::memcpy(refInput + 0x38 + tail * 32, &r, 32);
    tail = (tail + 1) % 64;
    if (head == tail) head = (head + 1) % 64;
    std::memcpy(refInput + 0x838, &head, 4);
    std::memcpy(refInput + 0x83c, &tail, 4);
}

int Stand::RefInputHead() const {
    int v;
    std::memcpy(&v, refInput + 0x838, 4);
    return v;
}
int Stand::RefInputTail() const {
    int v;
    std::memcpy(&v, refInput + 0x83c, 4);
    return v;
}

uint32_t ScreenSum(const std::vector<uint16_t>& screen, int l, int t, int r, int b) {
    l = l < 0 ? 0 : l, t = t < 0 ? 0 : t, r = r > 800 ? 800 : r, b = b > 600 ? 600 : b;
    uint32_t h = 2166136261u;
    for (int y = t; y < b; ++y)
        for (int x = l; x < r; ++x) h = (h ^ screen[size_t(y) * 800 + size_t(x)]) * 16777619u;
    return h;
}

}  // namespace uistand
