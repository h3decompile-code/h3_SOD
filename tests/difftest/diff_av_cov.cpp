// Branch coverage of the sound / video tier's exe-side logic (GOG only): the cases the other sound / video tests do not
// reach. The playback libraries are trapped alike for the image and for ours; only which file, entry, track or sample
// is asked for, with which parameters, and the state after it are compared.
//
// Diff_VideoArchiveLookup: openSmackerTrack GOG 0x598790 and BinkManager::getBinkFilePtr GOG 0x44d5a0 over three
// crafted archives (h3ab_ahd.vid, Video.vid and the game disc's archive, which the stands never open: the installed
// h3ab_ahd.vid has no entries) in every video game state, against h3::res::VideoSet::Find over the same files.
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/res/loader.h"
#include "h3/res/snd.h"
#include "h3/res/vid.h"
#include "test.h"

namespace {

template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}
std::string N(int64_t v) { return std::to_string(v); }

class Saved {
public:
    Saved(uint32_t at, size_t n) : p_(reinterpret_cast<uint8_t*>(uintptr_t(at))), bytes_(p_, p_ + n) {}
    ~Saved() { std::memcpy(p_, bytes_.data(), bytes_.size()); }

private:
    uint8_t* p_;
    std::vector<uint8_t> bytes_;
};
class IatSwap {
public:
    IatSwap(uint32_t at, const void* fn) : p_(reinterpret_cast<uint32_t*>(uintptr_t(at))) {
        DWORD old;
        VirtualProtect(p_, 4, PAGE_READWRITE, &old);
        saved_ = *p_;
        *p_ = uint32_t(uintptr_t(fn));
        VirtualProtect(p_, 4, old, &old);
    }
    ~IatSwap() {
        DWORD old;
        VirtualProtect(p_, 4, PAGE_READWRITE, &old);
        *p_ = saved_;
        VirtualProtect(p_, 4, old, &old);
    }
    IatSwap(const IatSwap&) = delete;
    IatSwap& operator=(const IatSwap&) = delete;

private:
    uint32_t* p_;
    uint32_t saved_;
};

// The temporary directory of this process's crafted files (removed at the end of each test).
std::string TempDir(const char* what) {
    char base[MAX_PATH];
    GetTempPathA(MAX_PATH, base);
    const std::string d = std::string(base) + "h3_" + what + "_" + N(GetCurrentProcessId());
    CreateDirectoryA(d.c_str(), nullptr);
    return d;
}

// ---- Diff_VideoArchiveLookup
// The image's archive slots: {file, directory, count}. 1: h3ab_ahd.vid (our slot 2), 2: Video.vid (slot 1), 3: the
// game disc's archive (slot 0).
constexpr uint32_t kVidFile[3] = {0x69fe48, 0x69fe4c, 0x69fe50}, kVidHeader[3] = {0x69fe28, 0x69fde0, 0x69fe2c},
                   kVidCount[3] = {0x69fde4, 0x69fe34, 0x69fe3c};
constexpr int kOurSlot[3] = {2, 1, 0};
constexpr uint32_t kOpenSmackerTrack = 0x598790, kGetBinkFilePtr = 0x44d5a0, kServiceSounds = 0x59a7d0,
                   kGameStatePtr = 0x69923c, kSoundManager = 0x6993c4;
constexpr uint32_t kIatSetFilePointer = 0x63a1a0, kIatSmackOpen = 0x63a464;

struct Opened {
    uint32_t file = 0, offset = 0, flags = 0;
    int serviced = 0;
};
std::vector<Opened> g_opened;
int g_serviced = 0;
uint32_t g_lastFile = 0, g_lastOffset = 0;
uint32_t __stdcall FakeSetFilePointer(uint32_t h, int32_t off, int32_t* high, uint32_t how) {
    if (high || how != FILE_BEGIN) g_opened.push_back({0xdead, 0, 0, 0});
    g_lastFile = h, g_lastOffset = uint32_t(off);
    return uint32_t(off);
}
uint32_t __stdcall FakeSmackOpen(uint32_t h, uint32_t flags, uint32_t extra) {
    (void)extra;  // SMACKAUTOEXTRA
    g_opened.push_back({h, g_lastFile == h ? g_lastOffset : 0xffffffff, flags, g_serviced});
    return 0x5111;
}
uint32_t __stdcall FakeBinkOpen(uint32_t h, uint32_t flags) {
    g_opened.push_back({h, g_lastFile == h ? g_lastOffset : 0xffffffff, flags, g_serviced});
    return 0xb111;
}
void __fastcall FakeServiceSounds(void*, void*) { ++g_serviced; }

