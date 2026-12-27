#include "difftest/e2e_menu_stand.h"

#include "difftest/coverage.h"

// windows.h without the macros that rename the game's methods (DialogBox, RegCreateKey, SendMessage, ...).
#include "app/win.h"

#include <intrin.h>

#include <algorithm>
#include <map>
#include <cstdio>
#include <cstring>

#include "app/app.h"
#include "app/host_effects.h"
#include "app/recorder.h"
#include "h3/adv/adv_step.h"
#include "difftest/prefs_stand.h"
#include "difftest/ref_image.h"
#include "test.h"

#pragma intrinsic(_ReturnAddress)

#ifdef H3_HD_STAND
void WatchWrite(uint32_t) {}
#else
void WatchWrite(uint32_t address);  // difftest/main.cpp
#endif

namespace e2emenu {

namespace {

Stand* g_stand = nullptr;

// GOG addresses.
constexpr uint32_t kGame = 0x6994e8, kWindowManager = 0x699280, kInputManager = 0x6994e0, kInitWin = 0x6aac70;
constexpr uint32_t kEarlySetup = 0x4ed650, kOldMain = 0x4ee3e0, kShutDown = 0x4f3690, kProcessMessage = 0x4f7fb0;
constexpr uint32_t kPollSound = 0x4ed490, kRobAppBlit = 0x5ffe70, kKeyboardHandler = 0x4ec0e0;
constexpr uint32_t kMouseHandler = 0x4ec290, kNormalDialog = 0x4f6570, kExtendedDialog = 0x4f7690, kSetNoDialogMenus = 0x4f81e0;
constexpr uint32_t kSetPointer = 0x50cca0, kHidePointer = 0x50d540, kShowPointer = 0x50d5b0, kMouseCoords = 0x50d500;
constexpr uint32_t kXcBegin = 0x65e000, kXcEnd = 0x65f1e8;  // the C++ initializers (_cinit's second _initterm)
constexpr uint32_t kAnimateMove = 0x480380, kCompleteDrawEnabled = 0x6989c0;
// The loops that wait for input (their process1WindowsMessage is an idle poll): heroWindowManager::doDialog,
// doDialogDraw, doQuickView, executive::mainLoop.
struct Range {
    uint32_t at, size;
};
constexpr Range kIdleLoops[] = {{0x602520, 0x280}, {0x6027a0, 0x29a}, {0x602a40, 0x188}, {0x4b0e40, 0xf5}};
// A side that polls this often with nothing to do and no idle loop is taken as waiting (reported).
constexpr uint64_t kExhaust = 400000;

bool Trace() {
    static const bool on = std::getenv("H3_E2E_TRACE") != nullptr;
    return on;
}
void Say(const char* what) {
    if (Trace()) std::fprintf(stderr, "[e2e] %s\n", what);
}

// The committed words of the stack from sp on (at most 4096).
int StackWords(const uint32_t* sp) {
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(sp, &mi, sizeof mi) || mi.State != MEM_COMMIT) return 0;
    const uintptr_t end = uintptr_t(mi.BaseAddress) + mi.RegionSize;
    const uintptr_t n = (end - uintptr_t(sp)) / 4;
    return int(n < 4096 ? n : 4096);
}

uint8_t* G(uint32_t va) { return reinterpret_cast<uint8_t*>(uintptr_t(va)); }
uint32_t U32(uint32_t va) {
    uint32_t v;
    std::memcpy(&v, G(va), 4);
    return v;
}
void Write(uint32_t va, const void* bytes, size_t n) {
    DWORD old = 0;
    VirtualProtect(G(va), n, PAGE_EXECUTE_READWRITE, &old);
    std::memcpy(G(va), bytes, n);
    VirtualProtect(G(va), n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), G(va), n);
}
void JumpTo(uint32_t from, const void* to) {
    uint8_t b[5] = {0xE9};
    const int32_t rel = int32_t(uintptr_t(to)) - int32_t(from + 5);
    std::memcpy(b + 1, &rel, 4);
    Write(from, b, 5);
}
// The function at `at` returns `eax` at once (ret n: the bytes of its stack arguments).
void ReturnAt(uint32_t at, uint32_t eax, uint16_t retBytes) {
    uint8_t b[8] = {0xB8};
    std::memcpy(b + 1, &eax, 4);
    size_t n = 5;
    if (retBytes) {
        b[n++] = 0xC2;
        std::memcpy(b + n, &retBytes, 2);
        n += 2;
    } else {
        b[n++] = 0xC3;
    }
    Write(at, b, n);
}

// --- the outside world of the image ---

std::string g_gameDir;  // the game folder (DATA\ is read from there)
std::string g_bitmapPack;  // SetAbBitmapPack: the file both sides open as DATA\h3ab_bmp.lod
std::string g_rootLower;
// The clocks (re/notes/e2e_menu.md, "Time"): reading a clock does not move it; each side's time advances by 1 ms at
// every poll that is not an idle one (the delay loops: the walk, the animations, the waits) and, for a loop that
// reads the clock without polling, every 20000 reads. At each step both clocks are set to the same time, the later
// of the two plus kThinkMs (a player's pause between inputs), so time-driven behaviour (the animation tick, the
// bottom view's and the dialogs' timeouts) is decided by the same clock on both sides at the step's start.
constexpr uint32_t kThinkMs = 500, kReadsPerMs = 20000;
struct Clock {
    uint32_t time = 0x100000;
    uint32_t reads = 0;
    uint32_t Read() {
        if (++reads >= kReadsPerMs) {
            reads = 0;
            ++time;
        }
        return time;
    }
    void Tick() {
        reads = 0;
        ++time;
    }
};
Clock g_imageClock, g_ourClock;
int g_imageQualifiers = 0, g_imageMouseX = 0, g_imageMouseY = 0;
// The registry and the desktop of prefstand's hooks; the clock (timeGetTime) is the image's Clock.
struct ImageHost : prefstand::FakeHost {
    uint32_t TimeMs() override { return g_imageClock.Read(); }
};
ImageHost g_fake;

void ImageCall(const std::string& c) {
    if (g_stand) g_stand->image.calls.push_back(c);
}

