// The original running whole with its mods: see original_host.h.
#include "replay/original_host.h"

#include <windows.h>
#include <intrin.h>
#include <psapi.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <iterator>
#include <map>
#include <set>

#include "difftest/hd_stand.h"
#include "replay/memory_screen.h"

#pragma intrinsic(_ReturnAddress, _AddressOfReturnAddress)

namespace replay {

std::function<int(const std::string&)> onExit;

namespace {

// Addresses of the exe HD Mod regenerates (ENG HD).
constexpr uintptr_t kBase = 0x400000;
constexpr uint32_t kCodeEnd = 0x63a000, kImageEnd = 0x6ad000;
constexpr uint32_t kEntry = 0x61a884;           // WinMainCRTStartup (HD's DllMain puts its start-up before it)
constexpr uint32_t kPump = 0x4f8640;            // process1WindowsMessage
constexpr uint32_t kRand = 0x61842c, kSrand = 0x61841f, kGetPtd = 0x61d8c3;
constexpr uint32_t kSafeRandom = 0x50b3c0, kRandomEnd = 0x50c7e8, kRandom = 0x50c7c0;
constexpr uint32_t kSRand = 0x50c7b0, kSRandEnd = 0x50c7be;
constexpr uint32_t kWindowManager = 0x6992d0;
constexpr uint32_t kHoldRand = 0x14;            // _tiddata's _holdrand
// The loops that wait for the player: heroWindowManager::doDialog, doDialogDraw, doQuickView, executive::mainLoop.
struct Range {
    uint32_t at, size;
};
constexpr Range kIdleLoops[] = {{0x602ae0, 0x280}, {0x602d60, 0x2a0}, {0x603000, 0x188}, {0x4b0ba0, 0xf5}};
// Empty polls outside those loops after which the game is taken as waiting all the same (a loop of the mods).
constexpr uint64_t kExhaust = 400000;
constexpr uint32_t kStartSeconds = 1700000000;  // the test clock's date

Config g_config;
Driver* g_driver = nullptr;
std::string g_dir;  // lower case, with a backslash at the end
DWORD g_thread = 0;
HWND g_window = nullptr;
std::deque<Message> g_input;
int g_mouseX = 400, g_mouseY = 300, g_qualifiers = 0;
uint32_t g_heldKey = 0;
int g_character = -1;  // what the last key pressed types; -1: the recording does not say
uint32_t g_time = 0x100000, g_reads = 0;
uint64_t g_polls = 0, g_emptyPolls = 0;
uint32_t g_pollSite = 0;
bool g_inDriver = false;
bool g_traceDraws = true;
void* g_patcherInstance = nullptr;

bool GameThread() { return GetCurrentThreadId() == g_thread; }
void Say(const char* format, ...) {
    if (!g_config.trace) return;
    va_list a;
    va_start(a, format);
    std::fprintf(stderr, "[orig] ");
    std::vfprintf(stderr, format, a);
    std::fprintf(stderr, "\n");
    std::fflush(stderr);
    va_end(a);
}

void CheckOwnWrites();  // below, at HookVirtualProtect

uint32_t ReadClock() {
    if (GameThread() && !g_inDriver && ++g_reads >= g_config.readsPerMs) {
        g_reads = 0;
        ++g_time;
    }
    return g_time;
}

// --- the clock ---
DWORD WINAPI HookTimeGetTime() { return ReadClock(); }
DWORD WINAPI HookGetTickCount() { return ReadClock(); }
BOOL WINAPI HookCounter(LARGE_INTEGER* v) {
    v->QuadPart = int64_t(ReadClock()) * 1000;
    return TRUE;
}
BOOL WINAPI HookFrequency(LARGE_INTEGER* v) {
    v->QuadPart = 1000000;
    return TRUE;
}
void WINAPI HookSystemTimeAsFileTime(FILETIME* f) {
    const uint64_t t = (uint64_t(kStartSeconds) + 11644473600ull) * 10000000ull;
    f->dwLowDateTime = DWORD(t);
    f->dwHighDateTime = DWORD(t >> 32);
}
void WINAPI HookSystemTime(SYSTEMTIME* s) {
    FILETIME f;
    HookSystemTimeAsFileTime(&f);
    FileTimeToSystemTime(&f, s);
}
void WINAPI HookSleep(DWORD ms) {
    if (!GameThread()) {
        Sleep(ms);
        return;
    }
    if (ms != INFINITE) g_time += ms;
    Sleep(0);
}

// --- the input ---
int32_t LParamOf(const Message& m) { return m.lParam; }
void Deliver(const Message& m, MSG* out) {
    if (m.x >= 0) g_mouseX = m.x, g_mouseY = m.y;
    g_qualifiers = m.qualifiers;
    if (m.msg == WM_KEYDOWN) g_heldKey = m.wParam, g_character = m.character;
    if (m.msg == WM_KEYUP) g_heldKey = 0;
    out->hwnd = g_window;
    out->message = m.msg;
    out->wParam = m.wParam;
    out->lParam = LParamOf(m);
    out->time = g_time;
    out->pt = {g_mouseX, g_mouseY};
}
bool PlayersMessage(UINT m) {
    return (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST) || (m >= WM_KEYFIRST && m <= WM_KEYLAST) || m == WM_ACTIVATEAPP ||
           m == WM_ACTIVATE || m == WM_KILLFOCUS || m == WM_NCMOUSEMOVE || m == WM_MOUSELEAVE || m == WM_TIMER;
}

// The exe's code address the message pump was called from: the first return address on the stack that follows a call
// of process1WindowsMessage (the pump's own frames and the mods' bridges lie between).
uint32_t PumpCaller(const uint32_t* sp) {
    for (int i = 0; i < 600; ++i) {
        const uint32_t v = sp[i];
        if (v < 0x401005 || v >= kCodeEnd) continue;
        const uint8_t* c = reinterpret_cast<const uint8_t*>(uintptr_t(v - 5));
        if (c[0] != 0xE8) continue;
        int32_t rel;
        std::memcpy(&rel, c + 1, 4);
        if (v + uint32_t(rel) == kPump) return v;
    }
    return 0;
}
bool WaitsAt(uint32_t site) {
    for (const Range& r : kIdleLoops)
        if (site >= r.at && site < r.at + r.size) return true;
    return false;
}

void InstallTrace();
void PrintStack(const uint32_t* sp);

// A poll that finds nothing: the clock moves, the driver acts.
void EmptyPoll(const uint32_t* sp) {
    if (g_inDriver) return;
    ++g_polls;
    g_reads = 0;
    g_time += g_config.msPerPoll;
    g_pollSite = PumpCaller(sp);
    const bool waits = WaitsAt(g_pollSite) || ++g_emptyPolls > kExhaust;
    g_inDriver = true;
    if (waits) {
        g_emptyPolls = 0;
        CheckOwnWrites();
        g_driver->OnWait();
    } else {
        g_driver->OnPoll();
    }
    g_inDriver = false;
}

BOOL WINAPI HookPeekMessage(LPMSG m, HWND w, UINT lo, UINT hi, UINT remove) {
    if (!GameThread()) return PeekMessageA(m, w, lo, hi, remove);
    const auto fits = [&](UINT msg) { return (!lo && !hi) || (msg >= lo && msg <= hi); };
    if (!g_input.empty() && fits(g_input.front().msg)) {
        Deliver(g_input.front(), m);
        if (remove & PM_REMOVE) g_input.pop_front();
        return TRUE;
    }
    while (PeekMessageA(m, w, lo, hi, PM_REMOVE)) {
        if (m->message == WM_QUIT || !PlayersMessage(m->message)) {
            if (!(remove & PM_REMOVE)) PostThreadMessageA(g_thread, m->message, m->wParam, m->lParam);
            return TRUE;
        }
    }
    EmptyPoll(reinterpret_cast<const uint32_t*>(_AddressOfReturnAddress()));
    if (!g_input.empty() && fits(g_input.front().msg)) {
        Deliver(g_input.front(), m);
        if (remove & PM_REMOVE) g_input.pop_front();
        return TRUE;
    }
    return FALSE;
}
BOOL WINAPI HookGetMessage(LPMSG m, HWND w, UINT lo, UINT hi) {
    if (!GameThread()) return GetMessageA(m, w, lo, hi);
    while (!HookPeekMessage(m, w, lo, hi, PM_REMOVE)) {
    }
    return m->message != WM_QUIT;
}
BOOL WINAPI HookGetCursorPos(LPPOINT p) {
    p->x = g_mouseX, p->y = g_mouseY;
    if (g_window) ClientToScreen(g_window, p);
    return TRUE;
}
BOOL WINAPI HookSetCursorPos(int, int) { return TRUE; }
BOOL WINAPI HookClipCursor(const RECT*) { return TRUE; }
SHORT WINAPI HookGetKeyState(int vk) {
    const int q = g_qualifiers;
    const bool down = (vk == VK_CONTROL && (q & 4)) || (vk == VK_MENU && (q & 0x20)) || (vk == VK_SHIFT && (q & 1)) || (vk == 'A' && (q & 0x100)) ||
                      (g_heldKey && uint32_t(vk) == g_heldKey);
    return down ? SHORT(0x8000) : 0;
}
// HD's text box asks user32 for the character by the layout. Its DLL is packed and finds the function by itself, so the
// function's entry is led here (this process only). A recording that does not say what the key typed: as the layout has it.
int WINAPI HookToAscii(UINT vk, UINT scan, const BYTE* state, LPWORD out, UINT flags) {
    if (g_character < 0) return ToAsciiEx(vk, scan, state, out, flags, GetKeyboardLayout(0));
    if (g_character) *out = WORD(g_character);
    return g_character ? 1 : 0;
}
void RedirectToAscii() {
    const auto entry = reinterpret_cast<uint8_t*>(GetProcAddress(GetModuleHandleA("user32.dll"), "ToAscii"));
    DWORD old = 0;
    if (!entry || !VirtualProtect(entry, 5, PAGE_EXECUTE_READWRITE, &old)) return;
    const uint32_t rel = uint32_t(uintptr_t(&HookToAscii)) - uint32_t(uintptr_t(entry)) - 5;
    entry[0] = 0xe9;  // jmp rel32
    std::memcpy(entry + 1, &rel, sizeof rel);
    VirtualProtect(entry, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), entry, 5);
}

// --- the window ---
HWND WINAPI HookCreateWindow(DWORD ex, LPCSTR cls, LPCSTR name, DWORD style, int x, int y, int w, int h, HWND parent,
                             HMENU menu, HINSTANCE inst, LPVOID arg) {
    const bool top = !parent && !(style & WS_CHILD);
    const HWND r = CreateWindowExA(ex & ~DWORD(WS_EX_TOPMOST), cls, name, top ? style & ~DWORD(WS_VISIBLE) : style, x, y,
                                   w, h, parent, menu, inst, arg);
    Say("CreateWindowExA class %s name \"%s\" %d x %d: %p", IS_INTRESOURCE(cls) ? "(atom)" : cls, name ? name : "", w, h,
        static_cast<void*>(r));
    if (top && !g_window && GameThread()) {
        g_window = r;
        InstallTrace();
        RedirectToAscii();
    }
    return r;
}
BOOL WINAPI HookShowWindow(HWND, int) { return TRUE; }
BOOL WINAPI HookSetForeground(HWND) { return TRUE; }
HWND WINAPI HookForeground() { return g_window; }
BOOL WINAPI HookSetWindowPos(HWND w, HWND after, int x, int y, int cx, int cy, UINT flags) {
    if (after == HWND_TOPMOST || after == HWND_TOP) after = HWND_BOTTOM;
    return SetWindowPos(w, after, x, y, cx, cy, (flags & ~UINT(SWP_SHOWWINDOW)) | SWP_NOACTIVATE);
}
LONG WINAPI HookSetWindowLong(HWND w, int index, LONG v) {
    if (index == GWL_STYLE && w == g_window) v &= ~LONG(WS_VISIBLE);
    return SetWindowLongA(w, index, v);
}
UINT_PTR WINAPI HookSetTimer(HWND, UINT_PTR id, UINT ms, TIMERPROC) {
    Say("SetTimer %u ms refused", ms);
    return id ? id : 1;
}
BOOL WINAPI HookKillTimer(HWND, UINT_PTR) { return TRUE; }
LONG WINAPI HookChangeDisplay(DEVMODEA*, DWORD) { return DISP_CHANGE_SUCCESSFUL; }

// --- the process ---
std::string g_commandLine = "Heroes3.exe <#sod_en>";
LPSTR WINAPI HookCommandLine() { return &g_commandLine[0]; }
HMODULE WINAPI HookModuleHandle(LPCSTR name) {
    return name ? GetModuleHandleA(name) : reinterpret_cast<HMODULE>(kBase);
}
DWORD WINAPI HookModuleFileName(HMODULE m, LPSTR out, DWORD size) {
    if (m && m != reinterpret_cast<HMODULE>(kBase)) return GetModuleFileNameA(m, out, size);
    const std::string p = g_config.dir + "\\Heroes3.exe";
    if (!size) return 0;
    std::strncpy(out, p.c_str(), size);
    out[size - 1] = 0;
    return DWORD(std::strlen(out));
}
// The image lies in private memory here, for which Windows refuses the copy-on-write protections SoD_SP's installers
// ask for (they then skip their writes): the ordinary ones do the same on a mapped exe.
// SoD_SP installs them while its DLL is being loaded, before its imports can be replaced: kernel32's entry itself is led
// here (RedirectVirtualProtect).
using VirtualProtectFn = BOOL(WINAPI*)(LPVOID, SIZE_T, DWORD, PDWORD);
VirtualProtectFn g_virtualProtect = &VirtualProtect;  // KernelBase's own once redirected
BOOL WINAPI HookVirtualProtect(LPVOID at, SIZE_T n, DWORD protect, PDWORD old) {
    if (protect == PAGE_EXECUTE_WRITECOPY) protect = PAGE_EXECUTE_READWRITE;
    if (protect == PAGE_WRITECOPY) protect = PAGE_READWRITE;
    return g_virtualProtect(at, n, protect, old);
}
void RedirectVirtualProtect() {
    if (g_virtualProtect != &VirtualProtect) return;
    const auto entry = reinterpret_cast<uint8_t*>(GetProcAddress(GetModuleHandleA("kernel32.dll"), "VirtualProtect"));
    const auto real = reinterpret_cast<VirtualProtectFn>(GetProcAddress(GetModuleHandleA("kernelbase.dll"), "VirtualProtect"));
    if (!entry || !real || reinterpret_cast<uint8_t*>(real) == entry) return;
    DWORD old = 0;
    if (!real(entry, 5, PAGE_EXECUTE_READWRITE, &old)) return;
    const uint32_t rel = uint32_t(uintptr_t(&HookVirtualProtect)) - uint32_t(uintptr_t(entry)) - 5;
    entry[0] = 0xe9;  // jmp rel32
    std::memcpy(entry + 1, &rel, sizeof rel);
    real(entry, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), entry, 5);
    g_virtualProtect = real;
}
// AIMagicMirror's roll (SoD_SP.dll 0x1000b0c0, its call of the DLL's own rand at +0xb190): the DLL seeds that generator
// from the clock. Here, as in our game (mod::SodSpRandFollowsGame), the roll starts from the game generator's state.
constexpr uint32_t kMirrorRandCall = 0xb190, kSodSpRand = 0x4132a;
constexpr uint32_t kMirrorRedrawFrom = 0x7fbc;  // the caller draws again from here on
uint32_t& HoldRand();
uint32_t __cdecl MirrorRand() {
    static uint32_t state = 0;
    static bool again = false;
    if (!again) state = HoldRand();
    state = state * 214013u + 2531011u;
    const uint32_t value = state >> 16 & 0x7fff;
    again = value >= kMirrorRedrawFrom;
    return value;
}
void RedirectMirrorRand() {
    const HMODULE dll = GetModuleHandleA("SoD_SP.dll");
    if (!dll) return;
    const auto call = reinterpret_cast<uint8_t*>(dll) + kMirrorRandCall;
    const auto relative = [&](uintptr_t to) { return uint32_t(to) - uint32_t(uintptr_t(call)) - 5; };
    uint32_t to;
    std::memcpy(&to, call + 1, sizeof to);
    if (call[0] != 0xe8 || to != relative(uintptr_t(dll) + kSodSpRand)) {
        std::fprintf(stderr, "[orig] SoD_SP's mirror roll is not where expected: it stays random\n");
        return;
    }
    DWORD old = 0;
    if (!g_virtualProtect(call, 5, PAGE_EXECUTE_READWRITE, &old)) return;
    to = relative(uintptr_t(&MirrorRand));
    std::memcpy(call + 1, &to, sizeof to);
    g_virtualProtect(call, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), call, 5);
}
// SoD_SP's own writes into the exe (re/patchmap/sodsp_direct_writes.csv) are in force: the jump at keepAttack 0x46593e
// (FixTurretBug) stands for them. Told once a run when they are not: the game would then differ from the real one.
void CheckOwnWrites() {
    static bool told = false;
    if (told) return;
    RedirectMirrorRand();
    told = true;
    constexpr uint32_t kTowerStubSite = 0x46593e;
    if (GetModuleHandleA("SoD_SP.dll") && *reinterpret_cast<const uint8_t*>(uintptr_t(kTowerStubSite)) != 0xe9)
        std::fprintf(stderr, "[orig] SoD_SP's own writes into the exe are missing\n");
}
void WINAPI HookExitProcess(UINT code) { EndRun("ExitProcess " + std::to_string(code)); }
BOOL WINAPI HookTerminateProcess(HANDLE h, UINT code) {
    if (h == GetCurrentProcess() || GetProcessId(h) == GetCurrentProcessId()) {
        PrintStack(reinterpret_cast<const uint32_t*>(_AddressOfReturnAddress()));
        EndRun("TerminateProcess " + std::to_string(code));
    }
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}
BOOL WINAPI HookDiskFree(LPCSTR, LPDWORD spc, LPDWORD bps, LPDWORD free, LPDWORD total) {
    if (spc) *spc = 8;
    if (bps) *bps = 512;
    if (free) *free = 0x7ffff;
    if (total) *total = 0xfffff;
    return TRUE;
}

