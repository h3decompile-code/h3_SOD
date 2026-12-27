// The image's allocator entered through trampolines (leak_trace.h).
#include "difftest/leak_trace.h"
#include "test.h"

#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"

namespace leaktrace {
namespace {

// GOG entries and the whole instructions a trampoline copies before jumping back.
constexpr uint32_t kNew = 0x616ed2;      // push 1; push [esp+8]          (6 bytes; operator new)
constexpr uint32_t kMalloc = 0x61a405;   // push [_newmode]               (6 bytes; malloc)
constexpr uint32_t kCalloc = 0x61a491;   // push ebx; push esi; mov esi,[esp+0xc] (6)
constexpr uint32_t kRealloc = 0x6192c0;  // push ebp; mov ebp,esp; push ebx; mov ebx,[ebp+8] (7)
constexpr uint32_t kFree = 0x6195e0;     // push esi; mov esi,[esp+8]      (5)

uint8_t* g_page = nullptr;
size_t g_used = 0;

// Copies `n` bytes of the entry into a stub that jumps back after them, and points the entry at `to`.
uint32_t Trampoline(uint32_t entry, size_t n, const void* to) {
    uint8_t* stub = g_page + g_used;
    g_used += 16;
    uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(entry));
    std::memcpy(stub, e, n);
    stub[n] = 0xE9;
    const int32_t back = int32_t(entry + n) - int32_t(uintptr_t(stub + n + 5));
    std::memcpy(stub + n + 1, &back, 4);
    DWORD old = 0;
    VirtualProtect(e, 5, PAGE_EXECUTE_READWRITE, &old);
    e[0] = 0xE9;
    const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(to) - (uintptr_t(e) + 5));
    std::memcpy(e + 1, &rel, 4);
    VirtualProtect(e, 5, old, &old);
    return uint32_t(uintptr_t(stub));
}

struct Block {
    uint32_t size, site, test;
};

uint32_t g_new, g_malloc, g_calloc, g_realloc, g_free;  // the stubs (the original functions)
CRITICAL_SECTION g_lock;
bool g_traceAll = false;
std::unordered_map<uint32_t, uint32_t>* g_stand = nullptr;  // stand blocks alive -> their destructor (0: none)
std::unordered_map<uint32_t, Block>* g_live = nullptr;     // H3_LEAK_TRACE: every block alive
uint32_t g_test = 0;

// The call site; for a call from our code the frame above it, by the stack walk.
uint32_t Site(uint32_t ret) {
    if (ret >= 0x401000 && ret < 0x700000) return ret;
    void* frames[3] = {};
    const USHORT n = RtlCaptureStackBackTrace(2, 3, frames, nullptr);
    for (USHORT i = 0; i < n; ++i) {
        const uint32_t f = uint32_t(uintptr_t(frames[i]));
        if (f != ret) return f;
    }
    return ret;
}

// The original's own orphans: blocks no object owns once the function returns early, given back after the test like
// the stand blocks (a test that feeds cut files makes thousands). A block that is freed normally is forgotten.
constexpr uint32_t kOrphanSites[] = {
    0x4c6056,  // NewSMapHeader::readString (GOG 0x4c6010): `new char[length + 1]`, returns -1 on a short read
               // without delete[]
    // deque<int>::push_back (GOG 0x43cb20; the armies' spell influence queues, army +0x420): a block and the map.
    // The stands' combat managers are dropped without the armies' destructors (combat_stand.cpp ReleaseContainers
    // frees only a queue that still holds entries): at the test's end no army owns them.
    0x43ccc8, 0x43cce2,
};

