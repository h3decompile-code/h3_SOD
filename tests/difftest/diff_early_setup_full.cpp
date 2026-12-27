// earlySetup end to end (h3/game/startup.h, GOG only): the image's earlySetup 0x4ed650 runs whole on the stand against
// our EarlySetup. initMainClasses makes a fresh game object (the image's game::game) and points g_game at it (the other
// managers are not made but the high score manager, a zeroed object: earlySetup's own steps use only these two); shutDown records its message and returns; the
// registry, the desktop, GetCurrentDirectoryA and _fullpath go through prefstand::FakeHost on both sides; LoadMenuA
// returns a handle made from the resource id; the process's directory is the game directory (loadAnimHeaders and
// loadSoundHeaders open data\*.vid and data\*.snd relative to it). Random registries, desktops, command lines and
// resource modes; compared: the result, the registry calls and contents, the preference and desktop globals,
// g_resourcePath, the open archives, the new game's object templates, the AI teams and artifact effects, the command
// line's globals, the CD drive, the video directories, the click sample, initVars' globals and the latch.
#include <windows.h>

#include <cstring>
#include <filesystem>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "difftest/coverage.h"
#include "difftest/h3m_stand.h"
#include "difftest/prefs_stand.h"
#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "h3/game/startup.h"
#include "h3/res/exe_image.h"
#include "test.h"

using namespace prefstand;

namespace {
namespace g {  // GOG addresses
constexpr uint32_t kEarlySetup = 0x4ed650;  // int fastcall()
constexpr uint32_t kInitMainClasses = 0x4edb40;
constexpr uint32_t kShutDown = 0x4f3690;  // fastcall(const char*)
constexpr uint32_t kOpen = 0x55a250;      // ResourceManager::Open
constexpr uint32_t kDone = 0x699580;
constexpr uint32_t kDesktop = 0x68c870;
constexpr uint32_t kResourcePath = 0x69e4f0;
constexpr uint32_t kFclose = 0x61898e;
constexpr uint32_t kGame = 0x6994e8;        // g_game
constexpr uint32_t kAiPlayers = 0x692950;   // type_AI_player[8], 0x98 each, m_team (short) first
constexpr uint32_t kEffects = 0x692e18;     // vector<type_artifact_effect*>[144]
constexpr uint32_t kCdDrive = 0x69957c;
constexpr uint32_t kClickSample = 0x694da4;
constexpr uint32_t kNullSample = 0x699258;  // 8 bytes
constexpr uint32_t kGameCommand = 0x6976d8;
constexpr uint32_t kPalette = 0x6985bc;
constexpr uint32_t kTimers = 0x698998;      // 40 bytes
constexpr uint32_t kInSetup = 0x698400;
constexpr uint32_t kMenus = 0x6989e4;       // default, game
constexpr uint32_t kCommandLine = 0x6995c0; // char[61]
constexpr uint32_t kMapName = 0x6993e0;     // char[256]
constexpr uint32_t kCheatMenus = 0x698a34;
// interpretCommandLine's other globals: screenScroll, blackoutPlayer, mPlayer (byte), useWaveout, debugLevel,
// noSound, limitPlayer.
constexpr uint32_t kCommandGlobals[] = {0x6783d8, 0x6993dc, 0x699550, 0x698a38, 0x6989c8, 0x699290, 0x6994f0};
constexpr uint32_t kViewFrame = 0x4e678, kSetupFileName = 0x1f6d9, kSetupFileInit = 0x1f841, kWorldMap = 0x1fb70;
}  // namespace g
namespace e {  // ENG addresses (translated to GOG by ref::Addr)
constexpr ref::Addr kGameCtor = {0x4cdbe0, 0x4cdce0};
constexpr ref::Addr kNew = {0x617492, 0x616532};
constexpr ref::Addr kSndTableInit = {0x5594f0, 0x5596f0};
constexpr ref::Addr kArtMasksCtor = {0x44c8d0, 0x44d180}, kArtCombosCtor = {0x44c630, 0x44cee0};  // static init
constexpr ref::Addr kHighScoreMgr = {0x69941c, 0x698444};
constexpr ref::Addr kVidCount[3] = {{0x69fe9c, 0x69eeb4}, {0x69fe94, 0x69eeac}, {0x69fe44, 0x69ee5c}};
constexpr ref::Addr kVidDir[3] = {{0x69fe8c, 0x69eea4}, {0x69fe40, 0x69ee58}, {0x69fe88, 0x69eea0}};
constexpr ref::Addr kVidHandle[3] = {{0x69feb0, 0x69eec8}, {0x69feac, 0x69eec4}, {0x69fea8, 0x69eec0}};
}  // namespace e

uint8_t* G(uint32_t va) { return reinterpret_cast<uint8_t*>(uintptr_t(va)); }
uint32_t U32(uint32_t va) {
    uint32_t v;
    std::memcpy(&v, G(va), 4);
    return v;
}

const char* g_message = nullptr;
int g_shutDowns = 0;
void __fastcall RecordShutDown(const char* message) {
    if (!g_shutDowns++) g_message = message;
}
uint8_t* g_freshGame = nullptr;
uint8_t* g_highScores = nullptr;
int g_mainClasses = 0;
void __fastcall FakeMainClasses() {
    ++g_mainClasses;
    std::memcpy(G(g::kGame), &g_freshGame, 4);
    std::memcpy(G(uint32_t(e::kHighScoreMgr)), &g_highScores, 4);  // the data chain fills its default table
}
HMENU WINAPI FakeLoadMenu(HINSTANCE, LPCSTR id) { return reinterpret_cast<HMENU>(uintptr_t(0x4d000 + uintptr_t(id))); }
int WINAPI StubMessageBox(HWND, LPCSTR, LPCSTR, UINT) { return IDOK; }

struct Patch {
    uint32_t va;
    std::vector<uint8_t> saved;
    Patch(uint32_t at, std::vector<uint8_t> bytes) : va(at), saved(G(at), G(at) + bytes.size()) {
        std::memcpy(G(at), bytes.data(), bytes.size());
    }
    ~Patch() { std::memcpy(G(va), saved.data(), saved.size()); }
};
std::vector<uint8_t> Jump(uint32_t from, const void* to) {
    const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(to) - (from + 5));
    std::vector<uint8_t> b = {0xE9, 0, 0, 0, 0};
    std::memcpy(b.data() + 1, &rel, 4);
    return b;
}
// The bytes of image globals, put back on destruction.
struct SavedBytes {
    std::vector<std::pair<uint32_t, std::vector<uint8_t>>> ranges;
    void Save(uint32_t va, size_t n) { ranges.push_back({va, std::vector<uint8_t>(G(va), G(va) + n)}); }
    ~SavedBytes() {
        for (auto it = ranges.rbegin(); it != ranges.rend(); ++it)
            std::memcpy(G(it->first), it->second.data(), it->second.size());
    }
};

