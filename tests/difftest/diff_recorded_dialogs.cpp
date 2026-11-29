// The game's screen over the recorded dialogs (app::App::ShowRecordedDialog, h3/adv/recorded_dialog.h): every
// record the visits and the turn make reaches the window the original shows there, and none becomes a box without a
// way to close it. A campaign's message event (CRAG.H3C, the first scenario) once recorded its message as the rewards
// window (extendedDialog, type -102) and the screen showed it as a normalDialog of that type: the text, three wood
// icons and no button (a soft lock). Needs no game data: the App runs headless without fonts, so the boxes are only
// asked for (its onNormalDialog / onExtendedDialog hooks), never built.
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "app/app.h"
#include "h3/adv/recorded_dialog.h"
#include "test.h"

namespace {

struct Shown {
    std::vector<h3::ui::screens::NormalDialogArgs> normal;
    std::vector<std::pair<std::string, std::vector<std::pair<int32_t, int32_t>>>> extended;
    std::vector<int32_t> towns;
};

struct Stand {
    app::App app{[] {
        app::Options o;
        o.headless = true;
        return o;
    }()};
    Shown shown;
    Stand() {
        app.wm = std::make_unique<h3::ui::WindowManager>(app.ui);
        app.ui.wm = app.wm.get();
        app.onNormalDialog = [this](const h3::ui::screens::NormalDialogArgs& a) { shown.normal.push_back(a); };
        app.onExtendedDialog = [this](const std::string& t, const std::vector<std::pair<int32_t, int32_t>>& r) {
            shown.extended.emplace_back(t, r);
        };
    }
    int32_t Show(const std::string& text, std::array<int32_t, 11> args) {
        shown = {};
        h3::game::EndGameDialog e;
        e.text = text;
        e.args = args;
        return app.ShowRecordedDialog(e, [this](int32_t town) {
            shown.towns.push_back(town);
            return 0;
        });
    }
};

}  // namespace

TEST(Diff_RecordedDialogs) {
    Stand s;
    // The message event without rewards (giveBlackBoxReward: extendedDialog(msg, {}, -1, -1, 0)): the rewards window
    // with the text and an OK, no icons; not a normalDialog.
    const std::string msg = "Young barbarian on horseback";
    CHECK_EQ(s.Show(msg + '\x01', {-102, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0}), int32_t(h3::ui::kReturnOk));
    CHECK(s.shown.normal.empty());
    CHECK_EQ(s.shown.extended.size(), size_t(1));
    if (!s.shown.extended.empty()) {
        CHECK(s.shown.extended[0].first == msg);
        CHECK(s.shown.extended[0].second.empty());
    }
    // With rewards: each "resource:qualifier;" an icon.
    s.Show("Box\x01" "6:1000;17:500;", {-102, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0});
    CHECK(s.shown.normal.empty());
    CHECK_EQ(s.shown.extended.size(), size_t(1));
    if (!s.shown.extended.empty()) {
        const std::vector<std::pair<int32_t, int32_t>> want = {{6, 1000}, {17, 500}};
        CHECK(s.shown.extended[0].first == "Box");
        CHECK(s.shown.extended[0].second == want);
    }
    // The bottom view's message is no window; the town screen is the town's.
    s.Show("text", {-100, 6, 100, 0, 0, 0, 0, 0, 0, 0, 0});
    CHECK(s.shown.normal.empty() && s.shown.extended.empty());
    s.Show("", {-103, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    CHECK(s.shown.normal.empty() && s.shown.towns == std::vector<int32_t>{4});
    // A normalDialog record goes through in normalDialog's order.
    s.Show("question", {2, -1, -1, 8, 5, -1, 0, -1, 0, -1, 0});
    CHECK_EQ(s.shown.normal.size(), size_t(1));
    if (!s.shown.normal.empty()) CHECK(s.shown.normal[0].type == 2 && s.shown.normal[0].res1 == 8);
    // Every "type" a record may carry: whatever reaches normalDialog has a button (or is the popup).
    for (int32_t type = -130; type <= 20; ++type) {
        if (type == -101) continue;  // the shipyard's window (needs the screen's fonts and world)
        s.Show("x\x01", {type, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0});
        for (const auto& a : s.shown.normal) {
            if (!h3::ui::NormalDialogClosable(a.type)) std::fprintf(stderr, "record type %d: a box without a button\n", type);
            CHECK(h3::ui::NormalDialogClosable(a.type));
        }
    }
    // A rewards record whose text is not one: no box at all.
    s.Show("no mark", {-102, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0});
    CHECK(s.shown.normal.empty() && s.shown.extended.empty());
}
