// Diff test of the video player (h3/av/video.h) against the image's smackmgr.cpp / binkmanager.cpp (GOG only): random
// runs of videoOpen / openSmackerVideo / openBink over every descriptor (both libraries, the "Bink video" option and
// the game states of id 0x21), the frame pumps (videoNextFrame, nextSmackerFrame, nextBinkFrame: waits, the last
// frame, looping, the second track, fades), the draws (videoDrawCurrentFrame, videoDrawRects' merged rects,
// drawSmackerFrame, drawCurrentBinkFrame), pause / resume / restart / goto, the queries, realign, setPixelFormat, the
// closes and the shut-down, and the blocking players videoPlay / playBink with scripted input (aborts, F4, the first
// run). The image's smackw32 / binkw32 imports are replaced by recorders over fake Smack / BINK records (each side has
// its own, built from the same seed), and openSmackerTrack, getBinkFilePtr, serviceSounds, the window manager's
// updateScreen / fadeScreen, the mouse, the input and the sound poll are trapped. The call logs (handles as indices),
// the playback records and every player global must agree. Bink's id-0x1d whole-surface blit runs over fake DirectDraw
// surfaces (ClientToScreen / OffsetRect trapped; Unlock fails at random); videoShutDown's CloseHandle of the three
// archive files is recorded. Runs 200..399 are the focused profile: the two-track descriptors (the second track, the
// fades between the tracks), id 0x1d, frequent open failures and pauses. Not covered: more than eight Bink rects.
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/av/video.h"
#include "test.h"

using namespace h3::av;

