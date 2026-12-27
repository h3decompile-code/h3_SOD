// Diff test of type_normal_dialog_frame::handleClick GOG 0x4f0b20 (ui::NormalDialogFrame::HandleClick and
// screens::ResourceHelpDialog, GOG only) on the screens' stand: the image's handler runs on a frame stand-in (+0x38
// the resource, +0x3c the qualifier) with normalDialog recorded, ours builds the popup; the result and the dialog's
// text and arguments must agree. Every resource -3..40 (past the jump table on both ends) with the down and right
// flags in all four combinations; qualifiers: every artifact with the low and high words (scrolls with every spell),
// every spell, the secondary skills' qualifiers 3..86 and the values around the tables' ends (refused where the
// original reads past them; a scroll's spell up to 0x110: the static rows past akSpellTraits compared), and random ones
// for the arms that ignore the qualifier.
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/screen_stand.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/screens/screen.h"
#include "h3/ui/window.h"
#include "test.h"
// After the game headers: it brings windows.h (its DialogBox macro breaks h3/ui/dialog.h).
#include "difftest/throw_catch.h"

namespace {
constexpr uistand::GogAddr kHandleClick = 0x4f0b20;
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
    // OOR-12a: a scroll's spell past akSpellTraits (a hacked save's scroll): rows 81..255 the exe's static data that
    // getDescription reads unchecked, compared where they hold a string; past 255 refused (unknown memory).
    for (int sp = spells; sp <= 0x110 && bad < 10; ++sp) run(8, 1 | sp << 16, true, true);
    // uitest14: the spell scroll and another artifact with an empty description (a modded artraits.txt), on both
    // sides: getDescription returns a string never allocated (handleClick's c_str "" arms, GOG 0x4f0d61 for the
    // scroll, 0x4f0dec for the other artifact).
    {
        auto& arts = const_cast<std::vector<h3::game::ArtifactInfo>&>(*s.world.heroTables->artifacts);
        uint8_t* table = *reinterpret_cast<uint8_t**>(uintptr_t(ref::Addr{0x660b68, 0}));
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

// OORU-F-8: border::main GOG 0x44ff60 reached through coloredBorderFrame::main 0x450240 on a normalDialog's resource
// frame (type_normal_dialog_frame, vtable 0x63fe1c, its handleClick slot +0x34 = 0x4f0b20): a right press inside shows
// the popup and returns 1 (block 0x450054: the message is not turned into a widget event); a left press, the releases,
// a press outside, a disabled, selected, inactive or sleeping frame take the other arms. The image's frame is built by
// coloredBorderFrame's constructor 0x450130 with the class's vtable and resource / qualifier set after it, its parent a
// window stand-in (+0x18 x, +0x1c y); ours is a NormalDialogFrame in a Window. Compared: main's return, the message
// after the call (id, codeX, codeY, qualifier), the frame's status and whether a popup was shown.
namespace {
constexpr uistand::GogAddr kFrameCtor = 0x450130, kFrameMain = 0x450240, kNormalDialogFrameVtable = 0x63fe1c;

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

class RecordingFrame : public h3::ui::NormalDialogFrame {
public:
    using NormalDialogFrame::NormalDialogFrame;
    bool HandleClick(bool down, bool right) override {
        const bool shown = NormalDialogFrame::HandleClick(down, right);
        popups += shown;
        return shown;
    }
    int popups = 0;
};
}  // namespace

TEST(Diff_DialogFrameBorderMain) {
    using namespace h3::ui;
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    std::mt19937 r(0x450054);
    int bad = 0, cases = 0, pressArm = 0, refused = 0;
    static const int kResources[] = {6, 7, 8, 9, 20};  // luck, morale, an artifact, a spell, a secondary skill
    static const int16_t kStatus[] = {kStActive | kStDrawn, kStActive | kStDrawn | kStDisabled,
                                      kStActive | kStDrawn | kStSelected, kStActive | kStDrawn | kStSelected | kStDisabled,
                                      kStDrawn};
    static const int kIds[] = {kMsgLeftDown, kMsgRightDown, kMsgLeftUp, kMsgRightUp, kMsgWidget};
    const int n = test::Cases(400);
    for (int c = 0; c < n && bad < 8; ++c) {
        s.Reset(r());
        const int wx = Between(r, 0, 400), wy = Between(r, 0, 300);
        const int fx = Between(r, 10, 200), fy = Between(r, 10, 150), fw = Between(r, 40, 90), fh = Between(r, 40, 90);
        const int id = Between(r, 1, 30);
        const int resource = kResources[r() % 5];
        const int qualifier = resource == 8 ? Between(r, 7, 140) : resource == 9 ? Between(r, 0, 69)
                              : resource == 20 ? Between(r, 3, 86) : Between(r, -3, 3);
        const int16_t status = kStatus[r() % 5];
        const int sleeping = r() % 10 == 0 ? 1 : 0;
        Message m;
        m.id = kIds[r() % 5];
        const bool inside = r() % 4 != 0;
        m.codeX = m.mouseX = wx + (inside ? fx + Between(r, 0, fw - 1) : fx + fw + Between(r, 0, 50));
        m.codeY = m.mouseY = wy + (inside ? fy + Between(r, 0, fh - 1) : fy - 1 - Between(r, 0, fy - 1));
        m.qualifier = int32_t(r() % 2 ? 0 : 0x200);
        m.extra = int32_t(r() % 100);

        // The image's.
        alignas(4) uint8_t window[0x60] = {};
        std::memcpy(window + 0x18, &wx, 4);
        std::memcpy(window + 0x1c, &wy, 4);
        alignas(4) uint8_t frame[0x40] = {};
        ref::CallThis<void*>(kFrameCtor, static_cast<void*>(frame), fx, fy, fw, fh, id, 0, 0x400);
        const uint32_t vtable = kNormalDialogFrameVtable, parent = uint32_t(uintptr_t(window));
        std::memcpy(frame, &vtable, 4);
        std::memcpy(frame + 0x04, &parent, 4);
        std::memcpy(frame + 0x16, &status, 2);
        std::memcpy(frame + 0x2c, &sleeping, 4);
        std::memcpy(frame + 0x38, &resource, 4);
        std::memcpy(frame + 0x3c, &qualifier, 4);
        int32_t refMsg[8] = {m.id, m.codeX, m.codeY, m.qualifier, m.mouseX, m.mouseY, m.extra, 0};
        const int theirs = ref::CallThis<int>(kFrameMain, static_cast<void*>(frame), static_cast<void*>(refMsg));
        int16_t refStatus;
        std::memcpy(&refStatus, frame + 0x16, 2);

        // Ours.
        Window win(*s.world.ui, wx, wy, 400, 300, 0x12);
        RecordingFrame mine(*s.world.ui, fx, fy, fw, fh, id, resource, qualifier);
        mine.parent = &win;
        mine.status = status;
        mine.sleepCount = sleeping;
        Message ours = m;
        const int result = mine.Main(ours);
        // The popup ours would show (as Diff_DialogFrameClick: a resource / qualifier ours refuses is not compared;
        // a luck / morale value past the image's tables shows nothing there).
        screens::NormalDialogArgs popup;
        const int shown = mine.popups ? screens::ResourceHelpDialog(s.world, resource, qualifier, popup) : 0;
        if (shown < 0) {
            ++refused;
            continue;
        }
        ++cases;
        pressArm += result == 1 && m.id == kMsgRightDown;

        std::string d;
        if (theirs != result) d = "the return " + std::to_string(theirs) + " vs " + std::to_string(result);
        else if (refMsg[0] != ours.id || refMsg[1] != ours.codeX || refMsg[2] != ours.codeY || refMsg[3] != ours.qualifier)
            d = "the message after the call";
        else if (refStatus != mine.status)
            d = "the status " + std::to_string(refStatus) + " vs " + std::to_string(mine.status);
        else if (s.refDialogs.size() != size_t(shown))
            d = "popups " + std::to_string(s.refDialogs.size()) + " vs " + std::to_string(shown) + " (resource " +
                std::to_string(resource) + " qualifier " + std::to_string(qualifier) + ")";
        else if (shown == 1 && !(s.refDialogs[0] == popup))
            d = "the popup: image '" + s.refDialogs[0].text + "', ours '" + popup.text + "'";
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " (message " + std::to_string(m.id) + "): " + d);
    }
    std::printf("  OORU-F-8: %d frames, %d right presses consumed by the popup, %d refused\n", cases, pressArm,
                refused);
    CHECK(pressArm > 0);
    CHECK_EQ(bad, 0);
}

// BT2-B4: type_dialog_icon::set GOG 0x4f4eb0's captions on the screens' stand (the image's name tables loaded): every
// artifact, spell, colour, creature and secondary skill qualifier and the values around the tables' ends, the image's
// set against ui::DialogIcon::Set with a source over the port's tables (the App's expressions). In range the caption
// and the measures must agree; past a table ours sets captionUndefined (the box refused) and the image either faults
// (row 150 of the creatures) or reads the globals after the table (never modelled).
namespace {
constexpr uistand::GogAddr kIconCtor = 0x4f6490, kIconDtor = 0x4f64c0, kIconSet = 0x4f4eb0;

class PortTexts : public h3::ui::DialogTextSource {
public:
    explicit PortTexts(const h3::game::GameDatabase& d) : db(d) {}
    std::string Line(h3::game::TextFileId id, int k) { return h3::ui::screens::TextLine(db.texts, id, k); }
    std::string BuildingName(int, int) override { return ""; }
    std::string ArtifactName(int a) override {
        return a >= 0 && size_t(a) < db.artifacts.size() ? db.artifacts[size_t(a)].name : std::string();
    }
    std::string SpellName(int s) override {
        return s >= 0 && size_t(s) < db.spells.size() ? db.spells[size_t(s)].name : std::string();
    }
    std::string ColorName(int p) override { return Line(h3::game::TextFileId::PlayerColors, p); }
    std::string StatName(int s) override { return Line(h3::game::TextFileId::PrimaryStatNames, s); }
    std::string ArmyName(int c, int count) override {
        if (c < 0 || size_t(c) >= db.creatures.size()) return {};
        return count == 1 ? db.creatures[size_t(c)].nameSingular : db.creatures[size_t(c)].namePlural;
    }
    std::string SkillLevel(int l) override { return Line(h3::game::TextFileId::SkillLevelNames, l); }
    std::string SkillName(int s) override {
        return s >= 0 && size_t(s) < db.secondarySkills.size() ? db.secondarySkills[size_t(s)].name : std::string();
    }
    std::string PerDayFormat() override { return Line(h3::game::TextFileId::General, 4); }
    std::string OneLevelBonus() override { return Line(h3::game::TextFileId::General, 443); }
    std::string SpellPointsLabel() override { return Line(h3::game::TextFileId::General, 388); }
    const h3::game::GameDatabase& db;
};

std::string RefIconStr(const uint8_t* s) {  // VC6 std::string: {alloc, ptr, len, res}
    const char* p = *reinterpret_cast<const char* const*>(s + 4);
    return p ? std::string(p, *reinterpret_cast<const uint32_t*>(s + 8)) : std::string();
}
}  // namespace

TEST(Diff_DialogIconCaption) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    h3::res::Font* small = s.st.ui.GetFont("smalfont.fnt");
    CHECK(small != nullptr);
    if (!small) return;
    PortTexts texts(s.port.db);
    // The image's small font (g_smallFont GOG 0x698a08) the captions are measured with (Disarm puts it back). Its
    // reference count (resource +0x18) is put back at the end: this getFont's reference and those of the captions the
    // image faulted in (their destructor is not run) would be seen by the later tests' widgets.
    uint8_t* const refSmall = static_cast<uint8_t*>(uistand::Stand::RefGetFont("smalfont.fnt"));
    CHECK(refSmall != nullptr);
    if (!refSmall) return;
    int32_t* const refSmallCount = reinterpret_cast<int32_t*>(refSmall + 0x18);
    const int32_t refSmallBefore = *refSmallCount - 1;
    s.st.SetGlobal(uistand::GogAddr(0x698a08), uint32_t(uintptr_t(refSmall)));
    int bad = 0, cases = 0, refused = 0, faultsAlike = 0, pastAlike = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    auto run = [&](int resource, int qualifier) {
        s.Reset(uint32_t(resource * 0x10001 + qualifier));
        alignas(4) uint8_t icon[0x80] = {};
        ref::CallThis<void*>(kIconCtor, static_cast<void*>(icon));
        const uint32_t fault = throwcatch::CallGuarded(
            [&] { ref::CallThis<void>(kIconSet, static_cast<void*>(icon), resource, qualifier); });
        h3::ui::DialogIcon mine;
        mine.Set(s.st.ui, resource, qualifier, *small, &texts);
        ++cases;
        const std::string where = "resource " + std::to_string(resource) + " qualifier " + std::to_string(qualifier);
        if (mine.captionUndefined) {
            ++refused;
            ++(fault ? faultsAlike : pastAlike);
        } else if (fault) {
            fail(where + ": the image faulted (" + std::to_string(fault) + " at " + std::to_string(throwcatch::g_faultAt) +
                 "), ours did not refuse");
        } else {
            if (RefIconStr(icon + 0x18) != mine.text)
                fail(where + ": caption '" + RefIconStr(icon + 0x18) + "' vs '" + mine.text + "'");
            if (RefIconStr(icon + 8) != mine.spriteName)
                fail(where + ": picture '" + RefIconStr(icon + 8) + "' vs '" + mine.spriteName + "'");
            const int32_t* f = reinterpret_cast<const int32_t*>(icon + 0x28);
            if (f[0] != mine.frame || f[3] != mine.spriteHeight || f[4] != mine.spriteWidth ||
                f[7] != mine.textHeight || f[8] != mine.textWidth)
                fail(where + ": the frame / measures");
        }
        if (!fault) ref::CallThis<void>(kIconDtor, static_cast<void*>(icon));
    };
    using namespace h3::ui;
    for (int a = -2; a <= h3::game::kArtifactCount + 2; ++a) run(kResArtifact, a);
    run(kResArtifact, 0x10000 + 7);  // the low word only
    for (int q = 0; q < h3::game::kSpellCount; ++q) run(kResArtifact, 1 | q << 16);  // a scroll's spell (HD shows it)
    for (int q = -3; q <= h3::game::kSpellCount + 2; ++q) run(kResSpell, q);
    for (int q = -3; q <= 10; ++q) run(kResColor, q);
    for (int c = 0; c <= 153; ++c) {
        run(kResMonster, c);
        run(kResMonster, c | (1 << 16));
        run(kResMonster, c | (int(c % 7 + 2) << 16));
    }
    run(kResMonster, 0xffff);
    for (int q = -7; q <= 3 * (h3::game::kSecondarySkillCount + 1) + 3; ++q) run(kResSecondarySkill, q);
    s.st.ui.Dispose(small);
    *refSmallCount = refSmallBefore;
    std::printf("  BT2-B4: %d captions, %d refused by ours (%d faulted in the image, %d read past the table)\n", cases,
                refused, faultsAlike, pastAlike);
    CHECK_EQ(bad, 0);
}
