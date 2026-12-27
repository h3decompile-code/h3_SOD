// earlySetup's prelude diff test (h3/game/startup.h, GOG only): the image's earlySetup 0x4ed650 runs up to the data
// chain — initMainClasses is patched to return and the instruction after ResourceManager::Open (0x4ed6d5) to the
// function's epilogue; shutDown records its message and returns. The registry, the desktop and _fullpath go through
// prefstand::FakeHost on both sides; the game data directory is a temporary one where each LOD file is present,
// missing or a directory. Compared: the result, the shutDown message, the registry calls and contents, the preference
// globals, the desktop globals, g_resourcePath and which archives are open.
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

#include "difftest/coverage.h"
#include "difftest/prefs_stand.h"
#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "h3/game/startup.h"
#include "test.h"

using namespace prefstand;

namespace {
namespace g {  // GOG addresses (the ENG HD earlySetup differs: it selects the resource mode)
constexpr uint32_t kEarlySetup = 0x4ed650;      // int fastcall()
constexpr uint32_t kInitMainClasses = 0x4edb40;
constexpr uint32_t kAfterOpen = 0x4ed6d5;       // the first call of the data chain
constexpr uint32_t kShutDown = 0x4f3690;        // fastcall(const char*)
constexpr uint32_t kDone = 0x699580;
constexpr uint32_t kDesktop = 0x68c870;         // bpp, width, height
constexpr uint32_t kResourcePath = 0x69e4f0;    // std::string (VC6: +4 _Ptr, +8 _Len)
constexpr uint32_t kFclose = 0x61898e;
constexpr uint32_t kOpen = 0x55a250;            // ResourceManager::Open
}  // namespace g

const char* g_message = nullptr;
int g_shutDowns = 0;
void __fastcall RecordShutDown(const char* message) {
    g_message = message;
    ++g_shutDowns;
}

struct Patch {
    uint32_t va;
    std::vector<uint8_t> saved;
    Patch(uint32_t at, std::vector<uint8_t> bytes) : va(at), saved(At(at), At(at) + bytes.size()) {
        std::memcpy(At(at), bytes.data(), bytes.size());
    }
    ~Patch() { std::memcpy(At(va), saved.data(), saved.size()); }
};
std::vector<uint8_t> Jump(uint32_t from, const void* to) {
    const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(to) - (from + 5));
    std::vector<uint8_t> b = {0xE9, 0, 0, 0, 0};
    std::memcpy(b.data() + 1, &rel, 4);
    return b;
}

// ResourceManager::Open throws on a failure (the image cannot catch it here): its entry jumps to OpenCatching, which
// runs the original through a trampoline (its first five bytes, PUSH EBP; MOV EBP,ESP; PUSH -1, then a jump back) and
// does what the original's catch does.
uint8_t* g_openTrampoline = nullptr;
bool __fastcall OpenCatching(uint8_t sprites, uint8_t bitmaps, int* error) {
    const uint32_t r = throwcatch::CallCatching(uint32_t(uintptr_t(g_openTrampoline)), sprites, bitmaps,
                                                uint32_t(uintptr_t(error)));
    if (r != 0xFFFFFFFF) return uint8_t(r) != 0;
    if (error) *error = int(throwcatch::g_thrown);
    return false;
}

}  // namespace

