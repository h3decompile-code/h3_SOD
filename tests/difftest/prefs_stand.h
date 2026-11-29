#pragma once
// A fake registry and system for the startup diff tests (Diff_Prefs, Diff_EarlySetupPrelude): FakeHost implements
// h3::game::StartupHost for the port; Hooks redirects the image's imports (advapi32 registry, GetCurrentDirectoryA,
// timeGetTime, GetDC/GetDeviceCaps/ReleaseDC, GetFullPathNameA) to the FakeHost in g_host.
#include <windows.h>

#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/game/startup.h"

namespace prefstand {

inline constexpr uint32_t kHandle = 0x4b1d;

struct Value {
    uint32_t type = 0;
    std::vector<uint8_t> data;
    bool operator==(const Value& o) const { return type == o.type && data == o.data; }
};

// A registry with one key, Win32 semantics: a missing value is ERROR_FILE_NOT_FOUND with the size untouched; a too
// small buffer is ERROR_MORE_DATA with the needed size and nothing copied.
struct FakeHost : h3::game::StartupHost {
    bool keyExists = false;
    bool createDenied = false;
    std::map<std::string, Value> values;
    std::string cwd;
    uint32_t time = 0, timeStep = 0;
    std::vector<std::string> log;

    void Log(std::string s) { log.push_back(std::move(s)); }
    static std::string Hex(const void* p, uint32_t n) {
        static const char* d = "0123456789abcdef";
        std::string s;
        for (uint32_t i = 0; i < n; ++i) {
            const uint8_t b = static_cast<const uint8_t*>(p)[i];
            s += d[b >> 4];
            s += d[b & 15];
        }
        return s;
    }
    long RegCreateKey(const char* subKey, uint32_t* key) override {
        long rc = 0;
        if (createDenied) rc = ERROR_ACCESS_DENIED;
        else keyExists = true;
        if (!rc) *key = kHandle;
        Log(std::string("create ") + subKey + " -> " + std::to_string(rc));
        return rc;
    }
    long RegOpenKeyEx(const char* subKey, uint32_t options, uint32_t access, uint32_t* key) override {
        const long rc = keyExists ? 0 : ERROR_FILE_NOT_FOUND;
        if (!rc) *key = kHandle;
        Log(std::string("open ") + subKey + " " + std::to_string(options) + " " + std::to_string(access) + " -> " +
            std::to_string(rc));
        return rc;
    }
    long RegQueryValueEx(uint32_t key, const char* name, uint32_t* type, void* data, uint32_t* size) override {
        std::string s = std::string("query ") + std::to_string(key) + " " + name + (type ? " t" : " -") + " size " +
                        std::to_string(*size);
        long rc;
        auto it = values.find(name);
        if (key != kHandle || it == values.end()) {
            rc = ERROR_FILE_NOT_FOUND;
        } else {
            if (type) *type = it->second.type;
            const uint32_t n = uint32_t(it->second.data.size());
            if (n > *size) {
                rc = ERROR_MORE_DATA;
            } else {
                rc = 0;
                if (n) std::memcpy(data, it->second.data.data(), n);
            }
            *size = n;
        }
        Log(s + " -> " + std::to_string(rc) + " size " + std::to_string(*size));
        return rc;
    }
    long RegSetValueEx(uint32_t key, const char* name, uint32_t type, const void* data, uint32_t size) override {
        Log(std::string("set ") + std::to_string(key) + " " + name + " " + std::to_string(type) + " " + Hex(data, size));
        if (key != kHandle) return ERROR_INVALID_HANDLE;
        Value& v = values[name];
        v.type = type;
        v.data.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size);
        return 0;
    }
    long RegCloseKey(uint32_t key) override {
        Log("close " + std::to_string(key));
        return 0;
    }
    void GetCwd(char* buf, int size) override {  // not logged: the image calls GetCurrentDirectoryA with its own size
        if (int(cwd.size()) + 1 <= size) std::memcpy(buf, cwd.c_str(), cwd.size() + 1);
    }
    uint32_t TimeMs() override {
        time += timeStep;
        return time;
    }

