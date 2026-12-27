#include <windows.h>
#include <intrin.h>
#include <tlhelp32.h>
#include <psapi.h>

#include <crtdbg.h>

#include <algorithm>
#include <cctype>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "difftest/coverage.h"
#include "difftest/e2e_human.h"
#include "difftest/leak_trace.h"
#include "difftest/whole_compare.h"
#include "h3/core/refusal.h"
#include "h3/game/spells.h"
#include "h3/game/town_past.h"
#include "h3/res/exe_image.h"
#include "difftest/ref_image.h"
#include "difftest/rng_trace.h"
#include "difftest/ui_stand.h"
#include "h3/res/loader.h"
#include "h3/res/def.h"
#include "test.h"

// h3_difftest [--gog|--rus|--eng] [--list|--stdin] [filter]: compares the implementation with the game exe's functions
// on the same inputs. --gog (default): the reference, the original English HEROES3.EXE (H3_GOG_EXE, by default
// Reference\GOG_Complete\Heroes3_GOG_Complete.exe); --rus: the second reference Original\Heroes3.exe; --eng: the exe HD
// Mod regenerates (Original\_HD3_Data\Heroes3.exe).
// --list prints the selected tests' names and exits; --stdin runs the tests named on standard input, one per line
// (tools/scripts/run_suite.py feeds its workers this way).
namespace sbhcheck {
void Install();
}  // namespace sbhcheck
namespace redzone {
int CheckAll(const char* where);
}  // namespace redzone

namespace {

// H3_WATCHDOG=<seconds>: a hung run's diagnosis. After the delay (and then every delay again) the main thread is
// suspended and its EIP and the stack's words that point into the image (0x401000..0x700000) or into this program are
// printed to stderr.
HANDLE g_mainThread = nullptr;
DWORD WINAPI Watchdog(LPVOID param) {
    const DWORD ms = DWORD(reinterpret_cast<uintptr_t>(param)) * 1000;
    for (;;) {
        Sleep(ms);
        if (SuspendThread(g_mainThread) == DWORD(-1)) continue;
        CONTEXT c{};
        c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        if (GetThreadContext(g_mainThread, &c)) {
            std::fprintf(stderr, "[watchdog] eip %08lx esp %08lx ebp %08lx\n", c.Eip, c.Esp, c.Ebp);
            std::fprintf(stderr, "[watchdog] eax %08lx ebx %08lx ecx %08lx edx %08lx esi %08lx edi %08lx\n", c.Eax,
                         c.Ebx, c.Ecx, c.Edx, c.Esi, c.Edi);
            const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(c.Esp));
            MEMORY_BASIC_INFORMATION mbi{};
            if (VirtualQuery(sp, &mbi, sizeof mbi)) {
                const uint32_t* end = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize);
                int shown = 0;
                for (const uint32_t* q = sp; q < end && shown < 400; ++q) {
                    const uint32_t v = *q;
                    if ((v >= 0x401000 && v < 0x700000) || (v >= 0x20001000 && v < 0x21000000)) {
                        std::fprintf(stderr, "[watchdog]   +%04x %08x\n", unsigned((q - sp) * 4), v);
                        ++shown;
                    }
                }
            }
            std::fflush(stderr);
        }
        ResumeThread(g_mainThread);
    }
}

// H3_WATCH_WRITE: a hardware breakpoint on writes of a dword (WatchWrite), the writers' EIP printed to stderr.
LONG CALLBACK WriteHandler(EXCEPTION_POINTERS* e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP) return EXCEPTION_CONTINUE_SEARCH;
    if (!(e->ContextRecord->Dr6 & 1)) return EXCEPTION_CONTINUE_SEARCH;
    std::fprintf(stderr, "[watch] write at eip %08lx (ret %08x)\n", e->ContextRecord->Eip,
                 *reinterpret_cast<const uint32_t*>(uintptr_t(e->ContextRecord->Ebp + 4)));
    e->ContextRecord->Dr6 = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}
struct WatchArgs {
    HANDLE thread;
    uint32_t address;
};
DWORD WINAPI SetWatch(LPVOID p) {
    const WatchArgs* a = static_cast<const WatchArgs*>(p);
    SuspendThread(a->thread);
    CONTEXT c{};
    c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    GetThreadContext(a->thread, &c);
    c.Dr0 = a->address;
    c.Dr7 = a->address ? (1 | (1u << 16) | (3u << 18)) : 0;  // L0, write, 4 bytes
    SetThreadContext(a->thread, &c);
    ResumeThread(a->thread);
    return 0;
}

// The process's memory (a 32-bit process without /LARGEADDRESSAWARE: 2 GB of address space): private bytes, the free
// address space and its largest block. An image allocation that fails throws (its STL's _Nomemory) and ends in the
// image's terminate() -> abort().
std::string MemoryState() {
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof pmc;
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof pmc);
    size_t freeTotal = 0, freeLargest = 0;
    MEMORY_BASIC_INFORMATION m{};
    for (uintptr_t a = 0x10000; a < 0x80000000u && VirtualQuery(reinterpret_cast<void*>(a), &m, sizeof m);
         a = uintptr_t(m.BaseAddress) + m.RegionSize) {
        if (m.State == MEM_FREE) {
            freeTotal += m.RegionSize;
            freeLargest = (std::max)(freeLargest, size_t(m.RegionSize));
        }
        if (m.RegionSize == 0) break;
    }
    char buf[160];
    std::snprintf(buf, sizeof buf, "private %zu MB, free %zu MB, largest free block %zu MB; heaps (committed MB):",
                  size_t(pmc.PrivateUsage >> 20), freeTotal >> 20, freeLargest >> 20);
    std::string out = buf;
    // Each heap's committed bytes (ours is the process heap, the image's CRT made its own).
    HANDLE heaps[16];
    const DWORD n = (std::min)(GetProcessHeaps(16, heaps), DWORD(16));
    for (DWORD i = 0; i < n; ++i) {
        HEAP_SUMMARY hs{};
        hs.cb = sizeof hs;
        if (!HeapSummary(heaps[i], 0, &hs)) continue;
        std::snprintf(buf, sizeof buf, " %s%zu", heaps[i] == GetProcessHeap() ? "ours " : "", size_t(hs.cbCommitted >> 20));
        out += buf;
    }
    return out;
}

// No dialog of our own CRT or of Windows may appear (the image's MessageBoxA is hooked by the stands): abort() and
// std::terminate print the running test to stderr and exit with code 3; the CRT's reports go to stderr.
[[noreturn]] void Die(const char* why) {
    const char* name = test::Current().name;
    std::fprintf(stderr, "[fatal] %s in %s (%s)\n", why, name ? name : "(no test)", MemoryState().c_str());
    std::fflush(stderr);
    std::fflush(stdout);
    cov::Flush();
    TerminateProcess(GetCurrentProcess(), 3);
    for (;;) {
    }
}
void OnAbort(int) { Die("abort()"); }
void OnTerminate() { Die("std::terminate"); }
void NoDialogs() {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    std::signal(SIGABRT, &OnAbort);
    std::set_terminate(&OnTerminate);
}

// The image's own statically linked CRT (MSVC 6) finds MessageBoxA through GetProcAddress, past the import hooks:
// its abort and _amsg_exit end the run like ours, its __crtMessageBoxA only prints (GOG addresses).
constexpr uint32_t kImageAbort = 0x624966, kImageAmsgExit = 0x61a3bc, kImageCrtMessageBox = 0x625caa;
// The image's abort (its terminate() on an uncaught C++ exception, e.g. on hacked data) ends the real game like a
// fault does: raised as a structured exception, so a guarded image call reports it as the original's crash and the
// run goes on. Outside a guard it reaches CrashFilter, which ends the run as before.
constexpr DWORD kImageAbortException = 0xE0AB0001;
void __cdecl ImageAbort() {
    // The image's caller (the abort entry is jumped to, so the return address is the image's call site).
    std::fprintf(stderr, "[image abort] called from 0x%08x in %s (%s)\n", unsigned(uintptr_t(_ReturnAddress())),
                 test::Current().name ? test::Current().name : "?", MemoryState().c_str());
    std::fflush(stderr);
    RaiseException(kImageAbortException, EXCEPTION_NONCONTINUABLE, 0, nullptr);
    Die("the image's abort() continued past its exception");
}
void __cdecl ImageAmsgExit(int code) {
    char why[64];
    std::snprintf(why, sizeof why, "the image's _amsg_exit(%d)", code);
    Die(why);
}
int __cdecl ImageCrtMessageBox(const char* text, const char* caption, unsigned) {
    std::fprintf(stderr, "[image crt] %s: %s\n", caption ? caption : "", text ? text : "");
    std::fflush(stderr);
    return IDOK;
}
void JumpTo(uint32_t from, const void* to) {
    uint8_t* p = reinterpret_cast<uint8_t*>(uintptr_t(from));
    DWORD old = 0;
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    p[0] = 0xE9;
    const int32_t rel = int32_t(uintptr_t(to)) - int32_t(from + 5);
    std::memcpy(p + 1, &rel, 4);
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
}
void SilenceImageCrt() {
    JumpTo(kImageAbort, reinterpret_cast<const void*>(&ImageAbort));
    JumpTo(kImageAmsgExit, reinterpret_cast<const void*>(&ImageAmsgExit));
    JumpTo(kImageCrtMessageBox, reinterpret_cast<const void*>(&ImageCrtMessageBox));
}

}  // namespace