// ResourceManager::Open throws on a failure: as in the prelude test, its entry goes through a catching trampoline.
uint8_t* g_openTrampoline = nullptr;
bool __fastcall OpenCatching(uint8_t sprites, uint8_t bitmaps, int* error) {
    const uint32_t r = throwcatch::CallCatching(uint32_t(uintptr_t(g_openTrampoline)), sprites, bitmaps,
                                                uint32_t(uintptr_t(error)));
    if (r != 0xFFFFFFFF) return uint8_t(r) != 0;
    if (error) *error = int(throwcatch::g_thrown);
    return false;
}

// Our side's host: FakeHost for the registry and the desktop, the managers do nothing, LoadMenu as the fake above.
class OurHost : public h3::game::EarlySetupHost {
public:
    explicit OurHost(FakeHost& f) : f_(f) {}
    long RegCreateKey(const char* k, uint32_t* key) override { return f_.RegCreateKey(k, key); }
    long RegOpenKeyEx(const char* k, uint32_t o, uint32_t a, uint32_t* key) override {
        return f_.RegOpenKeyEx(k, o, a, key);
    }
    long RegQueryValueEx(uint32_t key, const char* n, uint32_t* t, void* d, uint32_t* s) override {
        return f_.RegQueryValueEx(key, n, t, d, s);
    }
    long RegSetValueEx(uint32_t key, const char* n, uint32_t t, const void* d, uint32_t s) override {
        return f_.RegSetValueEx(key, n, t, d, s);
    }
    long RegCloseKey(uint32_t key) override { return f_.RegCloseKey(key); }
    void GetCwd(char* buf, int size) override { f_.GetCwd(buf, size); }
    uint32_t TimeMs() override { return f_.TimeMs(); }
    bool DesktopDeviceCaps(int32_t* b, int32_t* w, int32_t* h) override { return f_.DesktopDeviceCaps(b, w, h); }
    std::string FullPath(const char* p) override { return f_.FullPath(p); }
    void InitMainClasses() override { ++mainClasses; }
    uint32_t LoadMenu(int id) override { return uint32_t(0x4d000 + id); }
    int mainClasses = 0;

private:
    FakeHost& f_;
};

