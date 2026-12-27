// H3_SBH_CHECK=<n> (debugging, GOG only): the image's small-block heap (MSVC6 sbheap.c, V6 heap) is validated on
// every n-th call of its __sbh_alloc_block (GOG 0x62132a). Every free list of every group is walked: each entry must
// lie in its group, be free (sizeFront even, a multiple of 16), sit in the bucket its size gives, carry the same size
// at its end (sizeBack) and be linked both ways; a list whose bit is set is not empty. The first
// failure prints the allocation's index, the broken entry and the image's callers (by the frame chain) of the last
// good and the failing check, then the checks stop. H3_SBH_FROM=<k> starts checking at allocation k (with n = 1
// the exact allocation after which the heap broke is found by two runs).
// The heap is also validated after every test: "[sbh check] after <test>" names the test that left it broken.
// A broken heap fails the current test (order_bisect.py can then find what breaks it).
// H3_SBH_WATCH=<hex address> with H3_SBH_WATCH_FROM=<k> (debugging): from allocation k on, a hardware breakpoint
// (DR0) on writes to the dword at that address; each write by code outside the heap's own prints "[sbh watch]" with
// the writer (the instruction after it), the value and the image's callers (the first 40). With the broken entry's
// address from a run with H3_SBH_CHECK, and k its last good check, a deterministic run names the writer.
#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "test.h"