void Added(void* p, size_t n, uint32_t ret, uint32_t site) {
    if (!p) return;
    bool orphan = false;
    for (uint32_t s : kOrphanSites) orphan = orphan || s == ret;
    if (!orphan && !g_traceAll) return;
    EnterCriticalSection(&g_lock);
    if (orphan) g_stand->emplace(uint32_t(uintptr_t(p)), 0u);
    if (g_traceAll) (*g_live)[uint32_t(uintptr_t(p))] = Block{uint32_t(n), Site(site), g_test};
    LeaveCriticalSection(&g_lock);
}
// With H3_LEAK_TRACE every block is known: a free of a pointer that is not a live block (a double free, a pointer into a
// block, a stand's own memory) is reported with its caller (the first 20).
int g_badFrees = 0;
void Removed(void* p, uint32_t caller = 0) {
    if (!p) return;
    EnterCriticalSection(&g_lock);
    g_stand->erase(uint32_t(uintptr_t(p)));
    if (g_traceAll && g_live->erase(uint32_t(uintptr_t(p))) == 0 && caller && g_badFrees++ < 20)
        std::printf("[leak] free(%p) of no live block, caller %08x, test %u\n", p, caller, g_test);
    LeaveCriticalSection(&g_lock);
}

// H3_LEAK_OUTER: the site is the image caller one frame further out (by the image's frame chain), to tell apart the
// callers of a shared helper (std::string assignment, vector insert).
bool g_outer = false;
int g_outerLevels = 1;
uint32_t OuterSite(uint32_t ret, uint32_t callerEbp) {
    if (!g_outer || ret < 0x401000 || ret >= 0x700000) return ret;
    uint32_t outer = ret, ebp = callerEbp;
    for (int k = 0; k < g_outerLevels; ++k) {  // H3_LEAK_OUTER=<n>: n frames out (1 by default)
        uint32_t next = 0, up = 0;
        __try {
            up = *reinterpret_cast<const uint32_t*>(uintptr_t(ebp) + 4);
            next = *reinterpret_cast<const uint32_t*>(uintptr_t(ebp));
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            break;
        }
        if (up < 0x401000 || up >= 0x700000) break;
        outer = up;
        if (next <= ebp) break;
        ebp = next;
    }
    return outer;
}

void* __cdecl New(size_t n) {
    uint32_t callerEbp;
    __asm mov eax, [ebp]
    __asm mov callerEbp, eax
    void* p = ref::CallCdecl<void*>(g_new, n);
    const uint32_t ret = uint32_t(uintptr_t(_ReturnAddress()));
    Added(p, n, ret, OuterSite(ret, callerEbp));
    return p;
}
void* __cdecl Malloc(size_t n) {
    uint32_t callerEbp;
    __asm mov eax, [ebp]
    __asm mov callerEbp, eax
    void* p = ref::CallCdecl<void*>(g_malloc, n);
    const uint32_t ret = uint32_t(uintptr_t(_ReturnAddress()));
    Added(p, n, ret, OuterSite(ret, callerEbp));
    return p;
}
void* __cdecl Calloc(size_t a, size_t b) {
    void* p = ref::CallCdecl<void*>(g_calloc, a, b);
    Added(p, a * b, uint32_t(uintptr_t(_ReturnAddress())), uint32_t(uintptr_t(_ReturnAddress())));
    return p;
}
void* __cdecl Realloc(void* old, size_t n) {
    void* p = ref::CallCdecl<void*>(g_realloc, old, n);
    if (p || n == 0) Removed(old);
    Added(p, n, uint32_t(uintptr_t(_ReturnAddress())), uint32_t(uintptr_t(_ReturnAddress())));
    return p;
}
void __cdecl Free(void* p) {
    uint32_t callerEbp;
    __asm mov eax, [ebp]
    __asm mov callerEbp, eax
    (void)callerEbp;
    uint32_t caller = uint32_t(uintptr_t(_ReturnAddress()));
    // Through operator delete (GOG 0x60ab30: push [esp+4]; call free): its own caller, two words up the stack.
    if (caller == 0x60ab39) caller = reinterpret_cast<const uint32_t*>(_AddressOfReturnAddress())[2];
    if (uintptr_t(p) >= 0x400000 && uintptr_t(p) < 0x800000 && std::getenv("H3_FREE_IMAGE_TRACE")) {
        std::printf("[free] %s: the image's own memory %p freed, caller %08x\n",
                    test::Current().name ? test::Current().name : "?", p, caller);
        std::fflush(stdout);
    }
    Removed(p, caller);
    ref::CallCdecl<void>(g_free, p);
}

}  // namespace

