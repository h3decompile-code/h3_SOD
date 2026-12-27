// h3_game's sound and video libraries (av_dlls.h).
#include "app/av_dlls.h"

#include <algorithm>
#include <cstring>

#include "app/win.h"
#include "h3/res/pixel.h"
#include "h3/res/vid.h"

namespace app {

namespace {

template <class F>
bool Bind(void* module, const char* name, F& to) {
    to = module ? reinterpret_cast<F>(GetProcAddress(static_cast<HMODULE>(module), name)) : nullptr;
    return to != nullptr;
}

void* LoadFromGame(const std::string& gameDir, const char* file, std::string& report) {
    const std::string path = gameDir + "\\" + file;
    if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        report += std::string(file) + ": absent; ";
        return nullptr;
    }
    // LOAD_WITH_ALTERED_SEARCH_PATH: the library's own folder first (Miles' MP3DEC.ASI lies next to it).
    HMODULE m = LoadLibraryExA(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!m) report += std::string(file) + ": LoadLibrary failed (" + std::to_string(GetLastError()) + "); ";
    return m;
}

// SMACKFILEHANDLE | SMACKLOADEXTRA | SMACKNEEDVOLUME, SMACKAUTOEXTRA (openSmackerTrack).
constexpr uint32_t kSmackFileHandle = 0x1000, kSmackLoadExtra = 0x100, kSmackNeedVolume = 0x40;
constexpr uint32_t kSmackAutoExtra = 0xffffffffu;
// BINKFILEHANDLE of the game's binkw32 (homm3-decomp's patched bink.h: 0x08000000).
constexpr uint32_t kBinkFileHandle = 0x08000000u;
// The game's binkw32 numbers its surface types 0 24-bit, 1 32-bit, 2 555, 3 565, 4 655, 5 664, 7 YUY2, 8 UYVY, 9 YV12
// (its YUV_init and BinkCopyToBuffer; measured in tests/unit/test_media.cpp): RGB565 is 3. (4 drew the videos in a
// 6-5-5 layout: wrong colours.)
constexpr int32_t kBinkSurface32 = 1, kBinkSurface565 = 3;

}  // namespace

AvLibraries::~AvLibraries() { Unload(); }