// H3_ABORT_PROBE=2: the image's abort() itself.
TEST(Zz_ImageAbortProbe) {
    if (!std::getenv("H3_ABORT_PROBE") || std::string(std::getenv("H3_ABORT_PROBE")) != "2") SKIP("H3_ABORT_PROBE != 2");
    ref::CallCdecl<void>(kImageAbort);
}

// H3_ABORT_PROBE=1: checks that an abort ends the run without a dialog (exit code 3, the test named on stderr).
TEST(Zz_AbortProbe) {
    if (!std::getenv("H3_ABORT_PROBE")) SKIP("H3_ABORT_PROBE not set");
    std::abort();
}

// Used by tests while hunting a stray write (H3_WATCH_WRITE set): 0 clears it.
void WatchWrite(uint32_t address) {
    if (!std::getenv("H3_WATCH_WRITE")) return;
    static bool installed = false;
    if (!installed) AddVectoredExceptionHandler(1, &WriteHandler);
    installed = true;
    HANDLE self = nullptr;
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &self, 0, FALSE, DUPLICATE_SAME_ACCESS);
    WatchArgs a{self, address};
    HANDLE t = CreateThread(nullptr, 0, &SetWatch, &a, 0, nullptr);
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
    CloseHandle(self);
}

namespace {

// A crash outside the tests' guards: its code and address (and a few return addresses) to stderr before the process
// ends.
LONG WINAPI CrashFilter(EXCEPTION_POINTERS* e) {
    std::fprintf(stderr, "[crash] exception %08lx at eip %08lx esp %08lx\n", e->ExceptionRecord->ExceptionCode,
                 e->ContextRecord->Eip, e->ContextRecord->Esp);
    cov::Flush();
    const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(e->ContextRecord->Esp));
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(sp, &mbi, sizeof mbi)) {
        const uint32_t* end = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize);
        int shown = 0;
        for (const uint32_t* q = sp; q < end && shown < 24; ++q)
            if ((*q >= 0x401000 && *q < 0x700000) || (*q >= 0x20001000 && *q < 0x21000000)) {
                std::fprintf(stderr, "[crash]   +%04x %08x\n", unsigned((q - sp) * 4), *q);
                ++shown;
            }
    }
    std::fflush(stderr);
    return EXCEPTION_CONTINUE_SEARCH;
}

// H3_LOG_EXCEPTIONS: every first-chance exception's code and address (a crash the filter above cannot report).
// IsBadReadPtr below probes with a fault of its own: that fault comes back here, and a nested report would probe again
// (an endless recursion until the stack ran out - a silent death of the run, 2026-11-28). Nested exceptions are passed.
thread_local bool t_inLogException = false;
void ReportException(EXCEPTION_POINTERS* e);
LONG CALLBACK LogException(EXCEPTION_POINTERS* e) {
    if (t_inLogException) return EXCEPTION_CONTINUE_SEARCH;
    t_inLogException = true;
    ReportException(e);
    t_inLogException = false;
    return EXCEPTION_CONTINUE_SEARCH;
}
void ReportException(EXCEPTION_POINTERS* e) {
    std::fprintf(stderr, "[exception] %08lx at eip %08lx esp %08lx\n", e->ExceptionRecord->ExceptionCode,
                 e->ContextRecord->Eip, e->ContextRecord->Esp);
    // A C++ throw from the image (0xe06d7363 raised by its _CxxThrowException): the image's code addresses on the
    // stack above esp, the first ones are the thrower's return addresses (GOG addresses).
    if (e->ExceptionRecord->ExceptionCode == 0xe06d7363) {
        const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(e->ContextRecord->Esp));
        std::fprintf(stderr, "  image return addresses:");
        int shown = 0;
        for (int i = 0; i < 512 && shown < 12; ++i) {
            uint32_t v = 0;
            __try {
                v = sp[i];
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                break;
            }
            if (v >= 0x401000 && v < 0x640000) {
                std::fprintf(stderr, " %08x", v);
                ++shown;
            }
        }
        std::fprintf(stderr, "\n");
    }
    HMODULE m = nullptr;  // the module of the faulting address and the offset in it (our own code is relocated)
    char name[MAX_PATH] = "";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(uintptr_t(e->ContextRecord->Eip)), &m) &&
        GetModuleFileNameA(m, name, MAX_PATH))
        std::fprintf(stderr, "[exception] in %s +0x%lx\n", name, unsigned long(e->ContextRecord->Eip - uintptr_t(m)));
    if (!IsBadReadPtr(reinterpret_cast<const void*>(uintptr_t(e->ContextRecord->Esp)), 16)) {  // a call into nowhere
        const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(e->ContextRecord->Esp));
        std::fprintf(stderr, "[exception] stack %08x %08x %08x %08x\n", sp[0], sp[1], sp[2], sp[3]);
    }
    uint32_t ebp = e->ContextRecord->Ebp;  // the callers by the frame chain (the image's functions keep frames)
    for (int k = 0; k < 10 && ebp && !IsBadReadPtr(reinterpret_cast<const void*>(uintptr_t(ebp)), 8); ++k) {
        const uint32_t* f = reinterpret_cast<const uint32_t*>(uintptr_t(ebp));
        std::fprintf(stderr, "[exception] frame %d: return %08x\n", k, f[1]);
        ebp = f[0];
    }
    std::fflush(stderr);
}

