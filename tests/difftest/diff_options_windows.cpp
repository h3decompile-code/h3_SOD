// The adventure screen's options windows on the screens' stand: TAdventureOptionsWindow (h3/ui/screens/
// adventure_options.h) with and without a current hero, for the local human and another player, and
// TSystemOptionsWindow (system_options.h) over random preferences (walk speeds, the computer's speed, volumes, scroll
// speed, video quality, the switches, the tutorial). Each window built and run by the image's code and by ours with
// the same input: hovers (the rollover line and the pointer), right clicks (the help boxes), clicks on every button
// (the choices, the switches, the "unsaved game" question answered both ways), hotkeys; the screens, the update
// rectangles, the pointers, the message boxes, the dialog's return, the hover latch, g_config afterwards and the
// preferences' write are compared.
#include <windows.h>
#undef DialogBox

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/screen_stand.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"
#include "h3/ui/menu/menu_system_options.h"
#include "h3/ui/screens/adventure_options.h"
#include "h3/ui/screens/quest_log.h"
#include "h3/ui/screens/system_options.h"
#include "h3/ui/screens/view_world.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/widgets.h"
#include "smoke_widgets.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::screens;

// The smokes press these buttons by the ids of smoke_widgets.h.
using SmokeId = test::SystemOptionsId;
static_assert(int(SmokeId::kLoadGame) == SystemOptionsWindow::kLoadGame && int(SmokeId::kQuit) == SystemOptionsWindow::kQuit &&
              int(SmokeId::kMainMenu) == SystemOptionsWindow::kMainMenu && int(SmokeId::kReturn) == SystemOptionsWindow::kReturn &&
              int(SmokeId::kMods) == SystemOptionsWindow::kMods && int(SmokeId::kGraphics) == SystemOptionsWindow::kGraphics);

namespace {

namespace ow {  // GOG addresses
constexpr uistand::GogAddr kAdvOptionsCtor = 0x4051d0, kAdvOptionsDelete = 0x405690, kLastImHover = 0x65f46c;
constexpr uistand::GogAddr kSysOptionsCtor = 0x5b1790, kSysOptionsDelete = 0x5b3010, kSysOptionsModal = 0x5b30b0;
constexpr uistand::GogAddr kWritePrefs = 0x50c1b0, kAdjustSound = 0x59a0c0, kAdjustMusic = 0x59a1b0;
constexpr uistand::GogAddr kConfig = 0x698758, kSoundManager = 0x6993c4;
constexpr uint32_t kGameTutorial = 0x1f69d;
constexpr uistand::GogAddr kRemoteOn = 0x69954c, kGetLocalPlayer = 0x4ce9b0, kTransmitRemoteData = 0x5545f0;
// button::s_clickSample and soundManager::memorySample(sample*) (thiscall, ret 4): the switches' click (uitest7).
constexpr uistand::GogAddr kClickSample = 0x694da4, kMemorySample = 0x59a210;
}  // namespace ow

// CAdvPopup's popup latch in a network game: the image's session is a stand-in whose message handler is the image's
// own CNetMsgHandlerPause (vtable 0x640f04); ours is the same behaviour.
constexpr uistand::GogAddr kDPlayPtr = 0x69d808, kPauseHandlerVtable = 0x640f04;
class PausePump : public h3::ui::screens::NetPopupPump {
public:
    uint8_t& InPopup() override { return inPopup; }
    void CheckHandleNet(uint8_t, uint8_t*) override {}
    bool AbortPopupMsg() override { return false; }
    uint8_t inPopup = 0;
};

// A network message as both sides log it (the header's size word gives its length).
std::string NetMsgLine(const uint8_t* m, int32_t toWho, int compress, int guaranteed, int32_t localQuick) {
    uint32_t size;
    std::memcpy(&size, m + 12, 4);
    std::string out = "transmit to " + std::to_string(toWho) + " c" + std::to_string(compress) + " g" +
                      std::to_string(guaranteed) + " local quick " + std::to_string(localQuick) + ":";
    char b[4];
    for (uint32_t i = 0; i < size && i < 64; ++i) std::snprintf(b, sizeof b, "%02x", m[i]), out += b;
    return out;
}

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

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

uint32_t Get32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

scrstand::Screens* g_s = nullptr;
void __cdecl RecWritePrefs() { g_s->refCalls.push_back("writePrefs"); }

struct Target {
    int x, y, w, h;
};

Message At(int x0, int y0, const Target& t, int px, int py, int id, int qualifier = 0) {
    Message m;
    m.codeX = m.mouseX = x0 + t.x + px;
    m.codeY = m.mouseY = y0 + t.y + py;
    m.id = id;
    m.qualifier = qualifier;
    return m;
}

// Random gestures over the window's targets (moves, clicks, right clicks), then nothing: the feeders' escape key ends
// a window still open.
void Gestures(std::mt19937& r, scrstand::Screens& s, int x0, int y0, const std::vector<Target>& targets, int count,
              const std::vector<int>& keys) {
    Message lost;
    lost.id = kMsgMouseMove;
    s.Post(lost);
    for (int i = count; i > 0; --i) {
        if (!keys.empty() && r() % 10 == 0) {
            Message k;
            k.id = kMsgKeyDown;
            k.codeX = keys[r() % keys.size()];
            s.Post(k);
            k.id = kMsgKeyUp;
            s.Post(k);
            continue;
        }
        const Target& t = targets[r() % targets.size()];
        const int px = Between(r, 0, t.w - 1), py = Between(r, 0, t.h - 1);
        s.Post(At(x0, y0, t, px, py, kMsgMouseMove));
        const int what = int(r() % 6);
        if (what <= 2) {
            s.Post(At(x0, y0, t, px, py, kMsgLeftDown));
            s.Post(At(x0, y0, t, px, py, kMsgLeftUp));
        } else if (what == 3) {
            s.Post(At(x0, y0, t, px, py, kMsgRightDown, kModRight));
            s.Post(At(x0, y0, t, px, py, kMsgRightUp, kModRight));
        }
    }
}

}  // namespace

