// The adventure screen's option buttons (src/h3/ui/advmap/adv_options.h): the image's own
// advManager::doAdventureOptions GOG 0x41ab00 and doSystemOptions GOG 0x41ac00 and the port run with the same random
// window answers (every m_dialogReturn of the jump tables and around them), the hero mobile or not, the restart's
// question accepted or not and the walk speed changed by the system window or not. Every function they call is
// trapped on the image's side and recorded with its arguments (the windows, the arms, the dialog, the save, the hero
// samples' dispose and GetSample; the image's sprintf runs); the port's host records the same. Compared: the records,
// the result, g_gameCommand.
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/ui/advmap/adv_options.h"
#include "test.h"

using namespace h3::ui::advmap;

namespace {

namespace ao {  // GOG addresses
constexpr uint32_t kAdventureOptions = 0x41ab00, kSystemOptions = 0x41ac00;
constexpr uint32_t kTrimSounds = 0x41a1e0, kSetPointer = 0x50cca0, kDemobilize = 0x417680, kMobilize = 0x4175e0;
constexpr uint32_t kAdvWinCtor = 0x4051d0, kDoModal = 0x5ff460, kAdvWinDtor = 0x4056c0;
constexpr uint32_t kSysWinCtor = 0x5b1790, kSysDoModal = 0x5b30b0, kSysWinDtor = 0x5b3040;
constexpr uint32_t kViewWorld = 0x5fbf90, kViewPuzzle = 0x41a7f0, kPlayRecorded = 0x49d7a0, kScenInfo = 0x513740;
constexpr uint32_t kProcessSearch = 0x40ec90, kNormalDialog = 0x4f6570, kSaveGame = 0x418160, kGetSample = 0x55c720;
constexpr uint32_t kWindowManager = 0x699280, kGame = 0x6994e8, kGeneralText = 0x6a5d5c, kWalkSpeed = 0x69875c;
constexpr uint32_t kGameCommand = 0x6976d8, kMouseManager = 0x699260;
constexpr int kMobile = 0x20c, kHeroSamples = 0x360, kDialogReturn = 0x38;
}  // namespace ao

template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(static_cast<uintptr_t>(a));
}
std::string Fmt(const char* f, int a = 0, int b = 0, int c = 0) {
    char buf[96];
    std::snprintf(buf, sizeof buf, f, a, b, c);
    return buf;
}

// The scripted answers, drawn once per call and replayed for the other side.
struct Script {
    int32_t windowReturn = 0;  // the options window's m_dialogReturn
    int32_t walkSpeed = 0;     // what the system window leaves in g_config.m_walkSpeed[1]
    int32_t dialogReturn = 0;  // the restart question's answer
};
Script g_script;
std::vector<std::string>* g_log = nullptr;
uint8_t* g_wm = nullptr;
uint8_t* g_adv = nullptr;
int32_t& RefDialogReturn() { return *reinterpret_cast<int32_t*>(g_wm + ao::kDialogReturn); }

// The image's hero samples: objects whose vtable's dispose (+4) records the slot.
struct FakeSample {
    const void* const* vtable;
    int index;
};
void __fastcall RefDispose(FakeSample* self, void*) { g_log->push_back(Fmt("dispose %d", self->index)); }
const void* const kSampleVtable[2] = {nullptr, reinterpret_cast<const void*>(&RefDispose)};
FakeSample g_samples[12];
FakeSample g_loaded[12];
int g_loadedCount = 0;

