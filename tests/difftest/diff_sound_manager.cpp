// Diff test of the sound manager (h3/av/sound_manager.h) against the image's soundManager (GOG only): random runs of
// every soundmgr.cpp function over one manager object - open (the driver probe with failing / emulated devices),
// close, pause / resume, stop, modify, the sample queries, the volume conversions and adjustments, memorySample over
// the four channel ranges, the MP3 queue (startMP3 / resumeStream / stopMP3 and the thread entries
// processStopAndPlayMP3, processMP3Stop, waitEndSampleThread run when started), loadPlaySample / waitEndSample /
// launchSample / clearMemSample - with the game's volumes, solo, shut-down, foreground, battle and terrain changed
// between the steps (out-of-range values included); and the computer's turn music of game.cpp (startAITheme,
// game::turnOnAIMusic / turnOffAIMusic). Runs 160.. are a focused profile (the shut-down flag, no sound and the
// play-sounds switch far more often).
//
// The image's Miles imports (mss32.dll), SmackSoundUseMSS, BinkSetSoundSystem and Sleep are replaced in its import
// table by recorders over a fake Miles (statuses, volumes, positions, opened streams drawn from a seeded generator);
// _beginthread records the thread and _endthread returns; GameTime::get, process1WindowsMessage, pollSound, random,
// videoShutDown and ResourceManager::GetSample are trapped. Our port gets the same fake through MilesApi / SoundHost.
// The call logs, the manager's fields, the sound globals and the samples' handle / channel fields must agree.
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
#include "h3/av/sound_manager.h"
#include "h3/res/loader.h"
#include "test.h"

using namespace h3::av;

namespace {

// Functions.
constexpr uint32_t kCtor = 0x599760, kOpen = 0x5997d0, kClose = 0x599a90, kResumeSamples = 0x599b90,
                   kPauseSamples = 0x599c40, kStopAll = 0x599d90, kStopSample = 0x599e80, kWaitSample = 0x599ec0,
                   kModify = 0x599f40, kGetInfo = 0x59a030, kAdjustSound = 0x59a0c0, kAdjustMusic = 0x59a1b0,
                   kSetMusicVolume = 0x5994b0, kConvertVolume = 0x5996c0, kSwitchAmbient = 0x59a1e0,
                   kMemorySample = 0x59a210, kMusicPlaying = 0x59a3f0, kClearMemSample = 0x59a410,
                   kLoadPlaySample = 0x59a470, kWaitEndSample = 0x59a4c0, kLaunchSample = 0x59a590,
                   kWaitEndThread = 0x59a6b0, kServiceSounds = 0x59a7d0, kProcessMp3Stop = 0x59a830,
                   kProcessStopAndPlay = 0x59a840, kResumeStream = 0x59ac00, kStartMp3 = 0x59acb0,
                   kStopMp3 = 0x59b010, kThreadStopMp3 = 0x59b080;
constexpr uint32_t kBeginThread = 0x619f9c, kEndThread = 0x61a0a6, kGameTime = 0x4f82e0, kProcessMessage = 0x4f7fb0,
                   kPollSound = 0x4ed490, kRandom = 0x50b230, kVideoShutDown = 0x597c70, kGetSample = 0x55c720;
constexpr uint32_t kStartAiTheme = 0x4c6f40, kTurnOnAiMusic = 0x4c6f80, kTurnOffAiMusic = 0x4c6fd0;  // game.cpp
// Globals.
constexpr uint32_t kSoundManager = 0x6993c4, kNoSound = 0x699290, kDriverState = 0x69fea0, kWasPlaying = 0x6a3258,
                   kMp3Stream = 0x69fe78, kCurrentStream = 0x6a3290, kWaitingStream = 0x6a3394,
                   kCurrentLoop = 0x69fe90, kWaitingLoop = 0x69fe9c, kChannels = 0x684ab8, kWorkers = 0x6a3254,
                   kResume = 0x69fec0, kResumeCount = 0x6a3498, kRate = 0x684aa8, kWaveFormat = 0x69fe80,
                   kSkipDriver = 0x698a28, kGoSolo = 0x691209, kShutDownDone = 0x699608, kForeground = 0x6783d0,
                   kSoundVolume = 0x698764, kMusicVolume = 0x698760, kCombatManager = 0x6993d0,
                   kAdvManager = 0x699268;
// The import table slots (GOG).
struct Slot {
    uint32_t at;
    const char* name;
};

template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}

// ---- The fake Miles shared by both sides (each side has its own copy with the same seed).
struct FakeMiles {
    std::mt19937 rng{1};
    std::map<uint32_t, int32_t> prefs;
    int handleLimit = 12;
    int openFailures = 0;  // the next WaveOutOpen calls that fail
    int emulated = 0;      // the next opened devices that describe themselves as emulated
    uint32_t allocated = 0;
    uint32_t driver = 0;   // the fake DIG_DRIVER (a real block: the image reads +0xa8)
    int32_t Draw(int n) { return int32_t(rng() % uint32_t(n)); }
    int32_t Status() {
        static const int32_t v[] = {2, 4, 8, 4, 2, 1, 4, 8};
        return v[Draw(8)];
    }
};

std::vector<std::string>* g_log = nullptr;
FakeMiles* g_fake = nullptr;
void Log(const std::string& s) { g_log->push_back(s); }
std::string N(int64_t v) { return std::to_string(v); }

// The samples: the image's fakes (0x34 bytes) and ours, by index.
constexpr int kSamples = 6;
const char* const kSampleNames[kSamples] = {"a.wav", "b.wav", "c.wav", "d.wav", "e.wav", "f.wav"};
alignas(4) uint8_t g_refSample[kSamples][0x34];
uint8_t g_refData[kSamples][16];
std::unique_ptr<h3::res::SampleResource> g_ours[kSamples];
int SampleOfData(const void* p) {
    for (int i = 0; i < kSamples; ++i)
        if (p == g_refData[i] || (g_ours[i] && !g_ours[i]->data.empty() && p == g_ours[i]->data.data())) return i;
    return -1;
}
int RefSampleIndex(const void* p) {
    for (int i = 0; i < kSamples; ++i)
        if (p == g_refSample[i]) return i;
    return -1;
}
int OurSampleIndex(const void* p) {
    for (int i = 0; i < kSamples; ++i)
        if (p == g_ours[i].get()) return i;
    return -1;
}