    // The desktop and _fullpath (".\\X" -> cwd + "\\X").
    bool haveDc = true;
    int32_t bitsPerPixel = 16, width = 1024, height = 768;
    bool DesktopDeviceCaps(int32_t* bpp, int32_t* w, int32_t* h) override {
        if (!haveDc) return false;
        *bpp = bitsPerPixel;
        *w = width;
        *h = height;
        return true;
    }
    std::string FullPath(const char* path) override {
        const std::string p = path;
        return p.compare(0, 2, ".\\") == 0 ? cwd + "\\" + p.substr(2) : p;
    }
};

inline FakeHost* g_host = nullptr;

// Win32 signatures for the image's import table.
inline LONG WINAPI HookCreateKey(HKEY root, LPCSTR sub, PHKEY out) {
    uint32_t k = 0;
    const long rc = root == HKEY_LOCAL_MACHINE ? g_host->RegCreateKey(sub, &k) : ERROR_INVALID_HANDLE;
    *out = reinterpret_cast<HKEY>(uintptr_t(k));
    return rc;
}
inline LONG WINAPI HookOpenKeyEx(HKEY root, LPCSTR sub, DWORD options, REGSAM access, PHKEY out) {
    uint32_t k = 0;
    const long rc = root == HKEY_LOCAL_MACHINE ? g_host->RegOpenKeyEx(sub, options, access, &k) : ERROR_INVALID_HANDLE;
    *out = reinterpret_cast<HKEY>(uintptr_t(k));
    return rc;
}
inline LONG WINAPI HookQueryValueEx(HKEY key, LPCSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD size) {
    if (reserved) return ERROR_INVALID_PARAMETER;
    uint32_t t = type ? *type : 0, n = *size;
    const long rc = g_host->RegQueryValueEx(uint32_t(uintptr_t(key)), name, type ? &t : nullptr, data, &n);
    if (type) *type = t;
    *size = n;
    return rc;
}
inline LONG WINAPI HookSetValueEx(HKEY key, LPCSTR name, DWORD reserved, DWORD type, const BYTE* data, DWORD size) {
    if (reserved) return ERROR_INVALID_PARAMETER;
    return g_host->RegSetValueEx(uint32_t(uintptr_t(key)), name, type, data, size);
}
inline LONG WINAPI HookCloseKey(HKEY key) { return g_host->RegCloseKey(uint32_t(uintptr_t(key))); }
// The image's _getcwd(buf, maxlen) calls GetCurrentDirectoryA(MAX_PATH + 1, local) and copies when it fits.
inline DWORD WINAPI HookGetCurrentDirectory(DWORD n, LPSTR buf) {
    const std::string& s = g_host->cwd;
    if (s.size() + 1 > n) return DWORD(s.size() + 1);
    std::memcpy(buf, s.c_str(), s.size() + 1);
    return DWORD(s.size());
}
inline DWORD WINAPI HookTimeGetTime() { return g_host->TimeMs(); }
inline HDC WINAPI HookGetDC(HWND) { return g_host->haveDc ? reinterpret_cast<HDC>(uintptr_t(0xdc0)) : nullptr; }
inline int WINAPI HookReleaseDC(HWND, HDC) { return 1; }
inline int WINAPI HookGetDeviceCaps(HDC, int index) {
    return index == BITSPIXEL ? g_host->bitsPerPixel : index == HORZRES ? g_host->width
                                                     : index == VERTRES ? g_host->height
                                                                        : 0;
}
inline DWORD WINAPI HookGetFullPathName(LPCSTR path, DWORD n, LPSTR buf, LPSTR* filePart) {
    const std::string full = g_host->FullPath(path);
    if (full.size() + 1 > n) return DWORD(full.size() + 1);
    std::memcpy(buf, full.c_str(), full.size() + 1);
    if (filePart) {
        const size_t slash = full.find_last_of('\\');
        *filePart = slash == std::string::npos || slash + 1 == full.size() ? nullptr : buf + slash + 1;
    }
    return DWORD(full.size());
}