// A file is written only under the run's own folder.
bool WritesOutside(const char* name, DWORD access, DWORD disposition) {
    const bool writes = (access & (GENERIC_WRITE | GENERIC_ALL | FILE_WRITE_DATA | FILE_APPEND_DATA)) ||
                        (disposition != OPEN_EXISTING && disposition != 0);
    if (!writes || !name) return false;
    char full[MAX_PATH * 2] = {};
    if (!GetFullPathNameA(name, sizeof full, full, nullptr)) return true;
    if (std::strncmp(full, "\\\\.\\", 4) == 0) return false;  // a device
    return _strnicmp(full, g_dir.c_str(), g_dir.size()) != 0;
}
HANDLE WINAPI HookCreateFile(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD flags,
                             HANDLE tmpl) {
    if (WritesOutside(name, access, disp)) {
        std::fprintf(stderr, "[orig] write outside the run's folder refused: %s\n", name);
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    const HANDLE h = CreateFileA(name, access, share, sa, disp, flags, tmpl);
    Say("CreateFileA %s%s", name ? name : "", h == INVALID_HANDLE_VALUE ? " (failed)" : "");
    return h;
}
BOOL WINAPI HookDeleteFile(LPCSTR name) {
    if (WritesOutside(name, GENERIC_WRITE, 0)) {
        std::fprintf(stderr, "[orig] deletion outside the run's folder refused: %s\n", name);
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return DeleteFileA(name);
}
// The registry is not the run's: nothing is written there (HD keeps the game's values in its ini).
LONG WINAPI HookRegSetValue(HKEY, LPCSTR name, DWORD, DWORD, const BYTE*, DWORD) {
    Say("RegSetValueExA %s refused", name ? name : "");
    return ERROR_SUCCESS;
}

// --- sound and video: no driver, no video ---
int __stdcall NoOpen2(void*, uint32_t) { return 0; }
int __stdcall NoOpen3(void*, uint32_t, uint32_t) { return 0; }
int __stdcall NoWaveOut(void* driver, void*, int, void*) {
    if (driver) *static_cast<void**>(driver) = nullptr;
    return 1;  // a multimedia error: no driver
}

struct Hook {
    const char* name;
    const void* to;
};
#define H3_HOOK(name, to) {name, reinterpret_cast<const void*>(&to)}
HMODULE WINAPI HookLoadLibraryA(LPCSTR name);
HMODULE WINAPI HookLoadLibraryW(LPCWSTR name);
HMODULE WINAPI HookLoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags);
HMODULE WINAPI HookLoadLibraryExW(LPCWSTR name, HANDLE file, DWORD flags);
FARPROC WINAPI HookGetProcAddress(HMODULE m, LPCSTR name);

const Hook kHooks[] = {
    H3_HOOK("timeGetTime", HookTimeGetTime), H3_HOOK("GetTickCount", HookGetTickCount),
    H3_HOOK("QueryPerformanceCounter", HookCounter), H3_HOOK("QueryPerformanceFrequency", HookFrequency),
    H3_HOOK("GetSystemTimeAsFileTime", HookSystemTimeAsFileTime), H3_HOOK("GetSystemTime", HookSystemTime),
    H3_HOOK("GetLocalTime", HookSystemTime), H3_HOOK("Sleep", HookSleep), H3_HOOK("PeekMessageA", HookPeekMessage),
    H3_HOOK("GetMessageA", HookGetMessage), H3_HOOK("GetCursorPos", HookGetCursorPos),
    H3_HOOK("SetCursorPos", HookSetCursorPos), H3_HOOK("ClipCursor", HookClipCursor),
    H3_HOOK("GetKeyState", HookGetKeyState), H3_HOOK("GetAsyncKeyState", HookGetKeyState),
    H3_HOOK("CreateWindowExA", HookCreateWindow), H3_HOOK("ShowWindow", HookShowWindow),
    H3_HOOK("SetForegroundWindow", HookSetForeground), H3_HOOK("GetForegroundWindow", HookForeground),
    H3_HOOK("GetActiveWindow", HookForeground), H3_HOOK("GetFocus", HookForeground),
    H3_HOOK("SetWindowPos", HookSetWindowPos), H3_HOOK("SetWindowLongA", HookSetWindowLong),
    H3_HOOK("SetTimer", HookSetTimer), H3_HOOK("KillTimer", HookKillTimer),
    H3_HOOK("ChangeDisplaySettingsA", HookChangeDisplay), H3_HOOK("GetCommandLineA", HookCommandLine),
    H3_HOOK("GetModuleHandleA", HookModuleHandle), H3_HOOK("GetModuleFileNameA", HookModuleFileName),
    H3_HOOK("VirtualProtect", HookVirtualProtect), H3_HOOK("ExitProcess", HookExitProcess),
    H3_HOOK("TerminateProcess", HookTerminateProcess), H3_HOOK("GetDiskFreeSpaceA", HookDiskFree),
    H3_HOOK("CreateFileA", HookCreateFile), H3_HOOK("DeleteFileA", HookDeleteFile),
    H3_HOOK("RegSetValueExA", HookRegSetValue), H3_HOOK("LoadLibraryA", HookLoadLibraryA),
    H3_HOOK("LoadLibraryW", HookLoadLibraryW), H3_HOOK("LoadLibraryExA", HookLoadLibraryExA),
    H3_HOOK("LoadLibraryExW", HookLoadLibraryExW), H3_HOOK("GetProcAddress", HookGetProcAddress),
    H3_HOOK("_SmackOpen@12", NoOpen3), H3_HOOK("_BinkOpen@8", NoOpen2), H3_HOOK("_AIL_waveOutOpen@16", NoWaveOut),
    H3_HOOK("DirectDrawCreate", MemoryDirectDrawCreate), H3_HOOK("GetDeviceCaps", MemoryDeviceCaps),
};
const void* HookOf(const char* name) {
    for (const Hook& h : kHooks)
        if (std::strcmp(h.name, name) == 0) return h.to;
    return nullptr;
}

// Our functions into a module's import table.
int PatchImports(uint8_t* base) {
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    int n = 0;
    if (!dir.VirtualAddress) return n;
    for (auto imp = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); imp->Name; ++imp) {
        if (!imp->OriginalFirstThunk) continue;
        auto names = reinterpret_cast<const IMAGE_THUNK_DATA32*>(base + imp->OriginalFirstThunk);
        auto iat = reinterpret_cast<IMAGE_THUNK_DATA32*>(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++iat) {
            if (IMAGE_SNAP_BY_ORDINAL32(names->u1.Ordinal)) continue;
            const char* fn = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name;
            const void* to = HookOf(fn);
            if (!to || iat->u1.Function == uint32_t(uintptr_t(to))) continue;
            DWORD old = 0;
            VirtualProtect(&iat->u1.Function, 4, PAGE_READWRITE, &old);
            iat->u1.Function = uint32_t(uintptr_t(to));
            VirtualProtect(&iat->u1.Function, 4, old, &old);
            ++n;
        }
    }
    return n;
}

