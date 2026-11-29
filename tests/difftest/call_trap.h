#pragma once
// Generic traps for the image's callees (x86 only): a jump at the callee's start into a small thunk that hands the
// call (ecx, edx, the stack arguments) to a C++ handler and returns its value, popping the callee's own arguments for
// the callee-cleanup conventions (thiscall, stdcall, fastcall). Used by the call-sequence diff tests: each trapped
// callee logs its call in the same words as our host's method and answers a scripted value.
#include <windows.h>

#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "difftest/ui_stand.h"

namespace calltrap {

struct Call {
    uint32_t ecx = 0, edx = 0;
    const uint32_t* args = nullptr;  // the stack arguments (args[0] is the first after the return address)
    uint32_t returnAddress = 0;
    uint32_t A(int i) const { return args[i]; }
    int32_t I(int i) const { return int32_t(args[i]); }
    float F(int i) const {
        float f;
        std::memcpy(&f, &args[i], 4);
        return f;
    }
};

enum class Conv { Cdecl, Callee };  // Callee: thiscall / stdcall / fastcall (the callee pops its stack arguments)

struct Trap {
    std::function<uint32_t(const Call&)> fn;
    uint32_t popBytes = 0;
};

namespace detail {
inline uint32_t g_popBytes = 0;
inline uint32_t __stdcall Dispatch(Trap* t, uint32_t ecx, uint32_t edx, const uint32_t* stack) {
    Call c;
    c.ecx = ecx, c.edx = edx, c.returnAddress = stack[0], c.args = stack + 1;
    const uint32_t r = t->fn ? t->fn(c) : 0;
    g_popBytes = t->popBytes;
    return r;
}
__declspec(naked) inline void Common() {
    __asm {
        push ebp
        mov ebp, esp
        push edx
        push ecx
        lea ecx, [ebp + 4]
        push ecx
        push dword ptr [ebp - 4]
        push dword ptr [ebp - 8]
        push eax
        call Dispatch
        mov ecx, g_popBytes
        mov esp, ebp
        pop ebp
        pop edx
        add esp, ecx
        jmp edx
    }
}
}  // namespace detail

// The traps of one test scope (restored on destruction).
class Traps {
public:
    Traps() {
        code_ = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x10000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    }
    ~Traps() {
        patches_.clear();
        if (code_) VirtualFree(code_, 0, MEM_RELEASE);
    }
    Traps(const Traps&) = delete;
    Traps& operator=(const Traps&) = delete;

    // Traps the function at `at` with `stackArgs` 4-byte stack arguments.
    void Add(uint32_t at, int stackArgs, Conv conv, std::function<uint32_t(const Call&)> fn) {
        void* p = Thunk(stackArgs, conv, std::move(fn));
        patches_.push_back(std::make_unique<uistand::BytePatch>(at, uistand::Jump(at, p)));
    }
    // A thunk without a patch (a fake vtable's slot).
    void* Thunk(int stackArgs, Conv conv, std::function<uint32_t(const Call&)> fn) {
        auto t = std::make_unique<Trap>();
        t->fn = std::move(fn);
        t->popBytes = conv == Conv::Callee ? uint32_t(4 * stackArgs) : 0u;
        uint8_t* p = code_ + used_;
        used_ += 16;
        p[0] = 0xb8;  // mov eax, imm32
        const uint32_t tp = uint32_t(uintptr_t(t.get()));
        std::memcpy(p + 1, &tp, 4);
        p[5] = 0xe9;  // jmp rel32
        const int32_t rel = int32_t(uintptr_t(&detail::Common) - uintptr_t(p + 10));
        std::memcpy(p + 6, &rel, 4);
        traps_.push_back(std::move(t));
        return p;
    }
    // A trap that logs one line built by `fmt` and returns `ret`.
    void Log(uint32_t at, int stackArgs, Conv conv, std::vector<std::string>* log,
             std::function<std::string(const Call&)> fmt, uint32_t ret = 0) {
        Add(at, stackArgs, conv, [log, fmt, ret](const Call& c) {
            log->push_back(fmt(c));
            return ret;
        });
    }

private:
    uint8_t* code_ = nullptr;
    size_t used_ = 0;
    std::vector<std::unique_ptr<Trap>> traps_;
    std::vector<std::unique_ptr<uistand::BytePatch>> patches_;
};

}  // namespace calltrap