namespace {

constexpr uistand::GogAddr kSoundOnOff = 0x5971b0, kRealign = 0x5971f0, kPlay = 0x5972d0, kOpen = 0x597570,
                   kClose = 0x5975f0, kNextFrame = 0x5976e0, kDrawCurrent = 0x597740, kPause = 0x5977a0,
                   kResume = 0x597850, kRestart = 0x597900, kNeedsUpdate = 0x597930, kPlaying = 0x597990,
                   kDrawRects = 0x5979d0, kShutDown = 0x597c70, kSetPixelFormat = 0x598a40, kOpenSmacker = 0x598af0,
                   kDrawSmacker = 0x598e80, kNextSmacker = 0x598eb0, kCloseSmacker = 0x599050,
                   kGotoSmacker = 0x5990a0, kOpenBink = 0x44d830, kDrawBink = 0x44d9e0, kRestartBink = 0x44da50,
                   kNextBink = 0x44daa0, kCloseBink = 0x44dcc0, kPlayBink = 0x44dd20;
constexpr uistand::GogAddr kOpenSmackerTrack = 0x598790, kGetBinkFilePtr = 0x44d5a0, kServiceSounds = 0x59a7d0,
                   kUpdateScreen = 0x602bd0, kFadeScreen = 0x602c50, kHidePointer = 0x50d540,
                   kShowPointer = 0x50d5b0, kFlush = 0x4ec570, kGetEvent = 0x4ec590, kPollSound = 0x4ed490,
                   kProcessMessage = 0x4f7fb0;
constexpr uistand::GogAddr kSoundManager = 0x6993c4, kNoSound = 0x699290, kSoundVolume = 0x698764, kBinkVideo = 0x6987a8,
                   kGameStatePtr = 0x69923c, kFirstTime = 0x699524, kDdsBack = 0x6aacc0, kWindowManager = 0x699280,
                   kMouseManager = 0x699260, kInputManager = 0x6994e0, kVideoFiles = 0x69fe48;
constexpr uistand::GogAddr kSmackRec = 0x69fdf8, kSmackUpdate = 0x69fdf4, kSmackNeeds = 0x69fdf5, kSmackNum = 0x69fdec,
                   kSmackSound = 0x69fe58, kPlayingSmacker = 0x69fe5c, kInsideNext = 0x69fe54,
                   kPauseCount = 0x69fe44, kRedShift = 0x69fddc, kRedBits = 0x69fdd8, kGreenShift = 0x69fe40,
                   kGreenBits = 0x69fe30, kBlueShift = 0x69fde8, kBlueBits = 0x69fe38;
constexpr uistand::GogAddr kHwnd = 0x699600;
constexpr uistand::GogAddr kBinkRec = 0x694cb0, kSurfaceType = 0x694ca0, kBinkUpdate = 0x694ca8, kBinkNeeds = 0x694ce0,
                   kBinkActive = 0x694d5c, kBinkSound = 0x694d58;

template <class T>
T& GlobalAt(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}
std::string N(int64_t v) { return std::to_string(v); }

// ---- One side's fake libraries: Smack / BINK records in its own blocks.
struct Side {
    std::mt19937 rng;
    std::vector<std::unique_ptr<uint8_t[]>> blocks;
    std::vector<std::string> log;
    std::map<uint32_t, int> rectsLeft;  // SmackToBufferRect: rects still to hand out per handle
    int32_t Draw(int n) { return int32_t(rng() % uint32_t(n)); }
    // CV-F02: a Smacker rect field, now and then near 2^31 (a crafted .smk: the merge compares signed, sums wrap).
    int crafted = 0;
    uint32_t RectField(int n) {
        if (Draw(12) != 0) return uint32_t(Draw(n));
        ++crafted;
        return 0x7ffffc00u + uint32_t(Draw(0x800));
    }
    int Index(uint32_t h) const {
        if (!h) return -1;
        for (size_t i = 0; i < blocks.size(); ++i)
            if (uint32_t(uintptr_t(blocks[i].get())) == h) return int(i);
        return -2;
    }
    std::string H(uint32_t h) const { return N(Index(h)); }
    uint32_t& U(uint32_t h, uint32_t off) { return *reinterpret_cast<uint32_t*>(uintptr_t(h + off)); }
    uint32_t NewBlock() {
        blocks.push_back(std::make_unique<uint8_t[]>(0x400));
        std::memset(blocks.back().get(), 0, 0x400);
        return uint32_t(uintptr_t(blocks.back().get()));
    }
};
Side* g = nullptr;
int g_failOdds = 7;  // the fake libraries fail one open in g_failOdds
void Log(const std::string& s) { g->log.push_back(s); }

namespace fk {
uint32_t OpenSmack(const char* stem, uint32_t flags, uint32_t extra) {
    const bool ok = g->Draw(g_failOdds) != 0;
    Log(std::string("open_smacker ") + stem + " " + N(flags) + " " + N(extra) + " -> " + N(ok));
    if (!ok) return 0;
    const uint32_t h = g->NewBlock();
    g->U(h, 4) = 100 + uint32_t(g->Draw(700));
    g->U(h, 8) = 50 + uint32_t(g->Draw(550));
    g->U(h, 0xc) = 1 + uint32_t(g->Draw(6));
    g->U(h, 0x374) = 0;
    return h;
}
uint32_t OpenBink(const char* stem, uint32_t options) {
    const bool ok = g->Draw(g_failOdds) != 0;
    Log(std::string("open_bink ") + stem + " " + N(options) + " -> " + N(ok));
    if (!ok) return 0;
    const uint32_t h = g->NewBlock();
    g->U(h, 0) = 100 + uint32_t(g->Draw(700));
    g->U(h, 4) = 50 + uint32_t(g->Draw(550));
    g->U(h, 8) = 1 + uint32_t(g->Draw(6));
    g->U(h, 0xc) = 1;
    return h;
}
void UseMmx(uint32_t f) { Log("smack_use_mmx " + N(f)); }
void VolumePan(uint32_t h, uint32_t t, uint32_t v, uint32_t p) { Log("smack_volume_pan " + g->H(h) + " " + N(t) + " " + N(v) + " " + N(p)); }
void ToBuffer(uint32_t h, uint32_t x, uint32_t y, uint32_t pitch, uint32_t height, uint32_t buf, uint32_t flags) {
    Log("smack_to_buffer " + g->H(h) + " " + N(x) + " " + N(y) + " " + N(pitch) + " " + N(height) + " " + N(buf) + " " + N(flags));
}
uint32_t ToBufferRect(uint32_t h, uint32_t flags) {
    auto it = g->rectsLeft.find(h);
    if (it == g->rectsLeft.end()) it = g->rectsLeft.emplace(h, g->Draw(4)).first;
    uint32_t r = 0;
    if (it->second > 0) {
        --it->second;
        g->U(h, 0x380) = g->RectField(800);
        g->U(h, 0x384) = g->RectField(600);
        g->U(h, 0x388) = g->RectField(400);
        g->U(h, 0x38c) = g->RectField(300);
        r = 1;
    } else {
        g->rectsLeft.erase(it);
    }
    Log("smack_to_buffer_rect " + g->H(h) + " " + N(flags) + " -> " + N(r));
    return r;
}
void SmackDoFrame(uint32_t h) { Log("smack_do_frame " + g->H(h) + " " + N(g->U(h, 0x374))); }
void SmackNextFrame(uint32_t h) {
    Log("smack_next_frame " + g->H(h));
    uint32_t& f = g->U(h, 0x374);
    f = f + 1 >= g->U(h, 0xc) ? 0 : f + 1;
}
uint32_t SmackWait(uint32_t h) {
    const uint32_t r = g->Draw(3) == 0;
    Log("smack_wait " + g->H(h) + " -> " + N(r));
    return r;
}
void SmackGoto(uint32_t h, uint32_t f) {
    Log("smack_goto " + g->H(h) + " " + N(f));
    g->U(h, 0x374) = f;
}
void SmackClose(uint32_t h) { Log("smack_close " + g->H(h)); }
int32_t SurfaceType(uint32_t s) {
    Log("bink_dd_surface_type " + N(s));
    return 3;
}
void BinkPause(uint32_t h, int32_t p) { Log("bink_pause " + g->H(h) + " " + N(p)); }
void BinkClose(uint32_t h) { Log("bink_close " + g->H(h)); }
void CopyToBuffer(uint32_t h, uint32_t d, int32_t p, uint32_t ht, uint32_t x, uint32_t y, uint32_t f) {
    Log("bink_copy " + g->H(h) + " " + N(d) + " " + N(p) + " " + N(ht) + " " + N(x) + " " + N(y) + " " + N(f));
}
void BinkDoFrame(uint32_t h) { Log("bink_do_frame " + g->H(h) + " " + N(g->U(h, 0xc))); }
void BinkGoto(uint32_t h, uint32_t f, int32_t fl) {
    Log("bink_goto " + g->H(h) + " " + N(f) + " " + N(fl));
    g->U(h, 0xc) = f;
}
void BinkNextFrame(uint32_t h) {
    Log("bink_next_frame " + g->H(h));
    uint32_t& f = g->U(h, 0xc);
    f = f >= g->U(h, 8) ? 1 : f + 1;
}
void Summary(uint32_t h) { Log("bink_summary " + g->H(h)); }
int32_t BinkWait(uint32_t h) {
    const int32_t r = g->Draw(3) == 0;
    Log("bink_wait " + g->H(h) + " -> " + N(r));
    return r;
}
int32_t GetRects(uint32_t h, uint32_t f) {
    const int32_t n = g->Draw(9);
    g->U(h, 0xb0) = uint32_t(n);
    for (int i = 0; i < 8; ++i) {
        g->U(h, 0x30 + 0x10 * i) = uint32_t(g->Draw(900) - 50);
        g->U(h, 0x34 + 0x10 * i) = uint32_t(g->Draw(700) - 50);
        g->U(h, 0x38 + 0x10 * i) = uint32_t(g->Draw(300));
        g->U(h, 0x3c + 0x10 * i) = uint32_t(g->Draw(300));
    }
    Log("bink_get_rects " + g->H(h) + " " + N(f) + " -> " + N(n));
    return n;
}
void ServiceSounds() { Log("service_sounds"); }
void UpdateScreen(int32_t x, int32_t y, int32_t w, int32_t h) { Log("update_screen " + N(x) + " " + N(y) + " " + N(w) + " " + N(h)); }
void FadeScreen(int32_t a, int32_t b, uint8_t c) { Log("fade_screen " + N(a) + " " + N(b) + " " + N(c)); }
void HidePointer() { Log("hide_pointer"); }
void ShowPointer(bool f) { Log("show_pointer " + N(f)); }
void Flush() { Log("flush"); }
VideoEvent Event() {
    VideoEvent e;
    const int k = g->Draw(24);
    if (k == 0) e.id = 1, e.codeX = 0x3e;
    else if (k == 1) e.id = 1, e.codeX = 0x1c;
    else if (k == 2) e.id = 8;
    else if (k == 3) e.id = 0x20;
    else if (k == 4) e.id = 0x10;
    Log("get_event -> " + N(e.id) + " " + N(e.codeX));
    return e;
}
void ProcessMessage() { Log("process_message"); }
// The id-0x1d blit: the back surface's Unlock (fails one in four), the primary's Blt of the video's size, Lock.
bool BlitUnlock() {
    const bool ok = g->Draw(4) != 0;
    Log("blit_unlock -> " + N(ok));
    return ok;
}
void BlitBlt(uint32_t w, uint32_t h) { Log("blit_blt " + N(w) + " " + N(h)); }
void BlitLock() { Log("blit_lock"); }
// videoShutDown's archive files (the image's g_videoFile3 / 2 / 1; ours: the host's CloseVideoArchives).
uint32_t g_archives[3] = {};  // in the image's closing order: 0x69fe50, 0x69fe4c, 0x69fe48
void CloseArchive(uint32_t h) { Log("close_handle " + N(h)); }
}  // namespace fk

// ---- The image's side.
namespace img {
uint32_t __fastcall OpenSmackerTrack(const char* s, uint32_t f, uint32_t e) { return fk::OpenSmack(s, f, e); }
uint32_t __fastcall GetBinkFilePtr(const char* s, uint32_t o) { return fk::OpenBink(s, o); }
uint32_t __stdcall UseMmx(uint32_t f) { fk::UseMmx(f); return 1; }
void __stdcall VolumePan(uint32_t h, uint32_t t, uint32_t v, uint32_t p) { fk::VolumePan(h, t, v, p); }
void __stdcall ToBuffer(uint32_t h, uint32_t x, uint32_t y, uint32_t p, uint32_t ht, uint32_t b, uint32_t f) { fk::ToBuffer(h, x, y, p, ht, b, f); }
uint32_t __stdcall ToBufferRect(uint32_t h, uint32_t f) { return fk::ToBufferRect(h, f); }
uint32_t __stdcall SmackDoFrame(uint32_t h) { fk::SmackDoFrame(h); return 0; }
void __stdcall SmackNextFrame(uint32_t h) { fk::SmackNextFrame(h); }
uint32_t __stdcall SmackWait(uint32_t h) { return fk::SmackWait(h); }
void __stdcall SmackGoto(uint32_t h, uint32_t f) { fk::SmackGoto(h, f); }
void __stdcall SmackClose(uint32_t h) { fk::SmackClose(h); }
int32_t __stdcall SurfaceType(uint32_t s) { return fk::SurfaceType(s); }
int32_t __stdcall BinkPause(uint32_t h, int32_t p) { fk::BinkPause(h, p); return 0; }
void __stdcall BinkClose(uint32_t h) { fk::BinkClose(h); }
int32_t __stdcall CopyToBuffer(uint32_t h, uint32_t d, int32_t p, uint32_t ht, uint32_t x, uint32_t y, uint32_t f) { fk::CopyToBuffer(h, d, p, ht, x, y, f); return 0; }
int32_t __stdcall BinkDoFrame(uint32_t h) { fk::BinkDoFrame(h); return 0; }
void __stdcall BinkGoto(uint32_t h, uint32_t f, int32_t fl) { fk::BinkGoto(h, f, fl); }
void __stdcall BinkNextFrame(uint32_t h) { fk::BinkNextFrame(h); }
void __stdcall Summary(uint32_t h, void* s) {
    if (s != reinterpret_cast<void*>(uintptr_t(0x694ce8))) Log("bink_summary elsewhere");
    fk::Summary(h);
}
int32_t __stdcall BinkWait(uint32_t h) { return fk::BinkWait(h); }
int32_t __stdcall GetRects(uint32_t h, uint32_t f) { return fk::GetRects(h, f); }
void __fastcall ServiceSounds(void*, void*) { fk::ServiceSounds(); }
void __fastcall UpdateScreen(void*, void*, int32_t x, int32_t y, int32_t w, int32_t h) { fk::UpdateScreen(x, y, w, h); }
void __fastcall FadeScreen(void*, void*, int32_t a, int32_t b, uint32_t c) { fk::FadeScreen(a, b, uint8_t(c)); }
void __fastcall HidePointer(void*, void*) { fk::HidePointer(); }
void __fastcall ShowPointer(void*, void*, uint32_t f) { fk::ShowPointer(uint8_t(f) != 0); }
void __fastcall Flush(void*, void*) { fk::Flush(); }
void* __fastcall GetEvent(void*, void*, int32_t* out) {
    const VideoEvent e = fk::Event();
    std::memset(out, 0, 32);
    out[0] = e.id;
    out[1] = e.codeX;
    return out;
}
void __cdecl PollSound() {
    Log("poll_sound");
    ref::CallCdecl<void>(kNextFrame);
}
void __cdecl ProcessMessage() { fk::ProcessMessage(); }
int32_t __stdcall ClientToScreen(uint32_t, int32_t* pt) {
    pt[0] = 0, pt[1] = 0;
    return 1;
}
int32_t __stdcall OffsetRect(int32_t* r, int32_t dx, int32_t dy) {
    r[0] += dx, r[1] += dy, r[2] += dx, r[3] += dy;
    return 1;
}
int32_t __stdcall CloseHandle(uint32_t h) {
    fk::CloseArchive(h);
    return 1;
}
// Fake IDirectDrawSurface objects: the back surface's Unlock (+0x80) and Lock (+0x64), the primary's Blt (+0x14).
int32_t __stdcall SurfUnlock(void*, void*) { return fk::BlitUnlock() ? 0 : int32_t(0x80004005); }
int32_t __stdcall SurfLock(void*, void*, void*, uint32_t, void*) {
    fk::BlitLock();
    return 0;
}
int32_t __stdcall SurfBlt(void*, int32_t*, void*, int32_t* src, uint32_t, void*) {
    fk::BlitBlt(uint32_t(src[2] - src[0]), uint32_t(src[3] - src[1]));
    return 0;
}
struct FakeSurface {
    void** vtbl;
};
void* g_backVtbl[0x30] = {};
void* g_primaryVtbl[0x30] = {};
FakeSurface g_back = {g_backVtbl}, g_primary = {g_primaryVtbl};
}  // namespace img

// ---- Our side.
VideoPlayer* g_player = nullptr;
class OurApi : public VideoApi {
public:
    VideoHandle OpenSmackerTrack(const char* s, uint32_t f, uint32_t e) override { return fk::OpenSmack(s, f, e); }
    VideoHandle GetBinkFilePtr(const char* s, uint32_t o) override { return fk::OpenBink(s, o); }
    SmackView Smack(VideoHandle h) override {
        SmackView v;
        v.width = g->U(h, 4), v.height = g->U(h, 8), v.frames = g->U(h, 0xc), v.frameNum = g->U(h, 0x374);
        v.lastRectX = g->U(h, 0x380), v.lastRectY = g->U(h, 0x384), v.lastRectW = g->U(h, 0x388), v.lastRectH = g->U(h, 0x38c);
        return v;
    }
    BinkView Bink(VideoHandle h) override {
        BinkView v;
        v.width = g->U(h, 0), v.height = g->U(h, 4), v.frames = g->U(h, 8), v.frameNum = g->U(h, 0xc);
        for (int i = 0; i < 8; ++i)
            v.rects[size_t(i)] = {int32_t(g->U(h, 0x30 + 0x10 * i)), int32_t(g->U(h, 0x34 + 0x10 * i)),
                                  int32_t(g->U(h, 0x38 + 0x10 * i)), int32_t(g->U(h, 0x3c + 0x10 * i))};
        v.numRects = int32_t(g->U(h, 0xb0));
        return v;
    }
    void SmackUseMmx(uint32_t f) override { fk::UseMmx(f); }
    void SmackVolumePan(VideoHandle h, uint32_t t, uint32_t v, uint32_t p) override { fk::VolumePan(h, t, v, p); }
    void SmackToBuffer(VideoHandle h, uint32_t x, uint32_t y, uint32_t p, uint32_t ht, uint32_t b, uint32_t f) override { fk::ToBuffer(h, x, y, p, ht, b, f); }
    uint32_t SmackToBufferRect(VideoHandle h, uint32_t f) override { return fk::ToBufferRect(h, f); }
    void SmackDoFrame(VideoHandle h) override { fk::SmackDoFrame(h); }
    void SmackNextFrame(VideoHandle h) override { fk::SmackNextFrame(h); }
    uint32_t SmackWait(VideoHandle h) override { return fk::SmackWait(h); }
    void SmackGoto(VideoHandle h, uint32_t f) override { fk::SmackGoto(h, f); }
    void SmackClose(VideoHandle h) override { fk::SmackClose(h); }
    int32_t BinkDDSurfaceType(uint32_t s) override { return fk::SurfaceType(s); }
    void BinkPause(VideoHandle h, int32_t p) override { fk::BinkPause(h, p); }
    void BinkClose(VideoHandle h) override { fk::BinkClose(h); }
    void BinkCopyToBuffer(VideoHandle h, uint32_t d, int32_t p, uint32_t ht, uint32_t x, uint32_t y, uint32_t f) override { fk::CopyToBuffer(h, d, p, ht, x, y, f); }
    void BinkDoFrame(VideoHandle h) override { fk::BinkDoFrame(h); }
    void BinkGoto(VideoHandle h, uint32_t f, int32_t fl) override { fk::BinkGoto(h, f, fl); }
    void BinkNextFrame(VideoHandle h) override { fk::BinkNextFrame(h); }
    void BinkGetSummary(VideoHandle h) override { fk::Summary(h); }
    int32_t BinkWait(VideoHandle h) override { return fk::BinkWait(h); }
    int32_t BinkGetRects(VideoHandle h, uint32_t f) override { return fk::GetRects(h, f); }
};
class OurHost : public VideoHost {
public:
    void ServiceSounds() override { fk::ServiceSounds(); }
    void UpdateScreen(int32_t x, int32_t y, int32_t w, int32_t h) override { fk::UpdateScreen(x, y, w, h); }
    void FadeScreen(int32_t a, int32_t b, uint8_t c) override { fk::FadeScreen(a, b, c); }
    void HidePointer() override { fk::HidePointer(); }
    void ShowPointer(bool f) override { fk::ShowPointer(f); }
    void FlushInput() override { fk::Flush(); }
    VideoEvent GetEvent() override { return fk::Event(); }
    void PollSound() override {
        Log("poll_sound");
        g_player->NextFrame();
    }
    void ProcessWindowsMessage() override { fk::ProcessMessage(); }
    bool BlitBackToPrimary(uint32_t w, uint32_t h) override {
        if (!fk::BlitUnlock()) return false;
        fk::BlitBlt(w, h);
        fk::BlitLock();
        return true;
    }
    void CloseVideoArchives() override {
        for (uint32_t& a : fk::g_archives)
            if (a) fk::CloseArchive(a);
        for (uint32_t& a : fk::g_archives) a = 0;
    }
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
class Saved {
public:
    Saved(uint32_t at, size_t n) : p_(reinterpret_cast<uint8_t*>(uintptr_t(at))), bytes_(p_, p_ + n) {}
    ~Saved() { std::memcpy(p_, bytes_.data(), bytes_.size()); }

private:
    uint8_t* p_;
    std::vector<uint8_t> bytes_;
};

// The image's player globals as a VideoState (handles mapped to the image side's indices).
void ReadImage(const Side& side, VideoState& s) {
    auto h = [&](uint32_t a) { return uint32_t(side.Index(GlobalAt<uint32_t>(a)) + 1); };
    s.smack.smack = h(kSmackRec), s.smack.smack2 = h(kSmackRec + 4);
    std::memcpy(&s.smack.x, reinterpret_cast<void*>(uintptr_t(kSmackRec + 8)), 0x24);
    s.smackUpdateScreen = GlobalAt<uint8_t>(kSmackUpdate);
    s.smackNeedsUpdate = GlobalAt<uint8_t>(kSmackNeeds);
    s.smackNum = GlobalAt<uint8_t>(kSmackNum);
    s.smackSound = GlobalAt<int32_t>(kSmackSound);
    s.playingSmacker = GlobalAt<uint8_t>(kPlayingSmacker);
    s.insideNextFrame = GlobalAt<int32_t>(kInsideNext);
    s.pauseCount = GlobalAt<int32_t>(kPauseCount);
    s.redShift = GlobalAt<int32_t>(kRedShift), s.redBits = GlobalAt<int32_t>(kRedBits);
    s.greenShift = GlobalAt<int32_t>(kGreenShift), s.greenBits = GlobalAt<int32_t>(kGreenBits);
    s.blueShift = GlobalAt<int32_t>(kBlueShift), s.blueBits = GlobalAt<int32_t>(kBlueBits);
    s.bink.bink = h(kBinkRec), s.bink.bink2 = h(kBinkRec + 4);
    std::memcpy(&s.bink.screen, reinterpret_cast<void*>(uintptr_t(kBinkRec + 8)), 0x28);
    s.surfaceType = GlobalAt<int32_t>(kSurfaceType);
    s.binkUpdateScreen = GlobalAt<uint8_t>(kBinkUpdate);
    s.binkNeedsUpdate = GlobalAt<uint8_t>(kBinkNeeds);
    s.playingBinkActive = GlobalAt<uint8_t>(kBinkActive);
    s.binkSound = GlobalAt<int32_t>(kBinkSound);
}
void WriteImage(const VideoState& s) {  // a fresh state (no handles)
    std::memset(reinterpret_cast<void*>(uintptr_t(kSmackRec)), 0, 0x2c);
    std::memcpy(reinterpret_cast<void*>(uintptr_t(kSmackRec + 8)), &s.smack.x, 0x24);
    GlobalAt<uint8_t>(kSmackUpdate) = s.smackUpdateScreen;
    GlobalAt<uint8_t>(kSmackNeeds) = s.smackNeedsUpdate;
    GlobalAt<uint8_t>(kSmackNum) = s.smackNum;
    GlobalAt<int32_t>(kSmackSound) = s.smackSound;
    GlobalAt<uint8_t>(kPlayingSmacker) = s.playingSmacker;
    GlobalAt<int32_t>(kInsideNext) = s.insideNextFrame;
    GlobalAt<int32_t>(kPauseCount) = s.pauseCount;
    GlobalAt<int32_t>(kRedShift) = s.redShift, GlobalAt<int32_t>(kRedBits) = s.redBits;
    GlobalAt<int32_t>(kGreenShift) = s.greenShift, GlobalAt<int32_t>(kGreenBits) = s.greenBits;
    GlobalAt<int32_t>(kBlueShift) = s.blueShift, GlobalAt<int32_t>(kBlueBits) = s.blueBits;
    std::memset(reinterpret_cast<void*>(uintptr_t(kBinkRec)), 0, 0x30);
    std::memcpy(reinterpret_cast<void*>(uintptr_t(kBinkRec + 8)), &s.bink.screen, 0x28);
    GlobalAt<int32_t>(kSurfaceType) = s.surfaceType;
    GlobalAt<uint8_t>(kBinkUpdate) = s.binkUpdateScreen;
    GlobalAt<uint8_t>(kBinkNeeds) = s.binkNeedsUpdate;
    GlobalAt<uint8_t>(kBinkActive) = s.playingBinkActive;
    GlobalAt<int32_t>(kBinkSound) = s.binkSound;
}
std::string Compare(const VideoState& a, const VideoState& b) {
#define CMP(f) \
    if (!(a.f == b.f)) return #f " " + N(int64_t(a.f)) + " vs " + N(int64_t(b.f));
    CMP(smack.smack) CMP(smack.smack2) CMP(smack.x) CMP(smack.y) CMP(smack.w) CMP(smack.h) CMP(smack.id)
    CMP(smack.loop) CMP(smack.paused) CMP(smack.advance) CMP(smack.bufferFlags) CMP(smackUpdateScreen)
    CMP(smackNeedsUpdate) CMP(smackNum) CMP(smackSound) CMP(playingSmacker) CMP(insideNextFrame) CMP(pauseCount)
    CMP(redShift) CMP(redBits) CMP(greenShift) CMP(greenBits) CMP(blueShift) CMP(blueBits) CMP(bink.bink)
    CMP(bink.bink2) CMP(bink.screen) CMP(bink.pitch) CMP(bink.height) CMP(bink.x) CMP(bink.y) CMP(bink.w)
    CMP(bink.h) CMP(bink.id) CMP(bink.loop) CMP(bink.paused) CMP(surfaceType) CMP(binkUpdateScreen)
    CMP(binkNeedsUpdate) CMP(playingBinkActive) CMP(binkSound)
#undef CMP
    return "";
}

}  // namespace

TEST(Diff_VideoPlayer) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    int bad = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    // The descriptor table (an empty audio stem is the exe's shared "" literal 0x691210).
    for (int i = 0; i < kVideoDescriptors; ++i) {
        const uint32_t r = 0x6839c0 + 20 * uint32_t(i);
        const VideoDescriptor& d = kVideoDescriptorTable[size_t(i)];
        if (std::strcmp(reinterpret_cast<const char*>(uintptr_t(GlobalAt<uint32_t>(r))), d.stem) != 0) fail("descriptor stem " + N(i));
        const uint32_t audio = GlobalAt<uint32_t>(r + 4);
        if (d.audioStem ? (audio == 0x691210 || std::strcmp(reinterpret_cast<const char*>(uintptr_t(audio)), d.audioStem) != 0)
                        : audio != 0x691210)
            fail("descriptor audio " + N(i));
        if (GlobalAt<uint8_t>(r + 8) != d.useBink || GlobalAt<uint8_t>(r + 9) != d.fadeInSecond || GlobalAt<uint8_t>(r + 10) != d.fadeOnAbort ||
            GlobalAt<uint8_t>(r + 11) != d.noFrameSkip)
            fail("descriptor flags " + N(i));
    }