// ---- The fake's calls (the recorders of both sides go through these).
namespace fk {
void Startup() { Log("startup"); }
void Shutdown() { Log("shutdown"); }
int32_t SetPreference(uint32_t n, int32_t v) {
    Log("set_preference " + N(n) + " " + N(v));
    const int32_t old = g_fake->prefs[n];
    g_fake->prefs[n] = v;
    return old;
}
int32_t GetPreference(uint32_t n) {
    Log("get_preference " + N(n));
    return g_fake->prefs[n];
}
void Hwnd() { Log("hwnd"); }
int32_t WaveOutOpen(uint32_t* driver, int32_t id, const uint8_t* format) {
    char hex[40] = {};
    for (int i = 0; i < 16; ++i) std::snprintf(hex + 2 * i, 3, "%02x", format[i]);
    Log("waveOutOpen " + N(id) + " " + hex);
    if (g_fake->openFailures > 0) {
        --g_fake->openFailures;
        return 1;
    }
    *driver = g_fake->driver;
    return 0;
}
void WaveOutClose(uint32_t d) { Log("waveOutClose " + N(d == g_fake->driver)); }
void DigitalConfiguration(uint32_t d, char* string) {
    Log("digital_configuration " + N(d == g_fake->driver));
    std::strcpy(string, g_fake->emulated > 0 ? "Emulated" : "Real");
    if (g_fake->emulated > 0) --g_fake->emulated;
}
uint32_t Allocate(uint32_t d) {
    Log("allocate " + N(d == g_fake->driver));
    if (int(g_fake->allocated) >= g_fake->handleLimit) return 0;
    return 0x7000 + ++g_fake->allocated;
}
void InitSample(uint32_t s) { Log("init_sample " + N(s)); }
void SetSampleFile(uint32_t s, const void* f, int32_t b) { Log("set_sample_file " + N(s) + " " + N(SampleOfData(f)) + " " + N(b)); }
void SetSampleLoop(uint32_t s, int32_t c) { Log("set_sample_loop_count " + N(s) + " " + N(c)); }
void SetSampleVolume(uint32_t s, int32_t v) { Log("set_sample_volume " + N(s) + " " + N(v)); }
void StartSample(uint32_t s) { Log("start_sample " + N(s)); }
void StopSample(uint32_t s) { Log("stop_sample " + N(s)); }
void ResumeSample(uint32_t s) { Log("resume_sample " + N(s)); }
void EndSample(uint32_t s) { Log("end_sample " + N(s)); }
int32_t SampleStatus(uint32_t s) {
    const int32_t v = g_fake->Status();
    Log("sample_status " + N(s) + " -> " + N(v));
    return v;
}
int32_t SampleVolume(uint32_t s) {
    const int32_t v = g_fake->Draw(128);
    Log("sample_volume " + N(s) + " -> " + N(v));
    return v;
}
void Serve() { Log("serve"); }
uint32_t OpenStream(uint32_t d, const char* name, int32_t mem) {
    const uint32_t s = g_fake->Draw(5) ? 0x9000 + uint32_t(g_fake->Draw(100)) : 0;
    Log(std::string("open_stream ") + N(d == g_fake->driver) + " " + name + " " + N(mem) + " -> " + N(s));
    return s;
}
void CloseStream(uint32_t s) { Log("close_stream " + N(s)); }
void StartStream(uint32_t s) { Log("start_stream " + N(s)); }
void PauseStream(uint32_t s, int32_t o) { Log("pause_stream " + N(s) + " " + N(o)); }
int32_t StreamStatus(uint32_t s) {
    const int32_t v = g_fake->Status();
    Log("stream_status " + N(s) + " -> " + N(v));
    return v;
}
void SetStreamVolume(uint32_t s, int32_t v) { Log("set_stream_volume " + N(s) + " " + N(v)); }
int32_t StreamVolume(uint32_t s) {
    static const int32_t v[] = {0, 127, 100, 3, 64, 1, 55, 2};
    const int32_t r = v[g_fake->Draw(8)];
    Log("stream_volume " + N(s) + " -> " + N(r));
    return r;
}
void SetStreamLoop(uint32_t s, int32_t c) { Log("set_stream_loop_count " + N(s) + " " + N(c)); }
int32_t StreamPosition(uint32_t s) {
    const int32_t v = g_fake->Draw(100000);
    Log("stream_position " + N(s) + " -> " + N(v));
    return v;
}
void SetStreamPosition(uint32_t s, int32_t o) { Log("set_stream_position " + N(s) + " " + N(o)); }
void ServiceStream(uint32_t s, int32_t f) { Log("service_stream " + N(s) + " " + N(f)); }
void BufferVolume(uint32_t buffer, int32_t v) { Log("buffer_set_volume " + N(buffer != 0) + " " + N(v)); }
void SmackUse(uint32_t d) { Log("smack_use_mss " + N(d == g_fake->driver)); }
void BinkUse(uint32_t d) { Log("bink_use_miles " + N(d == g_fake->driver)); }
void Sleep(uint32_t ms) { Log("sleep " + N(ms)); }
}  // namespace fk

