#pragma once
// The sound manager (homm3-decomp soundmgr.cpp; GOG addresses): which sample plays on which Miles handle and at which
// volume, the channel ranges, the pause/resume bookkeeping, the MP3 music stream's queue (waiting / current stream,
// loop count), its fade in / fade out steps and the resume positions of the non-looping tracks.
//
// Sound is not cloned (docs/handoff.md, the decision of 2026-10-26): every call the exe makes into the Miles
// Sound System (mss32.dll), Smacker and Bink's sound binding is reproduced 1:1 - which call, in which order, with which
// arguments - through MilesApi; the host plays the sound (the game's own mss32.dll, or our own mixer). Diff-tested by
// Diff_SoundManager (the image's mss32 imports trapped and recorded, the manager and its globals compared).
//
// Threads: the original starts processStopAndPlayMP3 / processMP3Stop / waitEndSampleThread with _beginthread; here
// the call is SoundHost::BeginThread and the host runs the thread entry (ProcessStopAndPlayMp3 and the others below)
// on a thread of its own or later on the same one. The critical sections (+0x90 sound call, +0xa8 MP3 change, +0xc0
// MP3 name change) only order the threads; they are the host's when it runs the entries concurrently.
#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace h3::res {
class SampleResource;
}

namespace h3::av {

// HDIGDRIVER / HSAMPLE / HSTREAM as mss32 returns them, or the x64 backend's own objects (0 = none): opaque and
// pointer-sized (x64 blocker N6); the same 32-bit type on x86, where the diff tests compare it with the original's.
using MilesHandle = uintptr_t;

constexpr int kSampleHandles = 14;   // soundManager::m_sampleHandles
constexpr int kSoundChannels = 4;    // g_soundChannels rows
constexpr int kResumePositions = 50; // g_mp3ResumePositions
constexpr int kStreamName = 260;     // g_currentStream / g_waitingStream

// AIL_sample_status / AIL_stream_status values the game compares against.
constexpr int32_t kSampleFree = 2, kSamplePlaying = 4, kSampleStopped = 8, kStreamPlaying = 4;

// The Miles Sound System calls the sound manager makes (the mss32.dll imports, stdcall in the original), plus the
// driver's DirectSound buffer and Smacker / Bink's Miles binding.
class MilesApi {
public:
    virtual ~MilesApi() = default;
    virtual void Startup() = 0;                                     // AIL_startup
    virtual void Shutdown() = 0;                                    // AIL_shutdown
    virtual int32_t SetPreference(uint32_t number, int32_t value) = 0;  // AIL_set_preference
    virtual int32_t GetPreference(uint32_t number) = 0;             // AIL_get_preference
    virtual void Hwnd() = 0;                                        // AIL_HWND (its result is not used)
    // AIL_waveOutOpen(&driver, 0, -1, format): 0 = opened, *driver set. format: the 16-byte PCMWAVEFORMAT.
    virtual int32_t WaveOutOpen(MilesHandle* driver, int32_t deviceId, const uint8_t* format) = 0;
    virtual void WaveOutClose(MilesHandle driver) = 0;             // AIL_waveOutClose
    // AIL_digital_configuration(driver, 0, 0, string): the device's description appended at string.
    virtual void DigitalConfiguration(MilesHandle driver, char* string) = 0;
    virtual MilesHandle AllocateSampleHandle(MilesHandle driver) = 0;  // AIL_allocate_sample_handle
    virtual void InitSample(MilesHandle s) = 0;                    // AIL_init_sample
    virtual void SetSampleFile(MilesHandle s, const void* file, int32_t block) = 0;  // AIL_set_sample_file
    virtual void SetSampleLoopCount(MilesHandle s, int32_t count) = 0;  // AIL_set_sample_loop_count
    virtual void SetSampleVolume(MilesHandle s, int32_t volume) = 0;    // AIL_set_sample_volume
    virtual void StartSample(MilesHandle s) = 0;                   // AIL_start_sample
    virtual void StopSample(MilesHandle s) = 0;                    // AIL_stop_sample
    virtual void ResumeSample(MilesHandle s) = 0;                  // AIL_resume_sample
    virtual void EndSample(MilesHandle s) = 0;                     // AIL_end_sample
    virtual int32_t SampleStatus(MilesHandle s) = 0;               // AIL_sample_status
    virtual int32_t SampleVolume(MilesHandle s) = 0;               // AIL_sample_volume
    virtual void Serve() = 0;                                      // AIL_serve
    virtual MilesHandle OpenStream(MilesHandle driver, const char* name, int32_t memory) = 0;  // AIL_open_stream
    virtual void CloseStream(MilesHandle s) = 0;                   // AIL_close_stream
    virtual void StartStream(MilesHandle s) = 0;                   // AIL_start_stream
    virtual void PauseStream(MilesHandle s, int32_t onoff) = 0;    // AIL_pause_stream
    virtual int32_t StreamStatus(MilesHandle s) = 0;               // AIL_stream_status
    virtual void SetStreamVolume(MilesHandle s, int32_t volume) = 0;  // AIL_set_stream_volume
    virtual int32_t StreamVolume(MilesHandle s) = 0;               // AIL_stream_volume
    virtual void SetStreamLoopCount(MilesHandle s, int32_t count) = 0;  // AIL_set_stream_loop_count
    virtual int32_t StreamPosition(MilesHandle s) = 0;             // AIL_stream_position
    virtual void SetStreamPosition(MilesHandle s, int32_t offset) = 0;  // AIL_set_stream_position
    virtual void ServiceStream(MilesHandle s, int32_t fillup) = 0;  // AIL_service_stream
    // The driver's DirectSound buffer (DIG_DRIVER +0xa8, lppdsb; 0 = none) and its IDirectSoundBuffer::SetVolume.
    virtual uintptr_t DriverBuffer(MilesHandle driver) = 0;
    virtual void SetBufferVolume(uintptr_t buffer, int32_t volume) = 0;
    virtual void SmackSoundUseMss(MilesHandle driver) = 0;         // SmackSoundUseMSS (smackw32)
    virtual void BinkSoundUseMiles(MilesHandle driver) = 0;        // BinkSetSoundSystem(BinkOpenMiles, driver)
};

enum class SoundThread { StopAndPlayMp3, Mp3Stop, WaitEndSample };

// The rest of the game as the sound manager uses it.
class SoundHost {
public:
    virtual ~SoundHost() = default;
    virtual void Sleep(uint32_t ms) = 0;                 // KERNEL32 Sleep
    virtual uint32_t Time() = 0;                         // GameTime::get GOG 0x4f82e0 (timeGetTime)
    virtual void ProcessWindowsMessage() = 0;            // process1WindowsMessage GOG 0x4f7fb0
    virtual void PollSound() = 0;                        // pollSound GOG 0x4ed490
    virtual int32_t Random(int32_t lo, int32_t hi) = 0;  // random GOG 0x50b230 (the game's generator)
    virtual void VideoShutDown() = 0;                    // videoShutDown GOG 0x597c70
    // _beginthread(entry, 0, arg): the host runs the entry (SoundManager::ProcessStopAndPlayMp3, ProcessMp3Stop,
    // WaitEndSampleThread with arg).
    virtual void BeginThread(SoundThread entry, void* arg) = 0;
    virtual res::SampleResource* GetSample(const char* name) = 0;  // ResourceManager::GetSample GOG 0x55c720
    virtual void DisposeSample(res::SampleResource* s) = 0;      // resource::dispose (vtable slot 1)
};

// The game's state the sound manager reads (and in two places writes).
struct SoundGame {
    int32_t soundVolume = 0;   // g_config.m_soundVolume 0x698764 (open sets 0 without a driver)
    int32_t musicVolume = 0;   // g_config.m_musicVolume 0x698760
    bool goSolo = false;       // g_goSolo 0x691209 (close clears it)
    bool shutDownDone = false; // g_shutDownDone 0x699608
    bool foregroundApp = true; // g_foregroundApp 0x6783d0
    int32_t combatStatus = 0;  // g_combatManager->m_status (+0x34)
    int32_t lastTerrain = 0;   // g_advManager->m_lastTerrain (+0x58)
};

struct SoundChannelRange {  // g_soundChannels 0x684ab8
    int32_t first, last, next;
};

struct Mp3ResumePosition {  // g_mp3ResumePositions 0x69fec0, 0x108 bytes each
    std::array<char, kStreamName> name{};
    int32_t position = 0;
};

// The sample pair loadPlaySample returns (SAMPLE2: the resource and its Miles handle).
struct Sample2 {
    res::SampleResource* resource = nullptr;
    MilesHandle playing = 0;
};
// launchSample's 12-byte packet for its wait thread.
struct LaunchedSample {
    Sample2 sample;
    int32_t maxTime = 0;
};

// soundManager (0xd8 bytes; baseManager +0..+0x37) and the sound globals of soundmgr.obj.
struct SoundState {
    // baseManager
    int32_t id = 0, priority = 0, status = 0;  // +0xc, +0x10, +0x34
    std::string mgrName;                       // +0x14 (32 bytes)
    // soundManager
    int32_t mssHandle = 0;                     // +0x38 (never written)
    MilesHandle ds = 0;                        // +0x3c: the digital driver
    int32_t samples = 0;                       // +0x40: the handles are allocated
    std::array<MilesHandle, kSampleHandles> sampleHandles{};  // +0x44
    int32_t sampleNum = 0;                     // +0x7c
    int8_t currentTerrainMusic = 0;            // +0x80 (open writes 0xff; receiveSaveGame restores it)
    int32_t playSounds = 0;                    // +0x84
    int32_t changeSounds = 0;                  // +0x88
    uint8_t mp3Playing = 0;                    // +0x8c
    // globals
    int32_t noSound = 0;                                     // g_noSound 0x699290
    std::array<int16_t, kSampleHandles> driverState{};       // g_ailDriverState 0x69fea0: each slot's volume
    std::array<int32_t, kSampleHandles> wasPlaying{};        // g_sampleWasPlaying 0x6a3258
    MilesHandle mp3Stream = 0;                               // g_mp3Stream 0x69fe78
    std::array<char, kStreamName> currentStream{};           // g_currentStream 0x6a3290
    std::array<char, kStreamName> waitingStream{};           // g_waitingStream 0x6a3394
    int32_t currentLoop = 0, waitingLoop = 0;                // 0x69fe90, 0x69fe9c
    std::array<SoundChannelRange, kSoundChannels> channels{{{0, 1, 0}, {1, 2, 1}, {2, 6, 2}, {6, 14, 6}}};  // 0x684ab8
    int32_t sampleWorkerCount = 0;                           // g_sampleWorkerCount 0x6a3254
    std::array<Mp3ResumePosition, kResumePositions> resumePositions{};  // 0x69fec0
    int32_t resumePositionCount = 0;                         // 0x6a3498
    int32_t sampleRate = 44100, bitsPerSample = 16, outputChannels = 2;  // 0x684aa8..0x684ab0
    std::array<uint8_t, 16> waveFormat{};                    // g_soundWaveFormat 0x69fe80 (PCMWAVEFORMAT)
    int32_t skipDigitalDriverOpen = 0;                       // 0x698a28
};

class SoundManager {
public:
    SoundManager(SoundState& s, SoundGame& g, MilesApi& mss, SoundHost& host) : s_(s), g_(g), mss_(mss), host_(host) {}