void WriteVid(const std::string& path, const std::vector<std::pair<std::string, uint32_t>>& entries) {
    std::ofstream f(path, std::ios::binary);
    const uint32_t n = uint32_t(entries.size());
    f.write(reinterpret_cast<const char*>(&n), 4);
    for (const auto& e : entries) {
        h3::res::VidEntry v = {};
        std::strncpy(v.name, e.first.c_str(), sizeof(v.name) - 1);
        v.offset = e.second;
        f.write(reinterpret_cast<const char*>(&v), sizeof(v));
    }
}

}  // namespace

TEST(Diff_VideoArchiveLookup) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    using namespace h3::res;
    std::mt19937 rng(70531);
    auto r = [&](int n) { return int(rng() % uint32_t(n)); };
    // Names: shared ones (the same stem in several archives, different offsets), mixed case, both extensions, a name
    // of 39 characters (the longest one that fits name[40]).
    std::vector<std::string> stems = {"Intro", "LoseCstl", "h3abab1", "Credits", "hsAnim", "PgTrnLft", "Evil2ap1",
                                      "shared", "Shared2", std::string(35, 'q')};
    std::vector<std::pair<std::string, uint32_t>> arch[3];  // our slots 0 (disc), 1 (Video.vid), 2 (h3ab_ahd.vid)
    for (int s = 0; s < 3; ++s)
        for (const std::string& st : stems)
            if (r(3) != 0) {
                std::string n = st;
                for (char& c : n) c = char(r(2) ? toupper(static_cast<unsigned char>(c)) : tolower(static_cast<unsigned char>(c)));
                arch[s].push_back({n + (r(2) ? ".smk" : ".bik"), 0x1000u * uint32_t(s + 1) + uint32_t(arch[s].size()) * 0x10});
                if (r(4) == 0) arch[s].push_back({n + ".smk", 0x1000u * uint32_t(s + 1) + 0x800 + uint32_t(arch[s].size())});
            }
    const std::string dir = TempDir("vidcov");
    CreateDirectoryA((dir + "\\data").c_str(), nullptr);
    WriteVid(dir + "\\data\\h3ab_ahd.vid", arch[2]);
    WriteVid(dir + "\\data\\Video.vid", arch[1]);
    WriteVid(dir + "\\disc.vid", arch[0]);
    VideoSet ours;
    CHECK(ours.Open(dir, 3));
    CHECK(ours.OpenDisc(dir + "\\disc.vid"));

    // The image's slots point at the same entries (its own directory buffers are not needed: the lookup only reads).
    Saved saved[] = {{kVidFile[0], 4}, {kVidFile[1], 4}, {kVidFile[2], 4}, {kVidHeader[0], 4}, {kVidHeader[1], 4},
                     {kVidHeader[2], 4}, {kVidCount[0], 4}, {kVidCount[1], 4}, {kVidCount[2], 4},
                     {kGameStatePtr, 4}, {kSoundManager, 4}};
    (void)saved;
    static int32_t state = 0;
    alignas(4) static uint8_t soundMgr[0x100] = {};
    At<uint32_t>(kGameStatePtr) = uint32_t(uintptr_t(&state));
    At<uint32_t>(kSoundManager) = uint32_t(uintptr_t(soundMgr));
    for (int i = 0; i < 3; ++i) {
        const auto& es = ours.Slot(kOurSlot[i]).Entries();
        At<uint32_t>(kVidFile[i]) = 0x7700u + uint32_t(i);
        At<uint32_t>(kVidHeader[i]) = uint32_t(uintptr_t(es.data()));
        At<uint32_t>(kVidCount[i]) = uint32_t(es.size());
    }
    IatSwap sfp(kIatSetFilePointer, reinterpret_cast<const void*>(&FakeSetFilePointer));
    IatSwap smk(kIatSmackOpen, reinterpret_cast<const void*>(&FakeSmackOpen));
    CHECK(ref::HookImport("binkw32.dll", "_BinkOpen@8", reinterpret_cast<const void*>(&FakeBinkOpen)));
    uint8_t* svc = reinterpret_cast<uint8_t*>(uintptr_t(kServiceSounds));
    const uint8_t svcSaved[5] = {svc[0], svc[1], svc[2], svc[3], svc[4]};
    DWORD svcProtect = 0;  // the page's protection as the stand left it (put back after)
    {
        VirtualProtect(svc, 5, PAGE_EXECUTE_READWRITE, &svcProtect);
        const int32_t rel = int32_t(uintptr_t(&FakeServiceSounds)) - int32_t(uintptr_t(svc) + 5);
        svc[0] = 0xE9;
        std::memcpy(svc + 1, &rel, 4);
    }

    std::vector<std::string> names = {"", "nosuch", "Intro.smk", "."};
    for (const std::string& st : stems) {
        names.push_back(st);
        std::string up = st;
        for (char& c : up) c = char(toupper(static_cast<unsigned char>(c)));
        names.push_back(up);
    }
    int bad = 0, compared = 0, found = 0, perSlot[3] = {};
    for (int mode = 0; mode <= 4; ++mode) {
        state = mode;
        for (const std::string& n : names)
            for (int bink = 0; bink < 2; ++bink) {
                g_opened.clear();
                g_serviced = 0;
                const uint32_t f1 = rng() & 0xff0000, f2 = rng() & 0x0f;
                const uint32_t res = bink ? ref::CallFast<uint32_t>(kGetBinkFilePtr, n.c_str(), f1)
                                          : ref::CallFast<uint32_t>(kOpenSmackerTrack, n.c_str(), f1, f2);
                VidHit hit;
                // The video game state is the mode VideoSet::Find takes (1: h3ab_ahd.vid first, 3: last).
                const bool mine = ours.Find(mode, n.c_str(), bink ? ".bik" : ".smk", hit);
                ++compared;
                bool same = (res != 0) == mine && g_opened.size() == (mine ? 1u : 0u);
                if (same && mine) {
                    ++found, ++perSlot[hit.slot];
                    const Opened& o = g_opened[0];
                    const int imageSlot = hit.slot == 2 ? 0 : hit.slot == 1 ? 1 : 2;
                    same = o.file == 0x7700u + uint32_t(imageSlot) && o.offset == hit.offset && o.serviced == 1 &&
                           o.flags == (bink ? (f1 | 0x8000000u) : (f1 | f2 | 0x1140u));
                }
                if (!same && bad++ < 8)
                    test::Fail(__FILE__, __LINE__, "mode " + N(mode) + (bink ? " bik '" : " smk '") + n + "': image " +
                                                       N(res != 0) + " (" + N(int64_t(g_opened.size())) + " opens), ours " + N(mine));
            }
    }
    {
        DWORD old;
        std::memcpy(svc, svcSaved, 5);
        VirtualProtect(svc, 5, svcProtect, &old);
    }
    std::printf("    Diff_VideoArchiveLookup: %d lookups, %d found (disc %d, Video.vid %d, h3ab_ahd.vid %d)\n", compared,
                found, perSlot[0], perSlot[1], perSlot[2]);
    CHECK_EQ(bad, 0);
    DeleteFileA((dir + "\\data\\h3ab_ahd.vid").c_str());
    DeleteFileA((dir + "\\data\\Video.vid").c_str());
    DeleteFileA((dir + "\\disc.vid").c_str());
    RemoveDirectoryA((dir + "\\data").c_str());
    RemoveDirectoryA(dir.c_str());
}