const uint8_t* VcPtr(const uint8_t* v, int at) {
    uint32_t p;
    std::memcpy(&p, v + at, 4);
    return reinterpret_cast<const uint8_t*>(uintptr_t(p));
}

// A CObjectType list of the image's NewfullMap against ours (as Diff_H3m_Library).
std::string CompareLibrary(const h3::map::ObjectLibrary& ours, const uint8_t* fm) {
    for (size_t t = 0; t < ours.size(); ++t) {
        const uint8_t* v = fm + 0xDC + 0x10 * t;
        const uint8_t* b = VcPtr(v, 4);
        const size_t n = b ? size_t(VcPtr(v, 8) - b) / 0x44 : 0;
        if (n != ours[t].size()) return "type " + std::to_string(t) + " count " + std::to_string(n);
        for (size_t j = 0; j < n; ++j) {
            const uint8_t* e = b + j * 0x44;
            const h3::map::ObjectTemplate& o = ours[t][j];
            uint64_t m[4];
            std::memcpy(m, e + 0x14, 32);
            uint32_t terrains, type, subtype;
            std::memcpy(&terrains, e + 0x34, 4);
            std::memcpy(&type, e + 0x38, 4);
            std::memcpy(&subtype, e + 0x3C, 4);
            const uint8_t* np = VcPtr(e, 4);
            uint32_t len;
            std::memcpy(&len, e + 8, 4);
            const std::string name = np ? std::string(reinterpret_cast<const char*>(np), len) : "";
            if (name != o.defName || e[0x10] != o.width || e[0x11] != o.height || m[0] != o.colors ||
                m[1] != o.passability || m[2] != o.shadow || m[3] != o.entrances || terrains != o.terrains ||
                int32_t(type) != o.type || int32_t(subtype) != o.subtype || e[0x40] != o.flat)
                return "type " + std::to_string(t) + " entry " + std::to_string(j);
        }
    }
    return {};
}

std::string Compare(const h3::game::EarlySetupState& s) {
    std::string d;
    auto add = [&d](bool bad, const char* what) {
        if (bad) d += std::string(d.empty() ? "" : ", ") + what;
    };
    const uint8_t* game = g_freshGame;
    add(!game || !CompareLibrary(s.library, game + g::kWorldMap).empty(), "object templates");
    for (int i = 0; i < 8; ++i) {
        int16_t team;
        std::memcpy(&team, G(g::kAiPlayers + 0x98 * uint32_t(i)), 2);
        add(team != s.aiTeams[size_t(i)], "AI team");
    }
    for (int a = 0; a < h3::game::kArtifactCount; ++a) {
        const uint8_t* v = G(g::kEffects + 16 * uint32_t(a));
        const uint8_t* b = VcPtr(v, 4);
        const size_t n = b ? size_t(VcPtr(v, 8) - b) / 4 : 0;
        add(n != s.artifactEffects[size_t(a)].size(), "artifact effects");
    }
    const h3::game::CommandLineState& c = s.commandLine;
    add(std::memcmp(G(g::kCommandLine), c.commandLine, sizeof c.commandLine) != 0, "command line");
    add(std::strcmp(reinterpret_cast<const char*>(G(g::kMapName)), c.mapName) != 0, "map name");
    const int32_t mine[] = {c.screenScroll, c.blackoutPlayer, c.mPlayer, c.useWaveout, c.debugLevel, c.noSound,
                            c.limitPlayer};
    for (size_t i = 0; i < 7; ++i) add(i == 2 ? *G(g::kCommandGlobals[i]) != uint8_t(mine[i])
                                              : int32_t(U32(g::kCommandGlobals[i])) != mine[i],
                                       "command line globals");
    add(int32_t(U32(g::kCheatMenus)) != c.cheatMenus, "cheat menus");
    add(int32_t(U32(g::kCdDrive)) != s.cdDrive, "CD drive");
    for (int k = 1; k < 3; ++k) {
        const std::vector<h3::res::VidEntry>& es = s.videos.Slot(k).Entries();
        const uint8_t* dir = reinterpret_cast<const uint8_t*>(uintptr_t(U32(uint32_t(e::kVidDir[k]))));
        add(U32(uint32_t(e::kVidCount[k])) != es.size() ||
                (!es.empty() && (!dir || std::memcmp(dir, es.data(), es.size() * sizeof(h3::res::VidEntry)) != 0)),
            "video directory");
    }
    const uint8_t* sample = reinterpret_cast<const uint8_t*>(uintptr_t(U32(g::kClickSample)));
    add(!sample != !s.clickSample ||
            (sample && std::strncmp(reinterpret_cast<const char*>(sample + 4), s.clickSample->Name(), 12) != 0),
        "click sample");
    const h3::game::InitVarsState& v = s.vars;
    add(std::memcmp(G(g::kNullSample), v.nullSample.data(), 8) != 0, "null sample");
    add(int32_t(U32(g::kGameCommand)) != v.gameCommand || U32(g::kPalette) != v.palette, "game command/palette");
    if (game) {
        int32_t frame;
        std::memcpy(&frame, game + g::kViewFrame, 4);
        add(frame != v.viewFrame, "view frame");
        add(std::strcmp(reinterpret_cast<const char*>(game + g::kSetupFileName), v.setupFileName.c_str()) != 0,
            "setup file name");
        add(game[g::kSetupFileInit] != v.setupFileInitialized, "setup file flag");
    }
    add(std::memcmp(G(g::kTimers), v.timers.data(), 40) != 0, "timers");
    add(int32_t(U32(g::kInSetup)) != v.inSetup, "in setup");
    add(U32(g::kMenus) != v.defaultMenu || U32(g::kMenus + 4) != v.gameMenu, "menus");
    add(int32_t(U32(g::kDone)) != s.startup.earlySetupDone, "latch");
    return d;
}

}  // namespace