// Always on, the last vectored handler: a fault whose EIP is in the image and that no handler before took
// (throwcatch::CallGuarded's is first). With the image's SEH frames on the stack the dispatcher refuses them and the
// process ends without CrashFilter's report - this line on stderr is then all that is left of it. A fault one of our
// own __try blocks catches (an image function called straight from one) is reported too; at most 20 lines.
// Whether the dispatcher meets an SEH frame of the image before one that can take the fault: it refuses the image's,
// and the fault is then fatal wherever its EIP is (our code called back from the image). Our frames are passed over
// (most are C++ unwinding frames, which leave a fault alone); a system DLL's frame is taken to handle it (IsBadReadPtr).
bool ImageFrameFirst() {
    const uintptr_t self = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    const uint32_t* rec = reinterpret_cast<const uint32_t*>(uintptr_t(__readfsdword(0)));
    for (int k = 0; k < 256 && rec && uintptr_t(rec) != 0xFFFFFFFF; ++k) {
        uint32_t handler = 0, next = 0;
        __try {
            next = rec[0];
            handler = rec[1];
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
        if (handler >= 0x401000 && handler < 0x700000) return true;
        if (handler < self || handler >= self + 0x4000000) return false;
        rec = reinterpret_cast<const uint32_t*>(uintptr_t(next));
    }
    return false;
}
LONG CALLBACK ReportImageFault(EXCEPTION_POINTERS* e) {
    // At most 20 reports per test (it was 20 per process: an earlier test's caught faults used them up, and a later
    // test that died in the image - whose SEH frames the OS refuses, so the crash filter never runs - left no trace).
    static int reported = 0;
    static const char* reportedIn = nullptr;
    if (test::Current().name != reportedIn) {
        reportedIn = test::Current().name;
        reported = 0;
    }
    const DWORD code = e->ExceptionRecord->ExceptionCode;
    const uint32_t eip = e->ContextRecord->Eip;
    if (code == 0xE06D7363 || code == 0x80000003 || code == 0x80000004 || reported >= 20 || t_inLogException)
        return EXCEPTION_CONTINUE_SEARCH;
    const bool inImage = eip >= 0x401000 && eip < 0x700000;
    t_inLogException = true;
    if (!inImage && !ImageFrameFirst()) {
        t_inLogException = false;
        return EXCEPTION_CONTINUE_SEARCH;
    }
    ++reported;
    std::fprintf(stderr, "[image fault] %08lx at eip %08x%s esp %08lx in %s; return addresses:", code, eip,
                 inImage ? "" : " (outside the image, under its SEH frames)", e->ContextRecord->Esp,
                 test::Current().name ? test::Current().name : "?");
    uint32_t ebp = e->ContextRecord->Ebp;
    for (int k = 0; k < 12 && ebp; ++k) {
        uint32_t next = 0, ret = 0;
        __try {
            next = reinterpret_cast<const uint32_t*>(uintptr_t(ebp))[0];
            ret = reinterpret_cast<const uint32_t*>(uintptr_t(ebp))[1];
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            break;
        }
        std::fprintf(stderr, " %08x", ret);
        if (next <= ebp) break;
        ebp = next;
    }
    const CONTEXT* c = e->ContextRecord;
    std::fprintf(stderr, "\n[image fault]   eax %08lx ebx %08lx ecx %08lx edx %08lx esi %08lx edi %08lx ebp %08lx\n", c->Eax,
                 c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp);
    // H3_FAULT_PEEK=<address>,<address>...: the dwords there (addresses as they are, GOG), and the 32 dwords on top
    // of the stack (a probe for what an earlier step left behind).
    if (const char* peek = std::getenv("H3_FAULT_PEEK")) {
        std::fprintf(stderr, "[image fault]   peek:");
        for (const char* p = peek; *p;) {
            char* end = nullptr;
            const uint32_t at = uint32_t(std::strtoul(p, &end, 16));
            if (end == p) break;
            uint32_t v = 0;
            __try {
                v = *reinterpret_cast<const uint32_t*>(uintptr_t(at));
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                v = 0xdeaddead;
            }
            std::fprintf(stderr, " [%08x]=%08x", at, v);
            p = *end == ',' ? end + 1 : end;
        }
        std::fprintf(stderr, "\n[image fault]   stack:");
        for (int k = 0; k < 32; ++k) {
            uint32_t v = 0;
            __try {
                v = reinterpret_cast<const uint32_t*>(uintptr_t(c->Esp))[k];
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                break;
            }
            std::fprintf(stderr, " %08x", v);
        }
        std::fprintf(stderr, "\n");
    }
    std::fflush(stderr);
    t_inLogException = false;
    return EXCEPTION_CONTINUE_SEARCH;
}

void StartWatchdog() {
    SetUnhandledExceptionFilter(&CrashFilter);
    AddVectoredExceptionHandler(0, &ReportImageFault);
    if (std::getenv("H3_LOG_EXCEPTIONS")) AddVectoredExceptionHandler(1, &LogException);
    const char* e = std::getenv("H3_WATCHDOG");
    if (!e || std::atoi(e) <= 0) return;
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainThread, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
    CreateThread(nullptr, 0, &Watchdog, reinterpret_cast<LPVOID>(uintptr_t(std::atoi(e))), 0, nullptr);
}

}  // namespace

// H3_HEAP_PROBE: after every test, blocks of the image's small-block heap sizes are taken from the image's operator
// new, written and freed; a block whose memory cannot be written means a test left the image's heap corrupt (a
// later game::load then puts objects at such addresses).
bool ProbeWrite(uint8_t* p, size_t n) {
    __try {
        for (size_t i = 0; i < n; ++i) p[i] = uint8_t(i);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// H3_CACHE_CHECK (diagnostics): after every test each entry of the image's resource cache is checked - the item
// readable, its vftable in the image, its name (resource +4) the entry's key, its reference count (+0x18) sane. A test
// that leaves a released or overwritten resource in the cache (uitest22's ah03_.def once did: a later one-process run
// died in Diff_TownScreen) is named right after it. Each bad entry is reported once.
std::vector<ref::RefCacheEntry> g_cacheItems;
void CollectCache() { g_cacheItems = ref::RefCacheItems(); }
bool CollectCacheGuarded() {
    __try {
        CollectCache();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void CacheCheck(const char* test) {
    if (!*reinterpret_cast<uint32_t*>(uintptr_t(uint32_t(ref::addr::kResMgr) + 4))) return;  // not set up yet
    static bool treeReported = false;
    if (!CollectCacheGuarded()) {
        if (!treeReported) std::printf("[cache] after %s: the image's resource tree faults when walked\n", test);
        treeReported = true;
        return;
    }
    static std::vector<std::string> reported;
    for (const ref::RefCacheEntry& e : g_cacheItems) {
        const uint8_t* p = static_cast<const uint8_t*>(e.item);
        std::string why;
        if (!p || IsBadReadPtr(p, 0x1c)) {
            why = "unreadable";
        } else {
            uint32_t vft = 0;
            int32_t refs = 0;
            std::memcpy(&vft, p, 4);
            std::memcpy(&refs, p + 0x18, 4);
            char name[14] = {};
            std::memcpy(name, p + 4, 13);
            if (vft < 0x401000 || vft >= 0x700000) why = "vftable " + std::to_string(vft);
            else if (_stricmp(name, e.key.c_str()) != 0) why = std::string("name '") + name + "'";
            else if (refs < 0 || refs > 100000) why = "references " + std::to_string(refs);
        }
        if (why.empty()) continue;
        char tag[64];
        std::snprintf(tag, sizeof tag, "%s@%p", e.key.c_str(), e.item);
        if (std::find(reported.begin(), reported.end(), tag) != reported.end()) continue;
        reported.push_back(tag);
        std::printf("[cache] after %s: entry '%s' item %p bad: %s\n", test, e.key.c_str(), e.item, why.c_str());
    }
}

// Threads (always on): after every test the process's threads are listed; one a test started and left running (the
// image's mouse or sound threads run on their own, past the stand that started them, against later tests' globals)
// is named right after that test with its start address, and so is one that ended.
uint32_t ThreadStart(DWORD tid) {
    using QueryFn = LONG(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*);
    static const QueryFn query =
        reinterpret_cast<QueryFn>(GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryInformationThread"));
    uint32_t start = 0;
    if (HANDLE h = OpenThread(THREAD_QUERY_INFORMATION, FALSE, tid)) {
        if (query) query(h, 9 /* ThreadQuerySetWin32StartAddress */, &start, sizeof start, nullptr);
        CloseHandle(h);
    }
    return start;
}
std::vector<DWORD> ProcessThreads() {
    std::vector<DWORD> ids;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return ids;
    THREADENTRY32 te{};
    te.dwSize = sizeof te;
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te))
        if (te.th32OwnerProcessID == GetCurrentProcessId()) ids.push_back(te.th32ThreadID);
    CloseHandle(snap);
    std::sort(ids.begin(), ids.end());
    return ids;
}
// Only threads that start in the image or in our own exe are named (the system's worker threads come and go).
void ThreadCheck(const char* test) {
    static std::vector<DWORD> known = ProcessThreads();
    static std::vector<DWORD> named;
    const uintptr_t self = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    const std::vector<DWORD> now = ProcessThreads();
    for (DWORD id : now) {
        if (std::binary_search(known.begin(), known.end(), id)) continue;
        const uint32_t start = ThreadStart(id);
        const bool image = start >= 0x401000 && start < 0x700000;
        const bool ours = start >= self && start < self + 0x4000000;
        if (!image && !ours) continue;
        named.push_back(id);
        std::printf("[thread] after %s: a thread of %s left running (id %lu, start %08x)\n", test,
                    image ? "the image" : "ours", id, start);
    }
    for (DWORD id : named)
        if (!std::binary_search(now.begin(), now.end(), id)) std::printf("[thread] after %s: thread %lu ended\n", test, id);
    named.erase(std::remove_if(named.begin(), named.end(),
                               [&](DWORD id) { return !std::binary_search(now.begin(), now.end(), id); }),
                named.end());
    known = now;
}

// The image's code (always on, except under coverage, whose breakpoints live there): after every test its code section
// is compared with the copy taken before the first test. A patch a test left in place (a stand-in jump, a stub that
// later tests run into: 2026-11-27, patches undone front to back) is named right after that test.
void CodeCheck(const char* test) {
    static std::vector<uint8_t> pristine;
    static const uint8_t* text = nullptr;
    if (!text) {
        const auto* base = reinterpret_cast<const uint8_t*>(uintptr_t(0x400000));
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
        const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
        for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec)
            if (sec->Characteristics & IMAGE_SCN_MEM_EXECUTE) {
                text = base + sec->VirtualAddress;
                pristine.assign(text, text + sec->Misc.VirtualSize);
                break;
            }
        return;
    }
    int ranges = 0;
    size_t bytes = 0;
    for (size_t i = 0; i < pristine.size(); ++i) {
        if (text[i] == pristine[i]) continue;
        size_t j = i;
        while (j < pristine.size() && text[j] != pristine[j]) ++j;
        bytes += j - i;
        if (ranges++ < 6)
            std::printf("[code] after %s: %zu image code bytes at %08x left patched\n", test, j - i,
                        uint32_t(uintptr_t(text + i)));
        i = j;
    }
    if (ranges) {
        std::printf("[code] after %s: %d ranges, %zu bytes (the copy is retaken)\n", test, ranges, bytes);
        pristine.assign(text, text + pristine.size());
    }
}

// H3_WATCH=<ENG address>: a hardware write watch (DR0, 4 bytes) on the image's address; every write is printed with
// the test, the writer's eip and the return addresses on its stack (a probe for state a test leaves to a later one);
// H3_WATCH_TEST=<name> prints only that test's writes. H3_WATCH==<address>: that address as it is (a heap block of a
// run whose allocations repeat, e.g. an image hero's field).
LONG CALLBACK WatchHandler(EXCEPTION_POINTERS* e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP || !(e->ContextRecord->Dr6 & 1))
        return EXCEPTION_CONTINUE_SEARCH;
    static int shown = 0;
    // H3_WATCH_TEST=<name>: only the writes during that test are printed (and counted against the 400).
    static const char* const only = std::getenv("H3_WATCH_TEST");
    const bool other = only && (!test::Current().name || std::strcmp(only, test::Current().name) != 0);
    // H3_WATCH_MAX=<n>: at most n lines (400 by default).
    static const int most = std::getenv("H3_WATCH_MAX") ? std::atoi(std::getenv("H3_WATCH_MAX")) : 400;
    if (!other && shown++ < most) {
        std::printf("[watch] %s: eip %08lx", test::Current().name ? test::Current().name : "?", e->ContextRecord->Eip);
        const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(e->ContextRecord->Esp));
        for (int k = 0; k < 160; ++k)
            if ((sp[k] >= 0x401000 && sp[k] < 0x640000) || std::getenv("H3_WATCH_RAW")) std::printf(" %08x", sp[k]);
        if (e->ContextRecord->Eip >= 0x61dd1a && e->ContextRecord->Eip < 0x61dd50) {  // _write_char(ch, FILE*, int*)
            const uint32_t* f = reinterpret_cast<const uint32_t*>(uintptr_t(sp[3]));
            std::printf(" [sprintf into %08x:", f[2]);
            for (int k = 0; k < 160; ++k) std::printf(" %02x", reinterpret_cast<const uint8_t*>(uintptr_t(f[2]))[k]);
            std::printf("]");
        }
        std::printf("\n");
        std::fflush(stdout);
    }
    e->ContextRecord->Dr6 = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}