TEST(Diff_MapAdventureOptions) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    g_s = &s;
    std::mt19937 r(5511);
    int bad = 0, cases = 0, refused = 0, choices = 0, helps = 0;
    const int n = test::Cases(240);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        const int local = int(r() % 8);
        const int current = r() % 5 == 0 ? int(r() % 8) : local;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        const bool hasHero = r() % 3 != 0;
        g.players[size_t(current)].currentHero = hasHero ? int32_t(r() % 156) : -1;
        s.SetPlayers(local, local, current);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        int hover = r() % 2 ? -1 : Between(r, 1, 5);
        uistand::At<int32_t>(ow::kLastImHover) = hover;
        const int x0 = 255, y0 = 106;
        std::vector<Target> targets;
        for (int k = 0; k < 5; ++k) targets.push_back({25, 24 + 58 * k, 49, 51});
        targets.push_back({203, 313, 64, 32});
        targets.push_back({0, 0, 289, 387});
        Gestures(r, s, x0, y0, targets, Between(r, 0, 10), {47, 25, 32, 23, 19, 28, 1});
        // UI round 16: every fourth case the pointer leaves the window over a widget, then outside it: findWidget's -1
        // with the latch set (the default pointer, GOG 0x4058cf). No draw from r: the other cases are as before.
        if (c % 4 == 3) {
            s.Post(At(x0, y0, targets[0], 10, 10, kMsgMouseMove));
            s.Post(At(0, 0, Target{0, 0, 1, 1}, 120, 60, kMsgMouseMove));
        }
        s.escapeWhenDone = true;
        for (int k = 0; k < 4; ++k) s.Answer(0x7805);
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        std::vector<uint8_t> window(0x200, 0);
        if (!Guarded([&] {
                void* w = window.data();
                ref::CallThis<void*>(ow::kAdvOptionsCtor, w);
                const uint32_t doModal = Get32(reinterpret_cast<const uint8_t*>(uintptr_t(Get32(window.data()) + 6 * 4)));
                ref::CallThis<void>(doModal, w, 0);
                ref::CallThis<void*>(ow::kAdvOptionsDelete, w, 0);
            })) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        const int refHover = uistand::At<int32_t>(ow::kLastImHover);
        uistand::g_clock = clock0;
        const bool localHuman = s.world.LocalHuman(current);
        {
            AdventureOptionsWindow w(s.world, hasHero, false, localHuman, hover);
            w.DoModal(false);
        }
        ++cases;
        std::string d = s.Compare();
        if (d.empty() && refHover != hover) d = "the hover latch " + std::to_string(refHover) + " vs " + std::to_string(hover);
        if (s.Refused()) {
            ++refused;
            continue;
        }
        const int ret = s.st.wm->dialogReturn;
        choices += ret >= 1 && ret <= 5 ? 1 : 0;
        helps += int(s.host.dialogs.size());
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::printf("  %d windows (%d not reproduced), %d choices, %d help boxes\n", cases, refused, choices, helps);
    CHECK(choices > 0);
    CHECK_EQ(bad, 0);
}

