// The mods' own windows of the battle as whole pictures (hd_picture.h), which had only their fields compared
// (hd_diff_combat_size.cpp, hd_diff_combat_panels.cpp):
//   HdPicture_CombatLog_*          HD's window of the battle's messages (HD_SOD 0x010211d0): short, long and wrapped logs, the
//                                  text scrolled with the slider, closed by the button, Enter and Esc.
//   HdPicture_QuickSpells_SodSp    SoD_SP's choice of a quick spell (0x100081d0): the hero's spells, the frame and the name
//                                  under the pointer, a spell taken or the window closed.
#include <windows.h>
#undef DialogBox

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/hd_picture.h"
#include "difftest/screen_stand.h"
#include "difftest/ui_stand.h"
#include "h3/ui/combat/combat_window.h"
#include "h3/ui/combat/sodsp_panels.h"
#include "h3/ui/layout.h"
#include "h3/ui/normal_dialog.h"
#include "test.h"

namespace {

uint8_t* Module(const char* name) { return reinterpret_cast<uint8_t*>(GetModuleHandleA(name)); }
uint32_t U(const void* p) { return uint32_t(uintptr_t(p)); }
void Put(uint8_t* at, uint32_t v) { std::memcpy(at, &v, 4); }

struct Case {
    std::mt19937& r;
    int Between(int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }
    // A local human player and the stand's surface cleared.
    void Begin(scrstand::Screens& s) {
        const int local = int(r() % 8);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        s.game.players[size_t(local)].human = 1;
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        s.world.refused = false;
        h3::ui::Message lost;  // the dialog's loop throws the first message away
        lost.id = h3::ui::kMsgMouseMove;
        s.Post(lost);
    }
    // x, y: on the surface; the stand counts from the centred 800x600.
    static void At(scrstand::Screens& s, int id, int x, int y) {
        h3::ui::Message m;
        m.id = id;
        m.mouseX = m.codeX = x - uistand::CanvasX(), m.mouseY = m.codeY = y - uistand::CanvasY();
        s.Post(m);
    }
};

void CombatLog(const char* name, hdpicture::Mods mods) {
    constexpr uint32_t kLogRva = 0x211d0, kCombatManager = 0x699420;
    constexpr uint32_t kManagerWindow = 0x132fc, kMessages = 0x58;
    hdpicture::Stage stage(name, mods);
    if (!stage.Problem().empty()) SKIP(stage.Problem());
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    std::mt19937 r(0x211d0);
    Case c{r};
    int bad = 0, cases = 0, scrolled = 0;
    const int n = test::Cases(120);
    for (int it = 0; it < n && bad < 4; ++it) {
        static const int kCounts[] = {0, 1, 9, 21, 22, 23, 60, 200};
        std::vector<std::string> lines;
        for (int i = kCounts[it % 8]; i > 0; --i) {
            std::string line = "The {Pikemen} do " + std::to_string(r() % 5000) + " damage.";
            while (r() % 4 == 0) line += " {" + std::to_string(r() % 90) + " Halberdiers} perish; the Grand Elves are blind.";
            lines.push_back(line);
        }
        c.Begin(s);
        const int local = s.world.localPlayer;
        int x0, y0, w, h;
        {
            h3::ui::CombatLogWindow probe(s.st.ui, lines, local);
            const h3::ui::ScreenLayout& l = h3::ui::Layout();
            x0 = probe.x + l.centerX, y0 = probe.y + l.centerY, w = probe.width, h = probe.height;
        }
        // The text's slider at the right (its arrows, the bar, the thumb), the button, the text, the window's edge, outside.
        for (int k = c.Between(0, 8); k > 0; --k) {
            int x = x0 + c.Between(0, w - 1), y = y0 + c.Between(0, h - 1);
            const int where = int(r() % 8);
            if (where < 5) x = x0 + 0x20 + 0x218 - c.Between(1, 15), y = y0 + 0x30 + c.Between(0, 0x15f), ++scrolled;
            if (where == 5) x = c.Between(0, uistand::g_surface.w - 1), y = c.Between(0, uistand::g_surface.h - 1);
            Case::At(s, h3::ui::kMsgMouseMove, x, y);
            Case::At(s, h3::ui::kMsgLeftDown, x, y);
            if (r() % 3 == 0)  // the thumb dragged
                for (int d = c.Between(1, 4); d > 0; --d) Case::At(s, h3::ui::kMsgMouseMove, x, y = y0 + 0x30 + c.Between(-20, 0x175));
            Case::At(s, h3::ui::kMsgLeftUp, x, y);
        }
        if (r() % 2) {
            const int x = x0 + 0x10c + c.Between(0, 0x3f), y = y0 + 0x198 + c.Between(0, 0x1d);
            Case::At(s, h3::ui::kMsgLeftDown, x, y);
            Case::At(s, h3::ui::kMsgMouseMove, x, r() % 2 ? y : y0 + 10);  // left while held
            Case::At(s, h3::ui::kMsgLeftUp, x, y);
        }
        s.escapeWhenDone = true;
        s.escapeKey = r() % 2 ? h3::ui::kKeyEscape : 28;  // Enter
        const uint32_t clock0 = uint32_t(r());

        struct Text {
            uint32_t allocator, text, length, room;
        };
        std::vector<Text> texts;
        std::vector<uint32_t> pointers;
        for (const std::string& line : lines) texts.push_back({0, U(line.c_str()), uint32_t(line.size()), uint32_t(line.size())});
        for (const Text& t : texts) pointers.push_back(U(&t));
        std::vector<uint8_t> manager(0x14000), window(0x100);
        const uint32_t first = pointers.empty() ? 0 : U(pointers.data());
        Put(&window[kMessages], first), Put(&window[kMessages + 4], first + uint32_t(4 * pointers.size()));
        Put(&manager[kManagerWindow], U(window.data()));
        s.st.SetGlobal(kCombatManager, U(manager.data()));
        uistand::g_clock = clock0;
        reinterpret_cast<void(__cdecl*)()>(Module("HD_SOD.dll") + kLogRva)();
        s.st.SetGlobal(kCombatManager, 0);
        uistand::g_clock = clock0;
        {
            h3::ui::CombatLogWindow mine(s.st.ui, lines, local);
            mine.DoModal(false);
        }
        s.escapeKey = h3::ui::kKeyEscape;
        ++cases;
        const std::string d = s.Refused() ? "a text ours does not draw" : s.Compare();
        if (!d.empty() && ++bad) test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ", " + std::to_string(lines.size()) + " lines: " + d);
    }
    std::printf("  %d logs, %d clicks on the slider, %d differ\n", cases, scrolled, bad);
    stage.Print();
    CHECK(stage.Compared() > cases);
    CHECK_EQ(bad, 0);
}

}  // namespace