bool AvLibraries::Load(const std::string& gameDir, std::string& report) {
    Unload();
    mss = LoadFromGame(gameDir, "MSS32.DLL", report);
    smack = LoadFromGame(gameDir, "SMACKW32.DLL", report);
    bink = LoadFromGame(gameDir, "BINKW32.DLL", report);
    bool ok = true;
    ok &= Bind(mss, "_AIL_startup@0", AIL_startup);
    ok &= Bind(mss, "_AIL_shutdown@0", AIL_shutdown);
    ok &= Bind(mss, "_AIL_set_preference@8", AIL_set_preference);
    ok &= Bind(mss, "_AIL_get_preference@4", AIL_get_preference);
    ok &= Bind(mss, "_AIL_HWND@0", AIL_HWND);
    ok &= Bind(mss, "_AIL_waveOutOpen@16", AIL_waveOutOpen);
    ok &= Bind(mss, "_AIL_waveOutClose@4", AIL_waveOutClose);
    ok &= Bind(mss, "_AIL_digital_configuration@16", AIL_digital_configuration);
    ok &= Bind(mss, "_AIL_allocate_sample_handle@4", AIL_allocate_sample_handle);
    ok &= Bind(mss, "_AIL_init_sample@4", AIL_init_sample);
    ok &= Bind(mss, "_AIL_set_sample_file@12", AIL_set_sample_file);
    ok &= Bind(mss, "_AIL_set_sample_loop_count@8", AIL_set_sample_loop_count);
    ok &= Bind(mss, "_AIL_set_sample_volume@8", AIL_set_sample_volume);
    ok &= Bind(mss, "_AIL_start_sample@4", AIL_start_sample);
    ok &= Bind(mss, "_AIL_stop_sample@4", AIL_stop_sample);
    ok &= Bind(mss, "_AIL_resume_sample@4", AIL_resume_sample);
    ok &= Bind(mss, "_AIL_end_sample@4", AIL_end_sample);
    ok &= Bind(mss, "_AIL_sample_status@4", AIL_sample_status);
    ok &= Bind(mss, "_AIL_sample_volume@4", AIL_sample_volume);
    ok &= Bind(mss, "_AIL_serve@0", AIL_serve);
    ok &= Bind(mss, "_AIL_open_stream@12", AIL_open_stream);
    ok &= Bind(mss, "_AIL_close_stream@4", AIL_close_stream);
    ok &= Bind(mss, "_AIL_start_stream@4", AIL_start_stream);
    ok &= Bind(mss, "_AIL_pause_stream@8", AIL_pause_stream);
    ok &= Bind(mss, "_AIL_stream_status@4", AIL_stream_status);
    ok &= Bind(mss, "_AIL_set_stream_volume@8", AIL_set_stream_volume);
    ok &= Bind(mss, "_AIL_stream_volume@4", AIL_stream_volume);
    ok &= Bind(mss, "_AIL_set_stream_loop_count@8", AIL_set_stream_loop_count);
    ok &= Bind(mss, "_AIL_stream_position@4", AIL_stream_position);
    ok &= Bind(mss, "_AIL_set_stream_position@8", AIL_set_stream_position);
    ok &= Bind(mss, "_AIL_service_stream@8", AIL_service_stream);
    ok &= Bind(mss, "_AIL_set_digital_master_volume@8", AIL_set_digital_master_volume);
    ok &= Bind(mss, "_AIL_digital_master_volume@4", AIL_digital_master_volume);
    if (mss && !ok) {
        report += "MSS32.DLL: an export is missing; ";
        FreeLibrary(static_cast<HMODULE>(mss));
        mss = nullptr;
    }
    ok = true;
    ok &= Bind(smack, "_SmackOpen@12", SmackOpen);
    ok &= Bind(smack, "_SmackClose@4", SmackClose);
    ok &= Bind(smack, "_SmackDoFrame@4", SmackDoFrame);
    ok &= Bind(smack, "_SmackNextFrame@4", SmackNextFrame);
    ok &= Bind(smack, "_SmackWait@4", SmackWait);
    ok &= Bind(smack, "_SmackToBuffer@28", SmackToBuffer);
    ok &= Bind(smack, "_SmackToBufferRect@8", SmackToBufferRect);
    ok &= Bind(smack, "_SmackGoto@8", SmackGoto);
    ok &= Bind(smack, "_SmackVolumePan@16", SmackVolumePan);
    ok &= Bind(smack, "_SmackUseMMX@4", SmackUseMMX);
    ok &= Bind(smack, "_SmackSoundUseMSS@4", SmackSoundUseMSS);
    if (smack && !ok) {
        report += "SMACKW32.DLL: an export is missing; ";
        FreeLibrary(static_cast<HMODULE>(smack));
        smack = nullptr;
    }
    ok = true;
    ok &= Bind(bink, "_BinkOpen@8", BinkOpen);
    ok &= Bind(bink, "_BinkClose@4", BinkClose);
    ok &= Bind(bink, "_BinkDoFrame@4", BinkDoFrame);
    ok &= Bind(bink, "_BinkNextFrame@4", BinkNextFrame);
    ok &= Bind(bink, "_BinkWait@4", BinkWait);
    ok &= Bind(bink, "_BinkPause@8", BinkPause);
    ok &= Bind(bink, "_BinkCopyToBuffer@28", BinkCopyToBuffer);
    ok &= Bind(bink, "_BinkGoto@12", BinkGoto);
    ok &= Bind(bink, "_BinkGetRects@8", BinkGetRects);
    ok &= Bind(bink, "_BinkGetSummary@8", BinkGetSummary);
    ok &= Bind(bink, "_BinkSetSoundSystem@8", BinkSetSoundSystem);
    ok &= Bind(bink, "_BinkOpenMiles@4", BinkOpenMiles);
    if (bink && !ok) {
        report += "BINKW32.DLL: an export is missing; ";
        FreeLibrary(static_cast<HMODULE>(bink));
        bink = nullptr;
    }
    return mss != nullptr;
}

void AvLibraries::Unload() {
    for (void** m : {&bink, &smack, &mss})
        if (*m) {
            FreeLibrary(static_cast<HMODULE>(*m));
            *m = nullptr;
        }
}