void __fastcall RTrim(void*, void*, int m) { g_log->push_back(Fmt("trimLoopingSounds %d", m)); }
void __fastcall RSetPointer(void*, void*, int frame, int set) { g_log->push_back(Fmt("setPointer %d %d", frame, set)); }
void __fastcall RDemobilize(void*, void*, int a, int b) { g_log->push_back(Fmt("demobilize %d %d", a & 0xff, b & 0xff)); }
void __fastcall RMobilize(void*, void*, int a, int b, int c) {
    g_log->push_back(Fmt("mobilize %d %d %d", a & 0xff, b & 0xff, c & 0xff));
}
void* __fastcall RAdvWinCtor(void* self, void*) {
    g_log->push_back("advWindow");
    return self;
}
void __fastcall RDoModal(void*, void*, int fade) {
    g_log->push_back(Fmt("doModal %d", fade));
    RefDialogReturn() = g_script.windowReturn;
}
void __fastcall RAdvWinDtor(void*, void*) { g_log->push_back("~advWindow"); }
void* __fastcall RSysWinCtor(void* self, void*) {
    g_log->push_back("sysWindow");
    return self;
}
void __fastcall RSysDoModal(void*, void*) {
    g_log->push_back("sysDoModal");
    RefDialogReturn() = g_script.windowReturn;
    At<int32_t>(ao::kWalkSpeed) = g_script.walkSpeed;
}
void __fastcall RSysWinDtor(void*, void*) { g_log->push_back("~sysWindow"); }
void __fastcall RViewWorld(void*, void*, int a, int b) { g_log->push_back(Fmt("viewWorld %d %d", a, b)); }
void __fastcall RViewPuzzle(void*, void*) { g_log->push_back("viewPuzzle"); }
void __fastcall RPlayRecorded(void*, void*) { g_log->push_back("playRecordedEvents"); }
void __fastcall RScenInfo(void*, void*) { g_log->push_back("showScenInfo"); }
void __fastcall RProcessSearch(void*, void*, int a, int b, int c) { g_log->push_back(Fmt("processSearch %d %d %d", a, b, c)); }
void __fastcall RNormalDialog(const char* text, int type, int x, int y, int res1, int extra1, int res2, int extra2,
                              int special, int timeout, int res3, int extra3) {
    g_log->push_back(std::string("normalDialog ") + text + Fmt(" %d %d %d", type, x, y) + Fmt(" %d %d %d", res1, extra1, res2) +
                     Fmt(" %d %d %d", extra2, special, timeout) + Fmt(" %d %d", res3, extra3));
    RefDialogReturn() = g_script.dialogReturn;
}
void __fastcall RSaveGame(int campaign) { g_log->push_back(Fmt("saveGame %d", campaign & 0xff)); }
void* __fastcall RGetSample(const char* name) {
    g_log->push_back(std::string("getSample ") + name);
    FakeSample* s = &g_loaded[g_loadedCount % 12];
    s->vtable = kSampleVtable;
    s->index = 100 + g_loadedCount++;
    return s;
}

class Host : public AdvOptionsHost {
public:
    void TrimLoopingSounds(int max) override { log.push_back(Fmt("trimLoopingSounds %d", max)); }
    void SetPointer(int frame, int set) override { log.push_back(Fmt("setPointer %d %d", frame, set)); }
    void DemobilizeCurrHero(bool a, bool b) override { log.push_back(Fmt("demobilize %d %d", a, b)); }
    void MobilizeCurrHero(bool a, bool b, bool c) override { log.push_back(Fmt("mobilize %d %d %d", a, b, c)); }
    void AdventureOptionsWindow() override {
        log.push_back("advWindow");
        log.push_back("doModal 0");
        dialogReturn = g_script.windowReturn;
        log.push_back("~advWindow");
    }
    void SystemOptionsWindow() override {
        log.push_back("sysWindow");
        log.push_back("sysDoModal");
        dialogReturn = g_script.windowReturn;
        walkSpeed = g_script.walkSpeed;
        log.push_back("~sysWindow");
    }
    int32_t& DialogReturn() override { return dialogReturn; }
    void ViewWorld(int a, int b) override { log.push_back(Fmt("viewWorld %d %d", a, b)); }
    void ViewPuzzle() override { log.push_back("viewPuzzle"); }
    void PlayRecordedEvents() override { log.push_back("playRecordedEvents"); }
    void ShowScenInfo() override { log.push_back("showScenInfo"); }
    void ProcessSearch(int a, int b, int c) override { log.push_back(Fmt("processSearch %d %d %d", a, b, c)); }
    void NormalDialog(const h3::ui::screens::NormalDialogArgs& a) override {
        log.push_back("normalDialog " + a.text + Fmt(" %d %d %d", a.type, a.x, a.y) + Fmt(" %d %d %d", a.res1, a.extra1, a.res2) +
                      Fmt(" %d %d %d", a.extra2, a.special, a.timeout) + Fmt(" %d %d", a.res3, a.extra3));
        dialogReturn = g_script.dialogReturn;
    }
    void SaveGame(bool campaign) override { log.push_back(Fmt("saveGame %d", campaign)); }
    void DisposeHeroSample(int index) override { log.push_back(Fmt("dispose %d", sampleIds[size_t(index)])); }
    void GetHeroSample(int index, const char* name) override {
        log.push_back(std::string("getSample ") + name);
        sampleIds[size_t(index)] = 100 + loaded++;
    }
    std::vector<std::string> log;
    int32_t dialogReturn = 0;
    int32_t walkSpeed = 0;
    std::array<int, 12> sampleIds{};
    int loaded = 0;
};

}  // namespace