struct Hooks {
    struct Item {
        const char* dll;
        const char* func;
        const void* hook;
    };
    static inline const Item kItems[] = {
        {"ADVAPI32.dll", "RegCreateKeyA", reinterpret_cast<const void*>(&HookCreateKey)},
        {"ADVAPI32.dll", "RegOpenKeyExA", reinterpret_cast<const void*>(&HookOpenKeyEx)},
        {"ADVAPI32.dll", "RegQueryValueExA", reinterpret_cast<const void*>(&HookQueryValueEx)},
        {"ADVAPI32.dll", "RegSetValueExA", reinterpret_cast<const void*>(&HookSetValueEx)},
        {"ADVAPI32.dll", "RegCloseKey", reinterpret_cast<const void*>(&HookCloseKey)},
        {"KERNEL32.dll", "GetCurrentDirectoryA", reinterpret_cast<const void*>(&HookGetCurrentDirectory)},
        {"WINMM.dll", "timeGetTime", reinterpret_cast<const void*>(&HookTimeGetTime)},
        {"USER32.dll", "GetDC", reinterpret_cast<const void*>(&HookGetDC)},
        {"USER32.dll", "ReleaseDC", reinterpret_cast<const void*>(&HookReleaseDC)},
        {"GDI32.dll", "GetDeviceCaps", reinterpret_cast<const void*>(&HookGetDeviceCaps)},
        {"KERNEL32.dll", "GetFullPathNameA", reinterpret_cast<const void*>(&HookGetFullPathName)},
    };
    bool ok = true;
    Hooks() {
        for (const Item& i : kItems) ok = ref::HookImport(i.dll, i.func, i.hook) && ok;
    }
    ~Hooks() {
        for (const Item& i : kItems)
            ref::HookImport(i.dll, i.func, reinterpret_cast<const void*>(GetProcAddress(LoadLibraryA(i.dll), i.func)));
    }
};

namespace a {  // the image's preference globals and functions
constexpr ref::Addr kSrand = {0x61841f, 0x6174af};          // cdecl(seed)
constexpr ref::Addr kReadPrefs = {0x50b910, 0x50b610};      // fastcall()
constexpr ref::Addr kWritePrefs = {0x50c370, 0x50c070};     // fastcall()
constexpr ref::Addr kDesktopWidth = {0x601a80, 0x601cb0};   // fastcall() -> int: MOV EAX,[global]; RET
constexpr ref::Addr kDesktopHeight = {0x601a90, 0x601cc0};  // fastcall() -> int
constexpr ref::Addr kConfig = {0x6987a8, 0x6977c8};
constexpr ref::Addr kAppPath = {0x698614, 0x697634};
constexpr ref::Addr kCdPath = {0x698888, 0x6978a8};
constexpr ref::Addr kShowIntro = {0x699410, 0x698438};
constexpr ref::Addr kFirstTime = {0x699574, 0x69859c};  // + testDecomp, testRead, testBlit
}  // namespace a

inline uint8_t* At(uint32_t va) { return reinterpret_cast<uint8_t*>(uintptr_t(va)); }


// Globals of the image that the getDesktopWidth/Height accessors read.
inline uint32_t AccessorGlobal(uint32_t fn) {
    uint32_t va;
    std::memcpy(&va, At(fn + 1), 4);
    return va;
}

struct Snapshot {
    std::vector<uint8_t> config;  // g_config + 12 bytes after it
    std::string appPath, cdPath;
    int32_t showIntro, tests[4];
    bool operator==(const Snapshot& o) const {
        return config == o.config && appPath == o.appPath && cdPath == o.cdPath && showIntro == o.showIntro &&
               std::memcmp(tests, o.tests, sizeof tests) == 0;
    }
};