namespace menuoptions {
// Set by the HD stand's picture test: HD's way to open the window over the main menu, run in place of the image's plain
// constructor, modal loop and destructor (hd_picture_windows.cpp).
void (*openInImage)() = nullptr;
// HD speaks Russian: its label of the window's last switch (set by the same file).
bool russian = false;
}  // namespace menuoptions

TEST(Diff_MapSystemOptions) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    g_s = &s;
    uistand::BytePatch prefsPatch(ow::kWritePrefs, uistand::Jump(ow::kWritePrefs, reinterpret_cast<const void*>(&RecWritePrefs)));
    uistand::BytePatch soundPatch(ow::kAdjustSound, {0xC3});
    uistand::BytePatch musicPatch(ow::kAdjustMusic, {0xC3});
    // A stand-in sound manager: the volumes save and restore its m_playSounds around the adjustments.
    alignas(4) static uint8_t soundManager[0x400];
    const uint32_t savedSound = uistand::At<uint32_t>(ow::kSoundManager);
    uistand::At<uint32_t>(ow::kSoundManager) = uint32_t(uintptr_t(soundManager));
    std::vector<uint8_t> savedConfig(sizeof(h3::game::Config));
    std::memcpy(savedConfig.data(), &uistand::At<uint8_t>(ow::kConfig), savedConfig.size());
    // The network's arms: g_remoteOn set in a quarter of the cases; game::getLocalPlayer answers a stand-in record
    // and transmitRemoteData is logged.
    const uint32_t savedRemote = uistand::At<uint32_t>(ow::kRemoteOn);
    const uint32_t savedDPlay = uistand::At<uint32_t>(kDPlayPtr);
    alignas(4) static uint8_t refHandler[0x10], refDPlay[0x100];
    PausePump myPump;
    alignas(4) static uint8_t localRecord[0x168];
    std::vector<std::string> refNet, myNet;
    calltrap::Traps traps;
    traps.Add(ow::kGetLocalPlayer, 0, calltrap::Conv::Callee, [](const calltrap::Call&) {
        return uint32_t(uintptr_t(localRecord));
    });
    // transmitRemoteData: the message in ECX, toWho in EDX, the two flags on the stack (ret 8).
    traps.Add(ow::kTransmitRemoteData, 2, calltrap::Conv::Callee, [&refNet](const calltrap::Call& c) {
        int32_t quick;
        std::memcpy(&quick, localRecord + 0xe4, 4);
        refNet.push_back(NetMsgLine(reinterpret_cast<const uint8_t*>(uintptr_t(c.ecx)), int32_t(c.edx), int(c.A(0) & 0xff),
                                    int(c.A(1) & 0xff), quick));
        return 1u;
    });
    // The switches' click: button::s_clickSample loaded in half of the cases (a stand-in sample record; the window
    // writes its fields and plays it through soundManager::memorySample, logged), ours through clickSample.
    alignas(4) static uint8_t clickSample[0x40];
    const uint32_t savedClick = uistand::At<uint32_t>(ow::kClickSample);
    int refClicks = 0;
    traps.Add(ow::kMemorySample, 1, calltrap::Conv::Callee, [&refClicks](const calltrap::Call&) {
        ++refClicks;
        return 0u;
    });
    std::mt19937 r(6622);
    int bad = 0, cases = 0, refused = 0, writes = 0, exits = 0, remotes = 0, sends = 0, clicks = 0, mutes = 0;
    const int n = test::Cases(320);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        const int local = int(r() % 8);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        h3::game::Config config;
        std::memcpy(&config, savedConfig.data(), sizeof config);
        config.walkSpeed[1] = Between(r, 1, 4);  // the walk speed buttons are 224..227: 223 + speed
        config.walkSpeed[0] = Between(r, 2, 5);
        config.blackoutComputer = config.walkSpeed[0] == 5;
        // The buttons' click (button::select plays s_clickSample) and the switches' own: counted on both sides.
        // Volumes: 0 now and then (uitest7): a volume button then asks the sound manager's driver (m_ds +0x3c, the
        // stand-in's 0: no audio) and only shows the "audio unavailable" box.
        config.musicVolume = r() % 4 == 0 ? 0 : Between(r, 1, 9);
        config.soundVolume = config.lastSoundVolume = r() % 4 == 0 ? 0 : Between(r, 1, 9);
        mutes += config.musicVolume == 0 || config.soundVolume == 0;
        const bool clickLoaded = r() % 2 == 0;
        std::memset(clickSample, 0, sizeof clickSample);
        uistand::At<uint32_t>(ow::kClickSample) = clickLoaded ? uint32_t(uintptr_t(clickSample)) : 0u;
        refClicks = 0;
        s.st.ui.clickSample = clickLoaded;
        s.st.host.clickSounds = 0;
        config.windowScrollSpeed = Between(r, 0, 2);
        config.binkVideo = Between(r, 0, 1);
        for (int32_t* f : {&config.showRoute, &config.moveReminder, &config.quickCombat, &config.videoSubtitles,
                           &config.townOutlines, &config.animateSpellBook})
            *f = int32_t(r() % 2);
        std::memcpy(&uistand::At<uint8_t>(ow::kConfig), &config, sizeof config);
        const bool tutorial = r() % 6 == 0;
        s.refGame[ow::kGameTutorial] = uint8_t(tutorial);
        const bool remote = r() % 3 == 0 && !menuoptions::openInImage;  // (no network game under the menu)
        remotes += remote;
        uistand::At<uint32_t>(ow::kRemoteOn) = remote ? 1u : 0u;
        const uint8_t pumpLatch = uint8_t(r() % 2);
        std::memset(refHandler, 0, sizeof refHandler);
        scrstand::Put32(refHandler, kPauseHandlerVtable);
        refHandler[4] = pumpLatch;
        std::memset(refDPlay, 0, sizeof refDPlay);
        const uint32_t handler = uint32_t(uintptr_t(refHandler));
        std::memcpy(refDPlay + 0xf0, &handler, 4);
        uistand::At<uint32_t>(kDPlayPtr) = remote ? uint32_t(uintptr_t(refDPlay)) : 0u;
        refNet.clear();
        myNet.clear();
        std::memset(localRecord, 0, sizeof localRecord);
        const int x0 = 159, y0 = 56;
        std::vector<Target> targets = {{246, 298, 100, 48}, {357, 298, 100, 48}, {246, 357, 100, 48}, {357, 357, 100, 48},
                                       {246, 415, 100, 48}, {357, 415, 100, 48}, {0, 0, 481, 487}};
        for (int slot = 1; slot < 10; ++slot) targets.push_back({29 + slot * 19, 359, 18, 36}), targets.push_back({29 + slot * 19, 425, 18, 36});
        for (int k = 0; k < 4; ++k) targets.push_back({28 + 48 * k, 77, 46, 32}), targets.push_back({28 + 48 * k, 144, 46, 32});
        for (int k = 0; k < 3; ++k) targets.push_back({28 + 64 * k, 210, 62, 32});
        targets.push_back({28, 276, 94, 32});
        targets.push_back({124, 276, 94, 32});
        for (int k = 0; k < 6; ++k) targets.push_back({246, 55 + 32 * k, 32, 24});
        // The command buttons end the window: they get fewer clicks so that the switches are met first.
        std::vector<Target> some(targets.begin() + (r() % 3 ? 6 : 0), targets.end());
        if (remote)  // the quick combat switch (237) more often: its network message
            for (int k = 0; k < 8; ++k) some.push_back({246, 55 + 32 * 2, 32, 24});
        Gestures(r, s, x0, y0, some, Between(r, 0, 16), {38, 31, 19, 50, 16, 1});
        s.escapeWhenDone = true;
        for (int k = 0; k < 6; ++k) s.Answer(r() % 2 ? 0x7805 : 0x7806);
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        std::vector<uint8_t> window(0x200, 0);
        if (!Guarded([&] {
                if (menuoptions::openInImage) return menuoptions::openInImage();
                void* w = window.data();
                ref::CallThis<void*>(ow::kSysOptionsCtor, w);
                ref::CallThis<void>(ow::kSysOptionsModal, w);
                ref::CallThis<void*>(ow::kSysOptionsDelete, w, 0);
            })) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        h3::game::Config refConfig;
        std::memcpy(&refConfig, &uistand::At<uint8_t>(ow::kConfig), sizeof refConfig);
        uistand::g_clock = clock0;
        SystemOptionsWorld ow2;
        ow2.config = &config;
        ow2.tutorial = tutorial;
        ow2.writePrefs = [&s] { s.host.calls.push_back("writePrefs"); };
        int myClicks = 0;
        if (clickLoaded) ow2.clickSample = [&myClicks] { ++myClicks; };
        ow2.remoteOn = remote;
        ow2.russian = menuoptions::russian;
        int32_t myLocalQuick = 0;
        ow2.setLocalQuickCombat = [&myLocalQuick](int32_t q) { myLocalQuick = q; };
        ow2.transmit = [&](const uint8_t* m, uint32_t, int32_t toWho, bool compress, bool guaranteed) {
            myNet.push_back(NetMsgLine(m, toWho, compress, guaranteed, myLocalQuick));
        };
        uistand::At<uint32_t>(ow::kRemoteOn) = 0;
        uistand::At<uint32_t>(kDPlayPtr) = 0;
        s.world.remoteOn = remote;
        s.world.netPump = remote ? &myPump : nullptr;
        myPump.inPopup = pumpLatch;
        if (menuoptions::openInImage) {  // menu::SystemOptionsHook and App::OpenSystemOptions
            s.host.VideoPause();
            h3::ui::menu::RunMenuSystemOptions(s.world, ow2);
            s.host.VideoResume();
        } else {
            SystemOptionsWindow w(s.world, ow2);
            w.DoModal(false);
        }
        s.world.remoteOn = false;
        s.world.netPump = nullptr;
        ++cases;
        std::string d = s.Compare();
        if (d.empty() && std::memcmp(&refConfig, &config, sizeof config) != 0) d = "g_config";
        myClicks += s.st.host.clickSounds;
        s.st.ui.clickSample = false;
        if (d.empty() && refClicks != myClicks)
            d = "click samples " + std::to_string(refClicks) + " vs " + std::to_string(myClicks);
        clicks += myClicks;
        if (d.empty() && refNet != myNet)
            d = "network messages: " + std::to_string(refNet.size()) + " vs " + std::to_string(myNet.size()) +
                (refNet.empty() ? std::string() : " ref " + refNet[0]) + (myNet.empty() ? std::string() : " ours " + myNet[0]);
        sends += int(myNet.size());
        if (s.Refused()) {
            ++refused;
            continue;
        }
        for (const std::string& call : s.host.calls) writes += call == "writePrefs" ? 1 : 0;
        const int ret = s.st.wm->dialogReturn;
        exits += ret >= 102 && ret <= 108 ? 1 : 0;
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::memcpy(&uistand::At<uint8_t>(ow::kConfig), savedConfig.data(), savedConfig.size());
    uistand::At<uint32_t>(ow::kSoundManager) = savedSound;
    uistand::At<uint32_t>(ow::kRemoteOn) = savedRemote;
    uistand::At<uint32_t>(kDPlayPtr) = savedDPlay;
    uistand::At<uint32_t>(ow::kClickSample) = savedClick;
    std::printf("  %d windows (%d not reproduced, %d network, %d with a volume 0), %d preference writes, %d commands, "
                "%d messages, %d click samples\n", cases, refused, remotes, mutes, writes, exits, sends, clicks);
    CHECK(writes > 0);
    CHECK(sends > 0 || menuoptions::openInImage || h3::mod::HdPlus());  // (HD+ answers the switch itself: nothing sent)
    CHECK(exits > 0 || menuoptions::openInImage);
    CHECK_EQ(bad, 0);
}