TEST(Diff_AdvOptionsWrappers) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    std::vector<std::unique_ptr<uistand::BytePatch>> patches;
    auto trap = [&](uint32_t at, const void* to) { patches.push_back(std::make_unique<uistand::BytePatch>(at, uistand::Jump(at, to))); };
    auto global = [&](uint32_t at, uint32_t v) {
        std::vector<uint8_t> b(4);
        std::memcpy(b.data(), &v, 4);
        patches.push_back(std::make_unique<uistand::BytePatch>(at, b));
    };
    trap(ao::kTrimSounds, reinterpret_cast<const void*>(&RTrim));
    trap(ao::kSetPointer, reinterpret_cast<const void*>(&RSetPointer));
    trap(ao::kDemobilize, reinterpret_cast<const void*>(&RDemobilize));
    trap(ao::kMobilize, reinterpret_cast<const void*>(&RMobilize));
    trap(ao::kAdvWinCtor, reinterpret_cast<const void*>(&RAdvWinCtor));
    trap(ao::kDoModal, reinterpret_cast<const void*>(&RDoModal));
    trap(ao::kAdvWinDtor, reinterpret_cast<const void*>(&RAdvWinDtor));
    trap(ao::kSysWinCtor, reinterpret_cast<const void*>(&RSysWinCtor));
    trap(ao::kSysDoModal, reinterpret_cast<const void*>(&RSysDoModal));
    trap(ao::kSysWinDtor, reinterpret_cast<const void*>(&RSysWinDtor));
    trap(ao::kViewWorld, reinterpret_cast<const void*>(&RViewWorld));
    trap(ao::kViewPuzzle, reinterpret_cast<const void*>(&RViewPuzzle));
    trap(ao::kPlayRecorded, reinterpret_cast<const void*>(&RPlayRecorded));
    trap(ao::kScenInfo, reinterpret_cast<const void*>(&RScenInfo));
    trap(ao::kProcessSearch, reinterpret_cast<const void*>(&RProcessSearch));
    trap(ao::kNormalDialog, reinterpret_cast<const void*>(&RNormalDialog));
    trap(ao::kSaveGame, reinterpret_cast<const void*>(&RSaveGame));
    trap(ao::kGetSample, reinterpret_cast<const void*>(&RGetSample));
    // The globals: a window manager (m_dialogReturn), the game, the general texts (genrltxt 68 at +0x20 -> [68]),
    // the mouse manager (only passed), g_config's walk speed and g_gameCommand.
    std::vector<uint8_t> wm(0x80, 0), adv(0x400, 0), game(0x10, 0);
    static const char kRestart[] = "Are you sure you want to restart?";
    std::vector<uint32_t> lines(80, 0);
    lines[68] = uint32_t(uintptr_t(kRestart));
    std::vector<uint32_t> textRes(16, 0);
    textRes[0x20 / 4] = uint32_t(uintptr_t(lines.data()));
    global(ao::kWindowManager, uint32_t(uintptr_t(wm.data())));
    global(ao::kGame, uint32_t(uintptr_t(game.data())));
    global(ao::kGeneralText, uint32_t(uintptr_t(textRes.data())));
    global(ao::kMouseManager, uint32_t(uintptr_t(game.data())));
    global(ao::kWalkSpeed, At<uint32_t>(ao::kWalkSpeed));
    global(ao::kGameCommand, At<uint32_t>(ao::kGameCommand));
    g_wm = wm.data();
    g_adv = adv.data();
    std::vector<std::string> refLog;
    g_log = &refLog;

    std::mt19937 r(7711);
    const int32_t kAdvReturns[] = {-1, 0, 1, 2, 3, 4, 5, 6, 0x7802};
    const int32_t kSysReturns[] = {-1, 0, 101, 102, 103, 104, 105, 106, 107, 108, 109, 0x7802};
    int bad = 0, calls = 0, commands = 0, reloads = 0, restartsAccepted = 0, restartsRefused = 0;
    std::vector<int> advSeen(9, 0), sysSeen(12, 0);
    for (int c = 0; c < 600 && bad < 8; ++c) {
        const bool system = c % 2 == 1;
        const int k = int(r() % (system ? 12u : 9u));
        g_script.windowReturn = system ? kSysReturns[k] : kAdvReturns[k];
        (system ? sysSeen : advSeen)[size_t(k)]++;
        const int32_t speed0 = int32_t(r() % 5);
        g_script.walkSpeed = r() % 3 == 0 ? int32_t(r() % 5) : speed0;
        g_script.dialogReturn = r() % 2 ? 0x7805 : 0x7806;
        const uint8_t mobile = uint8_t(r() % 2);
        const int32_t command0 = int32_t(r() % 1000);
        // The image.
        refLog.clear();
        adv[ao::kMobile] = mobile;
        for (int i = 0; i < 11; ++i) {
            g_samples[i] = {kSampleVtable, i};
            const uint32_t p = uint32_t(uintptr_t(&g_samples[i]));
            std::memcpy(adv.data() + ao::kHeroSamples + 4 * i, &p, 4);
        }
        g_loadedCount = 0;
        RefDialogReturn() = int32_t(r());
        At<int32_t>(ao::kWalkSpeed) = speed0;
        At<int32_t>(ao::kGameCommand) = command0;
        int refResult = 0;
        if (system)
            refResult = ref::CallThis<uint8_t>(ao::kSystemOptions, static_cast<void*>(adv.data())) != 0;
        else
            ref::CallThis<void>(ao::kAdventureOptions, static_cast<void*>(adv.data()));
        // The port.
        Host h;
        for (int i = 0; i < 12; ++i) h.sampleIds[size_t(i)] = i;
        h.walkSpeed = speed0;
        int32_t command = command0;
        AdvOptionsState s;
        s.curHeroMobile = mobile;
        s.walkSpeed = &h.walkSpeed;
        s.gameCommand = &command;
        s.restartPrompt = kRestart;
        int myResult = 0;
        if (system)
            myResult = DoSystemOptions(h, s) ? 1 : 0;
        else
            DoAdventureOptions(h, s);
        ++calls;
        if (refResult) ++commands;
        if (system && g_script.walkSpeed != speed0) ++reloads;
        if (system && g_script.windowReturn == kSysOptRestart) ++(g_script.dialogReturn == 0x7805 ? restartsAccepted : restartsRefused);
        std::string d;
        if (refLog != h.log) {
            d = "records:";
            for (const std::string& e : refLog) d += " [" + e + "]";
            d += " vs";
            for (const std::string& e : h.log) d += " [" + e + "]";
        } else if (refResult != myResult) {
            d = "result " + std::to_string(refResult) + " vs " + std::to_string(myResult);
        } else if (At<int32_t>(ao::kGameCommand) != command) {
            d = "g_gameCommand " + std::to_string(At<int32_t>(ao::kGameCommand)) + " vs " + std::to_string(command);
        } else if (At<int32_t>(ao::kWalkSpeed) != h.walkSpeed) {
            d = "walk speed";
        }
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, std::string(system ? "doSystemOptions" : "doAdventureOptions") + " return " +
                                               std::to_string(g_script.windowReturn) + ": " + d);
    }
    g_log = nullptr;
    std::printf("  %d calls, %d game commands, %d walk speed changes, restarts %d accepted / %d refused\n", calls,
                commands, reloads, restartsAccepted, restartsRefused);
    for (int v : advSeen) CHECK(v > 0);
    for (int v : sysSeen) CHECK(v > 0);
    CHECK(reloads > 0);
    CHECK(restartsAccepted > 0 && restartsRefused > 0);
    CHECK_EQ(bad, 0);
}
