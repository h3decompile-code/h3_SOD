// BT-Q8-5: places where the original faults and ours used to skip quietly now count the fault. iconWidget::setIconFrame
// GOG 0x4eaff0 takes f % the sequence's frame count: a sequence the DEF lacks has 0 frames and the original divides by
// zero (`xor ecx,ecx; idiv ecx` in iconWidget's frame set 0x4ea810, 0x4ea9d9); ours keeps the frame and counts the
// fault in Ui::faultedDraws (the screen stands report it as not reproduced), as the NULL sprite's arm does.
#include "h3/res/def.h"
#include "h3/res/loader.h"
#include "h3/res/lodset.h"
#include "h3/res/resources.h"
#include "h3/ui/menu/lobby_popups.h"
#include "h3/ui/widgets.h"
#include "h3/ui/window.h"
#include "test.h"

using h3::ui::IconWidget;

TEST(IconWidget_EmptySequenceFaults) {
    h3::ui::Ui ui;
    h3::res::Def def("empty.def", 0x47, 8, 8);  // every sequence without frames
    IconWidget w(ui, 0, 0, 8, 8, 1, nullptr, 2, 0, false, 0, IconWidget::kPlain);
    w.sprite = &def;
    w.SetIconFrame(5);
    CHECK_EQ(ui.faultedDraws, 1);
    CHECK_EQ(w.frame, 2);  // kept
    w.SetIconSequence(3);
    w.SetIconFrame(1);
    CHECK_EQ(ui.faultedDraws, 2);
    w.sprite = nullptr;  // the DEF is the test's, not the cache's
    w.SetIconFrame(1);   // the NULL sprite: faulted too
    CHECK_EQ(ui.faultedDraws, 3);
}

// GF-F05: the lobby popups' createWin (CBonusDlg GOG 0x5754f0, CHeroDlg 0x575a90, CTownDlg) take the icon's frame %
// sprite->GetNumFrames(0); a modded def with no frames in group 0 makes the original run `idiv 0` (blocks 0x57562c /
// 0x575d57: the 'no group' arm folded to a 0 divisor; 0x57561b / 0x575d46 the group with 0 frames) and the process
// faults. Ours refuses the popup (the accepted stand-in for a crash, 2026-12-05): nothing is shown.
TEST(LobbyPopups_EmptyGroupZeroRefused) {
    h3::res::ResourceCache cache;
    h3::res::LodSet lods;  // no archives: the dialog's frame pictures are missing (NULL), as nothing draws here
    h3::res::ResourceContext res;
    res.cache = &cache;
    res.lods = &lods;
    res.onMissing = [](const char*, int, const char*) {};
    h3::ui::Ui ui;
    ui.res = &res;
    h3::res::Def def("empty.def", 0x47, 8, 8);  // every sequence without frames
    {
        h3::ui::menu::BonusDlg dlg(ui, true);
        CHECK(!dlg.CreateWin("title", &def, 3, "bottom", "description"));
    }
    {
        h3::ui::menu::HeroDlg dlg(ui, true);
        CHECK(!dlg.CreateWin(nullptr, "hero", &def, 3, "specialty", "class", "caption", "specialty caption"));
    }
    {
        h3::ui::menu::TownDlg dlg(ui, true);
        const int32_t creatures[7] = {0, 1, 2, 3, 4, 5, 6};
        const char* const names[7] = {"a", "b", "c", "d", "e", "f", "g"};
        CHECK(!dlg.CreateWin(&def, 3, "town", "caption", "creatures", creatures, names));
    }
}