// Not the original's: the mod version's own check box of the system options (SystemOptionsWorld::recording). Not there
// unless asked for; under the original's six, over the row of plates; a click turns the option, a setter that leaves the
// option as it was leaves the box too, the original's settings stay, the right click tells what it is.
TEST(MapSystemOptions_OwnCheck) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    g_s = &s;
    using W = SystemOptionsWindow;
    for (const bool tall : {false, true}) {
        s.Reset(1);
        h3::game::Config config{};
        config.walkSpeed[1] = 2, config.walkSpeed[0] = 3, config.musicVolume = config.soundVolume = 5;
        const h3::game::Config before = config;
        SystemOptionsWorld o;
        o.config = &config;
        if (tall) o.openMods = [] {};
        {
            W without(s.world, o);
            CHECK(!without.GetWidget(W::kRecording) && !without.GetWidget(W::kRecordingLabel));
        }
        bool on = true, refuse = false;
        int asked = 0;
        o.recording.get = [&] { return on; };
        o.recording.set = [&](bool v) { ++asked, on = refuse ? on : v; };
        o.recording.label = [] { return std::string("Record the replay"); }, o.recording.about = [] { return std::string("What it does"); };
        W w(s.world, o);
        {  // a recording keeps the original's places: each point of its widgets is found there and back
            using Whose = h3::ui::Window::Whose;
            SystemOptionsWorld theirs;
            theirs.config = &config;
            W plain(s.world, theirs);
            for (const h3::ui::Widget* mine : w.widgets) {
                if (mine->id < 0 || mine->id == W::kBackground) continue;
                const h3::ui::Widget* v = plain.GetWidget(mine->id);
                for (const int at : {0, 1}) {
                    int x = w.x + mine->x + at * (mine->width - 1), y = w.y + mine->y + at * (mine->height - 1);
                    const int x0 = x, y0 = y;
                    const Whose whose = w.OriginalPlace(x, y);
                    CHECK(whose == (v ? Whose::kMoved : Whose::kOwn));
                    if (!v) continue;
                    CHECK(x == plain.x + v->x + at * (v->width - 1) && y == plain.y + v->y + at * (v->height - 1));
                    w.PlaceHere(x, y);
                    CHECK(x == x0 && y == y0);
                    CHECK(plain.OriginalPlace(x, y) == Whose::kSame);
                }
            }
            if (tall) CHECK(w.GetWidget(W::kMods)->y < w.GetWidget(W::kQuit)->y);  // the way out is the last row
        }
        const auto* box = dynamic_cast<const h3::ui::IconWidget*>(w.GetWidget(W::kRecording));
        const h3::ui::Widget *label = w.GetWidget(W::kRecordingLabel), *last = w.GetWidget(W::kAnimateSpellbook), *first = w.GetWidget(W::kShowPath);
        CHECK(box && label && last && first);
        if (!box || !label || !last || !first) return;
        CHECK_EQ(int(box->x), int(first->x));
        CHECK_EQ((box->y - last->y) * 5, last->y - first->y);  // the six boxes' distance
        CHECK_EQ(int(last->y), 55 + 5 * 32);                    // in the sockets the background has for them
        CHECK(box->y + box->height <= 273);                     // the background's line under them, lowered for the seventh
        for (const h3::ui::Widget* v : w.widgets)
            for (const h3::ui::Widget* mine : {static_cast<const h3::ui::Widget*>(box), label})
                if (v != mine && v->id != W::kBackground)
                    CHECK(v->x >= mine->x + mine->width || mine->x >= v->x + v->width || v->y >= mine->y + mine->height || mine->y >= v->y + v->height);
        CHECK_EQ(int(box->frame), 1);
        const auto send = [&](int event) {
            h3::ui::Message m;
            m.id = h3::ui::kMsgWidget, m.codeX = event, m.codeY = W::kRecording;
            return w.WindowHandler(m);
        };
        CHECK_EQ(send(h3::ui::kEvDeselect), int(h3::ui::kConsume));
        CHECK(!on && box->frame == 0 && asked == 1);
        refuse = true;
        send(h3::ui::kEvDeselect);
        CHECK(!on && box->frame == 0 && asked == 2);
        refuse = false;
        send(h3::ui::kEvDeselect);
        CHECK(on && box->frame == 1);
        const size_t dialogs = s.host.dialogs.size();
        send(h3::ui::kEvRightSelect);
        CHECK_EQ(s.host.dialogs.size(), dialogs + 1);
        if (s.host.dialogs.size() > dialogs) CHECK(s.host.dialogs.back().text == "{Record the replay}\n\nWhat it does");
        CHECK(on && !w.prefsChanged && std::memcmp(&before, &config, sizeof config) == 0);
    }
}