void Install(bool traceAll) {
    InitializeCriticalSection(&g_lock);
    g_traceAll = traceAll;
    g_outer = traceAll && std::getenv("H3_LEAK_OUTER") != nullptr;
    if (const char* o = std::getenv("H3_LEAK_OUTER"); o && std::atoi(o) > 1) g_outerLevels = std::atoi(o);
    g_stand = new std::unordered_map<uint32_t, uint32_t>();
    if (traceAll) {
        g_live = new std::unordered_map<uint32_t, Block>();
        g_live->reserve(1 << 20);
    }
    g_page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    g_new = Trampoline(kNew, 6, reinterpret_cast<const void*>(&New));
    g_malloc = Trampoline(kMalloc, 6, reinterpret_cast<const void*>(&Malloc));
    g_calloc = Trampoline(kCalloc, 6, reinterpret_cast<const void*>(&Calloc));
    g_realloc = Trampoline(kRealloc, 7, reinterpret_cast<const void*>(&Realloc));
    g_free = Trampoline(kFree, 5, reinterpret_cast<const void*>(&Free));
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
}

void Track(void* p) {
    if (!p || !g_stand) return;
    EnterCriticalSection(&g_lock);
    g_stand->emplace(uint32_t(uintptr_t(p)), 0u);
    LeaveCriticalSection(&g_lock);
}

void TrackObject(void* p, uint32_t gogDtor) {
    if (!p || !g_stand) return;
    EnterCriticalSection(&g_lock);
    (*g_stand)[uint32_t(uintptr_t(p))] = gogDtor;
    LeaveCriticalSection(&g_lock);
}

void FreeTracked() {
    if (!g_stand) return;
    // The objects first: a destructor frees blocks of its own (some of them tracked: the hook forgets those).
    std::vector<std::pair<uint32_t, uint32_t>> objects;
    EnterCriticalSection(&g_lock);
    for (const auto& kv : *g_stand)
        if (kv.second) objects.push_back(kv);
    LeaveCriticalSection(&g_lock);
    for (const auto& o : objects) {
        EnterCriticalSection(&g_lock);
        const bool alive = g_stand->erase(o.first) != 0;
        LeaveCriticalSection(&g_lock);
        if (!alive) continue;
        void* obj = reinterpret_cast<void*>(uintptr_t(o.first));
        if (throwcatch::CallGuarded([&] { ref::CallThis<void>(o.second, obj); }) == 0) Free(obj);
    }
    EnterCriticalSection(&g_lock);
    std::vector<uint32_t> blocks;
    for (const auto& kv : *g_stand) blocks.push_back(kv.first);
    g_stand->clear();
    LeaveCriticalSection(&g_lock);
    for (uint32_t p : blocks) Free(reinterpret_cast<void*>(uintptr_t(p)));
}

void Report(const char* test) {
    if (!g_traceAll) return;
    EnterCriticalSection(&g_lock);
    std::unordered_map<uint32_t, std::pair<uint64_t, uint32_t>> sites;
    uint64_t bytes = 0, all = 0;
    uint32_t blocks = 0;
    for (const auto& kv : *g_live) {
        all += kv.second.size;
        if (kv.second.test != g_test) continue;
        bytes += kv.second.size;
        ++blocks;
        auto& s = sites[kv.second.site];
        s.first += kv.second.size;
        ++s.second;
    }
    std::vector<std::pair<uint32_t, std::pair<uint64_t, uint32_t>>> v(sites.begin(), sites.end());
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second.first > b.second.first; });
    std::printf("[leak] after %s: %u blocks, %llu KB left by it (all tracked %llu KB); sites:", test, blocks,
                (unsigned long long)(bytes >> 10), (unsigned long long)(all >> 10));
    for (size_t i = 0; i < v.size() && i < 8; ++i)
        std::printf(" %08x=%lluK/%u", v[i].first, (unsigned long long)(v[i].second.first >> 10), v[i].second.second);
    std::printf("\n");
    ++g_test;
    LeaveCriticalSection(&g_lock);
}

void DestroyImageObject(uint32_t gogDtor, void* obj) {
    if (ref::CurrentBuild() != ref::Build::Gog) return;
    throwcatch::CallGuarded([&] { ref::CallThis<void>(gogDtor, obj); });
}

}  // namespace leaktrace