TEST(HdPicture_CombatLog_Hd) { CombatLog("CombatLog_Hd", hdpicture::Mods::kHd); }
TEST(HdPicture_CombatLog_SodSp) { CombatLog("CombatLog_SodSp", hdpicture::Mods::kHdSodSp); }

TEST(HdPicture_QuickSpells_SodSp) {
    constexpr uint32_t kPickerRva = 0x81d0, kSlotsRva = 0x65900;
    constexpr int kSlots = 10, kNoSpell = -1, kBookSlot = 17, kSlotSize = 0xc;
    hdpicture::Stage stage("QuickSpells_SodSp", hdpicture::Mods::kHdSodSp);
    if (!stage.Problem().empty()) SKIP(stage.Problem());
    uint8_t* const dll = Module("SoD_SP.dll");
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    std::mt19937 r(0x81d0);
    Case c{r};
    std::vector<uint8_t> slotsWere(dll + kSlotsRva, dll + kSlotsRva + kSlots * kSlotSize);
    int bad = 0, cases = 0, chosen = 0, popups = 0;
    const int n = test::Cases(160);
    for (int it = 0; it < n && bad < 4; ++it) {
        const int id = int(r() % h3::game::kHeroCount);
        h3::game::HeroState& h = s.game.heroes[size_t(id)];
        h = h3::game::HeroState();
        h.id = id;
        h.bodyArtifacts[kBookSlot].id = 0;
        const int dense = int(1 + r() % 12);
        for (int i = 0; i < h3::game::kHeroSpellCount; ++i)
            h.learnedSpells[i] = uint8_t(r() % uint32_t(dense) == 0), h.availableSpells[i] = uint8_t(r() % 40 == 0);
        const std::vector<int32_t> spells = h3::ui::QuickSpellPicker::SpellsOf(&h, s.port.db.spells);
        if (spells.empty()) continue;
        c.Begin(s);
        struct Place {
            int x, y, w, h;
        };
        std::vector<Place> icons;
        {
            h3::ui::QuickSpellPicker probe(s.st.ui, spells, s.port.db.spells, s.world.localPlayer);
            for (const h3::ui::Widget* w : probe.widgets)
                if (w->id >= h3::ui::QuickSpellPicker::kIcon0) icons.push_back({probe.x + w->x, probe.y + w->y, w->width, w->height});
            icons.push_back({probe.x, probe.y, probe.width, probe.height});
        }
        const auto over = [&](int msg, bool icon) {
            const Place& p = icons[icon ? r() % (icons.size() - 1) : icons.size() - 1];
            Case::At(s, msg, p.x + c.Between(0, p.w - 1), p.y + c.Between(0, p.h - 1));
        };
        for (int k = c.Between(1, 12); k > 0; --k) over(h3::ui::kMsgMouseMove, r() % 5 != 0);
        const int end = int(r() % 4);
        if (end < 2) {  // a click on a spell; else on whatever is there
            const Place& p = icons[end ? icons.size() - 1 : r() % (icons.size() - 1)];
            const int x = p.x + c.Between(0, p.w - 1), y = p.y + c.Between(0, p.h - 1);
            for (int msg : {h3::ui::kMsgMouseMove, h3::ui::kMsgLeftDown, h3::ui::kMsgLeftUp}) Case::At(s, msg, x, y);
        } else if (end == 2) {
            over(h3::ui::kMsgRightDown, true);
            ++popups;
        }
        s.escapeWhenDone = true;
        const uint32_t clock0 = uint32_t(r());
        const int slot = int(r() % kSlots);
        Put(dll + kSlotsRva + slot * kSlotSize, uint32_t(kNoSpell));
        uistand::g_clock = clock0;
        reinterpret_cast<void(__fastcall*)(uint32_t, void*)>(dll + kPickerRva)(uint32_t(slot), s.RefHero(id));
        int32_t theirs;
        std::memcpy(&theirs, dll + kSlotsRva + slot * kSlotSize, 4);
        uistand::g_clock = clock0;
        int32_t ours;
        {
            h3::ui::QuickSpellPicker mine(s.st.ui, spells, s.port.db.spells, s.world.localPlayer);
            mine.quickInfo = [&](int32_t spell, const std::string& text) {
                h3::ui::screens::NormalDialogArgs a;
                a.text = text;
                a.type = h3::ui::kMbPopup, a.res1 = h3::ui::kResSpell, a.extra1 = spell;
                s.host.NormalDialog(a);
            };
            mine.Run([&](int frame, int set) { s.host.SetPointer(frame, set); }, 0, 0);
            ours = mine.chosen;
        }
        ++cases, chosen += ours != kNoSpell;
        // Every window of SoD_SP pauses the video while it is open; a battle plays none.
        s.refCalls.erase(std::remove_if(s.refCalls.begin(), s.refCalls.end(),
                                        [](const std::string& call) { return call == "videoPause" || call == "videoResume"; }),
                         s.refCalls.end());
        std::string d = s.Refused() ? "a text ours does not draw" : s.Compare();
        if (d.empty() && theirs != ours) d = "the spell " + std::to_string(theirs) + " / " + std::to_string(ours);
        if (!d.empty() && ++bad) test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ", " + std::to_string(spells.size()) + " spells: " + d);
    }
    std::copy(slotsWere.begin(), slotsWere.end(), dll + kSlotsRva);
    std::printf("  %d windows, %d spells taken, %d right clicks, %d differ\n", cases, chosen, popups, bad);
    stage.Print();
    CHECK(stage.Compared() > cases && chosen > 0);
    CHECK_EQ(bad, 0);
}