void InstallWatch() {
    const char* w = std::getenv("H3_WATCH");
    if (!w) return;
    // "=<address>": the address as it is (a heap block of a run whose allocations repeat), not translated.
    const uint32_t at = w[0] == '=' ? uint32_t(std::strtoul(w + 1, nullptr, 16))
                                    : ref::GogOf(uint32_t(std::strtoul(w, nullptr, 16)));
    AddVectoredExceptionHandler(1, &WatchHandler);
    CONTEXT c{};
    c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    HANDLE t = GetCurrentThread();
    GetThreadContext(t, &c);
    c.Dr0 = at;
    c.Dr7 = (c.Dr7 & ~0xF0003ul) | 1ul | (1ul << 16) | (3ul << 18);  // L0, write, 4 bytes
    SetThreadContext(t, &c);
    std::printf("[watch] on %08x\n", at);
}

// H3_CACHE_DIFF (diagnostics): after every test, the image's resource cache against the UI stand's (both live as long
// as the process): the keys only one side holds, and for the pictures both hold (Bitmap816, DEF) a sum of the 565
// palette's player colors (224..255, which setPlayerColors rewrites in the cached item). Printed when it changes.
uint32_t PlayerColorSum(const uint16_t* colors) {
    uint32_t sum = 0;
    for (int i = 224; i < 256; ++i) sum = sum * 31 + colors[i];
    return sum;
}
std::string RefItemColors(const uint8_t* p) {
    int32_t type = 0;
    std::memcpy(&type, p + 0x14, 4);
    if (type == 0x10) return std::to_string(PlayerColorSum(reinterpret_cast<const uint16_t*>(p + 0x50)));
    if (type >= 0x40 && type <= 0x49) {  // a DEF (its kind in the low digit)
        const uint8_t* pal = *reinterpret_cast<const uint8_t* const*>(p + 0x20);
        if (pal) return std::to_string(PlayerColorSum(reinterpret_cast<const uint16_t*>(pal + 0x1c)));
    }
    return "-";
}
void CacheDiff(const char* test) {
    static std::string last;
    if (!*reinterpret_cast<uint32_t*>(uintptr_t(uint32_t(ref::addr::kResMgr) + 4))) return;
    uistand::Stand* st = uistand::Built();
    std::string line;
    std::set<std::string> seen;
    for (const ref::RefCacheEntry& e : ref::RefCacheItems()) {
        const uint8_t* p = static_cast<const uint8_t*>(e.item);
        std::string key = e.key;
        for (char& ch : key) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        seen.insert(key);
        int32_t refs = 0, type = 0;
        std::memcpy(&refs, p + 0x18, 4);
        std::memcpy(&type, p + 0x14, 4);
        h3::res::ResourceItem* mine = st ? st->cache.Find(e.key.c_str()) : nullptr;
        if (!mine) {
            line += " image-only:" + key + "(t" + std::to_string(type) + ",r" + std::to_string(refs) + ")";
            continue;
        }
        std::string myColors = "-";
        if (auto* pcx = dynamic_cast<h3::res::Pcx8Resource*>(mine)) myColors = std::to_string(PlayerColorSum(pcx->pcx.pal16.data()));
        if (auto* def = dynamic_cast<h3::res::Def*>(mine)) myColors = std::to_string(PlayerColorSum(def->pal16.data()));
        const std::string refColors = RefItemColors(p);
        if (refColors != myColors || type != mine->Type())
            line += " differ:" + key + "(t" + std::to_string(type) + "/" + std::to_string(mine->Type()) + ",r" +
                    std::to_string(refs) + "/" + std::to_string(mine->Refs()) + ",c" + refColors + "/" + myColors + ")";
    }
    if (st)
        for (const auto& kv : st->cache.Items()) {
            std::string key = kv.first;
            for (char& ch : key) ch = char(std::tolower(static_cast<unsigned char>(ch)));
            if (!seen.count(key)) line += " ours-only:" + key + "(r" + std::to_string(kv.second->Refs()) + ")";
        }
    if (line == last) return;
    last = line;
    std::printf("[cachediff] after %s:%s\n", test, line.empty() ? " none" : line.c_str());
}

void HeapProbe(const char* test) {
    static const ref::Addr kNew = {0x617492, 0x616532}, kFree = {0x60b0f0, 0x60a190};
    static const unsigned kSizes[] = {8, 16, 24, 40, 64, 96, 128, 200, 300, 500, 700, 1000};
    std::vector<void*> blocks;
    int bad = 0;
    for (int round = 0; round < 40; ++round)
        for (unsigned n : kSizes) {
            void* p = ref::CallCdecl<void*>(kNew, n);
            if (!p || !ProbeWrite(static_cast<uint8_t*>(p), n)) {
                if (bad++ < 3) std::printf("[heap probe] after %s: %u bytes at %p not writable\n", test, n, p);
                continue;
            }
            blocks.push_back(p);
        }
    for (void* p : blocks) ref::CallCdecl<void>(kFree, p);
    if (bad) std::printf("[heap probe] after %s: %d bad blocks\n", test, bad);
    HANDLE heaps[256];
    const DWORD count = GetProcessHeaps(256, heaps);
    for (DWORD i = 0; i < count && i < 256; ++i)
        if (!HeapValidate(heaps[i], 0, nullptr)) std::printf("[heap probe] after %s: heap %p corrupt\n", test, heaps[i]);
}

