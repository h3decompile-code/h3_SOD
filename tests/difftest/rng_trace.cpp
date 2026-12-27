// The dynamic RNG trace (rng_trace.h).
#include "difftest/rng_trace.h"

#include <windows.h>
#include <dbghelp.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <unordered_map>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/core/random.h"
#include "test.h"

#pragma comment(lib, "dbghelp.lib")

namespace rngtrace {
namespace {

// GOG addresses: the CRT's rand and srand, the game's wrappers that call them.
uint32_t kRand = 0x617e5c, kSrand = 0x617e4f;                             // GOG; Install sets the ENG HD ones on HD's stand
constexpr uint32_t kSafeRandom = 0x50b1d0, kRandom = 0x50b230, kRandomEnd = 0x50b258;  // safeRandom runs into random
constexpr uint32_t kSRand = 0x50c5f0, kSRandEnd = 0x50c5fe;
constexpr size_t kCap = 1000000;  // entries per side

enum Kind : uint8_t { kDraw = 0, kSeed = 1 };

struct Entry {
    uint32_t site;   // image: the CALL's address; ours: the return address into the caller
    uint32_t state;  // the generator's state after the draw (the seed for a seed)
    int32_t lo, hi;
    const void* rng;  // ours: the generator
    uint16_t result;
    uint8_t kind;
    uint8_t ranged;
};

struct Side {
    std::vector<Entry> e;
    bool overflow = false;
    void Add(const Entry& x) {
        if (e.size() >= kCap) {
            overflow = true;
            return;
        }
        e.push_back(x);
    }
    void Clear() {
        e.clear();
        overflow = false;
    }
};

Side g_image, g_ours;
bool g_on = false, g_paused = false;
uint32_t g_imageLo = 0, g_imageHi = 0;
uint32_t (*g_getptd)() = nullptr;  // the image's _getptd (cdecl, returns its per-thread record)
std::string g_report;
bool g_anySite = false;  // the draws of HD's modules too, not only the image's own

bool InImage(uint32_t a) { return a >= g_imageLo && a < g_imageHi; }
uint32_t& HoldRand() { return *reinterpret_cast<uint32_t*>(uintptr_t(g_getptd()) + 0x14); }

// pushad's frame: the registers at the hook's entry; esp points at the return address.
struct Regs {
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax;
};

// rand: holdrand = holdrand * 214013 + 2531011; (holdrand >> 16) & 0x7fff (GOG 0x617e5c, as the image's code).
extern "C" void __cdecl RandBody(Regs* r) {
    uint32_t& h = HoldRand();
    h = h * 214013u + 2531011u;
    const int result = int((h >> 16) & 0x7fff);
    r->eax = uint32_t(result);
    if (!g_on || g_paused) return;
    const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(r->esp));
    const uint32_t ret = sp[0];
    if (!g_anySite && !InImage(ret)) return;
    Entry x{};
    x.state = h;
    x.result = uint16_t(result);
    x.kind = kDraw;
    if (ret >= kSafeRandom && ret < kRandomEnd) {
        // random / safeRandom: push esi; push edi; (min in EDI, max in ESI); call rand - their caller's return
        // address is the third dword above.
        x.ranged = 1;
        x.lo = int32_t(r->edi);
        x.hi = int32_t(r->esi);
        x.site = sp[3] - 5;
    } else {
        x.site = ret - 5;
    }
    g_image.Add(x);
}

// srand: holdrand = seed (GOG 0x617e4f).
extern "C" void __cdecl SrandBody(Regs* r) {
    const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(r->esp));
    const uint32_t seed = sp[1];
    HoldRand() = seed;
    if (!g_on || g_paused) return;
    const uint32_t ret = sp[0];
    if (!InImage(ret)) return;
    Entry x{};
    x.state = seed;
    x.kind = kSeed;
    x.site = (ret >= kSRand && ret < kSRandEnd ? sp[2] : ret) - 5;  // sRand: push ecx; call srand
    g_image.Add(x);
}

#if defined(_M_IX86)
__declspec(naked) void RandHook() {
    __asm {
        pushad
        push esp
        call RandBody
        add esp, 4
        popad
        ret
    }
}
__declspec(naked) void SrandHook() {
    __asm {
        pushad
        push esp
        call SrandBody
        add esp, 4
        popad
        ret
    }
}
#endif

struct Observer : h3::RandomObserver {
    void Drawn(const h3::Random& rng, bool ranged, int lo, int hi, int result, const void* caller) override {
        if (g_paused) return;
        Entry x{};
        x.site = uint32_t(uintptr_t(caller));
        x.state = rng.State();
        x.lo = lo;
        x.hi = hi;
        x.rng = &rng;
        x.result = uint16_t(result);
        x.kind = kDraw;
        x.ranged = ranged ? 1 : 0;
        g_ours.Add(x);
    }
    void Seeded(const h3::Random& rng, uint32_t seed, const void* caller) override {
        if (g_paused) return;
        Entry x{};
        x.site = uint32_t(uintptr_t(caller));
        x.state = seed;
        x.rng = &rng;
        x.kind = kSeed;
        g_ours.Add(x);
    }
};
Observer g_observer;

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

