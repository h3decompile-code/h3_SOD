// Block HD-D2: HD.Option.AsyncSounds in the sound manager (h3/av/sound_manager.cpp; re/notes/hd_mod.md "Block D2").
// The image's side is the HD stand's HdSound_AsyncSounds (tests/difftest/hd_diff_sound.cpp); here ours alone, in both
// states.
#include <string>
#include <vector>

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

namespace mod = h3::mod;

namespace {
struct AsyncState {
    mod::Options saved = mod::Current();
    int32_t savedState = h3::av::HdBattleMusicState();
    explicit AsyncState(bool on) {
        mod::Current() = mod::Options();
        mod::Current().hd.asyncSounds = on;
        h3::av::HdBattleMusicState() = 0;
    }
    ~AsyncState() {
        mod::Current() = saved;
        h3::av::HdBattleMusicState() = savedState;
    }
};
std::string Join(const std::vector<std::string>& v) {
    std::string s;
    for (const std::string& l : v) s += l + "; ";
    return s;
}
}  // namespace

// Off: loadPlaySample plays on channel 2 and waits; the waits poll the sample until their deadline.
TEST(HdSound_Off_Original) {
    AsyncState a(false);
    hdsound::Run r;
    const h3::av::Sample2 s = r.manager.LoadPlaySample("battle01.wav");
    CHECK_STR(Join(r.log), std::string("getSample battle01.wav; start 103; "));
    CHECK(s.resource != nullptr);
    CHECK_EQ(h3::av::HdBattleMusicState(), 0);
    r.log.clear();
    r.miles.waiting = true;
    r.manager.WaitEndSample(s, 20);
    CHECK(!r.log.empty());  // the status polled, the sample stopped and disposed
    CHECK_STR(r.log.back(), std::string("dispose battle01.wav"));
    CHECK(!h3::av::HdSkipCombatMusic());
}

// On: the waits and clearMemSample do nothing; loadPlaySample is launchSample(name, -1, 3) and returns no sample.
TEST(HdSound_On_NoWaits) {
    AsyncState a(true);
    hdsound::Run r;
    const h3::av::Sample2 s = r.manager.LoadPlaySample("Quiksand.wav");
    CHECK_STR(Join(r.log), Join(hdsound::LaunchLines("Quiksand.wav", -1, 3)));
    CHECK(s.resource == nullptr && s.playing == 0);
    CHECK_EQ(h3::av::HdBattleMusicState(), 0);
    r.log.clear();
    r.miles.waiting = true;
    h3::res::SampleResource* res = r.host.GetSample("WallHit.82m");
    r.log.clear();
    r.manager.WaitEndSample(h3::av::Sample2{res, 101}, 20);
    r.manager.WaitSample(101, 20);
    r.manager.ClearMemSample(h3::av::Sample2{res, 101});
    CHECK_STR(Join(r.log), std::string());
    // A null name: launchSample returns at once.
    r.manager.LoadPlaySample(nullptr);
    CHECK_STR(Join(r.log), std::string());
}

// The launched sample's waiter thread releases it with the option on too (clearMemSample is inlined there: HD's hook does
// not see it); HD's hook of combatManager::main then starts the battle's music.
TEST(HdSound_On_MusicAfterOpening) {
    for (const int32_t quickCombat : {0, 1}) {
        AsyncState a(true);
        hdsound::Run r;
        r.manager.LoadPlaySample("battle01.wav");
        CHECK(h3::av::HdSkipCombatMusic());
        CHECK(!h3::av::HdStartsCombatMusic(quickCombat));
        auto* launched = new h3::av::LaunchedSample;
        launched->sample.resource = r.host.GetSample("battle01.wav");
        launched->maxTime = 100;
        r.log.clear();
        r.manager.WaitEndSampleThread(launched);
        CHECK_STR(Join(r.log), std::string("dispose battle01.wav; "));
        r.manager.NoteSampleRelease("battle01.wav");  // Av::DisposeSample's
        CHECK_EQ(h3::av::HdStartsCombatMusic(quickCombat), quickCombat == 0);
        CHECK_EQ(h3::av::HdBattleMusicState(), 0);
        CHECK(!h3::av::HdStartsCombatMusic(quickCombat));
    }
}

// The battle music state: a "battle*" name (any case) with the music volume's low byte set marks 1; the combat music
// start is skipped then; a released "battle*" sample moves it to 2.
TEST(HdSound_On_BattleMusicState) {
    AsyncState a(true);
    hdsound::Run r;
    struct Case {
        const char* name;
        int32_t musicVolume, before, after;
    };
    const Case cases[] = {
        {"battle01.wav", 5, 0, 1},   {"BATTLE07.WAV", 5, 0, 1},  {"Battle", 1, 2, 1},   {"battl", 5, 0, 0},
        {"Quiksand.wav", 5, 0, 0},   {"battle01.wav", 0x100, 0, 0}, {"battle01.wav", 0, 2, 2}, {nullptr, 5, 0, 0},
    };
    for (const Case& c : cases) {
        r.game.musicVolume = c.musicVolume;
        h3::av::HdBattleMusicState() = c.before;
        r.manager.LoadPlaySample(c.name);
        CHECK_EQ(h3::av::HdBattleMusicState(), c.after);
    }
    r.game.musicVolume = 5;
    h3::av::HdBattleMusicState() = 1;
    CHECK(h3::av::HdSkipCombatMusic());
    r.manager.NoteSampleRelease("landmine.wav");
    CHECK_EQ(h3::av::HdBattleMusicState(), 1);
    r.manager.NoteSampleRelease("battle03.wav");
    CHECK_EQ(h3::av::HdBattleMusicState(), 2);
    CHECK(!h3::av::HdSkipCombatMusic());
    h3::av::HdBattleMusicState() = 0;
    r.manager.NoteSampleRelease("battle03.wav");  // the state 0 stays
    CHECK_EQ(h3::av::HdBattleMusicState(), 0);
    h3::av::HdBattleMusicState() = 1;
    r.game.musicVolume = 0x200;  // the low byte 0
    r.manager.NoteSampleRelease("battle03.wav");
    CHECK_EQ(h3::av::HdBattleMusicState(), 1);
    mod::Current().hd.asyncSounds = false;
    CHECK(!h3::av::HdSkipCombatMusic());
}