TEST(Diff_EarlySetup) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    const std::string gameDir = test::OriginalDir();
    if (!std::filesystem::exists(gameDir + "/Data/H3bitmap.lod") || !std::filesystem::exists(gameDir + "/Data/Video.vid"))
        SKIP("no game data");
    char fullDir[MAX_PATH];
    GetFullPathNameA(gameDir.c_str(), MAX_PATH, fullDir, nullptr);
    ref::InitRefLods(gameDir + "/Data");
    h3::res::ExeImage exe;
    CHECK(exe.Open(ref::ExePath()));
    Hooks hooks;
    CHECK(hooks.ok);
    CHECK(ref::HookImport("USER32.dll", "LoadMenuA", reinterpret_cast<const void*>(&FakeLoadMenu)));
    CHECK(ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&StubMessageBox)));
    if (!hooks.ok) return;
    ref::CallCdecl<void>(e::kSndTableInit);
    ref::CallCdecl<void>(e::kArtMasksCtor);
    ref::CallCdecl<void>(e::kArtCombosCtor);
    std::vector<uint8_t> highScores(0x8d4, 0);
    g_highScores = highScores.data();

    int** modePtr = reinterpret_cast<int**>(uintptr_t(uint32_t(ref::addr::kModePtr)));
    SavedBytes saved;
    saved.Save(uint32_t(uintptr_t(*modePtr)), 4);
    saved.Save(uint32_t(ref::addr::kLodArray), h3::res::LodSet::kLodCount * ref::addr::kLodStride);
    saved.Save(g::kDesktop, 12);
    saved.Save(g::kResourcePath, 16);  // the new buffer leaks
    // Detached (the fields zeroed, its buffer kept): the image's assignment would free the buffer a test before left
    // there (SetPath("") keeps the current directory), and restoring these bytes would put back a freed pointer
    // whose COW count the next `g_resourcePath + name` bumps inside the heap (the image's heap broken after this test).
    std::memset(G(g::kResourcePath) + 4, 0, 12);
    saved.Save(g::kDone, 4);
    saved.Save(g::kGame, 4);
    saved.Save(uint32_t(e::kHighScoreMgr), 4);
    saved.Save(g::kCdDrive, 4);
    saved.Save(g::kClickSample, 4);
    saved.Save(g::kNullSample, 8);
    saved.Save(g::kGameCommand, 4);
    saved.Save(g::kPalette, 4);
    saved.Save(g::kTimers, 40);
    saved.Save(g::kInSetup, 4);
    saved.Save(g::kMenus, 8);
    saved.Save(g::kCommandLine, 61);
    saved.Save(g::kMapName, 256);
    saved.Save(g::kCheatMenus, 4);
    for (uint32_t va : g::kCommandGlobals) saved.Save(va, 4);
    for (int k = 0; k < 3; ++k) {
        saved.Save(uint32_t(e::kVidCount[k]), 4);
        saved.Save(uint32_t(e::kVidDir[k]), 4);
        saved.Save(uint32_t(e::kVidHandle[k]), 4);
    }
    SavedPrefsGlobals savedPrefs;

    Patch mainClasses(g::kInitMainClasses, Jump(g::kInitMainClasses, reinterpret_cast<const void*>(&FakeMainClasses)));
    Patch shutDown(g::kShutDown, Jump(g::kShutDown, reinterpret_cast<const void*>(&RecordShutDown)));
    g_openTrampoline = static_cast<uint8_t*>(VirtualAlloc(nullptr, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    cov::ReadCode(uint32_t(g::kOpen), g_openTrampoline, 5);
    CHECK(std::memcmp(g_openTrampoline, "\x55\x8b\xec\x6a\xff", 5) == 0);
    {
        const std::vector<uint8_t> back = Jump(uint32_t(uintptr_t(g_openTrampoline + 5)), G(g::kOpen + 5));
        std::memcpy(g_openTrampoline + 5, back.data(), 5);
    }
    Patch open(g::kOpen, Jump(g::kOpen, reinterpret_cast<const void*>(&OpenCatching)));
    throwcatch::ThrowCatcher catcher;
    char oldDir[MAX_PATH];
    GetCurrentDirectoryA(MAX_PATH, oldDir);
    std::set<void*> cachedBefore;
    for (const ref::RefCacheEntry& en : ref::RefCacheItems()) cachedBefore.insert(en.item);

    static const char* const kCommandLines[] = {"", " /s0", "/NWCGRAIL", "/i0 /s1", " /NWCGRAIL /S0", "x /i1"};
    std::mt19937 rng(4242);
    const int cases = test::Full() ? 12 : 3;
    int bad = 0, done = 0, already = 0;
    size_t templates = 0, effects = 0, videos = 0, creatures = 0, sampleBytes = 0;
    for (int n = 0; n < cases; ++n) {
        FakeHost theirs;
        theirs.cwd = fullDir;
        RandomRegistry(theirs, rng, theirs.cwd);
        theirs.time = rng() % 100000;
        theirs.timeStep = rng() % 50;
        theirs.haveDc = rng() % 6 != 0;
        theirs.bitsPerPixel = rng() % 3 ? 16 : 32;
        theirs.width = 800 + int32_t(rng() % 1200);
        theirs.height = 600 + int32_t(rng() % 800);
        FakeHost oursFake = theirs;

        h3::game::EarlySetupState s;
        Seed(s.startup.prefs, rng);
        s.startup.earlySetupDone = n == 1;
        std::memcpy(G(g::kDone), &s.startup.earlySetupDone, 4);
        int32_t desktop[3] = {int32_t(rng()), int32_t(rng()), int32_t(rng())};
        std::memcpy(G(g::kDesktop), desktop, 12);
        s.startup.prefs.desktopBitsPerPixel = desktop[0];
        s.startup.prefs.desktopWidth = desktop[1];
        s.startup.prefs.desktopHeight = desktop[2];
        const char* cmd = kCommandLines[rng() % (sizeof kCommandLines / sizeof kCommandLines[0])];
        h3::game::SetCommandLine(s.commandLine, cmd);
        std::memcpy(G(g::kCommandLine), s.commandLine.commandLine, 61);
        s.commandLine.cheatMenus = int32_t(rng() % 2);  // interpretCommandLine sets it, never clears it
        std::memcpy(G(g::kCheatMenus), &s.commandLine.cheatMenus, 4);
        const int mode = rng() % 2 ? 3 : 2;
        const uint32_t seed = rng();
        ref::CallCdecl<void>(a::kSrand, seed);
        h3::Random mine;
        mine.Seed(seed);

        uint8_t* lodArray = G(uint32_t(ref::addr::kLodArray));
        for (int i = 0; i < h3::res::LodSet::kLodCount; ++i)
            ref::CallThis<void*>(ref::addr::kLodCreate, lodArray + i * ref::addr::kLodStride,
                                 h3::res::LodSet::kFileNames[i]);
        **modePtr = mode;
        g_freshGame = static_cast<uint8_t*>(ref::CallCdecl<void*>(e::kNew, unsigned(h3mtest::a::kGameSize)));
        std::memset(g_freshGame, 0, h3mtest::a::kGameSize);
        ref::CallThis<void*>(e::kGameCtor, static_cast<void*>(g_freshGame));
        g_message = nullptr;
        g_shutDowns = 0;
        g_mainClasses = 0;
        g_host = &theirs;
        SetCurrentDirectoryA(fullDir);
        const int theirResult = ref::CallFast<int>(g::kEarlySetup);
        SetCurrentDirectoryA(oldDir);
        g_host = nullptr;

        OurHost host(oursFake);
        h3::res::ResourceCache cache;
        h3::res::ResourceContext rc;
        rc.cache = &cache;
        h3::game::EarlySetupContext ctx;
        ctx.exe = &exe;
        ctx.layout = ref::ExeFor<h3::game::ExeLayout>();
        ctx.artifactEffectsVa = uint32_t(ref::Addr{h3::adv::kArtifactEffectDefinitionsEng,
                                                   h3::adv::kArtifactEffectDefinitionsRus});
        ctx.gameDir = fullDir;
        ctx.mode = mode;
        ctx.resources = &rc;
        const char* message = nullptr;
        const h3::game::EarlySetupResult r = h3::game::EarlySetup(s, host, mine, ctx, &message);

        bool same = theirs.log == oursFake.log && theirs.values == oursFake.values &&
                    TheirSnapshot() == OurSnapshot(s.startup.prefs) && g_mainClasses == host.mainClasses;
        std::string d;
        if (r == h3::game::EarlySetupResult::AlreadyDone) {
            ++already;
            same = same && theirResult == 0;
        } else {
            same = same && r == h3::game::EarlySetupResult::Done && theirResult == 1 && g_shutDowns == 0;
            ++done;
            int32_t theirDesktop[3];
            std::memcpy(theirDesktop, G(g::kDesktop), 12);
            same = same && std::memcmp(theirDesktop, &s.startup.prefs.desktopBitsPerPixel, 12) == 0;
            const uint8_t* pathPtr = VcPtr(G(g::kResourcePath), 4);
            uint32_t pathLen;
            std::memcpy(&pathLen, G(g::kResourcePath + 8), 4);
            same = same && (pathPtr ? std::string(reinterpret_cast<const char*>(pathPtr), pathLen) : "") ==
                               s.startup.resourcePath;
            d = Compare(s);
            same = same && d.empty();
            for (const auto& l : s.library) templates += l.size();
            for (const auto& v : s.artifactEffects) effects += v.size();
            videos += s.videos.Slot(1).Entries().size() + s.videos.Slot(2).Entries().size();
            creatures += s.db.creatures.size();
            sampleBytes += s.clickSample ? s.clickSample->data.size() : 0;
        }
        for (int i = 0; i < h3::res::LodSet::kLodCount; ++i) {
            uint32_t file;
            std::memcpy(&file, lodArray + i * ref::addr::kLodStride + 4, 4);
            if (r != h3::game::EarlySetupResult::AlreadyDone && (file != 0) != s.lods.Lod(i).IsOpen()) {
                same = false;
                d += " archive " + std::to_string(i);
            }
            if (file) ref::CallCdecl<int>(g::kFclose, file);
        }
        if (!same && bad++ < 5)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(n) + " (\"" + cmd + "\", mode " +
                                               std::to_string(mode) + "): result " + std::to_string(theirResult) +
                                               " vs " + std::to_string(int(r)) + (message ? std::string(" ") + message : "") +
                                               (g_message ? std::string(" / ") + g_message : "") + "; " +
                                               Describe(theirs.log, oursFake.log) + "; " + d);
    }
    // The items the image's loaders put in its resource cache are released (later tests check the cache's contents).
    for (int guard = 0; guard < 100000; ++guard) {
        void* extra = nullptr;
        for (const ref::RefCacheEntry& en : ref::RefCacheItems())
            if (!cachedBefore.count(en.item)) {
                extra = en.item;
                break;
            }
        if (!extra) break;
        ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(extra))[1], extra);
    }
    const size_t whole = done ? size_t(done) : 1;
    std::printf("  %d runs: %d whole, %d already done; per whole run: %zu object templates, %zu artifact effects, %zu "
                "videos, %zu creatures, a click sample of %zu bytes\n",
                cases, done, already, templates / whole, effects / whole, videos / whole, creatures / whole,
                sampleBytes / whole);
    CHECK_EQ(bad, 0);
}
