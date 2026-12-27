// Diff test of the loading screen's progress bar (h3/ui/menu/progress_bar.h, GOG only): showProgressBar 0x4ed350,
// incProgressBar 0x4ed2a0, drawProgressCount 0x4ed230 and unloadProgressBar 0x4ed450 run on the image (its resource
// manager loads loadbar.pcx and loadprog.def) and on the port over the same random screens; after every call the
// screens, the screen updates and the count must agree. The sequences cross the twenty-segment limit, draw and
// increase without the sprite (before the first show and after an unload) and show the bar again over a loaded one.
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/superrus_rows.h"
#include "difftest/ui_stand.h"
#include "h3/ui/menu/lobby.h"
#include "h3/ui/menu/progress_bar.h"
#include "test.h"

namespace {

constexpr uistand::GogAddr kDrawProgressCount = 0x4ed230, kIncProgressBar = 0x4ed2a0, kShowProgressBar = 0x4ed350,
                   kUnloadProgressBar = 0x4ed450;
constexpr uistand::GogAddr kLoadBar = 0x69956c, kProgDots = 0x699570, kProgressCount = 0x699574;

// The screens and the screen updates of the two sides ("" alike).
std::string ScreensDiffer(const uistand::Stand& st) {
    const uistand::Differing d = uistand::DifferentPixels(st.refScreen, st.myScreen);
    if (d.count)
        return "screen: " + std::to_string(d.count) + " pixels in (" + std::to_string(d.l) + "," + std::to_string(d.t) + ")-(" +
               std::to_string(d.r) + "," + std::to_string(d.b) + ")";
    if (st.refBlits == st.host.blits) return "";
    std::string s = "screen updates " + std::to_string(st.refBlits.size()) + " vs " + std::to_string(st.host.blits.size()) + ", the last";
    for (const auto* list : {&st.refBlits, &st.host.blits})
        if (!list->empty()) {
            const uistand::Blit& b = list->back();
            s += " (" + std::to_string(b.l) + "," + std::to_string(b.t) + ")-(" + std::to_string(b.r) + "," + std::to_string(b.b) + ")";
        }
    return s;
}

}  // namespace

TEST(Diff_LoadingProgressBar) {
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    const uint32_t saved[3] = {uistand::At<uint32_t>(kLoadBar), uistand::At<uint32_t>(kProgDots),
                               uistand::At<uint32_t>(kProgressCount)};
    uistand::At<uint32_t>(kLoadBar) = uistand::At<uint32_t>(kProgDots) = uistand::At<uint32_t>(kProgressCount) = 0;
    std::mt19937 rng(4552);
    int bad = 0, calls = 0, maxCount = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    const int runs = test::Cases(40);
    for (int run = 0; run < runs && bad < 10; ++run) {
        st.Reset(rng());
        h3::ui::LoadingProgressBar bar;
        const int steps = 10 + int(rng() % 40);
        for (int k = 0; k < steps && bad < 10; ++k) {
            const int op = k == 0 && run % 4 != 0 ? 0 : int(rng() % 10);
            std::string what;
            if (op == 0 || op == 9) {
                what = "show";
                ref::CallFast<void>(kShowProgressBar);
                h3::ui::ShowProgressBar(st.ui, bar);
            } else if (op == 1) {
                what = "draw";
                ref::CallFast<void>(kDrawProgressCount);
                h3::ui::DrawProgressCount(st.ui, bar);
            } else if (op == 2 && rng() % 3 == 0) {
                what = "unload";
                ref::CallFast<void>(kUnloadProgressBar);
                h3::ui::UnloadProgressBar(st.ui, bar);
            } else {
                const bool update = rng() % 2;
                what = std::string("inc ") + (update ? "1" : "0");
                ref::CallFast<void>(kIncProgressBar, int(update));
                h3::ui::IncProgressBar(st.ui, bar, update);
            }
            ++calls;
            const std::string where = "run " + std::to_string(run) + " step " + std::to_string(k) + " " + what + ": ";
            if (uistand::At<int32_t>(kProgressCount) != bar.count)
                fail(where + "count " + std::to_string(uistand::At<int32_t>(kProgressCount)) + " vs " +
                     std::to_string(bar.count));
            if ((uistand::At<uint32_t>(kProgDots) != 0) != (bar.dots != nullptr) ||
                (uistand::At<uint32_t>(kLoadBar) != 0) != (bar.loadBar != nullptr))
                fail(where + "the loaded resources");
            if (const std::string d = ScreensDiffer(st); !d.empty()) fail(where + d);
            maxCount = std::max(maxCount, bar.count);
        }
        ref::CallFast<void>(kUnloadProgressBar);
        h3::ui::UnloadProgressBar(st.ui, bar);
    }
    uistand::At<uint32_t>(kLoadBar) = saved[0];
    uistand::At<uint32_t>(kProgDots) = saved[1];
    uistand::At<uint32_t>(kProgressCount) = saved[2];
    std::printf("  %d runs, %d calls, the largest count %d\n", runs, calls, maxCount);
    CHECK_EQ(bad, 0);
    CHECK_EQ(maxCount, 20);
}

// The same with the numbers of the Russian MegaPack's SUPER_RUS.DLL in the image: the loading bar.
TEST(Diff_MegaPackProgressBar) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    superrus::SuperRusScope pack;
    CHECK(pack.Ok());
    test_fn_Diff_LoadingProgressBar();
}