// Our caller's function: h3_difftest.map (linked with /MAP), read once on the first divergence.
struct MapSymbol {
    uint32_t rva;
    std::string name;
};
std::string OurSymbol(uint32_t address) {
    static std::vector<MapSymbol> syms;
    static uint32_t preferred = 0;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        char path[MAX_PATH] = {};
        GetModuleFileNameA(nullptr, path, MAX_PATH);
        std::string mp = path;
        const size_t dot = mp.rfind('.');
        if (dot != std::string::npos) mp = mp.substr(0, dot);
        std::ifstream f(mp + ".map");
        std::string line;
        while (std::getline(f, line)) {
            if (line.find("Preferred load address is") != std::string::npos)
                preferred = uint32_t(std::strtoul(line.substr(line.rfind(' ') + 1).c_str(), nullptr, 16));
            // " 0001:00000000       ?Name@@...   00401000 f   lib:obj"
            if (line.size() < 30 || line[0] != ' ' || line[5] != ':') continue;
            char name[1024];
            unsigned seg = 0, off = 0, va = 0;
            if (std::sscanf(line.c_str(), " %x:%x %1023s %x", &seg, &off, name, &va) != 4 || seg == 0) continue;
            syms.push_back({va, name});
        }
        for (MapSymbol& s : syms) s.rva -= preferred;
        std::sort(syms.begin(), syms.end(), [](const MapSymbol& a, const MapSymbol& b) { return a.rva < b.rva; });
    }
    const uint32_t base = uint32_t(uintptr_t(GetModuleHandleA(nullptr)));
    char buf[64];
    std::snprintf(buf, sizeof buf, "0x%08x", address);
    if (address < base || syms.empty()) return buf;
    const uint32_t rva = address - base;
    auto it = std::upper_bound(syms.begin(), syms.end(), rva, [](uint32_t v, const MapSymbol& s) { return v < s.rva; });
    if (it == syms.begin()) return buf;
    --it;
    char und[1024];
    std::string name = it->name;
    if (UnDecorateSymbolName(it->name.c_str(), und, sizeof und, UNDNAME_NAME_ONLY)) name = und;
    std::snprintf(buf, sizeof buf, "+0x%x (rva 0x%x)", rva - it->rva, rva);
    return name + buf;
}

std::string Describe(const Entry& x, bool image) {
    char b[160];
    if (x.ranged)
        std::snprintf(b, sizeof b, "random(%d, %d) rand %u state %08x", x.lo, x.hi, unsigned(x.result), x.state);
    else
        std::snprintf(b, sizeof b, "rand %u state %08x", unsigned(x.result), x.state);
    std::string s = b;
    if (image) {
        std::snprintf(b, sizeof b, " at image site 0x%08x", x.site);
        return s + b;
    }
    return s + " at " + OurSymbol(x.site);
}

}  // namespace

bool Install() {
    const char* e = std::getenv("H3_RNG_TRACE");
    if (e && std::strcmp(e, "0") == 0) return false;
    if (std::getenv("H3_COVERAGE")) return false;
    // On HD's stand (the ENG HD exe) only on request: H3_RNG_TRACE=1. (random, safeRandom and sRand are at the same place.)
    if (ref::CurrentBuild() != ref::Build::Gog) {
        if (ref::CurrentBuild() != ref::Build::Eng || !e || std::strcmp(e, "1") != 0) return false;
        if (g_on) return true;
        kRand = 0x61842c, kSrand = 0x61841f;
        g_getptd = reinterpret_cast<uint32_t (*)()>(uintptr_t(0x61d8c3));  // (rand starts with the mods' own jump)
        g_anySite = true;
    }
#if defined(_M_IX86)
    const auto* base = reinterpret_cast<const uint8_t*>(uintptr_t(0x400000));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    g_imageLo = 0x400000;
    g_imageHi = 0x400000 + nt->OptionalHeader.SizeOfImage;
    // rand and srand start with `call _getptd` (e8 rel32).
    const uint8_t* r = reinterpret_cast<const uint8_t*>(uintptr_t(kRand));
    const uint8_t* s = reinterpret_cast<const uint8_t*>(uintptr_t(kSrand));
    if (!g_getptd) {
        if (r[0] != 0xe8 || s[0] != 0xe8) return false;
        int32_t rel;
        std::memcpy(&rel, r + 1, 4);
        g_getptd = reinterpret_cast<uint32_t (*)()>(uintptr_t(kRand + 5 + rel));
    }
    JumpTo(kRand, reinterpret_cast<const void*>(&RandHook));
    JumpTo(kSrand, reinterpret_cast<const void*>(&SrandHook));
    h3::Random::observer = &g_observer;
    g_on = true;
    auto before = test::AfterTest();
    test::AfterTest() = [before](const char* name) {
        if (before) before(name);
        Reset();
    };
    return true;
#else
    return false;
#endif
}

bool On() { return g_on; }
uint32_t ImageState() { return HoldRand(); }