// H3_FREE_CHECK: the image's free() checks each small-block pointer it is given: a block whose header says it is
// not in use (a double free, or a pointer into a block) is reported with the running test and the caller.
uint8_t g_freeBytes[5], g_freeJump[5];
uint8_t* g_freeEntry = nullptr;
int g_badFrees = 0;
void __cdecl CheckedFree(void* p) {
    static const ref::Addr kFindBlock = {0x621594, 0x620fd4};  // cdecl __sbh_find_block(p) -> header or null
    void* caller = _ReturnAddress();
    if (p && ref::CallCdecl<void*>(kFindBlock, p)) {
        const int32_t sizeFront = *reinterpret_cast<const int32_t*>(static_cast<uint8_t*>(p) - 4);
        if (!(sizeFront & 1) && g_badFrees++ < 20)
            std::printf("[free check] %s: free(%p) of a block not in use (size word %08x), caller %p\n",
                        test::Current().name ? test::Current().name : "?", p, uint32_t(sizeFront), caller);
    }
    std::memcpy(g_freeEntry, g_freeBytes, 5);
    ref::CallCdecl<void>(uint32_t(uintptr_t(g_freeEntry)), p);
    std::memcpy(g_freeEntry, g_freeJump, 5);
}
void InstallFreeCheck() {
    static const ref::Addr kFreeFn = {0x619bb0, 0x6195e0};  // cdecl free(p)
    g_freeEntry = reinterpret_cast<uint8_t*>(uintptr_t(uint32_t(kFreeFn)));
    std::memcpy(g_freeBytes, g_freeEntry, 5);
    const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&CheckedFree) - (uintptr_t(g_freeEntry) + 5));
    g_freeJump[0] = 0xE9;
    std::memcpy(g_freeJump + 1, &rel, 4);
    std::memcpy(g_freeEntry, g_freeJump, 5);
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
}

// The image never touches a real window (2026-11-06: a test run left the desktop's foreground window disabled - a modal
// box owned by GetForegroundWindow() disables its owner, and a run killed while it shows leaves it so). The image's
// USER32 window calls are stubbed from the start: the foreground and active windows are none (a box the image asks
// for has no owner), MessageBoxA only reports its text (stands that record the boxes hook it again), dialogs and
// focus, activation, enabling and showing calls do nothing. The image's code never gets a window of another process.
namespace guard {
int WINAPI MessageBoxRec(HWND, LPCSTR text, LPCSTR caption, UINT) {
    std::fprintf(stderr, "[guard] the image's MessageBoxA: %s: %s\n", caption ? caption : "", text ? text : "");
    return IDOK;
}
HWND WINAPI NoWindow() { return nullptr; }
HWND WINAPI NoWindowFor(HWND) { return nullptr; }
BOOL WINAPI EnableWindowRec(HWND, BOOL) { return FALSE; }
BOOL WINAPI WindowCallRec(HWND) { return TRUE; }
BOOL WINAPI ShowWindowRec(HWND, int) { return FALSE; }
INT_PTR WINAPI DialogBoxParamRec(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM) { return -1; }
INT_PTR WINAPI DialogBoxIndirectParamRec(HINSTANCE, LPCDLGTEMPLATEA, HWND, DLGPROC, LPARAM) { return -1; }
HWND WINAPI CreateDialogParamRec(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM) { return nullptr; }
void Install() {
    struct Hook {
        const char* name;
        const void* fn;
    };
    const Hook hooks[] = {{"MessageBoxA", reinterpret_cast<const void*>(&MessageBoxRec)},
                          {"GetForegroundWindow", reinterpret_cast<const void*>(&NoWindow)},
                          {"GetActiveWindow", reinterpret_cast<const void*>(&NoWindow)},
                          {"SetActiveWindow", reinterpret_cast<const void*>(&NoWindowFor)},
                          {"SetFocus", reinterpret_cast<const void*>(&NoWindowFor)},
                          {"EnableWindow", reinterpret_cast<const void*>(&EnableWindowRec)},
                          {"SetForegroundWindow", reinterpret_cast<const void*>(&WindowCallRec)},
                          {"BringWindowToTop", reinterpret_cast<const void*>(&WindowCallRec)},
                          {"ShowWindow", reinterpret_cast<const void*>(&ShowWindowRec)},
                          {"DialogBoxParamA", reinterpret_cast<const void*>(&DialogBoxParamRec)},
                          {"DialogBoxIndirectParamA", reinterpret_cast<const void*>(&DialogBoxIndirectParamRec)},
                          {"CreateDialogParamA", reinterpret_cast<const void*>(&CreateDialogParamRec)}};
    for (const Hook& h : hooks) ref::HookImport("USER32.dll", h.name, h.fn);
}
}  // namespace guard

constexpr int kSkipCode = 77;  // SKIP_RETURN_CODE in tests/CMakeLists.txt

#if defined(_M_IX86)
// The x87 stack emptied after a test (main's AfterTest; see there), the control word kept.
void EmptyX87(const char* name) {
    uint8_t env[28];
    __asm {
        fnstenv env
        fldenv env
    }
    uint16_t cw = 0, sw = 0, tw = 0;
    std::memcpy(&cw, env, 2);
    std::memcpy(&sw, env + 4, 2);
    std::memcpy(&tw, env + 8, 2);
    if (tw == 0xffff && (sw & 0x3800) == 0) return;  // every register empty, TOP 0
    int used = 0;
    for (int r = 0; r < 8; ++r) used += ((tw >> (2 * r)) & 3) != 3;
    if (std::getenv("H3_FPU_TRACE"))
        std::printf("[fpu] after %s: %d x87 registers in use (status 0x%04x, tags 0x%04x)\n", name, used, unsigned(sw),
                    unsigned(tw));
    __asm {
        fninit
        fldcw cw
    }
}
#endif

