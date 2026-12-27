#pragma once
// h3_game's sound and video playback host. The ported sound manager (h3/av/sound_manager: which sample on which Miles
// handle, the MP3 queue with its fades and resume positions, the volumes) and video player (h3/av/video: which video
// with which library, the frame pump, the dirty rectangles, the blocking players) run here over the installed game's
// own mss32 / smackw32 / binkw32 (app/av_dlls.h, the x86 build) or over our own mixer and decoders (app/av_own.h, the
// x64 build). Sound and video are not cloned (the decision of 2026-10-26): the decisions are the ported code's, the
// playback is the DLLs' or ours.
//
// The host is what the original's soundManager object, its threads (_beginthread of processStopAndPlayMP3,
// processMP3Stop, waitEndSampleThread) and smackmgr / binkmanager's globals are in WinMain's process; App forwards
// its hooks (ScreenHost::StartMusic, the adventure's environment sounds, the battle's samples, the videos) here.
//
// Off (every call a no-op, the video calls answer "not played"): the headless mode (the end-to-end test), a hidden
// window unless --sound, --nosound, or (x86) a game folder without MSS32.DLL. Without SMACKW32 / BINKW32 (x86) or the
// video archive only the video is off. The tests never start it.
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#if H3_OWN_AV
#include "app/av_own.h"
#else
#include "app/av_dlls.h"
#endif
#include "h3/av/game_sound.h"
#include "h3/av/sound_manager.h"
#include "h3/av/video.h"

namespace h3::res {
class SampleResource;
}

namespace h3::ui {
enum class Canvas : uint8_t;
}

namespace app {

class App;

// The playback backend chosen at build time (x64 blocker N7): the game's DLLs on x86, our own code on x64 (or on x86
// with the CMake option H3_OWN_AV).
#if H3_OWN_AV
using AvLibs = OwnAvLibraries;
using AvMiles = OwnMilesApi;
using AvVideo = OwnVideoApi;
#else
using AvLibs = AvLibraries;
using AvMiles = MssApi;
using AvVideo = RadVideoApi;
#endif

class Av : public h3::av::SoundHost, public h3::av::VideoHost, public h3::av::GameSoundSink {
public:
    explicit Av(App& app);
    ~Av() override;
    Av(const Av&) = delete;
    Av& operator=(const Av&) = delete;

    // WinMain's soundManager::open(-1) (kb.cpp, after the fonts) with the libraries loaded first; the video player's
    // pixel format (RGB565). false: everything stays silent.
    bool Start();
    void ScreenRebuilt();  // the platform's buffer is another one; an open video goes on in it, at its place
    // shutDown's part: g_shutDownDone, the threads given a moment, soundManager::close (it shuts the video down).
    void Stop();
    bool SoundActive() const { return started_ && libs_.HasMiles() && soundState_.ds != 0; }
    bool VideoActive() const { return started_ && (libs_.HasSmacker() || libs_.HasBink()); }
    bool Started() const { return started_; }

    // --- the sound manager (h3/av/sound_manager.h), the prefs' volumes read first ---
    void StartMp3(const char* name, int32_t loopCount, bool stopSamples);
    void StopMp3();
    void ResumeStream();  // soundManager::resumeStream GOG 0x59ac00
    void SetForeground(bool on);  // g_foregroundApp of the threads that start a track
    void PauseSamples();   // soundManager::pauseSamples GOG 0x599c40
    void ResumeSamples();  // soundManager::resumeSamples GOG 0x599b90
    void StopAllSamples(bool stopMusicToo);
    void SwitchAmbientMusic(int32_t musicFileId);
    // switchAmbientMusic(g_terrainMusicIds[m_lastTerrain]) (the terrain's music again; nothing for a terrain past the
    // table: the original reads the globals after it).
    void AdjustTerrainMusic();
    // lostGame's end: until the stream stops playing unless `done` (serviceSounds, Sleep(100), AIL_stream_status).
    void WaitMusicEnd(bool done);
    // AIL_stream_status(g_mp3Stream) (0 without a stream or without the sound).
    int32_t StreamStatus();
    // SmackManager::g_playingSmack's m_smack2 (opened) and m_smack (still playing) (MapTextStruct::play).
    bool SmackOpened() const { return started_ && videoState_.smack.smack2 != 0; }
    bool SmackRunning() const { return started_ && videoState_.smack.smack != 0; }
    bool MusicPlaying() const { return started_ && sound_ && sound_->MusicPlaying() != 0; }  // GOG 0x59a3f0
    void LaunchSample(const char* name, int32_t maxTime, int32_t channel) override;
    h3::av::Sample2 LoadPlaySample(const char* name);
    void WaitEndSample(h3::av::Sample2 s, int32_t milliWait);
    void ClearMemSample(h3::av::Sample2 s);
    h3::av::MilesHandle MemorySample(h3::res::SampleResource* sample);
    void StopSample(h3::av::MilesHandle sample);
    void ModifySample(h3::av::MilesHandle sample, int16_t function, int32_t value);
    void WaitSample(h3::av::MilesHandle sample, int32_t time);
    int32_t SampleInfo(h3::av::MilesHandle sample, int16_t operation);
    void AdjustMusicVolumes();
    void AdjustSoundVolumes();
    // button::select's click (button::s_clickSample at volume 0x40, no loop, channel 3, m_playSounds forced on).
    void ClickSound();
    // startAITheme's playback with its drawn number (the logic draws it), game::turnOnAIMusic's m_playSounds 0,
    // game::turnOffAIMusic's 1 (h3/av/game_sound.h).
    void PlayAiTheme(int32_t drawn) override;
    void SetPlaySounds(int32_t on) override;
    // The logic's loadPlaySample / waitEndSample / clearMemSample (h3/av/game_sound.h): a handle into heldSamples_.
    int32_t LoadPlaySampleHandle(const char* name) override;
    void WaitEndSampleHandle(int32_t handle, int32_t milliWait) override;
    void ClearSampleHandle(int32_t handle) override;
    // The adventure manager's m_lastTerrain and the battle's status for setMusicVolume (set by those screens).
    std::function<int32_t()> lastTerrain;
    std::function<int32_t()> combatStatus;
    // A cached sample (ResourceManager::GetSample) and its release; the release from a sound thread is done on the
    // main thread later (the resource cache is not shared).
    h3::res::SampleResource* GetSample(const char* name) override;
    void DisposeSample(h3::res::SampleResource* s) override;

