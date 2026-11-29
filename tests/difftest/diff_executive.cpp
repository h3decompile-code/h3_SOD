// Diff test of the executive's manager list (h3/ui/executive.h, GOG only): the image's executive 0x4b0900 over fake
// managers (an image-side buffer per manager with a vtable whose open and close record their calls and can fail) and
// the port over the mirrored fakes. Random runs of addManager 0x4b0b20 (priorities -1, equal, lower and higher, null
// managers, failing opens, managers already in the list), removeManager 0x4b0bf0 (in and out of the list),
// callManager 0x4b0c70 (from the adventure manager and from another one) and, per run, initSystem 0x4b0910 and
// shutDownSystem 0x4b0990. Trapped: the main loop, shutDown, the input and sound managers, earlyShutDownSystem and the
// adventure manager's screen calls. After every call the calls made, both lists (head, tail, current, every manager's
// links, priority and status) and the results must agree.
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/ui/executive.h"
#include "test.h"

using h3::ui::BaseManager;
using h3::ui::Executive;

namespace {

constexpr uint32_t kCtor = 0x4b0900, kInitSystem = 0x4b0910, kShutDownSystem = 0x4b0990, kAddManager = 0x4b0b20,
                   kRemoveManager = 0x4b0bf0, kCallManager = 0x4b0c70;
constexpr uint32_t kMainLoop = 0x4b0e40, kShutDown = 0x4f3690, kEarlyShutDown = 0x5bc690, kSleepAll = 0x5ff5b0,
                   kRedrawAdv = 0x417420, kChangeMenu = 0x4f8180, kForceNewHover = 0x419570, kOverrideBottom = 0x415d60,
                   kFadeScreen = 0x602c50;
constexpr uint32_t kMouseManager = 0x699260, kAdvManager = 0x699268, kWindowManager = 0x699280,
                   kInputManager = 0x6994e0, kSoundManager = 0x6993c4, kGeneralText = 0x6a5d5c,
                   kShutDownDone = 0x699608;
constexpr int kManagers = 8;

std::vector<std::string> g_refLog;
alignas(4) uint8_t g_ref[kManagers][0x400];
bool g_refFail[kManagers];

int RefIndex(const void* p) {
    for (int i = 0; i < kManagers; ++i)
        if (p == g_ref[i]) return i;
    return p ? 99 : -1;
}
uint32_t Get(const uint8_t* p, uint32_t off) {
    uint32_t v;
    std::memcpy(&v, p + off, 4);
    return v;
}
void Set(uint8_t* p, uint32_t off, uint32_t v) { std::memcpy(p + off, &v, 4); }

int __fastcall RefOpen(uint8_t* self, void*, int priority) {
    const int i = RefIndex(self);
    g_refLog.push_back("open " + std::to_string(i) + " " + std::to_string(priority));
    if (g_refFail[i]) return 1;
    Set(self, 0x34, 1);
    Set(self, 0x10, uint32_t(priority));
    return 0;
}
void __fastcall RefClose(uint8_t* self, void*) {
    g_refLog.push_back("close " + std::to_string(RefIndex(self)));
    Set(self, 0x34, 0);
}
const void* g_managerVtable[3] = {reinterpret_cast<const void*>(&RefOpen), reinterpret_cast<const void*>(&RefClose),
                                  nullptr};
int g_inputOpenResult = 0;
int __fastcall RefInputOpen(void*, void*, int arg) {
    g_refLog.push_back("input open " + std::to_string(arg));
    return g_inputOpenResult;
}
void __fastcall RefInputClose(void*, void*) { g_refLog.push_back("input close"); }
const void* g_inputVtable[2] = {reinterpret_cast<const void*>(&RefInputOpen),
                                reinterpret_cast<const void*>(&RefInputClose)};
void __fastcall RefSoundClose(void*, void*) { g_refLog.push_back("sound close"); }
const void* g_soundVtable[2] = {nullptr, reinterpret_cast<const void*>(&RefSoundClose)};
alignas(4) uint8_t g_input[0x10], g_sound[0x100];
alignas(4) uint8_t g_text[0x40];
const char* g_lines[200];

void __fastcall RefMainLoop(void*, void*) { g_refLog.push_back("main loop"); }
void __fastcall RefShutDown(const char* text) {
    g_refLog.push_back("shutdown " + std::to_string(int(reinterpret_cast<uintptr_t>(text)) - 0x7000));
}
void __cdecl RefEarlyShutDown() { g_refLog.push_back("early shutdown"); }
void __fastcall RefSleepAll(void*, void*, int sleep) { g_refLog.push_back("sleep " + std::to_string(sleep)); }
void __fastcall RefRedrawAdv(void*, void*, int a, int b) {
    g_refLog.push_back("redraw " + std::to_string(a) + " " + std::to_string(b));
}
void __fastcall RefChangeMenu(void*) { g_refLog.push_back("menu"); }
void __fastcall RefForceNewHover(void*, void*) { g_refLog.push_back("hover"); }
void __fastcall RefOverrideBottom(void*, void*, int a, int b) {
    g_refLog.push_back("bottom " + std::to_string(a) + " " + std::to_string(b));
}
void __fastcall RefFade(void*, void*, int a, int b, int c) {
    g_refLog.push_back("fade " + std::to_string(a) + " " + std::to_string(b) + " " + std::to_string(c));
}

class Fake : public BaseManager {
public:
    int index = 0;
    bool fail = false;
    std::vector<std::string>* log = nullptr;
    int Open(int p) override {
        log->push_back("open " + std::to_string(index) + " " + std::to_string(p));
        if (fail) return 1;
        status = 1;
        priority = p;
        return 0;
    }
    void Close() override {
        log->push_back("close " + std::to_string(index));
        status = 0;
    }
};

class Host : public h3::ui::ExecutiveHost {
public:
    std::vector<std::string> log;
    int inputOpenResult = 0;
    bool fadeWaiting = false;
    int InputOpen(int arg) override {
        log.push_back("input open " + std::to_string(arg));
        return inputOpenResult;
    }
    void InputClose() override { log.push_back("input close"); }
    void ShutDown(int line) override { log.push_back("shutdown " + std::to_string(line)); }
    void SoundClose() override { log.push_back("sound close"); }
    void EarlyShutDownSystem() override { log.push_back("early shutdown"); }
    void MainLoop() override { log.push_back("main loop"); }
    void AdvSuspended() override { log.push_back("sleep 1"); }
    void AdvRestored() override {
        log.push_back("sleep 0");
        log.push_back("redraw 1 0");
        log.push_back("menu");
        log.push_back("hover");
        log.push_back("bottom 0 -1");
        if (fadeWaiting) log.push_back("fade 0 4 0");
    }
};

}  // namespace

