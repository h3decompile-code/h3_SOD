#pragma once
// Read sites of the image's loaders (branch coverage, re/notes/branch_coverage.md): a MemoryMapFile that records
// every read the image makes through it with the call site (the return address into the image's code). A loader
// checks each read (`cmp eax, n; jae ok`, else return -1); data cut where the first read of a site starts makes
// exactly that read come back short, so one cut per site reaches every short-read exit of every loader on the path,
// together with the callers' checks of the failed result. Used by Diff_LoadGame_CutAtReads and Diff_H3m_CutAtReads.
#include <windows.h>
#include <intrin.h>

#include <cstddef>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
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

// H3_CUT_ALL=1 (GF-IO-07): the cut tests take every map and every save (and every save version).
inline bool CutAll() {
    const char* v = std::getenv("H3_CUT_ALL");
    return v && *v && *v != '0';
}

// The cut positions: the start of the first read (asking at least one byte) of each site with each caller chain, at
// most `perSite` per site; sorted, without duplicates and without `size` itself (a cut there is the whole file).
// GF-IO-07: the first read of each site is also cut inside - after 1..3 bytes of a multi-byte read (a length or a
// value read short) and in the middle of a read of 8 bytes or more (a string's or a block's body).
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
            if (*count == 0) {
                for (int k = 1; k <= 3 && k < r.n; ++k)
                    if (r.pos + size_t(k) < size) cuts.insert(r.pos + size_t(k));
                if (r.n >= 8 && r.pos + size_t(r.n / 2) < size) cuts.insert(r.pos + size_t(r.n / 2));
            }
            if ((*count)++ < perSite) cuts.insert(r.pos);
        }
    }
    return std::vector<size_t>(cuts.begin(), cuts.end());
}

// A changed file: `erase` bytes at `pos` replaced by `insert` (GF-IO-06 / GF-IO-08 / GF-IO-09).
struct Mutation {
    size_t pos = 0;
    size_t erase = 0;
    std::vector<uint8_t> insert;
    std::string what;
    std::vector<uint8_t> Apply(const std::vector<uint8_t>& data) const {
        std::vector<uint8_t> out(data.begin(), data.begin() + std::ptrdiff_t(pos));
        out.insert(out.end(), insert.begin(), insert.end());
        out.insert(out.end(), data.begin() + std::ptrdiff_t(std::min(data.size(), pos + erase)), data.end());
        return out;
    }
};

inline std::string Hex(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%x", v);
    return b;
}

// GF-IO-06 / GF-IO-09 (b): the value ladders of a field by its width - 1 byte {0, 1, 2, 7, 8, 0x7f, 0x80, 0xfe, 0xff},
// 2 bytes {0, 1, 0x7fff, 0x8000, 0xffff}, 4 bytes (counts, lengths, ids) {0, 1, 2, 0xffff, 0x10000, 0x7fffffff,
// 0x80000000, 0xffffffff}.
inline const std::vector<uint32_t>& Ladder(int width) {
    static const std::vector<uint32_t> k1 = {0, 1, 2, 7, 8, 0x7f, 0x80, 0xfe, 0xff};
    static const std::vector<uint32_t> k2 = {0, 1, 0x7fff, 0x8000, 0xffff};
    static const std::vector<uint32_t> k4 = {0, 1, 2, 0xffff, 0x10000, 0x7fffffff, 0x80000000u, 0xffffffffu};
    return width == 1 ? k1 : width == 2 ? k2 : k4;
}