    // soundManager::soundManager GOG 0x599760 (with the base's constructor: the manager fields cleared).
    void Construct();
    int32_t Open(int32_t newPriority);   // soundManager::open GOG 0x5997d0
    void Close();                        // soundManager::close GOG 0x599a90
    void ResumeSamples();                // GOG 0x599b90
    void PauseSamples();                 // GOG 0x599c40
    void StopAllSamples(int32_t stopMusicToo);  // GOG 0x599d90
    void StopSample(MilesHandle sample);        // GOG 0x599e80
    void WaitSample(MilesHandle sample, int32_t time);  // GOG 0x599ec0
    void ModifySample(MilesHandle sample, int16_t function, int32_t value);  // GOG 0x599f40
    int32_t GetSampleInfo(MilesHandle sample, int16_t operation);  // GOG 0x59a030
    void AdjustSoundVolumes();           // GOG 0x59a0c0
    // GOG 0x59a1b0 / GOG 0x5994b0: false when the music id comes from data the original reads past its table (a
    // terrain past 11: mutable globals).
    bool AdjustMusicVolumes();
    bool SetMusicVolume();
    int32_t ConvertVolume(int32_t value, int32_t type) const;  // GOG 0x5996c0
    void SwitchAmbientMusic(int32_t musicFileId);    // GOG 0x59a1e0
    MilesHandle MemorySample(res::SampleResource* sample);  // GOG 0x59a210
    int32_t MusicPlaying() const;                     // GOG 0x59a3f0
    void ServiceSounds();                             // GOG 0x59a7d0
    void ResumeStream();                              // GOG 0x59ac00
    void StartMp3(const char* filename, int32_t loopCount, uint8_t stopSamples);  // GOG 0x59acb0
    void StopMp3();                                   // GOG 0x59b010
    void ThreadStopMp3();                             // GOG 0x59b080