// ---- The image's side: stdcall import replacements and patched functions.
namespace img {
void __stdcall Startup() { fk::Startup(); }
void __stdcall Shutdown() { fk::Shutdown(); }
int32_t __stdcall SetPreference(uint32_t n, int32_t v) { return fk::SetPreference(n, v); }
int32_t __stdcall GetPreference(uint32_t n) { return fk::GetPreference(n); }
uint32_t __stdcall Hwnd() { fk::Hwnd(); return 0; }
int32_t __stdcall WaveOutOpen(uint32_t* d, void* lph, int32_t id, const uint8_t* fmt) {
    if (lph) Log("waveOutOpen lphWaveOut");
    return fk::WaveOutOpen(d, id, fmt);
}
void __stdcall WaveOutClose(uint32_t d) { fk::WaveOutClose(d); }
int32_t __stdcall DigitalConfiguration(uint32_t d, int32_t* rate, int32_t* format, char* s) {
    if (rate || format) Log("digital_configuration pointers");
    fk::DigitalConfiguration(d, s);
    return 0;
}
uint32_t __stdcall Allocate(uint32_t d) { return fk::Allocate(d); }
void __stdcall InitSample(uint32_t s) { fk::InitSample(s); }
void __stdcall SetSampleFile(uint32_t s, const void* f, int32_t b) { fk::SetSampleFile(s, f, b); }
void __stdcall SetSampleLoop(uint32_t s, int32_t c) { fk::SetSampleLoop(s, c); }
void __stdcall SetSampleVolume(uint32_t s, int32_t v) { fk::SetSampleVolume(s, v); }
void __stdcall StartSample(uint32_t s) { fk::StartSample(s); }
void __stdcall StopSample(uint32_t s) { fk::StopSample(s); }
void __stdcall ResumeSample(uint32_t s) { fk::ResumeSample(s); }
void __stdcall EndSample(uint32_t s) { fk::EndSample(s); }
int32_t __stdcall SampleStatus(uint32_t s) { return fk::SampleStatus(s); }
int32_t __stdcall SampleVolume(uint32_t s) { return fk::SampleVolume(s); }
void __stdcall Serve() { fk::Serve(); }
uint32_t __stdcall OpenStream(uint32_t d, const char* n, int32_t m) { return fk::OpenStream(d, n, m); }
void __stdcall CloseStream(uint32_t s) { fk::CloseStream(s); }
void __stdcall StartStream(uint32_t s) { fk::StartStream(s); }
void __stdcall PauseStream(uint32_t s, int32_t o) { fk::PauseStream(s, o); }
int32_t __stdcall StreamStatus(uint32_t s) { return fk::StreamStatus(s); }
void __stdcall SetStreamVolume(uint32_t s, int32_t v) { fk::SetStreamVolume(s, v); }
int32_t __stdcall StreamVolume(uint32_t s) { return fk::StreamVolume(s); }
void __stdcall SetStreamLoop(uint32_t s, int32_t c) { fk::SetStreamLoop(s, c); }
int32_t __stdcall StreamPosition(uint32_t s) { return fk::StreamPosition(s); }
void __stdcall SetStreamPosition(uint32_t s, int32_t o) { fk::SetStreamPosition(s, o); }
void __stdcall ServiceStream(uint32_t s, int32_t f) { fk::ServiceStream(s, f); }
int32_t __stdcall SmackUse(uint32_t d) { fk::SmackUse(d); return 1; }
void* __stdcall BinkSetSoundSystem(void* open, uint32_t d) {
    if (open != reinterpret_cast<void*>(uintptr_t(At<uint32_t>(0x63a3bc)))) Log("bink: not BinkOpenMiles");
    fk::BinkUse(d);
    return nullptr;
}
void __stdcall Sleep(uint32_t ms) { fk::Sleep(ms); }
// IDirectSoundBuffer::SetVolume (vtable slot 15).
long __stdcall BufferSetVolume(void* self, long v) {
    fk::BufferVolume(uint32_t(uintptr_t(self)), v);
    return 0;
}

struct Thread {
    uint32_t entry;
    void* arg;
};
std::vector<Thread> g_threads;
uintptr_t __cdecl BeginThread(uint32_t entry, unsigned, void* arg) {
    const char* n = entry == kProcessStopAndPlay ? "stop_and_play" : entry == kProcessMp3Stop ? "mp3_stop"
                    : entry == kWaitEndThread ? "wait_end" : "?";
    Log(std::string("thread ") + n);
    g_threads.push_back({entry, arg});
    return 1;
}
uint32_t g_clock = 1000;
uint32_t __cdecl GameTime() {
    g_clock += 7;
    Log("time");
    return g_clock;
}
void __cdecl ProcessMessage() { Log("process_message"); }
void __cdecl PollSound() { Log("poll_sound"); }
std::vector<int32_t> g_randoms;
size_t g_randomAt = 0;
int32_t __fastcall Random(int32_t lo, int32_t hi) {
    const int32_t v = g_randoms.empty() ? lo : g_randoms[g_randomAt++ % g_randoms.size()];
    Log("random " + N(lo) + " " + N(hi) + " -> " + N(v));
    return v;
}
void __cdecl VideoShutDown() { Log("video_shut_down"); }
bool g_missing = false;  // GetSample finds nothing
void __fastcall Dispose(void* sample, void*) { Log("dispose " + N(RefSampleIndex(sample))); }
const void* g_sampleVtable[4] = {nullptr, reinterpret_cast<const void*>(&Dispose), nullptr, nullptr};
void* __fastcall GetSample(const char* name) {
    for (int i = 0; i < kSamples; ++i)
        if (!g_missing && std::strcmp(name, kSampleNames[i]) == 0) {
            Log("get_sample " + N(i));
            return g_refSample[i];
        }
    Log(std::string("get_sample ? ") + name);
    return nullptr;
}
}  // namespace img

// ---- Our side.
class OurMiles : public MilesApi {
public:
    void Startup() override { fk::Startup(); }
    void Shutdown() override { fk::Shutdown(); }
    int32_t SetPreference(uint32_t n, int32_t v) override { return fk::SetPreference(n, v); }
    int32_t GetPreference(uint32_t n) override { return fk::GetPreference(n); }
    void Hwnd() override { fk::Hwnd(); }
    int32_t WaveOutOpen(MilesHandle* d, int32_t id, const uint8_t* fmt) override { return fk::WaveOutOpen(d, id, fmt); }
    void WaveOutClose(MilesHandle d) override { fk::WaveOutClose(d); }
    void DigitalConfiguration(MilesHandle d, char* s) override { fk::DigitalConfiguration(d, s); }
    MilesHandle AllocateSampleHandle(MilesHandle d) override { return fk::Allocate(d); }
    void InitSample(MilesHandle s) override { fk::InitSample(s); }
    void SetSampleFile(MilesHandle s, const void* f, int32_t b) override { fk::SetSampleFile(s, f, b); }
    void SetSampleLoopCount(MilesHandle s, int32_t c) override { fk::SetSampleLoop(s, c); }
    void SetSampleVolume(MilesHandle s, int32_t v) override { fk::SetSampleVolume(s, v); }
    void StartSample(MilesHandle s) override { fk::StartSample(s); }
    void StopSample(MilesHandle s) override { fk::StopSample(s); }
    void ResumeSample(MilesHandle s) override { fk::ResumeSample(s); }
    void EndSample(MilesHandle s) override { fk::EndSample(s); }
    int32_t SampleStatus(MilesHandle s) override { return fk::SampleStatus(s); }
    int32_t SampleVolume(MilesHandle s) override { return fk::SampleVolume(s); }
    void Serve() override { fk::Serve(); }
    MilesHandle OpenStream(MilesHandle d, const char* n, int32_t m) override { return fk::OpenStream(d, n, m); }
    void CloseStream(MilesHandle s) override { fk::CloseStream(s); }
    void StartStream(MilesHandle s) override { fk::StartStream(s); }
    void PauseStream(MilesHandle s, int32_t o) override { fk::PauseStream(s, o); }
    int32_t StreamStatus(MilesHandle s) override { return fk::StreamStatus(s); }
    void SetStreamVolume(MilesHandle s, int32_t v) override { fk::SetStreamVolume(s, v); }
    int32_t StreamVolume(MilesHandle s) override { return fk::StreamVolume(s); }
    void SetStreamLoopCount(MilesHandle s, int32_t c) override { fk::SetStreamLoop(s, c); }
    int32_t StreamPosition(MilesHandle s) override { return fk::StreamPosition(s); }
    void SetStreamPosition(MilesHandle s, int32_t o) override { fk::SetStreamPosition(s, o); }
    void ServiceStream(MilesHandle s, int32_t f) override { fk::ServiceStream(s, f); }
    uint32_t DriverBuffer(MilesHandle d) override { return d ? At<uint32_t>(d + 0xa8) : 0; }
    void SetBufferVolume(uint32_t b, int32_t v) override { fk::BufferVolume(b, v); }
    void SmackSoundUseMss(MilesHandle d) override { fk::SmackUse(d); }
    void BinkSoundUseMiles(MilesHandle d) override { fk::BinkUse(d); }
};

