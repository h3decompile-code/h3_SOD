#include "difftest/ref_image.h"

#include "h3/res/lodset.h"
#include "test.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

namespace ref {
namespace {

constexpr uintptr_t kBase = 0x400000;
constexpr size_t kReserveSize = 0x300000;  // >= SizeOfImage Heroes3.exe (0x2b5000)
constexpr const char* kChildEnv = "H3_DIFFTEST_CHILD";
bool g_loaded = false;
Build g_build = Build::Eng;
std::vector<std::string> g_stubNames;  // names of game DLL imports by trap number
std::vector<uint8_t*> g_stubCode;       // their traps

// Trap call: push <number>; mov eax, Trap; call eax. The number lies above the return address.
void __cdecl Trap(int index) {
    std::fprintf(stderr, "\n[ref] call to an unresolved game DLL import: %s\n",
                 index >= 0 && index < int(g_stubNames.size()) ? g_stubNames[index].c_str() : "?");
    std::fflush(stderr);
    ExitProcess(3);
}

uint8_t* MakeStub(int index) {
    static uint8_t* page = nullptr;
    static size_t used = 0;
    const size_t size = 12;
    if (!page || used + size > 4096) {
        page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
        used = 0;
    }
    uint8_t* p = page + used;
    used += size;
    p[0] = 0x68; std::memcpy(p + 1, &index, 4);                               // push index
    p[5] = 0xB8; uint32_t t = uint32_t(uintptr_t(&Trap)); std::memcpy(p + 6, &t, 4);  // mov eax, Trap
    p[10] = 0xFF; p[11] = 0xD0;                                               // call eax
    return p;
}

std::string Occupant(uintptr_t a) {
    MEMORY_BASIC_INFORMATION mbi{};
    VirtualQuery(reinterpret_cast<void*>(a), &mbi, sizeof(mbi));
    char buf[160];
    std::snprintf(buf, sizeof(buf), "region %p..%p, state 0x%lx, type 0x%lx", mbi.BaseAddress,
                  static_cast<uint8_t*>(mbi.BaseAddress) + mbi.RegionSize, mbi.State, mbi.Type);
    return buf;
}

}  // namespace

bool RunInReservedChild(int& exitCode) {
    if (GetEnvironmentVariableA(kChildEnv, nullptr, 0)) return false;  // we are the child process
    char self[MAX_PATH];
    GetModuleFileNameA(nullptr, self, MAX_PATH);
    SetEnvironmentVariableA(kChildEnv, "1");
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;  // the child process writes to the same streams (incl. the ctest pipe)
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION pi{};
    std::string cmd = GetCommandLineA();
    if (!CreateProcessA(self, &cmd[0], nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi)) {
        std::fprintf(stderr, "[ref] failed to restart itself: %lu\n", GetLastError());
        exitCode = 2;
        return true;
    }
    // The loader has not run yet: low addresses are free, and we get the whole image range.
    if (!VirtualAllocEx(pi.hProcess, reinterpret_cast<void*>(kBase), kReserveSize, MEM_RESERVE, PAGE_EXECUTE_READWRITE))
        std::fprintf(stderr, "[ref] failed to reserve 0x400000 in the child process: %lu\n", GetLastError());
    ResumeThread(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 2;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    exitCode = static_cast<int>(code);
    return true;
}

Build CurrentBuild() { return g_build; }
const char* BuildName(Build b) { return b == Build::Eng ? "ENG HD" : b == Build::Rus ? "RUS" : "GOG"; }

uint32_t GogOf(uint32_t eng) {
    if (const std::optional<uint32_t> g = h3::res::GogFromEng(eng)) return *g;
    std::fprintf(stderr, "\n[ref] no GOG address for ENG 0x%x (re/match/gog_eng_*map.csv)\n", eng);
    std::fflush(stderr);
    ExitProcess(4);
}

std::string ExePath(Build b) {
    switch (b) {
    case Build::Rus: return test::OriginalDir() + "/Heroes3.exe";
    case Build::Gog: {
        if (const char* e = std::getenv("H3_GOG_EXE")) if (*e) return e;
#ifdef H3_GOG_EXE
        return H3_GOG_EXE;
#else
        return std::string();
#endif
    }
    default: return test::OriginalDir() + "/_HD3_Data/Heroes3.exe";
    }
}
std::string ExePath() { return ExePath(g_build); }

bool LoadReference(Build build, const std::string& exePath, std::string& err) {
    if (g_loaded) return true;
    g_build = build;
    std::ifstream f(exePath, std::ios::binary);
    if (!f) { err = "cannot open " + exePath; return false; }
    std::vector<uint8_t> file((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(file.data());
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(file.data() + dos->e_lfanew);
    if (nt->OptionalHeader.ImageBase != kBase) { err = "unexpected ImageBase"; return false; }
    const uint32_t imageSize = nt->OptionalHeader.SizeOfImage;

    // The range is usually already reserved by the parent (RunInReservedChild); otherwise we try to take it ourselves.
    auto* base = static_cast<uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(kBase), imageSize, MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!base)
        base = static_cast<uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(kBase), imageSize, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (base != reinterpret_cast<uint8_t*>(kBase)) {
        err = "address 0x400000 is occupied: " + Occupant(kBase);
        return false;
    }
    std::memcpy(base, file.data(), nt->OptionalHeader.SizeOfHeaders);
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        uint32_t n = sec->SizeOfRawData < sec->Misc.VirtualSize || sec->Misc.VirtualSize == 0 ? sec->SizeOfRawData
                                                                                               : sec->Misc.VirtualSize;
        if (n) std::memcpy(base + sec->VirtualAddress, file.data() + sec->PointerToRawData, n);
    }

    // Imports.
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); imp->Name; ++imp) {
        const char* dll = reinterpret_cast<const char*>(base + imp->Name);
        HMODULE mod = LoadLibraryExA(dll, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto names = reinterpret_cast<IMAGE_THUNK_DATA32*>(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto iat = reinterpret_cast<IMAGE_THUNK_DATA32*>(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++iat) {
            std::string fn;
            FARPROC p = nullptr;
            if (IMAGE_SNAP_BY_ORDINAL32(names->u1.Ordinal)) {
                fn = "#" + std::to_string(IMAGE_ORDINAL32(names->u1.Ordinal));
                if (mod) p = GetProcAddress(mod, MAKEINTRESOURCEA(IMAGE_ORDINAL32(names->u1.Ordinal)));
            } else {
                fn = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name;
                if (mod) p = GetProcAddress(mod, fn.c_str());
            }
            if (!p) {
                g_stubNames.push_back(std::string(dll) + "!" + fn);
                p = reinterpret_cast<FARPROC>(MakeStub(int(g_stubNames.size()) - 1));
                g_stubCode.push_back(reinterpret_cast<uint8_t*>(p));
            }
            iat->u1.Function = static_cast<DWORD>(reinterpret_cast<uintptr_t>(p));
        }
    }

    // The image's CRT: as WinMainCRTStartup does before _cinit.
    if (!CallCdecl<int>(addr::kHeapInit, 1)) { err = "the image's _heap_init returned 0"; return false; }
    if (!CallCdecl<int>(addr::kMtInit)) { err = "the image's _mtinit returned 0"; return false; }
    CallCdecl<void>(addr::kIoInit);
    // First half of _cinit (0x61844d): FPU initialization (pointer 0x68e748) and the C initializers
    // __xi_a..__xi_z (0x65e214..0x65e228, among them __initstdio, without which fopen does not work).
    // C++ constructors of the game's global objects (__xc_a..__xc_z, 0x65d000..0x65e210) are not called.
    if (uint32_t fp = *reinterpret_cast<uint32_t*>(uint32_t(addr::kFpInitPtr))) CallCdecl<void>(fp);
    for (uint32_t p = addr::kXiBegin; p < addr::kXiEnd; p += 4)
        if (uint32_t fn = *reinterpret_cast<uint32_t*>(p)) CallCdecl<void>(fn);
    g_loaded = true;
    std::printf("[ref] %s (%s) loaded at 0x400000, traps for game DLL imports: %zu\n", exePath.c_str(),
                BuildName(build), g_stubNames.size());
    return true;
}

namespace {
int g_refMode = 0;
}

namespace {
uint32_t g_lodArray = 0;  // 0: addr::kLodArray
}  // namespace

void SetRefLodArray(uint32_t address) { g_lodArray = address; }

void InitRefLods(const std::string& dataDir) {
    static bool done = false;
    if (done) return;
    done = true;
    const char* const* kNames = h3::res::LodSet::kFileNames;  // the same order as the H3Lod objects
    static std::vector<std::string> paths(h3::res::LodSet::kLodCount);  // the path must live as long as the archive
    for (int i = 0; i < h3::res::LodSet::kLodCount; ++i) {
        const uint32_t base = g_lodArray ? g_lodArray : uint32_t(addr::kLodArray);
        void* lod = reinterpret_cast<void*>(uintptr_t(base + i * addr::kLodStride));
        void* inner = reinterpret_cast<void*>(uintptr_t(base + 4 + i * addr::kLodStride));
        CallThis<void*>(addr::kLodCreate, lod, kNames[i]);
        paths[i] = dataDir + "/" + kNames[i];
        CallThis<int>(addr::kLodLoad, inner, paths[i].c_str(), 0);
    }
    // The search list table is filled by global initializer 0x559760 (C++ part of _cinit; the test stand skips it).
    CallCdecl<void>(addr::kLodListsInit);
    int* p = &g_refMode;
    std::memcpy(reinterpret_cast<void*>(uint32_t(addr::kModePtr)), &p, 4);
}

void SetRefMode(int mode) { g_refMode = mode; }
int RefMode() { return g_refMode; }

void InitRefResourceManager() {
    static bool done = false;
    if (done) return;
    done = true;
    CallCdecl<void>(addr::kResMgrInit);
}

std::vector<RefCacheEntry> RefCacheItems() {
    // VC6 _Tree node (0x24): +0 left, +4 parent, +8 right, +0xC key char[13], +0x1C item*, +0x20 color.
    struct Walker {
        uint8_t* nil;
        std::vector<RefCacheEntry> out;
        void Go(uint8_t* n) {
            if (n == nil) return;
            Go(*reinterpret_cast<uint8_t**>(n));
            char key[13] = {};
            std::memcpy(key, n + 0xC, 12);
            out.push_back({key, *reinterpret_cast<void**>(n + 0x1C)});
            Go(*reinterpret_cast<uint8_t**>(n + 8));
        }
    } w;
    w.nil = *reinterpret_cast<uint8_t**>(uint32_t(addr::kResMgrNil));
    uint8_t* head = *reinterpret_cast<uint8_t**>(uint32_t(addr::kResMgr) + 4);
    if (!head || !w.nil) return {};  // the resource manager not made yet (InitRefResourceManager)
    w.Go(*reinterpret_cast<uint8_t**>(head + 4));
    return w.out;
}

bool BindTrap(const char* dll, const char* func, const void* target) {
    const std::string name = std::string(dll) + "!" + func;
    for (size_t i = 0; i < g_stubNames.size(); ++i)
        if (_stricmp(g_stubNames[i].c_str(), name.c_str()) == 0) {
            uint8_t* p = g_stubCode[i];
            const uint32_t to = uint32_t(uintptr_t(target));
            p[0] = 0xB8, std::memcpy(p + 1, &to, 4);  // mov eax, target
            p[5] = 0xFF, p[6] = 0xE0;                 // jmp eax
            FlushInstructionCache(GetCurrentProcess(), p, 7);
            return true;
        }
    return false;
}

bool HookImport(const char* dll, const char* func, const void* replacement) {
    auto base = reinterpret_cast<uint8_t*>(kBase);
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    bool done = false;
    for (auto imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); imp->Name; ++imp) {
        if (_stricmp(reinterpret_cast<const char*>(base + imp->Name), dll) != 0) continue;
        auto names = reinterpret_cast<IMAGE_THUNK_DATA32*>(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto iat = reinterpret_cast<IMAGE_THUNK_DATA32*>(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++iat) {
            if (IMAGE_SNAP_BY_ORDINAL32(names->u1.Ordinal)) continue;
            if (std::strcmp(reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name, func) == 0) {
                iat->u1.Function = static_cast<DWORD>(reinterpret_cast<uintptr_t>(replacement));
                done = true;
            }
        }
    }
    return done;
}

}  // namespace ref
