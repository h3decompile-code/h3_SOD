#pragma once
// Catching a C++ throw of the image. The image is not a registered module, so the OS refuses its SEH handlers and a
// throw kills the stand. ThrowCatcher patches the image's _CxxThrowException to a stub that records the thrown
// object's first dword and returns straight to CallCatching (the throwing function's frames are dropped without
// destructors; FS:[0] is put back). Only for functions whose catch handler is simple enough to emulate.
#include <windows.h>

#include <cstdint>
#include <cstring>

#include "difftest/coverage.h"
#include "difftest/ref_image.h"

namespace throwcatch {

inline constexpr ref::Addr kCxxThrowException = {0x617b07, 0x616ba7};  // stdcall(void* object, ThrowInfo*)

inline uint32_t g_savedEsp = 0, g_savedFs0 = 0, g_thrown = 0;
inline uint32_t g_throwFrom = 0;  // the return address of the image's _CxxThrowException call (the throwing site)

// Calls fn as fastcall(ecx, edx, one stack argument); returns its EAX, or 0xFFFFFFFF when it threw (value in
// g_thrown).
__declspec(naked) inline uint32_t __stdcall Inner(uint32_t /*fn*/, uint32_t /*ecx*/, uint32_t /*edx*/, uint32_t /*arg*/) {
    __asm {
        mov g_savedEsp, esp
        push dword ptr [esp + 16]
        mov ecx, [esp + 12]
        mov edx, [esp + 16]
        call dword ptr [esp + 8]
        ret 16
    }
}

__declspec(naked) inline uint32_t __stdcall CallCatching(uint32_t /*fn*/, uint32_t /*ecx*/, uint32_t /*edx*/,
                                                          uint32_t /*arg*/) {
    __asm {
        push ebp
        push ebx
        push esi
        push edi
        mov eax, fs:[0]
        mov g_savedFs0, eax
        push dword ptr [esp + 32]
        push dword ptr [esp + 32]
        push dword ptr [esp + 32]
        push dword ptr [esp + 32]
        call Inner
        mov ecx, g_savedFs0
        mov fs:[0], ecx
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret 16
    }
}

__declspec(naked) inline void __stdcall ThrowStub(void* /*object*/, void* /*info*/) {
    __asm {
        mov eax, [esp]
        mov g_throwFrom, eax
        mov eax, [esp + 4]
        mov eax, [eax]
        mov g_thrown, eax
        mov esp, g_savedEsp
        mov eax, 0xFFFFFFFF
        ret 16
    }
}

// Faults (an integer division by zero, an access violation) inside the image cannot reach an __except of ours either:
// the dispatcher stops at the image's refused SEH frames. CallGuarded runs fn under a vectored handler that, on a
// fault, returns straight to CallCatching like ThrowStub does: the result is 0xFFFFFFFE and g_fault the exception code.
// Everything fn and its callees had on the stack is dropped without unwinding (memory leaks, objects stay as they were).
inline uint32_t g_fault = 0, g_faultAt = 0;  // the code and the EIP of the last fault CallGuarded caught
inline bool g_armed = false;
inline long __stdcall FaultHandler(EXCEPTION_POINTERS* e) {
    if (!g_armed) return EXCEPTION_CONTINUE_SEARCH;
    // A C++ throw of ours (the image's are patched by ThrowCatcher) goes to its own catch.
    if (e->ExceptionRecord->ExceptionCode == 0xE06D7363) return EXCEPTION_CONTINUE_SEARCH;
    // A coverage breakpoint (H3_COVERAGE) is no fault: its own handler resumes the image.
    if (cov::Owns(e)) return EXCEPTION_CONTINUE_SEARCH;
    g_armed = false;
    g_fault = e->ExceptionRecord->ExceptionCode;
    CONTEXT* c = e->ContextRecord;
    g_faultAt = c->Eip;
    uint32_t ret;
    std::memcpy(&ret, reinterpret_cast<const void*>(uintptr_t(g_savedEsp)), 4);
    c->Esp = g_savedEsp + 4 + 16;  // Inner's ret 16
    c->Eip = ret;
    c->Eax = 0xFFFFFFFE;
    return EXCEPTION_CONTINUE_EXECUTION;
}
template <class F>
void __stdcall GuardedThunk(void* f) {
    (*static_cast<F*>(f))();
}
// Returns 0, or the exception code of a fault inside f.
template <class F>
uint32_t CallGuarded(F f) {
    static void* handler = AddVectoredExceptionHandler(1, &FaultHandler);
    (void)handler;
    g_fault = 0;
    g_armed = true;
    const uint32_t r = CallCatching(uint32_t(uintptr_t(&GuardedThunk<F>)), 0, 0, uint32_t(uintptr_t(&f)));
    g_armed = false;
    return r == 0xFFFFFFFE ? g_fault : 0;
}

// Patches the image's _CxxThrowException for the object's lifetime.
struct ThrowCatcher {
    uint32_t va;
    uint8_t saved[5];
    ThrowCatcher() : va(kCxxThrowException) {
        uint8_t* p = reinterpret_cast<uint8_t*>(uintptr_t(va));
        std::memcpy(saved, p, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&ThrowStub) - (va + 5));
        p[0] = 0xE9;
        std::memcpy(p + 1, &rel, 4);
    }
    ~ThrowCatcher() { std::memcpy(reinterpret_cast<uint8_t*>(uintptr_t(va)), saved, 5); }
};

}  // namespace throwcatch