// ---- Diff_SoundArchiveFiles
// loadSoundHeaders GOG 0x5984a0 (a missing heroes3.snd or h3ab_ahd.snd: the message box and 0; the game disc's
// archive, the third slot, opened when its file exists), ResourceManager::GetSoundFile GOG 0x55c130 over the disc's
// archive and with the caller's auto_ptr already holding a buffer, loadSample GOG 0x55c3c0 (a loose file under the
// data prefix; a missing sample whose default.wav is missing too: two message boxes and no sample) and
// deleteSoundHeaders GOG 0x5986e0 (every file closed, every directory freed), over crafted archives, against
// h3::res::SoundSet / LoadSample.
namespace {

constexpr uint32_t kLoadSoundHeaders = 0x5984a0, kDeleteSoundHeaders = 0x5986e0, kGetSoundFile = 0x55c130,
                   kLoadSample = 0x55c3c0, kImageNew = 0x616ed2, kImageDelete = 0x60ab30;
constexpr uint32_t kIatCreateFile = 0x63a104, kGeneralText = 0x6a5d5c, kDataPrefix = 0x69e4f0;
// The slots {file, directory, count}: 0 the game disc's archive, 1 heroes3.snd, 2 h3ab_ahd.snd.
constexpr uint32_t kSndFile[3] = {0x682e84, 0x682e80, 0x682e7c}, kSndHeader[3] = {0x69d84c, 0x69d848, 0x69d850},
                   kSndCount[3] = {0x69e5ac, 0x69e5a8, 0x69e5a4};

std::string g_sndDir;
bool g_haveHeroes3 = true, g_haveExpansion = true, g_haveDisc = true;
HANDLE __stdcall RedirectCreateFile(const char* path, DWORD access, DWORD share, void* sa, DWORD disp, DWORD flags,
                                    HANDLE tmpl) {
    const std::string p = path ? path : "";
    std::string to;
    if (_stricmp(p.c_str(), "data\\heroes3.snd") == 0) to = g_haveHeroes3 ? g_sndDir + "\\data\\heroes3.snd" : "";
    else if (_stricmp(p.c_str(), "data\\h3ab_ahd.snd") == 0) to = g_haveExpansion ? g_sndDir + "\\data\\h3ab_ahd.snd" : "";
    else if (p.size() > 4 && _stricmp(p.c_str() + p.size() - 4, ".snd") == 0)
        to = g_haveDisc ? g_sndDir + "\\disc.snd" : "";  // getDriveArchivePath's file with ".snd"
    else
        to = p;  // the image's CRT fopen (loadSample's loose file)
    if (to.empty()) return INVALID_HANDLE_VALUE;
    return CreateFileA(to.c_str(), access, share, static_cast<LPSECURITY_ATTRIBUTES>(sa), disp, flags, tmpl);
}
int g_sndBoxes = 0;
int WINAPI SndMessageBox(HWND, LPCSTR, LPCSTR, UINT) {
    ++g_sndBoxes;
    return IDOK;
}

void WriteSnd(const std::string& path, const std::vector<std::pair<std::string, std::vector<uint8_t>>>& entries) {
    std::ofstream f(path, std::ios::binary);
    const uint32_t n = uint32_t(entries.size());
    f.write(reinterpret_cast<const char*>(&n), 4);
    uint32_t off = 4 + 0x30 * n;
    for (const auto& e : entries) {
        h3::res::SndEntry v = {};
        std::strncpy(v.name, e.first.c_str(), sizeof(v.name) - 1);
        v.offset = off;
        v.size = uint32_t(e.second.size());
        off += v.size;
        f.write(reinterpret_cast<const char*>(&v), sizeof(v));
    }
    for (const auto& e : entries) f.write(reinterpret_cast<const char*>(e.second.data()), std::streamsize(e.second.size()));
}

struct VcString {  // VC6 std::string: {allocator byte; char* ptr; size_t len; size_t res}
    uint32_t alloc;
    const char* ptr;
    uint32_t len, res;
};
struct ImgAutoPtr {  // VC6 std::auto_ptr<char>: {bool owns; char* p}
    uint8_t owns;
    uint8_t pad[3];
    uint8_t* p;
};

}  // namespace

