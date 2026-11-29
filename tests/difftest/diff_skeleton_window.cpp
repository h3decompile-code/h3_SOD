// The Necropolis' skeleton transformer window (type_skeleton_window, h3/ui/screens/skeleton_window.h) on the screens'
// stand: the image's window (constructor 0x5654f0) and ours over the same army (random creatures of every town with
// the dragons and the skeletons and bone dragons already there, counts of one and many, empty slots), run as doModal
// runs it (doDialog with heroWindowHandler, a handler-call limit) with random gestures: hovers over the slots and the
// buttons (the help texts), left and right clicks on the slots of both sides (select, join, exchange, the creature's
// window centred, as a quick view or modally), the all-creatures, sacrifice and exit buttons and their right-click
// help. Compared: the screens, the blits, the pointers, the message boxes, the creature windows' calls, the army and the
// transformer's own group afterwards, the dialog return.
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/screen_stand.h"
#include "h3/ui/screens/skeleton_window.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::screens;

namespace {

namespace sk {  // GOG addresses
constexpr uint32_t kCtor = 0x5654f0, kDtor = 0x565f60;
constexpr size_t kOwnGroup = 0x74;  // m_selectedCreatures (armyGroup: types, then counts)
// sacrifice's death samples: ResourceManager::GetSample (fastcall name), soundManager::memorySample (thiscall sample),
// the destructor's soundManager::stopSample (thiscall handle).
constexpr uint32_t kGetSample = 0x55c720, kMemorySample = 0x59a210, kStopSample = 0x599e80;
}  // namespace sk

// A stand-in sample: the destructor releases it through its vtable's slot 1 (resource::dispose), a no-op here.
void __fastcall NoDispose(void*, void*) {}
const void* g_sampleVtable[4] = {reinterpret_cast<const void*>(&NoDispose), reinterpret_cast<const void*>(&NoDispose),
                                 reinterpret_cast<const void*>(&NoDispose), reinterpret_cast<const void*>(&NoDispose)};
alignas(4) uint8_t g_fakeSample[0x100];
int g_samples = 0;
void* __fastcall FakeGetSample(const char*) {
    ++g_samples;
    std::memset(g_fakeSample, 0, sizeof g_fakeSample);
    const uint32_t vt = uint32_t(uintptr_t(g_sampleVtable));
    std::memcpy(g_fakeSample, &vt, 4);
    return g_fakeSample;
}

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

struct Rect {
    int x, y, w, h;
};

// The slots of a side (window coordinates): six in two rows of three, the seventh below.
Rect Slot(int side, int slot) {
    const int x0 = side == 0 ? 45 : 334;
    if (slot == 6) return {x0 + 83, 305, 58, 64};
    return {x0 + 83 * (slot % 3), 109 + 98 * (slot / 3), 58, 64};
}
const Rect kButtons[3] = {{146, 416, 64, 32}, {269, 416, 64, 32}, {392, 416, 64, 32}};
constexpr int kWinX = 100, kWinY = 67;

void At(scrstand::Screens& s, std::mt19937& r, const Rect& t, int kind) {
    Message m;
    m.codeX = m.mouseX = kWinX + t.x + Between(r, 0, t.w - 1);
    m.codeY = m.mouseY = kWinY + t.y + Between(r, 0, t.h - 1);
    m.id = kMsgMouseMove;
    s.Post(m);
    if (kind == 0) return;
    // kind 3 (coverage round 20): a left click with the right button held: the button's deselect carries the right
    // modifier and the handlers return 0 (allCreatures 0x566b20, sacrifice 0x566d78).
    if (kind == 3) m.qualifier = kModRight;
    m.id = kind != 2 ? kMsgLeftDown : kMsgRightDown;
    s.Post(m);
    m.id = kind != 2 ? kMsgLeftUp : kMsgRightUp;
    s.Post(m);
}

}  // namespace

