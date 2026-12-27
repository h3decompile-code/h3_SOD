#pragma once
// The video player (homm3-decomp smackmgr.cpp and binkmanager.cpp; GOG addresses): which video a call opens and with
// which library (Smacker or Bink, by the descriptor table, the "Bink video" option and the game state), its audio-only
// second track, the playback record (position, size, loop, pause), the frame pump with its loop / track switch /
// fades, the dirty rectangles merged for the screen update, the blocking players with their abort keys, the pause
// counter and the shut-down.
//
// Video is not cloned (docs/handoff.md, 2026-10-26): every call into smackw32.dll / binkw32.dll is reproduced 1:1
// through VideoApi (the host decodes with the game's own DLLs or its own decoder). The archive lookup of a video
// (openSmackerTrack, BinkManager::getBinkFilePtr) is h3/res/vid's. Diff-tested by Diff_VideoPlayer.
#include <array>
#include <cstdint>

namespace h3::av {

// Smack* / HBINK (0 = none): pointer-sized (x64 blocker N5); the same 32-bit type on x86, where the diff tests
// compare it with the original's dwords.
using VideoHandle = uintptr_t;
// A host address of the screen's pixels (g_windowManager->m_screenBitmap's +0x30, or a place in it): pointer-sized.
using ScreenAddress = uintptr_t;

// smackmgr's ids: below 28 always Bink; 0x1d (Bink) blits the whole back surface to the primary instead of the rects;
// 0x21 plays Bink only in the two expansion states.
constexpr int32_t kVideoFirstTabled = 28, kVideoOverlayBlit = 0x1d, kVideoStateGated = 0x21;
constexpr int kVideoDescriptors = 141;

// g_videoDescriptors 0x6839c0 (20 bytes each).
struct VideoDescriptor {
    const char* stem;        // +0: the video track
    const char* audioStem;   // +4: the audio-only track (nullptr: the exe's shared "" literal 0x691210, none)
    uint8_t useBink;         // +8
    uint8_t fadeInSecond;    // +9: at the switch to the second track: its first frame drawn and faded in
    uint8_t fadeOnAbort;     // +0xa: the end (or an abort) fades the screen out
    uint8_t noFrameSkip;     // +0xb: BINKNOSKIP / SMACKPRELOADALL
};
extern const std::array<VideoDescriptor, kVideoDescriptors> kVideoDescriptorTable;

// The fields of a Smack / BINK the game reads (u32 in Smack; BINKRECT is signed).
struct SmackView {
    uint32_t width = 0, height = 0, frames = 0, frameNum = 0;     // +4, +8, +0xc, +0x374
    uint32_t lastRectX = 0, lastRectY = 0, lastRectW = 0, lastRectH = 0;  // +0x380..+0x38c
};
struct BinkRect {
    int32_t left = 0, top = 0, width = 0, height = 0;
};
struct BinkView {
    uint32_t width = 0, height = 0, frames = 0, frameNum = 0;  // +0, +4, +8, +0xc
    std::array<BinkRect, 8> rects{};                           // +0x30 FrameRects
    int32_t numRects = 0;                                      // +0xb0
};

// smackw32.dll / binkw32.dll (stdcall imports) and the archive lookups that open a track.
class VideoApi {
public:
    virtual ~VideoApi() = default;
    // openSmackerTrack GOG 0x598790 (stem, flags, extra flags) / BinkManager::getBinkFilePtr GOG 0x44d5a0 (h3/res/vid):
    // the track found in the archives and opened (SmackOpen / BinkOpen); 0 when absent.
    virtual VideoHandle OpenSmackerTrack(const char* stem, uint32_t flags, uint32_t extraFlags) = 0;
    virtual VideoHandle GetBinkFilePtr(const char* stem, uint32_t options) = 0;
    virtual SmackView Smack(VideoHandle h) = 0;
    virtual BinkView Bink(VideoHandle h) = 0;
    virtual void SmackUseMmx(uint32_t flag) = 0;
    virtual void SmackVolumePan(VideoHandle h, uint32_t track, uint32_t volume, uint32_t pan) = 0;
    virtual void SmackToBuffer(VideoHandle h, uint32_t x, uint32_t y, uint32_t pitch, uint32_t height, ScreenAddress buffer,
                               uint32_t flags) = 0;
    virtual uint32_t SmackToBufferRect(VideoHandle h, uint32_t flags) = 0;
    virtual void SmackDoFrame(VideoHandle h) = 0;
    virtual void SmackNextFrame(VideoHandle h) = 0;
    virtual uint32_t SmackWait(VideoHandle h) = 0;
    virtual void SmackGoto(VideoHandle h, uint32_t frame) = 0;
    virtual void SmackClose(VideoHandle h) = 0;
    virtual int32_t BinkDDSurfaceType(uint32_t surface) = 0;
    virtual void BinkPause(VideoHandle h, int32_t pause) = 0;
    virtual void BinkClose(VideoHandle h) = 0;
    virtual void BinkCopyToBuffer(VideoHandle h, ScreenAddress dest, int32_t pitch, uint32_t height, uint32_t x, uint32_t y,
                                  uint32_t flags) = 0;
    virtual void BinkDoFrame(VideoHandle h) = 0;
    virtual void BinkGoto(VideoHandle h, uint32_t frame, int32_t flags) = 0;
    virtual void BinkNextFrame(VideoHandle h) = 0;
    virtual void BinkGetSummary(VideoHandle h) = 0;  // into g_binkSummary 0x694ce8 (read by nobody)
    virtual int32_t BinkWait(VideoHandle h) = 0;
    virtual int32_t BinkGetRects(VideoHandle h, uint32_t flags) = 0;
};

// The input message the blocking players read (inputManager::getEvent: m_id, m_codeX).
struct VideoEvent {
    int32_t id = 0, codeX = 0;
};

// The rest of the game as the video player uses it.
class VideoHost {
public:
    virtual ~VideoHost() = default;
    virtual void ServiceSounds() = 0;                                 // soundManager::serviceSounds GOG 0x59a7d0
    virtual void UpdateScreen(int32_t x, int32_t y, int32_t w, int32_t h) = 0;  // heroWindowManager::updateScreen GOG 0x602bd0
    // updateScreen(0, 0, 800, 600) after a Smacker video: with HD the whole surface (its patches 0x59932f, 0x599334).
    virtual void UpdateWholeScreen() { UpdateScreen(0, 0, 800, 600); }
    virtual void FadeScreen(int32_t inOut, int32_t speed, uint8_t expectFadeIn) = 0;  // heroWindowManager::fadeScreen GOG 0x602c50
    virtual void HidePointer() = 0;                                   // mouseManager::hidePointer GOG 0x50d540
    virtual void ShowPointer(bool force) = 0;                         // mouseManager::showPointer GOG 0x50d5b0
    virtual void FlushInput() = 0;                                    // inputManager::flush GOG 0x4ec570
    virtual VideoEvent GetEvent() = 0;                                // inputManager::getEvent GOG 0x4ec590
    virtual void PollSound() = 0;                                     // pollSound GOG 0x4ed490
    virtual void ProcessWindowsMessage() = 0;                         // process1WindowsMessage GOG 0x4f7fb0
    // videoDrawRects' id-0x1d path: the 800 x 600 back surface blitted to the primary (ClientToScreen, OffsetRect,
    // Unlock, Blt, Lock); false when the back surface's Unlock fails (the rects are then left pending).
    virtual bool BlitBackToPrimary(uint32_t width, uint32_t height) = 0;
    virtual void CloseVideoArchives() = 0;  // videoShutDown's CloseHandle of the three archive files (h3/res/vid)
};

// The game's state the player reads (and the sound manager's flag it writes).
struct VideoGame {
    int32_t noSound = 0;          // g_noSound 0x699290
    uintptr_t soundDriver = 0;    // g_soundManager->m_ds (a MilesHandle)
    int32_t* playSounds = nullptr;  // g_soundManager->m_playSounds: the blocking players set it to 1
    int32_t soundVolume = 0;      // g_config.m_soundVolume 0x698764
    int32_t binkVideo = 0;        // g_config.m_binkVideo 0x6987a8
    bool hdScreens = false;       // HD Mod's UI.HiRezCore is in force (not the original's)
    int32_t videoGameState = 0;   // *g_videoGameState 0x69923c
    int32_t firstTimeThrough = 0; // 0x699524: the first run's intro cannot be skipped
    uint32_t ddsBack = 0;         // g_ddsBack 0x6aacc0 (BinkDDSurfaceType's argument)
    ScreenAddress screenData = 0; // g_windowManager->m_screenBitmap: +0x30 the pixels, +0x2c the pitch, +0x28 the height
    int32_t screenPitch = 0, screenHeight = 0;
    int32_t pixelBytes = 2;  // 4 on a 32-bit screen (not the original's; docs/true32.md)
};

// smackmgr.obj's and binkmanager.obj's globals.
struct VideoState {
    struct Smack {             // SmackManager::g_playingSmack 0x69fdf8
        VideoHandle smack = 0, smack2 = 0;
        int32_t x = 0, y = 0, w = 0, h = 0, id = 0, loop = 0, paused = 0, advance = 0;
        uint32_t bufferFlags = 0;
    } smack;
    uint8_t smackUpdateScreen = 0;  // 0x69fdf4
    uint8_t smackNeedsUpdate = 0;   // 0x69fdf5
    uint8_t smackNum = 0;           // 0x69fdec (never written: the noFrameSkip of descriptor 0)
    int32_t smackSound = 0;         // 0x69fe58
    uint8_t playingSmacker = 0;     // 0x69fe5c
    int32_t insideNextFrame = 0;    // 0x69fe54
    int32_t pauseCount = 0;         // g_videoPauseCount 0x69fe44
    int32_t redShift = 0, redBits = 0, greenShift = 0, greenBits = 0, blueShift = 0, blueBits = 0;  // setPixelFormat
    struct Bink {              // BinkManager::g_playingBink 0x694cb0
        VideoHandle bink = 0, bink2 = 0;
        ScreenAddress screen = 0;
        int32_t pitch = 0, height = 0, x = 0, y = 0, w = 0, h = 0, id = 0, loop = 0, paused = 0;
    } bink;
    int32_t surfaceType = 0;        // 0x694ca0
    uint8_t binkUpdateScreen = 0;   // 0x694ca8
    uint8_t binkNeedsUpdate = 0;    // 0x694ce0
    uint8_t playingBinkActive = 0;  // 0x694d5c
    int32_t binkSound = 0;          // 0x694d58
};

class VideoPlayer {
public:
    VideoPlayer(VideoState& s, VideoGame& g, VideoApi& api, VideoHost& host) : s_(s), g_(g), api_(api), host_(host) {}

