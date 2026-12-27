#pragma once
// Reference for diff tests: the game exe image loaded into the test process. Three builds:
//   GOG — the original English HEROES3.EXE (GOG Complete, engine 3.2; Reference\GOG_Complete) — the reference since
//         2026-10-18 (the build homm3-decomp reconstructs);
//   RUS — Original\Heroes3.exe (Russian SoD 3.2) — the second reference;
//   ENG — Original\_HD3_Data\Heroes3.exe (the English exe HD Mod regenerates: other icons, 9 functions changed) — kept
//         for the HD integration (h3_difftest --eng).
// The file is only read. The image is placed at its own base address 0x400000 (the exe has no relocations), system
// DLL imports are resolved for real, game DLL imports (_HD3_/mss32, smackw32, binkw32, ...) go to traps: a call
// prints the name and terminates the process. The image CRT is initialized as in WinMainCRTStartup up to _cinit: the
// game's global constructors and WinMain are not called (from _cinit — only FPU and C initializers). HD Mod itself
// (its DLL and hooks) is not loaded.
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

#include "h3/res/build_map.h"

namespace ref {

enum class Build { Eng, Rus, Gog };
Build CurrentBuild();  // build of the loaded image
const char* BuildName(Build b);

// The GOG address of an ENG HD one (h3::res::GogFromEng); an unknown address ends the process with its value.
uint32_t GogOf(uint32_t eng);

// Address in the builds, written as {ENG HD, RUS}; converts to the address of the loaded one (GOG: translated from
// the ENG one). Pairs come from re\match\eng_rus_map.csv (functions; all the used ones have identical code) and
// re\match\data_map.csv (globals).
struct Addr {
    uint32_t eng, rus;
    operator uint32_t() const {
        switch (CurrentBuild()) {
        case Build::Rus: return rus;
        case Build::Gog: return eng ? GogOf(eng) : 0;  // {0, 0}: no address
        default: return eng;
        }
    }
};

// An exe table struct (only uint32_t addresses, 0 = none) written with ENG HD addresses, translated for GOG.
template <class T>
void ToBuild(T& t) {
    static_assert(std::is_trivially_copyable<T>::value && sizeof(T) % 4 == 0, "a struct of addresses");
    if (CurrentBuild() != Build::Gog) return;
    uint32_t w[sizeof(T) / 4];
    std::memcpy(w, &t, sizeof w);
    for (uint32_t& v : w)
        if (v) v = GogOf(v);
    std::memcpy(&t, w, sizeof w);
}
// The table struct of the loaded build: T{} (ENG HD), T::Rus(), or T{} translated (GOG).
template <class T>
T ExeFor() {
    if (CurrentBuild() == Build::Rus) return T::Rus();
    T t{};
    ToBuild(t);
    return t;
}
// The exe file of the loaded build.
std::string ExePath();
std::string ExePath(Build b);

// Addresses {ENG, RUS}. Source: the markup in re\ghidra (see docs\findings.md).
namespace addr {
constexpr ref::Addr kHeapInit = {0x62151a, 0x6205ba};     // int __cdecl _heap_init(int mtflag)
constexpr ref::Addr kMtInit = {0x61d85c, 0x61c8fc};       // int __cdecl _mtinit(void)
constexpr ref::Addr kIoInit = {0x620e16, 0x61feb6};       // void __cdecl _ioinit(void)
constexpr ref::Addr kFpInitPtr = {0x68f728, 0x68e748};    // FPU initializer pointer (_cinit calls it if not 0)
constexpr ref::Addr kXiBegin = {0x65f1ec, 0x65e214};      // C initializers __xi_a..__xi_z (incl. __initstdio)
constexpr ref::Addr kXiEnd = {0x65f200, 0x65e228};
constexpr ref::Addr kLodBsearch = {0x4facf0, 0x4faa10};   // void __thiscall (H3Lod*, uint lo, uint hi, const char* name) -> this+0x118
constexpr ref::Addr kUncompress = {0x6071a0, 0x606240};   // int __fastcall uncompress(dest, uLong* destLen, source, sourceLen) (zlib 1.1.3)
constexpr ref::Addr kLodCreate = {0x559420, 0x559620};    // H3Lod* __thiscall H3Lod::Create(H3Lod*, const char* name)
constexpr ref::Addr kLodLoad = {0x4faf30, 0x4fac50};      // int __thiscall (archive = H3Lod+4, const char* path,
                                                          // int flags): 0 — success
constexpr ref::Addr kLodListsInit = {0x559560, 0x559760}; // void __cdecl () — fills the search list table 0x69d5a0
constexpr ref::Addr kLodSetFind = {0x55d1f0, 0x55cfd0};   // archive(H3Lod+4)* __fastcall (const char* name) —
                                                          // list 1 of the current mode
constexpr ref::Addr kTextFileCtor = {0x5bbf90, 0x5bc000};  // H3TextFile* __thiscall (this[0x30], name, size, data)
constexpr ref::Addr kTextFileDtor = {0x5bc1c0, 0x5bc230};  // void __thiscall (this) — frees the buffer and line vector
constexpr ref::Addr kTextTableCtor = {0x5bc260, 0x5bc2d0}; // H3TextTable* __thiscall (this[0x34], name, size, data)
constexpr ref::Addr kTextTableDtor = {0x5bc560, 0x5bc5d0}; // void __thiscall (this)
constexpr ref::Addr kLodArray = {0x69d8a8, 0x69c8d8};      // 8 global H3Lod objects of 0x190 each (archive at +4)
constexpr uint32_t kLodStride = 0x190;
constexpr ref::Addr kModePtr = {0x69928c, 0x6982b4};       // int* — current resource mode
constexpr ref::Addr kResMgrInit = {0x559640, 0x559840};    // C++ initializer of the resource manager
                                                           // (constructor 0x55d2b0 + atexit)
constexpr ref::Addr kResMgr = {0x69e560, 0x69d590};        // VC6 std::set: +4 Node* head, +0xC size
constexpr ref::Addr kResMgrNil = {0x69e604, 0x69d624};     // Node* _Nil (shared by all trees of this type)
}  // namespace addr

// The low addresses of a Windows process are taken by the loader (heap, NLS) even before main, so the test restarts
// itself as a suspended child process and reserves 0x400000.. in it before the loader starts. In the parent returns
// true and the child process exit code; in the child — false (continue the tests).
bool RunInReservedChild(int& exitCode);

// Loads the image and initializes its CRT. A repeated call does nothing. false — error text in err.
bool LoadReference(Build build, const std::string& exePath, std::string& err);

// Opens the game's 8 global H3Lod objects with its own functions (its fopen) from dataDir, fills the search list table
// (initializer 0x559760) and points the mode pointer 0x6982b4 at a test stand variable. A repeated call does nothing.
void InitRefLods(const std::string& dataDir);
// The address of the 8 H3Lod objects InitRefLods opens (addr::kLodArray unless set): SoD_SP's H3.LodTable moves them
// into its own table (the HD stand passes the address its patched static constructor holds). Before InitRefLods.
void SetRefLodArray(uint32_t address);
void SetRefMode(int mode);
int RefMode();  // the mode set last (0 until a test sets one)
// Creates the resource manager 0x69d590 (initializer 0x559840 from the C++ part of _cinit). A repeated call does
// nothing.
void InitRefResourceManager();
// Resource manager nodes in key order: {key, resource}.
struct RefCacheEntry {
    std::string key;
    void* item;
};
std::vector<RefCacheEntry> RefCacheItems();
// Replaces in the image's import table the address of a system DLL function (e.g. USER32.dll!MessageBoxA) with our own.
// false — there is no such import.
bool HookImport(const char* dll, const char* func, const void* replacement);
// The trap of a game DLL's function (LoadReference) jumps to `target` from now on: also for a hook that HD Mod has put
// on the import table's entry and that calls the entry's earlier value. false - no such trap.
bool BindTrap(const char* dll, const char* func, const void* target);

template <class R, class... A>
R CallCdecl(uint32_t a, A... args) { return reinterpret_cast<R(__cdecl*)(A...)>(a)(args...); }
template <class R, class... A>
R CallThis(uint32_t a, A... args) { return reinterpret_cast<R(__thiscall*)(A...)>(a)(args...); }
template <class R, class... A>
R CallFast(uint32_t a, A... args) { return reinterpret_cast<R(__fastcall*)(A...)>(a)(args...); }

}  // namespace ref
