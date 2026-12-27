#include "difftest/hd_stand.h"

#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <tuple>
#include <set>
#include <sstream>

namespace hd {
namespace {

std::vector<std::string> g_dialogs;

void Note(const char* caption, const char* text) {
    g_dialogs.push_back(std::string(caption ? caption : "") + ": " + (text ? text : ""));
    std::fprintf(stderr, "[hd] dialog suppressed: %s\n", g_dialogs.back().c_str());
    std::fflush(stderr);
}
std::string Narrow(const wchar_t* w) {
    if (!w) return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    return s;
}

// MessageBox*: logged; the answer is the first button (IDOK / IDYES / IDABORT), as Enter would give.
int FirstButton(UINT type) {
    switch (type & 0xf) {
    case MB_YESNO: case MB_YESNOCANCEL: return IDYES;
    case MB_ABORTRETRYIGNORE: return IDABORT;
    case MB_RETRYCANCEL: return IDRETRY;
    case MB_CANCELTRYCONTINUE: return IDCANCEL;
    default: return IDOK;
    }
}
int WINAPI BoxA(HWND, LPCSTR text, LPCSTR caption, UINT type) { Note(caption, text); return FirstButton(type); }
int WINAPI BoxW(HWND, LPCWSTR text, LPCWSTR caption, UINT type) {
    Note(Narrow(caption).c_str(), Narrow(text).c_str());
    return FirstButton(type);
}
int WINAPI BoxExA(HWND h, LPCSTR text, LPCSTR caption, UINT type, WORD) { return BoxA(h, text, caption, type); }
int WINAPI BoxExW(HWND h, LPCWSTR text, LPCWSTR caption, UINT type, WORD) { return BoxW(h, text, caption, type); }
int WINAPI BoxIndirectA(const MSGBOXPARAMSA* p) { return BoxA(nullptr, p->lpszText, p->lpszCaption, p->dwStyle); }
int WINAPI BoxIndirectW(const MSGBOXPARAMSW* p) { return BoxW(nullptr, p->lpszText, p->lpszCaption, p->dwStyle); }
int WINAPI BoxTimeoutA(HWND h, LPCSTR text, LPCSTR caption, UINT type, WORD, DWORD) { return BoxA(h, text, caption, type); }
int WINAPI BoxTimeoutW(HWND h, LPCWSTR text, LPCWSTR caption, UINT type, WORD, DWORD) { return BoxW(h, text, caption, type); }

// Network and shell: refused.
int WINAPI NoConnect(UINT_PTR, const void*, int) {
    std::fprintf(stderr, "[hd] network connect refused\n");
    return -1;  // SOCKET_ERROR
}
void* WINAPI NoInternet4(const void*, DWORD, const void*, const void*) {
    std::fprintf(stderr, "[hd] WinINet open refused\n");
    SetLastError(ERROR_ACCESS_DENIED);
    return nullptr;
}
void* WINAPI NoInternet5(const void*, DWORD, const void*, const void*, DWORD) {
    std::fprintf(stderr, "[hd] WinINet open refused\n");
    SetLastError(ERROR_ACCESS_DENIED);
    return nullptr;
}
void* WINAPI NoInternetUrl(void*, const void*, const void*, DWORD, DWORD, DWORD_PTR) {
    std::fprintf(stderr, "[hd] WinINet url refused\n");
    SetLastError(ERROR_ACCESS_DENIED);
    return nullptr;
}
long WINAPI NoDownload(void*, const void*, const void*, DWORD, void*) {
    std::fprintf(stderr, "[hd] urlmon download refused\n");
    return long(0x80004005);  // E_FAIL
}
long WINAPI NoStream(void*, const void*, void**, DWORD, void*) {
    std::fprintf(stderr, "[hd] urlmon stream refused\n");
    return long(0x80004005);
}
HINSTANCE WINAPI NoShell(HWND, const void*, const void*, const void*, const void*, INT) {
    std::fprintf(stderr, "[hd] ShellExecute refused\n");
    return reinterpret_cast<HINSTANCE>(uintptr_t(5));  // SE_ERR_ACCESSDENIED
}
BOOL WINAPI NoShellEx(void*) {
    std::fprintf(stderr, "[hd] ShellExecuteEx refused\n");
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

// Dialogs, task dialogs (HD's crash reporter "That should not have happened": Send report / Not send report):
// logged, none shown, the answer is a failure (no button chosen).
INT_PTR WINAPI NoDialogBox(HINSTANCE, const void*, HWND, void*, LPARAM) {
    Note("dialog box", "refused");
    SetLastError(ERROR_ACCESS_DENIED);
    return -1;
}
HWND WINAPI NoCreateDialog(HINSTANCE, const void*, HWND, void*, LPARAM) {
    Note("modeless dialog", "refused");
    SetLastError(ERROR_ACCESS_DENIED);
    return nullptr;
}
long WINAPI NoTaskDialog(HWND, HINSTANCE, const void*, const void*, const void*, int, const void*, int* button) {
    Note("task dialog", "refused");
    if (button) *button = IDCANCEL;
    return long(0x80004005);  // E_FAIL
}
long WINAPI NoTaskDialogIndirect(const void*, int* button, int* radio, BOOL* checked) {
    Note("task dialog", "refused");
    if (button) *button = IDCANCEL;
    if (radio) *radio = 0;
    if (checked) *checked = FALSE;
    return long(0x80004005);
}

// Unhandled exceptions end the process here, printed: no module (HD's crash reporter) installs a filter of its own.
LONG WINAPI StandFilter(EXCEPTION_POINTERS* e) {
    std::fprintf(stderr, "[hd] unhandled exception %08lx at %08x: the stand ends the process (no crash reporter)\n",
                 e->ExceptionRecord->ExceptionCode, unsigned(uintptr_t(e->ExceptionRecord->ExceptionAddress)));
    // Its module and the callers by the frame pointers.
    const auto place = [](uint32_t at) {
        HMODULE module = nullptr;
        char path[MAX_PATH] = "?";
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<const char*>(uintptr_t(at)), &module))
            GetModuleFileNameA(module, path, MAX_PATH);
        const char* name = std::strrchr(path, '\\');
        std::fprintf(stderr, "[hd]   %08x %s+0x%x\n", at, name ? name + 1 : path, at - uint32_t(uintptr_t(module)));
    };
    using Query = long(__stdcall*)(HANDLE, int, void*, unsigned long, unsigned long*);
    constexpr int kThreadStartAddress = 9;  // ThreadQuerySetWin32StartAddress
    uint32_t start = 0;
    if (const auto query = reinterpret_cast<Query>(GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryInformationThread")))
        query(GetCurrentThread(), kThreadStartAddress, &start, sizeof start, nullptr);
    std::fprintf(stderr, "[hd]   the thread began at:\n");
    place(start);
    std::fprintf(stderr, "[hd]   the callers:\n");
    place(uint32_t(e->ContextRecord->Eip));
    uint32_t frame = uint32_t(e->ContextRecord->Ebp), pair[2];
    for (int k = 0; k < 40 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(uintptr_t(frame)), pair, 8, nullptr); ++k)
        place(pair[1]), frame = pair[0];
    std::fflush(stderr);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 3);
    return EXCEPTION_EXECUTE_HANDLER;
}
LPTOP_LEVEL_EXCEPTION_FILTER WINAPI KeepStandFilter(LPTOP_LEVEL_EXCEPTION_FILTER) {
    std::fprintf(stderr, "[hd] SetUnhandledExceptionFilter refused\n");
    return &StandFilter;
}

// Vectored exception handlers: only the stand's own (a module's handler would see the first-chance faults the tests
// catch, and HD's shows its crash reporter on them). kernel32's AddVectoredExceptionHandler is ntdll's
// RtlAddVectoredExceptionHandler (a forwarded export): the accepted ones go through a trampoline holding its first
// instructions.
using AddVeh = PVOID(WINAPI*)(ULONG, PVECTORED_EXCEPTION_HANDLER);
AddVeh g_realAddVeh = nullptr;
PVOID WINAPI StandOnlyVeh(ULONG first, PVECTORED_EXCEPTION_HANDLER handler) {
    HMODULE owner = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCSTR>(handler), &owner);
    if (owner != GetModuleHandleA(nullptr)) {
        std::fprintf(stderr, "[hd] AddVectoredExceptionHandler of another module refused\n");
        return reinterpret_cast<PVOID>(uintptr_t(1));  // a non-null cookie: the caller goes on
    }
    return g_realAddVeh(first, handler);
}
// The entry must start with "mov edi,edi; push ebp; mov ebp,esp; mov edx,[ebp+0xc]" (8 bytes): they move into an
// executable trampoline that jumps back after them; then the entry is redirected. false: another entry (not hooked).
bool HookAddVeh() {
    auto entry = reinterpret_cast<uint8_t*>(GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlAddVectoredExceptionHandler"));
    static const uint8_t kStart[8] = {0x8b, 0xff, 0x55, 0x8b, 0xec, 0x8b, 0x55, 0x0c};
    if (!entry || std::memcmp(entry, kStart, 8) != 0) return false;
    auto t = static_cast<uint8_t*>(VirtualAlloc(nullptr, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!t) return false;
    std::memcpy(t, entry, 8);
    t[8] = 0xE9;
    const int32_t rel = int32_t(uintptr_t(entry + 8) - uintptr_t(t + 13));
    std::memcpy(t + 9, &rel, 4);
    FlushInstructionCache(GetCurrentProcess(), t, 16);
    g_realAddVeh = reinterpret_cast<AddVeh>(t);
    DWORD old = 0;
    if (!VirtualProtect(entry, 8, PAGE_EXECUTE_READWRITE, &old)) return false;
    entry[0] = 0xB8;
    const uint32_t target = uint32_t(reinterpret_cast<uintptr_t>(&StandOnlyVeh));
    std::memcpy(entry + 1, &target, 4);
    entry[5] = 0xFF;
    entry[6] = 0xE0;
    VirtualProtect(entry, 8, old, &old);
    FlushInstructionCache(GetCurrentProcess(), entry, 8);
    return true;
}

// New processes (a crash report sender, an updater): refused.
BOOL WINAPI NoCreateProcess(const void* app, void*, void*, void*, BOOL, DWORD, void*, const void*, void*, void*) {
    std::fprintf(stderr, "[hd] CreateProcess refused\n");
    (void)app;
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}
UINT WINAPI NoWinExec(LPCSTR, UINT) {
    std::fprintf(stderr, "[hd] WinExec refused\n");
    return 0;
}

// More network entries: refused.
int WINAPI NoWsaConnect(UINT_PTR, const void*, int, void*, void*, void*, void*) {
    std::fprintf(stderr, "[hd] network connect refused\n");
    return -1;
}
int WINAPI NoSendTo(UINT_PTR, const char*, int, int, const void*, int) {
    std::fprintf(stderr, "[hd] network sendto refused\n");
    return -1;
}
void* WINAPI NoGetHostByName(const char*) {
    std::fprintf(stderr, "[hd] name lookup refused\n");
    return nullptr;
}
int WINAPI NoGetAddrInfo(const void*, const void*, const void*, void** out) {
    std::fprintf(stderr, "[hd] name lookup refused\n");
    if (out) *out = nullptr;
    return 11001;  // WSAHOST_NOT_FOUND
}
BOOL WINAPI NoHttpSend(void*, const void*, DWORD, void*, DWORD) {
    std::fprintf(stderr, "[hd] WinINet request refused\n");
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}
void* WINAPI NoWinHttpOpen(const void*, DWORD, const void*, const void*, DWORD) {
    std::fprintf(stderr, "[hd] WinHTTP refused\n");
    SetLastError(ERROR_ACCESS_DENIED);
    return nullptr;
}
void* WINAPI NoWinHttpConnect(void*, const void*, WORD, DWORD) {
    std::fprintf(stderr, "[hd] WinHTTP refused\n");
    SetLastError(ERROR_ACCESS_DENIED);
    return nullptr;
}
BOOL WINAPI NoWinHttpSend(void*, const void*, DWORD, void*, DWORD, DWORD, DWORD_PTR) {
    std::fprintf(stderr, "[hd] WinHTTP refused\n");
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}
ULONG WINAPI NoMapiSend(ULONG_PTR, ULONG_PTR, void*, ULONG, ULONG) {
    std::fprintf(stderr, "[hd] MAPI mail refused\n");
    return 2;  // MAPI_E_FAILURE
}

// The entry's first bytes become "mov eax, target; jmp eax".
bool Redirect(const char* dll, const char* name, const void* target) {
    HMODULE m = GetModuleHandleA(dll);
    if (!m) m = LoadLibraryExA(dll, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) return false;
    auto p = reinterpret_cast<uint8_t*>(GetProcAddress(m, name));
    if (!p) return false;
    DWORD old = 0;
    if (!VirtualProtect(p, 8, PAGE_EXECUTE_READWRITE, &old)) return false;
    p[0] = 0xB8;
    const uint32_t t = uint32_t(reinterpret_cast<uintptr_t>(target));
    std::memcpy(p + 1, &t, 4);
    p[5] = 0xFF;
    p[6] = 0xE0;
    VirtualProtect(p, 8, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 8);
    return true;
}

}  // namespace

std::string HdDir() {
    const char* e = std::getenv("H3_HD_DIR");
    return e && *e ? e : std::string();
}

const std::vector<std::string>& SuppressedDialogs() { return g_dialogs; }

void InstallSafetyHooks() {
    static bool done = false;
    if (done) return;
    done = true;
    int n = 0;
    n += Redirect("user32.dll", "MessageBoxA", reinterpret_cast<const void*>(&BoxA));
    n += Redirect("user32.dll", "MessageBoxW", reinterpret_cast<const void*>(&BoxW));
    n += Redirect("user32.dll", "MessageBoxExA", reinterpret_cast<const void*>(&BoxExA));
    n += Redirect("user32.dll", "MessageBoxExW", reinterpret_cast<const void*>(&BoxExW));
    n += Redirect("user32.dll", "MessageBoxIndirectA", reinterpret_cast<const void*>(&BoxIndirectA));
    n += Redirect("user32.dll", "MessageBoxIndirectW", reinterpret_cast<const void*>(&BoxIndirectW));
    n += Redirect("user32.dll", "MessageBoxTimeoutA", reinterpret_cast<const void*>(&BoxTimeoutA));
    n += Redirect("user32.dll", "MessageBoxTimeoutW", reinterpret_cast<const void*>(&BoxTimeoutW));
    n += Redirect("ws2_32.dll", "connect", reinterpret_cast<const void*>(&NoConnect));
    n += Redirect("wininet.dll", "InternetOpenA", reinterpret_cast<const void*>(&NoInternet5));
    n += Redirect("wininet.dll", "InternetOpenW", reinterpret_cast<const void*>(&NoInternet5));
    n += Redirect("wininet.dll", "InternetOpenUrlA", reinterpret_cast<const void*>(&NoInternetUrl));
    n += Redirect("wininet.dll", "InternetOpenUrlW", reinterpret_cast<const void*>(&NoInternetUrl));
    n += Redirect("wininet.dll", "InternetConnectA", reinterpret_cast<const void*>(&NoInternet4));
    n += Redirect("wininet.dll", "InternetConnectW", reinterpret_cast<const void*>(&NoInternet4));
    n += Redirect("urlmon.dll", "URLDownloadToFileA", reinterpret_cast<const void*>(&NoDownload));
    n += Redirect("urlmon.dll", "URLDownloadToFileW", reinterpret_cast<const void*>(&NoDownload));
    n += Redirect("urlmon.dll", "URLDownloadToCacheFileA", reinterpret_cast<const void*>(&NoDownload));
    n += Redirect("urlmon.dll", "URLDownloadToCacheFileW", reinterpret_cast<const void*>(&NoDownload));
    n += Redirect("urlmon.dll", "URLOpenBlockingStreamA", reinterpret_cast<const void*>(&NoStream));
    n += Redirect("urlmon.dll", "URLOpenBlockingStreamW", reinterpret_cast<const void*>(&NoStream));
    n += Redirect("shell32.dll", "ShellExecuteA", reinterpret_cast<const void*>(&NoShell));
    n += Redirect("shell32.dll", "ShellExecuteW", reinterpret_cast<const void*>(&NoShell));
    n += Redirect("shell32.dll", "ShellExecuteExA", reinterpret_cast<const void*>(&NoShellEx));
    n += Redirect("shell32.dll", "ShellExecuteExW", reinterpret_cast<const void*>(&NoShellEx));
    // HD's crash reporter: its dialogs, its own exception filter, a sender process.
    for (const char* name : {"DialogBoxParamA", "DialogBoxParamW", "DialogBoxIndirectParamA", "DialogBoxIndirectParamW"})
        n += Redirect("user32.dll", name, reinterpret_cast<const void*>(&NoDialogBox));
    for (const char* name :
         {"CreateDialogParamA", "CreateDialogParamW", "CreateDialogIndirectParamA", "CreateDialogIndirectParamW"})
        n += Redirect("user32.dll", name, reinterpret_cast<const void*>(&NoCreateDialog));
    n += Redirect("comctl32.dll", "TaskDialog", reinterpret_cast<const void*>(&NoTaskDialog));
    n += Redirect("comctl32.dll", "TaskDialogIndirect", reinterpret_cast<const void*>(&NoTaskDialogIndirect));
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    SetUnhandledExceptionFilter(&StandFilter);
    n += Redirect("kernel32.dll", "SetUnhandledExceptionFilter", reinterpret_cast<const void*>(&KeepStandFilter));
    n += Redirect("kernelbase.dll", "SetUnhandledExceptionFilter", reinterpret_cast<const void*>(&KeepStandFilter));
    for (const char* dll : {"kernel32.dll", "kernelbase.dll"}) {
        n += Redirect(dll, "CreateProcessA", reinterpret_cast<const void*>(&NoCreateProcess));
        n += Redirect(dll, "CreateProcessW", reinterpret_cast<const void*>(&NoCreateProcess));
    }
    n += Redirect("kernel32.dll", "WinExec", reinterpret_cast<const void*>(&NoWinExec));
    if (HookAddVeh()) ++n;
    else std::fprintf(stderr, "[hd] AddVectoredExceptionHandler not hooked (unknown entry)\n");
    n += Redirect("ws2_32.dll", "WSAConnect", reinterpret_cast<const void*>(&NoWsaConnect));
    n += Redirect("ws2_32.dll", "sendto", reinterpret_cast<const void*>(&NoSendTo));
    n += Redirect("ws2_32.dll", "gethostbyname", reinterpret_cast<const void*>(&NoGetHostByName));
    n += Redirect("ws2_32.dll", "getaddrinfo", reinterpret_cast<const void*>(&NoGetAddrInfo));
    n += Redirect("wsock32.dll", "connect", reinterpret_cast<const void*>(&NoConnect));
    n += Redirect("wsock32.dll", "gethostbyname", reinterpret_cast<const void*>(&NoGetHostByName));
    n += Redirect("wininet.dll", "HttpSendRequestA", reinterpret_cast<const void*>(&NoHttpSend));
    n += Redirect("wininet.dll", "HttpSendRequestW", reinterpret_cast<const void*>(&NoHttpSend));
    n += Redirect("winhttp.dll", "WinHttpOpen", reinterpret_cast<const void*>(&NoWinHttpOpen));
    n += Redirect("winhttp.dll", "WinHttpConnect", reinterpret_cast<const void*>(&NoWinHttpConnect));
    n += Redirect("winhttp.dll", "WinHttpSendRequest", reinterpret_cast<const void*>(&NoWinHttpSend));
    n += Redirect("mapi32.dll", "MAPISendMail", reinterpret_cast<const void*>(&NoMapiSend));
    std::printf("[hd] safety hooks: %d entries patched\n", n);
}

namespace {

// Fills the image's imports from _HD3_ (the mss32 replacement) with the module's exports; returns how many.
int FillHd3Imports(HMODULE hd3, int& missing) {
    auto base = reinterpret_cast<uint8_t*>(0x400000);
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    int filled = 0;
    missing = 0;
    for (auto imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); imp->Name; ++imp) {
        if (_stricmp(reinterpret_cast<const char*>(base + imp->Name), "_HD3_.dll") != 0) continue;
        auto names = reinterpret_cast<IMAGE_THUNK_DATA32*>(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto iat = reinterpret_cast<IMAGE_THUNK_DATA32*>(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++iat) {
            if (IMAGE_SNAP_BY_ORDINAL32(names->u1.Ordinal)) { ++missing; continue; }
            const char* fn = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name;
            if (FARPROC p = GetProcAddress(hd3, fn)) {
                DWORD old = 0;
                VirtualProtect(&iat->u1.Function, 4, PAGE_READWRITE, &old);
                iat->u1.Function = static_cast<DWORD>(reinterpret_cast<uintptr_t>(p));
                VirtualProtect(&iat->u1.Function, 4, old, &old);
                ++filled;
            } else {
                ++missing;
            }
        }
    }
    return filled;
}

// HD's start-up takes the compatibility pack (_HD3_Data\Compability\<name>: the settings file, the exe version
// flags) from "<name>" on the command line, which HD3_Launcher passes; without it "#default" (default.ini, absent).
std::string g_commandLine;
LPSTR WINAPI StandCommandLine() { return &g_commandLine[0]; }

// The game's WinMain under HD's hook: HD's handler starts HD Mod (settings, HD_SOD.dll, the packs, all patches) and
// then calls the original — this stub, so the game itself does not run.
int g_winMainCalls = 0;
int __stdcall StubWinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    ++g_winMainCalls;
    return 0;
}

}  // namespace