// Saves the image's preference globals (and the ten bytes after g_config) and puts them back on destruction: the
// tests fill them with random values.
struct SavedPrefsGlobals {
    struct Range {
        uint32_t va;
        std::vector<uint8_t> bytes;
    };
    std::vector<Range> ranges;
    void Save(uint32_t va, size_t n) { ranges.push_back({va, std::vector<uint8_t>(At(va), At(va) + n)}); }
    SavedPrefsGlobals() {
        Save(a::kConfig, sizeof(h3::game::Config) + 10);
        Save(a::kAppPath, 351);
        Save(a::kCdPath, 350);
        Save(a::kShowIntro, 4);
        Save(a::kFirstTime, 16);
        Save(AccessorGlobal(a::kDesktopWidth), 4);
        Save(AccessorGlobal(a::kDesktopHeight), 4);
    }
    ~SavedPrefsGlobals() {
        for (const Range& r : ranges) std::memcpy(At(r.va), r.bytes.data(), r.bytes.size());
    }
};

inline Snapshot TheirSnapshot() {
    Snapshot s;
    s.config.assign(At(a::kConfig), At(a::kConfig) + sizeof(h3::game::Config) + 10);
    s.appPath.assign(reinterpret_cast<const char*>(At(a::kAppPath)), 351);
    s.cdPath.assign(reinterpret_cast<const char*>(At(a::kCdPath)), 350);
    std::memcpy(&s.showIntro, At(a::kShowIntro), 4);
    std::memcpy(s.tests, At(a::kFirstTime), 16);
    return s;
}
inline Snapshot OurSnapshot(const h3::game::Prefs& p) {
    Snapshot s;
    const uint8_t* raw = reinterpret_cast<const uint8_t*>(&p.config);
    s.config.assign(raw, raw + sizeof(h3::game::Config) + 10);
    s.appPath.assign(p.regAppPath, 351);
    s.cdPath.assign(p.regCdRomPath, 350);
    s.showIntro = p.showIntro;
    s.tests[0] = p.firstTimeThrough;
    s.tests[1] = p.testDecomp;
    s.tests[2] = p.testRead;
    s.tests[3] = p.testBlit;
    return s;
}
// Puts the same starting globals into the image and the port (readPrefs keeps the paths, the test globals and the
// bytes after g_config when the registry does not overwrite them).
inline void Seed(h3::game::Prefs& p, std::mt19937& rng) {
    uint8_t* raw = reinterpret_cast<uint8_t*>(&p.config);
    for (size_t i = 0; i < sizeof(h3::game::Config) + 10; ++i) raw[i] = uint8_t(rng());
    for (char& c : p.regAppPath) c = char('a' + rng() % 26);
    p.regAppPath[350] = 0;
    for (char& c : p.regCdRomPath) c = char('a' + rng() % 26);
    p.regCdRomPath[349] = 0;
    p.showIntro = int32_t(rng());
    p.firstTimeThrough = int32_t(rng() % 3);
    p.testDecomp = int32_t(rng());
    p.testRead = int32_t(rng());
    p.testBlit = int32_t(rng());
    std::memcpy(At(a::kConfig), raw, sizeof(h3::game::Config) + 10);
    std::memcpy(At(a::kAppPath), p.regAppPath, 351);
    std::memcpy(At(a::kCdPath), p.regCdRomPath, 350);
    std::memcpy(At(a::kShowIntro), &p.showIntro, 4);
    const int32_t t[4] = {p.firstTimeThrough, p.testDecomp, p.testRead, p.testBlit};
    std::memcpy(At(a::kFirstTime), t, 16);
}

