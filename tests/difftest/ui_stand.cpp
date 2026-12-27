#include <map>
#include <intrin.h>
#include <cstdio>
#include <optional>
#include <cstdlib>
#include "difftest/ui_stand.h"

#include "difftest/mod_files.h"
#include "h3/mod/options.h"
#include "h3/res/build_map.h"
#include "difftest/coverage.h"

#include <windows.h>

#include <random>

#include "test.h"

namespace uistand {

namespace {
Stand* g_current = nullptr;
Stand* g_built = nullptr;  // the process's stand once a Session built it

void __fastcall RecBlit(const int32_t* rect) {
    if (g_current && g_current->refBlitLimit && g_current->refBlits.size() >= g_current->refBlitLimit)
        RaiseException(Stand::kRefBlitLimitCode, 0, 0, nullptr);
    if (g_current && g_onBlit) g_onBlit(true, rect[0], rect[1], rect[2], rect[3]);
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
    if (g_surface.picture && text) std::fprintf(stderr, "[ui stand] the image's error box: %s\n", text);
    return 1;  // IDOK
}
void __fastcall RecHelp(const char* text, int, int, int, int, int, int, int, int, int, int, int) {
    if (g_current) {
        g_current->refHelp.push_back(text ? text : "");
        g_current->refHelpBlits.push_back(g_current->refBlits.size());
    }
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
Stand* Built() { return g_built; }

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
    const bool mouse = m.id == h3::ui::kMsgMouseMove || (m.id >= h3::ui::kMsgLeftDown && m.id <= h3::ui::kMsgRightUp);
    if (g_surface.Large()) {
        r.mouseX += g_surface.battleX, r.mouseY += g_surface.battleY;
        if (mouse) r.codeX += g_surface.battleX, r.codeY += g_surface.battleY;
    }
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

uint32_t ImageAddress(uint32_t gog) {
    if (ref::CurrentBuild() == ref::Build::Gog) return gog;
    // The import table: the same places in both builds, KERNEL32's names in another order.
    constexpr uint32_t kMoved[][2] = {
        {0x63a0c0, 0x63a0c4},  // DeleteCriticalSection
        {0x63a0c4, 0x63a0c8},  // CloseHandle
        {0x63a0c8, 0x63a0cc},  // GetLastError
        {0x63a0cc, 0x63a0d0},  // CreateEventA
        {0x63a0d0, 0x63a0d4},  // GetDriveTypeA
        {0x63a0d4, 0x63a0d8},  // GetLogicalDrives
        {0x63a0d8, 0x63a0dc},  // GetDiskFreeSpaceA
        {0x63a0dc, 0x63a188},  // InitializeCriticalSection
        {0x63a0ec, 0x63a0f0},  // GetVersionExA
        {0x63a0f0, 0x63a0f4},  // ReadFile
        {0x63a0f4, 0x63a0f8},  // WaitForSingleObject
        {0x63a0f8, 0x63a0fc},  // SetEvent
        {0x63a0fc, 0x63a100},  // GetModuleFileNameA
        {0x63a100, 0x63a104},  // GetFileTime
        {0x63a104, 0x63a108},  // CreateFileA
        {0x63a108, 0x63a10c},  // FileTimeToSystemTime
        {0x63a10c, 0x63a110},  // FileTimeToLocalFileTime
        {0x63a110, 0x63a0c0},  // GetFileAttributesA
        {0x63a188, 0x63a18c},  // LeaveCriticalSection
        {0x63a18c, 0x63a194},  // EnterCriticalSection
        {0x63a194, 0x63a198},  // GetCurrentThreadId
        {0x63a198, 0x63a0ec},  // DeleteFileA
    };
    for (const auto& [from, to] : kMoved)
        if (gog == from) return to;
    if (gog >= 0x63a000 && gog < 0x63b000) return gog;
    if (const std::optional<uint32_t> eng = h3::res::EngFromGog(gog)) return *eng;
    std::fprintf(stderr, "\n[ui stand] no ENG address for GOG 0x%x\n", gog);
    std::fflush(stderr);
    ExitProcess(4);
}

uint32_t EngAddress(uint32_t eng) { return ref::CurrentBuild() == ref::Build::Gog ? ref::GogOf(eng) : eng; }

// The mouse manager's virtual functions: return 0, one argument popped (as the image's GOG 0x4ec560).
int __fastcall MouseReturnZero(void*, void*, int) { return 0; }

void PrepareImageDecoders() {
    constexpr ref::Addr kRawCode = {0x6968f6, 0x695916};
    constexpr ref::Addr kLatches[] = {{0x696907, 0x695927}, {0x696904, 0x695924}, {0x6968f7, 0x695917}};
    *reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(uint32_t(kRawCode))) = h3::res::kDefRawCode1;
    for (const ref::Addr& l : kLatches) *reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(uint32_t(l))) &= 0xFE;
    const h3::res::PixelFormat fmt = h3::res::PixelFormat::Rgb565();
    ref::CallFast<void>(ref::Addr{0x55a8f0, 0}, fmt.rMask, fmt.gMask, fmt.bMask);
}

void* Stand::RefGetFont(const char* name) { return ref::CallFast<void*>(ref::Addr{0x55bd10, 0}, name); }

std::map<uint32_t, int32_t>& BaseRefTable() {
    static std::map<uint32_t, int32_t> t;
    return t;
}
std::map<const void*, int32_t>& OurBaseRefTable() {
    static std::map<const void*, int32_t> t;
    return t;
}
int32_t OurBaseRefs(const void* item) {
    const auto it = OurBaseRefTable().find(item);
    return it == OurBaseRefTable().end() ? 0 : it->second;
}
int32_t BaseRefs(uint32_t item) {
    const auto it = BaseRefTable().find(item);
    return it == BaseRefTable().end() ? 0 : it->second;
}

Stand::Stand() : refScreen(g_surface.Words()), myScreen(g_surface.Words()) {
    g_built = this;
    if (ref::CurrentBuild() == ref::Build::Rus) return;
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
    ui.wm = wm.get();
    if (g_surface.Large() || g_surface.picture) {
        h3::ui::SetLayout(g_surface.w, g_surface.h);
        h3::ui::SetHdLayout(true);  // HD's hooks are in the image; its pictures (below) are an option of their own
        h3::ui::Bitmap16::deep = g_surface.deep;
        h3::ui::Bitmap16 surface;
        surface.ReferenceBytes(g_surface.w, g_surface.h, g_surface.Pitch(), reinterpret_cast<uint8_t*>(myScreen.data()),
                               g_surface.deep);
        wm->Open(-1, surface);
        if (h3::mod::Current().hd.commonFiles && !hdFolder.empty()) {  // HD's pictures (the taller combat bar)
            hdFiles.AddFolder(hdFolder);
            hdFiles.AddFolder(hdFolder + "\\Fix.Cosmetic");
            hdFiles.AddFolder(hdFolder + "\\Rus.Fonts");  // the stand: Russian archives with the English exe
            ctx.overlay = &hdFiles;
            if (ctx.diskPrefix.empty()) ctx.diskPrefix = hdFolder + "\\none\\";  // no loose files but the overlay's
            hdPictures = h3::ui::HdPictures::Make(ctx, h3::ui::Layout());
            ui.hd = hdPictures.get();
        }
        if (!g_surface.picture || g_surface.battle) battle = std::make_unique<h3::ui::WindowManager::BattleScope>(*wm);
    } else {
        modfiles::Use(hdFiles, ctx);
        wm->screen = std::make_unique<h3::ui::Bitmap16>(0, 0);
        wm->screen->Reference(800, 600, 1600, myScreen.data());
        wm->status = 1;
    }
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
    std::vector<uint8_t> coords{0x8B, 0x44, 0x24, 0x04, 0xC7, 0x00, 0, 0, 0, 0, 0x8B, 0x44, 0x24, 0x08,
                                0xC7, 0x00, 0, 0, 0, 0, 0xC2, 0x08, 0x00};
    std::memcpy(&coords[6], &g_surface.battleX, 4);
    std::memcpy(&coords[16], &g_surface.battleY, 4);
    patches_.push_back(std::make_unique<BytePatch>(g::kMouseCoords, coords));
    patches_.push_back(std::make_unique<BytePatch>(g::kShowPointer, std::vector<uint8_t>{0xC2, 0x04, 0x00}));
    if (trapNormalDialog)
        patches_.push_back(std::make_unique<BytePatch>(g::kNormalDialog, Jump(g::kNormalDialog, reinterpret_cast<const void*>(&RecHelp))));

    // No adventure manager while the stand runs (the keyboard handler reads its chat line; earlier tests leave one).
    patches_.push_back(std::make_unique<BytePatch>(g::kAdvManager, std::vector<uint8_t>(4, 0)));

    // The image's managers.
    ref::CallThis<void*>(g::kInputCtor, static_cast<void*>(refInput));
    ref::CallThis<int>(g::kInputOpen, static_cast<void*>(refInput), 1);
    SetGlobal(g::kInputManager, uint32_t(uintptr_t(refInput)));
    for (uint32_t& v : refMouseVtable) v = uint32_t(uintptr_t(&MouseReturnZero));
    const uint32_t vt = uint32_t(uintptr_t(refMouseVtable));
    std::memcpy(refMouse, &vt, 4);
    SetGlobal(g::kMouseManager, uint32_t(uintptr_t(refMouse)));
    ref::CallThis<void*>(g::kWmCtor, static_cast<void*>(refWm));
    refScreenBitmap.Set(g_surface.w, g_surface.h, g_surface.Pitch(), refScreen.data());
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
    // The image's resource mode (3) again for every session: the stand is built once per process, and the harness
    // puts ref::RefMode back after each test. The image reads the same int through g_videoGameState (the lobby's
    // random map button needs 1 or 3): Diff_LobbyNewGame after Diff_LobbyHotSeat ran with mode 0 before.
    if (st.Ok()) ref::SetRefMode(3);
    // The image's MessageBoxA into this stand's recorder again: other stands hook it for themselves and leave theirs
    // (Diff_OorCombat_ShooterMissile then saw none of the image's "could not find" boxes).
    if (st.Ok()) ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&RecMessageBox));
    // The stand's own switches as a fresh process has them: a test sets them for itself (the screens' stand turns the
    // blit checksums on) and an earlier test left them so - every later UI test in the process then compared the
    // blits' pixels too (Diff_CombatSequence_Attack failed after Diff_MainMenu or any lobby test; alone it compares
    // the rectangles), or a test that ended early left its pointers to its own locals (the RNG, the effect lists).
    st.SumBlits(false);
    st.refBlitLimit = 0;
    st.refPump = nullptr;
    st.host.pump = nullptr;
    st.host.onHelp = nullptr;
    st.host.effects = nullptr;
    st.host.shots = nullptr;
    st.host.videoPlaying = false;
    st.host.videoFrames = 0;
    st.host.clickSounds = 0;
    st.ui.rng = nullptr;
    st.ui.clickSample = false;
    st.ui.signedFontIndex = true;
    g_qualifiers = 0;
    if (st.Ok()) st.Arm(trapNormalDialog);
    // The base of the reference counts (BaseRefs): what the image's cache holds as this session (the test) begins.
    std::map<uint32_t, int32_t>& base = BaseRefTable();
    base.clear();
    if (st.Ok())
        for (const ref::RefCacheEntry& e : ref::RefCacheItems()) {
            int32_t refs = 0;
            std::memcpy(&refs, static_cast<const uint8_t*>(e.item) + 0x18, 4);
            base[uint32_t(uintptr_t(e.item))] = refs;
        }
    std::map<const void*, int32_t>& ours = OurBaseRefTable();
    ours.clear();
    if (st.Ok())
        for (const auto& kv : st.cache.Items()) ours[kv.second] = kv.second->Refs();
    if (st.Ok() && made) extra_ = made(st.ctx);
}