    // --- the video player (h3/av/video.h) ---
    int32_t VideoPlay(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h);  // 0 when not played
    void VideoOpen(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h, int32_t loop, bool autoDraw, bool advance);
    void VideoClose();
    void VideoPause();
    void VideoResume();
    void VideoRestart();
    void VideoNextFrame();  // process1WindowsMessage's videoNextFrame
    void VideoDrawCurrentFrame();
    bool VideoNeedsUpdate();
    bool VideoPlaying();
    void VideoDrawRects();
    const BinkSummary& Summary() const { return video_->summary; }
    // The campaign window's previews (TCampaignWindow's openPreview, destructor and handler) over BinkManager::
    // g_playingBink: a row's saved state is a copy of it (h3/ui/menu/campaign_window.h, CampaignHost).
    using BinkState = h3::av::VideoState::Bink;
    void PreviewKeep(BinkState& row);         // openPreview: unpaused, copied into the row, m_bink cleared
    void PreviewPlay(const BinkState& row);   // the hover: the row's state playing, unpaused, restartBink
    void PreviewPause();                      // m_paused 1, BinkPause(1)
    void PreviewClose(BinkState& row);        // the destructor: the row's state closed (closeBink) and written back
    bool PreviewNeedsUpdate() const { return VideoActive() && videoState_.binkNeedsUpdate; }  // BinkManager::g_needsUpdate
    const BinkState& PlayingBink() const { return videoState_.bink; }
    // openCampaignVideo's y (the main and game-type menus' animation, video 33). GOG Complete (the reference)
    // opens it at (0, 0, 800, 600): its Credits.smk fills the screen. SoD 3.2 (the English exe HD Mod runs, GOG
    // 0x4ee882's site at ENG 0x4eef02, and the Russian exe) passes y 370 at all seven sites: its Credits.smk is the
    // 556 x 100 strip of the walking dead in the menu picture's lower left. The data decide: a Credits track lower
    // than the screen is SoD's, opened where SoD's exe opens it.
    int32_t CampaignVideoY();

    // The main thread's turn (process1WindowsMessage): the releases queued by the sound threads.
    void Service();

    // --- SoundHost ---
    void Sleep(uint32_t ms) override;
    uint32_t Time() override;
    void ProcessWindowsMessage() override;
    void PollSound() override;
    int32_t Random(int32_t lo, int32_t hi) override;
    void VideoShutDown() override;
    void BeginThread(h3::av::SoundThread entry, void* arg) override;
    // --- VideoHost ---
    void ServiceSounds() override;
    void UpdateScreen(int32_t x, int32_t y, int32_t w, int32_t h) override;
    void UpdateWholeScreen() override;
    void FadeScreen(int32_t inOut, int32_t speed, uint8_t expectFadeIn) override;
    void HidePointer() override;
    void ShowPointer(bool force) override;
    void FlushInput() override;
    h3::av::VideoEvent GetEvent() override;
    bool BlitBackToPrimary(uint32_t width, uint32_t height) override;
    void CloseVideoArchives() override;

    std::string report;  // what Start found (the log)
    // H3_AV_TRACE=1: every music, sample and video call and, every 1.7 s, the stream's state into the log.
    bool trace = false;
    // Silent checks: the driver's master volume 0 (every sample, stream and video track still plays in the mixer,
    // with the game's own volumes; nothing reaches the device). Set before Start.
    bool mute = false;
    std::string Status();
    std::string Plays();  // the tune that is heard now, or nothing
    std::string LastPlayed() const { return soundState_.currentStream.data(); }
    void Trace(const std::string& line);
    uint32_t lastStatus = 0;

private:
    void SyncIn();  // the prefs' volumes and the game's state into the managers' views
    void LogMissingTrack(int32_t id);
    bool OnMainThread() const { return std::this_thread::get_id() == mainThread_; }

    App& app_;
    AvLibs libs_;
    std::unique_ptr<AvMiles> mss_;
    std::unique_ptr<AvVideo> video_;
    h3::av::SoundState soundState_;
    h3::av::SoundGame soundGame_;
    std::unique_ptr<h3::av::SoundManager> sound_;
    h3::av::VideoState videoState_;
    h3::ui::Canvas videoCanvas_{};  // the open video's place is one of this canvas
    h3::av::VideoGame videoGame_;
    std::unique_ptr<h3::av::VideoPlayer> player_;
    bool started_ = false;
    int32_t campaignVideoY_ = -1;
    std::set<std::string> missingLogged_;  // the tracks LogMissingTrack reported
    std::thread::id mainThread_;
    std::atomic<int> threads_{0};
    std::mutex musicMutex_;    // the music threads one at a time (the original's MP3 critical sections)
    std::mutex disposeMutex_;
    std::vector<h3::res::SampleResource*> disposeQueue_;
    std::vector<h3::av::Sample2> heldSamples_;
};

}  // namespace app