std::map<HMODULE, std::string> g_modules;  // the run folder's DLLs, patched
std::vector<HMODULE> g_moduleOrder;
void PatchModules() {
    HMODULE list[512];
    DWORD bytes = 0;
    if (!EnumProcessModules(GetCurrentProcess(), list, sizeof list, &bytes)) return;
    for (DWORD i = 0; i < bytes / sizeof(HMODULE); ++i) {
        if (g_modules.count(list[i])) continue;
        char path[MAX_PATH] = {};
        GetModuleFileNameA(list[i], path, MAX_PATH);
        const bool ours = _strnicmp(path, g_dir.c_str(), g_dir.size()) == 0;
        const char* name = std::strrchr(path, '\\');
        g_modules[list[i]] = ours ? (name ? name + 1 : path) : "";
        if (!ours) continue;
        g_moduleOrder.push_back(list[i]);
        const int n = PatchImports(reinterpret_cast<uint8_t*>(list[i]));
        Say("module %s at %p: %d imports replaced", path, static_cast<void*>(list[i]), n);
    }
}
HMODULE WINAPI HookLoadLibraryA(LPCSTR name) {
    RedirectVirtualProtect();
    const HMODULE m = LoadLibraryA(name);
    PatchModules();
    return m;
}
HMODULE WINAPI HookLoadLibraryW(LPCWSTR name) {
    RedirectVirtualProtect();
    const HMODULE m = LoadLibraryW(name);
    PatchModules();
    return m;
}
HMODULE WINAPI HookLoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags) {
    RedirectVirtualProtect();
    const HMODULE m = LoadLibraryExA(name, file, flags);
    PatchModules();
    return m;
}
HMODULE WINAPI HookLoadLibraryExW(LPCWSTR name, HANDLE file, DWORD flags) {
    RedirectVirtualProtect();
    const HMODULE m = LoadLibraryExW(name, file, flags);
    PatchModules();
    return m;
}
FARPROC WINAPI HookGetProcAddress(HMODULE m, LPCSTR name) {
    const FARPROC p = GetProcAddress(m, name);
    if (!p || IS_INTRESOURCE(name) || m == reinterpret_cast<HMODULE>(kBase)) return p;
    const auto it = g_modules.find(m);
    if (it != g_modules.end() && !it->second.empty()) return p;  // a DLL of the game asking another
    if (const void* to = HookOf(name)) return reinterpret_cast<FARPROC>(const_cast<void*>(to));
    return p;
}

