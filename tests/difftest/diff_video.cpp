// Video archive diff test (h3/res/vid.h) against loadAnimHeaders and entry lookup in openSmackerTrack/getBinkFilePtr.
// The game opens archives relative to the current directory (data\Video.vid), so during loading the current
// directory is the game folder (read-only). Smack/Bink libraries are not loaded in the test stand: their
// SmackOpen/BinkOpen are replaced in the IAT and record the handle and file position; soundManager::serviceSounds
// is replaced with RET for the duration of the test.
#include <windows.h>

#include <cctype>
#include <cstring>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/res/vid.h"
#include "test.h"

using namespace h3::res;

namespace {
namespace a {
constexpr ref::Addr kLoadAnimHeaders = {0x598510, 0x5986a0};   // fastcall() -> u8
constexpr ref::Addr kOpenSmackerTrack = {0x598a90, 0x598c20};  // fastcall(name, flags, flags2) -> SmackTag*
constexpr ref::Addr kGetBinkFilePtr = {0x44d270, 0x44db40};    // fastcall(name, flags) -> BINK*
constexpr ref::Addr kServiceSounds = {0x59aad0, 0x59ac60};     // thiscall soundManager::serviceSounds()
// Slots: {handle, counter, directory}: 0 is the game disc, 1 is Video.vid, 2 is h3ab_ahd.vid.
constexpr ref::Addr kHandle[3] = {{0x69feb0, 0x69eec8}, {0x69feac, 0x69eec4}, {0x69fea8, 0x69eec0}};
constexpr ref::Addr kCount[3] = {{0x69fe9c, 0x69eeb4}, {0x69fe94, 0x69eeac}, {0x69fe44, 0x69ee5c}};
constexpr ref::Addr kDir[3] = {{0x69fe8c, 0x69eea4}, {0x69fe40, 0x69ee58}, {0x69fe88, 0x69eea0}};
}  // namespace a

template <class T>
T At(uint32_t va) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(uintptr_t(va)), sizeof(T));
    return v;
}

struct Opened {
    HANDLE h = nullptr;
    int64_t pos = -1;
    uint32_t flags = 0;
};
std::vector<Opened> g_opened;
Opened Capture(HANDLE h, uint32_t flags) {
    LARGE_INTEGER zero{}, cur{};
    SetFilePointerEx(h, zero, &cur, FILE_CURRENT);
    return {h, cur.QuadPart, flags};
}
void* __stdcall FakeSmackOpen(HANDLE h, uint32_t flags, uint32_t /*extraBuf*/) {
    g_opened.push_back(Capture(h, flags));
    return reinterpret_cast<void*>(0x5111);
}
void* __stdcall FakeBinkOpen(HANDLE h, uint32_t flags) {
    g_opened.push_back(Capture(h, flags));
    return reinterpret_cast<void*>(0xb111);
}
}  // namespace

TEST(Diff_Video) {
    const std::string game = test::OriginalDir();
    if (!std::ifstream(game + "/Data/Video.vid")) SKIP("no Video.vid");
    const bool eng = ref::CurrentBuild() != ref::Build::Rus;  // an English build (GOG or ENG HD)
    ref::InitRefLods(game + "/Data");
    ref::SetRefMode(3);
    CHECK(ref::HookImport("smackw32.dll", "_SmackOpen@12", reinterpret_cast<const void*>(&FakeSmackOpen)));
    CHECK(ref::HookImport("binkw32.dll", "_BinkOpen@8", reinterpret_cast<const void*>(&FakeBinkOpen)));
    char oldDir[MAX_PATH];
    GetCurrentDirectoryA(MAX_PATH, oldDir);
    SetCurrentDirectoryA(game.c_str());
    CHECK_EQ(int(ref::CallFast<uint8_t>(a::kLoadAnimHeaders)), 1);
    SetCurrentDirectoryA(oldDir);

    VideoSet mine;
    CHECK(mine.Open(game, 3));
    // Directories: the game-disc archive is not opened in the test stand (RUS has an empty string instead of a path).
    CHECK(At<HANDLE>(a::kHandle[0]) == nullptr);
    for (int s = 1; s < VideoSet::kSlots; ++s) {
        const std::vector<VidEntry>& es = mine.Slot(s).Entries();
        CHECK_EQ(At<uint32_t>(a::kCount[s]), uint32_t(es.size()));
        const uint8_t* dir = At<const uint8_t*>(a::kDir[s]);
        CHECK(es.empty() || (dir && std::memcmp(dir, es.data(), es.size() * sizeof(VidEntry)) == 0));
    }

    // Lookup: names of all entries without extension (in mixed case), with extension, absent ones; modes 0..3.
    std::mt19937 rng(62);
    std::vector<std::string> names = {"", "nosuch", "BukaLogo.smk", ".", "3dologo"};
    for (const VidEntry& e : mine.Slot(1).Entries()) {
        char n[41] = {};
        std::memcpy(n, e.name, 40);
        std::string v = n;
        const size_t dot = v.rfind('.');
        std::string base = dot == std::string::npos ? v : v.substr(0, dot);
        names.push_back(base);
        for (char& c : base) c = char(rng() % 2 ? std::toupper(static_cast<unsigned char>(c)) : std::tolower(static_cast<unsigned char>(c)));
        names.push_back(base);
    }
    uint8_t* svc = reinterpret_cast<uint8_t*>(uintptr_t(uint32_t(a::kServiceSounds)));
    const uint8_t saved = *svc;
    *svc = 0xC3;  // RET: there is no sound manager in the test stand
    int bad = 0, found = 0, compared = 0;
    for (int mode = 0; mode <= 3; ++mode) {
        ref::SetRefMode(mode);
        for (const std::string& n : names)
            for (int bink = 0; bink < 2; ++bink) {
                g_opened.clear();
                const uint32_t f1 = rng() & 0xff0000, f2 = rng() & 0x0f;
                const uint32_t r = bink ? ref::CallFast<uint32_t>(a::kGetBinkFilePtr, n.c_str(), f1)
                                        : ref::CallFast<uint32_t>(a::kOpenSmackerTrack, n.c_str(), f1, f2);
                VidHit hit;
                const bool ours = mine.Find(mode, n.c_str(), bink ? ".bik" : ".smk", hit);
                ++compared;
                bool same = (r != 0) == ours && g_opened.size() == (ours ? 1u : 0u);
                if (same && ours) {
                    ++found;
                    const Opened& o = g_opened[0];
                    same = o.h == At<HANDLE>(a::kHandle[hit.slot]) && o.pos == int64_t(hit.offset) &&
                           o.flags == (bink ? (f1 | 0x8000000u) : (f1 | f2 | 0x1140u));
                }
                if (!same && bad++ < 5) test::Fail(__FILE__, __LINE__, "mode " + std::to_string(mode) + (bink ? " bik '" : " smk '") + n + "'");
            }
    }
    *svc = saved;
    ref::SetRefMode(3);
    uint64_t b = 0, e = 0;
    const bool range = mine.Slot(1).Range(0, b, e);
    std::printf("  Video.vid: %zu entries (#0 %.40s: %llu..%llu), h3ab_ahd.vid: %zu; lookups %d, found %d%s\n",
                mine.Slot(1).Entries().size(), mine.Slot(1).Entries().empty() ? "" : mine.Slot(1).Entries()[0].name,
                range ? (unsigned long long)b : 0ull, range ? (unsigned long long)e : 0ull, mine.Slot(2).Entries().size(), compared,
                found, eng ? "" : " (RUS: the game-disc archive is not used)");
    CHECK_EQ(bad, 0);
}