// --- MssApi ---

void MssApi::Startup() {
    if (l_.mss) l_.AIL_startup();
}
void MssApi::Shutdown() {
    if (l_.mss) l_.AIL_shutdown();
}
int32_t MssApi::SetPreference(uint32_t number, int32_t value) {
    return l_.mss ? l_.AIL_set_preference(number, value) : 0;
}
int32_t MssApi::GetPreference(uint32_t number) { return l_.mss ? l_.AIL_get_preference(number) : 0; }
void MssApi::Hwnd() {
    if (l_.mss) l_.AIL_HWND();
}
int32_t MssApi::WaveOutOpen(h3::av::MilesHandle* driver, int32_t deviceId, const uint8_t* format) {
    if (!l_.mss) return -1;
    // AIL_waveOutOpen(&driver, 0, -1, format): the game passes no wave-out handle pointer.
    return l_.AIL_waveOutOpen(driver, nullptr, deviceId, format);
}
void MssApi::WaveOutClose(h3::av::MilesHandle driver) {
    if (l_.mss) l_.AIL_waveOutClose(driver);
}
void MssApi::DigitalConfiguration(h3::av::MilesHandle driver, char* string) {
    if (l_.mss) l_.AIL_digital_configuration(driver, nullptr, nullptr, string);
}
h3::av::MilesHandle MssApi::AllocateSampleHandle(h3::av::MilesHandle driver) {
    return l_.mss ? l_.AIL_allocate_sample_handle(driver) : 0;
}
void MssApi::InitSample(h3::av::MilesHandle s) {
    if (l_.mss) l_.AIL_init_sample(s);
}
void MssApi::SetSampleFile(h3::av::MilesHandle s, const void* file, int32_t block) {
    if (l_.mss) l_.AIL_set_sample_file(s, file, block);
}
void MssApi::SetSampleLoopCount(h3::av::MilesHandle s, int32_t count) {
    if (l_.mss) l_.AIL_set_sample_loop_count(s, count);
}
void MssApi::SetSampleVolume(h3::av::MilesHandle s, int32_t volume) {
    if (l_.mss) l_.AIL_set_sample_volume(s, volume);
}
void MssApi::StartSample(h3::av::MilesHandle s) {
    if (l_.mss) l_.AIL_start_sample(s);
}
void MssApi::StopSample(h3::av::MilesHandle s) {
    if (l_.mss) l_.AIL_stop_sample(s);
}
void MssApi::ResumeSample(h3::av::MilesHandle s) {
    if (l_.mss) l_.AIL_resume_sample(s);
}
void MssApi::EndSample(h3::av::MilesHandle s) {
    if (l_.mss) l_.AIL_end_sample(s);
}
int32_t MssApi::SampleStatus(h3::av::MilesHandle s) { return l_.mss ? int32_t(l_.AIL_sample_status(s)) : 0; }
int32_t MssApi::SampleVolume(h3::av::MilesHandle s) { return l_.mss ? l_.AIL_sample_volume(s) : 0; }
void MssApi::Serve() {
    if (l_.mss) l_.AIL_serve();
}
h3::av::MilesHandle MssApi::OpenStream(h3::av::MilesHandle driver, const char* name, int32_t memory) {
    if (!l_.mss || !name) return 0;
    // The game's current directory is its folder; a relative name is resolved against the game folder here.
    const bool absolute = name[0] && (name[1] == ':' || name[0] == '\\' || name[0] == '/');
    lastStream = absolute ? std::string(name) : gameDir_ + "\\" + name;
    return l_.AIL_open_stream(driver, lastStream.c_str(), memory);
}
void MssApi::CloseStream(h3::av::MilesHandle s) {
    if (l_.mss) l_.AIL_close_stream(s);
}
void MssApi::StartStream(h3::av::MilesHandle s) {
    if (l_.mss) l_.AIL_start_stream(s);
}
void MssApi::PauseStream(h3::av::MilesHandle s, int32_t onoff) {
    if (l_.mss) l_.AIL_pause_stream(s, onoff);
}
int32_t MssApi::StreamStatus(h3::av::MilesHandle s) { return l_.mss && s ? l_.AIL_stream_status(s) : 0; }
void MssApi::SetStreamVolume(h3::av::MilesHandle s, int32_t volume) {
    if (l_.mss) l_.AIL_set_stream_volume(s, volume);
}
int32_t MssApi::StreamVolume(h3::av::MilesHandle s) { return l_.mss ? l_.AIL_stream_volume(s) : 0; }
void MssApi::SetStreamLoopCount(h3::av::MilesHandle s, int32_t count) {
    if (l_.mss) l_.AIL_set_stream_loop_count(s, count);
}
int32_t MssApi::StreamPosition(h3::av::MilesHandle s) { return l_.mss ? l_.AIL_stream_position(s) : 0; }
void MssApi::SetStreamPosition(h3::av::MilesHandle s, int32_t offset) {
    if (l_.mss) l_.AIL_set_stream_position(s, offset);
}
void MssApi::ServiceStream(h3::av::MilesHandle s, int32_t fillup) {
    if (l_.mss) l_.AIL_service_stream(s, fillup);
}
// The DIG_DRIVER's DirectSound buffer (+0xa8, lppdsb), as soundManager::open reads it.
uintptr_t MssApi::DriverBuffer(h3::av::MilesHandle driver) {
    if (!l_.mss || !driver) return 0;
    return *reinterpret_cast<const uint32_t*>(uintptr_t(driver) + 0xa8);
}
// IDirectSoundBuffer::SetVolume (vtable slot 15).
void MssApi::SetBufferVolume(uintptr_t buffer, int32_t volume) {
    if (!buffer) return;
    using SetVolume = long(__stdcall*)(void*, long);
    void** vtable = *reinterpret_cast<void***>(uintptr_t(buffer));
    reinterpret_cast<SetVolume>(vtable[15])(reinterpret_cast<void*>(uintptr_t(buffer)), volume);
}
void MssApi::SmackSoundUseMss(h3::av::MilesHandle driver) {
    if (l_.smack) l_.SmackSoundUseMSS(reinterpret_cast<void*>(uintptr_t(driver)));
}
void MssApi::BinkSoundUseMiles(h3::av::MilesHandle driver) {
    if (l_.bink) l_.BinkSetSoundSystem(l_.BinkOpenMiles, driver);
}

