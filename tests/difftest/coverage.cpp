#include "difftest/coverage.h"

#include "test.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

namespace cov {
namespace {

constexpr uint32_t kBase = 0x400000;
constexpr uint32_t kSpan = 0x300000;  // >= the image's size (ref_image.cpp kReserveSize)

// kRefusedHit: reached only in segments where ours refused, and armed again (Segment).
enum : uint8_t { kNone = 0, kArmed = 1, kHit = 2, kDisarmed = 3, kRefusedHit = 4 };

bool g_active = false;
std::vector<uint8_t> g_state;    // per byte of the image: kNone or the block's state
std::vector<uint8_t> g_orig;     // the original byte of an armed block start
std::vector<uint16_t> g_test;    // the first test that reached it (index + 1 into g_tests)
std::vector<uint8_t> g_compared; // 1: reached in a segment without a refusal of ours
std::vector<uint32_t> g_pending; // the blocks reached in the current segment (offsets)
std::vector<const char*> g_tests;
const char* g_lastName = nullptr;
uint16_t g_lastIndex = 0;
std::string g_out;
CRITICAL_SECTION g_lock;

uint16_t TestIndex() {
    const char* name = test::Current().name;
    if (!name) name = "(outside tests)";
    if (name != g_lastName) {
        g_lastName = name;
        g_lastIndex = 0;
        for (size_t i = 0; i < g_tests.size(); ++i)
            if (g_tests[i] == name) g_lastIndex = uint16_t(i + 1);
        if (!g_lastIndex) {
            g_tests.push_back(name);
            g_lastIndex = uint16_t(g_tests.size());
        }
    }
    return g_lastIndex;
}

// A block reached (its byte restored by the caller): the first time, or again after a refused segment.
void Reached(uint32_t i) {
    if (g_state[i] != kArmed && g_state[i] != kRefusedHit) return;
    g_state[i] = kHit;
    g_test[i] = TestIndex();
    g_pending.push_back(i);
}

LONG CALLBACK OnBreakpoint(EXCEPTION_POINTERS* e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_BREAKPOINT) return EXCEPTION_CONTINUE_SEARCH;
    const uint32_t at = uint32_t(uintptr_t(e->ExceptionRecord->ExceptionAddress));
    if (at < kBase || at >= kBase + kSpan) return EXCEPTION_CONTINUE_SEARCH;
    const uint32_t i = at - kBase;
    if (g_state[i] == kNone) return EXCEPTION_CONTINUE_SEARCH;
    EnterCriticalSection(&g_lock);
    uint8_t* p = reinterpret_cast<uint8_t*>(uintptr_t(at));
    if (*p == 0xCC) *p = g_orig[i];  // a patch that saved the int3 may have put it back: restore it again
    Reached(i);
    LeaveCriticalSection(&g_lock);
    e->ContextRecord->Eip = at;  // resume at the restored instruction
    return EXCEPTION_CONTINUE_EXECUTION;
}

}  // namespace

bool Install(const std::string& blocksPath, std::string& err) {
    std::ifstream f(blocksPath);
    if (!f) { err = "cannot open the block list " + blocksPath; return false; }
    const char* out = std::getenv("H3_COVERAGE");
    g_out = out ? out : "";
    if (!g_out.empty()) {  // absolute: child processes of the harness may run elsewhere
        char full[MAX_PATH];
        if (GetFullPathNameA(g_out.c_str(), MAX_PATH, full, nullptr)) {
            g_out = full;
            SetEnvironmentVariableA("H3_COVERAGE", full);
        }
    }
    // A test that starts the harness again (Diff_E2EMenu's cases) passes H3_COVERAGE on: the child writes
    // <out>.<pid>.csv next to it instead of overwriting the run's file (branch_coverage.py hits takes both).
    char owner[32] = {};
    if (GetEnvironmentVariableA("H3_COVERAGE_OWNER", owner, sizeof owner) && !g_out.empty())
        g_out += "." + std::to_string(GetCurrentProcessId()) + ".csv";
    else
        SetEnvironmentVariableA("H3_COVERAGE_OWNER", std::to_string(GetCurrentProcessId()).c_str());
    g_state.assign(kSpan, kNone);
    g_orig.assign(kSpan, 0);
    g_test.assign(kSpan, 0);
    g_compared.assign(kSpan, 0);
    InitializeCriticalSection(&g_lock);
    // The image's sections: arm only inside executable ones.
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(uintptr_t(kBase));
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(uintptr_t(kBase + dos->e_lfanew));
    std::vector<std::pair<uint32_t, uint32_t>> code;
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (int s = 0; s < nt->FileHeader.NumberOfSections; ++s, ++sec)
        if (sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)
            code.push_back({kBase + sec->VirtualAddress, kBase + sec->VirtualAddress + sec->Misc.VirtualSize});
    std::string line;
    size_t armed = 0, skipped = 0;
    while (std::getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;
        const uint32_t at = uint32_t(std::strtoul(line.c_str(), nullptr, 16));
        bool inCode = false;
        for (const auto& c : code) inCode |= at >= c.first && at < c.second;
        uint8_t* p = reinterpret_cast<uint8_t*>(uintptr_t(at));
        if (!inCode || *p == 0xCC) { ++skipped; continue; }
        g_orig[at - kBase] = *p;
        g_state[at - kBase] = kArmed;
        *p = 0xCC;
        ++armed;
    }
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    AddVectoredExceptionHandler(1, &OnBreakpoint);
    g_active = true;
    std::printf("[coverage] %zu block starts armed (%zu skipped), output %s\n", armed, skipped, g_out.c_str());
    return true;
}

