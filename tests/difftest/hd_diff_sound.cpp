// Block HD-D2: HD's sound settings on the HD stand (re/notes/hd_mod.md "Block D2"). HD.Option.AsyncSounds: the image's
// loadPlaySample, waitEndSample, waitSample, clearMemSample and H3WavFile's release (vftable +4) with the option's
// injections kept and undone, against ours (h3/av/sound_manager.cpp over the recording fakes of tests/hd_sound_fake.h).
// The image's callees below the hooks are trapped (ResourceManager::GetSample, memorySample, launchSample,
// getSampleInfo, stopSample): no sound is played. The calls compare as the lines ours makes: a launchSample of the
// image stands for the lines ours' launchSample makes (hdsound::LaunchLines). HD's battle music state (HD_SOD.dll
// 0x01116b30) against av::HdBattleMusicState. HD.Option.MusicPatch: HD's bytes at ENG 0x684af8 are the GOG
// reference's output format (ours' SoundState defaults).
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/hd_options.h"
#include "difftest/hd_stand.h"
#include "difftest/ref_image.h"
#include "hd_sound_fake.h"
#include "h3/av/sound_manager.h"
#include "h3/mod/options.h"
#include "test.h"

// A string comparison with both sides in the failure text.
#define CHECK_STR(a, b)                                                                                      \
    do {                                                                                                   \
        const std::string test_a_ = (a), test_b_ = (b);                                                    \
        if (test_a_ != test_b_) test::Fail(__FILE__, __LINE__, std::string(#a ": ") + test_a_ + " / " + test_b_); \
    } while (0)

namespace {

using calltrap::Call;
using calltrap::Conv;

// ENG addresses (the stand's image).
constexpr uint32_t kLoadPlaySample = 0x59a770;  // fastcall (name) -> SAMPLE2
constexpr uint32_t kWaitEndSample = 0x59a7c0;   // fastcall (milliWait, -, SAMPLE2)
constexpr uint32_t kWaitSample = 0x59a1c0;      // thiscall soundManager (sample, time)
constexpr uint32_t kClearMemSample = 0x59a710;  // (SAMPLE2), the callee pops it
constexpr uint32_t kGetSample = 0x55c930;       // fastcall ResourceManager::GetSample (name)
constexpr uint32_t kMemorySample = 0x59a510;    // thiscall soundManager::memorySample (sample)
constexpr uint32_t kLaunchSample = 0x59a890;    // fastcall launchSample (name, maxTime, channel)
constexpr uint32_t kGetSampleInfo = 0x59a330;   // thiscall soundManager::getSampleInfo (sample, operation)
constexpr uint32_t kStopSample = 0x59a180;      // thiscall soundManager::stopSample (sample)
constexpr uint32_t kWaitEndSampleThread = 0x59a9b0;  // cdecl waitEndSampleThread (LAUNCHEDSAMPLE)
constexpr uint32_t kOperatorDelete = 0x60b0f0, kEndThread = 0x61a676;
constexpr uint32_t kShutDownDone = 0x699658;     // g_shutDownDone (a byte)
constexpr uint32_t kNoSound = 0x6992e0;          // g_noSound
constexpr uint32_t kMusicVolume = 0x6987b0;     // g_config.m_musicVolume (HD reads its low byte)
constexpr uint32_t kWavRelease = 0x6416e4;      // H3WavFile's vftable +4 (vEraseFromResourceManager)
constexpr uint32_t kOutputFormat = 0x684af8;    // the Miles output format (sample rate, bits, channels)
constexpr uint32_t kHdBattleMusicRva = 0x116b30;  // HD_SOD.dll's battle music state (image base 0x01000000)

std::string Join(const std::vector<std::string>& v) {
    std::string s;
    for (const std::string& l : v) s += l + "; ";
    return s;
}

int32_t* HdBattleMusic() {
    HMODULE m = GetModuleHandleA("HD_SOD.dll");
    return m ? reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(m) + kHdBattleMusicRva) : nullptr;
}

// The image's sound calls under one state of the option: the traps' lines in ours' words.
struct ImageSound {
    std::vector<std::string> log;
    calltrap::Traps traps;
    uint8_t sample[0x40] = {};  // the sample GetSample answers (+0x28 the channel loadPlaySample writes)
    ImageSound() {
        traps.Add(kGetSample, 0, Conv::Callee, [this](const Call& c) {
            log.push_back(std::string("getSample ") + reinterpret_cast<const char*>(uintptr_t(c.ecx)));
            return uint32_t(uintptr_t(sample));
        });
        traps.Add(kMemorySample, 1, Conv::Callee, [this](const Call& c) {
            static const int32_t kFirstSlot[h3::av::kSoundChannels] = {0, 1, 2, 6};
            int32_t channel = 0;
            std::memcpy(&channel, reinterpret_cast<const uint8_t*>(uintptr_t(c.A(0))) + 0x28, 4);
            log.push_back("start " + std::to_string(101 + kFirstSlot[channel & 3]));
            return 0x1234u;
        });
        traps.Add(kLaunchSample, 1, Conv::Callee, [this](const Call& c) {
            for (const std::string& l : hdsound::LaunchLines(reinterpret_cast<const char*>(uintptr_t(c.ecx)),
                                                              int32_t(c.edx), c.I(0)))
                log.push_back(l);
            return 0u;
        });
        traps.Add(kGetSampleInfo, 2, Conv::Callee, [this](const Call& c) {
            log.push_back("status " + std::to_string(c.A(0)));
            return 1u;
        });
        traps.Add(kStopSample, 1, Conv::Callee, [this](const Call& c) {
            log.push_back("end " + std::to_string(c.A(0)));
            return 0u;
        });
    }
};

// An H3WavFile for the release hook: the image's vftable, the name, a reference count above 1 (the release only
// decrements it).
struct FakeWav {
    uint32_t vtable = 0x6416e0;
    char name[12] = {};
    uint32_t nameEnd = 0, type = 0x20, ref = 5;
};

}  // namespace

TEST(HdSound_AsyncSounds) {
    if (!GetModuleHandleA("HD_SOD.dll") || !HdBattleMusic()) SKIP("HD_SOD.dll not loaded");
    const std::vector<uint32_t> async = hd::InjectionsOf("HD.Option.AsyncSounds");
    std::printf("  HD.Option.AsyncSounds: %d injections recorded\n", int(async.size()));
    CHECK(async.size() >= 17);
    const h3::mod::Options savedOptions = h3::mod::Current();
    const int32_t savedOurs = h3::av::HdBattleMusicState();
    const int32_t savedImage = *HdBattleMusic();
    const uint32_t savedVolume = *reinterpret_cast<uint32_t*>(uintptr_t(kMusicVolume));
    int compared = 0;
    for (const bool on : {false, true}) {
        hd::OriginalWith mode(on ? async : std::vector<uint32_t>{});
        h3::mod::Current() = h3::mod::Options();
        h3::mod::Current().hd.asyncSounds = on;
        // loadPlaySample: the names and music volumes of the battle state's branches (any case, the low byte).
        struct Case {
            const char* name;
            uint32_t musicVolume;
            int32_t before;
        };
        const Case cases[] = {{"battle01.wav", 5, 0},  {"BATTLE07.WAV", 5, 2}, {"battl", 5, 0},
                              {"Quiksand.wav", 5, 1},  {"battle02.wav", 0x100, 0}, {"WallHit.82m", 0, 2},
                              {"battle03.wav", 0, 2}};
        for (const Case& c : cases) {
            ImageSound image;
            *reinterpret_cast<uint32_t*>(uintptr_t(kMusicVolume)) = c.musicVolume;
            *HdBattleMusic() = c.before;
            ref::CallFast<uint64_t>(kLoadPlaySample, c.name);
            hdsound::Run ours;
            ours.game.musicVolume = int32_t(c.musicVolume);
            h3::av::HdBattleMusicState() = c.before;
            ours.manager.LoadPlaySample(c.name);
            const std::string what = std::string(on ? "on" : "off") + " loadPlaySample " + c.name;
            if (Join(image.log) != Join(ours.log))
                test::Fail(__FILE__, __LINE__, what + ": image " + Join(image.log) + "/ ours " + Join(ours.log));
            // The state is HD's: off, the image's original never touches it (nor ours).
            if (*HdBattleMusic() != h3::av::HdBattleMusicState())
                test::Fail(__FILE__, __LINE__, what + ": state image " + std::to_string(*HdBattleMusic()) +
                                                   " ours " + std::to_string(h3::av::HdBattleMusicState()));
            ++compared;
        }
        // The waits and clearMemSample: on, nothing is called (the image's hooks return at once). Off they are the
        // original's (Diff_SoundManager on GOG); only the on state is run here (the image's waits would poll the
        // stand's clock).
        if (on) {
            ImageSound image;
            FakeWav wav;
            std::strcpy(wav.name, "WallHit.82m");
            ref::CallFast<void>(kWaitEndSample, 20, 0, uint32_t(uintptr_t(&wav)), 0x77u);
            uint32_t manager = *reinterpret_cast<uint32_t*>(uintptr_t(0x699414));
            ref::CallThis<int32_t>(kWaitSample, manager, 0x77u, 20);
            reinterpret_cast<void(__stdcall*)(uint32_t, uint32_t)>(kClearMemSample)(uint32_t(uintptr_t(&wav)), 0x77u);
            hdsound::Run ours;
            ours.miles.waiting = true;
            h3::res::SampleResource* res = ours.host.GetSample("WallHit.82m");
            ours.log.clear();
            ours.manager.WaitEndSample(h3::av::Sample2{res, 0x77}, 20);
            ours.manager.WaitSample(0x77, 20);
            ours.manager.ClearMemSample(h3::av::Sample2{res, 0x77});
            CHECK_STR(Join(image.log), Join(ours.log));
            CHECK_STR(Join(image.log), std::string());
            CHECK_EQ(int(wav.ref), 5);
            compared += 3;
        }
        // launchSample's waiter thread at the sample's end: clearMemSample inlined, so the hook of the function does not
        // hold the release back, and the hook of the release sets the state 2 (the battle's music starts).
        {
            FakeWav wav;
            std::strcpy(wav.name, "battle01.wa");
            struct { uint32_t resource, playing; int32_t maxTime; } packet{uint32_t(uintptr_t(&wav)), 0, 100};
            calltrap::Traps traps;
            traps.Add(kOperatorDelete, 1, Conv::Cdecl, [](const Call&) { return 0u; });
            traps.Add(kEndThread, 0, Conv::Cdecl, [](const Call&) { return 0u; });
            *reinterpret_cast<uint32_t*>(uintptr_t(kMusicVolume)) = 5;
            *HdBattleMusic() = 1;
            uint8_t& down = *reinterpret_cast<uint8_t*>(uintptr_t(kShutDownDone));
            uint32_t& noSound = *reinterpret_cast<uint32_t*>(uintptr_t(kNoSound));
            const uint8_t savedDown = down;
            const uint32_t savedNoSound = noSound;
            down = 0, noSound = 1;  // no sample is playing: nothing of Miles is called
            ref::CallCdecl<void>(kWaitEndSampleThread, &packet);
            down = savedDown, noSound = savedNoSound;
            hdsound::Run ours;
            h3::av::HdBattleMusicState() = 1;
            auto* launched = new h3::av::LaunchedSample;
            launched->sample.resource = ours.host.GetSample("battle01.wa");
            launched->maxTime = 100;
            ours.log.clear();
            ours.manager.WaitEndSampleThread(launched);
            CHECK_STR(Join(ours.log), std::string("dispose battle01.wa; "));
            ours.manager.NoteSampleRelease("battle01.wa");
            CHECK_EQ(int(wav.ref), 4);
            CHECK_EQ(*HdBattleMusic(), on ? 2 : 1);
            CHECK_EQ(h3::av::HdBattleMusicState(), *HdBattleMusic());
            ++compared;
        }
        // H3WavFile's release (the slot as the mode left it: HD's hook on, the original off): the state's branches.
        struct Release {
            const char* name;
            uint32_t musicVolume;
            int32_t before;
        };
        const Release releases[] = {{"battle04.wav", 5, 1}, {"Battle05.wav", 5, 0}, {"landmine.wav", 5, 1},
                                    {"battle06.wav", 0x300, 1}, {"BATTLE07.wav", 1, 2}};
        for (const Release& rl : releases) {
            FakeWav wav;
            std::strncpy(wav.name, rl.name, sizeof wav.name - 1);
            *reinterpret_cast<uint32_t*>(uintptr_t(kMusicVolume)) = rl.musicVolume;
            *HdBattleMusic() = rl.before;
            ref::CallThis<void>(*reinterpret_cast<const uint32_t*>(uintptr_t(kWavRelease)), &wav);
            hdsound::Run ours;
            ours.game.musicVolume = int32_t(rl.musicVolume);
            h3::av::HdBattleMusicState() = rl.before;
            ours.manager.NoteSampleRelease(rl.name);
            const std::string what = std::string(on ? "on" : "off") + " release " + rl.name;
            if (*HdBattleMusic() != h3::av::HdBattleMusicState())
                test::Fail(__FILE__, __LINE__, what + ": state image " + std::to_string(*HdBattleMusic()) +
                                                   " ours " + std::to_string(h3::av::HdBattleMusicState()));
            if (wav.ref != 4) test::Fail(__FILE__, __LINE__, what + ": the original release did not run");
            ++compared;
        }
    }
    *reinterpret_cast<uint32_t*>(uintptr_t(kMusicVolume)) = savedVolume;
    *HdBattleMusic() = savedImage;
    h3::av::HdBattleMusicState() = savedOurs;
    h3::mod::Current() = savedOptions;
    std::printf("  %d cases compared in both states\n", compared);
}

// HD.Option.MusicPatch: kept, the output format at ENG 0x684af8 is 44100 Hz, 16 bits, stereo - the GOG reference's
// (ours' defaults); undone, the ENG exe's 22050 Hz mono. NewSoundLibs: its NOP is HD's (_HD3_.dll), nothing of ours.
TEST(HdSound_MusicPatch) {
    const std::vector<uint32_t> music = hd::InjectionsOf("HD.Option.MusicPatch");
    if (music.empty()) SKIP("HD.Option.MusicPatch's injection not recorded");
    const h3::av::SoundState ours;
    for (const bool on : {false, true}) {
        hd::OriginalWith mode(on ? music : std::vector<uint32_t>{});
        const int32_t* format = reinterpret_cast<const int32_t*>(uintptr_t(kOutputFormat));
        std::printf("  %s: %d Hz, %d bits, %d channels\n", on ? "on" : "off", format[0], format[1], format[2]);
        if (on) {
            CHECK_EQ(format[0], ours.sampleRate);
            CHECK_EQ(format[1], ours.bitsPerSample);
            CHECK_EQ(format[2], ours.outputChannels);
        } else {
            CHECK_EQ(format[0], 22050);
            CHECK_EQ(format[2], 1);
        }
    }
}