// The random map's progress window (UI round 10): TRandomMapProgress's constructor GOG 0x576f00, setTotal 0x577300
// (the generator's slot 1), advance 0x577320 (slot 2), updateProgressBar 0x577180 and the destructor 0x5770c0 run on
// the image, h3::ui::menu::RandomMapProgress on the port, over the same random screens. The lobby's generation thread
// is not run by the stands (the RMG test gives the image's generator its own progress object), so the window is driven
// directly: totals of 0, negative and large ones, advances past the total and negative ones (a negative position: the
// remainder's sign arm), the bar's partial row. A total below the count done, or a count whose product with 256
// leaves 32 bits, makes a position past 256: the original then draws frames loadprog.def lacks and faults (the
// generator only raises the total, and its counts stay far below), so the cases keep 0 <= position <= 256 or below 0.
// After every call the screens and the screen updates must agree.
TEST(Diff_Uitest10_RandomMapProgress) {
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    constexpr uistand::GogAddr kCtor = 0x576f00, kDtor = 0x5770c0, kSetTotal = 0x577300, kAdvance = 0x577320;
    constexpr uistand::GogAddr kGeneralText = 0x6a5d5c, kMediumFont = 0x698a0c;
    constexpr int kCreatingMap = 761;  // genrltxt line: "Creating map..." (the window's caption)
    static const char kCaption[] = "Creating random map";
    std::vector<uint32_t> lines(800, uint32_t(uintptr_t(kCaption)));
    std::vector<uint32_t> textRes(16, 0);
    textRes[0x20 / 4] = uint32_t(uintptr_t(lines.data()));
    st.SetGlobal(kGeneralText, uint32_t(uintptr_t(textRes.data())));
    // g_mediumFont: one reference of the image's cache, taken once per process and matched by one of ours (the widget
    // tests compare both caches' reference counts).
    static void* const refMedium = uistand::Stand::RefGetFont("medfont.fnt");
    static h3::res::Font* const myMedium = st.ui.GetFont("medfont.fnt");
    (void)myMedium;
    st.SetGlobal(kMediumFont, uint32_t(uintptr_t(refMedium)));
    (void)kCreatingMap;
    std::mt19937 rng(9105);
    int bad = 0, calls = 0, partial = 0, negative = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    auto compare = [&](const std::string& where) {
        if (const std::string d = ScreensDiffer(st); !d.empty()) fail(where + d);
    };
    auto value = [&](int big) {
        switch (rng() % 6) {
        case 0: return 0;
        case 1: return -int(rng() % 40);
        case 2: return int(rng() % 20);
        case 3: return int(rng() % 300);
        case 4: return int(rng() % uint32_t(big));
        default: return int(rng() % 17) + 1;
        }
    };
    const int runs = test::Cases(60);
    for (int run = 0; run < runs && bad < 10; ++run) {
        st.Reset(rng());
        const int total0 = run % 5 == 0 ? value(100000) : 1;  // the lobby builds it with 1
        alignas(8) uint8_t ref[0x60] = {};
        ref::CallThis<void*>(kCtor, static_cast<void*>(ref), total0);
        auto mine = std::make_unique<h3::ui::menu::RandomMapProgress>(st.ui, kCaption, total0);
        compare("run " + std::to_string(run) + " constructor: ");
        const int steps = 5 + int(rng() % 40);
        for (int k = 0; k < steps && bad < 10; ++k) {
            std::string what;
            if (rng() % 4 == 0) {
                // Never below the count already done (the generator only raises it): a position past 256 draws
                // frames the bar's DEF does not have (the original reads past them and faults).
                int total = rng() % 8 == 0 ? int(rng() % 0x7f0000) : value(20000);
                if (total > 0 && total < mine->done) total = mine->done + int(rng() % 50);
                what = "setTotal " + std::to_string(total);
                ref::CallThis<void>(kSetTotal, static_cast<void*>(ref), total);
                mine->SetTotal(total);
            } else {
                // done * 256 stays inside 32 bits (|done| < 0x800000): a wrapped product reads past the DEF too.
                int amount = rng() % 10 == 0 ? int(rng() % 0x7f0000) : value(5000);
                if (int64_t(mine->done) + amount >= 0x7f0000) amount = 0;
                what = "advance " + std::to_string(amount);
                ref::CallThis<void>(kAdvance, static_cast<void*>(ref), amount);
                mine->Advance(amount);
            }
            ++calls;
            const std::string where = "run " + std::to_string(run) + " step " + std::to_string(k) + " " + what + ": ";
            int32_t refSteps, refDone, refDrawn;
            std::memcpy(&refSteps, ref + 4, 4);
            std::memcpy(&refDone, ref + 8, 4);
            std::memcpy(&refDrawn, ref + 0x24, 4);
            if (refSteps != mine->steps || refDone != mine->done || refDrawn != mine->drawnPosition)
                fail(where + "state " + std::to_string(refSteps) + "/" + std::to_string(refDone) + "/" +
                     std::to_string(refDrawn) + " vs " + std::to_string(mine->steps) + "/" + std::to_string(mine->done) +
                     "/" + std::to_string(mine->drawnPosition));
            compare(where);
            partial += mine->drawnPosition % 16 > 0;
            negative += mine->drawnPosition < 0;
        }
        ref::CallThis<void>(kDtor, static_cast<void*>(ref));
        mine.reset();
        compare("run " + std::to_string(run) + " destructor: ");
    }
    std::printf("  %d runs, %d calls, %d with a partial row, %d with a negative position\n", runs, calls, partial,
                negative);
    CHECK_EQ(bad, 0);
}
