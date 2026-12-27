// Diff test of the split window (h3/ui/screens/split_window): armyGroup::splitArmy run by the image and by us over the
// same heroes' armies (screen_stand.h), with the same mouse and key events; the screens, the update rectangles and the
// hero records are compared.
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/hd_options.h"
#include "difftest/screen_stand.h"
#include "h3/res/exe_image.h"
#include "h3/ui/screens/split_window.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::screens;

namespace {
int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }
constexpr uistand::GogAddr kSplitArmy = 0x449e90;  // thiscall armyGroup::splitArmy(src, armyGroup* dest, dest, bool, bool)
constexpr uint32_t kHeroArmy = 0x91;       // hero +0x91: the armyGroup
constexpr int kWindowX = 0xb1, kWindowY = 0x14;
}  // namespace

// The split window between two slots of one hero's army or of two heroes' armies (restricted or not on each side):
// counts from 1 to 9999 and 0 (an empty destination); hovers over the buttons and the entries, clicks and drags on the
// slider, digits, Backspace and arrows typed into a clicked entry, then OK, Cancel or Escape.
TEST(Diff_SplitWindow) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    // The stand records the image's splitArmy instead of running it: its own bytes back for this test.
    h3::res::ExeImage exe;
    if (!exe.Open(ref::ExePath())) SKIP("no exe");
    uint8_t* entry = &uistand::At<uint8_t>(kSplitArmy);
    uint8_t patched[5];
    std::memcpy(patched, entry, 5);
    std::memcpy(entry, exe.At(kSplitArmy, 5), 5);
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
#ifdef H3_HD_STAND
    if (h3::mod::HdMapRules()) hdopt::InstallHdPlusSplitLink();  // HD+.MapRules (H3_HD_DROP: without it)
