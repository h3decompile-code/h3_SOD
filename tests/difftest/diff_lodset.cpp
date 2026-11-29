// Diff test of the LOD set and lookup order: the game's global H3Lod objects are opened by its own functions (its
// fopen), the mode is supplied through the pointer 0x6982b4, lookup is 0x55cfd0; compared with h3::res::LodSet::Find.
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/res/lodset.h"
#include "test.h"

using h3::res::LodList;
using h3::res::LodSet;

namespace {

std::string DataDir() { return test::OriginalDir() + "/Data"; }

int RefFind(int mode, const char* name) {
    ref::SetRefMode(mode);
    uint32_t r = ref::CallFast<uint32_t>(ref::addr::kLodSetFind, name);
    return r ? int((r - 4 - ref::addr::kLodArray) / ref::addr::kLodStride) : -1;
}

}  // namespace

TEST(Diff_LodSet_Find) {
    LodSet set;
    set.Open(DataDir());
    if (!set.Lod(0).IsOpen() || !set.Lod(1).IsOpen()) SKIP("no H3bitmap.lod/H3sprite.lod");
    ref::InitRefLods(DataDir());
    std::vector<std::string> names;
    for (int l = 0; l < 2; ++l)
        for (const auto& e : set.Lod(l).Entries()) {
            names.emplace_back(e.name);
            std::string lo = e.name;
            for (char& c : lo) c = char(std::tolower(static_cast<unsigned char>(c)));
            names.push_back(lo);
        }
    names.push_back("NOSUCHFILE.PCX");
    names.push_back("");
    int compared = 0, bad = 0;
    for (int mode = 0; mode < LodSet::kModeCount; ++mode)
        for (const auto& n : names) {
            int mine = set.Find(mode, LodList::Bitmaps, n.c_str());
            int theirs = RefFind(mode, n.c_str());
            ++compared;
            if (mine != theirs && bad++ < 10)
                test::Fail(__FILE__, __LINE__, "mode " + std::to_string(mode) + " '" + n + "': " + std::to_string(mine) +
                                                   " vs ref " + std::to_string(theirs));
        }
    std::printf("  compared %d lookups\n", compared);
    CHECK_EQ(bad, 0);
}

// Mode selection at startup: all 32 combinations of the five Armageddon's Blade files in a temporary directory, the
// path with and without a trailing backslash, different initial values of the mode variable.
TEST(Diff_LodSet_SelectMode) {
    namespace fs = std::filesystem;
    const ref::Addr kSelect = {0x4ed280, 0x4ecf80};   // fastcall(const char* dir)
    const ref::Addr kModeVar = {0x67f554, 0x67e574};  // int, default 2
    const char* const files[5] = {"h3blade.exe", "data\\h3ab_bmp.lod", "data\\h3ab_spr.lod", "data\\h3ab_ahd.snd",
                                  "data\\h3ab_ahd.vid"};
    const fs::path root = fs::temp_directory_path() / test::TempName("h3_difftest_mode");
    int* modeVar = reinterpret_cast<int*>(uint32_t(kModeVar));
    if (ref::CurrentBuild() == ref::Build::Gog) {
        // The original Complete exe has no mode selection (no h3blade.exe check): the mode variable is 3 from the start.
        CHECK_EQ(*modeVar, 3);
        SKIP("GOG: no mode selection; the mode is 3");
    }
    const int saved = *modeVar;
    int bad = 0, compared = 0;
    for (int mask = 0; mask < 32; ++mask) {
        fs::remove_all(root);
        fs::create_directories(root / "data");
        for (int i = 0; i < 5; ++i)
            if (mask & (1 << i)) std::ofstream(root / files[i]) << "x";
        for (int slash = 0; slash < 2; ++slash) {
            const std::string dir = root.string() + (slash ? "\\" : "");
            for (int start : {2, 0, 3}) {
                *modeVar = start;
                ref::CallFast<void>(kSelect, dir.c_str());
                const int theirs = *modeVar;
                const int mine = LodSet::SelectMode(dir, start);
                ++compared;
                if (theirs != mine && bad++ < 5)
                    test::Fail(__FILE__, __LINE__, "files " + std::to_string(mask) + ": " + std::to_string(theirs) + " vs " + std::to_string(mine));
            }
        }
    }
    fs::remove_all(root);
    *modeVar = saved;
    std::printf("  compared %d calls\n", compared);
    CHECK_EQ(bad, 0);
    // The installed game: all files are present, so mode 3.
    if (fs::exists(test::OriginalDir() + "/h3blade.exe")) CHECK_EQ(LodSet::SelectMode(test::OriginalDir(), 2), 3);
}
