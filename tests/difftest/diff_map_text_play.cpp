// TCampaignBrief::MapTextStruct::play GOG 0x488fb0 against h3::ui::menu::PlayMapText (re/notes/decomp-left71.md).
// The image's MapTextStruct (m_video, m_audio, the VC6 string m_subtitles) is played over the screens' stand with the
// video, the sound manager and Miles trapped: videoOpen / videoClose / videoDrawRects / ResourceManager::GetSample /
// memorySample / stopSample / startMP3 and the sample's dispose are recorded, videoNeedsUpdate, getSampleInfo and
// AIL_stream_status answer by random patterns, pollSound counts the rounds and stops the Smacker video
// (g_playingSmack.m_smack) after a random number of them. Ours runs over a host that answers the same patterns. The
// screens (the subtitles' strip drawn and scrolled), the blits, the calls, the clock's reads (through the screens'
// timing) and g_config.m_musicVolume afterwards compared. The input: mouse moves (ignored), now and then F4, a key up,
// a key or a button press; once the script ends, Escape. GOG with game data only.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/screen_stand.h"
#include "difftest/throw_catch.h"
#include "difftest/ui_stand.h"
#include "h3/ui/menu/map_text_play.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::menu;

namespace {

constexpr uint32_t kPlay = 0x488fb0;
constexpr uint32_t kVideoOpen = 0x597570, kVideoClose = 0x5975f0, kVideoNeedsUpdate = 0x597930,
                   kVideoDrawRects = 0x5979d0, kPollSound = 0x4ed490, kGetSample = 0x55c720,
                   kMemorySample = 0x59a210, kSampleInfo = 0x59a030, kStopSample = 0x599e80, kStartMp3 = 0x59acb0;
constexpr uint32_t kMusicVolume = 0x698760, kVideoSubtitles = 0x698780, kSmack = 0x69fdf8, kSmack2 = 0x69fdfc;
constexpr uint32_t kMusicTraits = 0x66c218, kBigFont = 0x698a10, kCurrentCampaign = 0x1f45c;

int ReportFault(const EXCEPTION_POINTERS* e) {
    std::fprintf(stderr, "  [image fault 0x%08lx at 0x%p]\n", e->ExceptionRecord->ExceptionCode,
                 e->ExceptionRecord->ExceptionAddress);
    return EXCEPTION_EXECUTE_HANDLER;
}
template <class F>
bool Guarded(F f) {
    __try {
        f();
        return true;
    } __except (ReportFault(GetExceptionInformation())) {
        return false;
    }
}

scrstand::Screens* g_s = nullptr;
// The case's patterns.
uint32_t g_updatePattern = 0, g_infoPattern = 0, g_streamPattern = 0;
int g_smackRounds = 0;
bool g_smackOpened = false;
// Per side: the asks and the rounds.
int g_refUpdates = 0, g_myUpdates = 0, g_refInfos = 0, g_myInfos = 0, g_refStreams = 0, g_myStreams = 0;
int g_refPolls = 0, g_myPolls = 0;

bool Bit(uint32_t pattern, int n) { return (pattern >> (n % 29)) & 1; }
int Answer(uint32_t pattern, int n) { return n < 3 ? 1 : Bit(pattern, n) ? 1 : 0; }

void __fastcall RefVideoOpen(int id, int x, int y, int w, int h, int a6, int a7, int a8) {
    char b[96];
    std::snprintf(b, sizeof b, "videoOpen %d %d %d %d %d %d %d %d", id, x, y, w, h, a6, a7, a8);
    g_s->refCalls.push_back(b);
}
void RefVideoClose() { g_s->refCalls.push_back("videoClose"); }
// The loop's round: videoNeedsUpdate is asked once per round on both sides (the image's process1WindowsMessage may
// poll the sound itself); the Smacker video stops after g_smackRounds rounds.
int RefNeedsUpdate() {
    uistand::At<uint32_t>(kSmack) = g_smackOpened && g_refUpdates < g_smackRounds ? 1u : 0u;
    return Bit(g_updatePattern, g_refUpdates++);
}
void RefDrawRects() { g_s->refCalls.push_back("videoDrawRects"); }
void RefPollSound() { ++g_refPolls; }

// The image's sample: its vtable (slot 1: dispose) and memHSample at +0x1c.
struct RefSample {
    const void* const* vtable;
    uint8_t pad[0x18];
    int32_t handle;
    char name[1024];  // (a name read past the tables can be long: .rdata bytes up to a zero)
};
void __fastcall RefDispose(RefSample* self, void*) { g_s->refCalls.push_back(std::string("dispose ") + self->name); }
const void* g_sampleVtable[3] = {nullptr, reinterpret_cast<const void*>(&RefDispose), nullptr};
RefSample g_refSample;
void* __fastcall RefGetSample(const char* name) {
    g_s->refCalls.push_back(std::string("getSample ") + name);
    g_refSample.vtable = g_sampleVtable;
    g_refSample.handle = 0x5150;
    std::snprintf(g_refSample.name, sizeof g_refSample.name, "%s", name);
    return &g_refSample;
}
void __fastcall RefMemorySample(void*, void*, RefSample* s) { g_s->refCalls.push_back(std::string("memorySample ") + s->name); }
int __fastcall RefSampleInfo(void*, void*, int handle, int op) {
    g_s->refCalls.push_back("sampleInfo " + std::to_string(handle == 0x5150) + " " + std::to_string(op));
    return Answer(g_infoPattern, g_refInfos++);
}
void __fastcall RefStopSample(void*, void*, int handle) { g_s->refCalls.push_back("stopSample " + std::to_string(handle == 0x5150)); }
void __fastcall RefStartMp3(void*, void*, const char* name, int a, int b) {
    g_s->refCalls.push_back(std::string("startMP3 ") + name + " " + std::to_string(a) + " " + std::to_string(b) +
                            " volume " + std::to_string(uistand::At<int32_t>(kMusicVolume)));
}
int32_t __stdcall RefStreamStatus(uint32_t) { return Answer(g_streamPattern, g_refStreams++) ? 4 : 2; }
// Left in the import afterwards (no stream; the stand's own trap aborts, as the other music tests leave it).
int32_t __stdcall NoStream(uint32_t) { return 0; }

struct MySample {
    std::string name;
};
class MyHost : public MapTextPlayHost {
public:
    int32_t* volume = nullptr;
    MySample sample;
    void PollSound() override { ++g_myPolls; }
    bool VideoOpened() override { return g_smackOpened; }
    bool VideoRunning() override { return g_smackOpened && g_myUpdates <= g_smackRounds; }
    void* GetSample(const char* name) override {
        g_s->host.calls.push_back(std::string("getSample ") + name);
        sample.name = name;
        return &sample;
    }
    void MemorySample(void* s) override { g_s->host.calls.push_back("memorySample " + static_cast<MySample*>(s)->name); }
    int32_t SampleStatus(void*) override {
        g_s->host.calls.push_back("sampleInfo 1 4");
        return Answer(g_infoPattern, g_myInfos++);
    }
    void StopSample(void*) override { g_s->host.calls.push_back("stopSample 1"); }
    void DisposeSample(void* s) override { g_s->host.calls.push_back("dispose " + static_cast<MySample*>(s)->name); }
    int32_t StreamStatus() override { return Answer(g_streamPattern, g_myStreams++) ? 4 : 2; }
    void StartMp3(const char* name) override {
        g_s->host.calls.push_back(std::string("startMP3 ") + name + " 0 1 volume " + std::to_string(*volume));
    }
};
class MyMenuHost : public MenuHost {
public:
    uint32_t AvailableDiskSpace() override { return 0; }
    bool VideoNeedsUpdate() override { return Bit(g_updatePattern, g_myUpdates++); }
    void VideoDrawRects() override { g_s->host.calls.push_back("videoDrawRects"); }
};

// MapTextStruct::play reads speechEnd ([EBP-0x38]) without a speech sample (campaign 20, an empty name) before
// anything writes it: the stack's earlier bytes (the previous case's speechEnd at the same depth; H3_FULL case 42 ended
// 1686 rounds in where ours, which takes 0 there, ended at 614). The stack below the caller is cleared before each
// play, so the image reads 0 as ours does.
__declspec(noinline) void ClearStackBelow() {
    volatile uint8_t pad[0x4000];
    for (size_t i = 0; i < sizeof pad; ++i) pad[i] = 0;
}

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

std::string RandomText(std::mt19937& r) {
    static const char* const kWords[] = {"the",  "dragon", "Gelu",   "Kilgor", "AvLee",   "returned", "to",
                                         "Erathia", "and", "war",    "of",     "Antagarich", "\n",    "-",
                                         "\xc2\xee\xe9\xed\xe0", "\xcc\xe8\xf0", "kingdom", "!", "...", "Tarnum"};
    const int n = r() % 6 == 0 ? 0 : Between(r, 1, r() % 3 ? 60 : 260);
    std::string s;
    for (int i = 0; i < n; ++i) {
        if (!s.empty() && s.back() != '\n') s += ' ';
        s += kWords[r() % (sizeof kWords / sizeof kWords[0])];
    }
    return s;
}

}  // namespace

