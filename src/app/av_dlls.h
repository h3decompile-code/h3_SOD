#pragma once
// h3_game's sound and video libraries: the installed game's own mss32.dll (Miles Sound System 5), smackw32.dll and
// binkw32.dll, loaded at run time from the game folder (read only; never copied anywhere), and the two interfaces the
// ported sound manager and video player call through (h3::av::MilesApi, h3::av::VideoApi) implemented over them.
// This is our own code, not a port: the calls the exe makes are the ported code's (h3/av); here each one is forwarded
// to the DLL export the original imports (stdcall), with the same arguments.
//
// What differs from the original's process, and why:
//  - AIL_open_stream gets the MP3's path under the game folder: the original's current directory is the game folder,
//    ours is not (the relative "mp3\<name>.mp3" is resolved against the game folder);
//  - the video archives are opened as Win32 handles of our own (the original's loadAnimHeaders keeps three; the
//    directory and the lookup are h3/res/vid's), positioned at the entry and handed to SmackOpen / BinkOpen with
//    SMACKFILEHANDLE / BINKFILEHANDLE, as openSmackerTrack / getBinkFilePtr do;
//  - BinkDDSurfaceType gets no DirectDraw surface (we have none): the screen is RGB565, BINKSURFACE565.
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "app/bink_summary.h"
#include "h3/av/sound_manager.h"
#include "h3/av/video.h"

namespace h3::res {
class VideoSet;
}

namespace app {

// The three DLLs' exports the game imports (stdcall). A library that does not load leaves its pointers null.
struct AvLibraries {
    ~AvLibraries();
    // Loads what is there; true when mss32 loaded (smackw32 / binkw32 are optional: no video without them).
    bool Load(const std::string& gameDir, std::string& report);
    void Unload();
    bool HasMiles() const { return mss != nullptr; }
    bool HasSmacker() const { return smack != nullptr; }
    bool HasBink() const { return bink != nullptr; }
    // The driver's master volume (ours: the H3_AV_MUTE switch, not the game's): AIL_set_digital_master_volume.
    void SetMasterVolume(h3::av::MilesHandle driver, int32_t volume) {
        if (mss && driver) AIL_set_digital_master_volume(driver, volume);
    }
    int32_t MasterVolume(h3::av::MilesHandle driver) { return mss && driver ? AIL_digital_master_volume(driver) : 0; }

    void* mss = nullptr;
    void* smack = nullptr;
    void* bink = nullptr;

    // mss32.dll
    void(__stdcall* AIL_startup)() = nullptr;
    void(__stdcall* AIL_shutdown)() = nullptr;
    int32_t(__stdcall* AIL_set_preference)(uint32_t, int32_t) = nullptr;
    int32_t(__stdcall* AIL_get_preference)(uint32_t) = nullptr;
    void*(__stdcall* AIL_HWND)() = nullptr;
    int32_t(__stdcall* AIL_waveOutOpen)(uint32_t*, void*, int32_t, const void*) = nullptr;
    void(__stdcall* AIL_waveOutClose)(uint32_t) = nullptr;
    int32_t(__stdcall* AIL_digital_configuration)(uint32_t, int32_t*, int32_t*, char*) = nullptr;
    uint32_t(__stdcall* AIL_allocate_sample_handle)(uint32_t) = nullptr;
    void(__stdcall* AIL_init_sample)(uint32_t) = nullptr;
    int32_t(__stdcall* AIL_set_sample_file)(uint32_t, const void*, int32_t) = nullptr;
    void(__stdcall* AIL_set_sample_loop_count)(uint32_t, int32_t) = nullptr;
    void(__stdcall* AIL_set_sample_volume)(uint32_t, int32_t) = nullptr;
    void(__stdcall* AIL_start_sample)(uint32_t) = nullptr;
    void(__stdcall* AIL_stop_sample)(uint32_t) = nullptr;
    void(__stdcall* AIL_resume_sample)(uint32_t) = nullptr;
    void(__stdcall* AIL_end_sample)(uint32_t) = nullptr;
    uint32_t(__stdcall* AIL_sample_status)(uint32_t) = nullptr;
    int32_t(__stdcall* AIL_sample_volume)(uint32_t) = nullptr;
    void(__stdcall* AIL_serve)() = nullptr;
    uint32_t(__stdcall* AIL_open_stream)(uint32_t, const char*, int32_t) = nullptr;
    void(__stdcall* AIL_close_stream)(uint32_t) = nullptr;
    void(__stdcall* AIL_start_stream)(uint32_t) = nullptr;
    void(__stdcall* AIL_pause_stream)(uint32_t, int32_t) = nullptr;
    int32_t(__stdcall* AIL_stream_status)(uint32_t) = nullptr;
    void(__stdcall* AIL_set_stream_volume)(uint32_t, int32_t) = nullptr;
    int32_t(__stdcall* AIL_stream_volume)(uint32_t) = nullptr;
    void(__stdcall* AIL_set_stream_loop_count)(uint32_t, int32_t) = nullptr;
    int32_t(__stdcall* AIL_stream_position)(uint32_t) = nullptr;
    void(__stdcall* AIL_set_stream_position)(uint32_t, int32_t) = nullptr;
    int32_t(__stdcall* AIL_service_stream)(uint32_t, int32_t) = nullptr;
    void(__stdcall* AIL_set_digital_master_volume)(uint32_t, int32_t) = nullptr;  // ours (the mute), not the game's
    int32_t(__stdcall* AIL_digital_master_volume)(uint32_t) = nullptr;