// --- RadVideoApi ---

RadVideoApi::~RadVideoApi() { CloseArchives(); }

void RadVideoApi::CloseArchives() {
    for (void*& f : files_)
        if (f) {
            CloseHandle(f);
            f = nullptr;
        }
}

void* RadVideoApi::Seek(const char* name, const char* ext) {
    h3::res::VidHit hit;
    // Slot 0 is the disc's archive: h3_game opens the mod line's stand-in for it (VideoSet::DiscFallbackPath).
    if (!videos_.Find(mode_, name, ext, hit) || hit.slot < 0 || hit.slot >= h3::res::VideoSet::kSlots) {
        missingTrack = std::string(name) + ext;
        return nullptr;
    }
    void*& f = files_[hit.slot];
    if (!f) {
        const std::string& path = videos_.Slot(hit.slot).Path();
        // As loadAnimHeaders opens them (smackmgr.cpp): read, shared for reading, sequential scan.
        HANDLE h = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                               FILE_FLAG_SEQUENTIAL_SCAN | FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return nullptr;
        f = h;
    }
    SetFilePointer(f, LONG(hit.offset), nullptr, FILE_BEGIN);
    lastTrack = std::string(name) + ext;
    return f;
}

uint32_t RadVideoApi::SmackerHeight(const char* stem) {
    void* f = Seek(stem, ".smk");
    uint8_t header[12] = {};
    DWORD read = 0;
    if (!f || !ReadFile(f, header, sizeof header, &read, nullptr) || read != sizeof header) return 0;
    if (header[0] != 'S' || header[1] != 'M' || header[2] != 'K') return 0;
    return uint32_t(header[8]) | uint32_t(header[9]) << 8 | uint32_t(header[10]) << 16 | uint32_t(header[11]) << 24;
}