Session::~Session() {
    extra_.reset();
    if (st.Ok()) st.Disarm();
}

Stand::~Stand() {
    if (g_current == this) g_current = nullptr;
}

// Both screens' random content and the palettes: random ones, or the game's own for the whole-picture tests (HD keeps
// the pictures it coloured for a player).
void Stand::SetPalettes(uint32_t seed) {
    std::mt19937 rng(seed);
    for (size_t i = 0; i < refScreen.size(); ++i) refScreen[i] = myScreen[i] = uint16_t(rng());
    if (g_surface.picture) {
        if (const h3::res::Palette565Resource* p = h3::res::LoadPalette565(ctx, "game.pal")) systemPalette = p->colors;
        if (const h3::res::Palette565Resource* p = h3::res::LoadPalette565(ctx, "Players.pal")) playerPalette = p->colors;
        h3::res::LoadPalette888(ctx, "Players.pal", playerPalette24);
        std::memcpy(refSystemWide, systemPalette.deep.data(), sizeof refSystemWide);
        std::memcpy(refPlayerWide, playerPalette.deep.data(), sizeof refPlayerWide);
        return;
    }
    for (int i = 0; i < 256; ++i) {
        systemPalette[i] = uint16_t(rng());
        playerPalette[i] = uint16_t(rng());
    }
    for (auto& c : playerPalette24) c = uint8_t(rng());
}