TEST(Diff_SoundArchiveFiles) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    using namespace h3::res;
    std::mt19937 rng(80431);
    auto bytes = [&](size_t n) {
        std::vector<uint8_t> v(n);
        for (uint8_t& b : v) b = uint8_t(rng());
        return v;
    };
    g_sndDir = TempDir("sndcov");
    CreateDirectoryA((g_sndDir + "\\data").c_str(), nullptr);
    CreateDirectoryA((g_sndDir + "\\loose").c_str(), nullptr);
    // heroes3.snd without default.wav (a miss then reports twice), h3ab_ahd.snd, the disc's archive with names of
    // the others (the slot order decides) and its own.
    // (Sizes past the names' string blocks: a freed block of the same size comes back for the next buffer.)
    WriteSnd(g_sndDir + "\\data\\heroes3.snd", {{"Alpha", bytes(40 + 300)}, {"Beta", bytes(17 + 300)}, {"Shared", bytes(9 + 300)}});
    WriteSnd(g_sndDir + "\\data\\h3ab_ahd.snd", {{"Gamma", bytes(23 + 300)}, {"SHARED", bytes(31 + 300)}});
    WriteSnd(g_sndDir + "\\disc.snd", {{"Delta", bytes(12 + 300)}, {"shared", bytes(5 + 300)}, {"alpha", bytes(7 + 300)}});
    CreateDirectoryA((g_sndDir + "\\noab").c_str(), nullptr);
    CreateDirectoryA((g_sndDir + "\\noab\\data").c_str(), nullptr);
    CopyFileA((g_sndDir + "\\data\\heroes3.snd").c_str(), (g_sndDir + "\\noab\\data\\heroes3.snd").c_str(), FALSE);
    {
        std::ofstream f(g_sndDir + "\\loose\\Loose.wav", std::ios::binary);
        const std::vector<uint8_t> b = bytes(29);
        f.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
    }
    const std::vector<std::string> names = {"Alpha", "alpha.wav", "BETA.WAV", "Gamma", "gamma.x.y", "Delta.wav",
                                            "Shared", "shared.wav", "nosuch.wav", "", ".wav", "Loose.wav"};

    // The image's state this test changes, put back at the end (the stand's archives stay open behind it).
    Saved saved[] = {{kSndFile[0], 4}, {kSndFile[1], 4}, {kSndFile[2], 4}, {kSndHeader[0], 4}, {kSndHeader[1], 4},
                     {kSndHeader[2], 4}, {kSndCount[0], 4}, {kSndCount[1], 4}, {kSndCount[2], 4},
                     {kGameStatePtr, 4}, {kGeneralText, 4}, {kDataPrefix, 16}};
    (void)saved;
    ref::InitRefLods(test::OriginalDir() + "/Data");      // the mode's archive lists (initializer 0x559760)
    ref::CallCdecl<void>(ref::Addr{0x5594f0, 0x5596f0});  // the slot lists GetSoundFile walks (C++ initializer)
    IatSwap cf(kIatCreateFile, reinterpret_cast<const void*>(&RedirectCreateFile));
    CHECK(ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&SndMessageBox)));
    // g_generalText: the two texts the open errors show (indices 664 / 665 of its string table at +0x20).
    static const char* texts[700] = {};
    texts[664] = "sound archive";
    texts[665] = "sound file error";
    alignas(4) static uint8_t generalText[0x40] = {};
    *reinterpret_cast<const char***>(generalText + 0x20) = texts;
    At<uint32_t>(kGeneralText) = uint32_t(uintptr_t(generalText));
    static int32_t state = 0;
    At<uint32_t>(kGameStatePtr) = uint32_t(uintptr_t(&state));
    // The loose-file prefix (the data directory string the image's loadSample puts before a name).
    static std::string prefix;
    prefix = g_sndDir + "\\loose\\";
    static char prefixBuf[MAX_PATH + 2] = {};
    std::memcpy(prefixBuf + 1, prefix.c_str(), prefix.size() + 1);
    prefixBuf[0] = char(0xff);  // the VC6 reference count "frozen": the image copies the text instead of sharing it
    At<VcString>(kDataPrefix) = {0, prefixBuf + 1, uint32_t(prefix.size()), uint32_t(prefix.size())};
    for (uint32_t a : kSndFile) At<uint32_t>(a) = 0xffffffff;
    for (uint32_t a : kSndHeader) At<uint32_t>(a) = 0;

    int bad = 0, loads = 0, lookups = 0, samples = 0, boxes = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (int sc = 0; sc < 5 && bad < 10; ++sc)
        for (int mode = 0; mode <= 3 && bad < 10; ++mode) {
            g_haveHeroes3 = sc != 0;
            g_haveExpansion = sc != 1;
            g_haveDisc = sc >= 3;
            state = mode;
            g_sndBoxes = 0;
            const std::string what = "case " + N(sc) + " mode " + N(mode);
            const bool image = ref::CallCdecl<uint8_t>(kLoadSoundHeaders) != 0;
            ++loads;
            SoundSet ours;
            // Ours opens from a directory that holds the files the image's CreateFileA finds.
            const std::string ourDir = sc == 0 ? g_sndDir + "\\none" : sc == 1 ? g_sndDir + "\\noab" : g_sndDir;
            const bool mine = ours.Open(ourDir, mode);
            if (mine && g_haveDisc) ours.OpenDisc(g_sndDir + "\\disc.snd");
            if (image != mine || g_sndBoxes != (mine ? 0 : 1)) fail(what + ": loadSoundHeaders " + N(image) + " vs " + N(mine));
            boxes += g_sndBoxes;
            if (image && mine) {
                for (int s = 0; s < 3; ++s) {
                    const auto& es = ours.Slot(s).Entries();
                    const bool open = At<uint32_t>(kSndFile[s]) != 0xffffffff;
                    if (open != ours.Slot(s).IsOpen() ||
                        (open && (At<uint32_t>(kSndCount[s]) != es.size() ||
                                  std::memcmp(reinterpret_cast<void*>(uintptr_t(At<uint32_t>(kSndHeader[s]))), es.data(),
                                              es.size() * sizeof(SndEntry)) != 0)))
                        fail(what + ": slot " + N(s));
                }
                // GetSoundFile: the caller's auto_ptr empty (loadSample's) or owning an older buffer (the reset frees
                // it; no caller of the exe passes one).
                for (const std::string& n : names) {
                    std::vector<uint8_t> want;
                    const bool found = ours.Find(mode, n.c_str(), want);
                    for (int how = 0; how < 2; ++how) {
                        ImgAutoPtr ap{};
                        if (how == 1) ap.owns = 1, ap.p = ref::CallCdecl<uint8_t*>(kImageNew, 16u);
                        int32_t size = -1;
                        const bool got = ref::CallFast<uint8_t>(kGetSoundFile, n.c_str(), static_cast<void*>(&ap), &size) != 0;
                        ++lookups;
                        if (got != found || (got && (size_t(size) != want.size() || !ap.owns ||
                                                     std::memcmp(ap.p, want.data(), want.size()) != 0)))
                            fail(what + ": GetSoundFile '" + n + "' how " + N(how));
                        if (ap.owns && ap.p) ref::CallCdecl<void>(kImageDelete, static_cast<void*>(ap.p));
                    }
                }
                // loadSample (a miss: the message box; default.wav missing too: the second box, no sample).
                for (const std::string& n : names) {
                    ResourceCache cache;
                    ResourceContext ctx;
                    ctx.cache = &cache;
                    ctx.mode = mode;
                    ctx.sounds = &ours;
                    ctx.diskPrefix = prefix;
                    int myBoxes = 0;
                    ctx.onMissing = [&](const char*, int, const char*) { ++myBoxes; };
                    g_sndBoxes = 0;
                    uint8_t* r = ref::CallFast<uint8_t*>(kLoadSample, n.c_str());
                    SampleResource* m = LoadSample(ctx, n.c_str());
                    ++samples;
                    boxes += g_sndBoxes;
                    bool same = (r != nullptr) == (m != nullptr) && g_sndBoxes == myBoxes;
                    if (same && r) {
                        uint32_t size, p0, p1, p2;
                        const uint8_t* data;
                        std::memcpy(&data, r + 0x20, 4);
                        std::memcpy(&size, r + 0x24, 4);
                        std::memcpy(&p0, r + 0x28, 4);
                        std::memcpy(&p1, r + 0x2c, 4);
                        std::memcpy(&p2, r + 0x30, 4);
                        same = std::string(reinterpret_cast<const char*>(r + 4)) == m->Name() && size == m->data.size() &&
                               std::memcmp(data, m->data.data(), size) == 0 && int32_t(p0) == m->param0 &&
                               int32_t(p1) == m->param1 && int32_t(p2) == m->param2;
                    }
                    if (!same) fail(what + ": loadSample '" + n + "' boxes " + N(g_sndBoxes) + " vs " + N(myBoxes) + " sizes " + (r ? N(*reinterpret_cast<uint32_t*>(r + 0x24)) : std::string("-")) + " vs " + (m ? N(int64_t(m->data.size())) : std::string("-")));
                    if (r) ref::CallThis<void>(*reinterpret_cast<uint32_t*>(*reinterpret_cast<uint32_t*>(r)), static_cast<void*>(r), 1);
                    if (m) cache.Release(m);
                }
            }
            // deleteSoundHeaders: every handle INVALID_HANDLE_VALUE, every directory null (ours: SoundSet's
            // destructor closes its archives).
            ref::CallCdecl<void>(kDeleteSoundHeaders);
            for (int s = 0; s < 3; ++s)
                if (At<uint32_t>(kSndFile[s]) != 0xffffffff || At<uint32_t>(kSndHeader[s]) != 0)
                    fail(what + ": deleteSoundHeaders slot " + N(s));
        }
    std::printf("    Diff_SoundArchiveFiles: %d loads, %d lookups, %d samples, %d message boxes\n",
                loads, lookups, samples, boxes);
    CHECK_EQ(bad, 0);
    for (const char* f : {"\\data\\heroes3.snd", "\\data\\h3ab_ahd.snd", "\\disc.snd", "\\loose\\Loose.wav",
                          "\\noab\\data\\heroes3.snd"})
        DeleteFileA((g_sndDir + f).c_str());
    RemoveDirectoryA((g_sndDir + "\\noab\\data").c_str());
    RemoveDirectoryA((g_sndDir + "\\noab").c_str());
    RemoveDirectoryA((g_sndDir + "\\data").c_str());
    RemoveDirectoryA((g_sndDir + "\\loose").c_str());
    RemoveDirectoryA(g_sndDir.c_str());
}