    std::vector<std::unique_ptr<IatSwap>> iat;
    const std::pair<uint32_t, const void*> slots[] = {
        {0x63a454, reinterpret_cast<const void*>(&img::SmackDoFrame)},
        {0x63a458, reinterpret_cast<const void*>(&img::ToBuffer)},
        {0x63a45c, reinterpret_cast<const void*>(&img::SmackGoto)},
        {0x63a460, reinterpret_cast<const void*>(&img::UseMmx)},
        {0x63a468, reinterpret_cast<const void*>(&img::VolumePan)},
        {0x63a46c, reinterpret_cast<const void*>(&img::ToBufferRect)},
        {0x63a470, reinterpret_cast<const void*>(&img::SmackNextFrame)},
        {0x63a474, reinterpret_cast<const void*>(&img::SmackWait)},
        {0x63a478, reinterpret_cast<const void*>(&img::SmackClose)},
        {0x63a38c, reinterpret_cast<const void*>(&img::BinkPause)},
        {0x63a394, reinterpret_cast<const void*>(&img::BinkClose)},
        {0x63a398, reinterpret_cast<const void*>(&img::SurfaceType)},
        {0x63a39c, reinterpret_cast<const void*>(&img::CopyToBuffer)},
        {0x63a3a0, reinterpret_cast<const void*>(&img::BinkDoFrame)},
        {0x63a3a4, reinterpret_cast<const void*>(&img::BinkGoto)},
        {0x63a3a8, reinterpret_cast<const void*>(&img::BinkNextFrame)},
        {0x63a3ac, reinterpret_cast<const void*>(&img::Summary)},
        {0x63a3b0, reinterpret_cast<const void*>(&img::BinkWait)},
        {0x63a3b4, reinterpret_cast<const void*>(&img::GetRects)},
        {0x63a2a0, reinterpret_cast<const void*>(&img::ClientToScreen)},
        {0x63a29c, reinterpret_cast<const void*>(&img::OffsetRect)},
        {0x63a0c4, reinterpret_cast<const void*>(&img::CloseHandle)},
    };
    for (const auto& s : slots) iat.push_back(std::make_unique<IatSwap>(s.first, s.second));
    std::vector<std::unique_ptr<uistand::BytePatch>> patches;
    auto jump = [&](uint32_t at, const void* fn) { patches.push_back(std::make_unique<uistand::BytePatch>(at, uistand::Jump(at, fn))); };
    jump(kOpenSmackerTrack, reinterpret_cast<const void*>(&img::OpenSmackerTrack));
    jump(kGetBinkFilePtr, reinterpret_cast<const void*>(&img::GetBinkFilePtr));
    jump(kServiceSounds, reinterpret_cast<const void*>(&img::ServiceSounds));
    jump(kUpdateScreen, reinterpret_cast<const void*>(&img::UpdateScreen));
    jump(kFadeScreen, reinterpret_cast<const void*>(&img::FadeScreen));
    jump(kHidePointer, reinterpret_cast<const void*>(&img::HidePointer));
    jump(kShowPointer, reinterpret_cast<const void*>(&img::ShowPointer));
    jump(kFlush, reinterpret_cast<const void*>(&img::Flush));
    jump(kGetEvent, reinterpret_cast<const void*>(&img::GetEvent));
    jump(kPollSound, reinterpret_cast<const void*>(&img::PollSound));
    jump(kProcessMessage, reinterpret_cast<const void*>(&img::ProcessMessage));
    Saved saved[] = {{kSoundManager, 4}, {kNoSound, 4},     {kSoundVolume, 4},   {kBinkVideo, 4}, {kGameStatePtr, 4},
                     {kFirstTime, 4},    {kDdsBack, 4},     {kWindowManager, 4}, {kMouseManager, 4},
                     {kInputManager, 4}, {kVideoFiles, 12}, {kSmackRec, 0x2c},   {kSmackUpdate, 2}, {kSmackNum, 1},
                     {kSmackSound, 4},   {kPlayingSmacker, 1}, {kInsideNext, 4}, {kPauseCount, 4}, {kRedShift, 4},
                     {kRedBits, 4},      {kGreenShift, 4},  {kGreenBits, 4},     {kBlueShift, 4}, {kBlueBits, 4},
                     {kBinkRec, 0x30},   {kSurfaceType, 4}, {kBinkUpdate, 1},    {kBinkNeeds, 1}, {kBinkActive, 1},
                     {kBinkSound, 4},    {kDdsBack - 4, 4}, {kHwnd, 4}};
    (void)saved;
    alignas(4) static uint8_t soundMgr[0x100], wm[0x60], bitmap[0x40], mouse[0x40], input[0x40];
    static int32_t gameState = 0;
    GlobalAt<uint32_t>(kSoundManager) = uint32_t(uintptr_t(soundMgr));
    GlobalAt<uint32_t>(kWindowManager) = uint32_t(uintptr_t(wm));
    *reinterpret_cast<uint32_t*>(wm + 0x40) = uint32_t(uintptr_t(bitmap));
    GlobalAt<uint32_t>(kMouseManager) = uint32_t(uintptr_t(mouse));
    GlobalAt<uint32_t>(kInputManager) = uint32_t(uintptr_t(input));
    GlobalAt<uint32_t>(kGameStatePtr) = uint32_t(uintptr_t(&gameState));
    std::memset(reinterpret_cast<void*>(uintptr_t(kVideoFiles)), 0, 12);
    img::g_backVtbl[0x80 / 4] = reinterpret_cast<void*>(&img::SurfUnlock);
    img::g_backVtbl[0x64 / 4] = reinterpret_cast<void*>(&img::SurfLock);
    img::g_primaryVtbl[0x14 / 4] = reinterpret_cast<void*>(&img::SurfBlt);
    GlobalAt<uint32_t>(kDdsBack - 4) = uint32_t(uintptr_t(&img::g_primary));  // the primary surface 0x6aacbc
    GlobalAt<uint32_t>(kHwnd) = 0x1234;
    // The descriptors with a second track (the fades between the tracks: Evil2ap1's both flags), for the focused runs.
    std::vector<int32_t> twoTrack;
    int32_t fadeBoth = 0;  // the one descriptor with both fades (Evil2ap1)
    for (int i = 0; i < kVideoDescriptors; ++i) {
        const VideoDescriptor& d = kVideoDescriptorTable[size_t(i)];
        if (d.audioStem) twoTrack.push_back(i);
        if (d.audioStem && d.fadeInSecond && d.fadeOnAbort) fadeBoth = i;
    }

