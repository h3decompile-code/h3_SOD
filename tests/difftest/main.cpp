#include <windows.h>
#include <intrin.h>
#include <tlhelp32.h>
#include <psapi.h>

#include <crtdbg.h>

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>
#include <vector>

#include "difftest/coverage.h"
#include "difftest/leak_trace.h"
#include "difftest/whole_compare.h"
#include "difftest/ref_image.h"
#include "test.h"

// h3_difftest [--gog|--rus|--eng] [filter]: compares the implementation with the game exe's functions on the same
// inputs. --gog (default): the reference, the original English HEROES3.EXE (H3_GOG_EXE, by default
// Reference\GOG_Complete\Heroes3_GOG_Complete.exe); --rus: the second reference Original\Heroes3.exe; --eng: the exe HD
// Mod regenerates (Original\_HD3_Data\Heroes3.exe).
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
    static int reported = 0;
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

int main(int argc, char** argv) {
    NoDialogs();
    int code;
    if (ref::RunInReservedChild(code)) return code;
    StartWatchdog();
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // output must not be lost if the reference crashes
    ref::Build build = ref::Build::Gog;
    const char* filter = nullptr;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--rus") build = ref::Build::Rus;
        else if (a == "--eng") build = ref::Build::Eng;
        else if (a == "--gog") build = ref::Build::Gog;
        else filter = argv[i];
    }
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
    if (build == ref::Build::Gog) SilenceImageCrt();
    // The image's allocator through trampolines (leak_trace.h): the stand blocks given back after each test; with
    // H3_LEAK_TRACE what each test left, by call site. Not under H3_COVERAGE (its breakpoints sit on the entries).
    const bool imageHeap = build == ref::Build::Gog && !std::getenv("H3_COVERAGE");
    if (imageHeap) leaktrace::Install(std::getenv("H3_LEAK_TRACE") != nullptr);
    if (std::getenv("H3_HEAP_PROBE")) test::AfterTest() = &HeapProbe;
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
        // Written after every test as well: a crash that ends the process past the filters keeps what was reached.
        auto before = test::AfterTest();
        test::AfterTest() = [before](const char* name) {
            if (before) before(name);
            cov::Flush(true);
        };
    }
    const int r = test::RunAll(filter) ? 1 : 0;
    cov::Flush();
    const wholecmp::Stats& w = wholecmp::Counters();
    std::printf("[whole] %zu whole-structure comparisons, %zu bytes compared, %zu bytes excepted\n", w.compares,
                w.bytes, w.ignored);
    wholecmp::PrintTimes();
    wholecmp::PrintHistogram();
    return r;
}
