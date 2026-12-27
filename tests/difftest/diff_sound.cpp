// Sound diff test: .snd archives (h3/res/snd.h) against the game's loadSoundHeaders and GetSoundFile, and the sound
// loader (h3/res/loader.h LoadSample) against loadSample. The game opens archives relative to the current directory
// (data\heroes3.snd), so for the duration of the test the current directory is the game folder (read-only).
#include <windows.h>

#include <cctype>
#include <fstream>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/mod/options.h"
#include "h3/res/loader.h"
#include "test.h"

using namespace h3::res;

namespace {
namespace a {
constexpr ref::Addr kSndTableInit = {0x5594f0, 0x5596f0};  // C++ initializer of the slot table
constexpr ref::Addr kLoadHeaders = {0x5987a0, 0x598930};   // fastcall() -> u8
constexpr ref::Addr kGetSoundFile = {0x55c340, 0x55c220};  // fastcall(name, auto_ptr<char>*, [int* size]) -> bool
constexpr ref::Addr kLoadSample = {0x55c5d0, 0x55c4b0};    // fastcall(name) -> sample* (no cache)
constexpr ref::Addr kFree = {0x60b0f0, 0x60a190};          // the image's operator delete
}  // namespace a

int g_boxes = 0;
std::string g_lastBoxText;
int WINAPI StubMessageBox(HWND, LPCSTR text, LPCSTR, UINT) {
    ++g_boxes;
    g_lastBoxText = text ? text : "";
    return IDOK;
}

struct AutoPtr {  // std::auto_ptr<char> VC6: {bool owns; char* p}
    uint8_t owns;
    uint8_t pad[3];
    char* p;
};
}  // namespace

TEST(Diff_Sound) {
    const std::string game = test::OriginalDir();
    if (!std::ifstream(game + "/Data/heroes3.snd")) SKIP("no heroes3.snd");
    ref::InitRefLods(game + "/Data");
    ref::SetRefMode(3);
    CHECK(ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&StubMessageBox)));
    char oldDir[MAX_PATH];
    GetCurrentDirectoryA(MAX_PATH, oldDir);
    SetCurrentDirectoryA(game.c_str());
    ref::CallCdecl<void>(a::kSndTableInit);
    CHECK_EQ(int(ref::CallFast<uint8_t>(a::kLoadHeaders)), 1);
    SetCurrentDirectoryA(oldDir);

    SoundSet mine;
    CHECK(mine.Open(game, 3));
    // Names: all entries of both archives (with and without extension, in another case), with several dots, absent.
    std::mt19937 rng(61);
    std::vector<std::string> names;
    for (int s = 1; s < SoundSet::kSlots; ++s)
        for (const SndEntry& e : mine.Slot(s).Entries()) {
            char n[41] = {};
            std::memcpy(n, e.name, 40);
            std::string v = n;
            names.push_back(v);
            names.push_back(v + ".wav");
            std::string u = v + ".WAV.bak";
            for (char& c : u) c = char(rng() % 2 ? std::toupper(static_cast<unsigned char>(c)) : std::tolower(static_cast<unsigned char>(c)));
            names.push_back(u);
        }
    names.push_back("nosuchsound.wav");
    // SoD_SP's search by halves (0x10010270) compares its bounds unsigned: for a name before the first of the sorted list
    // it goes on to the record before the array, heap bytes that an empty name equals when they start with 0. The game
    // asks for no empty name; what is found there is no rule to compare.
    if (!h3::mod::SodSpLoaded()) {
        names.push_back("");
        names.push_back(".wav");
    }

    int bad = 0, found = 0, compared = 0;
    std::vector<uint8_t> ours;
    for (int mode : {2, 3}) {
        ref::SetRefMode(mode);
        for (const std::string& n : names) {
            AutoPtr ap{};
            int size = -1;
            const bool theirs = ref::CallFast<uint8_t>(a::kGetSoundFile, n.c_str(), static_cast<void*>(&ap), &size) != 0;
            const bool mineOk = mine.Find(mode, n.c_str(), ours);
            ++compared;
            if (theirs) ++found;
            const bool same = theirs == mineOk && (!theirs || (size_t(size) == ours.size() && std::memcmp(ap.p, ours.data(), ours.size()) == 0));
            if (!same && bad++ < 5) test::Fail(__FILE__, __LINE__, "mode " + std::to_string(mode) + " '" + n + "'");
            if (ap.owns && ap.p) ref::CallCdecl<void>(a::kFree, static_cast<void*>(ap.p));
        }
    }
    std::printf("  GetSoundFile: compared %d lookups, found %d\n", compared, found);

    // loadSample (no cache in the original; on our side, LoadSample on an empty cache every time).
    ref::SetRefMode(3);
    int boxes = 0;
    for (int k = 0; k < 300; ++k) {
        const std::string n = k < 3 ? std::string("nosuch") + char('a' + k) + ".wav" : names[rng() % names.size()];
        ResourceCache cache;
        ResourceContext ctx;
        ctx.cache = &cache;
        ctx.mode = 3;
        ctx.sounds = &mine;
        int myBoxes = 0;
        ctx.onMissing = [&](const char*, int, const char*) { ++myBoxes; };
        g_boxes = 0;
        uint8_t* r = ref::CallFast<uint8_t*>(a::kLoadSample, n.c_str());
        SampleResource* m = LoadSample(ctx, n.c_str());
        boxes += g_boxes;
        bool same = (r != nullptr) == (m != nullptr) && g_boxes == myBoxes;
        if (same && r) {
            uint32_t size, p0, p1, p2;
            const uint8_t* data;
            std::memcpy(&data, r + 0x20, 4);
            std::memcpy(&size, r + 0x24, 4);
            std::memcpy(&p0, r + 0x28, 4);
            std::memcpy(&p1, r + 0x2c, 4);
            std::memcpy(&p2, r + 0x30, 4);
            same = std::string(reinterpret_cast<const char*>(r + 4)) == m->Name() && size == m->data.size() &&
                   std::memcmp(data, m->data.data(), size) == 0 && int32_t(p0) == m->param0 && int32_t(p1) == m->param1 &&
                   int32_t(p2) == m->param2;
        }
        if (!same && bad++ < 5) test::Fail(__FILE__, __LINE__, "loadSample '" + n + "'");
        if (r) ref::CallThis<void>(*reinterpret_cast<uint32_t*>(*reinterpret_cast<uint32_t*>(r)), static_cast<void*>(r), 1);
        if (m) cache.Release(m);
    }
    std::printf("  loadSample: 300 loads, \"not found\" message boxes %d\n", boxes);
    CHECK_EQ(bad, 0);
}