TEST(Diff_Executive) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    std::vector<std::unique_ptr<uistand::BytePatch>> patches;
    auto trap = [&](uint32_t at, const void* to) {
        patches.push_back(std::make_unique<uistand::BytePatch>(at, uistand::Jump(at, to)));
    };
    trap(kMainLoop, reinterpret_cast<const void*>(&RefMainLoop));
    trap(kShutDown, reinterpret_cast<const void*>(&RefShutDown));
    trap(kEarlyShutDown, reinterpret_cast<const void*>(&RefEarlyShutDown));
    trap(kSleepAll, reinterpret_cast<const void*>(&RefSleepAll));
    trap(kRedrawAdv, reinterpret_cast<const void*>(&RefRedrawAdv));
    trap(kChangeMenu, reinterpret_cast<const void*>(&RefChangeMenu));
    trap(kForceNewHover, reinterpret_cast<const void*>(&RefForceNewHover));
    trap(kOverrideBottom, reinterpret_cast<const void*>(&RefOverrideBottom));
    trap(kFadeScreen, reinterpret_cast<const void*>(&RefFade));
    std::vector<uint8_t> savedGlobals;
    const uint32_t globals[] = {kMouseManager, kAdvManager, kWindowManager, kInputManager, kSoundManager, kGeneralText,
                                kShutDownDone};
    for (uint32_t a : globals) savedGlobals.push_back(0), savedGlobals.resize(savedGlobals.size() + 3);
    for (size_t i = 0; i < std::size(globals); ++i) std::memcpy(&savedGlobals[i * 4], reinterpret_cast<void*>(uintptr_t(globals[i])), 4);

    Set(g_input, 0, uint32_t(uintptr_t(g_inputVtable)));
    Set(g_sound, 0, uint32_t(uintptr_t(g_soundVtable)));
    for (int i = 0; i < 200; ++i) g_lines[i] = reinterpret_cast<const char*>(uintptr_t(0x7000 + i));
    Set(g_text, 0x20, uint32_t(uintptr_t(g_lines)));
    uistand::At<uint32_t>(kInputManager) = uint32_t(uintptr_t(g_input));
    uistand::At<uint32_t>(kSoundManager) = uint32_t(uintptr_t(g_sound));
    uistand::At<uint32_t>(kGeneralText) = uint32_t(uintptr_t(g_text));

    std::mt19937 rng(9031);
    int bad = 0, calls = 0, adds = 0, removes = 0, switches = 0, advSwitches = 0, systems = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    const int runs = test::Cases(400);
    for (int run = 0; run < runs && bad < 10; ++run) {
        alignas(4) uint8_t refExec[0x10];
        std::memset(refExec, 0xcc, sizeof refExec);
        ref::CallThis<void>(kCtor, static_cast<void*>(refExec));
        Executive mine;
        Host host;
        Fake fakes[kManagers];
        for (int i = 0; i < kManagers; ++i) {
            std::memset(g_ref[i], 0, sizeof g_ref[i]);
            Set(g_ref[i], 0, uint32_t(uintptr_t(g_managerVtable)));
            Set(g_ref[i], 0x44, 0x12345678);  // the adventure manager's window (sleepAllWidgets is trapped)
            g_refFail[i] = false;
            fakes[i].index = i;
            fakes[i].log = &host.log;
        }
        // Fake 0 the mouse manager, 1 the window manager, 2 the adventure manager.
        uistand::At<uint32_t>(kMouseManager) = uint32_t(uintptr_t(g_ref[0]));
        uistand::At<uint32_t>(kWindowManager) = uint32_t(uintptr_t(g_ref[1]));
        uistand::At<uint32_t>(kAdvManager) = uint32_t(uintptr_t(g_ref[2]));
        mine.mouse = &fakes[0];
        mine.window = &fakes[1];
        mine.adv = &fakes[2];
        g_refLog.clear();
        auto mineOf = [&](int i) -> BaseManager* { return i < 0 ? nullptr : &fakes[i]; };
        auto refOf = [&](int i) -> void* { return i < 0 ? nullptr : g_ref[i]; };
        auto myIndex = [&](const BaseManager* p) {
            for (int i = 0; i < kManagers; ++i)
                if (p == &fakes[i]) return i;
            return p ? 99 : -1;
        };
        auto compare = [&](const std::string& where) {
            if (host.log != g_refLog) {
                size_t d = 0;
                while (d < host.log.size() && d < g_refLog.size() && host.log[d] == g_refLog[d]) ++d;
                fail(where + ": calls differ at " + std::to_string(d) + ": image '" +
                     (d < g_refLog.size() ? g_refLog[d] : "-") + "', port '" + (d < host.log.size() ? host.log[d] : "-") + "'");
                return false;
            }
            const int rh = RefIndex(reinterpret_cast<void*>(uintptr_t(Get(refExec, 0)))),
                      rt = RefIndex(reinterpret_cast<void*>(uintptr_t(Get(refExec, 4)))),
                      rc = RefIndex(reinterpret_cast<void*>(uintptr_t(Get(refExec, 8))));
            if (rh != myIndex(mine.head) || rt != myIndex(mine.tail) || rc != myIndex(mine.current) ||
                int32_t(Get(refExec, 12)) != mine.dialogReturn) {
                fail(where + ": head/tail/current");
                return false;
            }
            for (int i = 0; i < kManagers; ++i) {
                const BaseManager& m = fakes[i];
                if (RefIndex(reinterpret_cast<void*>(uintptr_t(Get(g_ref[i], 4)))) != myIndex(m.next) ||
                    RefIndex(reinterpret_cast<void*>(uintptr_t(Get(g_ref[i], 8)))) != myIndex(m.prev) ||
                    int32_t(Get(g_ref[i], 0x10)) != m.priority || int32_t(Get(g_ref[i], 0x34)) != m.status) {
                    fail(where + ": manager " + std::to_string(i));
                    return false;
                }
            }
            return true;
        };
        if (!compare("run " + std::to_string(run) + " constructed")) break;
        const bool system = run % 5 == 0;
        if (system) {
            ++systems;
            g_inputOpenResult = host.inputOpenResult = rng() % 4 == 0;
            g_refFail[0] = fakes[0].fail = rng() % 5 == 0;
            g_refFail[1] = fakes[1].fail = rng() % 5 == 0;
            const int theirs = ref::CallThis<int>(kInitSystem, static_cast<void*>(refExec));
            const int ours = mine.InitSystem(host);
            if (theirs != ours) fail("initSystem's result");
            g_refFail[0] = fakes[0].fail = g_refFail[1] = fakes[1].fail = false;
            if (!compare("run " + std::to_string(run) + " initSystem")) continue;
        }
        auto linked = [&](int f) { return fakes[f].prev || fakes[f].next || mine.head == &fakes[f]; };
        auto pick = [&](bool wantLinked, int except) {
            std::vector<int> v;
            for (int f = 0; f < kManagers; ++f)
                if (linked(f) == wantLinked && f != except) v.push_back(f);
            return v.empty() ? -2 : v[rng() % v.size()];
        };
        // Some managers start with a status (an open manager is not opened again by addManager).
        for (int f = 3; f < kManagers; ++f)
            if (rng() % 4 == 0) {
                fakes[f].status = 1;
                Set(g_ref[f], 0x34, 1);
            }
        const int steps = 5 + int(rng() % 30);
        for (int k = 0; k < steps && bad < 10; ++k) {
            const int op = int(rng() % 10);
            for (int f = 0; f < kManagers; ++f) g_refFail[f] = fakes[f].fail = rng() % 10 == 0;
            std::string what;
            if (op < 5) {
                // An unlinked manager or none (adding a linked one would make a cycle).
                const int i = rng() % 12 == 0 ? -1 : pick(false, -1);
                if (i == -2) continue;
                static const int kPriorities[] = {-1, -1, 0, 1, 2, 3, 5, 9};
                const int p = kPriorities[rng() % 8];
                what = "add " + std::to_string(i) + " " + std::to_string(p);
                const int theirs = ref::CallThis<int>(kAddManager, static_cast<void*>(refExec), refOf(i), p);
                const int ours = mine.AddManager(mineOf(i), p);
                if (theirs != ours) fail(what + ": result " + std::to_string(theirs) + " vs " + std::to_string(ours));
                ++adds;
            } else if (op < 8) {
                // A linked manager; an unlinked one or none only while the head is the tail (else both sides read the
                // next manager through NULL).
                int r = pick(true, -1);
                if (r == -2 || (mine.head == mine.tail && rng() % 3 == 0)) r = rng() % 2 ? -1 : pick(false, -1);
                if (r == -2) continue;
                what = "remove " + std::to_string(r);
                ref::CallThis<void>(kRemoveManager, static_cast<void*>(refExec), refOf(r));
                mine.RemoveManager(mineOf(r));
                ++removes;
            } else {
                // The current manager: the adventure manager, or a linked one (it is removed and added back).
                const int cur = rng() % 2 ? 2 : pick(true, 2);
                if (cur == -2) continue;
                const int target = pick(false, cur);
                if (target == -2) continue;
                // shutDown does not return in the game: a target that fails to open would go on to be removed while
                // unlinked (both sides then corrupt the list), so the target opens.
                g_refFail[target] = fakes[target].fail = false;
                Set(refExec, 8, uint32_t(uintptr_t(g_ref[cur])));
                mine.current = &fakes[cur];
                const bool fade = rng() % 2;
                g_ref[1][0x48] = uint8_t(fade);
                host.fadeWaiting = fade;
                what = "call " + std::to_string(target) + " from " + std::to_string(cur);
                ref::CallThis<void>(kCallManager, static_cast<void*>(refExec), refOf(target));
                mine.CallManager(host, mineOf(target));
                ++switches;
                if (cur == 2) ++advSwitches;
            }
            ++calls;
            // Bounded lists only (removing a manager that is not linked can make a cycle on both sides alike).
            int length = 0;
            for (const BaseManager* m = mine.head; m && length < 64; m = m->next) ++length;
            if (!compare("run " + std::to_string(run) + " step " + std::to_string(k) + " " + what)) break;
            if (length >= 64) break;
        }
        if (system && bad == 0) {
            for (int f = 0; f < kManagers; ++f) g_refFail[f] = fakes[f].fail = false;
            int length = 0;
            for (const BaseManager* m = mine.head; m && length < 64; m = m->next) ++length;
            if (length < 64) {
                ref::CallThis<void>(kShutDownSystem, static_cast<void*>(refExec));
                mine.ShutDownSystem(host);
                compare("run " + std::to_string(run) + " shutDownSystem");
            }
        }
    }
    patches.clear();
    for (size_t i = 0; i < std::size(globals); ++i) std::memcpy(reinterpret_cast<void*>(uintptr_t(globals[i])), &savedGlobals[i * 4], 4);
    std::printf("  %d runs (%d with initSystem / shutDownSystem), %d calls: %d adds, %d removes, %d callManager (%d from "
                "the adventure manager)\n",
                runs, systems, calls, adds, removes, switches, advSwitches);
    CHECK_EQ(bad, 0);
}