// openSmackerTrack GOG 0x598790: "<stem>.smk" found in the archives (h3/res/vid's order), the sounds serviced, the
// archive at the entry handed to SmackOpen as a file handle.
h3::av::VideoHandle RadVideoApi::OpenSmackerTrack(const char* stem, uint32_t flags, uint32_t extraFlags) {
    if (!l_.smack || !stem) return 0;
    void* f = Seek(stem, ".smk");
    if (!f) return 0;
    if (serviceSounds) serviceSounds();  // soundManager::serviceSounds GOG 0x59a7d0
    return l_.SmackOpen(static_cast<const char*>(f),
                        flags | extraFlags | kSmackFileHandle | kSmackLoadExtra | kSmackNeedVolume, kSmackAutoExtra);
}

// BinkManager::getBinkFilePtr GOG 0x44d5a0: "<stem>.bik" likewise, BinkOpen with BINKFILEHANDLE.
h3::av::VideoHandle RadVideoApi::GetBinkFilePtr(const char* stem, uint32_t options) {
    if (!l_.bink || !stem) return 0;
    void* f = Seek(stem, ".bik");
    if (!f) return 0;
    if (serviceSounds) serviceSounds();  // soundManager::serviceSounds GOG 0x59a7d0
    return l_.BinkOpen(static_cast<const char*>(f), options | kBinkFileHandle);
}

// The Smack fields the game reads (+4, +8, +0xc, +0x374, +0x380..+0x38c).
h3::av::SmackView RadVideoApi::Smack(h3::av::VideoHandle h) {
    h3::av::SmackView v;
    if (!h) return v;
    auto u = [h](uint32_t at) { return *reinterpret_cast<const uint32_t*>(uintptr_t(h) + at); };
    v.width = u(4), v.height = u(8), v.frames = u(0xc), v.frameNum = u(0x374);
    v.lastRectX = u(0x380), v.lastRectY = u(0x384), v.lastRectW = u(0x388), v.lastRectH = u(0x38c);
    return v;
}

// The BINK fields the game reads (+0..+0xc, FrameRects +0x30, NumRects +0xb0).
h3::av::BinkView RadVideoApi::Bink(h3::av::VideoHandle h) {
    h3::av::BinkView v;
    if (!h) return v;
    auto u = [h](uint32_t at) { return *reinterpret_cast<const uint32_t*>(uintptr_t(h) + at); };
    v.width = u(0), v.height = u(4), v.frames = u(8), v.frameNum = u(0xc);
    std::memcpy(v.rects.data(), reinterpret_cast<const void*>(uintptr_t(h) + 0x30), sizeof v.rects);
    v.numRects = int32_t(u(0xb0));
    return v;
}

