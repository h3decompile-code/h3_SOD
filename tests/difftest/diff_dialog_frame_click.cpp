// Diff test of type_normal_dialog_frame::handleClick GOG 0x4f0b20 (ui::NormalDialogFrame::HandleClick and
// screens::ResourceHelpDialog, GOG only) on the screens' stand: the image's handler runs on a frame stand-in (+0x38
// the resource, +0x3c the qualifier) with normalDialog recorded, ours builds the popup; the result and the dialog's
// text and arguments must agree. Every resource -3..40 (past the jump table on both ends) with the down and right
// flags in all four combinations; qualifiers: every artifact with the low and high words (scrolls with every spell),
// every spell, the secondary skills' qualifiers 3..86 and the values around the tables' ends (refused where the
// original reads past them), and random ones for the arms that ignore the qualifier.
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/screen_stand.h"
#include "h3/ui/screens/screen.h"
#include "test.h"

namespace {
constexpr uint32_t kHandleClick = 0x4f0b20;
}

TEST(Diff_DialogFrameClick) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    std::mt19937 r(0x4f0b2);
    int bad = 0, cases = 0, popups = 0, refused = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    const int artifacts = int(s.world.heroTables->artifacts->size()), spells = int(s.port.db.spells.size()),
              skills = int(s.port.db.secondarySkills.size());
    auto run = [&](int resource, int qualifier, bool down, bool right) {
        s.Reset(r());
        alignas(4) uint8_t frame[0x80] = {};
        std::memcpy(frame + 0x38, &resource, 4);
        std::memcpy(frame + 0x3c, &qualifier, 4);
        h3::ui::screens::NormalDialogArgs mine;
        const int ours = down && right ? h3::ui::screens::ResourceHelpDialog(s.world, resource, qualifier, mine) : 0;
        ++cases;
        if (ours < 0) {
            ++refused;
            return;
        }
        const bool theirs = ref::CallThis<uint8_t>(kHandleClick, static_cast<void*>(frame), int(down), int(right)) != 0;
        const std::string where = "resource " + std::to_string(resource) + " qualifier " + std::to_string(qualifier) +
                                  (down ? " down" : " up") + (right ? " right" : " left");
        if (theirs != (down && right)) fail(where + ": the result");
        if (s.refDialogs.size() != size_t(ours)) {
            fail(where + ": image dialogs " + std::to_string(s.refDialogs.size()) + ", port " + std::to_string(ours));
            return;
        }
        if (ours == 1) {
            ++popups;
            if (!(s.refDialogs[0] == mine))
                fail(where + ": the dialog: image '" + s.refDialogs[0].text + "' type " +
                     std::to_string(s.refDialogs[0].type) + " res1 " + std::to_string(s.refDialogs[0].res1) + "/" +
                     std::to_string(s.refDialogs[0].extra1) + ", port '" + mine.text + "' type " +
                     std::to_string(mine.type) + " res1 " + std::to_string(mine.res1) + "/" + std::to_string(mine.extra1));
        }
    };
    for (int resource = -3; resource <= 40 && bad < 10; ++resource)
        for (const bool down : {false, true})
            for (const bool right : {false, true}) run(resource, int(r() % 1000) - 100, down, right);
    for (int a = -1; a <= artifacts + 1 && bad < 10; ++a) {
        run(8, a, true, true);
        run(8, a | int(r() % 70) << 16, true, true);
    }
    for (int sp = -1; sp <= spells + 1 && bad < 10; ++sp) {
        run(8, 1 | sp << 16, true, true);  // a scroll of the spell
        run(9, sp, true, true);
    }
    run(8, 0x7fff0000 | 1, true, true);
    // uitest14: the spell scroll and another artifact with an empty description (a modded artraits.txt), on both
    // sides: getDescription returns a string never allocated (handleClick's c_str "" arms, GOG 0x4f0d61 for the
    // scroll, 0x4f0dec for the other artifact).
    {
        auto& arts = const_cast<std::vector<h3::game::ArtifactInfo>&>(*s.world.heroTables->artifacts);
        uint8_t* table = *reinterpret_cast<uint8_t**>(uintptr_t(ref::GogOf(0x660b68)));
        for (const int a : {1, 7, 100}) {
            if (size_t(a) >= arts.size() || !table) break;
            const char** refDesc = reinterpret_cast<const char**>(table + 0x20 * a + 0x10);
            const char* savedRef = *refDesc;
            const std::string saved = arts[size_t(a)].description;
            *refDesc = "";
            arts[size_t(a)].description.clear();
            if (a == 1)
                for (int sp = 0; sp < spells; sp += 9) run(8, 1 | sp << 16, true, true);
            else
                run(8, a, true, true);
            *refDesc = savedRef;
            arts[size_t(a)].description = saved;
        }
    }
    for (int q = -4; q <= 3 * (skills + 1) + 3 && bad < 10; ++q) run(20, q, true, true);
    std::printf("  %d cases, %d popups, %d refused\n", cases, popups, refused);
    CHECK_EQ(bad, 0);
}