// --- the generator ---
uint32_t SiteOf(uint32_t ret) {
    const uint32_t at = ret - 5;
    if (at >= kBase && at < kImageEnd) return at;
    HMODULE m = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(uintptr_t(at)), &m))
        for (size_t i = 0; i < g_moduleOrder.size(); ++i)
            if (g_moduleOrder[i] == m) return uint32_t(i + 1) << 24 | (at - uint32_t(uintptr_t(m)));
    return 0;  // a bridge of the patcher
}
struct Registers {
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax;
};
uint32_t& HoldRand() {
    return *reinterpret_cast<uint32_t*>(uintptr_t(reinterpret_cast<uint32_t(__cdecl*)()>(uintptr_t(kGetPtd))()) + kHoldRand);
}
void Note(const Draw& d) {
    if (!g_traceDraws || !GameThread() || g_inDriver) return;
    g_inDriver = true;
    g_driver->OnDraw(d);
    g_inDriver = false;
}
// The mods' chain at rand and srand (HD+ and SoD_SP choose the generator there), or the CRT's own code: called first.
void* g_randHook = nullptr;
void* g_srandHook = nullptr;
uint32_t DefaultOf(const void* hook) {  // HiHook::GetDefaultFunc
    uint32_t f;
    std::memcpy(&f, static_cast<const uint8_t*>(hook) + 0x20, 4);
    return f;
}
// The calls of random and rand (ENG) that only choose what is shown or heard and that the frame rate, the settings or the
// player's waiting repeat (re/notes/paragon-replay.md has the proof of each). HD+ knows most of them too (h3/mod/hdplus.h).
constexpr uint32_t kShownSites[] = {
    0x50b3df,                                          // safeRandom: cycleCombatScreen's idle animations
    0x4798ac, 0x47847d, 0x4789db, 0x478b4f, 0x478c59,  // resetCycleTimers and its copies in processMoveThenAttack and
    0x478d2b, 0x478e77, 0x478feb, 0x4794a6,            // processNextAction: when each stack fidgets next
    0x4eb256, 0x4eb3cc,                                // iconWidget::nextRandomFrame, nextRandomSiegeEngineFrame
    0x462c3a, 0x5998f8,                                // the battle's music; setMusicVolume
    0x5a570c, 0x5a5788, 0x5a61f2, 0x5a6262, 0x5a6283, 0x5a62aa,  // the bolts' shapes
};
bool g_split = false;
uint32_t g_shownState = 1;

