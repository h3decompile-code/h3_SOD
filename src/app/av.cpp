// h3_game's sound and video playback host (av.h).
#include "app/av.h"

#include <cstdlib>

#include "app/app.h"
#include "app/win.h"
#include <mmsystem.h>
#include "h3/res/loader.h"

namespace app {

namespace {
constexpr int16_t kInfoPlaying = 4;
// button::select's click sample fields (button.cpp: memVolume 0x40, memLooping 1, memCindex 3).
constexpr int32_t kClickVolume = 0x40, kClickLooping = 1, kClickChannel = 3;
}  // namespace

Av::Av(App& app) : app_(app), mainThread_(std::this_thread::get_id()) {}

Av::~Av() { Stop(); }

bool Av::Start() {
    if (started_) return true;
    if (const char* t = std::getenv("H3_AV_TRACE")) trace = t[0] == '1';
    mainThread_ = std::this_thread::get_id();
    const GameData& d = app_.data;
    // The disc's video archive (slot 0, loadAnimHeaders' getDriveArchivePath): GOG has no disc; the mod line reads a
    // stand-in when the install has one (h3/res/vid.h, VideoSet::DiscFallbackPath), for a CD install's campaign videos.
    if (!d.early.videos.Slot(0).IsOpen()) {
        const std::string disc = h3::res::VideoSet::DiscFallbackPath(d.gameDir);
        if (!disc.empty() && app_.data.early.videos.OpenDisc(disc)) report += "disc video archive " + disc + "; ";
    }
    if (!d.early.sounds.Slot(0).IsOpen()) {
        const std::string disc = h3::res::SoundSet::DiscFallbackPath(d.gameDir);
        if (!disc.empty() && app_.data.early.sounds.OpenDisc(disc)) report += "disc sound archive " + disc + "; ";
    }
    libs_.Load(d.gameDir, report);
    mss_ = std::make_unique<AvMiles>(libs_, d.gameDir);
    video_ = std::make_unique<AvVideo>(libs_, d.early.videos, d.gameDir, d.rc.mode);
    video_->serviceSounds = [this] { ServiceSounds(); };
    sound_ = std::make_unique<h3::av::SoundManager>(soundState_, soundGame_, *mss_, *this);
    player_ = std::make_unique<h3::av::VideoPlayer>(videoState_, videoGame_, *video_, *this);
    // soundManager::soundManager (initMainClasses), then soundManager::open(-1) in WinMain. Without mss32 the manager
    // runs as the original's g_noSound does (nothing opened).
    soundState_.noSound = libs_.HasMiles() ? 0 : 1;
    sound_->Construct();
    SyncIn();
    sound_->Open(-1);
    // open sets the sound volume to 0 without a driver (g_config.m_soundVolume).
    if (!soundState_.noSound && !soundState_.ds) app_.data.early.startup.prefs.config.soundVolume = 0;
    if (const char* m = std::getenv("H3_AV_MUTE")) mute = mute || m[0] == '1';
    if (mute && soundState_.ds) libs_.SetMasterVolume(soundState_.ds, 0);
    ScreenRebuilt();
    // The screen is RGB565 (SmackManager::setPixelFormat with the primary surface's masks).
    player_->SetPixelFormat(0xf800, 0x07e0, 0x001f);
    started_ = libs_.HasMiles() || libs_.HasSmacker() || libs_.HasBink();
    // (The logic's sink is App::gameSound, which records each request and forwards it here.)
    report += std::string("sound driver ") + (soundState_.ds ? "open" : "none") + ", " +
              std::to_string(soundState_.sampleNum) + " sample handles, " + std::to_string(soundState_.sampleRate) +
              " Hz; video " + (libs_.HasSmacker() ? "smacker " : "") + (libs_.HasBink() ? "bink" : "") +
              (mute && soundState_.ds ? "; muted (master volume " +
                                            std::to_string(libs_.MasterVolume(soundState_.ds)) + ")"
                                      : "");
    return started_;
}

// A 32-bit screen: the video api writes 32-bit pixels, whatever SetPixelFormat says (HD.True32 does so too).
void Av::ScreenRebuilt() {
    if (!video_) return;
    video_->deep = app_.platform.Buffer().Deep();
    videoGame_.pixelBytes = app_.platform.Buffer().PixelBytes();
    if (app_.wm && app_.wm->screen && player_) {
        // The old buffer is gone. The place is one of the canvas the video was opened on, not of the one in use at the moment.
        const h3::ui::WindowManager::CanvasScope canvas(app_.wm.get(), videoCanvas_);
        SyncIn();
        player_->RealignBuffers();
    }
    SyncIn();
}

void Av::Stop() {
    if (!sound_) return;
    if (started_) {
        // shutDown: g_shutDownDone first (the threads leave their fades), then soundManager::close.
        soundGame_.shutDownDone = true;
        for (int waits = 0; waits < 40 && threads_.load() > 0; ++waits) ::Sleep(50);
        SyncIn();
        sound_->Close();
        Service();
    }
    started_ = false;
    player_.reset();
    sound_.reset();
    video_.reset();
    mss_.reset();
    libs_.Unload();
}

void Av::SyncIn() {
    soundState_.playSounds = app_.playSounds;  // the App's soundManager::m_playSounds (its writers set that one)
    const h3::game::Config& c = app_.data.early.startup.prefs.config;
    soundGame_.soundVolume = c.soundVolume;
    soundGame_.musicVolume = c.musicVolume;
    soundGame_.goSolo = app_.goSolo;
    soundGame_.combatStatus = combatStatus ? combatStatus() : (app_.battle ? 1 : 0);
    soundGame_.lastTerrain = lastTerrain ? lastTerrain() : 0;
    videoGame_.noSound = soundState_.noSound;
    videoGame_.soundDriver = soundState_.ds;
    videoGame_.playSounds = &soundState_.playSounds;
    videoGame_.soundVolume = c.soundVolume;
    videoGame_.binkVideo = c.binkVideo;
    videoGame_.hdScreens = h3::ui::Layout().hd;
    videoGame_.videoGameState = app_.lobby.videoGameState;
    videoGame_.firstTimeThrough = app_.data.early.startup.prefs.firstTimeThrough;
    videoGame_.ddsBack = 0;
    h3::ui::Bitmap16& canvas = app_.wm && app_.wm->screen ? *app_.wm->screen : app_.platform.Buffer();  // in use
    videoGame_.screenData = reinterpret_cast<h3::av::ScreenAddress>(canvas.Bytes(0, 0));
    videoGame_.screenPitch = canvas.Pitch();
    videoGame_.screenHeight = canvas.Height();
}

// --- the sound manager ---

void Av::Trace(const std::string& line) {
    if (trace) app_.Log("av " + std::to_string(timeGetTime() % 1000000) + ": " + line);
}
std::string Av::Status() {
    std::string s = "stream " + std::string(soundState_.currentStream.data()) + " handle " +
                    std::to_string(soundState_.mp3Stream);
    if (soundState_.mp3Stream)
        s += " status " + std::to_string(mss_->StreamStatus(soundState_.mp3Stream)) + " position " +
             std::to_string(mss_->StreamPosition(soundState_.mp3Stream)) + " volume " +
             std::to_string(mss_->StreamVolume(soundState_.mp3Stream));
    int playing = 0;
    for (int i = 0; i < soundState_.sampleNum; ++i)
        if (mss_->SampleStatus(soundState_.sampleHandles[size_t(i)]) == h3::av::kSamplePlaying) ++playing;
    s += "; samples playing " + std::to_string(playing) + "; playSounds " + std::to_string(soundState_.playSounds);
    if (player_ && (videoState_.smack.smack || videoState_.bink.bink || videoState_.smack.smack2 || videoState_.bink.bink2)) {
        const h3::av::VideoHandle sm = videoState_.smack.smack ? videoState_.smack.smack : videoState_.smack.smack2;
        const h3::av::VideoHandle bk = videoState_.bink.bink ? videoState_.bink.bink : videoState_.bink.bink2;
        if (sm) s += "; smacker id " + std::to_string(videoState_.smack.id) + " frame " +
                     std::to_string(video_->Smack(sm).frameNum) + "/" + std::to_string(video_->Smack(sm).frames);
        if (bk) s += "; bink id " + std::to_string(videoState_.bink.id) + " frame " +
                     std::to_string(video_->Bink(bk).frameNum) + "/" + std::to_string(video_->Bink(bk).frames) +
                     " paused " + std::to_string(videoState_.bink.paused) + " pauses " +
                     std::to_string(videoState_.pauseCount);
    }
    return s;
}

std::string Av::Plays() { return StreamStatus() == h3::av::kStreamPlaying ? LastPlayed() : std::string(); }

void Av::StartMp3(const char* name, int32_t loopCount, bool stopSamples) {
    if (!started_ || !name) return;
    Trace(std::string("startMP3 ") + name + " loop " + std::to_string(loopCount));
    SyncIn();
    sound_->StartMp3(name, loopCount, stopSamples ? 1 : 0);
}
void Av::StopMp3() {
    if (!started_) return;
    sound_->StopMp3();
}
void Av::ResumeStream() {
    if (!started_) return;
    sound_->ResumeStream();
}
void Av::SetForeground(bool on) { soundGame_.foregroundApp = on; }
void Av::PauseSamples() {
    if (started_) sound_->PauseSamples();
}
void Av::ResumeSamples() {
    if (started_) sound_->ResumeSamples();
}
void Av::StopAllSamples(bool stopMusicToo) {
    if (!started_) return;
    sound_->StopAllSamples(stopMusicToo ? 1 : 0);
}
void Av::SwitchAmbientMusic(int32_t musicFileId) {
    if (!started_) return;
    SyncIn();
    sound_->SwitchAmbientMusic(musicFileId);
}
void Av::AdjustTerrainMusic() {
    if (!started_) return;
    const int32_t t = lastTerrain ? lastTerrain() : 0;
    const std::optional<uint8_t> id = h3::av::TerrainMusicAt(t);  // the .data around the table too (ADV-F33)
    if (!id) return;
    SwitchAmbientMusic(*id);
}
void Av::WaitMusicEnd(bool done) {
    if (!started_) return;
    int32_t status;
    do {
        sound_->ServiceSounds();
        ::Sleep(100);
        status = mss_->StreamStatus(soundState_.mp3Stream);
    } while (soundState_.mp3Stream && !done && status == h3::av::kStreamPlaying);
}
int32_t Av::StreamStatus() {
    if (!started_ || !soundState_.mp3Stream) return 0;
    return mss_->StreamStatus(soundState_.mp3Stream);
}
void Av::LaunchSample(const char* name, int32_t maxTime, int32_t channel) {
    if (!started_) return;
    Trace(std::string("launchSample ") + (name ? name : "") + " channel " + std::to_string(channel));
    SyncIn();
    sound_->LaunchSample(name, maxTime, channel);
}
h3::av::Sample2 Av::LoadPlaySample(const char* name) {
    if (!started_) return {};
    Trace(std::string("loadPlaySample ") + (name ? name : ""));
    SyncIn();
    return sound_->LoadPlaySample(name);
}
void Av::WaitEndSample(h3::av::Sample2 s, int32_t milliWait) {
    if (!started_) return;
    Trace("waitEndSample");
    sound_->WaitEndSample(s, milliWait);
    Trace("waitEndSample done");
}
void Av::ClearMemSample(h3::av::Sample2 s) {
    if (!started_) return;
    sound_->ClearMemSample(s);
}
h3::av::MilesHandle Av::MemorySample(h3::res::SampleResource* sample) {
    if (!started_) return 0;
    SyncIn();
    const h3::av::MilesHandle h = sound_->MemorySample(sample);
    if (sample) Trace(std::string("memorySample ") + sample->Name() + " volume " + std::to_string(sample->param1) +
                      " loop " + std::to_string(sample->param2) + " -> " + std::to_string(h));
    return h;
}
void Av::StopSample(h3::av::MilesHandle sample) {
    if (started_) sound_->StopSample(sample);
}
void Av::ModifySample(h3::av::MilesHandle sample, int16_t function, int32_t value) {
    if (!started_) return;
    SyncIn();
    sound_->ModifySample(sample, function, value);
}
void Av::WaitSample(h3::av::MilesHandle sample, int32_t time) {
    if (started_) sound_->WaitSample(sample, time);
}
int32_t Av::SampleInfo(h3::av::MilesHandle sample, int16_t operation) {
    return started_ ? sound_->GetSampleInfo(sample, operation) : 0;
}
void Av::AdjustMusicVolumes() {
    if (!started_) return;
    SyncIn();
    if (!sound_->AdjustMusicVolumes()) app_.Log("soundManager::setMusicVolume: a terrain past the music table");
}
void Av::AdjustSoundVolumes() {
    if (!started_) return;
    SyncIn();
    sound_->AdjustSoundVolumes();
}
void Av::ClickSound() {
    h3::res::SampleResource* click = app_.data.early.clickSample;
    if (!started_ || !click) return;
    SyncIn();
    const int32_t saved = soundState_.playSounds;
    soundState_.playSounds = 1;
    click->param1 = kClickVolume;
    click->param2 = kClickLooping;
    click->param0 = kClickChannel;
    const h3::av::MilesHandle h = sound_->MemorySample(click);
    soundState_.playSounds = saved;
    Trace("click " + std::to_string(h));
}
// startAITheme's startMP3: "AITheme%d" of the drawn random(1, 3) - 1, no loop, the samples stopped.
void Av::PlayAiTheme(int32_t drawn) {
    if (!started_) return;
    const std::string name = "AITheme" + std::to_string(drawn - 1);
    StartMp3(name.c_str(), 0, true);
}
int32_t Av::LoadPlaySampleHandle(const char* name) {
    const h3::av::Sample2 s = LoadPlaySample(name);
    if (!s.resource) return -1;
    for (size_t i = 0; i < heldSamples_.size(); ++i)
        if (!heldSamples_[i].resource) {
            heldSamples_[i] = s;
            return int32_t(i);
        }
    heldSamples_.push_back(s);
    return int32_t(heldSamples_.size() - 1);
}
void Av::WaitEndSampleHandle(int32_t handle, int32_t milliWait) {
    if (handle < 0 || size_t(handle) >= heldSamples_.size()) return;
    const h3::av::Sample2 s = heldSamples_[size_t(handle)];
    heldSamples_[size_t(handle)] = {};
    WaitEndSample(s, milliWait);
}
void Av::ClearSampleHandle(int32_t handle) {
    if (handle < 0 || size_t(handle) >= heldSamples_.size()) return;
    const h3::av::Sample2 s = heldSamples_[size_t(handle)];
    heldSamples_[size_t(handle)] = {};
    ClearMemSample(s);
}
void Av::SetPlaySounds(int32_t on) {
    if (started_) soundState_.playSounds = on;
}

h3::res::SampleResource* Av::GetSample(const char* name) {
    if (!OnMainThread()) return nullptr;  // the resource cache is the main thread's (never asked from a thread)
    return h3::res::LoadSample(app_.data.rc, name);
}
void Av::DisposeSample(h3::res::SampleResource* s) {
    if (!s) return;
    if (!OnMainThread()) {
        std::lock_guard<std::mutex> lock(disposeMutex_);
        disposeQueue_.push_back(s);
        return;
    }
    if (sound_) sound_->NoteSampleRelease(s->Name());  // HD.Option.AsyncSounds: H3WavFile's vftable +4 as HD hooks it
    s->Release(*app_.data.rc.cache);
}
void Av::Service() {
    if (trace && started_ && timeGetTime() - lastStatus >= 1700) {
        lastStatus = timeGetTime();
        Trace(Status());
    }
    std::vector<h3::res::SampleResource*> q;
    {
        std::lock_guard<std::mutex> lock(disposeMutex_);
        q.swap(disposeQueue_);
    }
    for (h3::res::SampleResource* s : q) {
        if (sound_) sound_->NoteSampleRelease(s->Name());
        s->Release(*app_.data.rc.cache);
    }
}

// --- the video player ---

int32_t Av::VideoPlay(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h) {
    if (!VideoActive()) return 0;
    SyncIn();
    Trace("videoPlay " + std::to_string(id));
    video_->missingTrack.clear();
    const int32_t r = player_->Play(id, x, y, w, h);
    LogMissingTrack(id);
    Trace("videoPlay " + std::to_string(id) + " (" + video_->lastTrack + ") -> " + std::to_string(r));
    return r < 0 ? 0 : r;
}
void Av::VideoOpen(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h, int32_t loop, bool autoDraw, bool advance) {
    if (!VideoActive()) return;
    SyncIn();
    if (app_.wm) videoCanvas_ = app_.wm->CanvasInUse();
    video_->missingTrack.clear();
    if (!player_->Open(id, x, y, w, h, loop, autoDraw, advance)) app_.Log("videoOpen: id " + std::to_string(id) + " past the table");
    LogMissingTrack(id);
    Trace("videoOpen " + std::to_string(id) + " (" + video_->lastTrack + ") -> " + Status());
}
void Av::PreviewKeep(BinkState& row) {
    if (!VideoActive()) return;
    videoState_.bink.paused = 0;
    video_->BinkPause(videoState_.bink.bink, 0);
    row = videoState_.bink;
    videoState_.bink.bink = 0;
}
void Av::PreviewPlay(const BinkState& row) {
    if (!VideoActive()) return;
    videoState_.bink = row;
    videoState_.bink.paused = 0;
    video_->BinkPause(videoState_.bink.bink, 0);
    player_->RestartBink();
}
void Av::PreviewPause() {
    if (!VideoActive()) return;
    videoState_.bink.paused = 1;
    video_->BinkPause(videoState_.bink.bink, 1);
}
void Av::PreviewClose(BinkState& row) {
    if (!VideoActive() || !row.bink) return;
    videoState_.bink = row;
    player_->CloseBink();
    row = videoState_.bink;
}
// A video the game's archives do not have plays as nothing (the original's lookup finds no entry). Some installs ship
// a Video.vid without the campaign videos (a CD install: they were read from the disc's heroes3.vid; h3_game reads it
// only from a copy in the game folder, Av::Start): the log says so once per track.
void Av::LogMissingTrack(int32_t id) {
    const std::string& track = video_->missingTrack;
    if (track.empty() || !missingLogged_.insert(track).second) return;
    app_.Log("video " + std::to_string(id) + ": " + track +
             " is in none of the game's video archives (data\\Video.vid, data\\h3ab_ahd.vid, heroes3.vid in"
             " _HD3_Data\\CD Data\\heroes3\\data, _HD3_Data\\CD Data\\data or data): it does not play");
}
int32_t Av::CampaignVideoY() {
    if (campaignVideoY_ < 0) {
        const uint32_t h = VideoActive() ? video_->SmackerHeight("Credits") : 0;
        campaignVideoY_ = h && h < uint32_t(h3::ui::kScreenHeight) ? 370 : 0;
        Trace("Credits.smk height " + std::to_string(h) + ": the menu video at y " + std::to_string(campaignVideoY_));
    }
    return campaignVideoY_;
}
void Av::VideoClose() {
    if (VideoActive()) player_->Close();
}
void Av::VideoPause() {
    if (VideoActive()) player_->Pause();
}
void Av::VideoResume() {
    if (VideoActive()) player_->Resume();
}
void Av::VideoRestart() {
    if (VideoActive()) player_->Restart();
}
void Av::VideoNextFrame() {
    if (VideoActive()) player_->NextFrame();
}
void Av::VideoDrawCurrentFrame() {
    if (VideoActive()) player_->DrawCurrentFrame();
}
bool Av::VideoNeedsUpdate() { return VideoActive() && player_->NeedsUpdate(); }
bool Av::VideoPlaying() { return VideoActive() && player_->Playing(); }
void Av::VideoDrawRects() {
    if (VideoActive()) player_->DrawRects();
}

// --- SoundHost ---

void Av::Sleep(uint32_t ms) { ::Sleep(ms); }
uint32_t Av::Time() { return timeGetTime(); }
void Av::ProcessWindowsMessage() {
    if (OnMainThread()) app_.ProcessWindowsMessage();
}
void Av::PollSound() {
    if (OnMainThread()) app_.PollSound();
}
int32_t Av::Random(int32_t lo, int32_t hi) {
    return h3::Random::ForShow(app_.state.game.rng).Range(lo, hi);  // setMusicVolume, random GOG 0x50b230: the game's generator
}
void Av::VideoShutDown() {
    if (player_) player_->ShutDown();
}
// _beginthread: the entry on a thread of its own, as the original; the music threads one at a time.
void Av::BeginThread(h3::av::SoundThread entry, void* arg) {
    ++threads_;
    std::thread([this, entry, arg] {
        switch (entry) {
        case h3::av::SoundThread::StopAndPlayMp3: {
            std::lock_guard<std::mutex> lock(musicMutex_);
            sound_->ProcessStopAndPlayMp3();
            break;
        }
        case h3::av::SoundThread::Mp3Stop: {
            std::lock_guard<std::mutex> lock(musicMutex_);
            sound_->ProcessMp3Stop();
            break;
        }
        case h3::av::SoundThread::WaitEndSample:
            sound_->WaitEndSampleThread(static_cast<h3::av::LaunchedSample*>(arg));
            break;
        }
        --threads_;
    }).detach();
}

// --- VideoHost ---

void Av::ServiceSounds() {
    if (sound_) sound_->ServiceSounds();
}
void Av::UpdateWholeScreen() {
    if (app_.wm) app_.wm->UpdateSurface();
}
void Av::UpdateScreen(int32_t x, int32_t y, int32_t w, int32_t h) {
    if (app_.wm) app_.wm->UpdateScreen(x, y, w, h);
}
void Av::FadeScreen(int32_t inOut, int32_t speed, uint8_t expectFadeIn) {
    // heroWindowManager::fadeScreen GOG 0x602c50: the window manager's (WindowManager::FadeScreen, with its
    // mouseManager::hidePointer GOG 0x50d540 / mouseManager::showPointer GOG 0x50d5b0).
    if (app_.wm) app_.wm->FadeScreen(inOut, speed, expectFadeIn != 0);
}
void Av::HidePointer() { app_.HidePointer(); }
void Av::ShowPointer(bool force) { app_.ShowPointer(force); }
void Av::FlushInput() {
    if (app_.input) app_.input->Flush();
}
h3::av::VideoEvent Av::GetEvent() {
    h3::av::VideoEvent e;
    if (!app_.input) return e;
    const h3::ui::Message m = app_.input->GetEvent();
    e.id = m.id;
    e.codeX = m.codeX;
    return e;
}
// videoDrawRects' id 0x1d: the whole back surface to the primary; our back surface is the screen buffer.
bool Av::BlitBackToPrimary(uint32_t, uint32_t) {
    app_.platform.Present(0, 0, app_.platform.Width(), app_.platform.Height());
    return true;
}
void Av::CloseVideoArchives() {
    if (video_) video_->CloseArchives();
}

}  // namespace app