// ---- Diff_PollSound
// pollSound GOG 0x4ed490 against h3::av::PollSound: the re-entry latch, both timers (the clock near its wrap
// included), the battle's faster colour cycle (g_combatActive 1 and 3), the colour cycling switch and each tileset
// present or not. The image's callees are trapped: mouseManager::checkUpdate, GameTime::get, CSprite::ColorCycle,
// pollRemote and CTurnDuration::checkForWarning; the call logs and the globals must agree.
#include "difftest/ui_stand.h"
#include "h3/av/poll_sound.h"

namespace {

constexpr uint32_t kPollSound = 0x4ed490, kCheckUpdate = 0x50d680, kGameTimeGet = 0x4f82e0, kColorCycle = 0x47bcd0,
                   kPollRemote = 0x5546b0, kCheckForWarning = 0x557af0;
constexpr uint32_t kInPollSound = 0x699578, kTimer7 = 0x6989b4, kTimer5 = 0x6989ac, kCombatActive = 0x698a18,
                   kColorCycling = 0x67f574, kAdvManagerPtr = 0x699268, kTurnDuration = 0x69d630;
// The tilesets' offsets in the adventure manager, in CycleSprite's order.
constexpr uint32_t kSpriteOffset[5] = {0x80, 0x7c, 0x8c, 0x94, 0x98};

struct PollSide {
    std::vector<std::string> log;
    uint32_t clock = 0;
    uint32_t step = 0;  // every clock read advances by this
};
PollSide* g_poll = nullptr;
alignas(4) uint8_t g_pollAdv[0x100];
alignas(4) uint8_t g_pollSprites[5][16];

int SpriteIndex(const void* sprite) {
    for (int i = 0; i < 5; ++i)
        if (sprite == g_pollSprites[i]) return i;
    return -1;
}
void __fastcall ImgCheckUpdate(void*, void*) { g_poll->log.push_back("check_update"); }
uint32_t __cdecl ImgGameTime() {
    const uint32_t t = g_poll->clock;
    g_poll->clock += g_poll->step;
    g_poll->log.push_back("time " + N(t));
    return t;
}
void __fastcall ImgColorCycle(void* sprite, void*, int32_t first, int32_t last, int32_t count) {
    g_poll->log.push_back("color_cycle " + N(SpriteIndex(sprite)) + " " + N(first) + " " + N(last) + " " + N(count));
}
void __cdecl ImgPollRemote() { g_poll->log.push_back("poll_remote"); }
void __fastcall ImgCheckForWarning(void* td, void*) {
    g_poll->log.push_back(std::string("check_warning") + (td == reinterpret_cast<void*>(uintptr_t(kTurnDuration)) ? "" : " elsewhere"));
}

class OurPollHost : public h3::av::PollSoundHost {
public:
    int32_t combat = 0;
    bool cycling = true;
    bool has[5] = {};
    void CheckMouseUpdate() override { g_poll->log.push_back("check_update"); }
    uint32_t Time() override {
        const uint32_t t = g_poll->clock;
        g_poll->clock += g_poll->step;
        g_poll->log.push_back("time " + N(t));
        return t;
    }
    int32_t CombatActive() override { return combat; }
    bool ColorCyclingEnabled() override { return cycling; }
    bool HasSprite(h3::av::CycleSprite s) override { return has[int(s)]; }
    void ColorCycle(h3::av::CycleSprite s, int32_t first, int32_t last) override {
        g_poll->log.push_back("color_cycle " + N(int(s)) + " " + N(first) + " " + N(last) + " -1");
    }
    void PollRemote() override { g_poll->log.push_back("poll_remote"); }
    void CheckTurnWarning() override { g_poll->log.push_back("check_warning"); }
};

}  // namespace