inline const char* const kDwordNames[] = {
    "Show Intro", "Music Volume", "Sound Volume", "Last Music Volume", "Last Sound Volume", "Walk Speed",
    "Computer Walk Speed", "Show Route", "Move Reminder", "Quick Combat", "Video Subtitles", "Town Outlines",
    "Animate SpellBook", "Window Scroll Speed", "Blackout Computer", "First Time", "Test Decomp", "Test Read",
    "Test Blit", "Bink Video", "Autosave", "Show Combat Grid", "Show Combat Mouse Hex", "Combat Shade Level",
    "Combat Army Info Level", "Combat Auto Creatures", "Combat Auto Spells", "Combat Catapult", "Combat Ballista",
    "Combat First Aid Tent", "Combat Speed", "Main Game Show Menu", "Main Game X", "Main Game Y",
    "Main Game Full Screen"};

inline Value RandomString(std::mt19937& rng, int maxLen, bool withNul) {
    Value v;
    v.type = REG_SZ;
    const int n = int(rng() % (maxLen + 1));
    for (int i = 0; i < n; ++i) v.data.push_back(uint8_t(rng() % 4 ? 'A' + rng() % 26 : 'a' + rng() % 26));
    if (withNul) v.data.push_back(0);
    return v;
}

inline void RandomRegistry(FakeHost& h, std::mt19937& rng, const std::string& cwd) {
    const int kind = int(rng() % 6);
    h.keyExists = kind != 0;
    h.createDenied = kind == 1;
    if (kind <= 1) return;
    const int presence = kind == 2 ? 30 : 95;  // kind 2: a sparse key, often without Music Volume
    for (const char* n : kDwordNames) {
        if (int(rng() % 100) >= presence) continue;
        Value v;
        v.type = REG_DWORD;
        int32_t x;
        switch (rng() % 6) {
        case 0: x = int32_t(rng()); break;
        case 1: x = -int32_t(rng() % 4); break;
        case 2: x = int32_t(rng() % 2000) - 100; break;
        default: x = int32_t(rng() % 12); break;
        }
        uint32_t size = rng() % 10 ? 4 : uint32_t(rng() % 8);  // sometimes a short or long value
        // A short "Show Intro" leaves bytes of an uninitialized local in the original.
        if (size < 4 && std::strcmp(n, "Show Intro") == 0) size = 4;
        v.data.resize(size);
        for (uint32_t i = 0; i < size; ++i) v.data[i] = i < 4 ? uint8_t(uint32_t(x) >> (8 * i)) : uint8_t(rng());
        h.values[n] = v;
    }
    if (rng() % 4) h.values["Unique System ID"] = RandomString(rng, 4, rng() % 3 != 0);
    if (rng() % 4) h.values["Network Default Name"] = RandomString(rng, 34, rng() % 3 != 0);
    switch (rng() % 4) {
    case 0: break;
    case 1: {
        Value v;
        v.type = REG_SZ;
        std::string s = cwd + "\\";
        for (char& c : s)
            if (rng() % 2 && c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        v.data.assign(s.begin(), s.end());
        v.data.push_back(0);
        h.values["AppPath"] = v;
        break;
    }
    case 2: h.values["AppPath"] = RandomString(rng, 400, true); break;
    default: h.values["AppPath"] = RandomString(rng, 40, rng() % 2 != 0); break;
    }
    if (rng() % 2) h.values["CDDrive"] = RandomString(rng, rng() % 2 ? 40 : 360, true);
}

inline std::string Describe(const std::vector<std::string>& a, const std::vector<std::string>& b) {
    for (size_t i = 0; i < a.size() || i < b.size(); ++i) {
        const std::string x = i < a.size() ? a[i] : "<end>", y = i < b.size() ? b[i] : "<end>";
        if (x != y) return "call " + std::to_string(i) + ": " + x + " | " + y;
    }
    return "calls equal";
}
inline std::string DescribeBytes(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    for (size_t i = 0; i < a.size() && i < b.size(); ++i)
        if (a[i] != b[i]) return "config +" + std::to_string(i) + ": " + std::to_string(a[i]) + " vs " + std::to_string(b[i]);
    return "config equal";
}


}  // namespace prefstand