// The quest log window: doQuestLog 0x52e430 of the image against ours over the stand's game (no seer huts or quest
// guards: the empty log, its slider and the exit button); moves, clicks on the slider and the button, the Enter key.
TEST(Diff_MapQuestLog) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    g_s = &s;
    const uint32_t kDoQuestLog = uistand::ImageAddress(0x52e430);
    std::mt19937 r(7733);
    // The stand records doQuestLog for the other screens: its first bytes back from the exe for this test.
    const uint8_t* original = s.port.exe.At(kDoQuestLog, 5);
    if (!original) {
        test::Fail(__FILE__, __LINE__, "doQuestLog's bytes");
        return;
    }
    uistand::BytePatch restore(kDoQuestLog, std::vector<uint8_t>(original, original + 5));
    h3::map::QuestTextContext quests;
    QuestLogWorld log;
    log.quests = &quests;
    int bad = 0, cases = 0, refused = 0;
    const int n = test::Cases(80);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        const int local = int(r() % 8);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        const int x0 = 205, y0 = 32;
        const std::vector<Target> targets = {{335, 112, 16, 343}, {324, 470, 32, 32}, {0, 0, 389, 535}, {45, 122, 285, 320}};
        Gestures(r, s, x0, y0, targets, Between(r, 0, 10), {28});
        s.escapeWhenDone = true;
        s.escapeKey = 28;
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        if (!Guarded([&] { ref::CallFast<void>(kDoQuestLog, local); })) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        uistand::g_clock = clock0;
        DoQuestLog(s.world, log, local);
        s.escapeKey = kKeyEscape;
        ++cases;
        const std::string d = s.Compare();
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::printf("  %d quest logs (%d not reproduced)\n", cases, refused);
    CHECK(cases > 0);
    CHECK_EQ(bad, 0);
}

