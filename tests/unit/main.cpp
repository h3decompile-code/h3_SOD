#include <windows.h>

#include <dbghelp.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "test.h"

#pragma comment(lib, "dbghelp.lib")

namespace {

// The words of the crashed thread's stack that point into a module: "module+offset", the calls among them.
void PrintStack(uintptr_t sp) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(reinterpret_cast<const void*>(sp), &mbi, sizeof mbi) || mbi.State != MEM_COMMIT) return;
    const uintptr_t* const end = reinterpret_cast<const uintptr_t*>(static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize);
    constexpr int kShown = 24;
    int shown = 0;
    for (const uintptr_t* q = reinterpret_cast<const uintptr_t*>(sp); q < end && shown < kShown; ++q) {
        HMODULE module = nullptr;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                reinterpret_cast<const char*>(*q), &module) || !module) continue;
        char name[MAX_PATH] = "";
        GetModuleFileNameA(module, name, sizeof name);
        const char* base = std::strrchr(name, '\\');
        std::fprintf(stderr, "[crash]   sp+%zx %s+0x%zx\n", size_t(reinterpret_cast<uintptr_t>(q) - sp), base ? base + 1 : name,
                     size_t(*q - reinterpret_cast<uintptr_t>(module)));
        ++shown;
    }
    std::fflush(stderr);
}

// A crash names its test, the module and the offset, and leaves <exe>.crash.dmp beside the program: a run started from
// a script leaves no record of Windows' own.
LONG WINAPI CrashFilter(EXCEPTION_POINTERS* e) {
    const EXCEPTION_RECORD& r = *e->ExceptionRecord;
    HMODULE module = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       static_cast<const char*>(r.ExceptionAddress), &module);
    char name[MAX_PATH] = "no module";
    if (module) GetModuleFileNameA(module, name, sizeof name);
    std::fprintf(stderr, "[crash] %s: exception %08lx at %s +0x%zx, thread %lu", test::Current().name ? test::Current().name : "no test",
                 r.ExceptionCode, name, size_t(r.ExceptionAddress) - size_t(module), GetCurrentThreadId());
    for (DWORD i = 0; i < r.NumberParameters && i < EXCEPTION_MAXIMUM_PARAMETERS; ++i)
        std::fprintf(stderr, " %zx", size_t(r.ExceptionInformation[i]));
    std::fprintf(stderr, "\n");
    std::fflush(stderr);
#ifdef _WIN64
    PrintStack(e->ContextRecord->Rsp);
#else
    PrintStack(e->ContextRecord->Esp);
#endif
    char exe[MAX_PATH] = "";
    GetModuleFileNameA(nullptr, exe, sizeof exe);
    const HANDLE file = CreateFileA((std::string(exe) + ".crash.dmp").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION info{GetCurrentThreadId(), e, FALSE};
        if (!MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file,
                               MINIDUMP_TYPE(MiniDumpWithDataSegs | MiniDumpWithIndirectlyReferencedMemory), &info, nullptr, nullptr))
            std::fprintf(stderr, "[crash] no dump: %08lx\n", GetLastError());
        CloseHandle(file);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

// h3_unit [filter]: runs the tests whose name contains the filter.
int main(int argc, char** argv) {
    SetUnhandledExceptionFilter(&CrashFilter);
    return test::RunAll(argc > 1 ? argv[1] : nullptr) ? 1 : 0;
}