namespace sbhcheck {
namespace {

constexpr uint32_t kAllocBlock = 0x62132a;   // GOG __sbh_alloc_block(int size), cdecl
constexpr uint32_t kHeaderCount = 0x6abcf8;  // GOG __sbh_cntHeaderList
constexpr uint32_t kHeaderList = 0x6abcfc;   // GOG __sbh_pHeaderList (20-byte headers)

uint8_t g_bytes[5], g_jump[5];
uint8_t* g_entry = nullptr;
uint64_t g_calls = 0, g_from = 0, g_every = 1;
bool g_failed = false;
uint32_t g_watch = 0;
uint64_t g_watchFrom = 0;
int g_watchHits = 0;
constexpr DWORD kArmWatch = 0xE0005742;  // raised once to set DR0/DR7 through the context
char g_lastGood[512] = "";

uint32_t Rd(uint32_t a) { return *reinterpret_cast<const uint32_t*>(uintptr_t(a)); }

// The image's callers by the frame chain from `ebp` (the image's functions keep frames).
void Callers(uint32_t ebp, char* out, size_t n) {
    out[0] = 0;
    size_t used = 0;
    for (int k = 0; k < 12 && ebp; ++k) {
        uint32_t next = 0, ret = 0;
        __try {
            next = Rd(ebp);
            ret = Rd(ebp + 4);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            break;
        }
        if (used + 10 < n) used += size_t(std::snprintf(out + used, n - used, " %08x", ret));
        if (next <= ebp) break;
        ebp = next;
    }
}

// Returns false and fills `why` on the first inconsistency.
bool Validate(char* why, size_t n) {
    __try {
        const uint32_t count = Rd(kHeaderCount), list = Rd(kHeaderList);
        for (uint32_t h = 0; h < count; ++h) {
            const uint32_t hdr = list + h * 20, data = Rd(hdr + 12), region = Rd(hdr + 16);
            // The header's summary bits are the OR of its groups' list bits; the group in use is -1 or 0..31.
            uint32_t orHi = 0, orLo = 0;
            for (uint32_t g = 0; g < 32; ++g) {
                orHi |= Rd(region + 0x44 + g * 4);
                orLo |= Rd(region + 0xc4 + g * 4);
            }
            const int32_t inUse = int32_t(Rd(region));
            if (orHi != Rd(hdr) || orLo != Rd(hdr + 4) || inUse < -1 || inUse > 31) {
                std::snprintf(why, n, "header %u (%08x, region %08x): summary bits %08x %08x, groups' %08x %08x, group "
                              "in use %d", h, hdr, region, Rd(hdr), Rd(hdr + 4), orHi, orLo, inUse);
                return false;
            }
            // cntRegionFree[i] (a byte per list at +4): the number of groups whose list i is not empty.
            for (uint32_t i = 0; i < 64; ++i) {
                uint32_t groups = 0;
                for (uint32_t g = 0; g < 32; ++g)
                    groups += i < 32 ? (Rd(region + 0x44 + g * 4) >> (31 - i)) & 1 : (Rd(region + 0xc4 + g * 4) >> (63 - i)) & 1;
                const uint32_t count8 = *reinterpret_cast<const uint8_t*>(uintptr_t(region + 4 + i));
                if (count8 != groups) {
                    std::snprintf(why, n, "header %u (region %08x): list %u counted in %u groups, %u have it", h,
                                  region, i, count8, groups);
                    return false;
                }
            }
            for (uint32_t g = 0; g < 32; ++g) {
                const uint32_t grp = region + 0x144 + g * 0x204, lo = data + g * 0x8000, hi = lo + 0x8000;
                const uint32_t bitsHi = Rd(region + 0x44 + g * 4), bitsLo = Rd(region + 0xc4 + g * 4);
                for (uint32_t i = 0; i < 64; ++i) {
                    const uint32_t head = grp + i * 8;  // the list head as an entry: next at +4, prev at +8
                    const bool bit = i < 32 ? (bitsHi & (0x80000000u >> i)) != 0 : (bitsLo & (0x80000000u >> (i - 32))) != 0;
                    uint32_t e = Rd(head + 4), prev = head;
                    // A list whose bit is clear is not walked: a group not committed (yet, or again after it was
                    // freed whole) keeps stale heads.
                    if (!bit) continue;
                    if (e == head) {
                        std::snprintf(why, n, "region %u group %u list %u: bit %d but head next %08x (head %08x)", h, g,
                                      i, int(bit), e, head);
                        return false;
                    }
                    for (int steps = 0; e != head; ++steps) {
                        if (steps > 8192 || e < lo || e >= hi || (e & 3) != 0) {
                            std::snprintf(why, n, "region %u group %u list %u: entry %08x outside its group %08x..%08x "
                                          "(after %08x)", h, g, i, e, lo, hi, prev);
                            return false;
                        }
                        const uint32_t size = Rd(e);
                        if ((size & 1) || (size & 15) || size < 16 || size > 0xff0 || Rd(e + size - 4) != size ||
                            (size / 16 - 1 > 63 ? 63 : size / 16 - 1) != i || Rd(e + 8) != prev) {
                            std::snprintf(why, n, "region %u group %u list %u: entry %08x size %08x back %08x prev %08x "
                                          "(expected prev %08x)", h, g, i, e, size,
                                          size < 0x1000 && !(size & 3) ? Rd(e + size - 4) : 0, Rd(e + 8), prev);
                            return false;
                        }
                        prev = e;
                        e = Rd(e + 4);
                    }
                }
                // The pages of a committed group (bitvCommit's bit clear): entries from +0xc to the end sentinel at
                // +0xffc, each size a multiple of 16 that ends inside the page, its size word repeated at its end,
                // a free one never next to another free one (freeing coalesces), the sentinels -1.
                if (Rd(hdr + 8) & (0x80000000u >> g)) continue;
                for (uint32_t page = lo; page < hi; page += 0x1000) {
                    if (Rd(page + 8) != 0xffffffffu || Rd(page + 0xffc) != 0xffffffffu) {
                        std::snprintf(why, n, "region %u group %u: page %08x sentinels %08x %08x", h, g, page,
                                      Rd(page + 8), Rd(page + 0xffc));
                        return false;
                    }
                    bool lastFree = false;
                    for (uint32_t e = page + 0xc; e != page + 0xffc;) {
                        const uint32_t word = Rd(e), size = word & ~1u;
                        const bool isFree = !(word & 1);
                        // An entry in use keeps its size word (bit 0 set) at its end too: freeing the next entry
                        // reads it to see whether this one is free.
                        if (size == 0 || (size & 15) || e + size > page + 0xffc || Rd(e + size - 4) != word ||
                            (isFree && lastFree)) {
                            std::snprintf(why, n, "region %u group %u: page %08x entry %08x size word %08x (back %08x, "
                                          "after a free entry %d)", h, g, page, e, word,
                                          size && !(size & 15) && e + size <= page + 0xffc ? Rd(e + size - 4) : 0,
                                          int(lastFree));
                            return false;
                        }
                        lastFree = isFree;
                        e += size;
                    }
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        std::snprintf(why, n, "access violation while walking the lists");
        return false;
    }
    return true;
}

void* __cdecl CheckedAlloc(int size) {
    uint32_t fp;  // this function's frame (inline asm forces one): the chain goes on into the image's callers
    __asm mov fp, ebp

    ++g_calls;
    if (!g_failed && g_calls >= g_from && (g_calls - g_from) % g_every == 0) {
        char why[256];
        char callers[200];
        Callers(fp, callers, sizeof callers);
        if (!Validate(why, sizeof why)) {
            g_failed = true;
            std::printf("[sbh check] %s: allocation %llu (%d bytes): %s\n  callers now:%s\n  last good check: %s\n",
                        test::Current().name ? test::Current().name : "?", g_calls, size, why, callers, g_lastGood);
            test::Fail(__FILE__, __LINE__, std::string("the image's small-block heap broken: ") + why);
        } else {
            std::snprintf(g_lastGood, sizeof g_lastGood, "allocation %llu, callers%s", g_calls, callers);
        }
    }
    if (g_watch && g_calls == g_watchFrom) RaiseException(kArmWatch, 0, 0, nullptr);
    std::memcpy(g_entry, g_bytes, 5);
    void* r = reinterpret_cast<void*(__cdecl*)(int)>(g_entry)(size);
    std::memcpy(g_entry, g_jump, 5);
    return r;
}

// A fault inside the heap's own code: the allocation count (for H3_SBH_FROM) and the last good check.
LONG CALLBACK OnFault(EXCEPTION_POINTERS* e) {
    const uint32_t eip = e->ContextRecord->Eip;
    if (e->ExceptionRecord->ExceptionCode == kArmWatch) {
        CONTEXT& c = *e->ContextRecord;
        c.ContextFlags |= CONTEXT_DEBUG_REGISTERS;
        c.Dr0 = g_watch;
        c.Dr7 = (c.Dr7 & ~0x000f0003u) | 0x1u | (0x1u << 16) | (0x3u << 18);  // L0, write, 4 bytes
        std::printf("[sbh watch] armed on %08x at allocation %llu\n", g_watch, g_calls);
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (e->ExceptionRecord->ExceptionCode == EXCEPTION_SINGLE_STEP && (e->ContextRecord->Dr6 & 1)) {
        CONTEXT& c = *e->ContextRecord;
        c.ContextFlags |= CONTEXT_DEBUG_REGISTERS;
        c.Dr6 = 0;
        if ((eip < 0x619000 || eip >= 0x623000) && g_watchHits < 40) {
            ++g_watchHits;
            char callers[200];
            Callers(c.Ebp, callers, sizeof callers);
            std::printf("[sbh watch] write at %08x (after eip %08x) value %08x, allocation %llu, test %s\n  callers:%s\n"
                        "  eax %08lx ebx %08lx ecx %08lx edx %08lx esi %08lx edi %08lx\n", g_watch, eip, Rd(g_watch),
                        g_calls, test::Current().name ? test::Current().name : "?", callers, c.Eax, c.Ebx, c.Ecx,
                        c.Edx, c.Esi, c.Edi);
        }
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (e->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && eip >= 0x619000 && eip < 0x623000)
    {
        const CONTEXT& c = *e->ContextRecord;
        std::printf("[sbh check] fault at %08x in allocation %llu; last good check: %s\n  eax %08lx ebx %08lx ecx "
                    "%08lx edx %08lx esi %08lx edi %08lx ebp %08lx; headers %u at %08x, search %08x\n",
                    eip, g_calls, g_lastGood, c.Eax, c.Ebx, c.Ecx, c.Edx, c.Esi, c.Edi, c.Ebp, Rd(kHeaderCount),
                    Rd(kHeaderList), Rd(0x6abcf0));
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

void Install() {
    AddVectoredExceptionHandler(1, &OnFault);
    if (const char* e = std::getenv("H3_SBH_CHECK")) g_every = uint64_t(std::max(1, std::atoi(e)));
    if (const char* f = std::getenv("H3_SBH_FROM")) g_from = std::strtoull(f, nullptr, 10);
    if (const char* w = std::getenv("H3_SBH_WATCH")) g_watch = uint32_t(std::strtoul(w, nullptr, 16));
    if (const char* w = std::getenv("H3_SBH_WATCH_FROM")) g_watchFrom = std::strtoull(w, nullptr, 10);
    g_entry = reinterpret_cast<uint8_t*>(uintptr_t(kAllocBlock));
    std::memcpy(g_bytes, g_entry, 5);
    const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&CheckedAlloc) - (uintptr_t(g_entry) + 5));
    g_jump[0] = 0xE9;
    std::memcpy(g_jump + 1, &rel, 4);
    std::memcpy(g_entry, g_jump, 5);
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    // The heap also validated after every test (after the stand blocks are given back): the test that leaves it
    // broken, when the next allocation check comes only in a later test.
    auto before = test::AfterTest();
    test::AfterTest() = [before](const char* name) {
        if (before) before(name);
        if (g_failed) return;
        char why[256];
        if (Validate(why, sizeof why)) return;
        g_failed = true;
        std::printf("[sbh check] after %s (allocation %llu): %s\n  last good check: %s\n", name, g_calls, why,
                    g_lastGood);
        test::Fail(__FILE__, __LINE__, std::string("the image's small-block heap broken after the test: ") + why);
    };
    std::printf("[sbh check] every %llu allocation(s) from %llu\n", g_every, g_from);
}

}  // namespace sbhcheck