int main(int argc, char** argv) {
    NoDialogs();
    ref::Build build = ref::Build::Gog;
    const char* filter = nullptr;
    bool list = false, fromStdin = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--rus") build = ref::Build::Rus;
        else if (a == "--eng") build = ref::Build::Eng;
        else if (a == "--gog") build = ref::Build::Gog;
        else if (a == "--list") list = true;  // the selected tests' names, one per line; nothing is run
        else if (a == "--stdin") fromStdin = true;  // run the tests named on stdin (test::RunFromStdin)
        else filter = argv[i];
    }
    if (list) {
        test::List(filter);
        return 0;
    }
    int code;
    if (ref::RunInReservedChild(code)) return code;
    StartWatchdog();
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // output must not be lost if the reference crashes
    const std::string exe = ref::ExePath(build);
    if (std::FILE* f = std::fopen(exe.c_str(), "rb")) {
        std::fclose(f);
    } else {
        std::printf("[ref] no %s: diff tests skipped (SKIP)\n", exe.c_str());
        return kSkipCode;
    }
    std::string err;
    if (!ref::LoadReference(build, exe, err)) {
        std::printf("[ref] reference not loaded: %s\n", err.c_str());
        return 2;
    }
    guard::Install();
    // The spell texts' addresses an unchecked index reads as numbers: the image's own (e2e_human.h).
    h3::game::SetSpellTextSource(&e2ehuman::ImageSpellText);
    // QR-F-5 / TH-Q1: the town tables' .data past their rows (a hacked town type 9..127) from the exe file, for every
    // test (the app registers its own exe the same way).
    static h3::res::ExeImage townPastExe;
    static std::unique_ptr<h3::game::ScopedTownPastTables> townPast;
    if (townPastExe.Open(exe))
        townPast = std::make_unique<h3::game::ScopedTownPastTables>(townPastExe, ref::ExeFor<h3::game::TownPastTables>());
    if (build == ref::Build::Gog) SilenceImageCrt();
    if (build == ref::Build::Gog) InstallWatch();
    // The RNG trace (rng_trace.h): before the code check takes its copy, so the hooks count as the image's code.
    if (build == ref::Build::Gog && rngtrace::Install()) std::printf("[rng] trace on\n");
    // The image's allocator through trampolines (leak_trace.h): the stand blocks given back after each test; with
    // H3_LEAK_TRACE what each test left, by call site. Not under H3_COVERAGE (its breakpoints sit on the entries).
    const bool imageHeap = build == ref::Build::Gog && !std::getenv("H3_COVERAGE");
    if (imageHeap) leaktrace::Install(std::getenv("H3_LEAK_TRACE") != nullptr);
    if (std::getenv("H3_HEAP_PROBE")) test::AfterTest() = &HeapProbe;
    // H3_RESTORE_DATA=<file>|<lo>-<hi>,... with H3_RESTORE_DATA_TEST=<name prefix> (diagnostics): before each test so
    // named, the image's .data bytes in those ranges are put back from an H3_DUMP_DATA file (bisecting which global
    // earlier tests left changed).
    if (const char* spec = std::getenv("H3_RESTORE_DATA")) {
        const char* which = std::getenv("H3_RESTORE_DATA_TEST");
        const std::string prefix = which ? which : "", all = spec;
        auto before = test::BeforeTest();
        test::BeforeTest() = [before, prefix, all](const char* name) {
            if (before) before(name);
            if (std::strncmp(name, prefix.c_str(), prefix.size()) != 0) return;
            const size_t semi = all.find('|');
            std::vector<uint8_t> data(0x4ee60);
            if (FILE* f = std::fopen(all.substr(0, semi).c_str(), "rb")) {
                std::fread(data.data(), 1, data.size(), f);
                std::fclose(f);
            }
            for (size_t at = semi + 1; at < all.size();) {
                const size_t end = (std::min)(all.find(',', at), all.size());
                unsigned lo = 0, hi = 0;
                if (std::sscanf(all.substr(at, end - at).c_str(), "%x-%x", &lo, &hi) == 2 && lo >= 0x65e000 &&
                    hi <= 0x6ace60 && lo < hi) {
                    std::memcpy(reinterpret_cast<void*>(uintptr_t(lo)), data.data() + (lo - 0x65e000), hi - lo);
                    std::printf("[restore] %x-%x\n", lo, hi);
                }
                at = end + 1;
            }
        };
    }
    // H3_DUMP_DATA=<file> with H3_DUMP_DATA_TEST=<name prefix> (diagnostics): before the first test so named, the
    // image's .data section (GOG 0x65e000..0x6ace60) is written to the file - compare a fresh run with a chain to see
    // which globals earlier tests left changed.
    if (const char* file = std::getenv("H3_DUMP_DATA")) {
        const char* which = std::getenv("H3_DUMP_DATA_TEST");
        const std::string prefix = which ? which : "", path = file;
        auto before = test::BeforeTest();
        test::BeforeTest() = [before, prefix, path](const char* name) {
            if (before) before(name);
            static bool done = false;
            if (done || std::strncmp(name, prefix.c_str(), prefix.size()) != 0) return;
            done = true;
            if (FILE* f = std::fopen(path.c_str(), "wb")) {
                std::fwrite(reinterpret_cast<const void*>(uintptr_t(0x65e000)), 1, 0x4ee60, f);
                std::fclose(f);
            }
        };
    }
    // H3_FULL_TESTS=<a,b,...> (diagnostics): the tests whose names begin with one of these run full, the others take
    // the sample - a long full chain's state for the tests named, reached in a fraction of its time.
    if (const char* only = std::getenv("H3_FULL_TESTS")) {
        auto before = test::BeforeTest();
        const std::string prefixes = only;
        test::BeforeTest() = [before, prefixes](const char* name) {
            bool full = false;
            for (size_t at = 0; at <= prefixes.size();) {
                const size_t end = std::min(prefixes.find(',', at), prefixes.size());
                const std::string one = prefixes.substr(at, end - at);
                if (!one.empty() && std::strncmp(name, one.c_str(), one.size()) == 0) full = true;
                at = end + 1;
            }
            _putenv_s("H3_FULL", full ? "1" : "0");
            if (before) before(name);
        };
    }
    // H3_SHOTS_TESTS=<a,b,...> (diagnostics): H3_BLIT_SHOTS on for the tests whose names begin with one of these only.
    if (const char* only = std::getenv("H3_SHOTS_TESTS")) {
        auto before = test::BeforeTest();
        const std::string prefixes = only;
        test::BeforeTest() = [before, prefixes](const char* name) {
            bool on = false;
            for (size_t at = 0; at <= prefixes.size();) {
                const size_t end = std::min(prefixes.find(',', at), prefixes.size());
                const std::string one = prefixes.substr(at, end - at);
                if (!one.empty() && std::strncmp(name, one.c_str(), one.size()) == 0) on = true;
                at = end + 1;
            }
            _putenv_s("H3_BLIT_SHOTS", on ? "1" : "");
            if (before) before(name);
        };
    }
    if (std::getenv("H3_CACHE_DIFF")) {
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            CacheDiff(name);
        };
    }
    // H3_EAT_ADDRESS_MB=<n> (diagnostics): address space is reserved until the largest free block is under <n> MB - a
    // worker late in a long chain, reproduced at once (the image's big allocations fail as they did there).
    if (const char* eat = std::getenv("H3_EAT_ADDRESS_MB")) {
        const size_t target = size_t((std::max)(1, std::atoi(eat))) << 20;
        for (;;) {
            size_t largest = 0;
            MEMORY_BASIC_INFORMATION m{};
            for (uintptr_t a = 0x10000; a < 0x80000000u && VirtualQuery(reinterpret_cast<void*>(a), &m, sizeof m);
                 a = uintptr_t(m.BaseAddress) + m.RegionSize) {
                if (m.State == MEM_FREE) largest = (std::max)(largest, size_t(m.RegionSize));
                if (m.RegionSize == 0) break;
            }
            if (largest < target) {
                std::printf("[eat] the largest free block is %zu MB\n", largest >> 20);
                break;
            }
            if (!VirtualAlloc(nullptr, (largest / 2 + 0xFFFF) & ~size_t(0xFFFF), MEM_RESERVE, PAGE_NOACCESS)) break;
        }
    }
    // A --stdin worker that has run tests leaves the next one to a fresh process (the suite runner starts one) when
    // its largest free block of address space is under what the test needs: the image's own big allocations (its
    // STL's _Nomemory: terminate -> abort; operator new's NULL) fail in a 2 GB address space that the tests before
    // have filled and fragmented. A fresh worker has about 1200 MB in one block. Measured with H3_EAT_ADDRESS_MB:
    // Diff_H3m_FieldFuzz faults at 602 MB and passes at 1204 MB (a 208 MB quest-guard string at 0x404cb0 in a full
    // run's worker); Diff_LoadGame_StringLadder aborted at GOG 0x61d466 with 169 MB. Every other test needs
    // H3_RESTART_FREE_MB (default 640; 0: never restart): Diff_E2E_HumanCrashProbes and Diff_RmgCustomTemplates pass
    // at 602 MB and abort at 301 (their full-run crashes came late in 4-6 h worker chains); 145 sampled tests of
    // two workers never fell under 640.
    {
        const char* mb = std::getenv("H3_RESTART_FREE_MB");
        const size_t floor = size_t((std::max)(0, (std::min)(mb ? std::atoi(mb) : 640, 4095))) << 20;
        if (floor)
            test::StopWorker() = [floor](const char* name) {
                static const struct { const char* test; size_t mb; } kNeeds[] = {
                    {"Diff_H3m_FieldFuzz", 1100},
                    {"Diff_LoadGame_StringLadder", 600},  // passes at 602 MB, aborts at 301,
                    {"Diff_H3m_StringLadder", 600},
                    {"Diff_LoadGame_ManyTemplates", 600},  // it skips itself under 512 MB
                };
                size_t need = floor;
                for (const auto& n : kNeeds)
                    if (std::strcmp(n.test, name) == 0) need = (std::max)(need, n.mb << 20);
                size_t largest = 0;
                MEMORY_BASIC_INFORMATION m{};
                for (uintptr_t a = 0x10000; a < 0x80000000u && VirtualQuery(reinterpret_cast<void*>(a), &m, sizeof m);
                     a = uintptr_t(m.BaseAddress) + m.RegionSize) {
                    if (m.State == MEM_FREE) largest = (std::max)(largest, size_t(m.RegionSize));
                    if (m.RegionSize == 0) break;
                }
                if (largest >= need) return false;
                std::printf("[restart] the largest free block is %zu MB, %s needs %zu: a fresh worker\n", largest >> 20,
                            name, need >> 20);
                return true;
            };
    }
    // H3_HEAP_FILL=<byte> (diagnostics): before every test the image's heap gets blocks of 16 bytes .. 1 MB (64 of
    // each size) from its operator new, filled with that byte and given back - what the image reads of a block it did
    // not write (a vector resize leaves, a string read past its end) is then that byte, not what earlier tests left:
    // a difference that depends on the tests run before may show up in a short run this way.
    if (const char* fill = std::getenv("H3_HEAP_FILL")) {
        const int byte = std::atoi(fill) & 0xff;
        test::BeforeTest() = [byte](const char*) {
            constexpr ref::Addr kNew = {0x617492, 0x616532};     // cdecl operator new(size)
            constexpr ref::Addr kDelete = {0x60b0f0, 0x60a190};  // cdecl operator delete(p)
            std::vector<void*> blocks;
            for (size_t size = 16; size <= (size_t(1) << 20); size *= 2)
                for (int k = 0; k < 64; ++k) {
                    const size_t n = size + size_t(k) * size / 64;
                    void* p = ref::CallCdecl<void*>(kNew, n);
                    if (!p) break;
                    std::memset(p, byte, n);
                    blocks.push_back(p);
                }
            for (auto it = blocks.rbegin(); it != blocks.rend(); ++it) ref::CallCdecl<void>(kDelete, *it);
        };
    }
    // The town tables' exe as registered above, after every test: Apps created and dropped out of order (each
    // GameData's ScopedTownPastTables restores the one before it) left it pointing at a freed App's image, and a
    // later test crashed reading it. Put back and named, so the next test runs as in a fresh process.
    {
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            const h3::res::ExeImage* want = townPast ? &townPastExe : nullptr;
            if (h3::game::RegisteredTownPastExe() == want) return;
            std::printf("[order] %s left the town tables' exe registered to another image: put back\n", name);
            if (townPast) {
                (void)townPast.release();  // its destructor would restore the stale pointer
                townPast = std::make_unique<h3::game::ScopedTownPastTables>(townPastExe, ref::ExeFor<h3::game::TownPastTables>());
            }
        };
    }
    {
        ThreadCheck("the start");  // the threads before the first test
        const bool code = !std::getenv("H3_COVERAGE");
        if (code) CodeCheck("the start");
        auto before = test::AfterTest();
        test::AfterTest() = [before, code](const char* name) {
            if (before) before(name);
            ThreadCheck(name);
            if (code) CodeCheck(name);
        };
    }
    // The x87 state after every test: a stand that calls an image function returning float or double through a
    // wrapper of another type leaves the value on the x87 stack (our code uses SSE2 and never pops it). Eight such
    // values fill the stack; the image's next x87 code then pushes into a full stack and computes the indefinite
    // NaN (Diff_AiValueOfEvent left the stack so: Diff_CombatScreen_Ballistic's shootBallisticMissile after it got
    // y = INT_MIN from _ftol and an update rectangle from the top, 0 vs 281). Emptied with the CRT's control word kept;
    // H3_FPU_TRACE names the tests that left values.