std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
// A path of the image under DATA\ (relative or under the stand's folder): the game folder's file. "" otherwise.
std::string DataPath(const char* path) {
    if (!path) return {};
    std::string p = path, l = Lower(path);
    for (char& c : l)
        if (c == '/') c = '\\';
    size_t at = 0;
    if (l.compare(0, g_rootLower.size() + 1, g_rootLower + "\\") == 0) at = g_rootLower.size() + 1;
    while (l.compare(at, 2, ".\\") == 0) at += 2;
    if (l.compare(at, 5, "data\\") != 0) return {};
    return g_gameDir + "\\Data\\" + p.substr(at + 5);
}
HANDLE WINAPI HookCreateFile(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD flags,
                             HANDLE tmpl) {
    const std::string data = DataPath(name);
    if (Trace()) std::fprintf(stderr, "[e2e] CreateFileA %s -> %s\n", name ? name : "", data.c_str());
    if (!data.empty()) {
        // writeHighScores' DATA\HiScore.dat goes to the stand's folder (h3_game writes its own into its user folder):
        // a refusal would show the image's fileError box where ours writes.
        if (disp != OPEN_EXISTING && Lower(data).size() >= 11 && Lower(data).compare(Lower(data).size() - 11, 11, "hiscore.dat") == 0) {
            ImageCall(std::string("high scores written: ") + name);
            return CreateFileA((g_rootLower + "\\image_HiScore.dat").c_str(), access, share, sa, disp, flags, tmpl);
        }
        // The game folder is only read: a creation is refused, a read-write open (the archives' "r+b") reads.
        if (disp != OPEN_EXISTING && disp != OPEN_ALWAYS) {
            ImageCall(std::string("write refused: ") + name);
            SetLastError(ERROR_ACCESS_DENIED);
            return INVALID_HANDLE_VALUE;
        }
        access &= ~DWORD(GENERIC_WRITE | FILE_WRITE_DATA | FILE_APPEND_DATA);
        return CreateFileA(data.c_str(), access | GENERIC_READ, share | FILE_SHARE_READ, sa, OPEN_EXISTING, flags, tmpl);
    }
    return CreateFileA(name, access, share, sa, disp, flags, tmpl);
}
DWORD WINAPI HookGetFileAttributes(LPCSTR name) {
    const std::string data = DataPath(name);
    return GetFileAttributesA(data.empty() ? name : data.c_str());
}
HANDLE WINAPI HookFindFirstFile(LPCSTR name, LPWIN32_FIND_DATAA fd) {
    const std::string data = DataPath(name);
    return FindFirstFileA(data.empty() ? name : data.c_str(), fd);
}
// getAvailableDiskSpace (GOG 0x50c7a0) multiplies the free clusters by the cluster size in 32 bits: on a large drive
// the product wraps, and the main menu's 5 MB check ("not enough disk space", case 0's step 2) came and went with the
// machine's free space. A fixed drive: 0x7ffff000 bytes free, on both sides (ours: App::getDiskFreeSpace).
BOOL WINAPI HookGetDiskFreeSpace(LPCSTR, LPDWORD sectorsPerCluster, LPDWORD bytesPerSector, LPDWORD freeClusters,
                                 LPDWORD totalClusters) {
    if (sectorsPerCluster) *sectorsPerCluster = 8;
    if (bytesPerSector) *bytesPerSector = 512;
    if (freeClusters) *freeClusters = 0x7ffff;
    if (totalClusters) *totalClusters = 0xfffff;
    return TRUE;
}
BOOL WINAPI HookDeleteFile(LPCSTR name) {
    if (!DataPath(name).empty()) {
        ImageCall(std::string("delete refused: ") + name);
        return FALSE;
    }
    return DeleteFileA(name);
}
SHORT WINAPI HookGetKeyState(int vk) {
    const int q = g_imageQualifiers;
    const bool down = (vk == VK_CONTROL && (q & 4)) || (vk == VK_MENU && (q & 0x20)) || (vk == VK_SHIFT && (q & 1));
    return down ? SHORT(0x8000) : 0;
}
// startMouseThread GOG 0x577790 (out of line, and inlined in TSingleSelectionWindow's constructor) as on a machine
// where the thread starts: its end event is a real one, and the thread (_beginthreadex's CreateThread right after) is
// a handle that is already signalled - processMouse does not run (it would draw the pointer from another thread), but
// g_mouseThread is set, so stopMouseThread sets the normal pointer back. Before, CreateEventA's null left the image
// without a thread: the stop never set the pointer, and the lobby kept the busy frame (parity P2 finding F6).
bool g_mouseThreadNext = false;
HANDLE WINAPI HookCreateEvent(LPSECURITY_ATTRIBUTES sa, BOOL manual, BOOL initial, LPCSTR name) {
    g_mouseThreadNext = true;
    return CreateEventA(sa, manual, initial, name);
}
HANDLE WINAPI HookCreateThread(LPSECURITY_ATTRIBUTES sa, SIZE_T stack, LPTHREAD_START_ROUTINE start, LPVOID arg,
                               DWORD flags, LPDWORD id) {
    if (!g_mouseThreadNext) return CreateThread(sa, stack, start, arg, flags, id);
    g_mouseThreadNext = false;
    if (id) *id = 0;
    return CreateEventA(nullptr, TRUE, TRUE, nullptr);  // the "thread" has ended: its wait returns at once
}
int WINAPI HookMessageBox(HWND, LPCSTR text, LPCSTR caption, UINT) {
    ImageCall(std::string("MessageBoxA ") + (caption ? caption : "") + ": " + (text ? text : ""));
    return IDOK;
}
HMENU WINAPI HookLoadMenu(HINSTANCE, LPCSTR id) { return reinterpret_cast<HMENU>(uintptr_t(0x4d000 + uintptr_t(id))); }
int WINAPI HookShowCursor(BOOL) { return 0; }
void Finish(Side& s, const std::string& why);
void WINAPI HookExitProcess(UINT code) {
    Say("ExitProcess");
    if (g_stand) Finish(g_stand->image, "ExitProcess " + std::to_string(code));
    TerminateProcess(GetCurrentProcess(), 4);
}

LONG CALLBACK TraceException(EXCEPTION_POINTERS* e) {
    std::fprintf(stderr, "[e2e] exception %08lx at %08lx:", e->ExceptionRecord->ExceptionCode, e->ContextRecord->Eip);
    const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(e->ContextRecord->Esp));
    const int words = StackWords(sp);
    int n = 0;
    for (int i = 0; i < words && n < 20; ++i) {
        if (sp[i] >= 0x401000 && sp[i] < 0x640000) {
            std::fprintf(stderr, " %08x", sp[i]);
            ++n;
        }
    }
    std::fprintf(stderr, "\n");
    return EXCEPTION_CONTINUE_SEARCH;
}

// IFC20.dll (the Immersion force-feedback mouse) as it behaves without such a device: an enclosure is constructed
// and destroyed, its Initialize fails (TAdventureMapWindow's TImmMouseEffect then throws and catches
// t_create_failure, as on every machine without the mouse). The other imports keep the loader's trap.
__declspec(naked) void ImmEnclosureCtor() {
    __asm {
        mov eax, ecx
        ret
    }
}
__declspec(naked) void ImmEnclosureDtor() {
    __asm {
        ret
    }
}
__declspec(naked) void ImmEnclosureInitialize() {  // thiscall, 13 arguments
    __asm {
        xor eax, eax
        ret 0x34
    }
}

// --- the image's traps ---

