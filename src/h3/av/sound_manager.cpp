// The sound manager (sound_manager.h). homm3-decomp soundmgr.cpp; GOG addresses.
#include "h3/av/sound_manager.h"

#include <cstdio>
#include <cstring>

#include "h3/game/town_past.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"
#include "h3/res/loader.h"

namespace h3::av {

const std::array<const char*, 9> kTerrainMusic = {"Water", "Grass", "Snow",  "Swamp",      "Lava",
                                                  "Sand",  "Dirt",  "Rough", "Underground"};
const std::array<uint8_t, 12> kTerrainMusicIds = {8, 7, 3, 4, 5, 9, 10, 6, 2, 0, 0, 0};

// HD.Option.AsyncSounds' battle music state (HD_SOD.dll 0x01116b30, process-wide).
int32_t& HdBattleMusicState() {
    static int32_t state = 0;
    return state;
}

namespace {
// HD.Option.AsyncSounds: HD's handlers in place of the sound waits.
bool AsyncSounds() { return mod::Current().hd.asyncSounds; }
// _strnicmp(name, "battle", 6) == 0: the battle-start samples battle%02d.wav.
bool IsBattleSample(const char* name) {
    static const char kBattle[] = "battle";
    for (int i = 0; i < 6; ++i) {
        const char c = name[i];
        const char lower = c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
        if (lower != kBattle[i]) return false;
    }
    return true;
}

constexpr int32_t kVolumeMusic = 101;  // convertVolume's music type (any other value: the sound volume)
constexpr int16_t kModifyVolume = 1, kModifyStart = 5, kModifyVolumeKeep = 100;
constexpr int16_t kInfoVolume = 1, kInfoPlaying = 4;

void CopyName(std::array<char, kStreamName>& to, const char* from) {
    // strcpy into a 260-byte buffer: the names the game passes are short (mp3 file stems).
    std::strncpy(to.data(), from, to.size() - 1);
    to.back() = 0;
}
}  // namespace

// soundManager::soundManager GOG 0x599760: status 0, the driver states cleared, samples / handles / count cleared,
// m_playSounds, m_ds and m_changeSounds 0, the three critical sections initialized (the host's), m_mp3Playing 0.
// Inlined here: baseManager::baseManager GOG 0x44d530 (the manager links; status, id and priority are SoundState's).
void SoundManager::Construct() {
    s_.mp3Playing = 0;
    s_.status = 0;
    s_.driverState.fill(0);
    s_.samples = 0;
    s_.sampleHandles.fill(0);
    s_.sampleNum = 0;
    s_.playSounds = 0;
    s_.ds = 0;
    s_.changeSounds = 0;
}

// soundManager::open GOG 0x5997d0: the Miles start-up, the wave-out driver (the "Emulated" device rejected once,
// halving the rate down to 11025 on failure while preference 15 is set), the primary buffer at full volume, Smacker's
// and Bink's sound bound to the driver; no driver: the sound volume 0. Then the twelve sample handles (the inlined
// initializeSamples: the last channel's range ends at their count), the manager's id 16, priority -1, active.
int32_t SoundManager::Open(int32_t newPriority) {
    (void)newPriority;
    s_.currentTerrainMusic = int8_t(-1);
    s_.samples = 0;
    s_.sampleHandles.fill(0);
    s_.sampleNum = 0;
    if (!s_.noSound) {
        mss_.Startup();
        if (!s_.skipDigitalDriverOpen && !s_.ds) {
            mss_.SetPreference(15, 0);
            mss_.SetPreference(33, 1);
            mss_.SetPreference(34, 100);
            MilesHandle driver = 0, result = 0;
            bool ready = false;
            while (s_.sampleRate >= 11025) {
                auto put16 = [&](int at, uint32_t v) { s_.waveFormat[size_t(at)] = uint8_t(v), s_.waveFormat[size_t(at + 1)] = uint8_t(v >> 8); };
                auto put32 = [&](int at, uint32_t v) { put16(at, v & 0xffff), put16(at + 2, v >> 16); };
                put16(0, 1);
                put16(2, uint32_t(s_.outputChannels));
                put32(4, uint32_t(s_.sampleRate));
                put32(8, uint32_t((s_.bitsPerSample / 8) * s_.outputChannels * s_.sampleRate));
                put16(12, uint32_t((s_.bitsPerSample / 8) * s_.outputChannels));
                put16(14, uint32_t(s_.bitsPerSample));
                mss_.Hwnd();
                if (mss_.WaveOutOpen(&driver, -1, s_.waveFormat.data()) == 0) {
                    char description[128] = "Device: ";
                    mss_.DigitalConfiguration(driver, description + std::strlen(description));
                    if (mss_.GetPreference(15) || !std::strstr(description, "Emulated")) {
                        result = driver;
                        ready = true;
                        break;
                    }
                    // An emulated device: closed and the preference set - twice (the original falls through into
                    // the failed open's fallback).
                    mss_.WaveOutClose(driver);
                    mss_.SetPreference(15, 1);
                    mss_.SetPreference(15, 1);
                    continue;
                }
                if (mss_.GetPreference(15)) {
                    s_.sampleRate /= 2;
                    if (s_.sampleRate >= 11025) continue;
                    if (s_.bitsPerSample == 8) {
                        s_.bitsPerSample = 8;
                        s_.sampleRate = 22050;
                    }
                    continue;
                }
                mss_.SetPreference(15, 1);
            }
            if (!ready) result = 0;
            s_.ds = result;
        }
        if (!s_.ds) {
            g_.soundVolume = 0;
        } else {
            if (const uintptr_t buffer = mss_.DriverBuffer(s_.ds)) mss_.SetBufferVolume(buffer, 0);
            mss_.SmackSoundUseMss(s_.ds);
            mss_.BinkSoundUseMiles(s_.ds);
        }
        s_.playSounds = 1;
        // Inlined here: soundManager::initializeSamples (twelve handles at most).
        if (!s_.noSound && s_.ds) {
            int count = 0;
            for (; count < 12; ++count) {
                s_.sampleHandles[size_t(count)] = mss_.AllocateSampleHandle(s_.ds);
                if (!s_.sampleHandles[size_t(count)]) break;
            }
            s_.sampleNum = count;
            s_.channels[kSoundChannels - 1].last = count;
        }
        s_.samples = 1;
    }
    s_.id = 16;
    s_.priority = -1;
    s_.status = 1;
    s_.mgrName = "soundManager";
    return 0;
}

// soundManager::close GOG 0x599a90: an active manager: sounds on, solo off, the video shut down; with sound, up to a
// second for the sample waiters, the stream paused and closed, every handle ended, Miles served and shut down; then
// inactive and no sound from now on.
void SoundManager::Close() {
    if (s_.status != 1) return;
    s_.playSounds = 1;
    g_.goSolo = false;
    host_.VideoShutDown();
    if (!s_.noSound) {
        for (int waits = 0; waits < 20 && s_.sampleWorkerCount > 0; ++waits) host_.Sleep(50);
        if (s_.mp3Stream) {
            mss_.PauseStream(s_.mp3Stream, 1);
            mss_.CloseStream(s_.mp3Stream);
            s_.mp3Stream = 0;
        }
        for (int i = 0; i < s_.sampleNum; ++i) mss_.EndSample(s_.sampleHandles[size_t(i)]);
        s_.samples = 0;
        mss_.Serve();
        host_.Sleep(1);
        mss_.Shutdown();
    }
    s_.status = 0;
    s_.noSound = 1;
}

// GOG 0x599b90 (AppWndProc's activation): the samples that played at the pause and are stopped (status 8) resume.
void SoundManager::ResumeSamples() {
    if (!SoundOn()) return;
    for (int i = 0; i < s_.sampleNum; ++i)
        if (s_.wasPlaying[size_t(i)] && mss_.SampleStatus(s_.sampleHandles[size_t(i)]) == kSampleStopped)
            mss_.ResumeSample(s_.sampleHandles[size_t(i)]);
    s_.wasPlaying.fill(0);
}

// GOG 0x599c40: each handle's "playing" remembered, the handle stopped; then the music stopped.
void SoundManager::PauseSamples() {
    if (!SoundOn()) return;
    for (int i = 0; i < s_.sampleNum; ++i) {
        s_.wasPlaying[size_t(i)] = GetSampleInfo(s_.sampleHandles[size_t(i)], kInfoPlaying);
        mss_.StopSample(s_.sampleHandles[size_t(i)]);
    }
    StopMp3();
}

// soundManager::stopAllSamples GOG 0x599d90.
void SoundManager::StopAllSamples(int32_t stopMusicToo) {
    if (!SoundOn()) return;
    s_.wasPlaying.fill(0);
    for (int i = 0; i < s_.sampleNum; ++i) mss_.EndSample(s_.sampleHandles[size_t(i)]);
    if (stopMusicToo) StopMp3();
}

// soundManager::stopSample GOG 0x599e80.
void SoundManager::StopSample(MilesHandle sample) {
    if (s_.noSound || !s_.ds || !sample) return;
    mss_.EndSample(sample);
}

// soundManager::waitSample GOG 0x599ec0: until the sample stops or the time (negative: 4 s) passes, the window
// messages and the sound polled.
void SoundManager::WaitSample(MilesHandle sample, int32_t time) {
    if (AsyncSounds()) return;  // HD: HiHook 0x59a1c0 -> 0x010364f0 (return 0; the original never runs)
    if (time < 0) time = 4000;
    const uint32_t deadline = host_.Time() + uint32_t(time);
    while (GetSampleInfo(sample, kInfoPlaying)) {
        if (IsPast(deadline)) return;
        host_.ProcessWindowsMessage();
        host_.PollSound();
    }
}

// soundManager::modifySample GOG 0x599f40: the operation runs once per allocated handle (the original's loop does
// it inside the search): 1 and 100 set the sample's volume (and, once the handle is found, its slot's volume);
// 5 starts it.
void SoundManager::ModifySample(MilesHandle sample, int16_t function, int32_t value) {
    if (!SoundOn() || !s_.samples) return;
    int found = -1;
    for (int i = 0; i < s_.sampleNum; ++i) {
        if (sample == s_.sampleHandles[size_t(i)]) found = i;
        switch (function) {
        case kModifyVolume:
        case kModifyVolumeKeep:
            mss_.SetSampleVolume(sample, ConvertVolume(value, 100));
            if (found >= 0) s_.driverState[size_t(found)] = int16_t(value);
            break;
        case kModifyStart: mss_.StartSample(sample); break;
        default: break;
        }
    }
}

// soundManager::getSampleInfo GOG 0x59a030: 1 the volume, 4 playing; else 0.
int32_t SoundManager::GetSampleInfo(MilesHandle sample, int16_t operation) {
    if (s_.noSound || !s_.ds || !sample) return 0;
    switch (operation) {
    case kInfoVolume: return mss_.SampleVolume(sample);
    case kInfoPlaying: return mss_.SampleStatus(sample) == kSamplePlaying ? 1 : 0;
    default: return 0;
    }
}

// soundManager::adjustSoundVolumes GOG 0x59a0c0: every handle but the first: with the sound on, a playing one gets its
// slot's volume again; sound off, volume 0.
void SoundManager::AdjustSoundVolumes() {
    if (!SoundOn()) return;
    for (int i = 1; i < s_.sampleNum; ++i) {
        const MilesHandle h = s_.sampleHandles[size_t(i)];
        if (g_.soundVolume) {
            if (GetSampleInfo(h, kInfoPlaying)) ModifySample(h, kModifyVolumeKeep, s_.driverState[size_t(i)]);
        } else {
            ModifySample(h, kModifyVolume, 0);
        }
    }
}

// soundManager::adjustMusicVolumes GOG 0x59a1b0.
bool SoundManager::AdjustMusicVolumes() {
    if (s_.noSound) return true;
    if (s_.playSounds == 0 && !g_.goSolo) return true;
    return SetMusicVolume();
}

// soundManager::setMusicVolume GOG 0x5994b0: music on: the open stream's volume (or, paused, the current stream
// requeued: resumeStream), else a random combat track in a battle, else the terrain's track; music off: stopMP3.
bool SoundManager::SetMusicVolume() {
    if (s_.noSound) return true;
    const int32_t vol = ConvertVolume(127, kVolumeMusic);
    if (vol != 0) {
        if (s_.mp3Stream) {
            if (s_.mp3Playing)
                mss_.SetStreamVolume(s_.mp3Stream, vol);
            else
                ResumeStream();
        } else if (g_.combatStatus) {
            char name[100];
            constexpr int kCombatThemes = 4;
            std::snprintf(name, sizeof name, "combat%02d",
                          mod::HdPlusInPlaceOf(&mod::Options::SodSp::combatObstacles)
                              ? mod::HdPlusStream().Range(1, kCombatThemes)
                              : host_.Random(1, kCombatThemes));
            StartMp3(name, 0, 1);
        } else {
            // g_terrainMusicIds[m_lastTerrain] unchecked: past the table (and its three zero bytes) the .data after
            // it (TerrainMusicAt; ADV-F33).
            const std::optional<uint8_t> id = TerrainMusicAt(g_.lastTerrain);
            if (!id) return false;
            SwitchAmbientMusic(*id);
        }
    } else {
        StopMp3();
    }
    return true;
}

// soundManager::convertVolume GOG 0x5996c0: a setting 1..10 scales the value by (setting + 1) / 10 (at least 1);
// any other setting 0; clamped to 0..127.
int32_t SoundManager::ConvertVolume(int32_t value, int32_t type) const {
    const int32_t setting = type == kVolumeMusic ? g_.musicVolume : g_.soundVolume;
    int32_t result = 0;
    if (setting >= 1 && setting <= 10) {
        result = (setting + 1) * value / 10;
        if (result < 1) result = 1;
    }
    if (result < 0) result = 0;
    if (result > 127) result = 127;
    return result;
}

// soundManager::switchAmbientMusic GOG 0x59a1e0: ids 2..10, the terrain tracks.
std::optional<uint8_t> TerrainMusicAt(int32_t terrain) {
    if (terrain >= 0 && terrain < int32_t(kTerrainMusicIds.size())) return kTerrainMusicIds[size_t(terrain)];
    return game::TerrainMusicPastByte(terrain);
}

void SoundManager::SwitchAmbientMusic(int32_t musicFileId) {
    if (musicFileId >= 2 && musicFileId <= 10) StartMp3(kTerrainMusic[size_t(musicFileId - 2)], 0, 0);
}

// soundManager::memorySample GOG 0x59a210: a free handle in the sample's channel range (none free: the range's next
// one in turn, stopped first), its slot's volume, the file, loop count and volume set, started; the handle into the
// sample and the sounds serviced. 0: sound off, no sample, no volume, a channel past the four (the original reads
// the table's neighbours there).
MilesHandle SoundManager::MemorySample(res::SampleResource* sample) {
    if (!SoundOn() || !g_.soundVolume || !sample || !s_.samples || !sample->param1) return 0;
    if (sample->param0 < 0 || sample->param0 >= kSoundChannels) return 0;
    SoundChannelRange& range = s_.channels[size_t(sample->param0)];
    int32_t slot = range.first;
    while (slot < range.last) {
        if (mss_.SampleStatus(s_.sampleHandles[size_t(slot)]) == kSampleFree) break;
        ++slot;
    }
    if (slot == range.last) {
        slot = range.next++;
        if (range.next >= range.last) slot = range.next = range.first;
        StopSample(s_.sampleHandles[size_t(slot)]);
    }
    const MilesHandle handle = s_.sampleHandles[size_t(slot)];
    s_.driverState[size_t(slot)] = int16_t(sample->param1);
    mss_.InitSample(handle);
    mss_.SetSampleFile(handle, sample->data.data(), 0);
    mss_.SetSampleLoopCount(handle, sample->param2);
    mss_.SetSampleVolume(handle, g_.soundVolume ? ConvertVolume(sample->param1, 100) : 0);
    mss_.StartSample(handle);
    sample->hsample = handle;
    ServiceSounds();
    return handle;
}

// soundManager::musicPlaying GOG 0x59a3f0.
int32_t SoundManager::MusicPlaying() const { return s_.noSound ? 0 : s_.mp3Playing; }

// soundManager::serviceSounds GOG 0x59a7d0: Miles served, the playing stream serviced (not during shut-down).
void SoundManager::ServiceSounds() {
    mss_.Serve();
    if (s_.mp3Stream && s_.mp3Playing && !g_.shutDownDone) mss_.ServiceStream(s_.mp3Stream, 1);
    host_.Sleep(1);
}

// soundManager::resumeStream GOG 0x59ac00: the current stream queued again and the player thread started.
void SoundManager::ResumeStream() {
    if (s_.currentStream[0] == 0 || g_.shutDownDone) return;
    s_.waitingStream = s_.currentStream;
    s_.waitingLoop = s_.currentLoop;
    mss_.Serve();
    if (g_.shutDownDone) return;
    host_.BeginThread(SoundThread::StopAndPlayMp3, nullptr);
}

// soundManager::startMP3 GOG 0x59acb0: the music on and not already waiting: the current track resumes unless it is
// playing (the samples stopped first on request, the music too); a new track is queued with its loop count (the
// samples stopped on request) and the player thread started.
// startAITheme GOG 0x4c6f40.
void SoundManager::StartAiTheme() {
    char name[40];
    std::snprintf(name, sizeof name, "AITheme%d", host_.Random(1, 3) - 1);
    StartMp3(name, 0, 1);
}

// game::turnOnAIMusic GOG 0x4c6f80.
void SoundManager::TurnOnAiMusic() {
    StartAiTheme();
    s_.playSounds = 0;
}

// game::turnOffAIMusic GOG 0x4c6fd0.
void SoundManager::TurnOffAiMusic() { s_.playSounds = 1; }

void SoundManager::StartMp3(const char* filename, int32_t loopCount, uint8_t stopSamples) {
    if (!SoundOn() || !g_.musicVolume) return;
    if (std::strcmp(filename, s_.waitingStream.data()) == 0) return;
    if (std::strcmp(filename, s_.currentStream.data()) == 0) {
        if (mss_.StreamStatus(s_.mp3Stream) == kStreamPlaying) return;
        if (stopSamples) StopAllSamples(1);
        ResumeStream();
        return;
    }
    CopyName(s_.waitingStream, filename);
    s_.waitingLoop = loopCount;
    if (stopSamples) StopAllSamples(0);
    mss_.Serve();
    host_.Sleep(1);
    if (g_.shutDownDone) return;
    host_.BeginThread(SoundThread::StopAndPlayMp3, nullptr);
}

// soundManager::stopMP3 GOG 0x59b010: a playing stream: Miles served, the stopper thread started.
void SoundManager::StopMp3() {
    if (s_.mp3Stream && mss_.StreamStatus(s_.mp3Stream) == kStreamPlaying) {
        mss_.Serve();
        host_.Sleep(5);
        if (!g_.shutDownDone) host_.BeginThread(SoundThread::Mp3Stop, nullptr);
    }
}

// soundManager::threadStopMP3 GOG 0x59b080: the playing stream's position remembered under the current name (a new
// record when the name is new: the original has no bound past its 50 records), a nine-step fade-out of 100 ms each
// (in floats, as the original's x87 code: single-precision stores of double-precision steps), the stream paused;
// not playing from now on.
void SoundManager::ThreadStopMp3() {
    if (s_.mp3Stream && s_.mp3Playing && !g_.shutDownDone) {
        int slot = 0;
        for (; slot < s_.resumePositionCount; ++slot) {
            if (std::strcmp(s_.resumePositions[size_t(slot)].name.data(), s_.currentStream.data()) == 0) {
                s_.resumePositions[size_t(slot)].position = mss_.StreamPosition(s_.mp3Stream);
                break;
            }
        }
        if (slot == s_.resumePositionCount && slot < kResumePositions) {
            s_.resumePositions[size_t(slot)].name = s_.currentStream;
            s_.resumePositions[size_t(slot)].position = mss_.StreamPosition(s_.mp3Stream);
            ++s_.resumePositionCount;
        }
        const float original = float(mss_.StreamVolume(s_.mp3Stream));
        if (original != 0.0f) {
            float current = original;
            for (int step = 1; step < 10 && !g_.shutDownDone; ++step) {
                current = float(double(current) - double(original) / 10.0);
                mss_.SetStreamVolume(s_.mp3Stream, int32_t(current));
                host_.Sleep(100);
            }
        }
        if (!g_.shutDownDone) mss_.PauseStream(s_.mp3Stream, 1);
    }
    s_.mp3Playing = 0;
}

// processMP3Stop GOG 0x59a830.
void SoundManager::ProcessMp3Stop() { ThreadStopMp3(); }

// processStopAndPlayMP3 GOG 0x59a840: a waiting track: the playing one stopped (threadStopMP3) and closed, the
// waiting one becomes current, "mp3\<name>.mp3" opened with the music volume; a looping track starts at full volume,
// a non-looping one at 0 from its remembered position and fades in over nine 100 ms steps.
void SoundManager::ProcessStopAndPlayMp3() {
    const int32_t volume = ConvertVolume(127, kVolumeMusic);
    if (!s_.waitingStream[0]) return;
    ThreadStopMp3();
    if (!g_.shutDownDone && s_.mp3Stream) mss_.CloseStream(s_.mp3Stream);
    s_.mp3Stream = 0;
    if (!s_.waitingStream[0]) return;
    s_.currentStream = s_.waitingStream;
    s_.currentLoop = s_.waitingLoop;
    char filename[100];
    std::snprintf(filename, sizeof filename, "mp3\\%s.mp3", s_.waitingStream.data());
    s_.waitingStream[0] = 0;
    if (!volume || g_.shutDownDone) return;
    s_.mp3Playing = 1;
    s_.mp3Stream = mss_.OpenStream(s_.ds, filename, 0);
    if (!s_.mp3Stream || g_.shutDownDone || !g_.foregroundApp) return;
    mss_.SetStreamVolume(s_.mp3Stream, s_.currentLoop ? volume : 0);
    mss_.SetStreamLoopCount(s_.mp3Stream, s_.currentLoop);
    mss_.ServiceStream(s_.mp3Stream, 1);
    if (!s_.currentLoop) {
        for (int slot = 0; slot < s_.resumePositionCount; ++slot) {
            if (std::strcmp(s_.resumePositions[size_t(slot)].name.data(), s_.currentStream.data()) == 0) {
                mss_.SetStreamPosition(s_.mp3Stream, s_.resumePositions[size_t(slot)].position);
                break;
            }
        }
    }
    if (!g_.shutDownDone) mss_.StartStream(s_.mp3Stream);
    if (!s_.currentLoop) {
        float current = 0.0f;
        for (int step = 1; step < 10 && !g_.shutDownDone; ++step) {
            current = float(double(float(volume)) / 10.0 + double(current));
            mss_.SetStreamVolume(s_.mp3Stream, int32_t(current));
            host_.Sleep(100);
        }
        if (!g_.shutDownDone) mss_.SetStreamVolume(s_.mp3Stream, volume);
    }
}

// waitEndSampleThread GOG 0x59a6b0: up to maxTime in 100 ms sleeps while the sample plays, then clearMemSample - inlined
// there (ENG 0x59aa9d calls the resource's vftable +4 itself), so HD's hook of clearMemSample does not see it: with
// HD.Option.AsyncSounds the launched sample is released here all the same, which starts the battle's music.
void SoundManager::WaitEndSampleThread(LaunchedSample* launched) {
    ++s_.sampleWorkerCount;
    int32_t elapsed = 0;
    if (launched->sample.playing && !g_.shutDownDone) {
        while (GetSampleInfo(launched->sample.playing, kInfoPlaying) && elapsed < launched->maxTime) {
            host_.Sleep(100);
            elapsed += 100;
            if (g_.shutDownDone) break;
        }
    }
    if (launched->sample.resource && !g_.shutDownDone) {
        StopSample(launched->sample.playing);
        host_.DisposeSample(launched->sample.resource);
    }
    delete launched;
    --s_.sampleWorkerCount;
}

// clearMemSample GOG 0x59a410: the sample stopped (stopSample inlined) and disposed.
void SoundManager::ClearMemSample(Sample2 s) {
    // HD: HiHook 0x59a710 -> 0x010364f0: nothing stopped or disposed.
    if (AsyncSounds()) return;
    if (!s.resource || g_.shutDownDone) return;
    StopSample(s.playing);
    host_.DisposeSample(s.resource);
}

// loadPlaySample GOG 0x59a470: the sample on channel 2, played.
Sample2 SoundManager::LoadPlaySample(const char* name) {
    if (AsyncSounds()) {
        // HD: HiHook 0x59a770 -> 0x010364a0 (the original never runs): a "battle*" name with the music volume's low
        // byte set (ENG 0x6987b0: g_config.m_musicVolume) marks the battle music state 1; then launchSample(name, -1, 3).
        // The caller gets no sample (eax is launchSample's leftover): it only passes it on to waitEndSample /
        // clearMemSample, which return at once too.
        if (name && IsBattleSample(name) && uint8_t(g_.musicVolume) != 0) HdBattleMusicState() = kBattleMusicLaunched;
        LaunchSample(name, -1, 3);
        return {};
    }
    if (!name) return {};
    res::SampleResource* loaded = host_.GetSample(name);  // ResourceManager::GetSample GOG 0x55c720
    if (!loaded) return {};
    loaded->param0 = 2;
    Sample2 played;
    played.resource = loaded;
    played.playing = MemorySample(loaded);
    return played;
}

// waitEndSample GOG 0x59a4c0: until the sample stops or the time (negative: 4 s) passes; then clearMemSample.
void SoundManager::WaitEndSample(Sample2 s, int32_t milliWait) {
    if (AsyncSounds()) return;  // HD: HiHook 0x59a7c0 -> 0x010364f0 (no wait, nothing cleared)
    if (milliWait < 0) milliWait = 4000;
    const uint32_t deadline = host_.Time() + uint32_t(milliWait);
    while (s.playing && GetSampleInfo(s.playing, kInfoPlaying)) {
        if (IsPast(deadline)) break;
        host_.ProcessWindowsMessage();
        host_.PollSound();
    }
    ClearMemSample(s);
}

// launchSample GOG 0x59a590: sound on: the sample on the channel, played, the sounds serviced and a waiter thread
// started for it (maxTime negative: 10 s).
void SoundManager::LaunchSample(const char* name, int32_t maxTime, int32_t channel) {
    if (!SoundOn() || !g_.soundVolume || !name) return;
    if (maxTime < 0) maxTime = 10000;
    auto* launched = new LaunchedSample;
    launched->sample.resource = host_.GetSample(name);
    launched->maxTime = maxTime;
    if (!launched->sample.resource) {
        delete launched;
        return;
    }
    launched->sample.resource->param0 = channel;
    launched->sample.playing = MemorySample(launched->sample.resource);
    ServiceSounds();
    if (!g_.shutDownDone)
        host_.BeginThread(SoundThread::WaitEndSample, launched);
    else
        delete launched;  // the original leaks it
}

// H3WavFile's vftable +4 (vEraseFromResourceManager) as HD hooks it (0x6416e4 -> 0x01036540): before the release, a
// "battle*" sample with the state set and the music volume's low byte set moves the state to 2.
void SoundManager::NoteSampleRelease(const char* name) {
    if (!AsyncSounds() || !name || HdBattleMusicState() == kBattleMusicNone || uint8_t(g_.musicVolume) == 0) return;
    if (IsBattleSample(name)) HdBattleMusicState() = kBattleMusicReleased;
}

bool HdStartsCombatMusic(int32_t quickCombat) {
    if (HdBattleMusicState() != kBattleMusicReleased) return false;
    HdBattleMusicState() = kBattleMusicNone;
    return quickCombat == 0;
}

bool HdSkipCombatMusic() { return mod::Current().hd.asyncSounds && HdBattleMusicState() == kBattleMusicLaunched; }

}  // namespace h3::av
