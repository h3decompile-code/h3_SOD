#pragma once
// A sound manager over recording fakes (block HD-D2, HD.Option.AsyncSounds): the Miles calls and the host's calls
// the manager makes, as text lines. Shared by the unit test (tests/unit/test_hd_sound.cpp) and the HD stand's test
// (tests/difftest/hd_diff_sound.cpp). Sound is on: a driver, twelve handles, sound and music volume 5; every handle's
// status free, so memorySample takes its channel's first slot. No sound is played.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "h3/av/sound_manager.h"
#include "h3/res/loader.h"

namespace hdsound {

struct FakeMiles : h3::av::MilesApi {
    std::vector<std::string>* log = nullptr;
    void Note(const std::string& s) {
        if (log) log->push_back(s);
    }
    void Startup() override {}
    void Shutdown() override {}
    int32_t SetPreference(uint32_t, int32_t) override { return 0; }
    int32_t GetPreference(uint32_t) override { return 0; }
    void Hwnd() override {}
    int32_t WaveOutOpen(h3::av::MilesHandle*, int32_t, const uint8_t*) override { return 1; }
    void WaveOutClose(h3::av::MilesHandle) override {}
    void DigitalConfiguration(h3::av::MilesHandle, char*) override {}
    h3::av::MilesHandle AllocateSampleHandle(h3::av::MilesHandle) override { return 0; }
    void InitSample(h3::av::MilesHandle) override {}
    void SetSampleFile(h3::av::MilesHandle, const void*, int32_t) override {}
    void SetSampleLoopCount(h3::av::MilesHandle, int32_t) override {}
    void SetSampleVolume(h3::av::MilesHandle, int32_t) override {}
    void StartSample(h3::av::MilesHandle h) override { Note("start " + std::to_string(h)); }
    void StopSample(h3::av::MilesHandle h) override { Note("stop " + std::to_string(h)); }
    void ResumeSample(h3::av::MilesHandle) override {}
    void EndSample(h3::av::MilesHandle h) override { Note("end " + std::to_string(h)); }
    // Free handles for memorySample's slot search; a sample asked about by the waits is "playing" (the waits would
    // loop until their deadline: the clock moves 7 ms per read).
    int32_t SampleStatus(h3::av::MilesHandle h) override {
        if (waiting) {
            Note("status " + std::to_string(h));
            return h3::av::kSamplePlaying;
        }
        return h3::av::kSampleFree;
    }
    int32_t SampleVolume(h3::av::MilesHandle) override { return 0; }
    void Serve() override {}
    h3::av::MilesHandle OpenStream(h3::av::MilesHandle, const char*, int32_t) override { return 0; }
    void CloseStream(h3::av::MilesHandle) override {}
    void StartStream(h3::av::MilesHandle) override {}
    void PauseStream(h3::av::MilesHandle, int32_t) override {}
    int32_t StreamStatus(h3::av::MilesHandle) override { return 0; }
    void SetStreamVolume(h3::av::MilesHandle, int32_t) override {}
    int32_t StreamVolume(h3::av::MilesHandle) override { return 0; }
    void SetStreamLoopCount(h3::av::MilesHandle, int32_t) override {}
    int32_t StreamPosition(h3::av::MilesHandle) override { return 0; }
    void SetStreamPosition(h3::av::MilesHandle, int32_t) override {}
    void ServiceStream(h3::av::MilesHandle, int32_t) override {}
    uintptr_t DriverBuffer(h3::av::MilesHandle) override { return 0; }
    void SetBufferVolume(uintptr_t, int32_t) override {}
    void SmackSoundUseMss(h3::av::MilesHandle) override {}
    void BinkSoundUseMiles(h3::av::MilesHandle) override {}
    bool waiting = false;
};

struct FakeHost : h3::av::SoundHost {
    std::vector<std::string>* log = nullptr;
    void Note(const std::string& s) {
        if (log) log->push_back(s);
    }
    uint32_t clock = 1000;
    void Sleep(uint32_t) override {}
    uint32_t Time() override { return clock += 7; }
    void ProcessWindowsMessage() override { Note("message"); }
    void PollSound() override {}
    int32_t Random(int32_t lo, int32_t) override { return lo; }
    void VideoShutDown() override {}
    // The waiter thread is not run: its packet is recorded and freed.
    void BeginThread(h3::av::SoundThread entry, void* arg) override {
        if (entry == h3::av::SoundThread::WaitEndSample) {
            auto* l = static_cast<h3::av::LaunchedSample*>(arg);
            Note("thread " + std::to_string(l->maxTime));
            delete l;
        } else {
            Note("thread music");
        }
    }
    h3::res::SampleResource* GetSample(const char* name) override {
        Note(std::string("getSample ") + name);
        samples.push_back(std::make_unique<h3::res::SampleResource>(name));
        samples.back()->data.assign(16, 0);
        return samples.back().get();
    }
    void DisposeSample(h3::res::SampleResource* s) override { Note(std::string("dispose ") + s->Name()); }
    std::vector<std::unique_ptr<h3::res::SampleResource>> samples;
};

// The manager with sound on (see the file comment).
struct Run {
    std::vector<std::string> log;
    h3::av::SoundState state;
    h3::av::SoundGame game;
    FakeMiles miles;
    FakeHost host;
    h3::av::SoundManager manager{state, game, miles, host};
    Run() {
        miles.log = &log;
        host.log = &log;
        state.ds = 1;
        state.samples = 1;
        state.playSounds = 1;
        state.sampleNum = 12;
        for (int i = 0; i < 12; ++i) state.sampleHandles[size_t(i)] = h3::av::MilesHandle(101 + i);
        state.channels[h3::av::kSoundChannels - 1].last = 12;
        game.soundVolume = 5;
        game.musicVolume = 5;
    }
};

// The memorySample record of ours: "memorySample <channel>" from the sample's param0 after the call. The lines a
// launchSample(name, maxTime, channel) of ours makes (sound on, a sample found): getSample, the memorySample on the
// channel's first free slot (its start), the waiter thread with maxTime (negative: 10 s).
inline std::vector<std::string> LaunchLines(const char* name, int32_t maxTime, int32_t channel) {
    if (!name) return {};
    static const int32_t kFirstSlot[h3::av::kSoundChannels] = {0, 1, 2, 6};
    return {std::string("getSample ") + name, "start " + std::to_string(101 + kFirstSlot[channel & 3]),
            "thread " + std::to_string(maxTime < 0 ? 10000 : maxTime)};
}

}  // namespace hdsound