// The view world window's panel: TViewWorldWindow's constructor 0x5fa600 (on zeroed memory: the origin's level 0) and
// heroWindow::drawWindow of the image against ours for each local player; the map part is the view's
// (Diff_AdvMapViewWorld).
TEST(Diff_MapViewWorldPanel) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    g_s = &s;
    constexpr uistand::GogAddr kCtor = 0x5fa600, kDelete = 0x5fbd30, kDrawWindow = 0x5ff020;
    constexpr uistand::GogAddr kMemoryBuffer = 0x6aac28, kIcons = 0x6aac20;
    ViewWorldHost host;
    host.levels = 1;
    int bad = 0, cases = 0;
    for (int local = 0; local < 8 && bad < 8; ++local) {
        s.game.players = {};
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        s.game.players[size_t(local)].human = 1;
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(local * 77 + 5));
        // The destructor deletes g_memoryBuffer (none) and disposes g_csVwIcons: a reference of its own.
        uistand::At<uint32_t>(kMemoryBuffer) = 0;
        // uitest13: on odd players the scratch bitmap doViewWorld makes (new Bitmap16Bit(64, 64), 0x44df70) is held,
        // as in the game: the destructor's delete (0x5fbd97). The window's drawing does not read it.
        if (local % 2) {
            void* b = ref::CallCdecl<void*>(uistand::GogAddr(0x616ed2), 0x40u);
            ref::CallThis<void*>(uistand::GogAddr(0x44df70), b, 64, 64);
            uistand::At<uint32_t>(kMemoryBuffer) = uint32_t(uintptr_t(b));
        }
        uistand::At<uint32_t>(kIcons) = uint32_t(uintptr_t(ref::CallFast<void*>(ref::Addr{0x55c9c0, 0}, "VWsymbol.def")));
        std::vector<uint8_t> window(0x200, 0);
        if (!Guarded([&] {
                void* w = window.data();
                ref::CallThis<void*>(kCtor, w);
                ref::CallThis<void>(kDrawWindow, w, 0, -65535, 65535);
                ref::CallThis<void*>(kDelete, w, 0);
            })) {
            test::Fail(__FILE__, __LINE__, "the image faulted");
            break;
        }
        {
            ViewWorldWindow w(s.world, host, 0);
            w.DrawWindow(false, -65535, 65535);
        }
        ++cases;
        const std::string d = s.Compare();
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "player " + std::to_string(local) + ": " + d);
    }
    uistand::At<uint32_t>(kMemoryBuffer) = 0;  // the last one was deleted
    std::printf("  %d panels\n", cases);
    CHECK_EQ(bad, 0);
}