void Stand::Reset(uint32_t seed) {
    SetPalettes(seed);
    std::memcpy(refSystemPalette + 0x1c, systemPalette.data(), 0x200);
    std::memcpy(refPlayerPalette + 0x1c, playerPalette.data(), 0x200);
    std::memcpy(refPlayerPalette24 + 0x1c, playerPalette24.data(), 0x300);
    if (g_surface.deep) {
        constexpr int kWideTable = 0x218;  // where HD.True32 keeps the pointer in a TPalette16
        const void *system = refSystemWide, *player = refPlayerWide;
        std::memcpy(refSystemPalette + kWideTable, &system, 4);
        std::memcpy(refSystemPalette + 4, "game.pal", 9);  // its Cycle (HD_TC2 0x02005ee0) asks for the name's 'g'
        std::memcpy(refPlayerPalette + kWideTable, &player, 4);
    }
    refBlits.clear();
    refPointers.clear();
    refHelp.clear();
    refHelpBlits.clear();
    refErrors.clear();
    refShots.clear();
    myShots.clear();
    host.shots = sumBlits_ && std::getenv("H3_BLIT_SHOTS") ? &myShots : nullptr;
    host.blits.clear();
    host.unsetBlits.clear();
    host.unsetNext = false;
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
    // The queue's slots: an earlier test's events stay there on both sides, and differently (Diff_UiInputHandlers
    // compares all 64 slots and failed after the other Ui tests).
    std::memset(refInput + 0x38, 0, 64 * 32);
    for (h3::ui::Message& m : input->buffer) m = h3::ui::Message{};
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

int UiStandHost::LayoutCharacter(int virtualKey, bool shift) {
    if (!g_surface.picture && !g_layoutKeys) return 0;
    BYTE state[256] = {};
    GetKeyboardState(state);
    state[VK_SHIFT] = shift ? 0x80 : 0;
    WORD character = 0;
    const int count = ToAscii(UINT(virtualKey), MapVirtualKeyA(UINT(virtualKey), MAPVK_VK_TO_VSC), state, &character, 0);
    return count == 1 && character >= ' ' ? character & 0xff : 0;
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

uint32_t CalledAt(uint32_t call, uint32_t function) {
    if (!g_surface.picture) return function;
    return call + 5 + *reinterpret_cast<const uint32_t*>(uintptr_t(call + 1));
}

void MakeImageBattleWindow(std::vector<uint16_t>& screen, uint8_t* window, uint32_t placement) {
    constexpr ref::Addr kCombatWindowCtor = {0x471d20, 0};  // GOG 0x4721d0
    std::vector<uint16_t> before;
    if (g_surface.Large()) before = screen;
    ref::CallThis<void*>(kCombatWindowCtor, static_cast<void*>(window), placement);
    if (!g_surface.Large()) return;
    screen = before;
    std::memcpy(window + 0x18, &g_surface.battleX, 4);
    std::memcpy(window + 0x1c, &g_surface.battleY, 4);
}

Differing DifferentPixels(const std::vector<uint16_t>& a, const std::vector<uint16_t>& b) {
    Differing d;
    if (a == b) return d;
    d.l = g_surface.w, d.t = g_surface.h;
    for (int y = 0; y < g_surface.h; ++y)
        for (int x = 0; x < g_surface.w; ++x) {
            const size_t at = size_t(y) * size_t(g_surface.w) + size_t(x);
            if (g_surface.deep ? a[2 * at] == b[2 * at] && (a[2 * at + 1] & 0xff) == (b[2 * at + 1] & 0xff) : a[at] == b[at])
                continue;
            ++d.count;
            d.l = std::min(d.l, x), d.t = std::min(d.t, y), d.r = std::max(d.r, x), d.b = std::max(d.b, y);
        }
    return d;
}

uint32_t ScreenSum(const std::vector<uint16_t>& screen, int l, int t, int r, int b) {
    l = l < 0 ? 0 : l, t = t < 0 ? 0 : t, r = r > g_surface.w ? g_surface.w : r,
    b = b > g_surface.h ? g_surface.h : b;
    uint32_t h = 2166136261u;
    for (int y = t; y < b; ++y)
        for (int x = l; x < r; ++x) {
            const size_t at = size_t(y) * size_t(g_surface.w) + size_t(x);
            if (g_surface.deep)
                h = ((h ^ screen[2 * at]) * 16777619u ^ (screen[2 * at + 1] & 0xff)) * 16777619u;
            else
                h = (h ^ screen[at]) * 16777619u;
        }
    return h;
}

}  // namespace uistand