TEST(Diff_MapTextPlay) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    g_s = &s;
    s.st.Patch(kVideoOpen, uistand::Jump(kVideoOpen, reinterpret_cast<const void*>(&RefVideoOpen)));
    s.st.Patch(kVideoClose, uistand::Jump(kVideoClose, reinterpret_cast<const void*>(&RefVideoClose)));
    s.st.Patch(kVideoNeedsUpdate, uistand::Jump(kVideoNeedsUpdate, reinterpret_cast<const void*>(&RefNeedsUpdate)));
    s.st.Patch(kVideoDrawRects, uistand::Jump(kVideoDrawRects, reinterpret_cast<const void*>(&RefDrawRects)));
    s.st.Patch(kPollSound, uistand::Jump(kPollSound, reinterpret_cast<const void*>(&RefPollSound)));
    s.st.Patch(kGetSample, uistand::Jump(kGetSample, reinterpret_cast<const void*>(&RefGetSample)));
    s.st.Patch(kMemorySample, uistand::Jump(kMemorySample, reinterpret_cast<const void*>(&RefMemorySample)));
    s.st.Patch(kSampleInfo, uistand::Jump(kSampleInfo, reinterpret_cast<const void*>(&RefSampleInfo)));
    s.st.Patch(kStopSample, uistand::Jump(kStopSample, reinterpret_cast<const void*>(&RefStopSample)));
    s.st.Patch(kStartMp3, uistand::Jump(kStartMp3, reinterpret_cast<const void*>(&RefStartMp3)));
    if (!ref::HookImport("mss32.dll", "_AIL_stream_status@4", reinterpret_cast<const void*>(&RefStreamStatus)))
        SKIP("no AIL_stream_status import");
    void* const refBigFont = uistand::Stand::RefGetFont("bigfont.fnt");
    s.st.SetGlobal(kBigFont, uint32_t(uintptr_t(refBigFont)));
    // g_campaignMusicTraits (CmpMusic.txt's names, 8-byte entries) from the port's table.
    const auto& music = s.port.db.texts.campaign.music;
    std::vector<uint32_t> traits(music.size() * 2, 0);
    for (size_t i = 0; i < music.size(); ++i) traits[2 * i] = uint32_t(uintptr_t(music[i].c_str()));
    s.st.SetGlobal(kMusicTraits, uint32_t(uintptr_t(traits.data())));
    s.st.SetGlobal(kSmack, 0);
    s.st.SetGlobal(kSmack2, 0);
    s.st.SetGlobal(kMusicVolume, uistand::At<uint32_t>(kMusicVolume));
    s.st.SetGlobal(kVideoSubtitles, uistand::At<uint32_t>(kVideoSubtitles));
    const uint32_t savedCampaign = *reinterpret_cast<uint32_t*>(s.refGame + kCurrentCampaign);

    MyMenuHost menuHost;
    MyHost host;
    MenuState ms;
    MenuWorld mw{&s.world, &menuHost, &ms};
    std::mt19937 r(7104);
    int bad = 0, cases = 0, refused = 0, music1 = 0, timedOut = 0, blits = 0;
    int pastFaults = 0, pastRefused = 0, pastPlayed = 0, pastSilent = 0;
    int pastMusic = 0, pastMusicNull = 0, pastMusicRefused = 0;  // QR1-T7: audio bytes past the 49 cues
    long rounds = 0;
    // oor-recheck-game: after the random cases every video byte past the tables once (101..255).
    // QR1-T7: then every audio byte past the 49 cues once (49..255) with a video inside the table.
    const int nRandom = test::Cases(120), nVideoSweep = nRandom + 155, n = nVideoSweep + 207;
    for (int c = 0; c < n && bad < 4; ++c) {
        s.Reset(uint32_t(r()));
        h3::campaign::MapText t;
        const int pick = int(r() % 10);
        // oor-recheck-game: one case in ten a video byte past the tables (a hacked campaign file's 101..255).
        t.video = pick == 0 ? -1 - int(r() % 3) : pick == 1 ? Between(r, 95, 100) : pick == 2 ? Between(r, 101, 255)
                                                                                    : Between(r, 0, 100);
        if (c >= nRandom && c < nVideoSweep) t.video = 101 + (c - nRandom);
        if (c >= nVideoSweep) t.video = Between(r, 0, 100);
        t.audio = r() % 4 == 0 ? -1 : Between(r, 0, int(music.size()) - 1);
        // QR1-T7: one case in four with a video inside the table (a negative one returns before the music is read)
        // an audio byte past the 49 cues (the h3c's u8).
        if (r() % 4 == 0 && t.video >= 0 && t.video < 101) t.audio = Between(r, int(music.size()), 255);
        if (c >= nVideoSweep) t.audio = int(music.size()) + (c - nVideoSweep);
        t.subtitles = RandomText(r);
        int32_t campaign = r() % 5 == 0 ? 20 : Between(r, 0, 21);
        // the video sweep: the speech names read past the table
        if (c >= nRandom && c < nVideoSweep) campaign = (c - nRandom) % 3 ? 7 : 20;
        const int32_t volume = Between(r, 0, 9) * (r() % 2 ? 1 : -1);
        const bool subtitles = r() % 2 != 0;
        g_updatePattern = uint32_t(r()) & uint32_t(r());
        g_infoPattern = uint32_t(r()) | uint32_t(r());
        g_streamPattern = uint32_t(r()) & uint32_t(r());
        g_smackOpened = r() % 5 != 0;
        g_smackRounds = Between(r, 0, 1500);
        // The image's object: m_video +0, m_audio +4, the VC6 string m_subtitles +8 (its _Ptr +0xc, _Len +0x10).
        uint32_t obj[6] = {uint32_t(t.video), uint32_t(t.audio), 0, uint32_t(uintptr_t(t.subtitles.c_str())),
                           uint32_t(t.subtitles.size()), uint32_t(t.subtitles.size())};
        if (t.subtitles.empty()) obj[3] = 0;
        // The input: the first message is lost to the flush; then moves, now and then a key or a button.
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        const int events = r() % 3 ? Between(r, 0, 2500) : Between(r, 0, 40);
        const int pressAt = r() % 3 ? -1 : Between(r, 0, events);
        for (int k = 0; k < events; ++k) {
            Message m;
            m.id = kMsgMouseMove;
            m.codeX = m.mouseX = int(r() % 800);
            m.codeY = m.mouseY = int(r() % 600);
            if (k == pressAt) {
                static const int kIds[] = {kMsgKeyDown, kMsgKeyDown, kMsgLeftDown, kMsgRightDown, kMsgKeyUp, kMsgLeftUp};
                m.id = kIds[r() % 6];
                m.codeX = m.id == kMsgKeyDown && r() % 2 ? kKeyF4 : Between(r, 1, 0x3a);
            }
            s.Post(m);
        }
        s.escapeWhenDone = true;
        const uint32_t clock0 = uint32_t(r());

        // The image.
        uistand::At<int32_t>(kMusicVolume) = volume;
        uistand::At<uint32_t>(kVideoSubtitles) = subtitles ? 1u : 0u;
        *reinterpret_cast<uint32_t*>(s.refGame + kCurrentCampaign) = uint32_t(campaign);
        uistand::At<uint32_t>(kSmack2) = g_smackOpened ? 1u : 0u;
        uistand::At<uint32_t>(kSmack) = g_smackOpened ? 1u : 0u;
        g_refUpdates = g_refInfos = g_refStreams = g_refPolls = 0;
        uistand::g_clock = clock0;
        // Past the tables the image reads g_campaignVideoIds' / g_campaignVideoSounds' neighbours. What it meets there
        // is read from the exe file first: an id past g_videoDescriptors or a speech name in a writable section -
        // ours refuses, so the image is not run (its loop would use up the case's input, which ours leaves); a speech
        // pointer outside the image - the image must fault on it (0x489094) and ours refuse; else both play.
        const bool inTable = t.video < 101;
        enum { kPlays, kRefusedSkip, kFaults } past = kPlays;
        if (!inTable) {
            const MapTextExeData xd = ref::ExeFor<MapTextExeData>();
            const uint8_t* idp = s.port.exe.AtConstant(xd.videoIds + uint32_t(t.video) * 4, 4);
            int32_t id = -1;
            if (idp) std::memcpy(&id, idp, 4);
            std::string name;
            const uint32_t namePtr = s.port.exe.U32(xd.videoSounds + uint32_t(t.video) * 4);
            if (id < 0 || id >= 141) past = kRefusedSkip;
            else if (campaign == 20 || s.port.exe.ReadOnlyString(namePtr, name)) past = kPlays;
            else if (namePtr >= 0x400000 && namePtr < 0x6b6000) past = kRefusedSkip;
            else past = kFaults;
        }
        // An audio byte past the cues: the image reads g_campaignMusicTraits' file value (the cues, not the stand's
        // copy of the names) and what follows; a name ours does not know is not run on the image (ours refuses).
        bool musicKnown = true;
        const uint32_t standTraits = uistand::At<uint32_t>(kMusicTraits);
        if (t.audio >= int(music.size())) {
            MapTextPlayState probe;
            probe.music = music.data();
            probe.musicCount = music.size();
            probe.exe = &s.port.exe;
            probe.exeData = ref::ExeFor<MapTextExeData>();
            std::string name;
            bool null = false;
            musicKnown = PastTableMusic(probe, t.audio, name, null);
            uistand::At<uint32_t>(kMusicTraits) = probe.exeData.musicCues;
            ++pastMusic;
            pastMusicNull += musicKnown && null;
        }
        bool imageRan = false;
        if (inTable && !musicKnown) {
            // not run: ours must refuse
        } else if (inTable) {
            ClearStackBelow();
            imageRan = Guarded([&] { ref::CallThis<void>(kPlay, static_cast<void*>(obj)); });
            if (!imageRan) {
                test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
                break;
            }
        } else if (past != kRefusedSkip) {
            // (throwcatch::CallGuarded: the image's frames are not registered SEH frames, a fault inside would pass
            // a __try; the play's own frame is unwound by the vectored handler.)
            ClearStackBelow();
            const uint32_t fault =
                past == kFaults ? throwcatch::CallGuarded([&] { ref::CallThis<void>(kPlay, static_cast<void*>(obj)); })
                : Guarded([&] { ref::CallThis<void>(kPlay, static_cast<void*>(obj)); }) ? 0u : 1u;
            imageRan = fault == 0;
            // Outside the image the pointer reads unknown memory: unmapped on a fresh stand (the fault at 0x489094), the
            // heap's later in a long process - either way ours refuses.
            const bool expected =
                past == kFaults ? fault == 0 || (fault == 0xC0000005u && throwcatch::g_faultAt == 0x489094) : imageRan;
            if (!expected) {
                char m[112];
                std::snprintf(m, sizeof m, "video %d: the image's fault 0x%08x at 0x%08x (expected %s)", t.video, fault,
                              throwcatch::g_faultAt, past == kFaults ? "a fault" : "none");
                test::Fail(__FILE__, __LINE__, m);
                break;
            }
            if (!imageRan) ++pastFaults;  // ours on the same text must refuse
        }
        uistand::At<uint32_t>(kMusicTraits) = standTraits;
        const int32_t refVolume = uistand::At<int32_t>(kMusicVolume);
        const uint32_t refClock = uistand::g_clock;

        // Ours.
        int32_t myVolume = volume;
        host.volume = &myVolume;
        g_myUpdates = g_myInfos = g_myStreams = g_myPolls = 0;
        uistand::g_clock = clock0;
        MapTextPlayState st;
        st.musicVolume = &myVolume;
        st.videoSubtitles = subtitles;
        st.currentCampaign = campaign;
        st.music = music.data();
        st.musicCount = music.size();
        st.exe = &s.port.exe;
        st.exeData = ref::ExeFor<MapTextExeData>();
        const bool played = PlayMapText(mw, host, st, t);
        ++cases;
        if (!musicKnown) {
            if (played && bad++ < 4)
                test::Fail(__FILE__, __LINE__, "audio " + std::to_string(t.audio) + ": ours played an unknown name");
            ++pastMusicRefused;
            continue;
        }
        if (!inTable && past != kPlays) {
            if (played && bad++ < 4)
                test::Fail(__FILE__, __LINE__, "video " + std::to_string(t.video) + ": ours played where the original " +
                                                   (past == kFaults ? "faults" : "reads past the exe's constant data"));
            if (past != kFaults) ++pastRefused;
            continue;
        }
        if (!inTable) {
            if (!played) {
                if (bad++ < 4) test::Fail(__FILE__, __LINE__, "video " + std::to_string(t.video) + ": ours refused");
                continue;
            }
            ++pastPlayed;
            bool speech = false;  // no getSample: an empty name read past the table (GOG 0x489099) or campaign 20
            for (const std::string& call : s.refCalls) speech = speech || call.rfind("getSample", 0) == 0;
            pastSilent += !speech;
        }
        if (!played) {
            ++refused;
            continue;
        }
        if (s.Refused()) {
            ++refused;
            continue;
        }
        for (const std::string& call : s.refCalls) music1 += call.rfind("startMP3", 0) == 0;
        rounds += g_myUpdates;
        timedOut += !s.myScript.empty() && s.myEscapes == 0;  // ended by the timers with input still queued
        blits += int(s.st.refBlits.size());
        std::string d;
        if (refVolume != myVolume) d = "music volume " + std::to_string(refVolume) + " vs " + std::to_string(myVolume);
        else if (g_refUpdates != g_myUpdates) d = "rounds " + std::to_string(g_refUpdates) + " vs " + std::to_string(g_myUpdates);
        else if (g_refPolls < g_myPolls) d = "pollSound " + std::to_string(g_refPolls) + " vs " + std::to_string(g_myPolls);
        else if (refClock != uistand::g_clock) d = "clock reads differ";
        else if (s.refScript.size() != s.myScript.size() || s.refEscapes != s.myEscapes)
            d = "the script's use: " + std::to_string(s.refScript.size()) + "/" + std::to_string(s.refEscapes) + " vs " +
                std::to_string(s.myScript.size()) + "/" + std::to_string(s.myEscapes);
        if (d.empty()) d = s.Compare();
        if (!d.empty() && std::getenv("H3_TRACE")) {
            const size_t n2 = std::max(s.refCalls.size(), s.host.calls.size());
            for (size_t k = 0; k < n2; ++k)
                std::printf("    call %zu: %s | %s\n", k, k < s.refCalls.size() ? s.refCalls[k].c_str() : "-",
                            k < s.host.calls.size() ? s.host.calls[k].c_str() : "-");
            std::printf("    polls %d/%d infos %d/%d streams %d/%d script %zu/%d vs %zu/%d\n", g_refPolls, g_myPolls,
                        g_refInfos, g_myInfos, g_refStreams, g_myStreams, s.refScript.size(), s.refEscapes,
                        s.myScript.size(), s.myEscapes);
        }
        if (!d.empty() && bad++ < 4)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " (video " + std::to_string(t.video) + " audio " +
                                               std::to_string(t.audio) + " text " + std::to_string(t.subtitles.size()) +
                                               " campaign " + std::to_string(campaign) + "): " + d);
    }
    *reinterpret_cast<uint32_t*>(s.refGame + kCurrentCampaign) = savedCampaign;
    // The image's font reference given back (resource vtable slot 1: the resource manager's dereference): the
    // widget tests after this one compare the fonts' reference counts.
    if (refBigFont) {
        const uint32_t vt = *static_cast<const uint32_t*>(refBigFont);
        ref::CallThis<void>(*reinterpret_cast<const uint32_t*>(uintptr_t(vt) + 4), refBigFont);
    }
    // The input queues' slots keep their old messages past the stand's Reset (head and tail only): the tests that
    // compare whole queues (Diff_UiInputHandlers) run after this one, so both are left empty.
    std::memset(s.st.refInput + 0x38, 0, 64 * 32);
    for (Message& m : s.st.input->buffer) m = Message{};
    ref::HookImport("mss32.dll", "_AIL_stream_status@4", reinterpret_cast<const void*>(&NoStream));
    std::printf("  %d prologues (%d not reproduced, %d with music started, %d ended by the timers), %ld rounds, %d blits\n",
                cases, refused, music1, timedOut, rounds, blits);
    std::printf("  videos past the tables: %d played and compared (%d without speech), %d faulting the image (ours "
                "refused), %d refused\n",
                pastPlayed, pastSilent, pastFaults, pastRefused);
    std::printf("  audio past the cues: %d (%d with a 0 name, %d refused)\n", pastMusic, pastMusicNull,
                pastMusicRefused);
    CHECK_EQ(bad, 0);
}