// The value mutations: the first read of 1, 2 or 4 bytes of each site with each caller chain (not in `seen` yet)
// gets every value of its ladder that differs from the file's (the bytes overwritten in place). `keep(i)` picks the
// mutations taken (the sample); a site's chain is entered in `seen` either way.
template <class Keep>
inline std::vector<Mutation> ValueMutations(const std::vector<ReadAt>& log, const std::vector<uint8_t>& data, Seen& seen,
                                            Keep keep) {
    std::vector<Mutation> out;
    size_t index = 0;
    for (const ReadAt& r : log) {
        if ((r.n != 1 && r.n != 2 && r.n != 4) || r.pos + size_t(r.n) > data.size()) continue;
        if (!seen.insert({r.site, r.callers}).second) continue;
        uint32_t old = 0;
        std::memcpy(&old, data.data() + r.pos, size_t(r.n));
        for (uint32_t v : Ladder(r.n)) {
            if (v == old || !keep(index++)) continue;
            Mutation m;
            m.pos = r.pos;
            m.erase = size_t(r.n);
            m.insert.resize(size_t(r.n));
            std::memcpy(m.insert.data(), &v, size_t(r.n));
            m.what = "site " + Hex(r.site) + " at " + std::to_string(r.pos) + " (" + std::to_string(r.n) + " bytes) = " + Hex(v);
            out.push_back(std::move(m));
        }
    }
    return out;
}

// GF-IO-08: the string length ladder {0, 1, 15, 16, 31, 32, 127, 128, 255, 256, 0x7fff, 0xfffe, 0xffff, 0x10000}.
inline const std::vector<uint32_t>& StringLengths() {
    static const std::vector<uint32_t> k = {0, 1, 15, 16, 31, 32, 127, 128, 255, 256, 0x7fff, 0xfffe, 0xffff, 0x10000};
    return k;
}

// The string fields of a log: a read of `lenWidth` bytes (the length) followed at once by a read of that many bytes
// from the next position (the body; a length of 0 has no body read and is not recognised). Each site chain (of the
// length's read) once; its length and body replaced by every length of the ladder that fits the width (a 2-byte
// length: up to 0xffff), with the body by turns ASCII or high bytes (0x80..0xff) and with or without a NUL at
// len / 2: 4 variants of each length kept by `keep(i)`.
template <class Keep>
inline std::vector<Mutation> StringMutations(const std::vector<ReadAt>& log, const std::vector<uint8_t>& data, int lenWidth,
                                             Seen& seen, Keep keep) {
    std::vector<Mutation> out;
    size_t index = 0;
    for (size_t i = 0; i + 1 < log.size(); ++i) {
        const ReadAt& r = log[i];
        const ReadAt& b = log[i + 1];
        if (r.n != lenWidth || r.pos + size_t(lenWidth) > data.size()) continue;
        uint32_t len = 0;
        std::memcpy(&len, data.data() + r.pos, size_t(lenWidth));
        if (len == 0 || b.pos != r.pos + size_t(lenWidth) || uint32_t(b.n) != len || b.pos + len > data.size()) continue;
        if (!seen.insert({r.site, r.callers}).second) continue;
        for (uint32_t L : StringLengths()) {
            if (lenWidth == 2 && L > 0xffff) continue;
            for (int variant = 0; variant < 4; ++variant) {
                if (!keep(index++)) continue;
                const bool high = variant & 1, nul = (variant & 2) != 0;
                if (L == 0 && variant) continue;
                Mutation m;
                m.pos = r.pos;
                m.erase = size_t(lenWidth) + len;
                m.insert.resize(size_t(lenWidth) + L);
                std::memcpy(m.insert.data(), &L, size_t(lenWidth));
                for (uint32_t k = 0; k < L; ++k)
                    m.insert[size_t(lenWidth) + k] = uint8_t(high ? 0x80 + (k * 37 + 11) % 0x80 : 'a' + (k * 7) % 26);
                if (nul && L > 0) m.insert[size_t(lenWidth) + L / 2] = 0;
                m.what = "string at " + std::to_string(r.pos) + " (site " + Hex(r.site) + ", was " + std::to_string(len) +
                         ") = " + std::to_string(L) + (high ? " high" : " ascii") + (nul ? " NUL" : "");
                out.push_back(std::move(m));
            }
        }
    }
    return out;
}

// Distinct sites in a log.
inline size_t SiteCount(const std::vector<ReadAt>& log) {
    std::set<uint32_t> s;
    for (const ReadAt& r : log) s.insert(r.site);
    return s.size();
}

}  // namespace readsites