void Reset() {
    g_image.Clear();
    g_ours.Clear();
}

const std::string& LastReport() { return g_report; }

// The draws on both sides since the last comparison, our generators' and copies' alike (a port may draw on a copy of
// the generator and hand it back). The anchor is our generator's current state: the image's last draw that reached
// it, then back along the image's draws while ours has a draw with the same state (the LCG's states are a chain: a
// count that differs anywhere breaks it). Where both drew in a range, the ranges must be equal. When the states differ
// (diagnose), the first draw after the last state both reached is reported.
namespace {
std::string Where(const char* where) {
    return where ? where : test::Current().name ? test::Current().name : "?";
}
std::string Context(const std::vector<const Entry*>& img, size_t i,
                    const std::unordered_map<uint32_t, const Entry*>& ours) {
    std::string s;
    for (size_t c = std::min<size_t>(i, 3); c > 0; --c) {
        const Entry& a = *img[i - c];
        const auto it = ours.find(a.state);
        s += "\n    before -" + std::to_string(c) + ": image " + Describe(a, true) +
             (it != ours.end() ? " | ours " + Describe(*it->second, false) : std::string(" | ours -"));
    }
    return s;
}
void Collect(std::vector<const Entry*>& img, std::unordered_map<uint32_t, const Entry*>& ours) {
    for (const Entry& x : g_image.e)
        if (x.kind == kDraw) img.push_back(&x);
    for (const Entry& x : g_ours.e)
        if (x.kind == kDraw) ours[x.state] = &x;
}
bool Report(const std::string& r) {
    g_report = r;
    std::printf("%s\n", r.c_str());
    return false;
}
}  // namespace

bool Compare(const h3::Random& ours, const char* where) {
    if (!g_on) return true;
    std::vector<const Entry*> img, seq;
    std::unordered_map<uint32_t, const Entry*> our;
    Collect(img, our);
    // Our draws in order, by state: a state repeats after a seed the game takes again (hero::checkLevel's sRand of a
    // hero's seed), so the pairing walks back in order (each image draw with our latest earlier draw of its state).
    std::unordered_map<uint32_t, std::vector<size_t>> byState;
    for (const Entry& x : g_ours.e)
        if (x.kind == kDraw) {
            byState[x.state].push_back(seq.size());
            seq.push_back(&x);
        }
    std::string report;
    size_t e = img.size();
    while (e > 0 && img[e - 1]->state != ours.State()) --e;
    size_t limit = seq.size();  // our draws paired so far start here
    for (size_t i = e; i-- > 0;) {
        const Entry& a = *img[i];
        const auto it = byState.find(a.state);
        if (it == byState.end()) break;  // the sync: before it the sides drew apart (a seed both took since)
        const std::vector<size_t>& v = it->second;
        const auto pos = std::lower_bound(v.begin(), v.end(), limit);
        if (pos == v.begin()) break;
        limit = *(pos - 1);
        const Entry& b = *seq[limit];
        if (a.ranged && b.ranged && (a.lo != b.lo || a.hi != b.hi)) {
            report = "[rng] " + Where(where) + ": range: image " + Describe(a, true) + " | ours " + Describe(b, false) +
                     Context(img, i, our);
            break;
        }
    }
    Reset();
    return report.empty() ? true : Report(report);
}

// The states differ: where the draws part.
static void Diagnose(const h3::Random& ours, uint32_t imageState, const char* where) {
    std::vector<const Entry*> img;
    std::unordered_map<uint32_t, const Entry*> our;
    Collect(img, our);
    char b[128];
    std::snprintf(b, sizeof b, "[rng] %s: state image %08x ours %08x", Where(where).c_str(), imageState, ours.State());
    std::string r = b;
    size_t last = img.size();
    for (size_t i = img.size(); i-- > 0;)
        if (our.count(img[i]->state)) {
            last = i;
            break;
        }
    if (last == img.size()) {
        r += img.empty() ? std::string(": the image drew nothing") : ": no common state; the image's last " +
                                                                        Describe(*img.back(), true);
    } else if (last + 1 < img.size()) {
        r += ": after the common " + Describe(*img[last], true) + " the image draws " + Describe(*img[last + 1], true) +
             Context(img, last + 1, our);
    } else {
        r += ": the image stops at " + Describe(*img[last], true) + "; ours draws on" + Context(img, last + 1, our);
    }
    Report(r);
}

bool SameRng(uint32_t imageRand, h3::Random& ours, const char* where) {
    bool traced = true;
    if (g_on) {
        const uint32_t imageState = HoldRand();
        if (imageState != ours.State()) {
            Diagnose(ours, imageState, where);
            Reset();
        } else {
            traced = Compare(ours, where);
        }
    }
    Pause p;
    const int theirs = ref::CallCdecl<int>(imageRand);
    const int mine = ours.Next();
    return traced && theirs == mine;
}

Pause::Pause() : was(g_paused) { g_paused = true; }
Pause::~Pause() { g_paused = was; }

}  // namespace rngtrace