// Block B0 part 3: HD.TE's "Show object messages" check box in ours (Options::Hd::loaded; HD's handlers themselves
// are compared with these rules on the HD stand: HdUi_ObjectMessagesBox). The last label is HD's text, the check box
// 242 shows skipMapMessages ^ 1, a click (0x200, 13, 242) flips the option through setSkipMapMessages and shows the
// new frame without the original's handling (no preference write), a right click (0x200, 14, 242) shows HD's popup;
// with the group off the window is the original's (the spell book's switch).
TEST(Diff_MapSystemOptionsHdBox) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    h3::mod::Options savedOptions = h3::mod::Current();
    int bad = 0;
    for (int hd = 0; hd <= 1; ++hd)
        for (int skip = 0; skip <= 1; ++skip)
            for (int russian = 0; russian <= 1; ++russian) {
                h3::mod::Current().hd.loaded = hd != 0;
                h3::mod::Current().hd.skipMapMessages = skip != 0;
                s.Reset(uint32_t(17 + hd * 4 + skip * 2 + russian));
                h3::game::Config config;
                std::memcpy(&config, &uistand::At<uint8_t>(ow::kConfig), sizeof config);
                config.animateSpellBook = 1 - skip;  // distinct from the HD frame where they could be confused
                SystemOptionsWorld o;
                o.config = &config;
                o.russian = russian != 0;
                int sets = 0;
                bool setTo = false;
                o.setSkipMapMessages = [&](bool on) {
                    ++sets, setTo = on;
                    h3::mod::Current().hd.skipMapMessages = on;
                };
                int writes = 0;
                o.writePrefs = [&writes] { ++writes; };
                SystemOptionsWindow w(s.world, o);
                auto fail = [&](const std::string& what) {
                    ++bad;
                    test::Fail(__FILE__, __LINE__,
                               "hd " + std::to_string(hd) + " skip " + std::to_string(skip) + " ru " +
                                   std::to_string(russian) + ": " + what);
                };
                // the label beside the box (the sixth label, at 282, 55 + 32 * 5 in the window)
                const TextWidget* label = nullptr;
                for (Widget* wd : w.widgets)
                    if (wd->x == 282 && wd->y == 55 + 32 * 5)
                        if (const auto* t = dynamic_cast<const TextWidget*>(wd)) label = t;
                const std::string want = hd ? HdObjectMessagesLabel(russian != 0) : s.world.General(578);
                if (!label || label->text != want) fail("label '" + (label ? label->text : std::string("?")) + "'");
                auto frame = [&] {
                    const auto* box = dynamic_cast<const IconWidget*>(w.GetWidget(SystemOptionsWindow::kAnimateSpellbook));
                    return box ? box->frame : -100;
                };
                const int wantFrame = hd ? (skip ? 0 : 1) : config.animateSpellBook;
                if (frame() != wantFrame) fail("frame " + std::to_string(frame()));
                if (!hd) continue;
                Message click;
                click.id = kMsgWidget;
                click.codeX = kEvDeselect;
                click.codeY = SystemOptionsWindow::kAnimateSpellbook;
                const int r1 = w.WindowHandler(click);
                if (r1 != kConsume || sets != 1 || setTo == (skip != 0) || frame() != (setTo ? 0 : 1) ||
                    config.animateSpellBook != 1 - skip || w.prefsChanged)
                    fail("click: return " + std::to_string(r1) + " sets " + std::to_string(sets));
                const size_t dialogs = s.host.dialogs.size();
                Message right = click;
                right.codeX = kEvRightSelect;
                const int r2 = w.WindowHandler(right);
                if (r2 != kConsume || s.host.dialogs.size() != dialogs + 1 ||
                    s.host.dialogs.back().text != HdObjectMessagesPopup(russian != 0) ||
                    s.host.dialogs.back().type != h3::ui::kMbPopup)
                    fail("right click");
                (void)writes;
            }
    h3::mod::Current() = savedOptions;
    CHECK_EQ(bad, 0);
}
