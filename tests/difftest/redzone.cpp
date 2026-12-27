// H3_REDZONE=1 (debugging): the test exe's operator new / delete with guard bytes around every block, the freed
// blocks kept filled for a while (a quarantine), and a check of every live and quarantined block after each test and
// on every free: a write past a block's end, before its start or into a freed block is reported with the block's
// size and the return address of the code that allocated it. Off (plain malloc / free) without the variable.
// Off, the large blocks (kLargeMin and up: the whole-structure comparison's flattened regions, the recordings) are
// kept for reuse instead of going back to the system: the CRT gives such blocks to VirtualAlloc / VirtualFree, and
// faulting in and zeroing fresh pages for every comparison took ~12% of a map test's time. A reused block is
// zero-filled, as the fresh pages were.
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <intrin.h>
#include <new>

#include "test.h"

namespace redzone {
namespace {

constexpr uint32_t kMagic = 0x52445a31, kFreedMagic = 0x46524545;
constexpr size_t kZone = 32;
constexpr uint8_t kFront = 0xAB, kBack = 0xCD, kFreed = 0xDD;
constexpr size_t kQuarantineBytes = 64u << 20;

struct Header {
    uint32_t magic;
    uint32_t size;
    void* site;
    Header* prev;
    Header* next;
    uint32_t serial;
    void* frames[8];
    const char* test;
    uint32_t pad2;
};
static_assert(sizeof(Header) % 8 == 0, "header alignment");

int g_state = -1;  // -1 unknown, 0 off, 1 on
CRITICAL_SECTION g_lock;
Header g_live{0, 0, nullptr, &g_live, &g_live, 0, {}};
Header* g_qHead = nullptr;  // quarantine FIFO (oldest first), linked through next
Header* g_qTail = nullptr;
size_t g_qBytes = 0;
uint32_t g_serial = 0;
int g_reports = 0;
const char* g_where = "";

// The large-block cache (off mode): blocks of kLargeMin bytes and up come from VirtualAlloc, rounded to 64 KB (so
// they start at a 64 KB boundary), their sizes kept by address in g_largeSize (the x86 test exe's 4 GB space in 64 KB
// units). A freed one is held for reuse, by size, up to kCacheBytes; the oldest go back to the system first.
constexpr size_t kLargeMin = 256u << 10, kLargeStep = 64u << 10, kCacheBytes = 256u << 20, kCacheSlots = 64;
static_assert(sizeof(void*) == 4, "the h3_difftest exe is x86 only");
struct CachedBlock {
    void* p;
    size_t size;
};
uint32_t g_largeSize[65536];  // by address >> 16: the size of the live or held large block that starts there
CachedBlock g_cache[kCacheSlots];
size_t g_cached = 0, g_cacheBytes = 0;
SRWLOCK g_cacheLock = SRWLOCK_INIT;

void* LargeAlloc(size_t n) {
    const size_t size = (n + kLargeStep - 1) / kLargeStep * kLargeStep;
    void* p = nullptr;
    AcquireSRWLockExclusive(&g_cacheLock);
    for (size_t i = g_cached; i-- > 0;)
        if (g_cache[i].size == size) {
            p = g_cache[i].p;
            g_cacheBytes -= size;
            g_cache[i] = g_cache[--g_cached];
            break;
        }
    ReleaseSRWLockExclusive(&g_cacheLock);
    if (p) {
        std::memset(p, 0, size);  // as the fresh pages were
        return p;
    }
    p = VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!p) return nullptr;
    g_largeSize[uintptr_t(p) >> 16] = uint32_t(size);
    return p;
}

// True when p is a large block (now held for reuse or given back).
bool LargeFree(void* p) {
    if (uintptr_t(p) & (kLargeStep - 1)) return false;
    const size_t size = g_largeSize[uintptr_t(p) >> 16];
    if (!size) return false;
    void* drop[kCacheSlots + 1];
    size_t drops = 0;
    AcquireSRWLockExclusive(&g_cacheLock);
    if (size > kCacheBytes) {
        drop[drops++] = p;
    } else {
        while (g_cached && (g_cached == kCacheSlots || g_cacheBytes + size > kCacheBytes)) {
            drop[drops++] = g_cache[0].p;  // the oldest
            g_cacheBytes -= g_cache[0].size;
            std::memmove(g_cache, g_cache + 1, (--g_cached) * sizeof g_cache[0]);
        }
        g_cache[g_cached++] = {p, size};
        g_cacheBytes += size;
    }
    for (size_t i = 0; i < drops; ++i) g_largeSize[uintptr_t(drop[i]) >> 16] = 0;
    ReleaseSRWLockExclusive(&g_cacheLock);
    for (size_t i = 0; i < drops; ++i) VirtualFree(drop[i], 0, MEM_RELEASE);
    return true;
}

bool On() {
    if (g_state < 0) {
        char buf[8];
        g_state = GetEnvironmentVariableA("H3_REDZONE", buf, sizeof buf) ? 1 : 0;
        if (g_state) InitializeCriticalSection(&g_lock);
    }
    return g_state == 1;
}

uint8_t* Front(Header* h) { return reinterpret_cast<uint8_t*>(h + 1); }
uint8_t* User(Header* h) { return Front(h) + kZone; }
uint8_t* Back(Header* h) { return User(h) + h->size; }

void Report(const char* what, Header* h, size_t at) {
    if (g_reports++ >= 30) return;
    std::fprintf(stderr, "[redzone] %s: %s, block of %u bytes (#%u) allocated in %s from %p, byte %+d; stack",
                 test::Current().name ? test::Current().name : g_where,
                 what, h->size, h->serial, h->test ? h->test : "-", h->site, int(at));
    for (void* f : h->frames) std::fprintf(stderr, " %p", f);
    std::fprintf(stderr, "\n");
    std::fflush(stderr);
}

bool CheckLive(Header* h) {
    bool ok = true;
    for (size_t i = 0; i < kZone; ++i)
        if (Front(h)[i] != kFront) {
            Report("write before the block", h, int(i) - int(kZone));
            ok = false;
            break;
        }
    for (size_t i = 0; i < kZone; ++i)
        if (Back(h)[i] != kBack) {
            Report("write past the block", h, h->size + i);
            ok = false;
            break;
        }
    return ok;
}

void CheckFreed(Header* h) {
    const uint8_t* p = Front(h);
    const size_t n = kZone * 2 + h->size;
    for (size_t i = 0; i < n; ++i)
        if (p[i] != kFreed) {
            Report("write into a freed block", h, int(i) - int(kZone));
            return;
        }
}

void* Alloc(size_t n, void* site) {
    if (!On()) {
        void* p = n >= kLargeMin ? LargeAlloc(n) : std::malloc(n ? n : 1);
        if (!p) throw std::bad_alloc();
        return p;
    }
    auto* h = static_cast<Header*>(std::malloc(sizeof(Header) + kZone * 2 + n));
    if (!h) throw std::bad_alloc();
    EnterCriticalSection(&g_lock);
    h->magic = kMagic;
    h->size = uint32_t(n);
    h->site = site;
    h->serial = ++g_serial;
    std::memset(h->frames, 0, sizeof h->frames);
    RtlCaptureStackBackTrace(1, 8, h->frames, nullptr);
    h->test = test::Current().name;
    std::memset(Front(h), kFront, kZone);
    std::memset(Back(h), kBack, kZone);
    h->next = g_live.next;
    h->prev = &g_live;
    g_live.next->prev = h;
    g_live.next = h;
    LeaveCriticalSection(&g_lock);
    return User(h);
}

void Free(void* p) {
    if (!p) return;
    if (!On()) {
        if (!LargeFree(p)) std::free(p);
        return;
    }
    auto* h = reinterpret_cast<Header*>(static_cast<uint8_t*>(p) - kZone) - 1;
    EnterCriticalSection(&g_lock);
    if (h->magic != kMagic) {
        if (g_reports++ < 30)
            std::fprintf(stderr, "[redzone] %s: delete of %p: no live block header (magic %08x)%s\n", g_where, p, h->magic,
                         h->magic == kFreedMagic ? " - a double delete" : "");
        LeaveCriticalSection(&g_lock);
        return;
    }
    CheckLive(h);
    h->prev->next = h->next;
    h->next->prev = h->prev;
    h->magic = kFreedMagic;
    std::memset(Front(h), kFreed, kZone * 2 + h->size);
    h->next = nullptr;
    if (g_qTail) g_qTail->next = h;
    else g_qHead = h;
    g_qTail = h;
    g_qBytes += h->size + kZone * 2;
    while (g_qBytes > kQuarantineBytes && g_qHead) {
        Header* o = g_qHead;
        g_qHead = o->next;
        if (!g_qHead) g_qTail = nullptr;
        CheckFreed(o);
        g_qBytes -= o->size + kZone * 2;
        std::free(o);
    }
    LeaveCriticalSection(&g_lock);
}

}  // namespace