// H3_REPLAY_STACK_AT=<state>[,<state>...]: the draws (by the generator's state after them, as in draws.txt) whose
// callers are printed.
void PrintStack(const uint32_t* sp);
bool StackWanted(uint32_t state) {
    static const std::vector<uint32_t> wanted = [] {
        std::vector<uint32_t> all;
        const char* text = std::getenv("H3_REPLAY_STACK_AT");
        while (text && *text) {
            char* end = nullptr;
            all.push_back(uint32_t(std::strtoul(text, &end, 16)));
            text = *end == ',' ? end + 1 : nullptr;
        }
        return all;
    }();
    return !wanted.empty() && std::find(wanted.begin(), wanted.end(), state) != wanted.end();
}

void __cdecl RandBody(Registers* r) {
    Draw d;
    const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(r->esp));
    if (sp[0] >= kRandom && sp[0] < kRandomEnd) {  // random: push esi, push edi; the bounds in EDI and ESI
        d.ranged = true;
        d.lo = int32_t(r->edi);
        d.hi = int32_t(r->esi);
        d.site = SiteOf(sp[3]);
    } else {
        d.site = SiteOf(sp[0]);
    }
    const uint32_t before = HoldRand();
    if (g_split && std::find(std::begin(kShownSites), std::end(kShownSites), d.site) != std::end(kShownSites)) {
        g_shownState = g_shownState * 214013u + 2531011u;
        d.value = g_shownState >> 16 & 0x7fff;
    } else {
        d.value = reinterpret_cast<uint32_t(__cdecl*)()>(uintptr_t(DefaultOf(g_randHook)))();
    }
    d.state = HoldRand();
    d.other = d.state == before;
    r->eax = d.value;
    if (StackWanted(d.state)) {
        std::fprintf(stderr, "[orig] stack of the draw %08x at %s\n", d.state, SiteName(d.site).c_str());
        PrintStack(sp);
    }
    Note(d);
}
void __cdecl SrandBody(Registers* r) {
    const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(r->esp));
    reinterpret_cast<void(__cdecl*)(uint32_t)>(uintptr_t(DefaultOf(g_srandHook)))(sp[1]);
    Draw d;
    d.seed = true;
    d.value = sp[1];
    d.state = HoldRand();
    d.other = d.state != sp[1];
    d.site = SiteOf(sp[0] >= kSRand && sp[0] < kSRandEnd ? sp[2] : sp[0]);
    Note(d);
}
__declspec(naked) void RandEntry() {
    __asm {
        pushad
        push esp
        call RandBody
        add esp, 4
        popad
        ret
    }
}
__declspec(naked) void SrandEntry() {
    __asm {
        pushad
        push esp
        call SrandBody
        add esp, 4
        popad
        ret
    }
}
void InstallTrace() {
    // PatcherInstance::WriteHiHook (vtable +0x1c): address, SPLICE_ (1), DIRECT_ (0), CDECL_ (3), function.
    using WriteHiHook = void*(__stdcall*)(void*, uint32_t, int, int, int, const void*);
    const auto write = reinterpret_cast<WriteHiHook>((*reinterpret_cast<void***>(g_patcherInstance))[7]);
    for (uint32_t at : {kRand, kSrand}) {
        const uint8_t* p = reinterpret_cast<const uint8_t*>(uintptr_t(at));
        if (*p != 0xE9) continue;
        int32_t rel;
        std::memcpy(&rel, p + 1, 4);
        const uint8_t* bridge = p + 5 + rel;
        std::string bytes;
        for (int i = 0; i < 40; ++i) {
            char b[4];
            std::snprintf(b, sizeof b, " %02x", bridge[i]);
            bytes += b;
        }
        Say("0x%x is hooked by a mod, bridge:%s", at, bytes.c_str());
    }
    g_randHook = write(g_patcherInstance, kRand, 1, 0, 3, reinterpret_cast<const void*>(&RandEntry));
    g_srandHook = write(g_patcherInstance, kSrand, 1, 0, 3, reinterpret_cast<const void*>(&SrandEntry));
    if (!g_randHook || !g_srandHook) EndRun("the generator cannot be traced");
}