    // The thread entries.
    void ProcessMp3Stop();          // processMP3Stop GOG 0x59a830
    void ProcessStopAndPlayMp3();   // processStopAndPlayMP3 GOG 0x59a840
    void WaitEndSampleThread(LaunchedSample* launched);  // waitEndSampleThread GOG 0x59a6b0 (frees the packet)

    // The free functions over g_soundManager.
    void ClearMemSample(Sample2 s);                    // clearMemSample GOG 0x59a410
    Sample2 LoadPlaySample(const char* name);          // loadPlaySample GOG 0x59a470
    void WaitEndSample(Sample2 s, int32_t milliWait);  // waitEndSample GOG 0x59a4c0
    void LaunchSample(const char* name, int32_t maxTime, int32_t channel);  // launchSample GOG 0x59a590
    // The computer's turn music (game.cpp): startAITheme GOG 0x4c6f40 ("AITheme<random(1, 3) - 1>", no loop, the
    // samples stopped); game::turnOnAIMusic GOG 0x4c6f80 (the theme, then m_playSounds 0: the computer's turn is
    // silent); game::turnOffAIMusic GOG 0x4c6fd0 (m_playSounds 1).
    void StartAiTheme();
    void TurnOnAiMusic();
    void TurnOffAiMusic();

    // HD.Option.AsyncSounds: a sample resource about to be released (the host's DisposeSample; H3WavFile's vftable +4
    // as HD hooks it): a "battle*" one moves the battle music state from 1 to 2.
    void NoteSampleRelease(const char* name);