class OurHost : public SoundHost {
public:
    struct Thread {
        SoundThread entry;
        void* arg;
    };
    std::vector<Thread> threads;
    uint32_t clock = 1000;
    std::vector<int32_t> randoms;
    size_t randomAt = 0;
    bool missing = false;
    void Sleep(uint32_t ms) override { fk::Sleep(ms); }
    uint32_t Time() override {
        clock += 7;
        Log("time");
        return clock;
    }
    void ProcessWindowsMessage() override { Log("process_message"); }
    void PollSound() override { Log("poll_sound"); }
    int32_t Random(int32_t lo, int32_t hi) override {
        const int32_t v = randoms.empty() ? lo : randoms[randomAt++ % randoms.size()];
        Log("random " + N(lo) + " " + N(hi) + " -> " + N(v));
        return v;
    }
    void VideoShutDown() override { Log("video_shut_down"); }
    void BeginThread(SoundThread e, void* arg) override {
        Log(std::string("thread ") + (e == SoundThread::StopAndPlayMp3 ? "stop_and_play"
                                      : e == SoundThread::Mp3Stop  ? "mp3_stop"
                                                                   : "wait_end"));
        threads.push_back({e, arg});
    }
    h3::res::SampleResource* GetSample(const char* name) override {
        for (int i = 0; i < kSamples; ++i)
            if (!missing && std::strcmp(name, kSampleNames[i]) == 0) {
                Log("get_sample " + N(i));
                return g_ours[i].get();
            }
        Log(std::string("get_sample ? ") + name);
        return nullptr;
    }
    void DisposeSample(h3::res::SampleResource* s) override { Log("dispose " + N(OurSampleIndex(s))); }
};

// Swaps one import table slot, restored on destruction.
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

// A global's bytes restored on destruction.
class Saved {
public:
    Saved(uint32_t at, size_t n) : p_(reinterpret_cast<uint8_t*>(uintptr_t(at))), bytes_(p_, p_ + n) {}
    ~Saved() { std::memcpy(p_, bytes_.data(), bytes_.size()); }

private:
    uint8_t* p_;
    std::vector<uint8_t> bytes_;
};

// The image's manager object and globals into a SoundState (the fields the port keeps).
void ReadImage(const uint8_t* m, SoundState& s) {
    auto u32 = [&](uint32_t off) { return *reinterpret_cast<const uint32_t*>(m + off); };
    s.id = int32_t(u32(0xc));
    s.priority = int32_t(u32(0x10));
    s.mgrName = std::string(reinterpret_cast<const char*>(m + 0x14), strnlen(reinterpret_cast<const char*>(m + 0x14), 32));
    s.status = int32_t(u32(0x34));
    s.mssHandle = int32_t(u32(0x38));
    s.ds = u32(0x3c);
    s.samples = int32_t(u32(0x40));
    for (int i = 0; i < kSampleHandles; ++i) s.sampleHandles[size_t(i)] = u32(0x44 + 4 * i);
    s.sampleNum = int32_t(u32(0x7c));
    s.currentTerrainMusic = int8_t(m[0x80]);
    s.playSounds = int32_t(u32(0x84));
    s.changeSounds = int32_t(u32(0x88));
    s.mp3Playing = m[0x8c];
    s.noSound = At<int32_t>(kNoSound);
    std::memcpy(s.driverState.data(), reinterpret_cast<void*>(uintptr_t(kDriverState)), 28);
    std::memcpy(s.wasPlaying.data(), reinterpret_cast<void*>(uintptr_t(kWasPlaying)), 56);
    s.mp3Stream = At<uint32_t>(kMp3Stream);
    std::memcpy(s.currentStream.data(), reinterpret_cast<void*>(uintptr_t(kCurrentStream)), kStreamName);
    std::memcpy(s.waitingStream.data(), reinterpret_cast<void*>(uintptr_t(kWaitingStream)), kStreamName);
    s.currentLoop = At<int32_t>(kCurrentLoop);
    s.waitingLoop = At<int32_t>(kWaitingLoop);
    std::memcpy(s.channels.data(), reinterpret_cast<void*>(uintptr_t(kChannels)), 48);
    s.sampleWorkerCount = At<int32_t>(kWorkers);
    for (int i = 0; i < kResumePositions; ++i) {
        std::memcpy(s.resumePositions[size_t(i)].name.data(), reinterpret_cast<void*>(uintptr_t(kResume + 0x108 * i)), kStreamName);
        s.resumePositions[size_t(i)].position = At<int32_t>(kResume + 0x108 * i + 0x104);
    }
    s.resumePositionCount = At<int32_t>(kResumeCount);
    s.sampleRate = At<int32_t>(kRate);
    s.bitsPerSample = At<int32_t>(kRate + 4);
    s.outputChannels = At<int32_t>(kRate + 8);
    std::memcpy(s.waveFormat.data(), reinterpret_cast<void*>(uintptr_t(kWaveFormat)), 16);
    s.skipDigitalDriverOpen = At<int32_t>(kSkipDriver);
}

// Our state's globals into the image (the manager object itself is kept by the image's own constructor / open).
void WriteGlobals(const SoundState& s) {
    At<int32_t>(kNoSound) = s.noSound;
    std::memcpy(reinterpret_cast<void*>(uintptr_t(kDriverState)), s.driverState.data(), 28);
    std::memcpy(reinterpret_cast<void*>(uintptr_t(kWasPlaying)), s.wasPlaying.data(), 56);
    At<uint32_t>(kMp3Stream) = s.mp3Stream;
    std::memcpy(reinterpret_cast<void*>(uintptr_t(kCurrentStream)), s.currentStream.data(), kStreamName);
    std::memcpy(reinterpret_cast<void*>(uintptr_t(kWaitingStream)), s.waitingStream.data(), kStreamName);
    At<int32_t>(kCurrentLoop) = s.currentLoop;
    At<int32_t>(kWaitingLoop) = s.waitingLoop;
    std::memcpy(reinterpret_cast<void*>(uintptr_t(kChannels)), s.channels.data(), 48);
    At<int32_t>(kWorkers) = s.sampleWorkerCount;
    for (int i = 0; i < kResumePositions; ++i) {
        std::memcpy(reinterpret_cast<void*>(uintptr_t(kResume + 0x108 * i)), s.resumePositions[size_t(i)].name.data(), kStreamName);
        At<int32_t>(kResume + 0x108 * i + 0x104) = s.resumePositions[size_t(i)].position;
    }
    At<int32_t>(kResumeCount) = s.resumePositionCount;
    At<int32_t>(kRate) = s.sampleRate;
    At<int32_t>(kRate + 4) = s.bitsPerSample;
    At<int32_t>(kRate + 8) = s.outputChannels;
    std::memcpy(reinterpret_cast<void*>(uintptr_t(kWaveFormat)), s.waveFormat.data(), 16);
    At<int32_t>(kSkipDriver) = s.skipDigitalDriverOpen;
}