TEST(Diff_SkeletonTransformerWindow) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    s.st.Patch(sk::kGetSample, uistand::Jump(sk::kGetSample, reinterpret_cast<const void*>(&FakeGetSample)));
    s.st.Patch(sk::kMemorySample, {0x31, 0xc0, 0xc2, 0x04, 0x00});
    s.st.Patch(sk::kStopSample, {0xc2, 0x04, 0x00});
    std::mt19937 r(0x566030);
    int bad = 0, cases = 0, refused = 0, dialogs = 0, calls = 0, changed = 0, transformed = 0, hackedCases = 0;
    const int n = test::Cases(400);
    for (int c = 0; c < n && bad < 8; ++c) {
        const int local = int(r() % 8);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        // The army: random creatures, the dragons, skeletons and bone dragons; counts of one and many.
        int32_t types[7], counts[7];
        static const int kNotable[] = {26, 27, 56, 57, 68, 69, 82, 83, 110, 111, 132, 133, 134, 135};
        for (int k = 0; k < 7; ++k) {
            const int pick = int(r() % 4);
            types[k] = pick == 0 ? -1 : pick == 1 ? kNotable[r() % 14] : scrstand::RealCreature(s.port, int(r() % 145));
            counts[k] = types[k] == -1 ? 0 : r() % 3 == 0 ? 1 : 1 + int32_t(r() % 500);
        }
        std::vector<uint8_t> refGroup(0x40, 0);
        std::memcpy(refGroup.data(), types, sizeof types);
        std::memcpy(refGroup.data() + 0x1c, counts, sizeof counts);
        int32_t myTypes[7], myCounts[7];
        std::memcpy(myTypes, types, sizeof types);
        std::memcpy(myCounts, counts, sizeof counts);

        // uitest14 (a stream of its own): one window in four is a hacked army's, with a short script of its own instead
        // of the random one: a war machine (145..148) moved into the transformer (update's g_deathCreature read past its
        // 145 entries: code addresses, getArmyName's "" arm 0x566289), or a stack of type -2 (getArmyName's "" arm
        // 0x566145 on the left; on the right g_deathCreature[-2] is 5). Not clicked again (the creature window would
        // read the traits row of the type) and not sacrificed (a war machine's portrait frame past the DEF).
        static std::mt19937 hacked(0x566289);
        const int hackKind = hacked() % 4 == 0 ? 1 + int(hacked() % 2) : 0;
        if (hackKind) {
            const int k = int(hacked() % 7);
            types[k] = hackKind == 1 ? 145 + int32_t(hacked() % 4) : -2;
            counts[k] = 1 + int32_t(hacked() % 9);
            std::memcpy(refGroup.data(), types, sizeof types);
            std::memcpy(refGroup.data() + 0x1c, counts, sizeof counts);
            std::memcpy(myTypes, types, sizeof types);
            std::memcpy(myCounts, counts, sizeof counts);
            ++hackedCases;
        }
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        if (hackKind) {
            const int k = [&] {
                for (int i = 0; i < 7; ++i)
                    if (types[i] == 145 || types[i] == 146 || types[i] == 147 || types[i] == 148 || types[i] == -2) return i;
                return 0;
            }();
            At(s, r, Slot(0, k), 1);                   // select the stack
            At(s, r, Slot(1, int(hacked() % 7)), 1);   // into an empty slot of the transformer
            At(s, r, Slot(1, int(hacked() % 7)), 0);   // a hover there
            if (hacked() % 2) At(s, r, kButtons[2], 1);    // exit (everything back)
        }
        for (int i = hackKind ? 0 : Between(r, 0, 24); i > 0; --i) {
            const int what = int(r() % 10);
            if (what < 7)
                At(s, r, Slot(int(r() % 2), int(r() % 7)), r() % 5 == 0 ? 2 : int(r() % 2));
            else
                At(s, r, kButtons[r() % 3], r() % 4 == 0 ? 2 : r() % 5 == 0 ? 3 : int(r() % 2));
        }
        if (r() % 2 && !hackKind) At(s, r, kButtons[2], 1);  // exit (everything back)
        for (int k = 0; k < 6; ++k) s.Answer(0x7801);
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        std::vector<uint8_t> window(0x200, 0);
        ref::CallThis<void*>(sk::kCtor, static_cast<void*>(window.data()), static_cast<void*>(refGroup.data()));
        const int refCalls = s.RunRef(window.data(), 300);
        uint8_t refOwn[0x38];
        std::memcpy(refOwn, window.data() + sk::kOwnGroup, sizeof refOwn);
        ref::CallThis<void>(sk::kDtor, static_cast<void*>(window.data()));
        int32_t refReturn;
        std::memcpy(&refReturn, s.st.refWm + 0x38, 4);
        uistand::g_clock = clock0;
        s.world.refused = false;
        int myCalls = 0;
        int32_t myOwn[14];
        {
            SkeletonWindow mine(s.world, h3::town::ArmyRef{myTypes, myCounts});
            myCalls = s.RunMine(mine, 300);
            std::memcpy(myOwn, mine.t.types.data(), 28);
            std::memcpy(myOwn + 7, mine.t.counts.data(), 28);
        }
        ++cases;
        dialogs += int(s.refDialogs.size());
        calls += int(s.refCalls.size());
        changed += std::memcmp(types, myTypes, sizeof types) != 0;
        for (int k = 0; k < 7; ++k) transformed += myOwn[k] == 56 || myOwn[k] == 68;
        std::string d = s.Compare();
        if (d.empty() && refCalls != myCalls) d = "handler calls " + std::to_string(refCalls) + " vs " + std::to_string(myCalls);
        if (d.empty() && (std::memcmp(refGroup.data(), myTypes, 28) != 0 || std::memcmp(refGroup.data() + 0x1c, myCounts, 28) != 0))
            d = "the army";
        if (d.empty() && std::memcmp(refOwn, myOwn, 0x38) != 0) d = "the transformer's group";
        if (d.empty() && refReturn != s.st.wm->dialogReturn)
            d = "the dialog return " + std::to_string(refReturn) + " vs " + std::to_string(s.st.wm->dialogReturn);
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8) {
            std::string army;
            for (int k = 0; k < 7; ++k) army += " " + std::to_string(types[k]);
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + (hackKind ? " (hacked" + army + ")" : "") + ": " + d);
        }
    }
    std::printf("  %d windows (%d not reproduced): %d message boxes, %d creature windows, %d armies changed, %d stacks "
                "transformed or kept\n",
                cases, refused, dialogs, calls, changed, transformed);
    std::printf("  %d hacked armies (war machines or type -2, uitest14)\n", hackedCases);
    CHECK(cases > 0 && calls > 0 && changed > 0);
    CHECK_EQ(bad, 0);
}