// --- hooks of the exe's functions, through the mods' own patcher ---
struct HookContext {
    uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi, returnAddress;
};
int __stdcall Entered(void* hook, HookContext* c) {
    uint32_t at;
    std::memcpy(&at, static_cast<const uint8_t*>(hook) + 4, 4);
    if (GameThread() && !g_inDriver) {
        g_inDriver = true;
        g_driver->OnEnter(at, c->ecx, c->edx, reinterpret_cast<const uint32_t*>(uintptr_t(c->esp)));
        g_inDriver = false;
    }
    return 1;  // EXEC_DEFAULT
}

// --- the start ---
std::string ExePath() { return g_config.dir + "\\_HD3_Data\\Heroes3.exe"; }

bool MapExe(std::string& err) {
    std::ifstream f(ExePath(), std::ios::binary);
    std::vector<uint8_t> file((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (file.size() < 0x1000) {
        err = "cannot read " + ExePath();
        return false;
    }
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(file.data() + reinterpret_cast<const IMAGE_DOS_HEADER*>(file.data())->e_lfanew);
    uint8_t* base = static_cast<uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(kBase), nt->OptionalHeader.SizeOfImage,
                                                       MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (base != reinterpret_cast<uint8_t*>(kBase)) {
        err = "0x400000 is not free";
        return false;
    }
    std::memcpy(base, file.data(), nt->OptionalHeader.SizeOfHeaders);
    auto s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++s) {
        const uint32_t n = s->Misc.VirtualSize ? std::min(s->SizeOfRawData, s->Misc.VirtualSize) : s->SizeOfRawData;
        if (n) std::memcpy(base + s->VirtualAddress, file.data() + s->PointerToRawData, n);
    }
    return true;
}

// The exe's imports; `only`: just this DLL's, from `from`.
bool BindImports(const char* only, HMODULE from, std::string& err) {
    uint8_t* base = reinterpret_cast<uint8_t*>(kBase);
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); imp->Name; ++imp) {
        const char* dll = reinterpret_cast<const char*>(base + imp->Name);
        const bool hd3 = _stricmp(dll, "_HD3_.dll") == 0;
        if (only ? _stricmp(dll, only) != 0 : hd3) continue;
        HMODULE m = from;
        if (!only) {
            const std::string beside = g_config.dir + "\\" + dll;
            m = GetFileAttributesA(beside.c_str()) != INVALID_FILE_ATTRIBUTES
                    ? LoadLibraryExA(beside.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH)
                    : LoadLibraryExA(dll, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        }
        if (!m) {
            err = std::string("cannot load ") + dll + ": " + std::to_string(GetLastError());
            return false;
        }
        auto names = reinterpret_cast<const IMAGE_THUNK_DATA32*>(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto iat = reinterpret_cast<IMAGE_THUNK_DATA32*>(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++iat) {
            const bool ordinal = IMAGE_SNAP_BY_ORDINAL32(names->u1.Ordinal);
            const char* fn = ordinal ? MAKEINTRESOURCEA(IMAGE_ORDINAL32(names->u1.Ordinal))
                                     : reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name;
            const void* to = ordinal ? nullptr : HookOf(fn);
            const FARPROC p = to ? reinterpret_cast<FARPROC>(const_cast<void*>(to)) : GetProcAddress(m, fn);
            if (!p) {
                err = std::string("no ") + dll + "!" + (ordinal ? "#" + std::to_string(IMAGE_ORDINAL32(names->u1.Ordinal)) : fn);
                return false;
            }
            iat->u1.Function = uint32_t(uintptr_t(p));
        }
    }
    return true;
}

// The return addresses on the stack: of the exe and of the mods' DLLs.
void PrintStack(const uint32_t* sp) {
    std::fprintf(stderr, "[orig]   returns:");
    for (int i = 0, n = 0; i < 3000 && n < 30 && !IsBadReadPtr(sp + i, 4); ++i) {
        const uint32_t v = sp[i];
        if (v < 0x401005 || v > 0x7fff0000 || IsBadReadPtr(reinterpret_cast<const void*>(uintptr_t(v - 7)), 8)) continue;
        const uint8_t* c = reinterpret_cast<const uint8_t*>(uintptr_t(v));
        if (c[-5] != 0xE8 && !(c[-2] == 0xFF && (c[-1] & 0x38) == 0x10) && !(c[-6] == 0xFF && c[-5] == 0x15)) continue;
        const uint32_t site = SiteOf(v);
        if (site) std::fprintf(stderr, " %s", SiteName(site).c_str()), ++n;
    }
    std::fprintf(stderr, "\n");
    std::fflush(stderr);
}

LONG CALLBACK TraceFault(EXCEPTION_POINTERS* e) {
    const DWORD code = e->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != EXCEPTION_ILLEGAL_INSTRUCTION &&
        code != EXCEPTION_STACK_OVERFLOW)
        return EXCEPTION_CONTINUE_SEARCH;
    static int shown = 0;
    static bool busy = false;
    if (busy || shown++ > 20) return EXCEPTION_CONTINUE_SEARCH;
    busy = true;
    std::fprintf(stderr, "[orig] exception %08lx at %s, address %08x\n", code, SiteName(SiteOf(e->ContextRecord->Eip + 5)).c_str(),
                 e->ExceptionRecord->NumberParameters > 1 ? unsigned(e->ExceptionRecord->ExceptionInformation[1]) : 0u);
    PrintStack(reinterpret_cast<const uint32_t*>(uintptr_t(e->ContextRecord->Esp)));
    busy = false;
    return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

std::string SiteName(uint32_t site) {
    char b[80];
    const uint32_t module = site >> 24;
    if (module && module <= g_moduleOrder.size() && site >= kImageEnd)
        std::snprintf(b, sizeof b, "%s+0x%x", g_modules[g_moduleOrder[module - 1]].c_str(), site & 0xffffff);
    else
        std::snprintf(b, sizeof b, "0x%x", site);
    return b;
}

void Feed(const Message& m) { g_input.push_back(m); }
void ReleaseKeys() { g_qualifiers = 0; }
size_t Pending() { return g_input.size(); }
uint32_t Clock() { return g_time; }
void AdvanceClock(uint32_t ms) { g_time += ms; }
uint64_t Polls() { return g_polls; }
uint32_t PollSite() { return g_pollSite; }
uint32_t RandState() { return HoldRand(); }
void SetSeed(uint32_t seed) { HoldRand() = seed; }
// H3_REPLAY_NO_SPLIT: the counter-test, all draws from the game's generator as in the original.
void SplitShown(uint32_t seed) { g_split = !std::getenv("H3_REPLAY_NO_SPLIT"), g_shownState = seed; }

void EndRun(const std::string& why) {
    static bool ending = false;
    int code = 0;
    if (!ending) {
        ending = true;
        if (onExit) code = onExit(why);
    }
    std::fflush(nullptr);
    TerminateProcess(GetCurrentProcess(), UINT(code));
    for (;;) {
    }
}

bool Watch(uint32_t address) {
    if (!g_patcherInstance) return false;
    using WriteLoHook = void*(__stdcall*)(void*, uint32_t, const void*);
    return reinterpret_cast<WriteLoHook>((*reinterpret_cast<void***>(g_patcherInstance))[6])(
               g_patcherInstance, address, reinterpret_cast<const void*>(&Entered)) != nullptr;
}

bool SaveScreen(const std::string& path) {
    const uint8_t* wm = *reinterpret_cast<uint8_t* const*>(uintptr_t(kWindowManager));
    if (!wm) return false;
    const uint8_t* pcx = *reinterpret_cast<uint8_t* const*>(wm + 0x40);  // heroWindowManager's bitmap
    if (!pcx) return false;
    int32_t w, h, pitch;
    const uint8_t* bits;
    std::memcpy(&w, pcx + 0x24, 4);
    std::memcpy(&h, pcx + 0x28, 4);
    std::memcpy(&pitch, pcx + 0x2c, 4);
    std::memcpy(&bits, pcx + 0x30, 4);
    if (w <= 0 || h <= 0 || !bits) return false;
    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{};
    const int row = (w * 3 + 3) & ~3;
    fh.bfType = 0x4d42;
    fh.bfOffBits = sizeof fh + sizeof ih;
    fh.bfSize = fh.bfOffBits + DWORD(row * h);
    ih.biSize = sizeof ih;
    ih.biWidth = w;
    ih.biHeight = h;
    ih.biPlanes = 1;
    ih.biBitCount = 24;
    std::vector<uint8_t> out(size_t(row) * size_t(h));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint16_t p;
            std::memcpy(&p, bits + y * pitch + x * 2, 2);
            uint8_t* q = &out[size_t(h - 1 - y) * size_t(row) + size_t(x) * 3];
            q[0] = uint8_t((p & 31) << 3), q[1] = uint8_t((p >> 5 & 63) << 2), q[2] = uint8_t((p >> 11) << 3);
        }
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(&fh), sizeof fh);
    f.write(reinterpret_cast<const char*>(&ih), sizeof ih);
    f.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));
    return bool(f);
}