    std::mt19937 rng(61106);
    auto r = [&](int n) { return int(rng() % uint32_t(n)); };
    int runs = 0, steps = 0, refused = 0, craftedRects = 0;
    std::map<std::string, int> opCount;
    // The second half of the runs: with what HD Mod's UI.HiRezCore writes over the "Bink video" setting (ENG 0x5975f5,
    // 0x597888; HdLayout_Videos checks the bytes in its running image): xor eax, eax and three nops, so never Bink.
    constexpr int kRuns = 408;
    constexpr uistand::GogAddr kHdNoBink[] = {0x5972f5, 0x597588};
    const std::vector<uint8_t> hdBytes = {0x33, 0xc0, 0x90, 0x90, 0x90};
    for (int step = 0; step < 2 * kRuns && bad < 10; ++step) {
        ++runs;
        const int run = step % kRuns;
        const bool hdScreens = step >= kRuns;
        if (step == kRuns)
            for (uint32_t at : kHdNoBink) patches.push_back(std::make_unique<uistand::BytePatch>(at, hdBytes));
        const bool focus = run >= 200;
        // Runs 400..407 are scripted: the fade descriptor opened by Bink (both tracks, looping) and pumped to the end of
        // its first track (the fades into the second one).
        const bool scripted = run >= 400;
        g_failOdds = scripted ? 1 << 30 : focus ? 3 : 7;
        // The archive files videoShutDown closes (some runs with none).
        for (int i = 0; i < 3; ++i) fk::g_archives[i] = r(3) ? 0x100u * uint32_t(i + 1) + uint32_t(r(16)) : 0;
        GlobalAt<uint32_t>(uistand::GogAddr(0x69fe50)) = fk::g_archives[0], GlobalAt<uint32_t>(uistand::GogAddr(0x69fe4c)) = fk::g_archives[1],
        GlobalAt<uint32_t>(uistand::GogAddr(0x69fe48)) = fk::g_archives[2];
        Side image, ours;
        const uint32_t seed = rng();
        image.rng.seed(seed);
        ours.rng.seed(seed);
        VideoState state;
        state.greenBits = r(3) ? 6 : 5;
        state.smackNum = uint8_t(r(5) ? 0 : r(141));
        WriteImage(state);
        int32_t playSounds = 0;
        VideoGame game;
        game.playSounds = &playSounds;
        game.hdScreens = hdScreens;
        game.screenData = 0x10000000u + uint32_t(r(0x1000)) * 2;
        game.screenPitch = 1600;
        game.screenHeight = 600;
        game.ddsBack = uint32_t(uintptr_t(&img::g_back)); (void)r(100);  // the fake back surface (the id-0x1d blit)
        auto setGame = [&]() {
            GlobalAt<int32_t>(kNoSound) = game.noSound;
            *reinterpret_cast<uint32_t*>(soundMgr + 0x3c) = game.soundDriver;
            *reinterpret_cast<int32_t*>(soundMgr + 0x84) = playSounds;
            GlobalAt<int32_t>(kSoundVolume) = game.soundVolume;
            GlobalAt<int32_t>(kBinkVideo) = game.binkVideo;
            gameState = game.videoGameState;
            GlobalAt<int32_t>(kFirstTime) = game.firstTimeThrough;
            GlobalAt<uint32_t>(kDdsBack) = game.ddsBack;
            *reinterpret_cast<uint32_t*>(bitmap + 0x30) = game.screenData;
            *reinterpret_cast<int32_t*>(bitmap + 0x2c) = game.screenPitch;
            *reinterpret_cast<int32_t*>(bitmap + 0x28) = game.screenHeight;
        };
        OurApi api;
        OurHost host;
        VideoPlayer player(state, game, api, host);
        g_player = &player;
        auto side = [&](bool isImage, auto&& fn) {
            g = isImage ? &image : &ours;
            fn();
            g = nullptr;
        };
        auto check = [&](const std::string& what) {
            if (image.log != ours.log) {
                size_t i = 0;
                while (i < image.log.size() && i < ours.log.size() && image.log[i] == ours.log[i]) ++i;
                fail("run " + N(run) + " " + what + ": log differs at " + N(i) + ": image '" +
                     (i < image.log.size() ? image.log[i] : "<end>") + "', port '" + (i < ours.log.size() ? ours.log[i] : "<end>") + "'");
                return false;
            }
            VideoState theirs, mine = state;
            ReadImage(image, theirs);
            mine.smack.smack = uint32_t(ours.Index(state.smack.smack) + 1), mine.smack.smack2 = uint32_t(ours.Index(state.smack.smack2) + 1);
            mine.bink.bink = uint32_t(ours.Index(state.bink.bink) + 1), mine.bink.bink2 = uint32_t(ours.Index(state.bink.bink2) + 1);
            const std::string d = Compare(theirs, mine);
            if (!d.empty()) {
                fail("run " + N(run) + " " + what + ": state " + d);
                return false;
            }
            if (*reinterpret_cast<int32_t*>(soundMgr + 0x84) != playSounds) {
                fail("run " + N(run) + " " + what + ": playSounds");
                return false;
            }
            image.log.clear();
            ours.log.clear();
            return true;
        };
        for (int step = 0; step < 40 && bad < 10; ++step) {
            ++steps;
            if (r(4) == 0) game.noSound = r(6) == 0;
            if (r(4) == 0) game.soundDriver = r(4) ? 0x77 : 0;
            if (r(4) == 0) game.soundVolume = r(11);
            if (r(3) == 0) game.binkVideo = r(3) ? 1 : 0;
            if (r(4) == 0) game.videoGameState = r(5);
            game.firstTimeThrough = r(8) == 0;
            setGame();
            // Ids: every descriptor, with the gated one and the ids below 28 often; the focused runs: the two-track
            // descriptors, the whole-surface blit 0x1d.
            int32_t id = r(3) == 0 ? r(28) : r(4) == 0 ? kVideoStateGated : r(kVideoDescriptors);
            if (focus && r(3) != 0)
                id = r(5) == 0 ? kVideoOverlayBlit : r(2) ? fadeBoth : twoTrack[size_t(r(int(twoTrack.size())))];
            const int32_t x = r(200) - 20, y = r(200) - 20, w = r(4) ? r(900) - 100 : -1, h = r(4) ? r(700) - 100 : 0;
            const int32_t loop = scripted ? 1 : focus ? r(4) != 0 : r(2);
            const bool a7 = r(2), a8 = r(3) != 0;
            // The focused runs: opens, frame pumps and pauses more often.
            static const int kFocusOps[] = {0, 3, 4, 4, 5, 6, 9, 10, 10, 11, 12, 13, 13, 14, 14, 15, 22, 24, 25, 25};
            int op = focus && r(2) ? kFocusOps[r(int(sizeof(kFocusOps) / sizeof(kFocusOps[0])))] : r(26);
            if (scripted) id = fadeBoth, op = step == 0 ? 4 : step % 3 == 0 ? 13 : 10;
            std::string what;
            switch (op) {
            case 0:
            case 1:
            case 2:
                what = "videoOpen";
                side(true, [&] { ref::CallFast<void>(kOpen, id, x, y, w, h, loop, uint32_t(a7), uint32_t(a8)); });
                side(false, [&] { player.Open(id, x, y, w, h, loop, a7, a8); });
                break;
            case 3:
                what = "openSmackerVideo";
                if (id < kVideoFirstTabled) id += kVideoFirstTabled;
                side(true, [&] { ref::CallFast<void>(kOpenSmacker, id, x, y, w, h, loop, uint32_t(a7), uint32_t(a8)); });
                side(false, [&] { player.OpenSmacker(id, x, y, w, h, loop, a7, a8); });
                break;
            case 4:
                what = "openBink";
                side(true, [&] { ref::CallFast<void>(kOpenBink, id, x, y, w, h, loop, uint32_t(a7)); });
                side(false, [&] { player.OpenBink(id, x, y, w, h, loop, a7); });
                break;
            case 5:
            case 6:
            case 7:
            case 8:
                what = "videoNextFrame";
                side(true, [&] { ref::CallCdecl<void>(kNextFrame); });
                side(false, [&] { player.NextFrame(); });
                break;
            case 9:
                what = "nextSmackerFrame";
                side(true, [&] { ref::CallCdecl<void>(kNextSmacker); });
                side(false, [&] { player.NextSmackerFrame(); });
                break;
            case 10:
                what = "nextBinkFrame";
                side(true, [&] { ref::CallCdecl<void>(kNextBink); });
                side(false, [&] { player.NextBinkFrame(); });
                break;
            case 11:
                what = "videoDrawCurrentFrame";
                side(true, [&] { ref::CallCdecl<void>(kDrawCurrent); });
                side(false, [&] { player.DrawCurrentFrame(); });
                break;
            case 12:
                what = "videoDrawRects";
                side(true, [&] { ref::CallCdecl<void>(kDrawRects); });
                side(false, [&] { player.DrawRects(); });
                break;
            case 13:
                what = r(2) ? "drawSmackerFrame" : "drawCurrentBinkFrame";
                if (what[4] == 'S') {
                    side(true, [&] { ref::CallCdecl<void>(kDrawSmacker); });
                    side(false, [&] { player.DrawSmackerFrame(); });
                } else {
                    side(true, [&] { ref::CallCdecl<void>(kDrawBink); });
                    side(false, [&] { player.DrawCurrentBinkFrame(); });
                }
                break;
            case 14:
                what = "videoPause";
                side(true, [&] { ref::CallCdecl<void>(kPause); });
                side(false, [&] { player.Pause(); });
                break;
            case 15:
                what = "videoResume";
                side(true, [&] { ref::CallCdecl<void>(kResume); });
                side(false, [&] { player.Resume(); });
                break;
            case 16:
                what = r(2) ? "videoRestart" : "restartBink";
                if (what[0] == 'v') {
                    side(true, [&] { ref::CallCdecl<void>(kRestart); });
                    side(false, [&] { player.Restart(); });
                } else {
                    side(true, [&] { ref::CallCdecl<void>(kRestartBink); });
                    side(false, [&] { player.RestartBink(); });
                }
                break;
            case 17: {
                what = "gotoSmackerFrame";
                const uint32_t f = uint32_t(r(8));
                side(true, [&] { ref::CallFast<void>(kGotoSmacker, f); });
                side(false, [&] { player.GotoSmackerFrame(f); });
                break;
            }
            case 18: {
                what = "queries";
                bool a = false, b = false, c = false, d = false;
                side(true, [&] { a = ref::CallCdecl<uint8_t>(kNeedsUpdate) != 0, c = ref::CallCdecl<uint8_t>(kPlaying) != 0; });
                side(false, [&] { b = player.NeedsUpdate(), d = player.Playing(); });
                if (a != b || c != d) fail("run " + N(run) + ": videoNeedsUpdate / videoPlaying");
                break;
            }
            case 19:
                what = "videoRealignBuffers";
                side(true, [&] { ref::CallCdecl<void>(kRealign); });
                side(false, [&] { player.RealignBuffers(); });
                break;
            case 20: {
                what = "setPixelFormat";
                static const uint32_t masks[][3] = {{0xf800, 0x7e0, 0x1f}, {0x7c00, 0x3e0, 0x1f}, {0, 0, 0}, {0xff0000, 0xff00, 0xff}, {0x80000001, 6, 0x100}};
                const auto& m = masks[r(5)];
                side(true, [&] { ref::CallFast<void>(kSetPixelFormat, m[0], m[1], m[2]); });
                side(false, [&] { player.SetPixelFormat(m[0], m[1], m[2]); });
                break;
            }
            case 21:
                what = r(3) == 0 ? "videoClose" : r(2) ? "closeSmacker" : "closeBink";
                side(true, [&] { ref::CallCdecl<void>(what == "videoClose" ? kClose : what == "closeSmacker" ? kCloseSmacker : kCloseBink); });
                side(false, [&] { what == "videoClose" ? player.Close() : what == "closeSmacker" ? player.CloseSmacker() : player.CloseBink(); });
                break;
            case 22:
                what = "videoShutDown";
                side(true, [&] { ref::CallCdecl<void>(kShutDown); });
                side(false, [&] { player.ShutDown(); });
                break;
            case 23: {
                what = "videoSoundOnOff";
                const int on = r(2);
                side(true, [&] { ref::CallFast<void>(kSoundOnOff, on); });
                side(false, [&] { player.SoundOnOff(on); });
                break;
            }
            case 24:
            case 25: {
                const bool bink = op == 25;
                what = bink ? "playBink" : "videoPlay";
                int32_t a = 0, b = 0;
                side(true, [&] { a = ref::CallFast<uint8_t>(bink ? kPlayBink : kPlay, id, x, y, w, h); });
                side(false, [&] { b = bink ? player.PlayBink(id, x, y, w, h) : player.Play(id, x, y, w, h); });
                if (a != b) fail("run " + N(run) + " " + what + " result " + N(a) + " vs " + N(b));
                break;
            }
            }
            ++opCount[what];
            if (!check(what + " id " + N(id) + " step " + N(step))) break;
        }
        // Close everything on both sides (the image's globals hold this run's handles).
        side(true, [&] { ref::CallCdecl<void>(kShutDown); });
        side(false, [&] { player.ShutDown(); });
        if (image.log != ours.log) fail("run " + N(run) + " final videoShutDown: logs differ");
        if (GlobalAt<uint32_t>(uistand::GogAddr(0x69fe50)) || GlobalAt<uint32_t>(uistand::GogAddr(0x69fe4c)) || GlobalAt<uint32_t>(uistand::GogAddr(0x69fe48))) fail("run " + N(run) + ": archive handles left");
        craftedRects += ours.crafted;
        g_player = nullptr;
    }
    (void)refused;
    std::string ops;
    for (const auto& [k, v] : opCount) ops += " " + k + "=" + N(v);
    ops += "; crafted Smacker rect fields " + N(craftedRects) + " (CV-F02)";
    std::printf("    Diff_VideoPlayer: %d runs, %d steps;%s\n", runs, steps, ops.c_str());
}
