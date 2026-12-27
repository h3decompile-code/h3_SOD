// ResourceManager::SetPath + Open diff test (h3/res/lodset.h, LodSet::OpenArchives): the image opens the archives of
// a mode's lists from a temporary directory where each LOD file is present, missing or a directory. The image's
// CreateFileA import logs every open attempt (its fopen); the port's open callback logs the same. Compared: the
// attempted paths in order with their outcome, the result and the error code. The image's 8 H3Lod objects are
// re-created for each run and put back afterwards (the other tests use them). The failure throw is caught
// (difftest/throw_catch.h).
#include <windows.h>

#include <cstring>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "h3/res/lodset.h"
#include "test.h"

namespace {
namespace a {
constexpr ref::Addr kSetPath = {0x55a800, 0x55ad60};  // fastcall(const char* path)
constexpr ref::Addr kOpen = {0x55a490, 0x55a9f0};     // fastcall(bool sprites, bool bitmaps, int* error) -> bool
constexpr ref::Addr kFclose = {0x618f5e, 0x617fee};   // the image CRT's fclose (cdecl)
constexpr ref::Addr kResourcePath = {0x69e528, 0x69d558};  // g_resourcePath, a VC6 std::string (16 bytes)
}  // namespace a

std::vector<std::string>* g_log = nullptr;

HANDLE WINAPI HookCreateFile(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disposition,
                             DWORD flags, HANDLE templ) {
    const HANDLE h = CreateFileA(name, access, share, sa, disposition, flags, templ);
    if (g_log) g_log->push_back(std::string(name) + (h == INVALID_HANDLE_VALUE ? " fail" : " ok"));
    return h;
}

}  // namespace

TEST(Diff_ResourceOpen) {
    const std::string dataDir = test::OriginalDir() + "/Data";
    ref::InitRefLods(dataDir);
    int** modePtr = reinterpret_cast<int**>(uintptr_t(uint32_t(ref::addr::kModePtr)));
    const int savedMode = **modePtr;
    // ResourceManager::SetPath sets g_resourcePath, empty for the other tests: put back (the new buffer leaks).
    uint8_t* resourcePath = reinterpret_cast<uint8_t*>(uintptr_t(uint32_t(a::kResourcePath)));
    const std::vector<uint8_t> savedPath(resourcePath, resourcePath + 16);
    // Detached (the fields zeroed, its buffer kept): the image's assignment would free the buffer a test before left
    // there (SetPath("") keeps the current directory), and restoring these bytes would put back a freed pointer
    // whose COW count the next `g_resourcePath + name` bumps inside the heap (the image's heap broken after this test).
    std::memset(resourcePath + 4, 0, 12);
    std::vector<uint8_t> savedLods(h3::res::LodSet::kLodCount * ref::addr::kLodStride);
    uint8_t* lodArray = reinterpret_cast<uint8_t*>(uintptr_t(uint32_t(ref::addr::kLodArray)));
    std::memcpy(savedLods.data(), lodArray, savedLods.size());
    CHECK(ref::HookImport("KERNEL32.dll", "CreateFileA", reinterpret_cast<const void*>(&HookCreateFile)));
    throwcatch::ThrowCatcher catcher;

    char tmp[MAX_PATH];
    GetTempPathA(MAX_PATH, tmp);
    const std::filesystem::path root = std::filesystem::path(tmp) / ("h3_resource_open_" + std::to_string(GetCurrentProcessId()));
    std::mt19937 rng(55);
    const int cases = test::Cases(800);
    int bad = 0, failures = 0, required = 0;
    for (int n = 0; n < cases && bad < 5; ++n) {
        const std::filesystem::path dir = root / std::to_string(n);
        std::filesystem::create_directories(dir);
        for (int i = 0; i < h3::res::LodSet::kLodCount; ++i) {
            const std::filesystem::path f = dir / h3::res::LodSet::kFileNames[i];
            const uint32_t r = rng() % 8;
            if (r < 5) {  // present: an empty LOD header
                std::FILE* fp = std::fopen(f.string().c_str(), "wb");
                const char header[0x5c] = {'L', 'O', 'D', 0, char(200)};
                std::fwrite(header, 1, sizeof header, fp);
                std::fclose(fp);
            } else if (r == 5) {
                std::filesystem::create_directory(f);
            }
        }
        const int mode = int(rng() % h3::res::LodSet::kModeCount);
        const bool sprites = rng() % 4 != 0, bitmaps = rng() % 4 != 0;
        const std::string path = dir.string() + "\\";

        // The image: fresh H3Lod objects, SetPath, Open.
        for (int i = 0; i < h3::res::LodSet::kLodCount; ++i)
            ref::CallThis<void*>(ref::addr::kLodCreate, lodArray + i * ref::addr::kLodStride,
                                 h3::res::LodSet::kFileNames[i]);
        **modePtr = mode;
        std::vector<std::string> theirLog, ourLog;
        ref::CallFast<void>(a::kSetPath, path.c_str());
        int theirError = -1;
        g_log = &theirLog;
        // A failure throws the error code; the outer catch stores it and returns false.
        const uint32_t r = throwcatch::CallCatching(a::kOpen, sprites, bitmaps, uint32_t(uintptr_t(&theirError)));
        if (r == 0xFFFFFFFF) theirError = int(throwcatch::g_thrown);
        const bool theirs = r != 0xFFFFFFFF && uint8_t(r) != 0;
        g_log = nullptr;
        // Close what the image opened (H3Lod +4: FILE*), or its CRT runs out of streams.
        for (int i = 0; i < h3::res::LodSet::kLodCount; ++i) {
            uint32_t file;
            std::memcpy(&file, lodArray + i * ref::addr::kLodStride + 4, 4);
            if (file) ref::CallCdecl<int>(a::kFclose, file);
        }

        h3::res::LodArchive lods[h3::res::LodSet::kLodCount];
        int ourError = -1;
        const bool ours = h3::res::LodSet::OpenArchives(path, mode, sprites, bitmaps, &ourError,
                                                        [&](int index, const std::string& p) {
                                                            const bool ok = lods[index].Open(p);
                                                            ourLog.push_back(p + (ok ? " ok" : " fail"));
                                                            return ok;
                                                        });
        failures += !ours;
        required += !ours && ourError == 1;
        if ((theirs != ours || theirLog != ourLog || (!ours && theirError != ourError)) && bad++ < 5) {
            std::string what = "case " + std::to_string(n) + " mode " + std::to_string(mode) + ": " +
                               std::to_string(theirs) + "/" + std::to_string(theirError) + " vs " +
                               std::to_string(ours) + "/" + std::to_string(ourError);
            for (size_t i = 0; i < theirLog.size() || i < ourLog.size(); ++i)
                what += "\n    " + (i < theirLog.size() ? theirLog[i] : "-") + " | " + (i < ourLog.size() ? ourLog[i] : "-");
            test::Fail(__FILE__, __LINE__, what);
        }
    }

    ref::HookImport("KERNEL32.dll", "CreateFileA",
                    reinterpret_cast<const void*>(GetProcAddress(GetModuleHandleA("KERNEL32.dll"), "CreateFileA")));
    std::memcpy(lodArray, savedLods.data(), savedLods.size());
    **modePtr = savedMode;
    std::memcpy(resourcePath, savedPath.data(), savedPath.size());
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::printf("  %d runs: %d failed (%d on a required archive)\n", cases, failures, required);
    CHECK_EQ(bad, 0);
}