bool LoadHd(const std::string& hdDir, std::string& err) {
    InstallSafetyHooks();
    // HD finds its files relative to the current folder and loads its DLLs by name from the game folder.
    if (!SetCurrentDirectoryA(hdDir.c_str())) { err = "cannot enter " + hdDir; return false; }
    SetDllDirectoryA(hdDir.c_str());
    const std::string dll = hdDir + "\\_HD3_.dll";
    // _HD3_'s DllMain starts HD only if the image's imports from it are already bound (it compares two IAT slots,
    // 0x63a3c4 and 0x63a3c8, which the Windows loader fills with the same stub): bind them from a mapping of the
    // DLL that runs no code, then load it for real at the same base.
    const char* compat = std::getenv("H3_HD_COMPAT");
    g_commandLine = std::string("Heroes3.exe <") + (compat && *compat ? compat : "#sod_en") + ">";
    Redirect("kernel32.dll", "GetCommandLineA", reinterpret_cast<const void*>(&StandCommandLine));
    HMODULE probe = LoadLibraryExA(dll.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
    if (!probe) { err = "cannot map " + dll + ": " + std::to_string(GetLastError()); return false; }
    int missing = 0;
    FillHd3Imports(probe, missing);
    FreeLibrary(probe);
    // Our WinMain stub goes in first (patcher_x86's hooks chain: the later hook calls the earlier one as the default).
    HMODULE patcherDll = LoadLibraryA((hdDir + "\\patcher_x86.dll").c_str());
    if (!patcherDll) { err = "cannot load patcher_x86.dll"; return false; }
    using GetPatcher = void*(__stdcall*)();
    auto get = reinterpret_cast<GetPatcher>(GetProcAddress(patcherDll, "_GetPatcherX86@0"));
    void* patcher = get ? get() : nullptr;
    if (!patcher) { err = "no patcher_x86 instance"; return false; }
    using CreateInstance = void*(__stdcall*)(void*, const char*);
    void* inst = reinterpret_cast<CreateInstance>((*reinterpret_cast<void***>(patcher))[0])(patcher, "H3.Stand");
    // PatcherInstance::WriteHiHook (vtable +0x1c): address, SPLICE_ (1), DIRECT_ (0), STDCALL_ (0), function.
    using WriteHiHook = void*(__stdcall*)(void*, uint32_t, int, int, int, const void*);
    void* hook = reinterpret_cast<WriteHiHook>((*reinterpret_cast<void***>(inst))[7])(
        inst, 0x4f80c0, 1, 0, 0, reinterpret_cast<const void*>(&StubWinMain));
    if (!hook) { err = "cannot hook WinMain"; return false; }
    HMODULE hd3 = LoadLibraryA(dll.c_str());
    if (!hd3) { err = "LoadLibrary(" + dll + ") failed: " + std::to_string(GetLastError()); return false; }
    const int filled = FillHd3Imports(hd3, missing);
    std::printf("[hd] _HD3_.dll loaded at %p; its imports filled: %d, missing: %d\n", static_cast<void*>(hd3), filled,
                missing);
    const uint8_t* entry = reinterpret_cast<const uint8_t*>(uintptr_t(0x61a884));
    std::printf("[hd] the exe entry 0x61a884 now:");
    for (int i = 0; i < 16; ++i) std::printf(" %02x", entry[i]);
    std::printf("\n");
    // DllMain replaced the exe's entry point with a jump to a patcher bridge that first calls HD's start-up (folders,
    // settings, the exe version, the module loaders: _HD3_ 0x100765b0) and then the original WinMainCRTStartup. The
    // stand calls that start-up itself (the image's CRT is already initialized by ref::LoadReference).
    if (entry[0] != 0xE9) { err = "HD did not patch the exe entry point"; return false; }
    int32_t rel = 0;
    std::memcpy(&rel, entry + 1, 4);
    const uint8_t* bridge = entry + 5 + rel;
    if (bridge[0] != 0xE8) { err = "unexpected entry bridge"; return false; }
    std::memcpy(&rel, bridge + 1, 4);
    using StartUp = void(__cdecl*)();
    const auto startUp = reinterpret_cast<StartUp>(const_cast<uint8_t*>(bridge + 5 + rel));
    std::printf("[hd] HD start-up at %p\n", reinterpret_cast<void*>(startUp));
    startUp();
    using WinMainFn = int(__stdcall*)(HINSTANCE, HINSTANCE, LPSTR, int);
    char cmd[] = "";
    reinterpret_cast<WinMainFn>(uintptr_t(0x4f80c0))(reinterpret_cast<HINSTANCE>(uintptr_t(0x400000)), nullptr, cmd,
                                                     SW_SHOWNORMAL);
    std::printf("[hd] WinMain under HD returned; the original (our stub) was called %d time(s)\n", g_winMainCalls);
    if (g_winMainCalls != 1) { err = "HD did not reach the original WinMain"; return false; }
    return true;
}

PatchCheck CheckPatches(const std::string& patchCsv, const std::string& exePath) {
    PatchCheck r;
    std::ifstream f(exePath, std::ios::binary);
    std::vector<uint8_t> file((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (file.size() < 0x1000) return r;
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(file.data());
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(file.data() + dos->e_lfanew);
    auto fileByte = [&](uint32_t va, uint8_t& out) {
        auto sec = IMAGE_FIRST_SECTION(nt);
        for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
            const uint32_t rva = va - 0x400000;
            if (rva >= sec->VirtualAddress && rva < sec->VirtualAddress + sec->SizeOfRawData) {
                out = file[sec->PointerToRawData + (rva - sec->VirtualAddress)];
                return true;
            }
        }
        return false;
    };
    std::ifstream csv(patchCsv);
    std::string line;
    std::getline(csv, line);  // header: address,size,kind,patch_id,module
    std::set<uint32_t> seen;
    while (std::getline(csv, line)) {
        const uint32_t a = uint32_t(std::strtoul(line.c_str(), nullptr, 16));
        const int size = std::atoi(line.c_str() + line.find(',') + 1);
        if (a < 0x401000 || a >= 0x6ad000 || !seen.insert(a).second) continue;
        ++r.addresses;
        for (int i = 0; i < size; ++i) {
            uint8_t b = 0;
            if (fileByte(a + i, b) && *reinterpret_cast<const uint8_t*>(uintptr_t(a + i)) != b) { ++r.changed; break; }
        }
    }
    return r;
}

namespace {
struct Injection {
    uint32_t address = 0;
    std::vector<uint8_t> original, hd;
    bool undo = false;  // undone by UseOriginal (all but H3.LodTable's)
    std::string options;  // the option column of every row at the address (space-separated)
};
std::vector<Injection> g_injections;
// SoD_SP's own writes into the exe at load (re/patchmap/sodsp_direct_writes.csv), recorded and switched like the
// injections, after them. Injection::hd holds the bytes after LoadHd, `sodsp` SoD_SP's bytes as its installers write
// them in the game (from the list's write column; empty where the value is computed at run time or the write is a
// jump to a naked stub: not modelled).
struct DirectSite : Injection {
    std::vector<uint8_t> sodsp;
};
std::vector<DirectSite> g_directWrites;
int g_directWritesInForce = 0;

// The list's write column for a site of `size` bytes: "[0xADDR] = VALUE" items separated by "; ", each as wide as the
// distance to the next item inside the site (the last: the rest of the site). Items outside the site are ignored; a
// value that is not a number (computed at run time) or a jump ("jmp 0x...") leaves the site not modelled (empty).
std::vector<uint8_t> ParseDirectWrite(uint32_t site, int size, const std::string& write) {
    std::vector<std::pair<uint32_t, std::string>> items;
    size_t at = 0;
    while (at < write.size()) {
        size_t end = write.find("; ", at);
        if (end == std::string::npos) end = write.size();
        const std::string item = write.substr(at, end - at);
        at = end + 2;
        if (item.size() < 3 || item[0] != '[') return {};
        const size_t close = item.find(']'), eq = item.find(" = ");
        if (close == std::string::npos || eq == std::string::npos) return {};
        const uint32_t a = uint32_t(std::strtoul(item.c_str() + 1, nullptr, 16));
        if (a < site || a >= site + uint32_t(size)) continue;
        items.push_back({a, item.substr(eq + 3)});
    }
    if (items.empty() || items[0].first != site) return {};
    std::vector<uint8_t> out(size_t(size), 0);
    for (size_t i = 0; i < items.size(); ++i) {
        const uint32_t next = i + 1 < items.size() ? items[i + 1].first : site + uint32_t(size);
        const std::string& v = items[i].second;
        char* end = nullptr;
        const unsigned long long value = std::strtoull(v.c_str(), &end, 0);
        if (v.empty() || *end != 0 || next <= items[i].first || next - items[i].first > 8) return {};
        for (uint32_t k = 0; k < next - items[i].first; ++k)
            out[items[i].first - site + k] = uint8_t(value >> (8 * k));
    }
    return out;
}

void WriteBytes(uint32_t address, const std::vector<uint8_t>& bytes) {
    uint8_t* p = reinterpret_cast<uint8_t*>(uintptr_t(address));
    DWORD old = 0;
    VirtualProtect(p, bytes.size(), PAGE_EXECUTE_READWRITE, &old);
    std::memcpy(p, bytes.data(), bytes.size());
    VirtualProtect(p, bytes.size(), old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, bytes.size());
}
// Writes a direct-write site's bytes except those under an injection that is in HD's state (kept, or never undone):
// in the game those bytes are the injection's (the module loaded later wrote over SoD_SP's), and a partly overwritten
// jump would run garbage.
using Ranges = std::vector<std::pair<uint32_t, uint32_t>>;  // [begin, end)
void WriteBytesOutside(uint32_t address, const std::vector<uint8_t>& bytes, const Ranges& covered) {
    for (size_t i = 0; i < bytes.size();) {
        const uint32_t a = address + uint32_t(i);
        bool in = false;
        for (const auto& [b, e] : covered) in = in || (a >= b && a < e);
        if (in) {
            ++i;
            continue;
        }
        size_t j = i + 1;
        for (; j < bytes.size(); ++j) {
            const uint32_t aj = address + uint32_t(j);
            bool inj = false;
            for (const auto& [b, e] : covered) inj = inj || (aj >= b && aj < e);
            if (inj) break;
        }
        WriteBytes(a, std::vector<uint8_t>(bytes.begin() + i, bytes.begin() + j));
        i = j;
    }
}
}  // namespace

int SnapshotPatches(const std::string& patchCsv, const std::string& exePath, const std::string& directWritesCsv) {
    g_injections.clear();
    g_directWrites.clear();
    g_directWritesInForce = 0;
    std::ifstream f(exePath, std::ios::binary);
    std::vector<uint8_t> file((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (file.size() < 0x1000) return 0;
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(file.data());
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(file.data() + dos->e_lfanew);
    auto fileByte = [&](uint32_t va, uint8_t& out) {
        auto sec = IMAGE_FIRST_SECTION(nt);
        for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
            const uint32_t rva = va - 0x400000;
            if (rva >= sec->VirtualAddress && rva < sec->VirtualAddress + sec->SizeOfRawData) {
                out = file[sec->PointerToRawData + (rva - sec->VirtualAddress)];
                return true;
            }
        }
        return false;
    };
    // The import address table stays as HD left it: the file holds unbound name thunks there, and HD's API hooks
    // through the table (files, the registry) are not game logic.
    const IMAGE_DATA_DIRECTORY& iat = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT];
    const uint32_t iatBegin = 0x400000 + iat.VirtualAddress, iatEnd = iatBegin + iat.Size;
    std::ifstream csv(patchCsv);
    std::string line;
    std::getline(csv, line);  // header: eng,size,kind,patch_id,module,section,eng_function,...,subsystem (13th),...
    // Several modules may patch one address with different lengths (a hook's stolen instructions): the longest.
    std::map<uint32_t, std::pair<int, bool>> sites;  // address -> size, undone in the original mode
    std::map<uint32_t, std::string> options;
    while (std::getline(csv, line)) {
        std::vector<std::string> cols;
        std::stringstream ss(line);
        for (std::string c; std::getline(ss, c, ',');) cols.push_back(c);
        if (cols.size() < 13) continue;
        const uint32_t a = uint32_t(std::strtoul(cols[0].c_str(), nullptr, 16));
        const int size = std::atoi(cols[1].c_str());
        if (a < 0x401000 || a >= 0x6ad000 || size <= 0) continue;
        if (a + uint32_t(size) > iatBegin && a < iatEnd) continue;
        const bool isNew = sites.find(a) == sites.end();
        std::pair<int, bool>& site = sites[a];
        site.first = std::max(site.first, size);
        site.second = (isNew || site.second) && cols[4] != "H3.LodTable";
        options[a] += " " + cols[13];
    }
    for (const auto& [a, site] : sites) {
        Injection in;
        in.address = a;
        in.undo = site.second;
        in.options = options[a] + " ";
        bool differs = false, inFile = true;
        for (int i = 0; i < site.first; ++i) {
            uint8_t b = 0;
            if (!fileByte(a + uint32_t(i), b)) inFile = false;
            in.original.push_back(b);
            in.hd.push_back(*reinterpret_cast<const uint8_t*>(uintptr_t(a + uint32_t(i))));
            differs |= in.hd.back() != b;
        }
        if (inFile && differs) g_injections.push_back(std::move(in));
    }
    // Data HD sets at start-up without the patcher: the first entry (no market) of the trading post's, the artifact
    // merchant's and the creature sale's efficiency tables (0 in the file). Undone like an injection.
    for (const uint32_t a : {0x678344u, 0x678370u, 0x67839cu}) {
        Injection in;
        in.address = a;
        in.undo = true;
        in.options = " HD.data ";
        for (uint32_t i = 0; i < 4; ++i) {
            uint8_t b = 0;
            fileByte(a + i, b);
            in.original.push_back(b);
            in.hd.push_back(*reinterpret_cast<const uint8_t*>(uintptr_t(a + i)));
        }
        if (in.original != in.hd) g_injections.push_back(std::move(in));
    }
    // The stand's own hooks the reference install has not (its patcher_x86 dump has 2 sites more than
    // re/patchmap/hd_injections.csv, which comes from the reference dump): wzx_HW's HiHook on hero::fly (it left the
    // image's mana and flight level unchanged: Diff_Pathfinder_Magic's fly cases, HD-S5's AI Fly in Jedi Strikes Back)
    // and H3.TextColor's LoHook 0x601bcf. Undone like an injection.
    for (const auto& [a, size, module] : {std::tuple<uint32_t, uint32_t, const char*>{0x4e5c10u, 6u, "wzx_HW.stand"},
                                          std::tuple<uint32_t, uint32_t, const char*>{0x601bcfu, 6u, "H3.TextColor.stand"}}) {
        Injection in;
        in.address = a;
        in.undo = true;
        in.options = std::string(" ") + module + " ";
        bool inFile = true;
        for (uint32_t i = 0; i < size; ++i) {
            uint8_t b = 0;
            if (!fileByte(a + i, b)) inFile = false;
            in.original.push_back(b);
            in.hd.push_back(*reinterpret_cast<const uint8_t*>(uintptr_t(a + i)));
        }
        if (inFile && in.original != in.hd) g_injections.push_back(std::move(in));
    }
    // SoD_SP's direct writes: every row (eng,size,original,write,stub,stub_options,installer), whether in force or not
    // (the naked stubs' sites keep the file's bytes on the stand); options = the stub_options column, "SoD_SP.loaded"
    // for the unconditional ones.
    if (!directWritesCsv.empty()) {
        std::ifstream dw(directWritesCsv);
        std::getline(dw, line);  // header
        while (std::getline(dw, line)) {
            std::vector<std::string> cols;
            std::stringstream ss(line);
            for (std::string c; std::getline(ss, c, ',');) cols.push_back(c);
            if (cols.size() < 2) continue;
            const uint32_t a = uint32_t(std::strtoul(cols[0].c_str(), nullptr, 16));
            const int size = std::atoi(cols[1].c_str());
            if (a < 0x401000 || a >= 0x6ad000 || size <= 0) continue;
            bool seen = false;
            for (const DirectSite& d : g_directWrites) seen |= d.address == a;
            if (seen) continue;  // a site several installers write (the same bytes)
            DirectSite in;
            in.address = a;
            in.undo = true;
            in.options = " " + (cols.size() > 5 && !cols[5].empty() ? cols[5] : std::string("SoD_SP.loaded")) + " ";
            if (cols.size() > 3) in.sodsp = ParseDirectWrite(a, size, cols[3]);
            bool inFile = true;
            for (int i = 0; i < size; ++i) {
                uint8_t b = 0;
                if (!fileByte(a + uint32_t(i), b)) inFile = false;
                in.original.push_back(b);
                in.hd.push_back(*reinterpret_cast<const uint8_t*>(uintptr_t(a + uint32_t(i))));
            }
            if (!inFile) continue;
            if (in.original != in.hd) ++g_directWritesInForce;
            g_directWrites.push_back(std::move(in));
        }
    }
    // H3_HD_ADD=0x..=n,0x..=n: another wrong value than H3_HD_DROP's, HD's number (1, 2 or 4 bytes) plus n: a comparison
    // whose original number gives the same result (a clip's limit) shows itself with a larger one.
    std::stringstream words(std::getenv("H3_HD_ADD") ? std::getenv("H3_HD_ADD") : "");
    for (std::string word; std::getline(words, word, ',');) {
        const size_t eq = word.find('=');
        const uint32_t at = uint32_t(std::strtoul(word.c_str(), nullptr, 16));
        for (Injection& in : g_injections) {
            if (in.address != at || eq == std::string::npos || in.hd.size() > 4) continue;
            uint32_t v = 0;
            std::memcpy(&v, in.hd.data(), in.hd.size());
            v += uint32_t(std::atoi(word.c_str() + eq + 1));
            std::memcpy(in.hd.data(), &v, in.hd.size());
        }
    }
    return int(g_injections.size());
}

int DirectWriteCount(int* inForce) {
    if (inForce) *inForce = g_directWritesInForce;
    return int(g_directWrites.size());
}

std::vector<DirectWrite> DirectWrites() {
    std::vector<DirectWrite> out;
    for (const DirectSite& in : g_directWrites) {
        std::string option = in.options.substr(1, in.options.size() - 2);
        out.push_back({in.address, in.original, in.hd, in.sodsp, option});
    }
    return out;
}

std::vector<uint32_t> DirectWritesOf(const std::string& option) {
    std::vector<uint32_t> out;
    for (const DirectSite& in : g_directWrites)
        if (in.options.find(" " + option + " ") != std::string::npos) out.push_back(in.address);
    return out;
}

// H3_HD_DROP=0x..,0x..: injections left out, to see which test notices.
const std::vector<uint32_t>& Dropped() {
    static const std::vector<uint32_t> dropped = [] {
        std::vector<uint32_t> list;
        const char* text = std::getenv("H3_HD_DROP");
        std::stringstream words(text ? text : "");
        for (std::string word; std::getline(words, word, ',');) list.push_back(uint32_t(std::strtoul(word.c_str(), nullptr, 16)));
        return list;
    }();
    return dropped;
}

int UseOriginal(const std::vector<uint32_t>& kept) {
    std::vector<uint32_t> keep;
    for (uint32_t a : kept)
        if (std::find(Dropped().begin(), Dropped().end(), a) == Dropped().end()) keep.push_back(a);
    for (const Injection& in : g_injections)
        if (in.undo) WriteBytes(in.address, in.original);
    // The injections in HD's state after this call: never undone, or kept.
    Ranges hdState;
    for (const Injection& in : g_injections) {
        bool kept = !in.undo;
        for (uint32_t a : keep) kept = kept || a == in.address;
        if (kept) hdState.push_back({in.address, in.address + uint32_t(in.hd.size())});
    }
    for (const DirectSite& in : g_directWrites) WriteBytesOutside(in.address, in.original, hdState);
    int found = 0;
    for (uint32_t a : keep) {
        bool hit = false;
        for (const Injection& in : g_injections)
            if (in.address == a) {
                WriteBytes(in.address, in.hd);
                hit = true;
                break;
            }
        // A kept direct write gets SoD_SP's bytes as in the game (the stand's SoD_SP could not write them).
        for (const DirectSite& in : g_directWrites)
            if (in.address == a && !in.sodsp.empty()) {
                WriteBytesOutside(in.address, in.sodsp, hdState);
                hit = true;
                break;
            }
        if (!hit) std::printf("[hd] kept but not in the stand: 0x%x\n", a);
        found += hit;
    }
    // H3_HD_UNKEPT=<path>: the injections this run leaves undone, with their modules and settings.
    if (const char* path = std::getenv("H3_HD_UNKEPT"))
        if (FILE* f = std::fopen(path, "w")) {
            for (const Injection& in : g_injections)
                if (in.undo && std::find(keep.begin(), keep.end(), in.address) == keep.end())
                    std::fprintf(f, "0x%x\t%s\n", in.address, in.options.c_str());
            std::fclose(f);
        }
    return found;
}

std::vector<uint32_t> InjectionsOf(const std::string& option) {
    std::vector<uint32_t> out;
    for (const Injection& in : g_injections)
        if (in.options.find(" " + option + " ") != std::string::npos) out.push_back(in.address);
    return out;
}

void UseHd() {
    const std::vector<uint32_t>& dropped = Dropped();
    for (const Injection& in : g_injections) {
        const bool out = std::find(dropped.begin(), dropped.end(), in.address) != dropped.end();
        WriteBytes(in.address, out ? in.original : in.hd);
    }
    for (const DirectSite& in : g_directWrites) WriteBytes(in.address, in.hd);
}

std::vector<std::pair<uint32_t, uint32_t>> InjectionJumps() {
    std::vector<std::pair<uint32_t, uint32_t>> out;
    for (const Injection& in : g_injections) {
        if (in.hd.size() < 5 || (in.hd[0] != 0xe9 && in.hd[0] != 0xe8)) continue;
        int32_t rel = 0;
        std::memcpy(&rel, &in.hd[1], 4);
        out.push_back({in.address, uint32_t(in.address + 5 + uint32_t(rel))});
    }
    return out;
}

std::vector<std::pair<uint32_t, uint32_t>> ImageDiffs(const std::string& exePath, uint32_t from, uint32_t to,
                                                     bool writable) {
    std::vector<std::pair<uint32_t, uint32_t>> out;
    std::ifstream f(exePath, std::ios::binary);
    std::vector<uint8_t> file((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (file.size() < 0x1000) return out;
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(file.data());
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(file.data() + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY& iat = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT];
    const uint32_t iatBegin = 0x400000 + iat.VirtualAddress, iatEnd = iatBegin + iat.Size;
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        const uint32_t begin = std::max(from, 0x400000 + uint32_t(sec->VirtualAddress));
        const uint32_t end = std::min(to, 0x400000 + uint32_t(sec->VirtualAddress) + uint32_t(sec->SizeOfRawData));
        if (!writable && (sec->Characteristics & IMAGE_SCN_MEM_WRITE)) continue;  // .data: the game's state
        for (uint32_t a = begin; a < end; ++a) {
            if (a >= iatBegin && a < iatEnd) continue;
            MEMORY_BASIC_INFORMATION mbi{};
            if (!VirtualQuery(reinterpret_cast<const void*>(uintptr_t(a)), &mbi, sizeof(mbi)) ||
                mbi.State != MEM_COMMIT) {
                a = uint32_t(uintptr_t(mbi.BaseAddress) + mbi.RegionSize) - 1;
                continue;
            }
            const uint8_t mine = *reinterpret_cast<const uint8_t*>(uintptr_t(a));
            if (mine == file[sec->PointerToRawData + (a - 0x400000 - sec->VirtualAddress)]) continue;
            if (!out.empty() && out.back().second + 8 >= a) out.back().second = a + 1;
            else out.push_back({a, a + 1});
        }
    }
    return out;
}

namespace {
bool Readable(uint32_t at, uint32_t size) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (!at || !VirtualQuery(reinterpret_cast<const void*>(uintptr_t(at)), &mbi, sizeof mbi)) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return at + size <= uintptr_t(mbi.BaseAddress) + mbi.RegionSize;
}
void PrintDwords(FILE* f, uint32_t at, int count) {
    for (int i = 0; i < count; ++i)
        std::fprintf(f, " %08x", *reinterpret_cast<const uint32_t*>(uintptr_t(at + 4 * i)));
    std::fprintf(f, "\n");
}
}  // namespace

namespace {
// patcher_x86's Patch: the virtual methods used here (all stdcall, the object first).
enum PatchMethod { kPatchOwner = 2, kPatchApplied = 4, kPatchApplyInsert = 6, kPatchUndo = 7, kPatchBefore = 9 };
template <typename R, typename... A>
R CallPatch(void* patch, PatchMethod method, A... args) {
    return reinterpret_cast<R(__stdcall*)(void*, A...)>((*reinterpret_cast<void***>(patch))[method])(patch, args...);
}
void RecordHdBytes() {
    for (Injection& in : g_injections) {
        const uint8_t* at = reinterpret_cast<const uint8_t*>(uintptr_t(in.address));
        in.hd.assign(at, at + in.hd.size());
    }
}
}  // namespace

WithoutOwner::WithoutOwner(const char* owner, const std::vector<uint32_t>& only) {
    HMODULE m = GetModuleHandleA("patcher_x86.dll");
    auto get = m ? reinterpret_cast<void*(__stdcall*)()>(GetProcAddress(m, "_GetPatcherX86@0")) : nullptr;
    void* patcher = get ? get() : nullptr;
    if (!patcher) return;
    auto last = reinterpret_cast<void*(__stdcall*)(void*, uint32_t)>((*reinterpret_cast<void***>(patcher))[2]);
    for (const Injection& in : g_injections) {
        if (!only.empty() && std::find(only.begin(), only.end(), in.address) == only.end()) continue;
        std::vector<void*> chain;
        bool others = false;
        for (void* p = last(patcher, in.address); p; p = CallPatch<void*>(p, kPatchBefore)) {
            const char* name = CallPatch<const char*>(p, kPatchOwner);
            if (name && !std::strcmp(name, owner)) chain.push_back(p);
            else others = true;
        }
        if (!others) continue;  // its own address: OriginalWith leaves it out
        for (void* p : chain)
            if (CallPatch<int>(p, kPatchApplied)) undone_.push_back({p, CallPatch<int>(p, kPatchUndo)});
    }
    RecordHdBytes();
}

WithoutOwner::~WithoutOwner() {
    for (size_t i = undone_.size(); i-- > 0;) CallPatch<int>(undone_[i].first, kPatchApplyInsert, undone_[i].second);
    if (!undone_.empty()) RecordHdBytes();
}

std::vector<std::string> ChainOwners(uint32_t address) {
    std::vector<std::string> owners;
    HMODULE m = GetModuleHandleA("patcher_x86.dll");
    auto get = m ? reinterpret_cast<void*(__stdcall*)()>(GetProcAddress(m, "_GetPatcherX86@0")) : nullptr;
    void* patcher = get ? get() : nullptr;
    if (!patcher) return owners;
    auto last = reinterpret_cast<void*(__stdcall*)(void*, uint32_t)>((*reinterpret_cast<void***>(patcher))[2]);
    for (void* p = last(patcher, address); p; p = CallPatch<void*>(p, kPatchBefore)) {
        const char* name = CallPatch<const char*>(p, kPatchOwner);
        owners.push_back(name ? name : "");
    }
    return owners;
}

int DumpPatchObjects(const std::string& path) {
    HMODULE m = GetModuleHandleA("patcher_x86.dll");
    if (!m) return -1;
    using GetPatcher = void*(__stdcall*)();
    auto get = reinterpret_cast<GetPatcher>(GetProcAddress(m, "_GetPatcherX86@0"));
    void* patcher = get ? get() : nullptr;
    if (!patcher) return -1;
    MODULEINFO mi{};
    GetModuleInformation(GetCurrentProcess(), m, &mi, sizeof mi);
    const uint32_t pBegin = uint32_t(uintptr_t(mi.lpBaseOfDll)), pEnd = pBegin + mi.SizeOfImage;
    FILE* f = std::fopen(path.c_str(), "w");
    if (!f) return -1;
    // The modules, so that handler addresses can be turned into module offsets.
    HMODULE mods[512];
    DWORD need = 0;
    if (EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &need))
        for (DWORD i = 0; i < need / sizeof(HMODULE) && i < 512; ++i) {
            char name[MAX_PATH] = "?";
            MODULEINFO info{};
            GetModuleBaseNameA(GetCurrentProcess(), mods[i], name, MAX_PATH);
            GetModuleInformation(GetCurrentProcess(), mods[i], &info, sizeof info);
            std::fprintf(f, "module %s %08x %08x\n", name, unsigned(uintptr_t(info.lpBaseOfDll)),
                         unsigned(info.SizeOfImage));
        }
    // Patcher's vtable: CreateInstance, GetInstance, GetLastPatchAt, ...
    using GetLastPatchAt = void*(__stdcall*)(void*, uint32_t);
    auto last = reinterpret_cast<GetLastPatchAt>((*reinterpret_cast<void***>(patcher))[2]);
    std::vector<uint32_t> addresses;
    for (const Injection& in : g_injections) addresses.push_back(in.address);
    std::sort(addresses.begin(), addresses.end());
    addresses.erase(std::unique(addresses.begin(), addresses.end()), addresses.end());
    auto isObject = [&](uint32_t p) {
        if (!Readable(p, 0x80)) return false;
        const uint32_t vt = *reinterpret_cast<const uint32_t*>(uintptr_t(p));
        return vt >= pBegin && vt < pEnd;
    };
    int found = 0;
    for (uint32_t a : addresses) {
        const uint32_t p = uint32_t(uintptr_t(last(patcher, a)));
        if (!isObject(p)) continue;
        ++found;
        // Every other block an object's first 16 dwords point to (names, the place record, the bridge code).
        auto blocks = [&](uint32_t o) {
            for (int i = 1; i < 16; ++i) {
                const uint32_t q = *reinterpret_cast<const uint32_t*>(uintptr_t(o + 4 * i));
                if (q == o || q == a || isObject(q) || !Readable(q, 0x80)) continue;
                std::fprintf(f, "  mem %08x %08x+%02x %08x", a, o, 4 * i, q);
                PrintDwords(f, q, 32);
            }
        };
        std::fprintf(f, "patch %08x %08x", a, p);
        PrintDwords(f, p, 32);
        blocks(p);
        // The code the address jumps to now (the bridge of the last hook).
        const uint8_t* c = reinterpret_cast<const uint8_t*>(uintptr_t(a));
        if (c[0] == 0xe9 || c[0] == 0xe8) {
            int32_t rel = 0;
            std::memcpy(&rel, c + 1, 4);
            const uint32_t to = a + 5 + uint32_t(rel);
            if (Readable(to, 0x100)) {
                std::fprintf(f, "  jmp %08x %08x", a, to);
                PrintDwords(f, to, 64);
            }
        }
        // The objects it points to, three levels deep (earlier patches at the address, the hook's records).
        std::set<uint32_t> seen{p};
        std::vector<uint32_t> level{p};
        for (int depth = 0; depth < 3 && seen.size() < 24; ++depth) {
            std::vector<uint32_t> next;
            for (uint32_t o : level)
                for (int i = 1; i < 32; ++i) {
                    const uint32_t q = *reinterpret_cast<const uint32_t*>(uintptr_t(o + 4 * i));
                    if (seen.count(q) || !isObject(q)) continue;
                    seen.insert(q);
                    next.push_back(q);
                    std::fprintf(f, "  ref %08x %08x+%02x %08x", a, o, 4 * i, q);
                    PrintDwords(f, q, 32);
                    blocks(q);
                }
            level = next;
        }
    }
    // Every hook's bridge: the bridge memory (the allocations the hooked addresses jump to) scanned for PUSH imm32 of a
    // hook object; per object its address, id, owner and the bridge code from the push on (the handler is called or
    // pushed right after it).
    std::set<uint32_t> regions;
    for (uint32_t a : addresses) {
        const uint8_t* c = reinterpret_cast<const uint8_t*>(uintptr_t(a));
        if (c[0] != 0xe9 && c[0] != 0xe8) continue;
        int32_t rel = 0;
        std::memcpy(&rel, c + 1, 4);
        MEMORY_BASIC_INFORMATION mbi{};
        const uint32_t to = a + 5 + uint32_t(rel);
        if (to >= pBegin && to < pEnd) continue;
        if (VirtualQuery(reinterpret_cast<const void*>(uintptr_t(to)), &mbi, sizeof mbi) && mbi.State == MEM_COMMIT &&
            mbi.Type == MEM_PRIVATE)
            regions.insert(uint32_t(uintptr_t(mbi.AllocationBase)));
    }
    // Each allocation once: its committed, readable ranges.
    std::vector<std::pair<uint32_t, uint32_t>> ranges;
    for (uint32_t base : regions) {
        MEMORY_BASIC_INFORMATION mbi{};
        for (uint32_t at = base;
             VirtualQuery(reinterpret_cast<const void*>(uintptr_t(at)), &mbi, sizeof mbi) &&
             uint32_t(uintptr_t(mbi.AllocationBase)) == base && mbi.RegionSize;
             at += uint32_t(mbi.RegionSize))
            if (mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
                ranges.push_back({at, at + uint32_t(mbi.RegionSize)});
    }
    std::set<uint32_t> objects;
    for (const auto& [r, end] : ranges) {
        std::fprintf(f, "region %08x %08x\n", r, end);
        for (uint32_t x = r; x + 0x48 < end; ++x) {
            const uint8_t* c = reinterpret_cast<const uint8_t*>(uintptr_t(x));
            if (c[0] != 0x68) continue;
            uint32_t o = 0;
            std::memcpy(&o, c + 1, 4);
            if (!isObject(o)) continue;
            const uint32_t* obj = reinterpret_cast<const uint32_t*>(uintptr_t(o));
            const uint32_t inst = obj[5];
            const char* owner = Readable(inst, 8) && Readable(*reinterpret_cast<const uint32_t*>(uintptr_t(inst + 4)), 4)
                                    ? reinterpret_cast<const char*>(uintptr_t(*reinterpret_cast<const uint32_t*>(uintptr_t(inst + 4))))
                                    : "?";
            std::fprintf(f, "bridge %08x obj %08x at %08x id %u owner %.40s new %u code", x, o, obj[1], obj[7], owner,
                         objects.insert(o).second ? 1u : 0u);
            for (int i = 0; i < 0x40; ++i) std::fprintf(f, " %02x", c[i]);
            std::fprintf(f, "\n");
        }
    }
    std::fclose(f);
    return found;
}

bool SavePatcherDump(const std::string& path) {
    HMODULE m = GetModuleHandleA("patcher_x86.dll");
    if (!m) return false;
    using GetPatcher = void*(__stdcall*)();
    auto get = reinterpret_cast<GetPatcher>(GetProcAddress(m, "_GetPatcherX86@0"));
    if (!get) return false;
    void* patcher = get();
    if (!patcher) return false;
    // Patcher's vtable: CreateInstance, GetInstance, GetLastPatchAt, UndoAllAt, SaveDump, SaveLog, ...
    using SaveDump = void(__stdcall*)(void*, const char*);
    auto vt = *reinterpret_cast<void***>(patcher);
    reinterpret_cast<SaveDump>(vt[4])(patcher, path.c_str());
    return true;
}

}  // namespace hd