TEST(Diff_EarlySetupPrelude) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    const std::string dataDir = test::OriginalDir() + "/Data";
    ref::InitRefLods(dataDir);
    Hooks hooks;
    CHECK(hooks.ok);
    if (!hooks.ok) return;
    int** modePtr = reinterpret_cast<int**>(uintptr_t(uint32_t(ref::addr::kModePtr)));
    const int savedMode = **modePtr;
    uint8_t* lodArray = At(ref::addr::kLodArray);
    std::vector<uint8_t> savedLods(lodArray, lodArray + h3::res::LodSet::kLodCount * ref::addr::kLodStride);
    SavedPrefsGlobals savedGlobals;  // including the bytes a long network name writes after g_config
    const std::vector<uint8_t> savedDesktop(At(g::kDesktop), At(g::kDesktop) + 12);
    // g_resourcePath is empty for the other tests (the loaders try g_resourcePath + name on disk first).
    const std::vector<uint8_t> savedPath(At(g::kResourcePath), At(g::kResourcePath) + 16);
    // Detached (the fields zeroed, its buffer kept): the image's assignment would free the buffer a test before left
    // there (SetPath("") keeps the current directory), and restoring these bytes would put back a freed pointer
    // whose COW count the next `g_resourcePath + name` bumps inside the heap (the image's heap broken after this test).
    std::memset(At(g::kResourcePath) + 4, 0, 12);
    {
        // mov eax, ebx; pop ebx; mov esp, ebp; pop ebp; ret
        Patch tail(g::kAfterOpen, {0x8B, 0xC3, 0x5B, 0x8B, 0xE5, 0x5D, 0xC3});
        Patch mainClasses(g::kInitMainClasses, {0xC3});
        Patch shutDown(g::kShutDown, Jump(g::kShutDown, reinterpret_cast<const void*>(&RecordShutDown)));
        g_openTrampoline = static_cast<uint8_t*>(VirtualAlloc(nullptr, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        cov::ReadCode(uint32_t(g::kOpen), g_openTrampoline, 5);
        CHECK(std::memcmp(g_openTrampoline, "\x55\x8b\xec\x6a\xff", 5) == 0);
        {
            const std::vector<uint8_t> back = Jump(uint32_t(uintptr_t(g_openTrampoline + 5)), At(g::kOpen + 5));
            std::memcpy(g_openTrampoline + 5, back.data(), 5);
        }
        Patch open(g::kOpen, Jump(g::kOpen, reinterpret_cast<const void*>(&OpenCatching)));
        throwcatch::ThrowCatcher catcher;

        char tmp[MAX_PATH];
        GetTempPathA(MAX_PATH, tmp);
        const std::filesystem::path root =
            std::filesystem::path(tmp) / ("h3_prelude_" + std::to_string(GetCurrentProcessId()));
        std::mt19937 rng(9001);
        const int cases = test::Cases(1200);
        int bad = 0, shutDowns = 0, fixes = 0, done = 0;
        for (int n = 0; n < cases && bad < 5; ++n) {
            const std::filesystem::path cwd = root / std::to_string(n);
            std::filesystem::create_directories(cwd / "DATA");
            for (int i = 0; i < h3::res::LodSet::kLodCount; ++i) {
                const std::filesystem::path f = cwd / "DATA" / h3::res::LodSet::kFileNames[i];
                const uint32_t r = rng() % 10;
                if (r < 8) {
                    std::FILE* fp = std::fopen(f.string().c_str(), "wb");
                    const char header[0x5c] = {'L', 'O', 'D', 0, char(200)};
                    std::fwrite(header, 1, sizeof header, fp);
                    std::fclose(fp);
                } else if (r == 8) {
                    std::filesystem::create_directory(f);
                }
            }
            FakeHost theirs, ours;
            theirs.cwd = cwd.string();
            RandomRegistry(theirs, rng, theirs.cwd);
            theirs.time = rng() % 100000;
            theirs.timeStep = rng() % 50;
            theirs.haveDc = rng() % 8 != 0;
            theirs.bitsPerPixel = rng() % 2 ? 16 : 32;
            theirs.width = 640 + int32_t(rng() % 2000);
            theirs.height = 480 + int32_t(rng() % 1200);
            ours = theirs;

            h3::game::StartupState s;
            Seed(s.prefs, rng);
            s.earlySetupDone = rng() % 10 == 0;
            std::memcpy(At(g::kDone), &s.earlySetupDone, 4);
            // getDesktopInfo leaves the globals alone without a DC.
            int32_t desktop[3] = {int32_t(rng()), int32_t(rng()), int32_t(rng())};
            std::memcpy(At(g::kDesktop), desktop, 12);
            s.prefs.desktopBitsPerPixel = desktop[0];
            s.prefs.desktopWidth = desktop[1];
            s.prefs.desktopHeight = desktop[2];
            const int mode = int(rng() % h3::res::LodSet::kModeCount);
            const uint32_t seed = rng();
            ref::CallCdecl<void>(a::kSrand, seed);
            h3::Random mine;
            mine.Seed(seed);

            for (int i = 0; i < h3::res::LodSet::kLodCount; ++i)
                ref::CallThis<void*>(ref::addr::kLodCreate, lodArray + i * ref::addr::kLodStride,
                                     h3::res::LodSet::kFileNames[i]);
            **modePtr = mode;
            g_message = nullptr;
            g_shutDowns = 0;
            g_host = &theirs;
            const int theirResult = ref::CallFast<int>(g::kEarlySetup);
            g_host = nullptr;

            h3::res::LodSet lods;
            const char* message = nullptr;
            const h3::game::PreludeResult r = h3::game::EarlySetupPrelude(s, ours, mine, lods, mode, &message);

            Snapshot st = TheirSnapshot();
            const Snapshot so = OurSnapshot(s.prefs);
            int32_t theirDesktop[3];
            std::memcpy(theirDesktop, At(g::kDesktop), 12);
            uint32_t pathPtr = 0, pathLen = 0;
            std::memcpy(&pathPtr, At(g::kResourcePath + 4), 4);
            std::memcpy(&pathLen, At(g::kResourcePath + 8), 4);
            std::string theirPath = pathPtr ? std::string(reinterpret_cast<const char*>(uintptr_t(pathPtr)), pathLen) : "";
            bool openSame = true;
            for (int i = 0; i < h3::res::LodSet::kLodCount; ++i) {
                uint32_t file;
                std::memcpy(&file, lodArray + i * ref::addr::kLodStride + 4, 4);
                openSame = openSame && (file != 0) == lods.Lod(i).IsOpen();
                if (file) ref::CallCdecl<int>(g::kFclose, file);
            }
            const bool already = r == h3::game::PreludeResult::AlreadyDone;
            const bool same =
                (theirResult == 0) == already && g_shutDowns == (message ? 1 : 0) &&
                (!message || std::strcmp(message, g_message) == 0) && theirs.log == ours.log &&
                theirs.values == ours.values && st == so && openSame &&
                (already || (theirPath == s.resourcePath &&
                             std::memcmp(theirDesktop, &s.prefs.desktopBitsPerPixel, 12) == 0));
            shutDowns += message != nullptr;
            done += already;
            fixes += !already && !(theirs.haveDc && theirs.bitsPerPixel == 16);
            if (!same && bad++ < 5)
                test::Fail(__FILE__, __LINE__, "case " + std::to_string(n) + ": result " + std::to_string(theirResult) +
                                                   " vs " + std::to_string(int(r)) + ", " + Describe(theirs.log, ours.log) +
                                                   "; " + DescribeBytes(st.config, so.config) + "; path '" + theirPath +
                                                   "' vs '" + s.resourcePath + "'" + (openSame ? "" : "; open archives") +
                                                   (message ? std::string("; ") + message : ""));
        }
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
        std::printf("  %d runs: %d already done, %d shut down, %d on a desktop that is not 16-bit\n", cases, done,
                    shutDowns, fixes);
        CHECK_EQ(bad, 0);
    }
    std::memcpy(lodArray, savedLods.data(), savedLods.size());
    std::memcpy(At(g::kDesktop), savedDesktop.data(), savedDesktop.size());
    std::memcpy(At(g::kResourcePath), savedPath.data(), savedPath.size());  // the new buffer leaks
    const int32_t zero = 0;
    std::memcpy(At(g::kDone), &zero, 4);
    **modePtr = savedMode;
}
