// AI-01 probe (opt-in, H3_AI01_PROBE=1): who writes the inner moveHero's HeroDestination slot between two calls.
// The image's outer moveHero calls the inner one (GOG 0x5267b0) from one call site; the inner's [EBP-0x28] (only its
// x is initialised: `OR word [EBP-0x28], 0x3ff`) is the dword 0x30 bytes below the caller's ESP at that call. The
// thunk replaces the call: it reads the slot on entry and on return without touching the stack below ESP, and arms a
// hardware write watchpoint (DR0) on the slot between the calls; a vectored handler logs each write that changes the
// dword (the instruction after the writer, the new value). On the next entry a value other than the previous exit's
// prints the writers in between.
#pragma once

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace ai01probe {

inline bool Enabled() {
    const char* v = std::getenv("H3_AI01_PROBE");
    return v && *v == '1';
}

struct Write {
    uint32_t eip, value;
};
inline uint32_t g_target = 0;  // the inner moveHero in the image
inline uint32_t g_ret = 0, g_eax = 0, g_entrySlot = 0, g_exitSlot = 0, g_slotAddr = 0;
inline uint32_t g_prevExit = 0, g_prevAddr = 0, g_watched = 0, g_lastSeen = 0;
inline bool g_havePrev = false, g_armed = false;
inline std::vector<Write> g_writes;
inline int g_calls = 0, g_misses = 0, g_addrChanged = 0;
inline void* g_veh = nullptr;
inline uint32_t g_savedEsp = 0;
alignas(16) inline uint8_t g_stack[0x10000];
inline uint32_t g_stackTop = 0;  // Record runs on its own stack: the image's stack below the slot stays untouched
constexpr DWORD kArm = 0xE0A10001, kDisarm = 0xE0A10002;
constexpr uint32_t kInnerFirstWrite = 0x5267d3;  // the instruction after the inner's `OR word [EBP-0x28]` (GOG)

inline LONG CALLBACK Handler(EXCEPTION_POINTERS* e) {
    CONTEXT* c = e->ContextRecord;
    const DWORD code = e->ExceptionRecord->ExceptionCode;
    if (code == kArm || code == kDisarm) {
        if (code == kArm) {
            c->Dr0 = g_watched;
            c->Dr7 = (c->Dr7 & ~0xF0003ull) | 1 | (1u << 16) | (3u << 18);  // L0, write, 4 bytes
        } else {
            c->Dr0 = 0;
            c->Dr7 &= ~0xF0003ull;
        }
        c->ContextFlags |= CONTEXT_DEBUG_REGISTERS;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (code == EXCEPTION_SINGLE_STEP && (c->Dr6 & 1)) {
        c->Dr6 = 0;
        c->ContextFlags |= CONTEXT_DEBUG_REGISTERS;
        const uint32_t v = *reinterpret_cast<const uint32_t*>(uintptr_t(g_watched));
        if (c->Eip == kInnerFirstWrite) {  // the next inner call has started: stop watching
            c->Dr0 = 0;
            c->Dr7 &= ~0xF0003ull;
            g_armed = false;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
        if (v != g_lastSeen && g_writes.size() < 64) g_writes.push_back({uint32_t(c->Eip), v});
        g_lastSeen = v;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

inline void Arm(uint32_t addr) {
    g_watched = addr;
    g_lastSeen = *reinterpret_cast<const uint32_t*>(uintptr_t(addr));
    g_armed = true;
    RaiseException(kArm, 0, 0, nullptr);
}
inline void Disarm() {
    if (!g_armed) return;
    g_armed = false;
    RaiseException(kDisarm, 0, 0, nullptr);
}

// After the inner call returned (the slot already read): judge the entry, then watch the slot until the next one.
inline void __stdcall Record() {
    ++g_calls;
    if (g_havePrev) {
        if (g_slotAddr != g_prevAddr) ++g_addrChanged;
        // only y and z (the upper 22 bits... x is ORed to -1 on entry): compare the whole dword but the x field
        if (g_slotAddr == g_prevAddr && ((g_entrySlot ^ g_prevExit) & ~0x3ffu)) {
            ++g_misses;
            std::printf("  AI-01 probe: call %d entry %08x, previous exit %08x; writers:", g_calls, g_entrySlot,
                        g_prevExit);
            for (const Write& w : g_writes) std::printf(" %08x->%08x", w.eip, w.value);
            std::printf("\n");
        }
    }
    g_writes.clear();
    g_prevExit = g_exitSlot;
    g_prevAddr = g_slotAddr;
    g_havePrev = true;
    Arm(g_slotAddr);
}

__declspec(naked) inline void Thunk() {
    __asm {
        mov g_eax, eax
        mov eax, [esp - 0x2c]  // ESP = caller's ESP - 4 (the return address): the slot is 0x2c below
        mov g_entrySlot, eax
        lea eax, [esp - 0x2c]
        mov g_slotAddr, eax
        pop eax
        mov g_ret, eax
        mov eax, g_eax
        call dword ptr [g_target]  // the same frame as the original call (ret 4 pops the argument)
        mov g_eax, eax
        mov eax, [esp - 0x34]
        mov g_exitSlot, eax
        push dword ptr [g_ret]
        mov g_savedEsp, esp
        mov esp, g_stackTop
        pushad
        pushfd
        call Record
        popfd
        popad
        mov esp, g_savedEsp
        mov eax, g_eax
        ret
    }
}

struct Session {
    bool on = false;
    explicit Session(uint32_t inner) {
        if (!Enabled()) return;
        on = true;
        g_target = inner;
        g_stackTop = uint32_t(uintptr_t(g_stack + sizeof(g_stack) - 64));
        g_veh = AddVectoredExceptionHandler(1, &Handler);
    }
    ~Session() {
        if (!on) return;
        Disarm();
        RemoveVectoredExceptionHandler(g_veh);
        std::printf("  AI-01 probe: %d inner calls, %d slot changes between calls, %d frames moved\n", g_calls,
                    g_misses, g_addrChanged);
    }
};

}  // namespace ai01probe
