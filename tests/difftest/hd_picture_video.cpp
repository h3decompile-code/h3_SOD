// HdPicture_Video: the videos as HD Mod puts them on its surface, against ours (hd_picture.h). The image's own video
// player runs with HD's patches (videoOpen's place, the 32-bit surface of HD.True32: the pixel size in openBink,
// playBink and videoRealignBuffers, Smacker's 565 frames widened, videoDrawRects' place) over the stand copy's
// SMACKW32.DLL and BINKW32.DLL; ours is VideoPlayer over the x64 game's own decoders (app/av_own.h). After every step
// the whole surface and what the screen updates have shown of it are compared. The update rectangles themselves are
// not: the DLLs hand out their own lists of changed blocks.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "app/av_own.h"
#include "difftest/hd_picture.h"
#include "difftest/hd_stand.h"
#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/av/video.h"
#include "h3/res/vid.h"
#include "test.h"

namespace {
namespace g {  // GOG addresses
constexpr uistand::GogAddr kPlay = 0x5972d0, kOpen = 0x597570, kClose = 0x5975f0, kNextFrame = 0x5976e0, kDrawCurrent = 0x597740,
                           kDrawRects = 0x5979d0, kRealign = 0x5971f0, kSetPixelFormat = 0x598a40, kLoadHeaders = 0x598210,
                           kServiceSounds = 0x59a7d0;
constexpr uistand::GogAddr kSoundManager = 0x6993c4, kNoSound = 0x699290, kDdsBack = 0x6aacc0, kGameState = 0x69923c;
}  // namespace g

constexpr int kNever = 0;  // SmackWait, BinkWait: the next frame is due

// Frames are due at every poll on both sides.
class Videos : public app::OwnVideoApi {
public:
    using OwnVideoApi::OwnVideoApi;
    uint32_t SmackWait(h3::av::VideoHandle) override { return kNever; }
    int32_t BinkWait(h3::av::VideoHandle) override { return kNever; }
};
uint32_t __stdcall Due(uint32_t) { return kNever; }

// BinkOpen starts a thread that first writes its state (2) into the video. BinkClose waits only for a thread that has
// done so: closed at once on a busy machine, the video is freed first and the thread works in free memory (BINKW32
// 0x100054df, 0x10005507). The game never closes one so fast: here BinkOpen returns when the thread runs.
using BinkOpenProc = uint32_t(__stdcall*)(uint32_t file, uint32_t flags);
BinkOpenProc g_binkOpen = nullptr;
uint32_t __stdcall BinkOpenRunning(uint32_t file, uint32_t flags) {
    constexpr uint32_t kThreadState = 0x210, kStarting = 1, kPatienceMs = 60000;
    const uint32_t bink = g_binkOpen(file, flags);
    const uint32_t start = GetTickCount();
    while (bink && *reinterpret_cast<const volatile uint32_t*>(uintptr_t(bink + kThreadState)) == kStarting &&
           GetTickCount() - start < kPatienceMs)
        Sleep(1);
    return bink;
}

struct Host : h3::av::VideoHost {
    h3::ui::WindowManager* wm = nullptr;
    h3::av::VideoPlayer* player = nullptr;
    bool polling = false;  // pollSound inside a pollSound returns at once (its flag, ENG 0x6995c8)
    bool pump = false;  // pollSound moves the video on (the blocking player)
    void ServiceSounds() override {}
    void UpdateScreen(int32_t x, int32_t y, int32_t w, int32_t h) override {
        PollSound();  // (updateScreen polls before and after)
        wm->UpdateScreen(x, y, w, h);
        PollSound();
    }
    void FadeScreen(int32_t inOut, int32_t speed, uint8_t expect) override { wm->FadeScreen(inOut, speed, expect != 0); }
    void HidePointer() override {}
    void ShowPointer(bool) override {}
    void FlushInput() override {}
    h3::av::VideoEvent GetEvent() override {
        PollSound();  // inputManager::getEvent polls too
        return {};
    }
    void PollSound() override {
        if (!pump || polling) return;
        polling = true;
        player->NextFrame();
        polling = false;
    }
    void ProcessWindowsMessage() override {}
    bool BlitBackToPrimary(uint32_t, uint32_t) override { return true; }
    void CloseVideoArchives() override {}
};
void __cdecl PollImage() {
    static bool polling = false;
    if (polling) return;
    polling = true;
    ref::CallCdecl<void>(g::kNextFrame);
    polling = false;
}

// HD's back surface: Bink asks its pixel format (IDirectDrawSurface::GetPixelFormat).
struct BackSurface {
    void** vtable;
    void* methods[40] = {};
    static HRESULT __stdcall PixelFormat(void*, uint32_t* format) {
        constexpr uint32_t kRgb = 0x40;
        const bool deep = uistand::g_surface.deep;
        format[1] = kRgb, format[2] = 0, format[3] = deep ? 32 : 16;
        format[4] = deep ? 0xff0000 : 0xf800, format[5] = deep ? 0xff00 : 0x7e0, format[6] = deep ? 0xff : 0x1f;
        return 0;
    }
    BackSurface() : vtable(methods) { methods[0x54 / 4] = reinterpret_cast<void*>(&PixelFormat); }
};

// The stand copy's DLLs behind the image's imports; "" or what is missing.
std::string BindLibraries() {
    static const struct { const char *file, *name; const char* functions[14]; } kLibraries[] = {
        {"SMACKW32.DLL", "smackw32.dll", {"_SmackDoFrame@4", "_SmackToBuffer@28", "_SmackGoto@8", "_SmackUseMMX@4", "_SmackOpen@12",
                          "_SmackVolumePan@16", "_SmackToBufferRect@8", "_SmackNextFrame@4", "_SmackClose@4"}},
        {"BINKW32.DLL", "binkw32.dll", {"_BinkPause@8", "_BinkOpen@8", "_BinkClose@4", "_BinkDDSurfaceType@4", "_BinkCopyToBuffer@28",
                         "_BinkDoFrame@4", "_BinkGoto@12", "_BinkNextFrame@4", "_BinkGetSummary@8", "_BinkGetRects@8"}}};
    for (const auto& lib : kLibraries) {
        const HMODULE dll = LoadLibraryExA((hd::HdDir() + "\\" + lib.file).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!dll) return std::string(lib.file) + " of the stand copy not loaded";
        for (const char* f : lib.functions) {
            if (!f) break;
            const FARPROC p = GetProcAddress(dll, f);
            if (!p || !ref::BindTrap(lib.name, f, reinterpret_cast<const void*>(p))) return std::string(f) + " not bound";
        }
    }
    if (!ref::BindTrap("smackw32.dll", "_SmackWait@4", reinterpret_cast<const void*>(&Due)) ||
        !ref::BindTrap("binkw32.dll", "_BinkWait@4", reinterpret_cast<const void*>(&Due)))
        return "the waits not bound";
    g_binkOpen = reinterpret_cast<BinkOpenProc>(GetProcAddress(GetModuleHandleA("BINKW32.DLL"), "_BinkOpen@8"));
    if (!ref::BindTrap("binkw32.dll", "_BinkOpen@8", reinterpret_cast<const void*>(&BinkOpenRunning))) return "BinkOpen not bound";
    return "";
}

// What the updates have shown, of each side; every update's picture too while `each`.
struct Shown {
    std::vector<uint16_t> now[2];
    std::vector<std::vector<uint16_t>> updates[2];
    bool each = false;
    void Clear() {
        for (int k : {0, 1}) updates[k].clear(), surface[k].clear();
    }
    std::vector<std::vector<uint16_t>> surface[2];  // `each`: the surface at the update
};
Shown* g_shown = nullptr;
void OnBlit(bool image, int l, int t, int r, int b) {
    if (!g_shown) return;
    uistand::Stand& st = *uistand::Current();
    const uistand::Surface& s = uistand::g_surface;
    const std::vector<uint16_t>& from = image ? st.refScreen : st.myScreen;
    std::vector<uint16_t>& to = g_shown->now[image ? 0 : 1];
    l = std::max(l, 0), t = std::max(t, 0), r = std::min(r, s.w), b = std::min(b, s.h);
    const size_t words = s.deep ? 2 : 1;
    if (l < r)
        for (int y = t; y < b; ++y) {
            const size_t at = (size_t(y) * size_t(s.w) + size_t(l)) * words;
            std::copy_n(from.begin() + ptrdiff_t(at), size_t(r - l) * words, to.begin() + ptrdiff_t(at));
        }
    if (g_shown->each) {
        g_shown->updates[image ? 0 : 1].push_back(to);
        g_shown->surface[image ? 0 : 1].push_back(from);
    }
}

// Bink's inverse DCT is a floating-point one in the DLL and the format's integer one in ours (Media_BinkVsDll): a pixel
// of a detailed block may be rounded the other way.
struct Rounding {
    int pixels = 0, worst = 0;
};
constexpr int kRoundingLevels = 6, kRoundingShare = 30;  // a plane's step of 2 times 2.02 and 1.16; 1 / 30 of the picture

struct Report {
    int bad = 0, pictures = 0, roundedPictures = 0, worst = 0;
    void Compare(const std::string& where, const std::vector<uint16_t>& hd, const std::vector<uint16_t>& ours, bool bink, int area) {
        ++pictures;
        const uistand::Differing d = uistand::DifferentPixels(hd, ours);
        if (!d.count) return;
        Rounding r;
        const uistand::Surface& s = uistand::g_surface;
        uint32_t a0 = 0, b0 = 0;
        for (int y = d.t; y <= d.b; ++y)
            for (int x = d.l; x <= d.r; ++x) {
                const size_t at = size_t(y) * size_t(s.w) + size_t(x);
                const auto pixel = [&](const std::vector<uint16_t>& v) {
                    return s.deep ? uint32_t(v[2 * at]) | uint32_t(v[2 * at + 1] & 0xff) << 16 : uint32_t(v[at]);
                };
                const uint32_t a = pixel(hd), b = pixel(ours);
                if (a == b) continue;
                if (!r.pixels++) a0 = a, b0 = b;
                const auto channel = [&](int low, int bits) {
                    const int mask = (1 << bits) - 1;
                    r.worst = std::max(r.worst, std::abs(int(a >> low & uint32_t(mask)) - int(b >> low & uint32_t(mask))));
                };
                if (s.deep) channel(0, 8), channel(8, 8), channel(16, 8);
                else channel(0, 5), channel(5, 6), channel(11, 5);
            }
        if (bink && r.worst <= (s.deep ? kRoundingLevels : 2) && r.pixels * kRoundingShare < area) {
            ++roundedPictures, worst = std::max(worst, r.worst);
            return;
        }
        if (bad++ < 12) {
            char t[200];
            std::snprintf(t, sizeof t, ": %d pixels in (%d, %d)-(%d, %d), by %d at most, the first HD %06x, ours %06x", r.pixels, d.l, d.t,
                          d.r, d.b, r.worst, a0, b0);
            test::Fail(__FILE__, __LINE__, where + t);
        }
    }
};

void Run(hdpicture::Mods mods) {
    using h3::av::kVideoDescriptorTable;
    hdpicture::Stage stage("Video", mods);
    if (!stage.Problem().empty()) SKIP(stage.Problem());
    const std::string game = test::OriginalDir();
    h3::res::VideoSet archives;
    if (!archives.Open(game, 3)) SKIP("no video archives");
    if (const std::string missing = BindLibraries(); !missing.empty()) {
        test::Fail(__FILE__, __LINE__, missing);
        return;
    }
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("no game data");
    char was[MAX_PATH];
    GetCurrentDirectoryA(MAX_PATH, was);
    SetCurrentDirectoryA(game.c_str());
    CHECK_EQ(int(ref::CallFast<uint8_t>(g::kLoadHeaders)), 1);
    SetCurrentDirectoryA(was);

    static uint32_t soundManager[0x100] = {};
    static int gameState = 3;
    static BackSurface back;
    st.SetGlobal(g::kSoundManager, uint32_t(uintptr_t(soundManager)));
    st.SetGlobal(g::kNoSound, 1);
    st.SetGlobal(g::kGameState, uint32_t(uintptr_t(&gameState)));
    st.SetGlobal(g::kDdsBack, uint32_t(uintptr_t(&back)));
    st.Patch(g::kServiceSounds, {0xC3});
    st.Patch(uistand::g::kPollSound, {0xC3});
    st.Patch(g::kDrawCurrent, {0xA1});  // (the UI stand has it return at once)
    ref::CallFast<void>(g::kSetPixelFormat, 0xf800, 0x7e0, 0x1f);

    app::OwnAvLibraries libraries;
    Videos api(libraries, archives, game, 3);
    api.deep = uistand::g_surface.deep;
    h3::av::VideoState state;
    h3::av::VideoGame my;
    Host host;
    h3::av::VideoPlayer player(state, my, api, host);
    host.wm = st.wm.get(), host.player = &player;
    int32_t playSounds = 0;
    my.noSound = 1, my.playSounds = &playSounds, my.hdScreens = true, my.videoGameState = 3;
    my.pixelBytes = uistand::g_surface.deep ? 4 : 2;
    player.SetPixelFormat(0xf800, 0x7e0, 0x1f);
    const auto canvas = [&] {
        my.screenData = reinterpret_cast<h3::av::ScreenAddress>(st.wm->screen->Bytes(0, 0));
        my.screenPitch = st.wm->screen->Pitch(), my.screenHeight = st.wm->screen->Height();
    };

    Shown shown;
    g_shown = &shown;
    const auto onBlit = uistand::g_onBlit;
    uistand::g_onBlit = &OnBlit;
    std::mt19937 rng(6601);
    Report report;
    const auto start = [&] {
        st.Reset(uint32_t(rng()));
        shown.now[0] = st.refScreen, shown.now[1] = st.myScreen;
        uistand::g_clock = 1000;
    };
    int videos = 0, bink = 0, frames = 0, absent = 0, lateBlocks = 0;
    for (int id = 0; id < h3::av::kVideoDescriptors && report.bad < 12; ++id) {
        if (id == h3::av::kVideoOverlayBlit) continue;  // (DirectDraw's Blt of the whole back surface)
        const bool isBink = id < h3::av::kVideoFirstTabled;
        h3::res::VidHit hit;
        const h3::av::VideoDescriptor& d = kVideoDescriptorTable[size_t(id)];
        const char* ext = isBink ? ".bik" : ".smk";
        if (!archives.Find(3, d.stem, ext, hit) || (d.audioStem && !archives.Find(3, d.audioStem, ext, hit))) {
            ++absent;
            continue;
        }
        const h3::av::VideoHandle probe = isBink ? api.GetBinkFilePtr(d.stem, 0) : api.OpenSmackerTrack(d.stem, 0, 0);
        const int w = int(isBink ? api.Bink(probe).width : api.Smack(probe).width);
        const int h = int(isBink ? api.Bink(probe).height : api.Smack(probe).height);
        isBink ? api.BinkClose(probe) : api.SmackClose(probe);
        start();
        canvas();
        const int x = int(rng() % uint32_t(std::max(1, 800 - w + 1))), y = int(rng() % uint32_t(std::max(1, 600 - h + 1)));
        const int loop = int(rng() % 2), draws = int(rng() % 2);
        const std::string name = std::string(d.stem) + ext + " (" + std::to_string(id) + ") " + std::to_string(w) + "x" + std::to_string(h) +
                                 " at " + std::to_string(x) + ", " + std::to_string(y);
        const auto compare = [&](const std::string& step) {
            report.Compare(name + " " + step + ", the surface", st.refScreen, st.myScreen, isBink, w * h);
            std::vector<uint16_t>& hd = shown.now[0];
            if (isBink && hd != st.refScreen && shown.now[1] == st.myScreen) {
                // BINKW32's list of changed blocks can miss some: HD shows them with a later frame, ours always at once.
                hd = st.refScreen;
                ++lateBlocks;
            }
            report.Compare(name + " " + step + ", shown", hd, shown.now[1], isBink, w * h);
        };
        ref::CallFast<void>(g::kOpen, id, x, y, -1, -1, loop, draws, 1);
        player.Open(id, x, y, -1, -1, loop, draws != 0, true);
        compare("opened");
        ref::CallCdecl<void>(g::kDrawCurrent);
        player.DrawCurrentFrame();
        compare("drawn");
        constexpr int kFrames = 14, kRealignAt = 5;
        for (int f = 0; f < kFrames && player.Playing() && report.bad < 12; ++f, ++frames) {
            if (f == kRealignAt) {  // as after a change of the screen's mode: the surface anew
                ref::CallCdecl<void>(g::kRealign);
                player.RealignBuffers();
            }
            ref::CallCdecl<void>(g::kNextFrame);
            player.NextFrame();
            if (!draws && player.NeedsUpdate()) {
                ref::CallCdecl<void>(g::kDrawRects);
                player.DrawRects();
            }
            compare("frame " + std::to_string(f));
        }
        ref::CallCdecl<void>(g::kClose);
        player.Close();
        ++videos, bink += isBink;
    }

    // The blocking player: its place is the surface's (its callers in HD add the centre), the frames come from the poll.
    int played = 0;
    st.Patch(uistand::g::kPollSound, uistand::Jump(uistand::g::kPollSound, reinterpret_cast<const void*>(&PollImage)));
    for (const char* stem : {"PgTrnLft", "PgTrnRgh", "Tavern", "rtstart"}) {
        int id = 0;
        while (std::strcmp(kVideoDescriptorTable[size_t(id)].stem, stem) != 0) ++id;
        const bool isBink = id < h3::av::kVideoFirstTabled;
        start();
        h3::ui::WindowManager::CanvasScope whole(st.wm.get(), true);
        canvas();
        const int x = int(rng() % 60), y = int(rng() % 40), w = 592 + int(rng() % 100), h = 544 + int(rng() % 16);  // (the largest of them is 592 x 544)
        shown.each = true, shown.Clear();
        const int theirs = ref::CallFast<uint8_t>(g::kPlay, id, x, y, w, h);
        host.pump = true;
        const int ours = player.Play(id, x, y, w, h);
        host.pump = false, shown.each = false;
        const std::string name = std::string("played ") + stem;
        CHECK_EQ(theirs, ours);
        CHECK_EQ(int(shown.updates[0].size()), int(shown.updates[1].size()));
        for (size_t i = 0; i < std::min(shown.updates[0].size(), shown.updates[1].size()); ++i)
        {
            const bool later = shown.updates[0][i] != shown.surface[0][i] && shown.updates[1][i] == shown.surface[1][i];
            lateBlocks += later;
            report.Compare(name + ", update " + std::to_string(i), (later ? shown.surface : shown.updates)[0][i], shown.updates[1][i],
                           isBink, 400 * 300);
        }
        report.Compare(name + ", the surface", st.refScreen, st.myScreen, isBink, 400 * 300);
        played += int(shown.updates[0].size()) > 1;
        shown.Clear();
    }
    uistand::g_onBlit = onBlit;
    g_shown = nullptr;
    std::printf("  %s: %d videos (%d Bink; %d not in the archives), %d frames, %d played whole; %d pictures compared, %d with Bink's "
                "rounding (by %d at most), %d with blocks HD shows later, %d differ\n",
                hdpicture::StandName().c_str(), videos, bink, absent, frames, played, report.pictures, report.roundedPictures, report.worst,
                lateBlocks, report.bad);
    CHECK(videos > 20);
    CHECK(bink > 5);
    CHECK_EQ(played, 4);
}
}  // namespace

TEST(HdPicture_Video_Hd) { Run(hdpicture::Mods::kHd); }