bool RunOriginal(const Config& c, Driver& driver, std::string& err) {
    g_config = c;
    char full[MAX_PATH] = {};
    GetFullPathNameA(c.dir.c_str(), MAX_PATH, full, nullptr);
    g_config.dir = full;
    g_dir = g_config.dir + "\\";
    g_driver = &driver;
    g_thread = GetCurrentThreadId();
    hd::InstallSafetyHooks();
    AddVectoredExceptionHandler(1, &TraceFault);
    if (!SetCurrentDirectoryA(g_config.dir.c_str())) {
        err = "cannot enter " + g_config.dir;
        return false;
    }
    SetDllDirectoryA(g_config.dir.c_str());
    if (!MapExe(err) || !BindImports(nullptr, nullptr, err)) return false;
    // _HD3_'s DllMain starts HD only when the exe's imports from it are bound: from a mapping that runs no code first.
    const std::string hd3 = g_config.dir + "\\_HD3_.dll";
    HMODULE probe = LoadLibraryExA(hd3.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
    if (!probe) {
        err = "cannot map " + hd3;
        return false;
    }
    if (!BindImports("_HD3_.dll", probe, err)) return false;
    FreeLibrary(probe);
    HMODULE patcherDll = LoadLibraryA((g_config.dir + "\\patcher_x86.dll").c_str());
    PatchModules();
    using GetPatcher = void*(__stdcall*)();
    const auto get = patcherDll ? reinterpret_cast<GetPatcher>(GetProcAddress(patcherDll, "_GetPatcherX86@0")) : nullptr;
    void* patcher = get ? get() : nullptr;
    if (!patcher) {
        err = "no patcher_x86";
        return false;
    }
    using CreateInstance = void*(__stdcall*)(void*, const char*);
    g_patcherInstance = reinterpret_cast<CreateInstance>((*reinterpret_cast<void***>(patcher))[0])(patcher, "H3.Replay");
    HMODULE m = LoadLibraryA(hd3.c_str());
    if (!m) {
        err = "cannot load " + hd3 + ": " + std::to_string(GetLastError());
        return false;
    }
    PatchModules();
    if (!BindImports("_HD3_.dll", m, err)) return false;
    Say("the exe's entry point");
    reinterpret_cast<void(__cdecl*)()>(uintptr_t(kEntry))();
    err = "the entry point returned";
    return false;
}

}  // namespace replay