void RadVideoApi::SmackUseMmx(uint32_t flag) {
    if (l_.smack) l_.SmackUseMMX(flag);
}
void RadVideoApi::SmackVolumePan(h3::av::VideoHandle h, uint32_t track, uint32_t volume, uint32_t pan) {
    if (l_.smack && h) l_.SmackVolumePan(h, track, volume, pan);
}
void RadVideoApi::SmackToBuffer(h3::av::VideoHandle h, uint32_t x, uint32_t y, uint32_t pitch, uint32_t height,
                                h3::av::ScreenAddress buffer, uint32_t flags) {
    if (!l_.smack || !h) return;
    if (!deep) {
        l_.SmackToBuffer(h, x, y, pitch, height, reinterpret_cast<void*>(uintptr_t(buffer)), flags);
        return;
    }
    SmackCopy& c = copies_[h];
    c.screen = reinterpret_cast<uint8_t*>(uintptr_t(buffer));
    c.x = x, c.y = y, c.pitch = pitch, c.height = height;
    c.pixels.assign(size_t(pitch / sizeof(uint32_t)) * height, 0);
    l_.SmackToBuffer(h, x, y, pitch / 2, height, c.pixels.data(), flags);
}
uint32_t RadVideoApi::SmackToBufferRect(h3::av::VideoHandle h, uint32_t flags) {
    return l_.smack && h ? l_.SmackToBufferRect(h, flags) : 0;
}
void RadVideoApi::SmackDoFrame(h3::av::VideoHandle h) {
    if (!l_.smack || !h) return;
    const auto at = copies_.find(h);
    if (!deep || at == copies_.end() || !at->second.screen) {
        l_.SmackDoFrame(h);
        return;
    }
    SmackCopy& c = at->second;
    const h3::av::SmackView v = Smack(h);
    const uint32_t width = c.pitch / 4;
    const uint32_t right = std::min(width, c.x + v.width), bottom = std::min(c.height, c.y + v.height);
    auto each = [&](auto&& fn) {
        for (uint32_t y = c.y; y < bottom; ++y) {
            uint32_t* const row = reinterpret_cast<uint32_t*>(c.screen + size_t(y) * c.pitch);
            for (uint32_t x = c.x; x < right; ++x) fn(row[x], c.pixels[size_t(y) * width + x]);
        }
    };
    each([](uint32_t& screen, uint16_t& copy) { copy = h3::res::Narrow565(screen); });
    c.before = c.pixels;
    l_.SmackDoFrame(h);
    each([&](uint32_t& screen, uint16_t& copy) {
        if (copy != c.before[size_t(&copy - c.pixels.data())]) screen = h3::res::Widen565(copy);
    });
}
void RadVideoApi::SmackNextFrame(h3::av::VideoHandle h) {
    if (l_.smack && h) l_.SmackNextFrame(h);
}
uint32_t RadVideoApi::SmackWait(h3::av::VideoHandle h) { return l_.smack && h ? l_.SmackWait(h) : 1; }
void RadVideoApi::SmackGoto(h3::av::VideoHandle h, uint32_t frame) {
    if (l_.smack && h) l_.SmackGoto(h, frame);
}
void RadVideoApi::SmackClose(h3::av::VideoHandle h) {
    if (l_.smack && h) l_.SmackClose(h);
    copies_.erase(h);
}
int32_t RadVideoApi::BinkDDSurfaceType(uint32_t) { return deep ? kBinkSurface32 : kBinkSurface565; }
void RadVideoApi::BinkPause(h3::av::VideoHandle h, int32_t pause) {
    if (l_.bink && h) l_.BinkPause(h, pause);
}
void RadVideoApi::BinkClose(h3::av::VideoHandle h) {
    if (!l_.bink || !h) return;
    // binkw32's BinkClose waits for the video's own thread only when it runs already; one BinkOpen has just made is left
    // alone and wakes up in the freed video (a call of address 0). On a busy machine a video skipped at once hit that.
    constexpr uint32_t kThreadState = 0x210, kThreadCreated = 1;
    const volatile uint32_t* state = reinterpret_cast<const volatile uint32_t*>(uintptr_t(h) + kThreadState);
    while (*state == kThreadCreated) Sleep(1);
    l_.BinkClose(h);
}
void RadVideoApi::BinkCopyToBuffer(h3::av::VideoHandle h, h3::av::ScreenAddress dest, int32_t pitch, uint32_t height, uint32_t x,
                                   uint32_t y, uint32_t flags) {
    if (l_.bink && h) l_.BinkCopyToBuffer(h, reinterpret_cast<void*>(uintptr_t(dest)), pitch, height, x, y, flags);
}
void RadVideoApi::BinkDoFrame(h3::av::VideoHandle h) {
    if (l_.bink && h) l_.BinkDoFrame(h);
}
void RadVideoApi::BinkGoto(h3::av::VideoHandle h, uint32_t frame, int32_t flags) {
    if (l_.bink && h) l_.BinkGoto(h, frame, flags);
}
void RadVideoApi::BinkNextFrame(h3::av::VideoHandle h) {
    if (l_.bink && h) l_.BinkNextFrame(h);
}
void RadVideoApi::BinkGetSummary(h3::av::VideoHandle h) {
    if (l_.bink && h) l_.BinkGetSummary(h, &summary);  // summary is followed by summaryPad_ (a newer BINKSUMMARY is longer)
}
int32_t RadVideoApi::BinkWait(h3::av::VideoHandle h) { return l_.bink && h ? l_.BinkWait(h) : 1; }
int32_t RadVideoApi::BinkGetRects(h3::av::VideoHandle h, uint32_t flags) {
    return l_.bink && h ? l_.BinkGetRects(h, flags) : 0;
}

}  // namespace app