// Every live and quarantined block checked (after each test). Returns the number of bad blocks found so far.
int CheckAll(const char* where) {
    if (!On()) return 0;
    EnterCriticalSection(&g_lock);
    g_where = where;
    for (Header* h = g_live.next; h != &g_live; h = h->next) CheckLive(h);
    for (Header* h = g_qHead; h; h = h->next) CheckFreed(h);
    LeaveCriticalSection(&g_lock);
    return g_reports;
}
void SetWhere(const char* where) { g_where = where; }

}  // namespace redzone

void* operator new(size_t n) { return redzone::Alloc(n, _ReturnAddress()); }
void* operator new[](size_t n) { return redzone::Alloc(n, _ReturnAddress()); }
void* operator new(size_t n, const std::nothrow_t&) noexcept {
    try {
        return redzone::Alloc(n, _ReturnAddress());
    } catch (...) {
        return nullptr;
    }
}
void* operator new[](size_t n, const std::nothrow_t&) noexcept {
    try {
        return redzone::Alloc(n, _ReturnAddress());
    } catch (...) {
        return nullptr;
    }
}
void operator delete(void* p) noexcept { redzone::Free(p); }
void operator delete[](void* p) noexcept { redzone::Free(p); }
void operator delete(void* p, size_t) noexcept { redzone::Free(p); }
void operator delete[](void* p, size_t) noexcept { redzone::Free(p); }