    // smackmgr.cpp. The int results: 0 / 1; -1: an id past the descriptor table (the original reads past it).
    void SoundOnOff(int32_t on);                                          // videoSoundOnOff GOG 0x5971b0
    void RealignBuffers();                                                // videoRealignBuffers GOG 0x5971f0
    int32_t Play(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h);  // videoPlay GOG 0x5972d0
    bool Open(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h, int32_t loop, bool autoDraw, bool advance);  // videoOpen GOG 0x597570
    void Close();                // videoClose GOG 0x5975f0
    void NextFrame();            // videoNextFrame GOG 0x5976e0
    void DrawCurrentFrame();     // videoDrawCurrentFrame GOG 0x597740
    void Pause();                // videoPause GOG 0x5977a0
    void Resume();               // videoResume GOG 0x597850
    void Restart();              // videoRestart GOG 0x597900
    bool NeedsUpdate() const;    // videoNeedsUpdate GOG 0x597930
    bool Playing() const;        // videoPlaying GOG 0x597990
    void DrawRects();            // videoDrawRects GOG 0x5979d0
    void ShutDown();             // videoShutDown GOG 0x597c70
    void SetPixelFormat(uint32_t red, uint32_t green, uint32_t blue);  // SmackManager::setPixelFormat GOG 0x598a40
    bool OpenSmacker(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h, int32_t loop, bool autoDraw, bool advance);  // GOG 0x598af0
    void DrawSmackerFrame();     // SmackManager::drawSmackerFrame GOG 0x598e80
    void NextSmackerFrame();     // nextSmackerFrame GOG 0x598eb0
    void CloseSmacker();         // closeSmacker GOG 0x599050
    void GotoSmackerFrame(uint32_t frame);  // gotoSmackerFrame GOG 0x5990a0
    // binkmanager.cpp.
    bool OpenBink(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h, int32_t loop, bool useDirtyRects);  // GOG 0x44d830
    void DrawCurrentBinkFrame();  // GOG 0x44d9e0
    void RestartBink();           // GOG 0x44da50
    void NextBinkFrame();         // GOG 0x44daa0
    void CloseBink();             // GOG 0x44dcc0
    int32_t PlayBink(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h);  // GOG 0x44dd20

private:
    static bool Tabled(int32_t id) { return id >= 0 && id < kVideoDescriptors; }
    bool UseSmacker(int32_t id) const;
    uint32_t BufferFlags() const { return s_.greenBits == 6 ? 0xc0000000u : 0x80000000u; }  // SMACKBUFFER565 / 555
    // The pixel address at (x, y): the offset in 32 bits as the original computes it (a negative x or y wraps the same
    // way), added to the pointer-sized screen address.
    ScreenAddress ScreenMap(int32_t x, int32_t y) const {
        return g_.screenData + ScreenAddress(int32_t(uint32_t(y) * uint32_t(g_.screenPitch) + uint32_t(x) * uint32_t(g_.pixelBytes)));
    }
    int32_t PlaySmacker(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h);

    VideoState& s_;
    VideoGame& g_;
    VideoApi& api_;
    VideoHost& host_;
};

}  // namespace h3::av