    // smackw32.dll
    uint32_t(__stdcall* SmackOpen)(const char*, uint32_t, uint32_t) = nullptr;
    void(__stdcall* SmackClose)(uint32_t) = nullptr;
    uint32_t(__stdcall* SmackDoFrame)(uint32_t) = nullptr;
    void(__stdcall* SmackNextFrame)(uint32_t) = nullptr;
    uint32_t(__stdcall* SmackWait)(uint32_t) = nullptr;
    void(__stdcall* SmackToBuffer)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, void*, uint32_t) = nullptr;
    uint32_t(__stdcall* SmackToBufferRect)(uint32_t, uint32_t) = nullptr;
    void(__stdcall* SmackGoto)(uint32_t, uint32_t) = nullptr;
    void(__stdcall* SmackVolumePan)(uint32_t, uint32_t, uint32_t, uint32_t) = nullptr;
    uint8_t(__stdcall* SmackUseMMX)(uint32_t) = nullptr;
    uint8_t(__stdcall* SmackSoundUseMSS)(void*) = nullptr;

    // binkw32.dll
    uint32_t(__stdcall* BinkOpen)(const char*, uint32_t) = nullptr;
    void(__stdcall* BinkClose)(uint32_t) = nullptr;
    int32_t(__stdcall* BinkDoFrame)(uint32_t) = nullptr;
    void(__stdcall* BinkNextFrame)(uint32_t) = nullptr;
    int32_t(__stdcall* BinkWait)(uint32_t) = nullptr;
    int32_t(__stdcall* BinkPause)(uint32_t, int32_t) = nullptr;
    int32_t(__stdcall* BinkCopyToBuffer)(uint32_t, void*, int32_t, uint32_t, uint32_t, uint32_t, uint32_t) = nullptr;
    void(__stdcall* BinkGoto)(uint32_t, uint32_t, int32_t) = nullptr;
    int32_t(__stdcall* BinkGetRects)(uint32_t, uint32_t) = nullptr;
    void(__stdcall* BinkGetSummary)(uint32_t, void*) = nullptr;
    int32_t(__stdcall* BinkSetSoundSystem)(void*, uint32_t) = nullptr;
    void* BinkOpenMiles = nullptr;  // passed to BinkSetSoundSystem (BinkSoundUseMiles), never called by us
};

// MilesApi over mss32.dll (and Smacker's / Bink's Miles binding). Every call is a no-op without the library.
class MssApi : public h3::av::MilesApi {
public:
    MssApi(AvLibraries& l, std::string gameDir) : l_(l), gameDir_(std::move(gameDir)) {}
    void Startup() override;
    void Shutdown() override;
    int32_t SetPreference(uint32_t number, int32_t value) override;
    int32_t GetPreference(uint32_t number) override;
    void Hwnd() override;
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
    void Serve() override;
    h3::av::MilesHandle OpenStream(h3::av::MilesHandle driver, const char* name, int32_t memory) override;
    void CloseStream(h3::av::MilesHandle s) override;
    void StartStream(h3::av::MilesHandle s) override;
    void PauseStream(h3::av::MilesHandle s, int32_t onoff) override;
    int32_t StreamStatus(h3::av::MilesHandle s) override;
    void SetStreamVolume(h3::av::MilesHandle s, int32_t volume) override;
    int32_t StreamVolume(h3::av::MilesHandle s) override;
    void SetStreamLoopCount(h3::av::MilesHandle s, int32_t count) override;
    int32_t StreamPosition(h3::av::MilesHandle s) override;
    void SetStreamPosition(h3::av::MilesHandle s, int32_t offset) override;
    void ServiceStream(h3::av::MilesHandle s, int32_t fillup) override;
    uintptr_t DriverBuffer(h3::av::MilesHandle driver) override;
    void SetBufferVolume(uintptr_t buffer, int32_t volume) override;
    void SmackSoundUseMss(h3::av::MilesHandle driver) override;
    void BinkSoundUseMiles(h3::av::MilesHandle driver) override;

