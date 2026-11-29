#pragma once
// Read sites of the image's loaders (branch coverage, re/notes/branch_coverage.md): a MemoryMapFile that records
// every read the image makes through it with the call site (the return address into the image's code). A loader
// checks each read (`cmp eax, n; jae ok`, else return -1); data cut where the first read of a site starts makes
// exactly that read come back short, so one cut per site reaches every short-read exit of every loader on the path,
// together with the callers' checks of the failed result. Used by Diff_LoadGame_CutAtReads and Diff_H3m_CutAtReads.
#include <windows.h>
#include <intrin.h>

#include <cstddef>
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

#include "h3/map/h3m_io.h"

namespace readsites {

struct ReadAt {
    size_t pos;         // the file position the read starts at
    int n;              // the bytes asked
    uint32_t site;      // the return address into the image
    uint32_t callers;   // a hash of the two return addresses above it (the image's EBP chain), 0 if not found
};

// The image's EBP frame chain above a read: the two return addresses after `site` (a loader reached from different
// callers takes their own failure checks). `ebp` is the image function's frame pointer at its call.
// `sp` is a stack address of the read (frames above it are within 1 MB and grow upwards).
// Coverage round 29: the frame must lie inside this thread's stack (the TIB's StackBase). The image's functions
// without a frame pointer leave EBP as data; the old bound (sp + 1 MB) let such a value point past the stack's top,
// and reading it faulted where nothing was mapped there (Diff_LoadGame_CutAtReads died silently in a H3_FULL run).
inline int g_outsideStack = 0;  // frames refused by the stack's top that the old bound took (reported by the test)
inline uint32_t CallerHash(uint32_t ebp, uintptr_t sp) {
    const uintptr_t top = uintptr_t(reinterpret_cast<const NT_TIB*>(NtCurrentTeb())->StackBase);
    uint32_t h = 0;
    for (int depth = 0; depth < 2; ++depth) {
        if (ebp <= sp || ebp % 4) break;
        if (uintptr_t(ebp) + 8 > top) {
            if (ebp + 8 <= sp + 0x100000) ++g_outsideStack;
            break;
        }
        const uint32_t* frame = reinterpret_cast<const uint32_t*>(uintptr_t(ebp));
        const uint32_t ret = frame[1];
        if (ret < 0x401000 || ret >= 0x640000) break;  // the image's code
        h = h * 0x9e3779b1u + ret;
        sp = ebp;
        ebp = frame[0];
    }
    return h;
}

class LogFile : public h3::map::MemoryMapFile {
public:
    LogFile(std::vector<uint8_t> data, std::vector<ReadAt>* log, size_t failAt = SIZE_MAX)
        : MemoryMapFile(std::move(data), failAt), log_(log) {}
    int Read(void* buf, int n) override;

private:
    std::vector<readsites::ReadAt>* log_;
};

// Built with a frame pointer: the slot below the return address holds the image's EBP.
#pragma optimize("y", off)
__declspec(noinline) inline int LogFile::Read(void* buf, int n) {
    if (log_) {
        const uint32_t* ret = static_cast<const uint32_t*>(_AddressOfReturnAddress());
        log_->push_back({Position(), n, uint32_t(uintptr_t(_ReturnAddress())), CallerHash(ret[-1], uintptr_t(ret))});
    }
    return MemoryMapFile::Read(buf, n);
}
#pragma optimize("", on)

// Read sites already cut: (site, callers). Shared by the loads of one test so each site is cut once per caller chain.
using Seen = std::set<std::pair<uint32_t, uint32_t>>;

// The cut positions: the start of the first read (asking at least one byte) of each site with each caller chain, at
// most `perSite` per site; sorted, without duplicates and without `size` itself (a cut there is the whole file).
inline std::vector<size_t> CutPositions(const std::vector<ReadAt>& log, size_t size, Seen& seen, size_t perSite = 8) {
    std::vector<std::pair<uint32_t, size_t>> perSiteCount;
    std::set<size_t> cuts;
    for (const ReadAt& r : log) {
        if (r.n > 0 && r.pos < size && seen.insert({r.site, r.callers}).second) {
            size_t* count = nullptr;
            for (auto& [s, c] : perSiteCount)
                if (s == r.site) count = &c;
            if (!count) {
                perSiteCount.push_back({r.site, 0});
                count = &perSiteCount.back().second;
            }
            if ((*count)++ < perSite) cuts.insert(r.pos);
        }
    }
    return std::vector<size_t>(cuts.begin(), cuts.end());
}

// Distinct sites in a log.
inline size_t SiteCount(const std::vector<ReadAt>& log) {
    std::set<uint32_t> s;
    for (const ReadAt& r : log) s.insert(r.site);
    return s.size();
}

}  // namespace readsites