std::string Compare(const SoundState& a, const SoundState& b) {
#define CMP(f) \
    if (!(a.f == b.f)) return #f;
    CMP(id) CMP(priority) CMP(status) CMP(mssHandle) CMP(ds) CMP(samples) CMP(sampleHandles) CMP(sampleNum)
    CMP(currentTerrainMusic) CMP(playSounds) CMP(changeSounds) CMP(mp3Playing) CMP(noSound) CMP(driverState)
    CMP(wasPlaying) CMP(mp3Stream) CMP(currentLoop) CMP(waitingLoop) CMP(sampleWorkerCount)
    CMP(resumePositionCount) CMP(sampleRate) CMP(bitsPerSample) CMP(outputChannels) CMP(waveFormat)
    CMP(skipDigitalDriverOpen)
#undef CMP
    if (a.status && a.mgrName != b.mgrName) return "mgrName";
    if (std::strcmp(a.currentStream.data(), b.currentStream.data()) != 0) return "currentStream";
    if (std::strcmp(a.waitingStream.data(), b.waitingStream.data()) != 0) return "waitingStream";
    for (int i = 0; i < kSoundChannels; ++i)
        if (a.channels[size_t(i)].first != b.channels[size_t(i)].first || a.channels[size_t(i)].last != b.channels[size_t(i)].last ||
            a.channels[size_t(i)].next != b.channels[size_t(i)].next)
            return "channels " + N(i);
    for (int i = 0; i < a.resumePositionCount && i < kResumePositions; ++i)
        if (std::strcmp(a.resumePositions[size_t(i)].name.data(), b.resumePositions[size_t(i)].name.data()) != 0 ||
            a.resumePositions[size_t(i)].position != b.resumePositions[size_t(i)].position)
            return "resume position " + N(i);
    return "";
}

}  // namespace