#if defined(_M_IX86)
    {
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            EmptyX87(name);
        };
    }
#endif
    // The image's g_config (212 bytes) as the reference loads it, put back after every test: a test that leaves its
    // random options there (H3_FULL: a combat speed past 0..2, which army::doAttack indexes a float table with) made a
    // later test fault where it passes alone. H3_CONFIG_TRACE names the tests that left it changed.
    {
        static uint8_t* const config = reinterpret_cast<uint8_t*>(uintptr_t(uint32_t(ref::Addr{0x698758, 0})));
        static std::vector<uint8_t> initial(config, config + 212);
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            if (std::memcmp(config, initial.data(), initial.size()) == 0) return;
            if (std::getenv("H3_CONFIG_TRACE")) {
                std::printf("[config] after %s: g_config changed at", name);
                for (size_t i = 0; i < initial.size(); i += 4)
                    if (std::memcmp(config + i, initial.data() + i, 4) != 0) std::printf(" +0x%02zx", i);
                std::printf("\n");
            }
            std::memcpy(config, initial.data(), initial.size());
        };
    }
    // The image's game globals the whole-structure comparison reads (campaign, week and month, the map size, the
    // lobby's heroes, ...; wholecmp::ImageGlobalSpans) as the reference loads them, put back after every test like
    // g_config: stands draw them at random and left them so, and a later test that compares the globals without
    // setting them (Diff_TownMarket, Diff_TownServices) failed where it passes alone. H3_GLOBALS_TRACE names the
    // tests that left them changed.
    {
        struct Span {
            uint8_t* p;
            std::vector<uint8_t> initial;
        };
        static std::vector<Span> spans = [] {
            std::vector<Span> v;
            for (const auto& s : wholecmp::ImageGlobalSpans()) v.push_back({s.first, std::vector<uint8_t>(s.first, s.first + s.second)});
            // g_completeDrawEnabled (GOG 0x6989c0): a stand left it on, and a later battle's saveFizzleSourceX
            // (GOG 0x602cc0) grabbed through the window manager that stand had left (Diff_CombatTargeted faulted and
            // the process died after Diff_LoadGame_Errors and the tests before it).
            if (ref::CurrentBuild() == ref::Build::Gog) {
                uint8_t* p = reinterpret_cast<uint8_t*>(uintptr_t(0x6989c0));
                v.push_back({p, std::vector<uint8_t>(p, p + 4)});
                // g_chatMan (GOG 0x69d7b0, CChatManager 0x44 bytes): a lobby test left m_changed set and m_lastWidget
                // on its freed widget, and a later battle's drawFrame (GOG 0x494440, chatChanged) redrew the chat
                // through the stand's combat window and faulted (Diff_Uitest11_LobbyTransmit, then
                // Diff_CombatSequence_Wall). The arrays a test made are left behind.
                uint8_t* chat = reinterpret_cast<uint8_t*>(uintptr_t(0x69d7b0));
                v.push_back({chat, std::vector<uint8_t>(chat, chat + 0x44)});
            }
            return v;
        }();
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            for (Span& s : spans) {
                if (std::memcmp(s.p, s.initial.data(), s.initial.size()) == 0) continue;
                if (std::getenv("H3_GLOBALS_TRACE"))
                    std::printf("[globals] after %s: %p changed\n", name, static_cast<void*>(s.p));
                std::memcpy(s.p, s.initial.data(), s.initial.size());
            }
        };
    }
    // The image CRT's lock table (__locktable, GOG 0x68faa0, 48 CRITICAL_SECTION pointers, made on first _lock and
    // never freed): it sits right before the classification table, and isalpha/isupper of a negative char reads it
    // (__pctype GOG 0x68fb76, a byte 0x80..0xff indexes 128..1 words back). A test that opened its tenth FILE stream
    // left lock 37 set, and checkCombatCheatCode (Diff_CombatCheatCode) then took 0xe0 for a letter where it does
    // not alone. The entries that were empty at start are emptied again after every test (the critical section is
    // left behind; the next _lock of that number makes a new one).
    if (ref::CurrentBuild() == ref::Build::Gog) {
        static uint32_t* const locks = reinterpret_cast<uint32_t*>(uintptr_t(0x68faa0));
        static const std::vector<uint32_t> initialLocks(locks, locks + 48);
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            for (int i = 0; i < 48; ++i) {
                if (initialLocks[i] != 0 || locks[i] == 0) continue;
                if (std::getenv("H3_GLOBALS_TRACE")) std::printf("[globals] after %s: CRT lock %d made\n", name, i);
                locks[i] = 0;
            }
        };
    }
    // H3_STREAM_TRACE: after each test, the image CRT's FILE streams (_iob, GOG 0x68fd78, 20 entries of 32 bytes; _flag
    // at +0xc, _file at +0x10) that are open now and were not at start - a probe for a test that leaves a stream open,
    // so that a later test's fopen takes a higher stream number and makes its lock (see the lock table above).
    if (ref::CurrentBuild() == ref::Build::Gog && std::getenv("H3_STREAM_TRACE")) {
        static uint8_t* const iob = reinterpret_cast<uint8_t*>(uintptr_t(0x68fd78));
        static const std::vector<uint8_t> initialIob(iob, iob + 20 * 32);
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            for (int i = 0; i < 20; ++i) {
                uint32_t flag, initialFlag, file;
                std::memcpy(&flag, iob + i * 32 + 0xc, 4);
                std::memcpy(&initialFlag, initialIob.data() + i * 32 + 0xc, 4);
                std::memcpy(&file, iob + i * 32 + 0x10, 4);
                if ((flag & 0x83) == 0 || (initialFlag & 0x83) != 0) continue;
                std::printf("[stream] after %s: stream %d open (flag %x, handle %d)\n", name, i, flag, int(file));
            }
        };
    }
    // The game mode the image's LOD search reads (its mode pointer aims at ref::SetRefMode's variable): a test that set
    // one (Diff_Loaders_Mode2: 2) left it for the next, and a later lobby read its texts from another archive list
    // than alone (Diff_UiNormalDialog, Diff_Loaders_Mode2, then Diff_LobbyLoadHandicaps). Back to the start's value.
    {
        static const int initialMode = ref::RefMode();
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            if (ref::RefMode() == initialMode) return;
            if (std::getenv("H3_GLOBALS_TRACE")) std::printf("[globals] after %s: mode %d\n", name, ref::RefMode());
            ref::SetRefMode(initialMode);
        };
    }
    // H3_CACHE_TRACE=<key>: after each test, the image's resource cache entry of that name (e.g. iam015.def) - its
    // address, reference count and the first dwords - while it stays cached (a probe for a resource a test leaves).
    if (const char* key = std::getenv("H3_CACHE_TRACE")) {
        static const std::string wanted = key;
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            for (const ref::RefCacheEntry& e : ref::RefCacheItems()) {
                if (e.key != wanted) continue;
                const uint32_t* w = static_cast<const uint32_t*>(e.item);
                std::printf("[cache] after %s: %s at %p refs %d:", name, e.key.c_str(), e.item, int(w[6]));
                for (int k = 0; k < 16; ++k) std::printf(" %08x", w[k]);
                std::printf("\n");
            }
        };
    }
    // H3_CACHE_LEFT: after each test, the image's resource cache entries it added and left (key, item, references) - a
    // probe for a cached resource one test leaves and a later one finds already loaded (or changed).
    if (std::getenv("H3_CACHE_LEFT")) {
        static std::set<std::pair<std::string, void*>> seen;
        if (*reinterpret_cast<uint32_t*>(uintptr_t(uint32_t(ref::addr::kResMgr) + 4)))
            for (const ref::RefCacheEntry& e : ref::RefCacheItems()) seen.insert({e.key, e.item});
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            if (!*reinterpret_cast<uint32_t*>(uintptr_t(uint32_t(ref::addr::kResMgr) + 4))) return;
            std::set<std::pair<std::string, void*>> now;
            for (const ref::RefCacheEntry& e : ref::RefCacheItems()) {
                now.insert({e.key, e.item});
                if (seen.count({e.key, e.item})) continue;
                int32_t refs = 0;
                if (e.item) std::memcpy(&refs, static_cast<const uint8_t*>(e.item) + 0x18, 4);
                std::printf("[cache-left] after %s: %s at %p refs %d\n", name, e.key.c_str(), e.item, int(refs));
            }
            seen = std::move(now);
        };
    }
    // H3_DATA_TRACE: the ranges of the image's writable sections a test left changed (a probe for the state that
    // makes a later test fail where it passes alone; prints only, restores nothing).
    if (std::getenv("H3_DATA_TRACE")) {
        struct Sec {
            uint8_t* p;
            std::vector<uint8_t> was;
        };
        static std::vector<Sec> secs = [] {
            std::vector<Sec> v;
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(uintptr_t(0x400000));
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(uintptr_t(0x400000) + dos->e_lfanew);
            const IMAGE_SECTION_HEADER* sh = IMAGE_FIRST_SECTION(nt);
            for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i)
                if (sh[i].Characteristics & IMAGE_SCN_MEM_WRITE) {
                    uint8_t* p = reinterpret_cast<uint8_t*>(uintptr_t(0x400000) + sh[i].VirtualAddress);
                    v.push_back({p, std::vector<uint8_t>(p, p + sh[i].Misc.VirtualSize)});
                }
            return v;
        }();
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            // H3_DATA_RESTORE=<test>:<lo>:<hi>: after that test, the changed ranges numbered lo..hi-1 (over all the
            // sections, in address order) are put back - a bisection over what the test left.
            std::string only;
            long lo = 0, hi = 0;
            if (const char* r = std::getenv("H3_DATA_RESTORE")) {
                const std::string v = r;
                const size_t a = v.find(':'), b = v.find(':', a + 1);
                if (a != std::string::npos && b != std::string::npos) {
                    only = v.substr(0, a);
                    lo = std::atol(v.c_str() + a + 1);
                    hi = std::atol(v.c_str() + b + 1);
                }
            }
            const bool restoring = only == name;
            long index = 0;
            for (Sec& s : secs) {
                int shown = 0;
                for (size_t i = 0; i < s.was.size();) {
                    if (s.p[i] == s.was[i]) { ++i; continue; }
                    size_t j = i;
                    while (j < s.was.size() && (s.p[j] != s.was[j] || (j + 8 < s.was.size() && s.p[j + 8] != s.was[j + 8]))) ++j;
                    if (shown++ < std::atoi(std::getenv("H3_DATA_TRACE")) + 200) std::printf("[data] after %s: %p +%zu\n", name, static_cast<void*>(s.p + i), j - i);
                    if (restoring && index >= lo && index < hi) std::memcpy(s.p + i, s.was.data() + i, j - i);
                    ++index;
                    i = j;
                }
                s.was.assign(s.p, s.p + s.was.size());
            }
        };
    }
    // The port's refusal sites a test reached (h3/core/refusal.h; parity P4): every site that noted a refusal, the
    // deepest and the ones it passed on its way out, most frequent first. A refusal on real data is a failure; this
    // line says where each test's refusals come from.
    {
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            const std::string sites = h3::refusal::SitesText(12);
            h3::refusal::ResetSites();
            if (sites.empty()) return;
            std::printf("[refusals] %s:\n", name);
            for (size_t a = 0, b; a < sites.size(); a = b + 1) {
                b = sites.find('\n', a);
                std::printf("    %s\n", sites.substr(a, b - a).c_str());
            }
        };
    }
    // H3_MEM_TRACE: the process's memory after each test (the full run's late aborts: address space or heap used up).
    if (std::getenv("H3_MEM_TRACE")) {
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            std::printf("[mem] after %s: %s\n", name, MemoryState().c_str());
        };
    }
    // H3_REDZONE (redzone.cpp): every live and freed block of ours checked after each test.
    if (std::getenv("H3_REDZONE")) {
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            redzone::CheckAll(name);
        };
    }
    if (std::getenv("H3_CACHE_CHECK") && build == ref::Build::Gog) {
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            CacheCheck(name);
        };
    }
    if (imageHeap) {
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            leaktrace::FreeTracked();
            leaktrace::Report(name);
        };
    }
    if (std::getenv("H3_FREE_CHECK") && !imageHeap) InstallFreeCheck();
    // H3_SBH_CHECK=<n> (sbh_check.cpp): the image's small-block heap validated on every n-th allocation.
    if (std::getenv("H3_SBH_CHECK") && build == ref::Build::Gog) sbhcheck::Install();
    // H3_COVERAGE=<out.csv>: the image's basic blocks the run reaches (coverage.h; GOG only).
    if (const char* c = std::getenv("H3_COVERAGE"); c && *c && build == ref::Build::Gog) {
        const char* b = std::getenv("H3_COVERAGE_BLOCKS");
        if (!cov::Install(b && *b ? b : "build/coverage/gog_block_starts.txt", err)) {
            std::printf("[coverage] %s\n", err.c_str());
            return 2;
        }
        // The `compared` column (parity P4): a segment ends at each refusal::Clear and at the end of each test.
        h3::refusal::SetClearHook([](bool noted) { cov::Segment(noted); });
        // ... and at each case of a random test (test::Cases in its loop condition; COV-2).
        test::CaseBoundaryHook() = [] { h3::refusal::Clear(); };
        // Written after every test as well: a crash that ends the process past the filters keeps what was reached.
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            h3::refusal::Clear();  // the test's last segment
            cov::Flush(true);
        };
    }
    const int r = (fromStdin ? test::RunFromStdin() : test::RunAll(filter)) ? 1 : 0;
    cov::Flush();
    const wholecmp::Stats& w = wholecmp::Counters();
    std::printf("[whole] %zu whole-structure comparisons, %zu bytes compared, %zu bytes excepted\n", w.compares,
                w.bytes, w.ignored);
    wholecmp::PrintTimes();
    wholecmp::PrintHistogram();
    return r;
}
