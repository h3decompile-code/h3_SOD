#pragma once
// h3_game's own sound and video playback: the x64 build's backend (x64 blocker N7, decided 2026-11-30), which cannot
// load the game's 32-bit mss32.dll / smackw32.dll / binkw32.dll. The ported sound manager and video player (h3/av)
// make the same calls as on x86 - which sample, stream or video, when, with which parameters, diff-tested there -
// through the same two interfaces (h3::av::MilesApi, h3::av::VideoApi); here they are served by our own code instead
// of the DLLs (the sound-video policy: the playback need not be a byte clone):
//  - the mixer: one output stream in the format the sound manager asks AIL_waveOutOpen for (44100 Hz, 16 bits,
//    stereo), mixed on the output's thread from the playing samples, the music stream and the videos' audio, each
//    resampled linearly to the output rate. The output itself is the platform's (app/platform/audio.h; on Windows
//    waveOut: the simplest output that works everywhere - no COM, no device enumeration, one call to open);
//  - the samples: the game's WAVE files (IMA ADPCM, PCM) decoded by app/media/wav;
//  - the music: the MP3 files of the game's MP3 folder decoded by the platform's music decoder (on Windows Media
//    Foundation's source reader: the ID3 tags, VBR files, seeking) on a decoder thread that keeps about a second
//    buffered;
//  - the videos: app/media's Smacker and Bink 'b' decoders over the game's video archives, the Smacker audio tracks
//    into the mixer. The game's Bink videos have no audio.
//
// Handles (MilesHandle, VideoHandle) are pointers to our objects (pointer-sized: blockers N5 / N6).
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "app/bink_summary.h"
#include "h3/av/sound_manager.h"
#include "h3/av/video.h"

namespace h3::res {
class VideoSet;
}

namespace app {

class OwnMixer;

// The backend's "libraries": what AvLibraries is for the DLLs (Av holds one of each kind).
struct OwnAvLibraries {
    OwnAvLibraries();
    ~OwnAvLibraries();
    // Always "loaded" (our code); the video when the game folder has its video archive.
    bool Load(const std::string& gameDir, std::string& report);
    void Unload();
    bool HasMiles() const { return loaded_; }
    bool HasSmacker() const { return loaded_ && hasVideo_; }
    bool HasBink() const { return loaded_ && hasVideo_; }
    void SetMasterVolume(h3::av::MilesHandle driver, int32_t volume);  // 0..127 (the H3_AV_MUTE switch)
    int32_t MasterVolume(h3::av::MilesHandle driver);

    std::unique_ptr<OwnMixer> mixer;
    bool smackSound = false;  // SmackSoundUseMSS was given a driver: the Smacker audio tracks play in the mixer

private:
    bool loaded_ = false, hasVideo_ = false;
};

// MilesApi over our mixer. No platform type here or in av_own.cpp: a port to another system implements
// app/platform/audio.h only.
class OwnMilesApi : public h3::av::MilesApi {
public:
    OwnMilesApi(OwnAvLibraries& l, std::string gameDir) : l_(l), gameDir_(std::move(gameDir)) {}
    ~OwnMilesApi() override;
    void Startup() override {}
    void Shutdown() override {}
    int32_t SetPreference(uint32_t number, int32_t value) override;
    int32_t GetPreference(uint32_t number) override;
    void Hwnd() override {}
    int32_t WaveOutOpen(h3::av::MilesHandle* driver, int32_t deviceId, const uint8_t* format) override;
    void WaveOutClose(h3::av::MilesHandle driver) override;
    void DigitalConfiguration(h3::av::MilesHandle driver, char* string) override;
    h3::av::MilesHandle AllocateSampleHandle(h3::av::MilesHandle driver) override;
    void InitSample(h3::av::MilesHandle s) override;
    void SetSampleFile(h3::av::MilesHandle s, const void* file, int32_t block) override;
    void SetSampleLoopCount(h3::av::MilesHandle s, int32_t count) override;
    void SetSampleVolume(h3::av::MilesHandle s, int32_t volume) override;
    void StartSample(h3::av::MilesHandle s) override;
    void StopSample(h3::av::MilesHandle s) override;
    void ResumeSample(h3::av::MilesHandle s) override;
    void EndSample(h3::av::MilesHandle s) override;
    int32_t SampleStatus(h3::av::MilesHandle s) override;
    int32_t SampleVolume(h3::av::MilesHandle s) override;
    void Serve() override {}
    h3::av::MilesHandle OpenStream(h3::av::MilesHandle driver, const char* name, int32_t memory) override;
    void CloseStream(h3::av::MilesHandle s) override;
    void StartStream(h3::av::MilesHandle s) override;
    void PauseStream(h3::av::MilesHandle s, int32_t onoff) override;
    int32_t StreamStatus(h3::av::MilesHandle s) override;
    void SetStreamVolume(h3::av::MilesHandle s, int32_t volume) override;
    int32_t StreamVolume(h3::av::MilesHandle s) override;
    void SetStreamLoopCount(h3::av::MilesHandle s, int32_t count) override;
    // Our streams count their position in milliseconds (AIL_stream_position's bytes: only kept and given back).
    int32_t StreamPosition(h3::av::MilesHandle s) override;
    void SetStreamPosition(h3::av::MilesHandle s, int32_t offset) override;
    void ServiceStream(h3::av::MilesHandle, int32_t) override {}
    uintptr_t DriverBuffer(h3::av::MilesHandle) override { return 0; }  // no DirectSound buffer
    void SetBufferVolume(uintptr_t, int32_t) override {}
    void SmackSoundUseMss(h3::av::MilesHandle driver) override { l_.smackSound = driver != 0; }
    void BinkSoundUseMiles(h3::av::MilesHandle) override {}  // the game's Bink videos have no audio