#endif
    std::mt19937 lone(0x449b60);  // a stream of its own
    int loneCases = 0;
    std::mt19937 r(4242);
    int bad = 0, cases = 0, refused = 0, accepted = 0, negativeCases = 0, negativeCompared = 0;
    const int n = test::Cases(200);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        const int local = int(r() % 8);
        const int heroA = int(r() % h3::game::kHeroCount);
        const bool two = r() % 2;
        const int heroB = two ? (heroA + 1 + int(r() % 10)) % h3::game::kHeroCount : heroA;
        for (int hero : {heroA, heroB}) {
            h3::game::HeroState& h = g.heroes[size_t(hero)];
            for (int k = 0; k < 7; ++k) {
                h.armyTypes[k] = r() % 3 ? -1 : scrstand::RealCreature(s.port, int(r() % 145));
                static const int32_t kCounts[] = {1, 2, 3, 10, 99, 100, 9999};
                h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : (r() % 2 ? kCounts[r() % 7] : int32_t(1 + r() % 60));
            }
        }
        h3::game::HeroState& a = g.heroes[size_t(heroA)];
        h3::game::HeroState& b = g.heroes[size_t(heroB)];
        const int src = int(r() % 7);
        int dest = int(r() % 7);
        if (!two && dest == src) dest = (src + 1) % 7;
        a.armyTypes[src] = scrstand::RealCreature(s.port, int(r() % 145));
        if (a.armyCounts[src] <= 0) a.armyCounts[src] = int32_t(1 + r() % 30);
        if (r() % 2) {  // the destination empty or of the same creature
            b.armyTypes[dest] = r() % 2 ? -1 : a.armyTypes[src];
            b.armyCounts[dest] = b.armyTypes[dest] == -1 ? 0 : int32_t(1 + r() % 30);
        } else {
            b.armyTypes[dest] = a.armyTypes[src];
        }
        // OORU-F-7, a stream of its own: one case in four from a hacked save with a negative source count (and, on
        // half of them, a negative destination of the same creature): the entries show the negative numbers, and a
        // click in the source entry or a key in the destination's sends WIDGET_SELECT, whose atoi gives a negative
        // value that limit takes to 0 (TSplitWindow::windowHandler GOG 0x44a250, 0x44a29f).
        static std::mt19937 negative(0x44a250);
        bool negativeCase = false;
        if (negative() % 4 == 0) {
            a.armyCounts[src] = -int32_t(1 + negative() % 20);
            if (negative() % 2) {
                b.armyTypes[dest] = a.armyTypes[src];
                b.armyCounts[dest] = -int32_t(1 + negative() % 20);
            }
            negativeCase = true;
            ++negativeCases;
        }
        // HD+'s rule (0x0109d780) and its borders: one or two creatures in the whole source army, the destination
        // empty or in an army of one or two.
        if (!negativeCase && lone() % 5 == 0) {
            ++loneCases;
            for (int k = 0; k < 7; ++k)
                if (k != src) a.armyTypes[k] = -1, a.armyCounts[k] = 0;
            a.armyCounts[src] = int32_t(1 + lone() % 4 / 3);
            if (two) {
                for (int k = 0; k < 7; ++k) b.armyTypes[k] = -1, b.armyCounts[k] = 0;
                if (lone() % 2) b.armyTypes[dest] = a.armyTypes[src], b.armyCounts[dest] = int32_t(1 + lone() % 4 / 3);
                if (lone() % 4 == 0) {
                    const int other = (dest + 1) % 7;
                    b.armyTypes[other] = a.armyTypes[src], b.armyCounts[other] = 1;
                }
            }
        }
        const bool srcRestricted = r() % 2, destRestricted = r() % 2;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));

        struct Area {
            int x, y, w, h;
        };
        static const Area kTargets[] = {{20, 263, 64, 32}, {214, 263, 64, 30}, {20, 218, 101, 37}, {177, 218, 101, 37},
                                        {21, 194, 257, 16}, {0, 0, 0x12a, 0x151}};
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        for (int i = Between(r, 0, 14); i > 0; --i) {
            const Area& t = kTargets[2 + r() % 4];
            Message m;
            m.codeX = m.mouseX = kWindowX + t.x + Between(r, 0, t.w - 1);
            m.codeY = m.mouseY = kWindowY + t.y + Between(r, 0, t.h - 1);
            m.id = kMsgMouseMove;
            s.Post(m);
            const int kind = int(r() % 4);
            if (kind <= 1) {
                m.id = kMsgLeftDown;
                s.Post(m);
                if (r() % 3 == 0) {
                    Message drag = m;
                    drag.id = kMsgMouseMove;
                    drag.codeX = drag.mouseX = m.codeX + Between(r, -60, 60);
                    s.Post(drag);
                }
                m.id = kMsgLeftUp;
                s.Post(m);
            } else if (kind == 2) {
                for (int k = Between(r, 1, 4); k > 0; --k) {
                    Message key;
                    key.id = kMsgKeyDown;
                    static const int kKeys[] = {0x02, 0x03, 0x05, 0x0a, 0x0b, 0x0e, 0x4b, 0x4d, 0x0f};
                    key.codeX = kKeys[r() % 9];
                    s.Post(key);
                    key.id = kMsgKeyUp;
                    s.Post(key);
                }
            }
        }
        const int end = int(r() % 3);  // OK, Cancel, Escape (the feeders' when the script runs out)
        if (end < 2) {
            const Area& t = kTargets[end];
            Message m;
            m.codeX = m.mouseX = kWindowX + t.x + t.w / 2;
            m.codeY = m.mouseY = kWindowY + t.y + t.h / 2;
            m.id = kMsgMouseMove;
            s.Post(m);
            m.id = kMsgLeftDown;
            s.Post(m);
            m.id = kMsgLeftUp;
            s.Post(m);
        }
        s.escapeWhenDone = true;
        uint8_t* refA = s.RefHero(heroA) + kHeroArmy;
        uint8_t* refB = s.RefHero(heroB) + kHeroArmy;
        ref::CallThis<void>(kSplitArmy, static_cast<void*>(refA), src, static_cast<void*>(refB), dest,
                            uint32_t(srcRestricted), uint32_t(destRestricted));
        SplitArmy(s.world, {a.armyTypes, a.armyCounts}, src, {b.armyTypes, b.armyCounts}, dest, srcRestricted,
                  destRestricted);
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (s.world.ui->wm->dialogReturn == SplitWindow::kAccept) ++accepted;
        negativeCompared += negativeCase;
        std::string d = s.Compare();
        if (d.empty()) d = s.CompareHeroes();
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::memcpy(entry, patched, 5);
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    std::printf("  %d splits (%d accepted, %d not reproduced)\n", cases, accepted, refused);
    std::printf("  OORU-F-7: %d with negative counts (%d compared)\n", negativeCases, negativeCompared);
    std::printf("  %d with one or two creatures in the army\n", loneCases);
    CHECK(negativeCompared > 0);
    CHECK_EQ(bad, 0);
    CHECK(accepted > 0);
}