void __fastcall TrapShutDown(const char* text) {
    if (g_stand) Finish(g_stand->image, std::string("shutDown: ") + (text ? text : "(null)"));
}
void __fastcall TrapBlit(const int32_t*) {
    if (!g_stand) return;
    ++g_stand->image.blits;
    if (g_stand->image.blitAfterRunGamePending) {
        g_stand->image.blitAfterRunGamePending = false;
        if (g_stand->onRunGame) g_stand->onRunGame(g_stand->image, true);
    }
}
// The traps below run on a stack of their own (OnOwnStack): a C++ trap running on the image's stack leaves its own
// values there - heap addresses among them, different from run to run - where the image's next frames read
// uninitialized locals (MapTextStruct::play's end times: the custom campaign's prologue then waited for the stand's
// time-out now and then). Through the stub the image's stack below its caller is not written at all, as by the `ret`
// stubs these traps replaced.
uint32_t g_trapSavedEsp = 0;
uint32_t g_trapStackTop = 0;
// A stub for `trap` (fastcall, popping its `stackArgs` stack arguments itself): it switches to the traps' stack,
// pushes the caller's stack arguments again, calls the trap with ecx and edx as they came, switches back and returns
// popping the arguments, with the trap's eax and edx.
const void* OnOwnStack(const void* trap, int stackArgs) {
    if (!g_trapStackTop) {
        constexpr size_t kTrapStack = 1u << 20;
        uint8_t* st = static_cast<uint8_t*>(VirtualAlloc(nullptr, kTrapStack, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        g_trapStackTop = uint32_t(uintptr_t(st + kTrapStack - 64));
    }
    uint8_t* t = static_cast<uint8_t*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    size_t k = 0;
    const uint32_t saved = uint32_t(uintptr_t(&g_trapSavedEsp)), top = uint32_t(uintptr_t(&g_trapStackTop));
    t[k++] = 0x89, t[k++] = 0x25;  // mov [saved], esp
    std::memcpy(t + k, &saved, 4), k += 4;
    t[k++] = 0x8B, t[k++] = 0x25;  // mov esp, [top]
    std::memcpy(t + k, &top, 4), k += 4;
    t[k++] = 0xA1;  // mov eax, [saved]
    std::memcpy(t + k, &saved, 4), k += 4;
    for (int i = stackArgs; i >= 1; --i) t[k++] = 0xFF, t[k++] = 0x70, t[k++] = uint8_t(4 * i);  // push [eax + 4i]
    t[k++] = 0xE8;  // call trap
    const int32_t rel = int32_t(uintptr_t(trap)) - int32_t(uintptr_t(t + k + 4));
    std::memcpy(t + k, &rel, 4), k += 4;
    t[k++] = 0x8B, t[k++] = 0x25;  // mov esp, [saved]
    std::memcpy(t + k, &saved, 4), k += 4;
    if (stackArgs) {
        const uint16_t n = uint16_t(4 * stackArgs);
        t[k++] = 0xC2;  // ret n
        std::memcpy(t + k, &n, 2), k += 2;
    } else {
        t[k++] = 0xC3;
    }
    return t;
}

// The host effects (parity P2): the sound manager's and the video player's entries record the request in
// app/host_effects.h's terms and return as without a sound device (soundManager::open is trapped: m_ds 0).
// A sample requested while g_soundManager->m_playSounds (+0x84) is 0 (the computers' turns) is marked "silent ",
// as App::HostEffect marks ours.
void ImageEffect(const std::string& e) {
    if (!g_stand) return;
    const uint8_t* sm = reinterpret_cast<const uint8_t*>(uintptr_t(U32(0x6993c4)));
    int32_t playSounds = 1;
    if (sm) std::memcpy(&playSounds, sm + 0x84, 4);
    g_stand->image.effects.push_back(!playSounds && app::fx::Kind(e) == "sample" ? "silent " + e : e);
}
// soundManager::startMP3(name, loop, stopSamples) GOG 0x59acb0 (thiscall; stopSamples a byte).
void __fastcall TrapStartMp3(void*, void*, const char* name, int loop, int stop) {
    ImageEffect(app::fx::StartMp3(name, loop, stop & 0xff));
}
// launchSample(name, maxTime, channel) GOG 0x59a590 (fastcall).
void __fastcall TrapLaunchSample(const char* name, int maxTime, int channel) {
    ImageEffect(app::fx::LaunchSample(name, maxTime, channel));
}
// H-4: combatManager::open's two widgetSetStatus calls (GOG 0x462ed0..0x462efa: the wait and placement-done buttons
// dimmed for a placing side that is not a local human) recorded, then the original called. The call sites go to
// OpenWidgetStatusStub, which hands id and status in registers to this trap on the traps' stack and then jumps to
// widgetSetStatus GOG 0x5feed0 with the caller's frame untouched.
void __fastcall TrapOpenWidgetStatus(int id, int status) { ImageEffect(app::fx::CombatOpenWidgetStatus(id, status)); }
// loadPlaySample(name) GOG 0x59a470: SAMPLE2 {0, 0} (edx:eax).
uint64_t __fastcall TrapLoadPlaySample(const char* name) {
    ImageEffect(app::fx::LoadPlaySample(name));
    return 0;
}
// soundManager::memorySample(sample) GOG 0x59a210 (thiscall): the resource's name (+4, 13 bytes) and memSample's
// channel (+0x28), volume (+0x2c) and loop count (+0x30); no handle.
void* __fastcall TrapMemorySample(void*, void*, const uint8_t* sample) {
    if (sample) {
        char name[14] = {};
        std::memcpy(name, sample + 4, 13);
        int32_t ch, vol, loop;
        std::memcpy(&ch, sample + 0x28, 4);
        std::memcpy(&vol, sample + 0x2c, 4);
        std::memcpy(&loop, sample + 0x30, 4);
        ImageEffect(app::fx::MemorySample(name, ch, vol, loop));
    }
    return nullptr;
}
// soundManager::open(priority) GOG 0x5997d0 (thiscall): no driver opens (m_ds 0, every playback call returns), but
// m_playSounds (+0x84) is 1 as open leaves it on a machine with sound - the requests the sound manager's callers gate
// on it (the environment's looping sounds) are made, as in h3_game (App::playSounds).
int __fastcall TrapSoundOpen(uint8_t* soundManager, void*, int) {
    const int32_t on = 1;
    std::memcpy(soundManager + 0x84, &on, 4);
    return 0;
}
// soundManager::stopAllSamples(stopMusicToo) GOG 0x599d90, stopMP3() GOG 0x59b010 (thiscall).
// (Each trap returns 0 in eax, as the ReturnAt stubs before them did.)
constexpr uint32_t kRunGameStopSamples = 0x4efc80;  // oldmain's runGame: the return from its stopAllSamples(1)
int __fastcall TrapStopAllSamples(void*, void*, int stopMusicToo) {
    ImageEffect(app::fx::StopAllSamples(stopMusicToo));
    // The caller's return address (OnOwnStack's stub saved the caller's esp at its entry).
    if (g_stand && g_trapSavedEsp && *reinterpret_cast<const uint32_t*>(uintptr_t(g_trapSavedEsp)) == kRunGameStopSamples) {
        Side& im = g_stand->image;
        ++im.runGames;
        im.blitAfterRunGamePending = true;
        if (g_stand->onRunGame) g_stand->onRunGame(im, false);
    }
    return 0;
}
int __fastcall TrapStopMp3(void*, void*) {
    ImageEffect(app::fx::StopMp3());
    return 0;
}
// soundManager::resumeStream() GOG 0x59ac00 (thiscall; doEvent's when m_mp3Playing is 0, which no trapped startMP3
// sets).
int __fastcall TrapResumeStream(void*, void*) {
    ImageEffect(app::fx::ResumeStream());
    return 0;
}
// videoRestart() GOG 0x597900 (no arguments; DI-Q7-9): recorded, nothing plays. (videoResume is not recorded: the
// adventure's and the screens' hosts have many callers of it that are no-ops without a pause.)
int __fastcall TrapVideoRestart(void*, void*) {
    ImageEffect(app::fx::VideoRestart());
    return 0;
}
// videoPlay(id, x, y, w, h) GOG 0x5972d0 (fastcall, ret 0xc): 0, not played. videoOpen(id, x, y, w, h, loop,
// autoDraw, advance) GOG 0x597570 (fastcall, ret 0x18): nothing opens.
int __fastcall TrapVideoPlay(int id, int x, int y, int w, int h) {
    ImageEffect(app::fx::VideoPlay(id, x, y, w, h));
    return 0;
}
int __fastcall TrapVideoOpen(int id, int x, int y, int w, int h, int loop, int, int) {
    ImageEffect(app::fx::VideoOpen(id, x, y, w, h, loop));
    return 0;
}
// mouseManager::setPointer(frame, set) GOG 0x50cca0 (thiscall): nothing is drawn; the shape it would keep is recorded
// (SAME_SET -1 keeps the set, a frame below 0 keeps the frame).
// mouseManager::setPointer GOG 0x50cca0: recorded, and the manager's m_set (+0x4c) and m_frame (+0x50) kept as the
// original keeps them (a new set: the frame -1; SPELL_SET loads frame 0) - the windows that restore the pointer
// read them (extendedDialog's, normalDialog's saved frame and set). Left at the constructor's -1, a closed start
// message set the pointer to (-1, -1) (parity P2 finding F6).
void __fastcall TrapSetPointer(void* self, void*, int frame, int set) {
    if (g_stand) g_stand->image.SetPointer(frame, set);
    if (!self) return;
    int32_t* const m = reinterpret_cast<int32_t*>(static_cast<uint8_t*>(self) + 0x4c);  // m_set, m_frame
    if (set != -1 && set != m[0]) {
        m[0] = set;
        m[1] = -1;
    }
    if (frame < 0 || frame == m[1]) return;
    m[1] = m[0] == 3 ? 0 : frame;  // loadFrame(SPELL_SET ? 0 : frame)
}
// The CRT's time(t) (GOG 0x6198e0, GetLocalTime and GetSystemTime): the stand's fixed date, as ours (App::timeSeconds).
constexpr int32_t kStandTime = 1700000000;
int32_t __cdecl TrapTime(int32_t* t) {
    if (t) *t = kStandTime;
    return kStandTime;
}
void __fastcall TrapMouseCoords(void*, void*, int* x, int* y) {
    *x = g_imageMouseX;
    *y = g_imageMouseY;
}

// The length of a known prologue at `at` (whole instructions covering 5 bytes), or 0: the SEH prologue
// 55 8B EC 6A FF, push ebp / mov ebp, esp / sub esp, imm8 (6), sub esp, imm32 (9).
size_t PrologueLength(uint32_t at) {
    uint8_t b[5];
    cov::ReadCode(at, b, 5);
    if (std::memcmp(b, "\x55\x8b\xec\x6a\xff", 5) == 0) return 5;
    if (std::memcmp(b, "\x55\x8b\xec\x83\xec", 5) == 0) return 6;
    if (std::memcmp(b, "\x55\x8b\xec\x81\xec", 5) == 0) return 9;
    uint8_t b6[6];
    cov::ReadCode(at, b6, 6);
    if (std::memcmp(b6, "\x55\x8b\xec\x51\x8b\x45", 6) == 0) return 7;  // push ecx / mov eax, [ebp + imm8]
    if (std::memcmp(b6, "\x55\x8b\xec\x8b\x45\x08", 6) == 0) return 6;  // mov eax, [ebp + 8]
    if (std::memcmp(b6, "\x55\x8b\xec\x56\x8b\xf1", 6) == 0) return 6;  // push esi / mov esi, ecx
    uint8_t b7[7];
    cov::ReadCode(at, b7, 7);
    if (std::memcmp(b7, "\x55\x8b\xec\x53\x56\x8b\xf1", 7) == 0) return 7;  // push ebx / push esi / mov esi, ecx
    return 0;
}
// A trampoline to the original body of a function whose entry is patched: its prologue, then a jump back. Null when
// the entry has another prologue.
uint8_t* Trampoline(uint32_t at) {
    const size_t n = PrologueLength(at);
    if (!n) return nullptr;
    uint8_t* t = static_cast<uint8_t*>(VirtualAlloc(nullptr, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    cov::ReadCode(at, t, n);
    t[n] = 0xE9;
    const int32_t back = int32_t(at + n) - int32_t(uintptr_t(t + n + 5));
    std::memcpy(t + n + 1, &back, 4);
    return t;
}

// H3_E2E_CALLS=a,b,...: each image function entered is recorded in the image's calls ("call 4cc7d0 ret 4c0..."),
// with its first stack argument, its registers and stack untouched (a thunk: pushad, pushfd, the logger, popfd, popad, the original's trampoline).
void __stdcall LogImageCall(uint32_t at, uint32_t ret, uint32_t arg0) {
    char b[200];
    const uint8_t* ptd = ref::CallCdecl<const uint8_t*>(0x61d303u);
    uint32_t rnd = 0;
    if (ptd) std::memcpy(&rnd, ptd + 0x14, 4);
    const uint32_t cp = U32(0x69ccb0), g = U32(kGame);
    std::snprintf(b, sizeof b, "call %06x ret %06x rand %u cur %d clock %u", at, ret, rnd,
                  cp && g ? int((cp - (g + 0x20ad0)) / 0x168) : -1, g_imageClock.time);
    // The first stack argument, and the dword it points to when it is readable (a message's id); the input queue's
    // length.
    size_t n = std::strlen(b);
    if (const uint32_t im = U32(kInputManager)) {
        const int32_t queued = (int32_t(U32(im + 0x83c)) - int32_t(U32(im + 0x838)) + 64) % 64;
        std::snprintf(b + n, sizeof b - n, " queue %d", queued);
        n = std::strlen(b);
    }
    if (!IsBadReadPtr(reinterpret_cast<const void*>(uintptr_t(arg0)), 4))
        std::snprintf(b + n, sizeof b - n, " arg %08x (*%d)", arg0, int(U32(arg0)));
    else
        std::snprintf(b + n, sizeof b - n, " arg %08x", arg0);
    ImageCall(b);
}
int __stdcall FakeBinkPause(void*, int) { return 0; }
int __stdcall FakeStreamStatus(void*) { return 0; }

void TraceCalls(const char* list) {
    for (const char* q = list; q && *q;) {
        char* end = nullptr;
        const uint32_t at = uint32_t(std::strtoul(q, &end, 16));
        if (end == q) break;
        q = *end ? end + 1 : end;
        uint8_t* tramp = Trampoline(at);
        if (!tramp) {
            ImageCall("trace: no known prologue at " + std::to_string(at));
            continue;
        }
        uint8_t* t = static_cast<uint8_t*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        size_t k = 0;
        t[k++] = 0x60;                                     // pushad
        t[k++] = 0x9C;                                     // pushfd
        t[k++] = 0xFF, t[k++] = 0x74, t[k++] = 0x24, t[k++] = 0x28;  // push [esp+0x28] (the first argument)
        t[k++] = 0xFF, t[k++] = 0x74, t[k++] = 0x24, t[k++] = 0x28;  // push [esp+0x28] (the return address)
        t[k++] = 0x68;                                     // push at
        std::memcpy(t + k, &at, 4), k += 4;
        t[k++] = 0xE8;                                     // call LogImageCall
        const int32_t rel = int32_t(uintptr_t(&LogImageCall)) - int32_t(uintptr_t(t + k + 4));
        std::memcpy(t + k, &rel, 4), k += 4;
        t[k++] = 0x9D;                                     // popfd
        t[k++] = 0x61;                                     // popad
        t[k++] = 0xE9;                                     // jmp tramp
        const int32_t rel2 = int32_t(uintptr_t(tramp)) - int32_t(uintptr_t(t + k + 4));
        std::memcpy(t + k, &rel2, 4), k += 4;
        JumpTo(at, t);
    }
}

uint8_t* g_extendedDialogTrampoline = nullptr;
void __fastcall TrapExtendedDialog(const char* text, const uint8_t* resources, int x, int y, int timeout) {
    if (g_stand) {
        Dialog d;
        d.extended = true;
        d.text = text ? text : "";
        d.x = x, d.y = y, d.timeout = timeout;
        // VC6 vector<type_dialog_resource> (8-byte records: resource, qualifier): allocator, first, last, end.
        uint32_t first = 0, last = 0;
        std::memcpy(&first, resources + 4, 4);
        std::memcpy(&last, resources + 8, 4);
        for (uint32_t q = first; q && q < last; q += 8) d.rewards.push_back({int(U32(q)), int(U32(q + 4))});
        g_stand->image.dialogs.push_back(d);
    }
    ref::CallFast<void>(uint32_t(uintptr_t(g_extendedDialogTrampoline)), text, resources, x, y, timeout);
}

uint8_t* g_normalDialogTrampoline = nullptr;
int __fastcall TrapNormalDialog(const char* text, int type, int x, int y, int res1, int extra1, int res2, int extra2,
                                int special, int timeout, int res3, int extra3) {
    if (g_stand) {
        Dialog d;
        d.text = text ? text : "";
        d.type = type, d.x = x, d.y = y, d.res1 = res1, d.extra1 = extra1, d.res2 = res2, d.extra2 = extra2;
        d.special = special, d.timeout = timeout, d.res3 = res3, d.extra3 = extra3;
        g_stand->image.dialogs.push_back(d);
    }
    const int r = ref::CallFast<int>(uint32_t(uintptr_t(g_normalDialogTrampoline)), text, type, x, y, res1, extra1,
                                     res2, extra2, special, timeout, res3, extra3);
    if (g_stand) ImageEffect("dialog answer " + std::to_string(g_stand->ImageDialogReturn()));
    return r;
}

// advManager::animateMove(hero, direction, xInc, yInc) GOG 0x480380 (thiscall): the step recorded with the hero's
// id (+0x1a), g_completeDrawEnabled and the manager's m_drawCursor (+0x1ec), then the original.
std::string MoveRecord(int32_t hero, int32_t completeDrawEnabled, int32_t drawCursor) {
    return "hero " + std::to_string(hero) + " shown " + std::to_string(completeDrawEnabled) + " cursor " +
           std::to_string(drawCursor);
}
uint8_t* g_animateMoveTrampoline = nullptr;
void __fastcall TrapAnimateMove(uint8_t* adv, void*, const uint8_t* hero, int direction, int xInc, int yInc) {
    if (g_stand) {
        int32_t id = -1;
        if (hero) std::memcpy(&id, hero + 0x1a, 4);
        g_stand->image.moves.push_back(MoveRecord(id, int32_t(U32(kCompleteDrawEnabled)), adv ? adv[0x1ec] : -1));
    }
    ref::CallThis<void>(uint32_t(uintptr_t(g_animateMoveTrampoline)), adv, hero, direction, xInc, yInc);
}
void OurAnimateMove(int32_t hero, int32_t completeDrawEnabled, int32_t drawCursor) {
    if (g_stand) g_stand->ours.moves.push_back(MoveRecord(hero, completeDrawEnabled, drawCursor));
}

bool ImageQueueEmpty() {
    const uint8_t* in = reinterpret_cast<const uint8_t*>(uintptr_t(U32(kInputManager)));
    if (!in) return true;
    int32_t head, tail;
    std::memcpy(&head, in + 0x838, 4);
    std::memcpy(&tail, in + 0x83c, 4);
    return head == tail;
}

void DeliverImage(const Input& e) {
    if (e.x >= 0) g_imageMouseX = e.x, g_imageMouseY = e.y;
    g_imageQualifiers = e.qualifiers;
    const bool key = e.msg >= WM_KEYFIRST && e.msg <= WM_KEYLAST;
    ref::CallFast<int>(key ? kKeyboardHandler : kMouseHandler, static_cast<void*>(nullptr), e.msg, 0u, e.lParam);
}
void DeliverOurs(const Input& e) {
    app::App& a = *g_stand->app;
    if (e.x >= 0) a.platform.SetMouse(e.x, e.y);
    a.platform.qualifiers = e.qualifiers;
    a.platform.Feed(e.msg, e.lParam);
}

void Poll(Side& s, bool idleLoop, uint32_t site);

int TrapProcessMessage() {
    const uint32_t site = uint32_t(uintptr_t(_ReturnAddress()));
    bool idle = false;
    for (const Range& r : kIdleLoops)
        if (site >= r.at && site < r.at + r.size) idle = true;
    // executive::mainLoop runs the computers' turns too (advManager::main calls doAI for each one): it waits for input
    // only while g_currentPlayer (GOG 0x69ccb0) is a local human (playerData +0xe2 human, +0xe1 local).
    if (idle && site >= kIdleLoops[3].at && site < kIdleLoops[3].at + kIdleLoops[3].size) {
        const uint8_t* cp = reinterpret_cast<const uint8_t*>(uintptr_t(U32(0x69ccb0)));
        if (cp && !(cp[0xe2] && cp[0xe1])) idle = false;
    }
    if (g_stand) Poll(g_stand->image, idle, site);
    return 0;
}

LPVOID g_controller = nullptr;

void Finish(Side& s, const std::string& why) {
    s.finished = true;
    s.end = why;
    for (;;) SwitchToFiber(g_controller);
}

void Poll(Side& s, bool idleLoop, uint32_t site) {
    ++s.polls;
    const bool isImage = &s == &g_stand->image;
    if (!idleLoop) (isImage ? g_imageClock : g_ourClock).Tick();
    // H3_E2E_POLLS: each poll outside an idle loop recorded with the clock (the image's with its call site).
    static const bool tracePolls = std::getenv("H3_E2E_POLLS") != nullptr;
    if (tracePolls && !idleLoop) {
        char b[80];
        std::snprintf(b, sizeof b, "poll site %06x clock %u", site, (isImage ? g_imageClock : g_ourClock).time);
        s.calls.push_back(b);
    }
    auto deliver = [&] {
        while (!s.pending.empty()) {
            const Input e = s.pending.front();
            s.pending.pop_front();
            if (isImage) DeliverImage(e);
            else DeliverOurs(e);
        }
        s.emptyPolls = 0;
    };
    if (!s.pending.empty()) return deliver();
    if (!(isImage ? ImageQueueEmpty() : g_stand->app->input->head == g_stand->app->input->tail)) {
        s.emptyPolls = 0;
        return;
    }
    // Recorded: an input goes on to the game at its next wait, so the step is not over while one is kept.
    if (!isImage && g_stand->app->recorder && g_stand->app->recorder->Holds()) return;
    if (!idleLoop && ++s.emptyPolls < kExhaust) return;
    if (!idleLoop) s.calls.push_back("waiting outside an idle loop (site " + std::to_string(site) + ")");
    s.idleSite = site;
    s.waiting = true;
    SwitchToFiber(g_controller);
    s.waiting = false;
    s.emptyPolls = 0;
    if (!s.pending.empty()) deliver();
}

// --- the fibers ---

int ImageFault(EXCEPTION_POINTERS* e, std::string* why) {
    char b[160];
    std::snprintf(b, sizeof b, "fault %08lx at %08lx", e->ExceptionRecord->ExceptionCode,
                  e->ContextRecord->Eip);
    *why = b;
    const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(e->ContextRecord->Esp));
    const int words = StackWords(sp);
    int n = 0;
    for (int i = 0; i < words && n < 12; ++i) {
        if (sp[i] >= 0x401000 && sp[i] < 0x640000) {
            std::snprintf(b, sizeof b, " %08x", sp[i]);
            *why += b;
            ++n;
        }
    }
    return EXCEPTION_EXECUTE_HANDLER;
}
int RunImageGuarded(std::string* why) {
    __try {
        Say("earlySetup");
        if (!ref::CallFast<int>(kEarlySetup)) {
            *why = "earlySetup returned 0";
            return 0;
        }
        // appInit's initGraphics: g_initWin, the surface heroWindowManager::open references (800 x 600, 16 bits).
        uint8_t* w = G(kInitWin);
        const int32_t width = 800, height = 600, pitch = 1600;
        void* map = g_stand->image.screen.data();
        std::memcpy(w + 0x24, &width, 4);
        std::memcpy(w + 0x28, &height, 4);
        std::memcpy(w + 0x2c, &pitch, 4);
        std::memcpy(w + 0x30, &map, 4);
        // initGraphics' pixel format: RGB 565 (the masks and the resource manager's colour setup, as the DirectDraw
        // surface's format sets them).
        const uint32_t masks[3] = {0xf800, 0x07e0, 0x001f};
        std::memcpy(G(0x694d68), &masks[0], 4);
        std::memcpy(G(0x694d60), &masks[1], 4);
        std::memcpy(G(0x694d64), &masks[2], 4);
        ref::CallFast<void>(ref::Addr{0x55a8f0, 0}, masks[0], masks[1], masks[2]);
        // H3_E2E_WATCH=<offset>: the writers of the game object's dword at that offset (with H3_WATCH_WRITE set).
        if (const char* w = std::getenv("H3_E2E_WATCH")) WatchWrite(U32(kGame) + uint32_t(std::strtoul(w, nullptr, 0)));
        Say("oldmain");
        ref::CallCdecl<int>(kOldMain);
        *why = "oldmain returned";
        return 1;
    } __except (ImageFault(GetExceptionInformation(), why)) {
        return -1;
    }
}
void CALLBACK ImageFiber(void*) {
    std::string why;
    RunImageGuarded(&why);
    Finish(g_stand->image, why);
}

int OurFault(EXCEPTION_POINTERS* e, std::string* why) {
    char b[96];
    std::snprintf(b, sizeof b, "fault %08lx at %08lx (module offset %08x)", e->ExceptionRecord->ExceptionCode,
                  e->ContextRecord->Eip, unsigned(e->ContextRecord->Eip - uintptr_t(GetModuleHandleA(nullptr))));
    *why = b;
    return EXCEPTION_EXECUTE_HANDLER;
}
int RunAppCpp(std::string* why) {
    try {
        const int r = g_stand->app->Run();
        *why = "Run returned " + std::to_string(r);
    } catch (const app::QuitRequested&) {
        *why = "quit";
    } catch (const std::exception& e) {
        *why = std::string("exception: ") + e.what();
    }
    return 0;
}
int RunAppGuarded(std::string* why) {
    __try {
        return RunAppCpp(why);
    } __except (OurFault(GetExceptionInformation(), why)) {
        return -1;
    }
}
void CALLBACK OurFiber(void*) {
    std::string why;
    RunAppGuarded(&why);
    Finish(g_stand->ours, why);
}

}  // namespace

Stand* Current() { return g_stand; }
void FinishSide(Side& s, const std::string& why) { Finish(s, why); }

namespace {

// The open findings of parity P2 whose records are known to differ (re/notes/parity-p2.md, "Findings"): a record of
// `side` ("image": only the image makes it, "ours": only ours) that starts with `prefix`.
struct KnownEffect {
    const char* finding;
    const char* side;
    const char* prefix;
};
const KnownEffect kKnownEffects[] = {
    {nullptr, nullptr, nullptr},  // none open: every record is compared
};

bool Strict() {
    static const bool on = std::getenv("H3_E2E_STRICT") != nullptr;
    return on;
}

}  // namespace

std::string CompareHostEffects(const Side& image, const Side& ours, std::string* known) {
    std::string d;
    // The records each side makes that the other does not, by the open findings: left out (and counted).
    std::map<std::string, int> left;
    auto filter = [&](const std::vector<std::string>& v, const char* side) {
        std::vector<std::string> out;
        for (const std::string& e : v) {
            const KnownEffect* hit = nullptr;
            if (!Strict())
                for (const KnownEffect& k : kKnownEffects)
                    if (k.finding && std::strcmp(k.side, side) == 0 && e.rfind(k.prefix, 0) == 0) hit = &k;
            if (hit) {
                ++left[std::string(hit->finding) + " (" + side + ": " + e + ")"];
                continue;
            }
            out.push_back(e);
        }
        return out;
    };
    const std::vector<std::string> a = filter(image.effects, "image"), b = filter(ours.effects, "ours");
    if (a != b) {
        size_t i = 0;
        while (i < a.size() && i < b.size() && a[i] == b[i]) ++i;
        d = "host effects: image " + std::to_string(a.size()) + ", ours " + std::to_string(b.size()) +
            "; first difference at " + std::to_string(i) + ": image " + (i < a.size() ? a[i] : std::string("-")) +
            " / ours " + (i < b.size() ? b[i] : std::string("-"));
    }
    constexpr int kSpellSet = 3;  // its frames cycle with the clock: the set alone is compared
    if (!image.finished && !ours.finished &&
        (image.pointerSet != ours.pointerSet ||
         (image.pointerSet != kSpellSet && image.pointerFrame != ours.pointerFrame))) {
        const std::string p = "pointer: image set " + std::to_string(image.pointerSet) + " frame " +
                              std::to_string(image.pointerFrame) + ", ours set " + std::to_string(ours.pointerSet) +
                              " frame " + std::to_string(ours.pointerFrame);
        // (F6, fixed: the pointer is compared strictly - re/notes/parity-p2.md.)
        d += std::string(d.empty() ? "" : "; ") + p;
    }
    if (known) {
        known->clear();
        for (const auto& k : left) *known += (known->empty() ? "" : "; ") + k.first + (k.second > 1 ? " x" + std::to_string(k.second) : "");
    }
    return d;
}

std::string RefusalFailure(const Side& image, const Side& ours) {
    if (ours.refusals.empty()) return {};
    const bool imageFaulted = image.finished && (image.end.find("fault") != std::string::npos ||
                                                 image.end.find("exception") != std::string::npos ||
                                                 image.end.find("abort") != std::string::npos);
    if (imageFaulted) return {};
    return "refused (" + std::to_string(ours.refusals.size()) + "): " + ours.refusals.front();
}

std::vector<Input> Move(int x, int y) { return {{WM_MOUSEMOVE, long(MAKELPARAM(x, y)), x, y, 0}}; }
std::vector<Input> Click(int x, int y, bool right) {
    const long lp = long(MAKELPARAM(x, y));
    return {{WM_MOUSEMOVE, lp, x, y, 0},
            {unsigned(right ? WM_RBUTTONDOWN : WM_LBUTTONDOWN), lp, x, y, 0},
            {unsigned(right ? WM_RBUTTONUP : WM_LBUTTONUP), lp, x, y, 0}};
}
std::vector<Input> RightDown(int x, int y) {
    const long lp = long(MAKELPARAM(x, y));
    return {{WM_MOUSEMOVE, lp, x, y, 0}, {WM_RBUTTONDOWN, lp, x, y, 0}};
}
std::vector<Input> RightUp(int x, int y) { return {{WM_RBUTTONUP, long(MAKELPARAM(x, y)), x, y, 0}}; }
std::vector<Input> Key(int scanCode, int qualifiers) {
    const long lp = long(1 | (unsigned(scanCode) << 16));
    return {{WM_KEYDOWN, lp, -1, -1, qualifiers}, {WM_KEYUP, long(unsigned(lp) | 0xc0000000u), -1, -1, qualifiers}};
}

void Side::SetPointer(int frame, int set) {
    constexpr int kSameSet = -1, kSpellSet = 3;
    static const bool trace = std::getenv("H3_E2E_POINTER") != nullptr;  // each call into the side's calls
    if (trace) {
        char b[64];
        std::snprintf(b, sizeof b, "setPointer frame %d set %d", frame, set);
        calls.push_back(b);
    }
    if (set != kSameSet && set != pointerSet) {
        pointerSet = set;
        pointerFrame = -1;
    }
    if (frame < 0 || frame == pointerFrame) return;
    pointerFrame = pointerSet == kSpellSet ? 0 : frame;
}

std::string Dialog::Describe() const {
    if (extended) {
        std::string r;
        for (const auto& q : rewards) r += " " + std::to_string(q.first) + "/" + std::to_string(q.second);
        return "extended \"" + text + "\" at " + std::to_string(x) + "," + std::to_string(y) + " timeout " +
               std::to_string(timeout) + " rewards" + r;
    }
    char b[200];
    std::snprintf(b, sizeof b, "type %d at %d,%d icons %d/%d %d/%d special %d timeout %d third %d/%d", type, x, y, res1,
                  extra1, res2, extra2, special, timeout, res3, extra3);
    return "\"" + text + "\" " + b;
}
bool Dialog::operator==(const Dialog& o) const {
    return extended == o.extended && rewards == o.rewards && text == o.text && type == o.type && x == o.x && y == o.y && res1 == o.res1 && extra1 == o.extra1 &&
           res2 == o.res2 && extra2 == o.extra2 && special == o.special && timeout == o.timeout && res3 == o.res3 &&
           extra3 == o.extra3;
}

void SetAbBitmapPack(const std::string& path) { g_bitmapPack = path; }

Stand::Stand(const std::string& root) : root_(root) {
    g_stand = this;
    image.screen.assign(800 * 600, 0);
    if (ref::CurrentBuild() != ref::Build::Gog) {
        error_ = "GOG only";
        return;
    }
    g_gameDir = test::OriginalDir();
    for (char& c : g_gameDir)
        if (c == '/') c = '\\';
    char full[MAX_PATH];
    GetFullPathNameA(root.c_str(), MAX_PATH, full, nullptr);
    root_ = full;
    g_rootLower = Lower(root_);
    ok_ = true;
}

Stand::~Stand() {
    if (convertedThread_) ConvertFiberToThread();
    h3::adv::g_animateMoveObserver = nullptr;
    g_stand = nullptr;
}

uint8_t* Stand::ImageGame() const { return reinterpret_cast<uint8_t*>(uintptr_t(U32(kGame))); }
int Stand::ImageDialogReturn() const {
    const uint8_t* wm = reinterpret_cast<const uint8_t*>(uintptr_t(U32(kWindowManager)));
    int32_t v = 0;
    if (wm) std::memcpy(&v, wm + 0x38, 4);
    return v;
}
uint32_t Stand::ImageRandState() const {
    const uint8_t* ptd = ref::CallCdecl<const uint8_t*>(0x61d303u);
    uint32_t v = 0;
    if (ptd) std::memcpy(&v, ptd + 0x14, 4);
    return v;
}
int Stand::OursDialogReturn() const { return app && app->wm ? app->wm->dialogReturn : 0; }

bool Stand::Start() {
    if (!ok_) return false;
    // The image's process: its current directory is the stand's folder.
    SetCurrentDirectoryA(root_.c_str());
    // The registry and the desktop (as ours: an empty key, a fixed desktop), the clock (+7 ms a read).
    g_fake.cwd = root_;
    g_fake.bitsPerPixel = 32;
    g_fake.width = 1920;
    g_fake.height = 1080;
    // The same registry on both sides: the defaults a first run writes (our ReadPrefs over an empty key), with "First
    // Time" 0 - the first run plays the intro and times the Bink video (video is not cloned: the stand plays none, and
    // the image's benchmark divides by the frame rate of a video that did not play).
    {
        prefstand::FakeHost first;
        first.cwd = root_;
        h3::game::Prefs prefs;
        h3::Random rng;
        h3::game::ReadPrefs(prefs, first, rng);
        g_fake.keyExists = true;
        g_fake.values = first.values;
        g_fake.values["First Time"] = {REG_DWORD, {0, 0, 0, 0}};
        for (const auto& v : registryDwords) {
            const uint32_t d = v.second;
            g_fake.values[v.first] = {REG_DWORD, {uint8_t(d), uint8_t(d >> 8), uint8_t(d >> 16), uint8_t(d >> 24)}};
        }
    }
    prefstand::g_host = &g_fake;
    static prefstand::Hooks hooks;  // kept for the process
    struct Hook {
        const char* dll;
        const char* func;
        const void* to;
    };
    const Hook kHooks[] = {
        {"KERNEL32.dll", "CreateFileA", reinterpret_cast<const void*>(&HookCreateFile)},
        {"KERNEL32.dll", "GetFileAttributesA", reinterpret_cast<const void*>(&HookGetFileAttributes)},
        {"KERNEL32.dll", "FindFirstFileA", reinterpret_cast<const void*>(&HookFindFirstFile)},
        {"KERNEL32.dll", "DeleteFileA", reinterpret_cast<const void*>(&HookDeleteFile)},
        {"KERNEL32.dll", "GetDiskFreeSpaceA", reinterpret_cast<const void*>(&HookGetDiskFreeSpace)},
        {"KERNEL32.dll", "CreateEventA", reinterpret_cast<const void*>(&HookCreateEvent)},
        {"KERNEL32.dll", "CreateThread", reinterpret_cast<const void*>(&HookCreateThread)},
        {"KERNEL32.dll", "ExitProcess", reinterpret_cast<const void*>(&HookExitProcess)},
        {"USER32.dll", "GetKeyState", reinterpret_cast<const void*>(&HookGetKeyState)},
        {"USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&HookMessageBox)},
        {"USER32.dll", "LoadMenuA", reinterpret_cast<const void*>(&HookLoadMenu)},
        {"USER32.dll", "ShowCursor", reinterpret_cast<const void*>(&HookShowCursor)},
        // The campaign window pauses the playing Bink video itself (no video plays here: its handle is null).
        {"binkw32.dll", "_BinkPause@8", reinterpret_cast<const void*>(&FakeBinkPause)},
        // The campaign briefing's and lostGame's waits on the MP3 stream (no sound plays: 0, not playing).
        {"mss32.dll", "_AIL_stream_status@4", reinterpret_cast<const void*>(&FakeStreamStatus)},
        {"IFC20.dll", "??0CImmEnclosure@@QAE@XZ", reinterpret_cast<const void*>(&ImmEnclosureCtor)},
        {"IFC20.dll", "??1CImmEnclosure@@UAE@XZ", reinterpret_cast<const void*>(&ImmEnclosureDtor)},
        {"IFC20.dll", "?Initialize@CImmEnclosure@@QAEHPAVCImmDevice@@PBUtagRECT@@JJKKKKKKPAVCImmEffect@@JK@Z",
         reinterpret_cast<const void*>(&ImmEnclosureInitialize)},
    };
    for (const Hook& h : kHooks)
        if (!ref::HookImport(h.dll, h.func, h.to)) image.calls.push_back(std::string("no import ") + h.func);

    // The C++ initializers of the image (_cinit's second _initterm; the loader ran the C ones).
    if (Trace()) AddVectoredExceptionHandler(1, &TraceException);
    Say("initializers");
    for (uint32_t p = kXcBegin; p < kXcEnd; p += 4)
        if (const uint32_t fn = U32(p)) {
            if (Trace()) std::fprintf(stderr, "[e2e]  init %08x\n", fn);
            ref::CallCdecl<void>(fn);
        }
    Say("traps");

    // The traps.
    JumpTo(kShutDown, reinterpret_cast<const void*>(&TrapShutDown));
    JumpTo(kProcessMessage, reinterpret_cast<const void*>(&TrapProcessMessage));
    JumpTo(kRobAppBlit, reinterpret_cast<const void*>(&TrapBlit));
    Write(kPollSound, "\xC3", 1);
    Write(kSetNoDialogMenus, "\xC3", 1);
    JumpTo(kSetPointer, OnOwnStack(reinterpret_cast<const void*>(&TrapSetPointer), 2));
    Write(kHidePointer, "\xC3", 1);
    ReturnAt(kShowPointer, 0, 4);
    JumpTo(kMouseCoords, reinterpret_cast<const void*>(&TrapMouseCoords));
    // Video (smackmgr / binkmanager): nothing plays; videoOpen and videoPlay (0: not played) recorded.
    JumpTo(0x597570, OnOwnStack(reinterpret_cast<const void*>(&TrapVideoOpen), 6));
    JumpTo(0x5972d0, OnOwnStack(reinterpret_cast<const void*>(&TrapVideoPlay), 3));
    for (uint32_t a : {0x5976e0u, 0x597740u, 0x5977a0u, 0x597850u, 0x5975f0u, 0x5979d0u})
        ReturnAt(a, 0, 0);       // videoNextFrame, DrawCurrentFrame, Pause, Resume, Close, DrawRects
    JumpTo(0x597900, OnOwnStack(reinterpret_cast<const void*>(&TrapVideoRestart), 0));
    ReturnAt(0x597990, 0, 0);     // videoPlaying
    ReturnAt(0x597930, 0, 0);     // videoNeedsUpdate
    // The campaign scenarios' prologues and epilogues (TCampaignBrief::MapTextStruct::play 0x488fb0: the video, the
    // speech and the scrolling subtitles until they end or a click) run on both sides: h3_game plays them since
    // decomp-left71 (h3::ui::menu::PlayMapText). The video is trapped above (videoOpen leaves g_playingSmack empty),
    // the stream is not playing (AIL_stream_status) and the sound manager is not open (soundManager::open trapped):
    // the speech is loaded from the sound LOD and ignored by memorySample / getSampleInfo / stopSample, as our
    // headless App's host does (re/notes/e2e-case13.md).
    // h3_game draws text with the unsigned character index (HD.SoD's #67 / #68 fix, re/notes/fnt.md 6.3; App sets
    // Ui::signedFontIndex false): the image's DrawBoundedString gets the same MOVSX (0F BE) -> MOVZX (0F B6) as the
    // screens' stand gives it, or a line starting with some Cyrillic letters reads its margin before the font object
    // (the hot-seat case's Russian start message moved by a pixel).
    for (uint32_t eng : {0x4b534au, 0x4b53e6u}) {
        const uint32_t at = ref::GogOf(eng);
        if (cov::Byte(at - 1) == 0x0f && cov::Byte(at) == 0xbe) Write(at, "\xB6", 1);
    }
    // Sound (soundmgr): the calls are recorded.
    JumpTo(0x5997d0, OnOwnStack(reinterpret_cast<const void*>(&TrapSoundOpen), 1));  // soundManager::open
    JumpTo(0x59acb0, OnOwnStack(reinterpret_cast<const void*>(&TrapStartMp3), 3));
    JumpTo(0x599d90, OnOwnStack(reinterpret_cast<const void*>(&TrapStopAllSamples), 1));
    JumpTo(0x59b010, OnOwnStack(reinterpret_cast<const void*>(&TrapStopMp3), 0));
    JumpTo(0x59ac00, OnOwnStack(reinterpret_cast<const void*>(&TrapResumeStream), 0));
    JumpTo(0x59a210, OnOwnStack(reinterpret_cast<const void*>(&TrapMemorySample), 1));
    ReturnAt(0x59a7d0, 0, 0);     // serviceSounds
    JumpTo(0x59a590, OnOwnStack(reinterpret_cast<const void*>(&TrapLaunchSample), 1));
    JumpTo(0x59a470, OnOwnStack(reinterpret_cast<const void*>(&TrapLoadPlaySample), 0));
    {
        // H-4 (see TrapOpenWidgetStatus): push ecx; mov ecx, [esp+8]; mov edx, [esp+0xc]; call the trap on its own
        // stack; pop ecx; jmp widgetSetStatus.
        constexpr uint32_t kWidgetSetStatus = 0x5feed0, kOpenFrom = 0x462ec0, kOpenTo = 0x462f00;
        const void* rec = OnOwnStack(reinterpret_cast<const void*>(&TrapOpenWidgetStatus), 0);
        uint8_t* t = static_cast<uint8_t*>(VirtualAlloc(nullptr, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        size_t k = 0;
        for (uint8_t c : {0x51, 0x8B, 0x4C, 0x24, 0x08, 0x8B, 0x54, 0x24, 0x0C}) t[k++] = c;
        t[k++] = 0xE8;
        int32_t rel = int32_t(uintptr_t(rec)) - int32_t(uintptr_t(t + k + 4));
        std::memcpy(t + k, &rel, 4), k += 4;
        t[k++] = 0x59;
        t[k++] = 0xE9;
        rel = int32_t(kWidgetSetStatus) - int32_t(uintptr_t(t + k + 4));
        std::memcpy(t + k, &rel, 4), k += 4;
        int sites = 0;
        for (uint32_t at = kOpenFrom; at + 5 <= kOpenTo; ++at) {
            if (*G(at) != 0xE8 || at + 5 + U32(at + 1) != kWidgetSetStatus) continue;
            const int32_t to = int32_t(uintptr_t(t)) - int32_t(at + 5);
            Write(at + 1, &to, 4);
            ++sites;
        }
        if (sites != 2) {
            error_ = "combatManager::open's widgetSetStatus calls (" + std::to_string(sites) + " found)";
            return false;
        }
    }
    JumpTo(0x6198e0, reinterpret_cast<const void*>(&TrapTime));
    // The DirectPlay lobby.
    ReturnAt(0x555920, 0, 0);     // testIfLobbyLaunched
    // normalDialog and extendedDialog: recorded, then the original (through a trampoline).
    g_normalDialogTrampoline = Trampoline(kNormalDialog);
    g_extendedDialogTrampoline = Trampoline(kExtendedDialog);
    if (!g_normalDialogTrampoline || !g_extendedDialogTrampoline) {
        error_ = "the dialogs' prologues";
        return false;
    }
    JumpTo(kNormalDialog, reinterpret_cast<const void*>(&TrapNormalDialog));
    JumpTo(kExtendedDialog, reinterpret_cast<const void*>(&TrapExtendedDialog));
    // The heroes' steps: recorded, then the original (ours: the port's observer, set below).
    g_animateMoveTrampoline = Trampoline(kAnimateMove);
    if (!g_animateMoveTrampoline) {
        error_ = "animateMove's prologue";
        return false;
    }
    JumpTo(kAnimateMove, reinterpret_cast<const void*>(&TrapAnimateMove));
    if (const char* calls = std::getenv("H3_E2E_CALLS")) TraceCalls(calls);

    // Our side: h3_game's App, headless, the same folder for the maps, saves and generated maps.
    app::Options o;
    o.gameDir = g_gameDir;
    o.exePath = ref::ExePath();
    // Our writable folder: its own games and random_maps (the image writes into the stand's folder: a generated map
    // must not be found by the other side), the same maps.
    o.userDir = root_ + "\\ours";
    o.mapsDir = root_ + "\\maps";
    CreateDirectoryA(o.userDir.c_str(), nullptr);
    CreateDirectoryA((o.userDir + "\\games").c_str(), nullptr);
    CreateDirectoryA((o.userDir + "\\random_maps").c_str(), nullptr);
    o.headless = true;
    app = std::make_unique<app::App>(o);
    app->data.gog = true;
    if (!g_bitmapPack.empty()) h3::res::LodSet::pathOverride[2] = g_bitmapPack;  // h3ab_bmp.lod
    app->platform.clock = [] { return g_ourClock.Read(); };
    app->startupHost.clock = app->platform.clock;
    app->startupHost.fixedDesktop = true;
    app->timeSeconds = [] { return kStandTime; };
    app->getDiskFreeSpace = &HookGetDiskFreeSpace;  // the image's fixed drive (getAvailableDiskSpace GOG 0x50c7a0)
    // The image's pollSound is a bare `ret` here (the traps below): its colour cycling never runs, so ours is off too.
    app->colorCyclingEnabled = false;
    for (const auto& v : g_fake.values) app->startupHost.PresetValue(v.first.c_str(), v.second.type, v.second.data);
    app->platform.feeder = [this] { Poll(ours, app->ui.idlePoll, 0); };
    app->platform.presented = [this](int, int, int, int) {
        ++ours.blits;
        if (ours.blitAfterRunGamePending) {
            ours.blitAfterRunGamePending = false;
            if (onRunGame) onRunGame(ours, true);
        }
    };
    app->onRunGame = [this] {
        ++ours.runGames;
        ours.blitAfterRunGamePending = true;
        if (onRunGame) onRunGame(ours, false);
    };
    h3::adv::g_animateMoveObserver = &OurAnimateMove;
    app->onExtendedDialog = [this](const std::string& text, const std::vector<std::pair<int32_t, int32_t>>& rewards) {
        Dialog d;
        d.extended = true;
        d.text = text;
        d.x = d.y = -1;
        for (const auto& r : rewards) d.rewards.push_back({r.first, r.second});
        ours.dialogs.push_back(d);
    };
    app->onHostEffect = [this](const std::string& e) { ours.effects.push_back(e); };
    app->onSetPointer = [this](int frame, int set) { ours.SetPointer(frame, set); };
    app->onNormalDialogAnswer = [this](int32_t) { ours.effects.push_back("dialog answer " + std::to_string(OursDialogReturn())); };
    app->onLog = [this](const std::string& line) {
        if (line.find("not reproduced") != std::string::npos || line.find("refused") != std::string::npos)
            ours.refusals.push_back(line);
    };
    app->onNormalDialog = [this](const h3::ui::screens::NormalDialogArgs& a) {
        Dialog d;
        d.text = a.text;
        d.type = a.type, d.x = a.x, d.y = a.y, d.res1 = a.res1, d.extra1 = a.extra1, d.res2 = a.res2;
        d.extra2 = a.extra2, d.special = a.special, d.timeout = a.timeout, d.res3 = a.res3, d.extra3 = a.extra3;
        ours.dialogs.push_back(d);
    };

    // H3_E2E_RECORD=1: our side records its game all the while (Diff_E2ERecorded).
    if (const char* record = std::getenv("H3_E2E_RECORD"); record && *record == '1') app->StartRecorder(root_ + "\\ours\\recorded", false);

    controller_ = ConvertThreadToFiber(nullptr);
    if (!controller_) {
        controller_ = GetCurrentFiber();
    } else {
        convertedThread_ = true;
    }
    g_controller = controller_;
    image.fiber = CreateFiberEx(256 * 1024, 32 * 1024 * 1024, FIBER_FLAG_FLOAT_SWITCH, &ImageFiber, nullptr);
    ours.fiber = CreateFiberEx(256 * 1024, 32 * 1024 * 1024, FIBER_FLAG_FLOAT_SWITCH, &OurFiber, nullptr);
    if (!image.fiber || !ours.fiber) {
        error_ = "CreateFiberEx";
        return false;
    }
    Say("image");
    Run(image);
    if (Trace()) {
        const uint32_t wm = U32(kWindowManager);
        const uint32_t bm = wm ? U32(wm + 0x40) : 0;
        std::fprintf(stderr, "[e2e] wm %08x bitmap %08x map %08x (ours %p) initWin map %08x\n", wm, bm,
                     bm ? U32(bm + 0x30) : 0, static_cast<void*>(image.screen.data()), U32(kInitWin + 0x30));
    }
    Say("ours");
    Run(ours);
    Say("started");
    return true;
}

void Stand::Run(Side& s) {
    if (s.finished) return;
    SwitchToFiber(s.fiber);
}

// The files each side writes (saves, generated maps) get one fixed last-write time (the stand's time()): the lobby
// shows a save's time (DrawBasicMapInfo's "M/D/Y - H:MM"), and the two sides write their files at slightly different
// real moments, so a minute boundary between them changed a digit.
void PinFileTimes(const std::string& root) {
    const uint64_t t = (uint64_t(kStandTime) + 11644473600ull) * 10000000ull;  // the Unix time as a FILETIME
    const FILETIME ft{DWORD(t), DWORD(t >> 32)};
    for (const char* sub : {"\\games", "\\random_maps", "\\ours\\games", "\\ours\\random_maps"}) {
        const std::string dir = root + sub;
        WIN32_FIND_DATAA fd;
        HANDLE f = FindFirstFileA((dir + "\\*").c_str(), &fd);
        if (f == INVALID_HANDLE_VALUE) continue;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            if (fd.ftLastWriteTime.dwLowDateTime == ft.dwLowDateTime && fd.ftLastWriteTime.dwHighDateTime == ft.dwHighDateTime)
                continue;
            HANDLE h = CreateFileA((dir + "\\" + fd.cFileName).c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h == INVALID_HANDLE_VALUE) continue;
            SetFileTime(h, nullptr, nullptr, &ft);
            CloseHandle(h);
        } while (FindNextFileA(f, &fd));
        FindClose(f);
    }
}

void Stand::Step(const std::vector<Input>& in) {
    const uint32_t now = std::max(g_imageClock.time, g_ourClock.time) + kThinkMs;
    g_imageClock.time = g_ourClock.time = now;
    g_imageClock.reads = g_ourClock.reads = 0;
    Say("step");
    for (Side* s : {&image, &ours}) {
        s->dialogs.clear();
        s->calls.clear();
        s->moves.clear();
        s->effects.clear();
        s->refusals.clear();
        s->blits = 0;
        s->pending.assign(in.begin(), in.end());
        Run(*s);
        s->clock = (s == &image ? g_imageClock : g_ourClock).time;
    }
    PinFileTimes(root_);
}

}  // namespace e2emenu