TEST(Diff_SoundManager) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    int bad = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };

    // The tables.
    for (int i = 0; i < 9; ++i)
        if (std::strcmp(reinterpret_cast<const char*>(uintptr_t(At<uint32_t>(0x684ae8 + 4 * i))), kTerrainMusic[size_t(i)]) != 0)
            fail("terrain music " + N(i));
    for (int i = 0; i < 12; ++i)
        if (At<uint8_t>(0x678330 + i) != kTerrainMusicIds[size_t(i)]) fail("terrain music id " + N(i));
    {
        SoundState fresh;
        const SoundChannelRange* t = reinterpret_cast<const SoundChannelRange*>(uintptr_t(kChannels));
        for (int i = 0; i < 3; ++i)  // the last row's end is open's (the image's earlySetup may have run it)
            if (t[i].first != fresh.channels[size_t(i)].first || t[i].last != fresh.channels[size_t(i)].last)
                fail("channel range " + N(i));
    }

    // The traps.
    std::vector<std::unique_ptr<IatSwap>> iat;
    const std::pair<uint32_t, const void*> slots[] = {
        {0x63a3c4, reinterpret_cast<const void*>(&img::SetSampleVolume)},
        {0x63a3c8, reinterpret_cast<const void*>(&img::StartSample)},
        {0x63a3cc, reinterpret_cast<const void*>(&img::InitSample)},
        {0x63a3d0, reinterpret_cast<const void*>(&img::StreamStatus)},
        {0x63a3d4, reinterpret_cast<const void*>(&img::Serve)},
        {0x63a3d8, reinterpret_cast<const void*>(&img::SetStreamVolume)},
        {0x63a3dc, reinterpret_cast<const void*>(&img::Allocate)},
        {0x63a3e0, reinterpret_cast<const void*>(&img::WaveOutClose)},
        {0x63a3e4, reinterpret_cast<const void*>(&img::GetPreference)},
        {0x63a3e8, reinterpret_cast<const void*>(&img::DigitalConfiguration)},
        {0x63a3ec, reinterpret_cast<const void*>(&img::StreamVolume)},
        {0x63a3f0, reinterpret_cast<const void*>(&img::StreamPosition)},
        {0x63a3f4, reinterpret_cast<const void*>(&img::SetStreamLoop)},
        {0x63a3f8, reinterpret_cast<const void*>(&img::OpenStream)},
        {0x63a3fc, reinterpret_cast<const void*>(&img::StartStream)},
        {0x63a400, reinterpret_cast<const void*>(&img::SetStreamPosition)},
        {0x63a404, reinterpret_cast<const void*>(&img::Hwnd)},
        {0x63a408, reinterpret_cast<const void*>(&img::SetSampleFile)},
        {0x63a40c, reinterpret_cast<const void*>(&img::SetSampleLoop)},
        {0x63a410, reinterpret_cast<const void*>(&img::ServiceStream)},
        {0x63a414, reinterpret_cast<const void*>(&img::SampleVolume)},
        {0x63a418, reinterpret_cast<const void*>(&img::PauseStream)},
        {0x63a41c, reinterpret_cast<const void*>(&img::WaveOutOpen)},
        {0x63a420, reinterpret_cast<const void*>(&img::StopSample)},
        {0x63a424, reinterpret_cast<const void*>(&img::SampleStatus)},
        {0x63a428, reinterpret_cast<const void*>(&img::ResumeSample)},
        {0x63a42c, reinterpret_cast<const void*>(&img::CloseStream)},
        {0x63a430, reinterpret_cast<const void*>(&img::EndSample)},
        {0x63a434, reinterpret_cast<const void*>(&img::Shutdown)},
        {0x63a438, reinterpret_cast<const void*>(&img::Startup)},
        {0x63a43c, reinterpret_cast<const void*>(&img::SetPreference)},
        {0x63a450, reinterpret_cast<const void*>(&img::SmackUse)},
        {0x63a3b8, reinterpret_cast<const void*>(&img::BinkSetSoundSystem)},
        {0x63a0a8, reinterpret_cast<const void*>(&img::Sleep)},
    };
    for (const auto& s : slots) iat.push_back(std::make_unique<IatSwap>(s.first, s.second));
    std::vector<std::unique_ptr<uistand::BytePatch>> patches;
    auto jump = [&](uint32_t at, const void* fn) { patches.push_back(std::make_unique<uistand::BytePatch>(at, uistand::Jump(at, fn))); };
    jump(kBeginThread, reinterpret_cast<const void*>(&img::BeginThread));
    patches.push_back(std::make_unique<uistand::BytePatch>(kEndThread, std::vector<uint8_t>{0xC3}));
    jump(kGameTime, reinterpret_cast<const void*>(&img::GameTime));
    jump(kProcessMessage, reinterpret_cast<const void*>(&img::ProcessMessage));
    jump(kPollSound, reinterpret_cast<const void*>(&img::PollSound));
    jump(kRandom, reinterpret_cast<const void*>(&img::Random));
    jump(kVideoShutDown, reinterpret_cast<const void*>(&img::VideoShutDown));
    jump(kGetSample, reinterpret_cast<const void*>(&img::GetSample));
    Saved savedGlobals[] = {{kSoundManager, 4}, {kNoSound, 4},       {kDriverState, 28},  {kWasPlaying, 56},
                            {kMp3Stream, 4},    {kCurrentStream, 260}, {kWaitingStream, 260}, {kCurrentLoop, 4},
                            {kWaitingLoop, 4},  {kChannels, 48},     {kWorkers, 4},       {kResume, 0x108 * 50},
                            {kResumeCount, 4},  {kRate, 12},         {kWaveFormat, 16},   {kSkipDriver, 4},
                            {kGoSolo, 1},       {kShutDownDone, 1},  {kForeground, 1},    {kSoundVolume, 4},
                            {kMusicVolume, 4},  {kCombatManager, 4}, {kAdvManager, 4}};
    (void)savedGlobals;

    // The fake driver (the image reads its DirectSound buffer at +0xa8) and the buffer's COM object.
    alignas(4) static uint8_t driverBlock[0x100];
    alignas(4) static uint8_t combat[0x40], adv[0x60];
    static const void* bufferVtable[16] = {};
    bufferVtable[15] = reinterpret_cast<const void*>(&img::BufferSetVolume);
    static const void* bufferObject = bufferVtable;
    At<uint32_t>(kCombatManager) = uint32_t(uintptr_t(combat));
    At<uint32_t>(kAdvManager) = uint32_t(uintptr_t(adv));

    std::mt19937 rng(20261106);
    auto r = [&](int n) { return int(rng() % uint32_t(n)); };
    static const int32_t kVolumes[] = {0, 1, 2, 5, 9, 10, 11, -1, 3};
    const char* const kTracks[] = {"Grass", "Water", "combat01", "MainMenu", "AITheme0", "Lava"};

    int runs = 0, steps = 0, threadsRun = 0, refused = 0, pastTerrain = 0;
    std::map<std::string, int> opCount;
    for (int run = 0; run < 320 && bad < 10; ++run) {
        ++runs;
        // Runs 160.. are the focused profile: the shut-down flag, no sound and the play-sounds switch far more often
        // (the arms the music volume, the pauses, startMP3 and the stop-and-play thread take only then).
        const bool focus = run >= 160;
        // Fresh state on both sides: the fake samples, the globals from a fresh SoundState (some varied).
        SoundState ours;
        SoundGame game;
        ours.sampleRate = r(4) ? 44100 : 22050;
        ours.bitsPerSample = r(5) ? 16 : 8;
        ours.outputChannels = r(4) ? 2 : 1;
        ours.skipDigitalDriverOpen = r(12) == 0;
        ours.noSound = r(focus ? 4 : 15) == 0;
        alignas(4) uint8_t mgr[0xd8] = {};
        std::vector<std::string> refLog, ourLog;
        FakeMiles refFake, ourFake;
        const uint32_t seed = rng();
        for (FakeMiles* f : {&refFake, &ourFake}) {
            f->rng.seed(seed);
            f->handleLimit = r(6) ? 12 : r(13);
            f->openFailures = r(3) ? 0 : r(5);
            f->emulated = r(3) ? 0 : r(3);
            f->driver = uint32_t(uintptr_t(driverBlock));
        }
        std::memset(driverBlock, 0, sizeof driverBlock);
        if (r(3) == 0) At<uint32_t>(uint32_t(uintptr_t(driverBlock)) + 0xa8) = uint32_t(uintptr_t(&bufferObject));
        ourFake.handleLimit = refFake.handleLimit, ourFake.openFailures = refFake.openFailures, ourFake.emulated = refFake.emulated;
        std::vector<int32_t> randoms = {1, 2, 3, 4, 4, 1};
        img::g_randoms = randoms;
        img::g_randomAt = 0;
        img::g_threads.clear();
        img::g_clock = 1000;
        for (int i = 0; i < kSamples; ++i) {
            std::memset(g_refSample[i], 0, 0x34);
            *reinterpret_cast<uint32_t*>(g_refSample[i]) = uint32_t(uintptr_t(img::g_sampleVtable));
            *reinterpret_cast<uint32_t*>(g_refSample[i] + 0x20) = uint32_t(uintptr_t(g_refData[i]));
            *reinterpret_cast<int32_t*>(g_refSample[i] + 0x24) = 16;
            g_ours[i] = std::make_unique<h3::res::SampleResource>(kSampleNames[i]);
            g_ours[i]->data.assign(16, uint8_t(i));
        }
        auto setSample = [&](int i, int32_t channel, int32_t volume, int32_t looping) {
            *reinterpret_cast<int32_t*>(g_refSample[i] + 0x28) = channel;
            *reinterpret_cast<int32_t*>(g_refSample[i] + 0x2c) = volume;
            *reinterpret_cast<int32_t*>(g_refSample[i] + 0x30) = looping;
            g_ours[i]->param0 = channel, g_ours[i]->param1 = volume, g_ours[i]->param2 = looping;
        };
        for (int i = 0; i < kSamples; ++i) setSample(i, r(4), r(5) ? r(128) : 0, r(3));
        OurMiles miles;
        OurHost host;
        host.randoms = randoms;
        SoundManager sm(ours, game, miles, host);

        auto setGame = [&]() {
            At<int32_t>(kSoundVolume) = game.soundVolume;
            At<int32_t>(kMusicVolume) = game.musicVolume;
            At<uint8_t>(kGoSolo) = game.goSolo;
            At<uint8_t>(kShutDownDone) = game.shutDownDone;
            At<uint8_t>(kForeground) = game.foregroundApp;
            *reinterpret_cast<int32_t*>(combat + 0x34) = game.combatStatus;
            *reinterpret_cast<int32_t*>(adv + 0x58) = game.lastTerrain;
        };
        game.soundVolume = kVolumes[r(9)];
        game.musicVolume = kVolumes[r(9)];
        WriteGlobals(ours);
        At<uint32_t>(kSoundManager) = uint32_t(uintptr_t(mgr));
        setGame();
        // Both sides construct and open.
        auto side = [&](bool image, auto&& fn) {
            g_log = image ? &refLog : &ourLog;
            g_fake = image ? &refFake : &ourFake;
            fn();
            g_log = nullptr;
            g_fake = nullptr;
        };
        auto check = [&](const std::string& what) {
            if (refLog != ourLog) {
                size_t i = 0;
                while (i < refLog.size() && i < ourLog.size() && refLog[i] == ourLog[i]) ++i;
                fail("run " + N(run) + " " + what + ": log differs at " + N(i) + ": image '" +
                     (i < refLog.size() ? refLog[i] : "<end>") + "', port '" + (i < ourLog.size() ? ourLog[i] : "<end>") + "'");
                return false;
            }
            SoundState theirs;
            ReadImage(mgr, theirs);
            const std::string d = Compare(theirs, ours);
            if (!d.empty()) {
                fail("run " + N(run) + " " + what + ": state " + d);
                return false;
            }
            if (At<int32_t>(kSoundVolume) != game.soundVolume || (At<uint8_t>(kGoSolo) != 0) != game.goSolo) {
                fail("run " + N(run) + " " + what + ": game globals");
                return false;
            }
            for (int i = 0; i < kSamples; ++i)
                if (*reinterpret_cast<uint32_t*>(g_refSample[i] + 0x1c) != g_ours[i]->hsample ||
                    *reinterpret_cast<int32_t*>(g_refSample[i] + 0x28) != g_ours[i]->param0) {
                    fail("run " + N(run) + " " + what + ": sample " + N(i));
                    return false;
                }
            refLog.clear();
            ourLog.clear();
            return true;
        };
        side(true, [&] { ref::CallThis<void>(kCtor, static_cast<void*>(mgr)); });
        side(false, [&] { sm.Construct(); });
        // The constructor leaves the base fields as they were (the image's base constructor clears its links);
        // compare from open on.
        side(true, [&] { ref::CallThis<int32_t>(kOpen, static_cast<void*>(mgr), r(3)); });
        side(false, [&] { sm.Open(0); });
        if (!check("open")) continue;

        for (int step = 0; step < 60 && bad < 10; ++step) {
            ++steps;
            // The game changes between the steps.
            if (r(4) == 0) game.soundVolume = kVolumes[r(9)];
            if (r(4) == 0) game.musicVolume = kVolumes[r(9)];
            if (r(8) == 0) game.goSolo = !game.goSolo;
            game.shutDownDone = r(focus ? 4 : 40) == 0;
            if (r(8) == 0) game.foregroundApp = !game.foregroundApp;
            if (r(5) == 0) game.combatStatus = r(3);
            if (r(4) == 0) game.lastTerrain = r(13) - (r(10) == 0 ? 3 : 0);
            // ADV-F33: a terrain past the table and before it, over the span TerrainMusicPastByte models and a little
            // past it.
            if (r(6) == 0) game.lastTerrain = r(0x100 + 0x50) - 0x48;
            if (r(focus ? 3 : 10) == 0) {
                const int32_t ps = r(3) ? 1 : 0;
                ours.playSounds = ps;
                *reinterpret_cast<int32_t*>(mgr + 0x84) = ps;
            }
            setGame();
            const int op = r(33);
            const MilesHandle handle = r(5) ? ours.sampleHandles[size_t(r(14))] : uint32_t(r(3) ? 0 : 0x7005);
            const int si = r(kSamples);
            std::string what;
            switch (op) {
            case 0:
                what = "close";
                side(true, [&] { ref::CallThis<void>(kClose, static_cast<void*>(mgr)); });
                side(false, [&] { sm.Close(); });
                break;
            case 1:
                what = "resumeSamples";
                side(true, [&] { ref::CallThis<void>(kResumeSamples, static_cast<void*>(mgr)); });
                side(false, [&] { sm.ResumeSamples(); });
                break;
            case 2:
                what = "pauseSamples";
                side(true, [&] { ref::CallThis<void>(kPauseSamples, static_cast<void*>(mgr)); });
                side(false, [&] { sm.PauseSamples(); });
                break;
            case 3: {
                what = "stopAllSamples";
                const int stop = r(3) - 1;
                side(true, [&] { ref::CallThis<void>(kStopAll, static_cast<void*>(mgr), stop); });
                side(false, [&] { sm.StopAllSamples(stop); });
                break;
            }
            case 4:
                what = "stopSample";
                side(true, [&] { ref::CallThis<void>(kStopSample, static_cast<void*>(mgr), handle); });
                side(false, [&] { sm.StopSample(handle); });
                break;
            case 5: {
                what = "waitSample";
                const int t = r(4) ? r(60) : -r(3);
                side(true, [&] { ref::CallThis<void>(kWaitSample, static_cast<void*>(mgr), handle, t); });
                side(false, [&] { sm.WaitSample(handle, t); });
                break;
            }
            case 6: {
                what = "modifySample";
                static const int16_t fns[] = {1, 5, 100, 0, 7, -1};
                const int16_t fn = fns[r(6)];
                const int32_t v = r(4) ? r(128) : r(1000) - 500;
                side(true, [&] { ref::CallThis<void>(kModify, static_cast<void*>(mgr), handle, int32_t(fn), v); });
                side(false, [&] { sm.ModifySample(handle, fn, v); });
                break;
            }
            case 7: {
                what = "getSampleInfo";
                static const int16_t ops[] = {1, 4, 0, 2, 5};
                const int16_t o = ops[r(5)];
                int32_t a = 0, b = 0;
                side(true, [&] { a = ref::CallThis<int32_t>(kGetInfo, static_cast<void*>(mgr), handle, int32_t(o)); });
                side(false, [&] { b = sm.GetSampleInfo(handle, o); });
                if (a != b) fail("getSampleInfo result");
                break;
            }
            case 8:
                what = "adjustSoundVolumes";
                side(true, [&] { ref::CallThis<void>(kAdjustSound, static_cast<void*>(mgr)); });
                side(false, [&] { sm.AdjustSoundVolumes(); });
                break;
            case 9:
            case 10: {
                const bool adjust = op == 9;
                what = adjust ? "adjustMusicVolumes" : "setMusicVolume";
                if (game.lastTerrain < 0 || game.lastTerrain >= 12) {
                    if (h3::av::TerrainMusicAt(game.lastTerrain)) ++pastTerrain;  // the .data around it (ADV-F33)
                }
                if (!h3::av::TerrainMusicAt(game.lastTerrain)) {
                    // A run-time global around the table (or past the modelled span): the port refuses; the step
                    // runs with a terrain in range instead.
                    ++refused;
                    game.lastTerrain = r(12);
                    setGame();
                }
                side(true, [&] { ref::CallThis<void>(adjust ? kAdjustMusic : kSetMusicVolume, static_cast<void*>(mgr)); });
                side(false, [&] { adjust ? sm.AdjustMusicVolumes() : sm.SetMusicVolume(); });
                break;
            }
            case 11: {
                what = "convertVolume";
                const int32_t v = r(4) ? r(128) : r(4000) - 2000;
                const int32_t t = r(2) ? 101 : (r(2) ? 100 : r(300));
                int32_t a = 0, b = 0;
                side(true, [&] { a = ref::CallThis<int32_t>(kConvertVolume, static_cast<void*>(mgr), v, t); });
                side(false, [&] { b = sm.ConvertVolume(v, t); });
                if (a != b) fail("convertVolume " + N(v) + " " + N(t) + ": " + N(a) + " vs " + N(b));
                break;
            }
            case 12: {
                what = "switchAmbientMusic";
                const int32_t id = r(14) - 1;
                side(true, [&] { ref::CallThis<void>(kSwitchAmbient, static_cast<void*>(mgr), id); });
                side(false, [&] { sm.SwitchAmbientMusic(id); });
                break;
            }
            case 13:
            case 14: {
                what = "memorySample";
                setSample(si, r(4), r(6) ? r(128) : 0, r(3));
                uint32_t a = 0, b = 0;
                side(true, [&] { a = ref::CallThis<uint32_t>(kMemorySample, static_cast<void*>(mgr), static_cast<void*>(g_refSample[si])); });
                side(false, [&] { b = sm.MemorySample(g_ours[si].get()); });
                if (a != b) fail("memorySample result");
                break;
            }
            case 15: {
                what = "musicPlaying";
                int32_t a = 0, b = 0;
                side(true, [&] { a = ref::CallThis<int32_t>(kMusicPlaying, static_cast<void*>(mgr)); });
                side(false, [&] { b = sm.MusicPlaying(); });
                if (a != b) fail("musicPlaying");
                break;
            }
            case 16:
                what = "serviceSounds";
                side(true, [&] { ref::CallThis<void>(kServiceSounds, static_cast<void*>(mgr)); });
                side(false, [&] { sm.ServiceSounds(); });
                break;
            case 17:
                what = "resumeStream";
                side(true, [&] { ref::CallThis<void>(kResumeStream, static_cast<void*>(mgr)); });
                side(false, [&] { sm.ResumeStream(); });
                break;
            case 18:
            case 19:
            case 20: {
                what = "startMP3";
                std::string name = kTracks[r(6)];
                if (r(4) == 0) name = ours.currentStream.data();
                if (r(6) == 0) name = ours.waitingStream.data();
                const int loop = r(3) ? 0 : r(3);
                const int stop = r(2);
                side(true, [&] { ref::CallThis<void>(kStartMp3, static_cast<void*>(mgr), name.c_str(), loop, stop); });
                side(false, [&] { sm.StartMp3(name.c_str(), loop, uint8_t(stop)); });
                break;
            }
            case 21:
                what = "stopMP3";
                side(true, [&] { ref::CallThis<void>(kStopMp3, static_cast<void*>(mgr)); });
                side(false, [&] { sm.StopMp3(); });
                break;
            case 22:
                what = "threadStopMP3";
                side(true, [&] { ref::CallThis<void>(kThreadStopMp3, static_cast<void*>(mgr)); });
                side(false, [&] { sm.ThreadStopMp3(); });
                break;
            case 23:
            case 24: {
                // The started threads, oldest first.
                what = "threads";
                if (img::g_threads.size() != host.threads.size()) {
                    fail("run " + N(run) + ": thread count");
                    break;
                }
                const auto refThreads = img::g_threads;
                const auto ourThreads = host.threads;
                img::g_threads.clear();
                host.threads.clear();
                for (size_t t = 0; t < refThreads.size(); ++t) {
                    ++threadsRun;
                    side(true, [&] { ref::CallCdecl<void>(refThreads[t].entry, refThreads[t].arg); });
                    side(false, [&] {
                        switch (ourThreads[t].entry) {
                        case SoundThread::StopAndPlayMp3: sm.ProcessStopAndPlayMp3(); break;
                        case SoundThread::Mp3Stop: sm.ProcessMp3Stop(); break;
                        case SoundThread::WaitEndSample: sm.WaitEndSampleThread(static_cast<LaunchedSample*>(ourThreads[t].arg)); break;
                        }
                    });
                }
                break;
            }
            case 25: {
                what = "loadPlaySample";
                img::g_missing = host.missing = r(6) == 0;
                const char* name = r(8) ? kSampleNames[si] : nullptr;
                uint64_t a = 0;
                Sample2 b;
                side(true, [&] { a = ref::CallFast<uint64_t>(kLoadPlaySample, name); });
                side(false, [&] { b = sm.LoadPlaySample(name); });
                const int ai = RefSampleIndex(reinterpret_cast<void*>(uintptr_t(uint32_t(a))));
                if (ai != OurSampleIndex(b.resource) || uint32_t(a >> 32) != b.playing) fail("loadPlaySample result");
                break;
            }
            case 26:
            case 27: {
                const bool wait = op == 26;
                what = wait ? "waitEndSample" : "clearMemSample";
                struct Pair {
                    uint32_t res, play;
                } p{r(5) ? uint32_t(uintptr_t(g_refSample[si])) : 0u, handle};
                Sample2 s{p.res ? g_ours[si].get() : nullptr, handle};
                const int t = r(4) ? r(40) : -1;
                if (wait) {
                    side(true, [&] { ref::CallFast<void>(kWaitEndSample, p, t); });
                    side(false, [&] { sm.WaitEndSample(s, t); });
                } else {
                    side(true, [&] { ref::CallFast<void>(kClearMemSample, p); });
                    side(false, [&] { sm.ClearMemSample(s); });
                }
                break;
            }
            case 28: {
                what = "launchSample";
                img::g_missing = host.missing = r(6) == 0;
                const char* name = r(10) ? kSampleNames[si] : nullptr;
                const int t = r(4) ? r(400) : -1;
                const int ch = r(4);
                side(true, [&] { ref::CallFast<void>(kLaunchSample, name, t, ch); });
                side(false, [&] { sm.LaunchSample(name, t, ch); });
                break;
            }
            case 30:
                what = "startAITheme";
                side(true, [&] { ref::CallCdecl<void>(kStartAiTheme); });
                side(false, [&] { sm.StartAiTheme(); });
                break;
            case 31:
                what = "turnOnAIMusic";
                side(true, [&] { ref::CallThis<void>(kTurnOnAiMusic, static_cast<void*>(nullptr)); });
                side(false, [&] { sm.TurnOnAiMusic(); });
                break;
            case 32:
                what = "turnOffAIMusic";
                side(true, [&] { ref::CallThis<void>(kTurnOffAiMusic, static_cast<void*>(nullptr)); });
                side(false, [&] { sm.TurnOffAiMusic(); });
                break;
            case 29: {
                what = "open";
                side(true, [&] { ref::CallThis<int32_t>(kOpen, static_cast<void*>(mgr), 0); });
                side(false, [&] { sm.Open(0); });
                break;
            }
            }
            ++opCount[what];
            if (!check(what + " step " + N(step))) break;
        }
        // Threads left unrun: free the waiter packets of both sides.
        for (auto& t : host.threads)
            if (t.entry == SoundThread::WaitEndSample) delete static_cast<LaunchedSample*>(t.arg);
        side(true, [&] {
            for (auto& t : img::g_threads)
                if (t.entry == kWaitEndThread) ref::CallCdecl<void>(0x60ab30, t.arg);  // the image's operator delete
        });
        img::g_threads.clear();
        // The image's critical sections.
        DeleteCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(mgr + 0x90));
        DeleteCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(mgr + 0xa8));
        DeleteCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(mgr + 0xc0));
    }
    for (int i = 0; i < kSamples; ++i) g_ours[i].reset();
    std::string ops;
    for (const auto& [k, v] : opCount) ops += " " + k + "=" + N(v);
    std::printf("    Diff_SoundManager: %d runs, %d steps, %d threads run, %d terrains past the table remapped, %d read "
                "around it (ADV-F33);%s\n",
                runs, steps, threadsRun, refused, pastTerrain, ops.c_str());
    CHECK(pastTerrain > 0);
}