    SoundState& State() { return s_; }

private:
    bool SoundOn() const { return !s_.noSound && s_.ds && (s_.playSounds || g_.goSolo); }
    bool IsPast(uint32_t deadline) { return int32_t(host_.Time() - deadline) >= 0; }

    SoundState& s_;
    SoundGame& g_;
    MilesApi& mss_;
    SoundHost& host_;
};

// HD.Option.AsyncSounds' battle music state (HD_SOD.dll 0x01116b30, process-wide): 0 none, 1 a "battle*" sample was
// launched by loadPlaySample, 2 one was released since (its waiter thread's end). Set to 0 again only by HD's
// combatManager::main hook (HdStartsCombatMusic).
enum : int32_t { kBattleMusicNone = 0, kBattleMusicLaunched = 1, kBattleMusicReleased = 2 };
int32_t& HdBattleMusicState();
// HD's combatManager::main hook (HD.UI.HiRezCore, 0x01021590) on every message: the opening sample was released (2):
// the state 0 and, with the quick combat setting off, startMP3("combat%02d" with HD's own rand 1..4, 0, 1). true: start.
bool HdStartsCombatMusic(int32_t quickCombat);
// combatManager::open's call 0x462c65 (startMP3 of the combat music) as HD hooks it (0x01036500): skipped while the
// option is on and the state is 1.
bool HdSkipCombatMusic();

// The terrain music names (g_terrainMusic 0x684ae8, by music id - 2) and the terrain's music id (g_terrainMusicIds
// 0x678330 with the three zero bytes after it: rock and the two ids past it play nothing).
extern const std::array<const char*, 9> kTerrainMusic;
extern const std::array<uint8_t, 12> kTerrainMusicIds;
// g_terrainMusicIds[terrain] as the original reads it unchecked: the table for 0..11, else the .data around it
// (game::TerrainMusicPastByte). nullopt: a run-time global there, or past the modelled span.
std::optional<uint8_t> TerrainMusicAt(int32_t terrain);

}  // namespace h3::av
