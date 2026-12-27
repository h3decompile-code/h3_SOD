// The video player (video.h). homm3-decomp smackmgr.cpp and binkmanager.cpp; GOG addresses.
#include "h3/av/video.h"

namespace h3::av {

// g_videoDescriptors 0x6839c0: {video stem, audio stem, Bink, fade the second track in, fade on abort / end, no skip}.
const std::array<VideoDescriptor, kVideoDescriptors> kVideoDescriptorTable = {{
    {"Win3", nullptr, 1, 0, 0, 0},
    {"LoseCstl", "LoseCslp", 1, 0, 0, 0},
    {"rtstart", "rtloop", 1, 0, 0, 0},
    {"Surrender", nullptr, 1, 0, 0, 0},
    {"Defendall", "defendloop", 1, 0, 0, 0},
    {"lbstart", "lbloop", 1, 0, 0, 0},
    {"Tavern", nullptr, 1, 0, 0, 0},
    {"cgood1", nullptr, 1, 0, 0, 1},
    {"cgood2", nullptr, 1, 0, 0, 1},
    {"cgood3", nullptr, 1, 0, 0, 1},
    {"cneutral", nullptr, 1, 0, 0, 1},
    {"cevil1", nullptr, 1, 0, 0, 1},
    {"cevil2", nullptr, 1, 0, 0, 1},
    {"csecret", nullptr, 1, 0, 0, 1},
    {"C1ab7", nullptr, 1, 0, 0, 1},
    {"C1db2", nullptr, 1, 0, 0, 1},
    {"C1ds1", nullptr, 1, 0, 0, 1},
    {"C1fl3", nullptr, 1, 0, 0, 1},
    {"C1fw1", nullptr, 1, 0, 0, 1},
    {"C1pf2", nullptr, 1, 0, 0, 1},
    {"hack", nullptr, 1, 0, 0, 1},
    {"birth", nullptr, 1, 0, 0, 1},
    {"new", nullptr, 1, 0, 0, 1},
    {"elixir", nullptr, 1, 0, 0, 1},
    {"rise", nullptr, 1, 0, 0, 1},
    {"unholy", nullptr, 1, 0, 0, 1},
    {"spectre", nullptr, 1, 0, 0, 1},
    {"Testing", nullptr, 1, 0, 0, 0},
    {"3DOLogo", nullptr, 0, 0, 1, 0},
    {"NWCLogo", nullptr, 1, 0, 1, 0},
    {"H3Intro", nullptr, 1, 0, 1, 0},
    {"H3x1intr", nullptr, 1, 0, 1, 0},
    {"Endgame", nullptr, 1, 0, 0, 0},
    {"Credits", nullptr, 0, 0, 0, 0},
    {"LoseGame", nullptr, 0, 0, 0, 0},
    {"hsAnim", "hsloop", 0, 0, 0, 0},
    {"PgTrnLft", nullptr, 0, 0, 0, 0},
    {"PgTrnRgh", nullptr, 0, 0, 0, 0},
    {"Good1A", nullptr, 0, 0, 0, 0},
    {"Good1B", nullptr, 0, 0, 0, 0},
    {"Good1C", nullptr, 0, 0, 0, 0},
    {"NeutralA", nullptr, 0, 0, 0, 0},
    {"NeutralB", nullptr, 0, 0, 0, 0},
    {"NeutralC", nullptr, 0, 0, 0, 0},
    {"NeutralC", nullptr, 0, 0, 0, 0},
    {"Evil1A", nullptr, 0, 0, 0, 0},
    {"Evil1B", nullptr, 0, 0, 0, 0},
    {"Evil1C", nullptr, 0, 0, 0, 0},
    {"Good2A", nullptr, 0, 0, 0, 0},
    {"Good2B", nullptr, 0, 0, 0, 0},
    {"Good2C", nullptr, 0, 0, 0, 0},
    {"Good2D", nullptr, 0, 0, 0, 0},
    {"Good3A", nullptr, 0, 0, 0, 0},
    {"Good3B", nullptr, 0, 0, 0, 0},
    {"Good3C", nullptr, 0, 0, 0, 0},
    {"Evil2A", nullptr, 0, 0, 0, 0},
    {"Evil2B", nullptr, 0, 0, 0, 0},
    {"Evil2C", nullptr, 0, 0, 0, 0},
    {"Evil2D", nullptr, 0, 0, 0, 0},
    {"SecretA", nullptr, 0, 0, 0, 0},
    {"SecretB", nullptr, 0, 0, 0, 0},
    {"SecretC", nullptr, 0, 0, 0, 0},
    {"Evil2ap1", "Evil2ap2", 0, 1, 1, 0},
    {"ProgressBar", nullptr, 0, 0, 0, 1},
    {"h3abab1", nullptr, 0, 0, 0, 0},
    {"h3abab2", nullptr, 0, 0, 0, 0},
    {"h3abab3", nullptr, 0, 0, 0, 0},
    {"h3abab4", nullptr, 0, 0, 0, 0},
    {"h3abab5", nullptr, 0, 0, 0, 0},
    {"h3abab6", nullptr, 0, 0, 0, 0},
    {"h3abab7", nullptr, 0, 0, 0, 0},
    {"h3abab8", nullptr, 0, 0, 0, 0},
    {"h3abab9", nullptr, 0, 0, 0, 0},
    {"h3abdb1", nullptr, 0, 0, 0, 0},
    {"h3abdb2", nullptr, 0, 0, 0, 0},
    {"h3abdb3", nullptr, 0, 0, 0, 0},
    {"h3abdb4", "h3abdb4b", 0, 0, 0, 0},
    {"h3abdb5", nullptr, 0, 0, 0, 0},
    {"h3abds1", nullptr, 0, 0, 0, 0},
    {"h3abds2", nullptr, 0, 0, 0, 0},
    {"h3abds3", nullptr, 0, 0, 0, 0},
    {"h3abds4", nullptr, 0, 0, 0, 0},
    {"h3abds5", nullptr, 0, 0, 0, 0},
    {"h3abfl1", nullptr, 0, 0, 0, 0},
    {"h3abfl2", nullptr, 0, 0, 0, 0},
    {"h3abfl3", nullptr, 0, 0, 0, 0},
    {"h3abfl4", nullptr, 0, 0, 0, 0},
    {"h3abfl5", nullptr, 0, 0, 0, 0},
    {"h3abfw1", nullptr, 0, 0, 0, 0},
    {"h3abfw2", nullptr, 0, 0, 0, 0},
    {"h3abfw3", nullptr, 0, 0, 0, 0},
    {"h3abfw4", nullptr, 0, 0, 0, 0},
    {"h3abfw5", nullptr, 0, 0, 0, 0},
    {"h3abpf1", nullptr, 0, 0, 0, 0},
    {"h3abpf2", nullptr, 0, 0, 0, 0},
    {"h3abpf3", nullptr, 0, 0, 0, 0},
    {"h3abpf4", nullptr, 0, 0, 0, 0},
    {"H3x2_HSa", nullptr, 0, 0, 0, 0},
    {"Evil2C", nullptr, 0, 0, 0, 0},
    {"H3x2_HSc", nullptr, 0, 0, 0, 0},
    {"H3x2_HSd", nullptr, 0, 0, 0, 0},
    {"H3x2_HSe", nullptr, 0, 0, 0, 0},
    {"H3x2_BBa", nullptr, 0, 0, 0, 0},
    {"H3x2_BBb", nullptr, 0, 0, 0, 0},
    {"H3x2_BBc", nullptr, 0, 0, 0, 0},
    {"H3x2_BBd", nullptr, 0, 0, 0, 0},
    {"H3x2_BBe", nullptr, 0, 0, 0, 0},
    {"H3x2_BBf", nullptr, 0, 0, 0, 0},
    {"H3x2_NBa", nullptr, 0, 0, 0, 0},
    {"H3x2_NBb", nullptr, 0, 0, 0, 0},
    {"H3x2_NBc", nullptr, 0, 0, 0, 0},
    {"H3x2_NBd", nullptr, 0, 0, 0, 0},
    {"H3x2_NBe", nullptr, 0, 0, 0, 0},
    {"H3x2_ELa", nullptr, 0, 0, 0, 0},
    {"H3x2_ELb", nullptr, 0, 0, 0, 0},
    {"H3x2_ELc", nullptr, 0, 0, 0, 0},
    {"H3x2_ELd", nullptr, 0, 0, 0, 0},
    {"H3x2_ELe", nullptr, 0, 0, 0, 0},
    {"H3x2_RNa", nullptr, 0, 0, 0, 0},
    {"H3x2_RNb", nullptr, 0, 0, 0, 0},
    {"H3x2_RNc", nullptr, 0, 0, 0, 0},
    {"H3x2_RNd", nullptr, 0, 0, 0, 0},
    {"H3x2_RNe1", "H3x2_RNe2", 0, 0, 0, 0},
    {"H3x2_UAa", nullptr, 0, 0, 0, 0},
    {"H3x2_UAb", nullptr, 0, 0, 0, 0},
    {"H3x2_UAc", nullptr, 0, 0, 0, 0},
    {"H3x2_UAd", nullptr, 0, 0, 0, 0},
    {"H3x2_UAe", nullptr, 0, 0, 0, 0},
    {"H3x2_UAf", nullptr, 0, 0, 0, 0},
    {"H3x2_UAg", nullptr, 0, 0, 0, 0},
    {"H3x2_UAh", nullptr, 0, 0, 0, 0},
    {"H3x2_UAi", nullptr, 0, 0, 0, 0},
    {"H3x2_UAj", nullptr, 0, 0, 0, 0},
    {"H3x2_UAk", nullptr, 0, 0, 0, 0},
    {"H3x2_UAl", nullptr, 0, 0, 0, 0},
    {"H3x2_UAm", nullptr, 1, 0, 0, 0},
    {"H3x2_SPa", nullptr, 0, 0, 0, 0},
    {"H3x2_SPb", nullptr, 0, 0, 0, 0},
    {"H3x2_SPc", nullptr, 0, 0, 0, 0},
    {"H3x2_SPd", nullptr, 0, 0, 0, 0},
    {"H3x2_SPe", nullptr, 0, 0, 0, 0},
}};

// SMACKTRACKS, SMACKPRELOADALL / BINKNOSKIP and the archive open flags the game passes.
namespace {
constexpr uint32_t kSmackTracks = 0xfe000, kSmackPreloadAll = 0x200, kBinkNoSkip = 0x400000;
constexpr int32_t kMessageKeyDown = 1, kMessageLeftDown = 8, kMessageRightDown = 0x20, kKeyF4 = 0x3e;
}  // namespace

bool VideoPlayer::UseSmacker(int32_t id) const {
    const VideoDescriptor& d = kVideoDescriptorTable[size_t(id)];
    // UI.HiRezCore: `xor eax, eax` where the setting is read (ENG 0x5975f5, 0x597888): the Smacker version always.
    return !d.useBink || !g_.binkVideo || g_.hdScreens ||
           (id == kVideoStateGated && g_.videoGameState != 2 && g_.videoGameState != 3);
}

// videoSoundOnOff GOG 0x5971b0: either player open: the sounds serviced (the argument is not used).
void VideoPlayer::SoundOnOff(int32_t on) {
    (void)on;
    if (s_.smack.smack || s_.smack.smack2)
        host_.ServiceSounds();
    else if (s_.bink.bink || s_.bink.bink2)
        host_.ServiceSounds();
}

// videoRealignBuffers GOG 0x5971f0 (after a mode change): both Smacker tracks onto the screen bitmap again with the
// pixel format's buffer flag; Bink's surface type and screen pointer, pitch and height again.
void VideoPlayer::RealignBuffers() {
    s_.smack.bufferFlags = BufferFlags();
    if (s_.smack.smack)
        api_.SmackToBuffer(s_.smack.smack, uint32_t(s_.smack.x), uint32_t(s_.smack.y), uint32_t(g_.screenPitch),
                           uint32_t(g_.screenHeight), ScreenMap(0, 0), s_.smack.bufferFlags);
    if (s_.smack.smack2)
        api_.SmackToBuffer(s_.smack.smack2, uint32_t(s_.smack.x), uint32_t(s_.smack.y), uint32_t(g_.screenPitch),
                           uint32_t(g_.screenHeight), ScreenMap(0, 0), s_.smack.bufferFlags);
    s_.surfaceType = api_.BinkDDSurfaceType(g_.ddsBack);
    s_.bink.screen = ScreenMap(s_.bink.x, s_.bink.y);
    s_.bink.pitch = g_.screenPitch;
    s_.bink.height = g_.screenHeight;
}

// SmackManager::playSmacker (inlined in videoPlay): the video opened without auto-draw (advancing), centred in the
// given box (a negative extent: the video's own; the centring is unsigned), drawn until it ends or is aborted, then
// closed; an abort of a fading video fades the screen out, else the box is updated. 1 = played to the end.
int32_t VideoPlayer::PlaySmacker(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h) {
    *g_.playSounds = 1;
    int32_t vw = w, vh = h;
    uint8_t result;
    OpenSmacker(id, x, y, vw, vh, 0, false, true);
    if (!s_.smack.smack) {
        result = 0;
    } else {
        host_.HidePointer();
        const SmackView v = api_.Smack(s_.smack.smack);
        if (vw < 0) vw = int32_t(v.width);
        if (vh < 0) vh = int32_t(v.height);
        s_.smack.x = int32_t(uint32_t(x) + ((uint32_t(vw) - v.width) >> 1));
        s_.smack.y = int32_t(uint32_t(y) + ((uint32_t(vh) - v.height) >> 1));
        const int32_t px = s_.smack.x, py = s_.smack.y;
        api_.SmackToBuffer(s_.smack.smack, uint32_t(s_.smack.x), uint32_t(s_.smack.y), uint32_t(g_.screenPitch),
                           uint32_t(g_.screenHeight), ScreenMap(0, 0), s_.smack.bufferFlags);
        bool aborted = false;
        host_.FlushInput();
        while (s_.smack.smack) {
            host_.PollSound();
            host_.ProcessWindowsMessage();
            const VideoEvent e = host_.GetEvent();
            if ((e.id == kMessageKeyDown && e.codeX != kKeyF4) || e.id == kMessageLeftDown || e.id == kMessageRightDown) {
                if (!g_.firstTimeThrough) {
                    aborted = true;
                    break;
                }
            }
            if (NeedsUpdate()) DrawRects();
        }
        CloseSmacker();
        if (aborted && kVideoDescriptorTable[size_t(id)].fadeOnAbort)
            host_.FadeScreen(1, 4, 0);
        else
            host_.UpdateScreen(px, py, vw, vh);
        host_.ShowPointer(false);
        result = aborted ? 0 : 1;
    }
    s_.smack.paused = 0;
    s_.playingSmacker = 0;
    return result;
}

// videoPlay GOG 0x5972d0: the blocking player of the id's library.
int32_t VideoPlayer::Play(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h) {
    if (id >= kVideoFirstTabled) {
        if (!Tabled(id)) return -1;
        if (UseSmacker(id)) return PlaySmacker(id, x, y, w, h);
    }
    return PlayBink(id, x, y, w, h);
}

// videoOpen GOG 0x597570: the id's library opens it (the non-blocking player). false: an id past the table.
bool VideoPlayer::Open(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h, int32_t loop, bool autoDraw,
                       bool advance) {
    if (id >= kVideoFirstTabled) {
        if (!Tabled(id)) return false;
        if (UseSmacker(id)) return OpenSmacker(id, x, y, w, h, loop, autoDraw, advance);
    }
    return OpenBink(id, x, y, w, h, loop, autoDraw);
}

// videoClose GOG 0x5975f0: every pause undone, the sounds serviced, both players closed.
void VideoPlayer::Close() {
    while (s_.pauseCount != 0) Resume();
    host_.ServiceSounds();
    CloseSmacker();
    CloseBink();
}

// videoNextFrame GOG 0x5976e0 (from the sound poll): each open, unpaused player's frame pump, not re-entered.
void VideoPlayer::NextFrame() {
    if (s_.insideNextFrame) return;
    s_.insideNextFrame = 1;
    if ((s_.smack.smack || s_.smack.smack2) && !s_.smack.paused) NextSmackerFrame();
    if ((s_.bink.bink || s_.bink.bink2) && !s_.bink.paused) NextBinkFrame();
    s_.insideNextFrame = 0;
}

// videoDrawCurrentFrame GOG 0x597740.
void VideoPlayer::DrawCurrentFrame() {
    if ((s_.smack.smack || s_.smack.smack2) && !s_.smack.paused) DrawSmackerFrame();
    if ((s_.bink.bink || s_.bink.bink2) && !s_.bink.paused) DrawCurrentBinkFrame();
}

// videoPause GOG 0x5977a0: the first pause marks both players paused (Bink's tracks BinkPause'd).
void VideoPlayer::Pause() {
    if (++s_.pauseCount > 1) return;
    if (s_.smack.smack || s_.smack.smack2) s_.smack.paused = 1;
    if (s_.bink.bink) {
        s_.bink.paused = 1;
        api_.BinkPause(s_.bink.bink, 1);
    }
    if (s_.bink.bink2) {
        s_.bink.paused = 1;
        api_.BinkPause(s_.bink.bink2, 1);
    }
    SoundOnOff(0);
}

// videoResume GOG 0x597850: the last resume unpauses.
void VideoPlayer::Resume() {
    if (!s_.pauseCount || --s_.pauseCount) return;
    if (s_.smack.smack || s_.smack.smack2) s_.smack.paused = 0;
    if (s_.bink.bink) {
        s_.bink.paused = 0;
        api_.BinkPause(s_.bink.bink, 0);
    }
    if (s_.bink.bink2) {
        s_.bink.paused = 0;
        api_.BinkPause(s_.bink.bink2, 0);
    }
    SoundOnOff(1);
}

// videoRestart GOG 0x597900: both players back to their first frame (SmackManager::restartSmacker inlined).
void VideoPlayer::Restart() {
    if (s_.smack.smack) {
        api_.SmackGoto(s_.smack.smack, 1);
        api_.SmackDoFrame(s_.smack.smack);
    }
    RestartBink();
}

// videoNeedsUpdate GOG 0x597930.
bool VideoPlayer::NeedsUpdate() const {
    if (s_.smack.smack || s_.smack.smack2) return s_.smackNeedsUpdate && !s_.smack.paused;
    if (s_.bink.bink || s_.bink.bink2) return s_.binkNeedsUpdate && !s_.bink.paused;
    return false;
}

// videoPlaying GOG 0x597990.
bool VideoPlayer::Playing() const {
    if ((s_.smack.smack || s_.smack.smack2) && !s_.smack.paused) return true;
    if ((s_.bink.bink || s_.bink.bink2) && !s_.bink.paused) return true;
    return false;
}

// videoDrawRects GOG 0x5979d0: the decoded frame's dirty rectangles merged into one screen update (the merge keeps the
// Smacker rects as signed ints and compares signed - JGE 0x597a5b / 0x597a6a, JLE 0x597a7d / 0x597a96, CV-F02 - with
// the sums wrapping, and moves x / y before the extents as the original does); Bink's id 0x1d
// blits the whole back surface instead. Both "needs update" flags cleared.
void VideoPlayer::DrawRects() {
    if ((s_.smack.smack || s_.smack.smack2) && !s_.smack.paused) {
        const VideoHandle smk = s_.smack.smack ? s_.smack.smack : s_.smack.smack2;
        api_.SmackToBufferRect(smk, s_.smack.bufferFlags);
        SmackView v = api_.Smack(smk);
        int32_t w = int32_t(v.lastRectW), h = int32_t(v.lastRectH), x = int32_t(v.lastRectX), y = int32_t(v.lastRectY);
        while (api_.SmackToBufferRect(smk, s_.smack.bufferFlags)) {
            v = api_.Smack(smk);
            auto sum = [](uint32_t a, int32_t b) { return int32_t(a + uint32_t(b)); };  // 32-bit wrap
            if (int32_t(v.lastRectX) < x) x = int32_t(v.lastRectX);
            if (int32_t(v.lastRectY) < y) y = int32_t(v.lastRectY);
            if (sum(v.lastRectW, int32_t(v.lastRectX)) > sum(uint32_t(w), x))
                w = int32_t(v.lastRectW + v.lastRectX - uint32_t(x));
            if (sum(v.lastRectH, int32_t(v.lastRectY)) > sum(uint32_t(h), y))
                h = int32_t(v.lastRectH + v.lastRectY - uint32_t(y));
        }
        host_.UpdateScreen(x, y, w, h);
    } else if ((s_.bink.bink || s_.bink.bink2) && !s_.bink.paused) {
        const VideoHandle bnk = s_.bink.bink ? s_.bink.bink : s_.bink.bink2;
        if (s_.bink.id != kVideoOverlayBlit) {
            api_.BinkGetRects(bnk, uint32_t(s_.surfaceType));
            const BinkView v = api_.Bink(bnk);
            int32_t w = v.rects[0].width, h = v.rects[0].height, x = v.rects[0].left, y = v.rects[0].top;
            for (int32_t i = 1; i < v.numRects; ++i) {
                // FrameRects has 8 entries; NumRects past them reads the BINK fields after the array.
                const BinkRect& r = v.rects[size_t(i < 8 ? i : 7)];
                if (r.left < x) x = r.left;
                if (r.top < y) y = r.top;
                if (r.width + r.left > w + x) w = r.width + r.left - x;
                if (r.height + r.top > h + y) h = r.height + r.top - y;
            }
            host_.UpdateScreen(s_.bink.x + x, s_.bink.y + y, w, h);
        } else {
            const BinkView v = api_.Bink(bnk);
            if (!host_.BlitBackToPrimary(v.width, v.height)) return;
        }
    }
    s_.binkNeedsUpdate = 0;
    s_.smackNeedsUpdate = 0;
}

// videoShutDown GOG 0x597c70: both players closed, the three archive files closed.
void VideoPlayer::ShutDown() {
    CloseSmacker();
    CloseBink();
    host_.CloseVideoArchives();
}

// SmackManager::setPixelFormat GOG 0x598a40: each mask's shift (its trailing zero bits) and width (the bits above).
void VideoPlayer::SetPixelFormat(uint32_t red, uint32_t green, uint32_t blue) {
    auto split = [](uint32_t mask, int32_t& shift, int32_t& bits) {
        shift = 0;
        while (!(mask & 1) && mask) {
            ++shift;
            mask >>= 1;
        }
        bits = 0;
        while (mask) {
            ++bits;
            mask >>= 1;
        }
    };
    split(red, s_.redShift, s_.redBits);
    split(green, s_.greenShift, s_.greenBits);
    split(blue, s_.blueShift, s_.blueBits);
}

// openSmackerVideo GOG 0x598af0: the Smacker sound flag (sound on and audible), any video closed, MMX on; the record
// reset; the audio-only track first (its sound volume, onto the screen), then the video track (descriptor smackNum's
// preload flag - never written, so descriptor 0's), its extent (non-positive: the video's), loop, position, volume,
// onto the screen (the audio track again); playing. A missing track closes everything (videoClose). false: an id
// past the table.
bool VideoPlayer::OpenSmacker(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h, int32_t loop, bool autoDraw,
                              bool advance) {
    if (!Tabled(id)) return false;
    s_.smackSound = !g_.noSound && g_.soundDriver && g_.soundVolume ? 1 : 0;
    // GOG inlines videoClose here, with videoResume and its sound switch:
    // covers: videoSoundOnOff GOG 0x5971b0 via Close -> Resume -> SoundOnOff
    Close();
    api_.SmackUseMmx(1);
    const uint32_t trackMask = s_.smackSound ? kSmackTracks : 0;
    const uint32_t videoMode = kVideoDescriptorTable[s_.smackNum].noFrameSkip ? kSmackPreloadAll : 0;
    s_.smack.id = id;
    s_.smack.paused = 0;
    s_.smack.smack2 = 0;
    s_.smack.bufferFlags = BufferFlags();
    s_.smack.advance = advance ? 1 : 0;
    const VideoDescriptor& d = kVideoDescriptorTable[size_t(id)];
    const uint32_t volume = uint32_t(3640 * g_.soundVolume);
    if (d.audioStem) {
        // openSmackerTrack GOG 0x598790 (h3/res/vid's lookup and SmackOpen: the api's).
        s_.smack.smack2 = api_.OpenSmackerTrack(d.audioStem, trackMask, kSmackPreloadAll);
        if (!s_.smack.smack2) {
            Close();
            return true;
        }
        api_.SmackVolumePan(s_.smack.smack2, kSmackTracks, volume, 0x8000);
        api_.SmackToBuffer(s_.smack.smack2, uint32_t(x), uint32_t(y), uint32_t(g_.screenPitch),
                           uint32_t(g_.screenHeight), ScreenMap(0, 0), s_.smack.bufferFlags);
    }
    s_.smack.smack = api_.OpenSmackerTrack(d.stem, trackMask, videoMode);
    if (!s_.smack.smack) {
        Close();
        return true;
    }
    s_.smackUpdateScreen = autoDraw ? 1 : 0;
    const SmackView v = api_.Smack(s_.smack.smack);
    if (w <= 0) w = int32_t(v.width);
    if (h <= 0) h = int32_t(v.height);
    s_.smack.w = w;
    s_.smack.h = h;
    s_.smack.loop = loop;
    s_.smack.x = x;
    s_.smack.y = y;
    api_.SmackVolumePan(s_.smack.smack, kSmackTracks, volume, 0x8000);
    api_.SmackToBuffer(s_.smack.smack, uint32_t(x), uint32_t(y), uint32_t(g_.screenPitch), uint32_t(g_.screenHeight),
                       ScreenMap(0, 0), s_.smack.bufferFlags);
    if (s_.smack.smack2)
        api_.SmackToBuffer(s_.smack.smack2, uint32_t(x), uint32_t(y), uint32_t(g_.screenPitch),
                           uint32_t(g_.screenHeight), ScreenMap(0, 0), s_.smack.bufferFlags);
    s_.playingSmacker = 1;
    return true;
}

// SmackManager::drawSmackerFrame GOG 0x598e80.
void VideoPlayer::DrawSmackerFrame() {
    if (s_.smack.smack && s_.playingSmacker && !s_.smack.paused) api_.SmackDoFrame(s_.smack.smack);
}

// nextSmackerFrame GOG 0x598eb0: the next frame when it is due (and advancing): decoded; before the last frame the
// next one; at the end a looping video with two tracks switches to the second (fades as its descriptor says), a
// single looping track wraps, a non-looping video closes (fade out or the whole screen updated). Auto-draw: the rects.
void VideoPlayer::NextSmackerFrame() {
    const VideoHandle smk = s_.smack.smack ? s_.smack.smack : s_.smack.smack2;
    s_.smackNeedsUpdate = smk && s_.playingSmacker && !api_.SmackWait(smk) && s_.smack.advance;
    if (!s_.smackNeedsUpdate || s_.smack.paused) return;
    api_.SmackDoFrame(smk);
    const SmackView v = api_.Smack(smk);
    if (v.frameNum < v.frames - 1) {
        api_.SmackNextFrame(smk);
    } else if (s_.smack.loop) {
        if (s_.smack.smack && s_.smack.smack2) {
            const VideoDescriptor& d = kVideoDescriptorTable[size_t(s_.smack.id)];
            if (d.fadeOnAbort) host_.FadeScreen(1, 4, 0);
            host_.ServiceSounds();
            api_.SmackClose(s_.smack.smack);
            s_.smack.smack = 0;
            if (d.fadeInSecond) {
                api_.SmackDoFrame(s_.smack.smack2);
                host_.FadeScreen(0, 4, 0);
            }
        } else {
            api_.SmackNextFrame(smk);
        }
    } else {
        CloseSmacker();
        if (kVideoDescriptorTable[size_t(s_.smack.id)].fadeOnAbort)
            host_.FadeScreen(1, 4, 0);
        else
            host_.UpdateWholeScreen();
        return;
    }
    if (s_.smackUpdateScreen) DrawRects();
}

// closeSmacker GOG 0x599050.
void VideoPlayer::CloseSmacker() {
    if (s_.smack.smack) api_.SmackClose(s_.smack.smack);
    if (s_.smack.smack2) api_.SmackClose(s_.smack.smack2);
    s_.smack.smack2 = 0;
    s_.smack.smack = 0;
    s_.smack.paused = 0;
    s_.playingSmacker = 0;
    s_.smackNeedsUpdate = 0;
}

// gotoSmackerFrame GOG 0x5990a0.
void VideoPlayer::GotoSmackerFrame(uint32_t frame) {
    if (s_.smack.smack && s_.playingSmacker) api_.SmackGoto(s_.smack.smack, frame);
}

// BinkManager::openBink GOG 0x44d830: the Bink sound flag, any video closed, the back surface's type; the audio-only
// track (no-skip), then the video track (the descriptor's no-skip flag); its extent (non-positive: the video's),
// loop, position, the screen pointer at the position, pitch and height; active. A missing track: closeBink only.
bool VideoPlayer::OpenBink(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h, int32_t loop, bool useDirtyRects) {
    if (!Tabled(id)) return false;
    s_.binkSound = !g_.noSound && g_.soundDriver && g_.soundVolume ? 1 : 0;
    Close();
    s_.surfaceType = api_.BinkDDSurfaceType(g_.ddsBack);
    s_.bink.id = id;
    s_.bink.paused = 0;
    const VideoDescriptor& d = kVideoDescriptorTable[size_t(id)];
    if (d.audioStem) {
        // BinkManager::getBinkFilePtr GOG 0x44d5a0 (h3/res/vid's lookup and BinkOpen: the api's).
        s_.bink.bink2 = api_.GetBinkFilePtr(d.audioStem, kBinkNoSkip);
        if (!s_.bink.bink2) {
            CloseBink();
            return true;
        }
    }
    s_.bink.bink = api_.GetBinkFilePtr(d.stem, d.noFrameSkip ? kBinkNoSkip : 0);
    if (!s_.bink.bink) {
        CloseBink();
        return true;
    }
    s_.binkUpdateScreen = useDirtyRects ? 1 : 0;
    const BinkView v = api_.Bink(s_.bink.bink);
    if (w <= 0) w = int32_t(v.width);
    if (h <= 0) h = int32_t(v.height);
    s_.bink.loop = loop;
    s_.bink.x = x;
    s_.bink.y = y;
    s_.bink.w = w;
    s_.bink.h = h;
    s_.bink.screen = ScreenMap(x, y);
    s_.bink.pitch = g_.screenPitch;
    s_.bink.height = g_.screenHeight;
    s_.playingBinkActive = 1;
    return true;
}

// BinkManager::drawCurrentBinkFrame GOG 0x44d9e0: the active track's frame (decoded first when at frame 1) copied
// to the screen.
void VideoPlayer::DrawCurrentBinkFrame() {
    VideoHandle b = 0;
    if (s_.bink.bink && s_.playingBinkActive)
        b = s_.bink.bink;
    else if (s_.bink.bink2 && s_.playingBinkActive)
        b = s_.bink.bink2;
    if (!b) return;
    if (api_.Bink(b).frameNum == 1) api_.BinkDoFrame(b);
    api_.BinkCopyToBuffer(b, s_.bink.screen, s_.bink.pitch, uint32_t(s_.bink.height), 0, 0, uint32_t(s_.surfaceType));
}

// BinkManager::restartBink GOG 0x44da50.
void VideoPlayer::RestartBink() {
    if (!s_.bink.bink) return;
    api_.BinkGoto(s_.bink.bink, 1, 1);
    api_.BinkDoFrame(s_.bink.bink);
    api_.BinkCopyToBuffer(s_.bink.bink, s_.bink.screen, s_.bink.pitch, uint32_t(s_.bink.height), 0, 0,
                          uint32_t(s_.surfaceType));
}

// BinkManager::nextBinkFrame GOG 0x44daa0: as nextSmackerFrame; the frame is copied to the screen after decoding; the
// end is FrameNum == Frames; a finished video's summary is read first; the close updates 800 x 600.
void VideoPlayer::NextBinkFrame() {
    VideoHandle video = s_.bink.bink ? s_.bink.bink : s_.bink.bink2;
    s_.binkNeedsUpdate = video && s_.playingBinkActive && !api_.BinkWait(video);
    if (!s_.binkNeedsUpdate || s_.bink.paused) return;
    api_.BinkDoFrame(video);
    api_.BinkCopyToBuffer(video, s_.bink.screen, s_.bink.pitch, uint32_t(s_.bink.height), 0, 0, uint32_t(s_.surfaceType));
    const BinkView v = api_.Bink(video);
    if (v.frameNum == v.frames) {
        if (s_.bink.loop) {
            if (s_.bink.bink && s_.bink.bink2) {
                const VideoDescriptor& d = kVideoDescriptorTable[size_t(s_.bink.id)];
                if (d.fadeOnAbort) host_.FadeScreen(1, 4, 0);
                host_.ServiceSounds();
                api_.BinkClose(s_.bink.bink);
                s_.bink.bink = 0;
                video = s_.bink.bink2;
                if (d.fadeInSecond) {
                    api_.BinkDoFrame(video);
                    api_.BinkCopyToBuffer(video, s_.bink.screen, s_.bink.pitch, uint32_t(s_.bink.height), 0, 0,
                                          uint32_t(s_.surfaceType));
                    host_.FadeScreen(0, 4, 0);
                }
            } else {
                api_.BinkNextFrame(video);
            }
        } else {
            api_.BinkGetSummary(video);
            CloseBink();
            if (kVideoDescriptorTable[size_t(s_.bink.id)].fadeOnAbort)
                host_.FadeScreen(1, 4, 0);
            else
                host_.UpdateScreen(0, 0, 800, 600);
            return;
        }
    } else {
        api_.BinkNextFrame(video);
    }
    if (s_.binkUpdateScreen) DrawRects();
}

// BinkManager::closeBink GOG 0x44dcc0: each track paused and closed.
void VideoPlayer::CloseBink() {
    if (s_.bink.bink) {
        api_.BinkPause(s_.bink.bink, 1);
        api_.BinkClose(s_.bink.bink);
    }
    if (s_.bink.bink2) {
        api_.BinkPause(s_.bink.bink2, 1);
        api_.BinkClose(s_.bink.bink2);
    }
    s_.bink.bink2 = 0;
    s_.bink.bink = 0;
    s_.bink.paused = 0;
    s_.playingBinkActive = 0;
    s_.binkNeedsUpdate = 0;
}

// BinkManager::playBink GOG 0x44dd20: as playSmacker; id 0x1d is drawn at 0, 0 at its own size; the others centred
// (unsigned) with the screen pointer moved there.
int32_t VideoPlayer::PlayBink(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h) {
    if (!Tabled(id)) return -1;
    *g_.playSounds = 1;
    int32_t vw = w, vh = h;
    uint8_t result;
    OpenBink(id, x, y, vw, vh, 0, false);
    if (!s_.bink.bink) {
        result = 0;
    } else {
        host_.HidePointer();
        const BinkView v = api_.Bink(s_.bink.bink);
        if (vw < 0) vw = int32_t(v.width);
        if (vh < 0) vh = int32_t(v.height);
        int32_t updateX, updateY;
        if (id != kVideoOverlayBlit) {
            s_.bink.x = int32_t(uint32_t(x) + ((uint32_t(vw) - v.width) >> 1));
            s_.bink.y = int32_t(uint32_t(y) + ((uint32_t(vh) - v.height) >> 1));
            updateX = s_.bink.x;
            updateY = s_.bink.y;
        } else {
            updateX = 0;
            updateY = 0;
            vw = int32_t(v.width);
            vh = int32_t(v.height);
        }
        s_.bink.screen = ScreenMap(s_.bink.x, s_.bink.y);
        bool aborted = false;
        host_.FlushInput();
        while (s_.bink.bink) {
            host_.PollSound();
            host_.ProcessWindowsMessage();
            const VideoEvent e = host_.GetEvent();
            if ((e.id == kMessageKeyDown && e.codeX != kKeyF4) || e.id == kMessageLeftDown || e.id == kMessageRightDown) {
                if (!g_.firstTimeThrough) {
                    aborted = true;
                    break;
                }
            }
            if (NeedsUpdate()) DrawRects();
        }
        CloseBink();
        if (aborted && kVideoDescriptorTable[size_t(id)].fadeOnAbort)
            host_.FadeScreen(1, 4, 0);
        else
            host_.UpdateScreen(updateX, updateY, vw, vh);
        host_.ShowPointer(false);
        result = aborted ? 0 : 1;
    }
    s_.bink.paused = 0;
    s_.playingBinkActive = 0;
    return result;
}

}  // namespace h3::av