    std::string lastStream;  // the last stream's resolved path (the log)

private:
    OwnAvLibraries& l_;
    std::string gameDir_;
    static constexpr int kPreferences = 64;  // AIL_set_preference's numbers (the game uses 15, 33, 34)
    int32_t preferences_[kPreferences] = {};
};

class OwnVideo;

// VideoApi over our decoders and the game folder's video archives.
class OwnVideoApi : public h3::av::VideoApi {
public:
    OwnVideoApi(OwnAvLibraries& l, const h3::res::VideoSet& videos, std::string gameDir, int mode);
    ~OwnVideoApi() override;
    h3::av::VideoHandle OpenSmackerTrack(const char* stem, uint32_t flags, uint32_t extraFlags) override;
    h3::av::VideoHandle GetBinkFilePtr(const char* stem, uint32_t options) override;
    h3::av::SmackView Smack(h3::av::VideoHandle h) override;
    h3::av::BinkView Bink(h3::av::VideoHandle h) override;
    void SmackUseMmx(uint32_t) override {}
    void SmackVolumePan(h3::av::VideoHandle h, uint32_t track, uint32_t volume, uint32_t pan) override;
    void SmackToBuffer(h3::av::VideoHandle h, uint32_t x, uint32_t y, uint32_t pitch, uint32_t height,
                       h3::av::ScreenAddress buffer, uint32_t flags) override;
    uint32_t SmackToBufferRect(h3::av::VideoHandle h, uint32_t flags) override;
    void SmackDoFrame(h3::av::VideoHandle h) override;
    void SmackNextFrame(h3::av::VideoHandle h) override;
    uint32_t SmackWait(h3::av::VideoHandle h) override;
    void SmackGoto(h3::av::VideoHandle h, uint32_t frame) override;
    void SmackClose(h3::av::VideoHandle h) override;
    int32_t BinkDDSurfaceType(uint32_t surface) override;
    void BinkPause(h3::av::VideoHandle h, int32_t pause) override;
    void BinkClose(h3::av::VideoHandle h) override;
    void BinkCopyToBuffer(h3::av::VideoHandle h, h3::av::ScreenAddress dest, int32_t pitch, uint32_t height, uint32_t x,
                          uint32_t y, uint32_t flags) override;
    void BinkDoFrame(h3::av::VideoHandle h) override;
    void BinkGoto(h3::av::VideoHandle h, uint32_t frame, int32_t flags) override;
    void BinkNextFrame(h3::av::VideoHandle h) override;
    void BinkGetSummary(h3::av::VideoHandle h) override;
    int32_t BinkWait(h3::av::VideoHandle h) override;
    int32_t BinkGetRects(h3::av::VideoHandle h, uint32_t flags) override;

    void CloseArchives();                 // videoShutDown's CloseHandle of the archive files
    uint32_t SmackerHeight(const char* stem);  // the menu video's layout (as RadVideoApi's)
    bool deep = false;  // the screen has 32-bit pixels: the videos are written so
    std::function<void()> serviceSounds;  // soundManager::serviceSounds GOG 0x59a7d0 (the track lookups call it)
    BinkSummary summary{};
    std::string lastTrack;
    std::string missingTrack;  // the last track in none of the archives (the log)

private:
    uint32_t PixelBytes() const { return deep ? sizeof(uint32_t) : sizeof(uint16_t); }
    // The entry's bytes from the archives (h3/res/vid's lookup order); false: absent.
    bool ReadTrack(const char* stem, const char* ext, std::vector<uint8_t>& out);
    OwnAvLibraries& l_;
    const h3::res::VideoSet& videos_;
    std::string gameDir_;
    int mode_;
    std::map<uintptr_t, std::unique_ptr<OwnVideo>> open_;
};

}  // namespace app