bool Active() { return g_active; }

bool Owns(const EXCEPTION_POINTERS* e) {
    if (!g_active || e->ExceptionRecord->ExceptionCode != EXCEPTION_BREAKPOINT) return false;
    const uint32_t at = uint32_t(uintptr_t(e->ExceptionRecord->ExceptionAddress));
    return at >= kBase && at < kBase + kSpan && g_state[at - kBase] != kNone;
}

uint8_t Byte(uint32_t at) {
    const uint8_t b = *reinterpret_cast<const uint8_t*>(uintptr_t(at));
    if (!g_active || at < kBase || at >= kBase + kSpan) return b;
    const uint32_t i = at - kBase;
    return g_state[i] != kNone && b == 0xCC ? g_orig[i] : b;
}

void ReadCode(uint32_t at, void* dst, size_t n) {
    uint8_t* d = static_cast<uint8_t*>(dst);
    for (size_t k = 0; k < n; ++k) d[k] = Byte(at + uint32_t(k));
}

void Disarm(uint32_t at, size_t n) {
    if (!g_active) return;
    EnterCriticalSection(&g_lock);
    for (uint32_t a = at; a < at + n; ++a) {
        if (a < kBase || a >= kBase + kSpan) continue;
        const uint32_t i = a - kBase;
        if (g_state[i] == kNone) continue;
        uint8_t* p = reinterpret_cast<uint8_t*>(uintptr_t(a));
        if (*p == 0xCC) *p = g_orig[i];
        if (g_state[i] == kArmed) g_state[i] = kDisarmed;
    }
    LeaveCriticalSection(&g_lock);
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
}

void Visit(uint32_t at) {
    if (!g_active || at < kBase || at >= kBase + kSpan) return;
    const uint32_t i = at - kBase;
    if (g_state[i] == kNone) return;
    EnterCriticalSection(&g_lock);
    uint8_t* p = reinterpret_cast<uint8_t*>(uintptr_t(at));
    if (*p == 0xCC) *p = g_orig[i];
    Reached(i);
    LeaveCriticalSection(&g_lock);
}

void Segment(bool refused) {
    if (!g_active) return;
    EnterCriticalSection(&g_lock);
    bool armed = false;
    for (const uint32_t i : g_pending) {
        if (!refused) {
            g_compared[i] = 1;
        } else if (!g_compared[i] && g_state[i] == kHit) {
            g_state[i] = kRefusedHit;
            uint8_t* p = reinterpret_cast<uint8_t*>(uintptr_t(kBase + i));
            if (*p == g_orig[i]) {  // a patch over it keeps its bytes (the block stays reached, not compared)
                *p = 0xCC;
                armed = true;
            }
        }
    }
    g_pending.clear();
    LeaveCriticalSection(&g_lock);
    if (armed) FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
}

void Rearm(uint32_t at, size_t n) {
    if (!g_active) return;
    EnterCriticalSection(&g_lock);
    for (uint32_t a = at; a < at + n; ++a) {
        if (a < kBase || a >= kBase + kSpan) continue;
        const uint32_t i = a - kBase;
        if (g_state[i] != kArmed) continue;
        uint8_t* p = reinterpret_cast<uint8_t*>(uintptr_t(a));
        if (*p == g_orig[i]) *p = 0xCC;
    }
    LeaveCriticalSection(&g_lock);
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
}

void Flush(bool quiet) {
    if (!g_active || g_out.empty()) return;
    std::FILE* f = std::fopen(g_out.c_str(), "w");
    if (!f) return;
    std::fprintf(f, "block,test,compared\n");
    size_t hit = 0, armed = 0, disarmed = 0, compared = 0;
    for (uint32_t i = 0; i < kSpan; ++i) {
        if (g_state[i] == kHit || g_state[i] == kRefusedHit) {
            ++hit;
            compared += g_compared[i];
            const uint16_t t = g_test[i];
            std::fprintf(f, "0x%08x,%s,%d\n", kBase + i, t && t <= g_tests.size() ? g_tests[t - 1] : "?",
                         int(g_compared[i]));
        } else if (g_state[i] == kDisarmed) {
            ++disarmed;
            std::fprintf(f, "0x%08x,!disarmed\n", kBase + i);
        } else if (g_state[i] == kArmed) {
            ++armed;
        }
    }
    std::fclose(f);
    if (!quiet)
        std::printf("[coverage] %zu blocks reached (%zu compared), %zu not, %zu disarmed: %s\n", hit, compared, armed,
                    disarmed, g_out.c_str());
}

}  // namespace cov