    std::string lastStream;  // the last stream's resolved path (the log)

private:
    AvLibraries& l_;
    std::string gameDir_;
};

// VideoApi over smackw32.dll / binkw32.dll and the game folder's video archives. Opens nothing without the library.
class RadVideoApi : public h3::av::VideoApi {
public:
    RadVideoApi(AvLibraries& l, const h3::res::VideoSet& videos, std::string gameDir, int mode)
        : l_(l), videos_(videos), gameDir_(std::move(gameDir)), mode_(mode) {}
    ~RadVideoApi() override;
    h3::av::VideoHandle OpenSmackerTrack(const char* stem, uint32_t flags, uint32_t extraFlags) override;
    h3::av::VideoHandle GetBinkFilePtr(const char* stem, uint32_t options) override;
    h3::av::SmackView Smack(h3::av::VideoHandle h) override;
    h3::av::BinkView Bink(h3::av::VideoHandle h) override;
    void SmackUseMmx(uint32_t flag) override;
    void SmackVolumePan(h3::av::VideoHandle h, uint32_t track, uint32_t volume, uint32_t pan) override;
    void SmackToBuffer(h3::av::VideoHandle h, uint32_t x, uint32_t y, uint32_t pitch, uint32_t height,
                       h3::av::ScreenAddress buffer,
                       uint32_t flags) override;
    uint32_t SmackToBufferRect(h3::av::VideoHandle h, uint32_t flags) override;
    void SmackDoFrame(h3::av::VideoHandle h) override;
    void SmackNextFrame(h3::av::VideoHandle h) override;
    uint32_t SmackWait(h3::av::VideoHandle h) override;
    void SmackGoto(h3::av::VideoHandle h, uint32_t frame) override;
    void SmackClose(h3::av::VideoHandle h) override;
    int32_t BinkDDSurfaceType(uint32_t surface) override;
    void BinkPause(h3::av::VideoHandle h, int32_t pause) override;
    void BinkClose(h3::av::VideoHandle h) override;
    void BinkCopyToBuffer(h3::av::VideoHandle h, h3::av::ScreenAddress dest, int32_t pitch, uint32_t height, uint32_t x, uint32_t y,
                          uint32_t flags) override;
    void BinkDoFrame(h3::av::VideoHandle h) override;
    void BinkGoto(h3::av::VideoHandle h, uint32_t frame, int32_t flags) override;
    void BinkNextFrame(h3::av::VideoHandle h) override;
    void BinkGetSummary(h3::av::VideoHandle h) override;
    int32_t BinkWait(h3::av::VideoHandle h) override;
    int32_t BinkGetRects(h3::av::VideoHandle h, uint32_t flags) override;

    void CloseArchives();          // videoShutDown's CloseHandle of the archive files
    // The height in the header of a Smacker track of the archives (0: none). Ours: the menu video's layout.
    uint32_t SmackerHeight(const char* stem);
    // The screen has 32-bit pixels. The game's smackw32 draws 16-bit ones only: it gets a 565 copy of the screen's part
    // under the video, and what it changed there goes to the screen widened (HD.True32's way).
    bool deep = false;
    std::function<void()> serviceSounds;  // soundManager::serviceSounds GOG 0x59a7d0 (the track lookups call it)
    BinkSummary summary{};         // g_binkSummary 0x694ce8 (BinkGetSummary's target; oldmain's speed test reads it)
    uint8_t summaryPad_[256] = {};  // room for a longer BINKSUMMARY of another binkw32 version
    std::string lastTrack;         // the last track opened (the log)
    std::string missingTrack;      // the last track in none of the archives (the log)

private:
    // A Smacker track's 565 copy of the screen (deep only).
    struct SmackCopy {
        uint8_t* screen = nullptr;
        uint32_t x = 0, y = 0, pitch = 0, height = 0;  // the video's place; the screen's pitch and height
        std::vector<uint16_t> pixels, before;          // pitch / 4 x height
    };
    std::map<h3::av::VideoHandle, SmackCopy> copies_;
    // The archive's handle at the entry's offset (opened on first use), or null.
    void* Seek(const char* name, const char* ext);
    AvLibraries& l_;
    const h3::res::VideoSet& videos_;
    std::string gameDir_;
    int mode_;
    void* files_[3] = {};
};

}  // namespace app