TEST(Diff_PollSound) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    std::vector<std::unique_ptr<uistand::BytePatch>> patches;
    auto jump = [&](uint32_t at, const void* fn) { patches.push_back(std::make_unique<uistand::BytePatch>(at, uistand::Jump(at, fn))); };
    jump(kCheckUpdate, reinterpret_cast<const void*>(&ImgCheckUpdate));
    jump(kGameTimeGet, reinterpret_cast<const void*>(&ImgGameTime));
    jump(kColorCycle, reinterpret_cast<const void*>(&ImgColorCycle));
    jump(kPollRemote, reinterpret_cast<const void*>(&ImgPollRemote));
    jump(kCheckForWarning, reinterpret_cast<const void*>(&ImgCheckForWarning));
    Saved saved[] = {{kInPollSound, 4}, {kTimer7, 4}, {kTimer5, 4}, {kCombatActive, 4}, {kColorCycling, 1},
                     {kAdvManagerPtr, 4}};
    (void)saved;
    At<uint32_t>(kAdvManagerPtr) = uint32_t(uintptr_t(g_pollAdv));
    std::mt19937 rng(41105);
    auto r = [&](int n) { return int(rng() % uint32_t(n)); };
    int bad = 0, polls = 0, cycles = 0, remotes = 0, latched = 0;
    for (int run = 0; run < 300 && bad < 10; ++run) {
        h3::av::PollSoundState ours;
        OurPollHost host;
        PollSide image, mine;
        // The clock: anywhere, or just before its wrap; the deadlines around it.
        const uint32_t start = r(4) ? uint32_t(r(100000)) : 0xffffffffu - uint32_t(r(400));
        image.clock = mine.clock = start;
        ours.colorCycleTimer = start + uint32_t(r(500)) - 250;
        ours.remoteTimer = start + uint32_t(r(200)) - 100;
        for (int step = 0; step < 12 && bad < 10; ++step) {
            image.step = mine.step = uint32_t(r(4) ? r(40) : r(300));
            ours.inPollSound = r(10) == 0;
            host.combat = r(3) ? 0 : r(5);
            host.cycling = r(5) != 0;
            for (int i = 0; i < 5; ++i) {
                host.has[i] = r(3) != 0;
                *reinterpret_cast<uint32_t*>(g_pollAdv + kSpriteOffset[i]) = host.has[i] ? uint32_t(uintptr_t(g_pollSprites[i])) : 0;
            }
            At<int32_t>(kInPollSound) = ours.inPollSound;
            At<uint32_t>(kTimer7) = ours.colorCycleTimer;
            At<uint32_t>(kTimer5) = ours.remoteTimer;
            At<int32_t>(kCombatActive) = host.combat;
            At<uint8_t>(kColorCycling) = host.cycling ? 1 : 0;
            latched += ours.inPollSound;
            g_poll = &image;
            ref::CallCdecl<void>(kPollSound);
            g_poll = &mine;
            h3::av::PollSound(ours, host);
            g_poll = nullptr;
            ++polls;
            for (const std::string& l : mine.log) {
                cycles += l.rfind("color_cycle", 0) == 0;
                remotes += l == "poll_remote";
            }
            if (image.log != mine.log) {
                size_t i = 0;
                while (i < image.log.size() && i < mine.log.size() && image.log[i] == mine.log[i]) ++i;
                if (bad++ < 10)
                    test::Fail(__FILE__, __LINE__, "run " + N(run) + " step " + N(step) + ": log differs at " + N(int64_t(i)) + ": image '" +
                                                       (i < image.log.size() ? image.log[i] : "<end>") + "', port '" +
                                                       (i < mine.log.size() ? mine.log[i] : "<end>") + "'");
            } else if (At<int32_t>(kInPollSound) != ours.inPollSound || At<uint32_t>(kTimer7) != ours.colorCycleTimer ||
                       At<uint32_t>(kTimer5) != ours.remoteTimer) {
                if (bad++ < 10) test::Fail(__FILE__, __LINE__, "run " + N(run) + " step " + N(step) + ": globals");
            }
            image.log.clear();
            mine.log.clear();
        }
    }
    std::printf("    Diff_PollSound: %d polls (%d latched), %d colour cycles, %d network polls\n", polls, latched, cycles, remotes);
    CHECK_EQ(bad, 0);
}
