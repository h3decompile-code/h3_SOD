// HD Mod's hero meeting (HD.UI.Ext.SwapMgr, mod::Options::Hd::heroMeeting; HD_SOD.dll with the DLL at 0x01000000):
// the windows 0x01029b90 (800x600, "trade3.pcx") and 0x01023480 (800x626, "trade626.pcx": on a larger screen), the
// arrows' owner 0x010302a0, the army's marks 0x0101eda0, the last stack 0x01012bd0 and swapManager::main 0x01030860
// with its helpers 0x010304e0 (redraw), 0x01030590 (may this player change the hero), 0x01030630 (a free slot).
#include "h3/adv/ai_artifact.h"
#include "h3/game/hero_artifacts.h"
#include "h3/game/victory.h"
#include "h3/mod/options.h"
#include "h3/res/loader.h"
#include "h3/town/hd_qam.h"
#include "h3/ui/layout.h"
#include "h3/ui/screens/hd_backpack.h"
#include "h3/ui/screens/hero_meeting.h"
#include "h3/ui/screens/spellbook.h"
#include "h3/ui/sprite.h"

namespace h3::ui::screens {

using game::HeroArtifact;
using game::HeroState;

namespace {
constexpr int kNone = -1, kSlots = game::kArtifactSlotCount, kArmy = game::kArmySlotCount, kStep = 0x24, kCellStep = 0x2e;
constexpr int kBallistaFirst = 13, kWarMachine4 = 16, kSpellbookSlot = 17, kMiscFifth = 18;
constexpr int kButtonStyle = 2;
// The original's widgets.
enum : int {
    kArmy0 = 0xd, kArmyRight0 = 0x14, kDoll0 = 0x1b, kDollRight0 = 0x2e, kCount0 = 0x41, kCountRight0 = 0x48, kBag0 = 0x59,
    kBagRight0 = 0x5e, kBagLast = 0x62, kBagLeftL = 0x63, kBagLeftR = 0x65, kStatusBorder = 0x7a, kStatusText = 0x7b,
    kHighlight0 = 0x96, kSkill0 = 200, kReceive = 0x12e, kDone = 0x7800
};
// HD's.
enum : int {
    kArmyToRight = 0x190, kArmySwap = 0x191, kArmyToLeft = 0x192, kStackToRight0 = 0x1ae, kStackToLeft0 = 0x1b8,
    kArtsToRight = 0x1c2, kArtsSwap = 0x1c3, kArtsToLeft = 0x1c4, kPickRight = 0x1f4, kPickLeft = 0x1f5, kPickLeftEsc = 0x1f6,
    kBackpackLeft = 8000, kBackpackRight = 8001
};
constexpr int kBoxX = 8, kBoxStep = 0x17b, kBoxAboveBottom = 0x1d3;  // the backpack windows' places
constexpr int kSlotEdge = 0x12, kMarkEdge = 3;
constexpr int kTallH = 0x272, kTallRaise = 0xd;
constexpr int kSides = 2, kMiddleButtons = 3, kBagCells = 5, kSkillCells = 8, kJustifyRight = 2;
// Both windows' places (window coordinates) and sizes; what differs is in MeetingLayout.
constexpr int kSmall = 0x20, kCell = 0x2c;  // a small picture's and an artifact's side
constexpr int kArmyLeftX = 0x44, kCountDx = 2, kCountW = 0x1d, kMoveLeftX = 0x41, kMoveRightDx = -3;
constexpr int kSwapDx = 0x34, kToLeftDx = 0x64, kBagButtonRightX = 0x1a8;  // the three buttons in the middle; the backpack's
constexpr int kArrowX = 0x16e, kArrowW = 0x43, kArrowH = 0x10f, kReceiveX = 0x15f;
constexpr int kChatX = 0x145, kChatY = 0xfa, kChatW = 0x94, kChatColor = 13, kChatStyle = 8;
constexpr int kPrimaryY = 0xb, kPrimaryStep = 0x1a, kPrimarySize = 0x15, kPrimaryValueY = 0xd, kPrimaryValueW = 0x3a;
constexpr int kPrimaryLeftX = 0x143, kPrimaryRightX = 0x1a4;
constexpr int kHeadRightDx = 0x1ea, kHeadY = 0x29, kSpecialtyLeftX = 0x43, kSpecialtyRightX = 0x22d, kExperienceX = 0x67;
constexpr int kManaX = 0x8b, kMoraleX = 0xb0, kLuckX = 0xd4, kMoodW = 0x1e, kMoodH = 0x14, kFrameExperience = 4, kFrameMana = 5;
constexpr int kNameLeftX = 0x19, kNameRightX = 0x227, kNameW = 0xe1;
constexpr int kSideButtonX = 8, kSideButtonW = 0x34, kSideButtonH = 0x24, kQuestY = 0x28, kBagArrowW = 0x16, kBagArrowH = 0x2e;
constexpr int kPortraitLeftX = 0x101, kPortraitY = 9, kPortraitW = 0x3a, kPortraitH = 0x40, kSkillLeftX = 0x1f;
constexpr int kDoneX = 0x2dd, kPickRightX = 0x29a, kPickLeftX = 4, kTextStyle = 8;
constexpr int kEditLength = 0x7f, kEditColor = 4, kEditId = 0x12c, kEditDx = 7, kEditDy = 5;
// The original's widgets of one hero each (the right one's id follows) and the primary skills' values.
enum : int {
    kPortrait = 1, kPrimaryValueLeft = 3, kPrimaryValueRight = 8, kExperienceText = 0x51, kManaText = 0x53, kQuest = 0x55,
    kName = 0x57, kSplit = 0x67, kSpecialty = 0x69, kMorale = 0x6b, kLuck = 0x6d, kExperience = 0x6f, kMana = 0x71,
    kPrimary0 = 0x73, kChatText = 0x12d
};

// What differs between HD's two windows.
struct MeetingLayout {
    const char* picture;
    int chatH, armyY, countY, moveY, armyRightX, middleX, armyButtonsY, artButtonsY, bagButtonX, bagButtonY, arrowY, receiveY;
    int skillX, headY, experienceY, buttonsLeftBagX, bagRightArrowX, questRightX, portraitRightX, bagLeftOfRightX, bagRightOfRightX;
    int dollDx, dollDy, dollRight, bagY, bagRightX, secondaryY, secondaryRightX, statusY, bottomY;
};
constexpr MeetingLayout kLow = {"trade3.pcx", 0x110, 0x78, 0x8d, 0x99, 0x1e6, 0x145, 0x76, 0x9a, 0x142, 0x20c, 0xfa, 0xbd,
                                0x186, 0, 0x3b, 0x2e, 0x12b, 0x2e5, 0x1e5, 0x1dd, 0x2da,
                                0, 0, 0x1b0, 0x203, 0x1f4, 0x50, 0x1e5, 0x242, 0x237};
constexpr MeetingLayout kTall = {"trade626.pcx", 0x12c, 0x86, 0x9b, 0xa7, 0x1e5, 0x144, 0x84, 0xcd, 0x144, 0x226, 0x113, 0xf1,
                                 0x185, 4, 0x42, 0x2b, 0x12a, 0x2e4, 0x1e4, 0x1e1, 0x2e0,
                                 -2, 0x19, 0x1b6, 0x21c, 0x1fa, 0x54, 0x1e4, 0x25b, 0x251};

town::ArmyRef Army(HeroState& h) { return {h.armyTypes, h.armyCounts}; }

bool InRange(int id, int first, int count) { return id >= first && id < first + count; }

// 0x010c8be0 (Ctrl): one creature into the other army's first empty slot.
void GiveOne(town::ArmyRef to, town::ArmyRef from, int slot) {
    if (from.types[slot] == kNone || from.counts[slot] == 1) return;
    for (int i = 0; i < kArmy; ++i) {
        if (to.types[i] != kNone) continue;
        to.types[i] = from.types[slot];
        to.counts[i] = 1;
        --from.counts[slot];
        return;
    }
}

// 0x010c8c90 (Shift): one creature into the other army's stack of the same creature (one of more than one first), or an
// empty slot.
void AddOne(town::ArmyRef to, town::ArmyRef from, int slot) {
    const int type = from.types[slot];
    if (type == kNone || from.counts[slot] == 1) return;
    const auto find = [&](int wanted) {
        for (int i = 0; i < kArmy; ++i)
            if (to.types[i] == wanted) return i;
        return kNone;
    };
    int at = find(type);
    if (at == kNone) {
        at = find(kNone);
        if (at == kNone) return;
        to.counts[at] = 0;
    } else if (to.counts[at] == 1) {
        for (int i = 0; i < kArmy; ++i)
            if (to.types[i] == type && to.counts[i] > 1) {
                at = i;
                break;
            }
    }
    to.types[at] = type;
    ++to.counts[at];
    --from.counts[slot];
}
}  // namespace

bool HdHeroMeeting(Ui& ui) { return mod::Current().hd.heroMeeting && res::HasPcx8(*ui.res, "trade626.pcx"); }

void SwapWindow::PlaceFrom(const ScreenLayout& was, int& px, int& py) const {
    if (!hd) return;
    if (was.TallHdWindows()) px -= was.centerX, py -= was.centerY - kTallRaise;
    if (fullScreen) px += x, py += y;
}

void SwapWindow::HdMakeWidgets(ScreenWorld& w, const int heroes[kSides], SwapManager* trade) {
    hd = true;
    Ui& u = *w.ui;
    const bool tall = Layout().TallHdWindows();
    const MeetingLayout& l = tall ? kTall : kLow;
    hdLook = u.HdScreens() ? kHdPopup : kHdFrame;  // 0x01029b90: type 0x1e, or 0x24 without room for a border
    if (tall) {
        fullScreen = true;
        x = Layout().centerX, y = Layout().centerY - kTallRaise;
        height = kTallH;
    }
    const auto icon = [&](int ix, int iy, int size, int h, int id, const char* def, int frame) {
        Own(std::make_unique<IconWidget>(u, ix, iy, size, h, id, def, frame, 0, false, 0, 0x10));
    };
    const auto text = [&](int tx, int ty, int tw, const char* font, int id, uint32_t justify) {
        Own(std::make_unique<TextWidget>(u, tx, ty, tw, 0x14, nullptr, font, 1, id, justify, 0, kTextKind));
    };
    const auto button = [&](int bx, int by, int bw, int bh, int id, const char* def, bool end = false, int hotkey = 0) {
        Button* b = Own(std::make_unique<Button>(u, bx, by, bw, bh, id, def, 0, 1, end, hotkey, kButtonStyle));
        if (!bw && b->icon) b->width = int16_t(b->icon->width), b->height = int16_t(b->icon->height);
        return b;
    };
    const auto picture = [&](int px, int py, int pw, int ph, int id, const char* name) {
        return Own(std::make_unique<BitmapBorder>(u, px, py, pw, ph, id, name, kPictureBorder));
    };
    const char* font = "smalfont.fnt";
    picture(0, 0, width, height, 0, l.picture);
    for (int side = 0; side < kSides; ++side) {
        const int left = side ? l.armyRightX : kArmyLeftX;
        for (int i = 0; i < kArmy; ++i) icon(left + kStep * i, l.armyY, kSmall, kSmall, (side ? kArmyRight0 : kArmy0) + i, "cprsmall.def", 0);
        for (int i = 0; i < kArmy; ++i) text(left + kCountDx + kStep * i, l.countY, kCountW, "tiny.fnt", (side ? kCountRight0 : kCount0) + i, kJustifyRight);
    }
    for (int i = 0; i < kArmy; ++i) button(kMoveLeftX + kStep * i, l.moveY, 0, 0, kStackToRight0 + i, "mov1rm.def");
    for (int i = 0; i < kArmy; ++i) button(l.armyRightX + kMoveRightDx + kStep * i, l.moveY, 0, 0, kStackToLeft0 + i, "mov1lm.def");
    constexpr int kKeyD = 0x44, kKeyW = 0x57;  // (as HD has them: 'D' and 'W', which are not scan codes)
    button(l.middleX, l.armyButtonsY, 0, 0, kArmyToRight, "SwCMR.def");
    button(l.middleX + kSwapDx, l.armyButtonsY, 0, 0, kArmySwap, "SwXCh.def", false, kKeyD);
    button(l.middleX + kToLeftDx, l.armyButtonsY, 0, 0, kArmyToLeft, "SwCML.def");
    button(l.middleX, l.artButtonsY, 0, 0, kArtsToRight, "SwAMR_M.def");
    button(l.middleX + kSwapDx, l.artButtonsY, 0, 0, kArtsSwap, "SwXCh.def", false, kKeyW);
    button(l.middleX + kToLeftDx, l.artButtonsY, 0, 0, kArtsToLeft, "SwAML_M.def");
    button(l.bagButtonX, l.bagButtonY, 0, 0, kBackpackLeft, "bckpck.def");
    button(kBagButtonRightX, l.bagButtonY, 0, 0, kBackpackRight, "bckpck.def");

    for (Widget* wd : widgets) AddWidget(wd, -1);
    const size_t added = widgets.size();
    const int owner[kSides] = {w.game->heroes[size_t(heroes[0])].owner, w.game->heroes[size_t(heroes[1])].owner};
    if (w.remoteOn && trade && trade->humanPlayerTrade) {
        leftArrow = picture(kArrowX, l.arrowY, kArrowW, kArrowH, 0, "trarrowl.pcx");
        rightArrow = picture(kArrowX, l.arrowY, kArrowW, kArrowH, 0, "trarrowr.pcx");
        receiveButton = button(kReceiveX, l.receiveY, 0, 0, kReceive, "trrecb.def");
        UpdateArrows(*trade);
    } else if (owner[1] != w.localPlayer) {
        picture(kArrowX, l.arrowY, kArrowW, kArrowH, 0, "trarrowr.pcx");
        HdEnableGiving(1, false);
    }
    if (owner[0] != w.localPlayer) HdEnableGiving(0, false), HdEnableGiving(1, false);
    chatText = Own(std::make_unique<TextWidget>(u, kChatX, kChatY, kChatW, l.chatH, nullptr, font, kChatColor, kChatText, kChatStyle, 0, 0));

    for (int i = 0; i < game::kPrimarySkillCount; ++i) icon(l.skillX, kPrimaryY + l.headY + kPrimaryStep * i, kPrimarySize, kPrimarySize, kPrimary0 + i, "pskil21.def", i);
    for (int side = 0; side < kSides; ++side) {
        const int at = side ? kHeadRightDx : 0;
        icon(side ? kSpecialtyRightX : kSpecialtyLeftX, kHeadY + l.headY, kSmall, kSmall, kSpecialty + side, "un32.def", 0);
        icon(kExperienceX + at, kHeadY + l.headY, kSmall, kSmall, kExperience + side, "pskil32.def", kFrameExperience);
        icon(kManaX + at, kHeadY + l.headY, kSmall, kSmall, kMana + side, "pskil32.def", kFrameMana);
        icon(kMoraleX + at, kHeadY + l.headY, kMoodW, kMoodH, kMorale + side, "imrl30.def", 0);
        icon(kLuckX + at, kHeadY + l.headY, kMoodW, kMoodH, kLuck + side, "ilck30.def", 0);
        for (int i = 0; i < game::kPrimarySkillCount; ++i)
            text(side ? kPrimaryRightX : kPrimaryLeftX, kPrimaryValueY + l.headY + kPrimaryStep * i, kPrimaryValueW, font,
                 (side ? kPrimaryValueRight : kPrimaryValueLeft) + i, 1);
        text(side ? kNameRightX : kNameLeftX, kPrimaryValueY + l.headY, kNameW, font, kName + side, side ? 0 : kJustifyRight);
        text(kExperienceX + at, l.experienceY, kSmall, font, kExperienceText + side, 1);
        text(kManaX + at, l.experienceY, kSmall, font, kManaText + side, 1);
        button(side ? l.questRightX : kSideButtonX, kQuestY + l.headY, kSideButtonW, kSideButtonH, kQuest + side, "hsbtns4.def");
        button(side ? l.questRightX : kSideButtonX, l.armyButtonsY, kSideButtonW, kSideButtonH, kSplit + side, "SwSpl.def");
        button(side ? l.bagLeftOfRightX : l.buttonsLeftBagX, l.bagY, kBagArrowW, kBagArrowH, kBagLeftL + side, "hsbtns3.def");
        button(side ? l.bagRightOfRightX : l.bagRightArrowX, l.bagY, kBagArrowW, kBagArrowH, kBagLeftR + side, "hsbtns5.def");
    }
    picture(kPortraitLeftX, kPortraitY + l.headY, kPortraitW, kPortraitH, kPortrait, nullptr);
    picture(l.portraitRightX, kPortraitY + l.headY, kPortraitW, kPortraitH, kPortrait + 1, nullptr);
    static constexpr int kSlotX[kSlots] = {0xae, 0xe9, 0xae, 0x30, 0xe3, 0xae, 0x60, 0x113, 0xb4, 0x30,
                                           0x40, 0x50, 0x60, 0xe5, 0x113, 0x113, 0x113, 0x113, 0x2e};
    static constexpr int kSlotY[kSlots] = {0xb4, 0x188, 0xe6, 0xdb, 0x14e, 0x119, 0xdb, 0x14e, 0x1bd, 0x125,
                                           0x157, 0x18a, 0x1bd, 0xb4, 0xb4, 0xe2, 0x110, 0x1cd, 0x1bd};
    const int slots = w.game->mapKind == 2 ? kSlots : kSlots - 1;
    for (int first : {int(kHighlight0), int(kDoll0)})
        for (int side = 0; side < kSides; ++side)
            for (int i = 0; i < slots; ++i)
                icon(kSlotX[i] + l.dollDx + l.dollRight * side, kSlotY[i] + l.dollDy, kCell, kCell, first + kSlots * side + i, "artifact.def", 0);
    for (int side = 0; side < kSides; ++side)
        for (int i = 0; i < kBagCells; ++i)
            icon((side ? l.bagRightX : kArmyLeftX) + kCellStep * i, l.bagY, kCell, kCell, (side ? kBagRight0 : kBag0) + i, "artifact.def", 0);
    for (int side = 0; side < kSides; ++side)
        for (int i = 0; i < kSkillCells; ++i)
            icon((side ? l.secondaryRightX : kSkillLeftX) + kStep * i, l.secondaryY, kSmall, kSmall, kSkill0 + kSkillCells * side + i, "secsk32.def", 0);
    constexpr int kStatusX = 0x48, kStatusW = 0x24c, kStatusH = 0x12;
    picture(kStatusX, l.statusY, kStatusW, kStatusH, kStatusBorder, "HD_TStat.pcx");
    Own(std::make_unique<TextWidget>(u, kStatusX, l.statusY, kStatusW, kStatusH, nullptr, font, 1, kStatusText, 1, 0, kTextStyle));
    constexpr int kButtonW = 0x40, kButtonH = 0x1e, kKeyM = 0x4d, kKeyK = 0x4b;
    button(kDoneX, l.bottomY, kButtonW, kButtonH, kDone, "iOkay.def", true, kKeyEnter);
    button(kPickRightX, l.bottomY, kButtonW, kButtonH, kPickRight, "SwFR.def", false, kKeyM);
    button(kPickLeftX, l.bottomY, kButtonW, kButtonH, kPickLeft, "SwFL.def", false, kKeyK);
    button(kPickLeftX, l.bottomY, kButtonW, kButtonH, kPickLeftEsc, "SwFL.def", false, kKeyEscape);
    chatEdit = Own(std::make_unique<GameChatEdit>(w, kStatusX, l.statusY, kStatusW, kStatusH, kEditLength, "", font, kEditColor, 0, "HD_TStat.pcx", 0,
                                                  kEditId, 0, 0, kEditDx, kEditDy));
    chatEdit->autoDraw = true;
    for (size_t i = added; i < widgets.size(); ++i) AddWidget(widgets[i], -1);
    if (owner[0] != owner[1])
        for (int id : {int(kPickRight), int(kArmySwap), int(kArtsSwap)}) GetWidget(id)->Enable(false);
}

// The differences of kTall and kLow as HdMakeWidgets uses them (checked for every widget: HdWin_MeetingTallPlaces).
void SwapWindow::HdTallShift(int id, int& dx, int& dy) {
    dx = dy = 0;
    const auto at = [&](int MeetingLayout::*h, int MeetingLayout::*v) {
        if (h) dx = kTall.*h - kLow.*h;
        if (v) dy = kTall.*v - kLow.*v;
    };
    using L = MeetingLayout;
    const auto in = [&](int first, int count) { return InRange(id, first, count); };
    if (in(kArmy0, kArmy)) return at(nullptr, &L::armyY);
    if (in(kArmyRight0, kArmy)) return at(&L::armyRightX, &L::armyY);
    if (in(kCount0, kArmy)) return at(nullptr, &L::countY);
    if (in(kCountRight0, kArmy)) return at(&L::armyRightX, &L::countY);
    if (in(kStackToRight0, kArmy)) return at(nullptr, &L::moveY);
    if (in(kStackToLeft0, kArmy)) return at(&L::armyRightX, &L::moveY);
    if (in(kArmyToRight, kMiddleButtons)) return at(&L::middleX, &L::armyButtonsY);
    if (in(kArtsToRight, kMiddleButtons)) return at(&L::middleX, &L::artButtonsY);
    for (int first : {int(kHighlight0), int(kDoll0)})
        if (in(first, kSides * kSlots)) {
            at(&L::dollDx, &L::dollDy);
            if (id >= first + kSlots) dx += kTall.dollRight - kLow.dollRight;
            return;
        }
    if (in(kBag0, kBagCells)) return at(nullptr, &L::bagY);
    if (in(kBagRight0, kBagCells)) return at(&L::bagRightX, &L::bagY);
    if (in(kSkill0, kSkillCells)) return at(nullptr, &L::secondaryY);
    if (in(kSkill0 + kSkillCells, kSkillCells)) return at(&L::secondaryRightX, &L::secondaryY);
    if (in(kPrimary0, game::kPrimarySkillCount)) return at(&L::skillX, &L::headY);
    if (in(kExperienceText, kSides) || in(kManaText, kSides)) return at(nullptr, &L::experienceY);
    switch (id) {
    case kBackpackLeft: return at(&L::bagButtonX, &L::bagButtonY);
    case kBackpackRight: return at(nullptr, &L::bagButtonY);
    case kBagLeftL: return at(&L::buttonsLeftBagX, &L::bagY);
    case kBagLeftL + 1: return at(&L::bagLeftOfRightX, &L::bagY);
    case kBagLeftR: return at(&L::bagRightArrowX, &L::bagY);
    case kBagLeftR + 1: return at(&L::bagRightOfRightX, &L::bagY);
    case kQuest: return at(nullptr, &L::headY);
    case kQuest + 1: return at(&L::questRightX, &L::headY);
    case kSplit: return at(nullptr, &L::armyButtonsY);
    case kSplit + 1: return at(&L::questRightX, &L::armyButtonsY);
    case kPortrait + 1: return at(&L::portraitRightX, &L::headY);
    case kReceive: return at(nullptr, &L::receiveY);
    case kStatusBorder:
    case kStatusText:
    case kEditId: return at(nullptr, &L::statusY);
    case kDone:
    case kPickRight:
    case kPickLeft:
    case kPickLeftEsc: return at(nullptr, &L::bottomY);
    case kChatText: return;
    default: return at(nullptr, &L::headY);  // the rest of the heroes' heads
    }
}

namespace {
// The window's widget that gets a click at a point; `tall`: the point is of the taller window, else of the lower one.
const Widget* MeetingWidgetAt(const SwapWindow& w, int px, int py, bool tall) {
    for (auto it = w.widgets.rbegin(); it != w.widgets.rend(); ++it) {
        const Widget& wd = **it;
        if (wd.id <= 0 || !(wd.status & kStActive)) continue;  // the background and the arrows
        int dx = 0, dy = 0;
        if (!tall) SwapWindow::HdTallShift(wd.id, dx, dy);
        const int x = wd.x - dx, y = wd.y - dy;
        if (px >= x && py >= y && px < x + wd.width && py < y + (!tall && wd.id == kChatText ? kLow.chatH : wd.height)) return &wd;
    }
    return nullptr;
}

// A widget's point moved into the other window (`toTall`): a text may cover more of a picture there, then the nearest row or column of
// the picture that it leaves free.
void MoveMeetingPlace(const SwapWindow& w, int& px, int& py, bool toTall) {
    const Widget* wd = MeetingWidgetAt(w, px, py, !toTall);
    if (!wd) return;
    int dx = 0, dy = 0;
    SwapWindow::HdTallShift(wd->id, dx, dy);
    if (!toTall) dx = -dx, dy = -dy;
    px += dx, py += dy;
    const auto free = [&](int x, int y) { return MeetingWidgetAt(w, x, y, toTall) == wd; };
    for (int d = 0; d < std::max(wd->width, wd->height); ++d)
        for (const auto& [x, y] : {std::pair{px, py - d}, std::pair{px, py + d}, std::pair{px - d, py}, std::pair{px + d, py}})
            if (free(x, y)) {
                px = x, py = y;
                return;
            }
}
}  // namespace

Window::Whose SwapWindow::OriginalPlace(int& px, int& py) const {
    if (!hd) return Whose::kSame;
    if (height != kTallH) return Whose::kMoved;  // the place as it is: said, because another screen may have the taller window
    px -= x, py -= y;
    MoveMeetingPlace(*this, px, py, false);
    return Whose::kMoved;
}

void SwapWindow::PlaceHere(int& px, int& py) const {
    if (!hd || height != kTallH) return;
    MoveMeetingPlace(*this, px, py, true);
    px += x, py += y;
}

// The buttons that give the hero's army and artifacts to the other one.
void SwapWindow::HdEnableGiving(int side, bool on) {
    for (int i = 0; i < kArmy; ++i) GetWidget((side ? kStackToLeft0 : kStackToRight0) + i)->Enable(on);
    GetWidget(side ? kArmyToLeft : kArmyToRight)->Enable(on);
    GetWidget(side ? kArtsToLeft : kArtsToRight)->Enable(on);
}

void SwapWindow::HdShow(int id) {
    if (const Widget* w = GetWidget(id)) ui.wm->UpdateScreen(x + w->x, y + w->y, w->width, w->height);
}

// 0x010304e0: every change by HD's buttons and keys ends here, so the ally of a network trade gets the heroes too.
void SwapManager::HdRefresh(bool update) {
    UpdateBackpack(0);
    UpdateBackpack(1);
    Reset();
    SendHeroUpdate();
    UpdateAllSlots();
    Update();
    parent->DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    if (update) world.ui->wm->UpdateScreen();
}

bool SwapManager::HdMayChange(int side) const {
    const int owner = H(side).owner;
    if (world.hotseat && !game::OnSameTeam(*world.game, owner, world.localPlayer)) return false;
    return (!humanPlayerTrade || givingToAlly) && owner == world.localPlayer;
}

// The frame marks round the army slots: the selected one, or where a stack may be split to.
void SwapManager::HdDrawSelector() {
    if (sourceHero == -1 || sourceSlot == -1) return;
    const auto draw = [&](int side, int slot) {
        const Widget* first = parent->GetWidget(side ? kArmyRight0 : kArmy0);
        const Widget* second = parent->GetWidget((side ? kArmyRight0 : kArmy0) + 1);
        const int dx = parent->x + first->x - kMarkEdge + slot * (second->x - first->x);
        const int dy = parent->y + first->y - kMarkEdge + slot * (second->y - first->y);
        DrawPcx8(border->pcx, 0, 0, border->pcx.width, border->pcx.height, world.ui->Screen(), dx, dy, true);
        world.ui->wm->UpdateScreen(dx, dy, border->pcx.width, border->pcx.height);
    };
    if (!splitArmyMode) return draw(sourceHero, sourceSlot);
    const int selected = H(sourceHero).armyTypes[sourceSlot];
    for (int side = 0; side < kSides; ++side)
        for (int slot = 0; slot < kArmy; ++slot) {
            const int creature = H(side).armyTypes[slot];
            if ((side != sourceHero || slot != sourceSlot) && (creature == kNone || creature == selected)) draw(side, slot);
        }
}

// The hero's only stack of more than one creature: all but one of it go.
bool SwapManager::HdSwapMons() {
    if (sourceSlot < 0 || destinationSlot < 0 || sourceHero == destinationHero) return false;
    HeroState& from = H(sourceHero);
    int stacks = 0;
    for (int type : from.armyTypes) stacks += type != kNone;
    return stacks == 1 && from.armyCounts[sourceSlot] >= 2 &&
           town::hdqam::MoveAllButOne(Army(H(destinationHero)), destinationSlot, Army(from), sourceSlot) != 0;
}

void SwapManager::HdStatus(const std::string& text) {
    Message m;
    m.id = kMsgWidget;
    m.codeX = kCmdSetText;
    m.codeY = kStatusText;
    m.text = text.c_str();
    parent->BroadcastMessage(m);
    parent->DrawWindow(false, kStatusBorder, kStatusText);
    parent->HdShow(kStatusText);
}

bool SwapManager::HdHeld(int virtualKey) const { return world.ui->host->VirtualKeyHeld(virtualKey); }

void SwapManager::HdHover(int id) {
    const bool shift = HdHeld(kVkShift), ctrl = HdHeld(kVkControl);
    if (id == kBackpackLeft || id == kBackpackRight) {
        HdStatus(HdWindowText("hd.backpack.open", "Open Backpack"));
    } else if (id == kArmyToRight || id == kArmyToLeft) {
        HdStatus(HdWindowText("hd.meeting.transferArmy", "Transfer all creatures"));
    } else if (id == kArmySwap) {
        HdStatus(HdWindowText("hd.meeting.exchangeArmy", "Exchange army"));
    } else if (InRange(id, kStackToRight0, kArmy) || InRange(id, kStackToLeft0, kArmy)) {
        const int side = id >= kStackToLeft0;
        const int creature = H(side).armyTypes[id - (side ? kStackToLeft0 : kStackToRight0)];
        if (creature < 0) return;
        if (HdHeld(kVkAlt))
            HdStatus(HdWindowText("hd.meeting.transferOneAlt", "Transfer all creatures except 1 {creature}", ArmyName(world, creature, 1)));
        else
            HdStatus(HdWindowText("hd.meeting.transferOne", "Transfer {creature} {{([Alt] - Transfer all creatures except 1 this)}}",
                                  ArmyName(world, creature, 2)));
    } else if (id == kArtsToRight || id == kArtsToLeft) {
        HdStatus(ctrl    ? HdWindowText("hd.meeting.transferArtsCtrl", "Transfer artifacts (from doll only)")
                 : shift ? HdWindowText("hd.meeting.transferArtsShift", "Transfer artifacts (from backpack only)")
                         : HdWindowText("hd.meeting.transferArts",
                                        "Transfer all artifacts {{([Ctrl] - from doll only, [Shift] - from backpack only)}}"));
    } else if (id == kArtsSwap) {
        HdStatus(ctrl    ? HdWindowText("hd.meeting.exchangeArtsCtrl", "Exchange doll artifacts")
                 : shift ? HdWindowText("hd.meeting.exchangeArtsShift", "Exchange backpack artifacts")
                         : HdWindowText("hd.meeting.exchangeArts",
                                        "Exchange artifacts {{([Ctrl] - from doll only, [Shift] - from backpack only)}}"));
    } else if (id == kPickRight) {
        HdStatus(HdWindowText("hd.meeting.heroRight", "Close window. Select right hero"));
    } else if (id == kPickLeft || id == kPickLeftEsc) {
        HdStatus(HdWindowText("hd.meeting.heroLeft", "Close window. Select left hero"));
    }
}

// The held keys on the buttons' pictures: which artifacts, one creature.
void SwapManager::HdShowKeys(bool down) {
    const auto frames = [&](int id, int normal) {
        Button* b = static_cast<Button*>(parent->GetWidget(id));
        b->normalFrame = normal;
        b->selectedFrame = normal + 1;
        b->Draw();
        parent->HdShow(id);
    };
    constexpr int kAll = 0, kDollOnly = 3, kBackpackOnly = 6, kKeyed = 3;
    const bool shift = HdHeld(kVkShift), ctrl = HdHeld(kVkControl), any = shift || ctrl || HdHeld(kVkAlt);
    if (down != any) return;
    if (!down || shift != ctrl)
        for (int id : {int(kArtsToRight), int(kArtsToLeft)}) frames(id, !down ? kAll : shift ? kBackpackOnly : kDollOnly);
    for (int i = 0; i < kArmy; ++i)
        for (int first : {int(kStackToRight0), int(kStackToLeft0)}) frames(first + i, down ? kKeyed : kAll);
}

// 0x01030630: where the other hero can put on an artifact worn in `slot`.
int SwapManager::HdFreeSlot(const HeroState& h, int artifact, int slot) const {
    const game::HeroWorld hw = world.HeroWorld();
    const auto fits = [&](int at) {
        return h.bodyArtifacts[at].id == kNone && game::CanPlaceArtifact(h, artifact, at, *world.heroTables, hw);
    };
    constexpr int kRing1 = 6, kRing2 = 7, kMisc1 = 9, kMisc4 = 12;
    if (slot == kRing1 || slot == kRing2) return fits(kRing1) ? kRing1 : fits(kRing2) ? kRing2 : kNone;
    if ((slot >= kMisc1 && slot <= kMisc4) || slot == kMiscFifth) {
        for (int at = kMisc1; at <= kMisc4; ++at)
            if (fits(at)) return at;
        return world.game->mapKind > 1 && fits(kMiscFifth) ? kMiscFifth : kNone;
    }
    return slot != kSpellbookSlot && fits(slot) ? slot : kNone;
}

void SwapManager::HdRemoveWorn(int side, int slot) {
    if (!game::RemoveArtifact(H(side), slot, *world.heroTables)) world.Refuse(__LINE__);
}

void SwapManager::HdGiveArtifacts(int side) {
    HeroState &from = H(side), &to = H(1 - side);
    const game::HeroWorld hw = world.HeroWorld();
    if (!HdHeld(kVkShift)) {
        for (int slot = 0; slot < kSlots; ++slot) {
            if (slot == kWarMachine4 || slot == kSpellbookSlot || from.bodyArtifacts[slot].id == kNone) continue;
            const HeroArtifact& a = from.bodyArtifacts[slot];
            const int at = HdFreeSlot(to, a.id, slot);
            if (at != kNone) {
                if (game::EquipArtifact(to, a, at, *world.heroTables, hw)) HdRemoveWorn(side, slot);
            } else if ((slot < kBallistaFirst || slot > kSpellbookSlot) && uint8_t(to.backpackCount) < game::kBackpackSize) {
                if (PutInBackpack(to, a, -1)) HdRemoveWorn(side, slot);
            }
        }
    }
    if (!HdHeld(kVkControl)) {
        for (HeroArtifact& a : from.backpack) {
            if (a.id == kNone) continue;
            if (uint8_t(to.backpackCount) >= game::kBackpackSize || !PutInBackpack(to, a, -1)) break;
            a = {kNone, 0};
            --from.backpackCount;
        }
        HdCompactBackpack(from);
        HdCompactBackpack(to);
    }
}

void SwapManager::HdExchangeArtifacts() {
    const game::HeroWorld hw = world.HeroWorld();
    if (!HdHeld(kVkShift)) {
        HeroArtifact worn[kSides][kSlots];
        for (int side = 0; side < kSides; ++side) std::copy(std::begin(H(side).bodyArtifacts), std::end(H(side).bodyArtifacts), worn[side]);
        for (int slot = 0; slot < kSlots; ++slot)
            for (int side = 0; side < kSides; ++side)
                if (slot != kSpellbookSlot && worn[side][slot].id != kNone) HdRemoveWorn(side, slot);
        for (int slot = 0; slot < kSlots; ++slot)
            for (int side = 0; side < kSides; ++side)
                if (slot != kSpellbookSlot && worn[side][slot].id != kNone)
                    game::EquipArtifact(H(1 - side), worn[side][slot], slot, *world.heroTables, hw);
    }
    if (!HdHeld(kVkControl)) {
        std::swap(H(0).backpack, H(1).backpack);
        std::swap(H(0).backpackCount, H(1).backpackCount);
    }
}

// Ctrl: put on by the other hero, else into the start of their backpack.
bool SwapManager::HdGiveOne(int side, const HeroArtifact& a) {
    HeroState& to = H(1 - side);
    const game::HeroWorld hw = world.HeroWorld();
    if (game::CanPlaceArtifact(to, a.id, -1, *world.heroTables, hw)) {
        game::EquipArtifact(to, a, -1, *world.heroTables, hw);
        return true;
    }
    return PutInBackpack(to, a, 0);
}

// An artifact of the backpack with a key held: Ctrl to the other hero (put on, else their backpack), Shift into
// the start of the other hero's backpack, Alt put on by the same hero.
bool SwapManager::HdBackpackKey(int side, int index) {
    HeroState& h = H(side);
    const HeroArtifact& a = h.backpack[index];
    const game::HeroWorld hw = world.HeroWorld();
    if (HdHeld(kVkControl)) {
        if (!HdGiveOne(side, a)) return false;
    } else if (HdHeld(kVkShift)) {
        if (!PutInBackpack(H(1 - side), a, 0)) return false;
    } else {
        if (!HdHeld(kVkAlt) || !game::CanPlaceArtifact(h, a.id, -1, *world.heroTables, hw)) return false;
        game::EquipArtifact(h, a, -1, *world.heroTables, hw);
    }
    game::RemoveBackpackArtifact(h, int16_t(index));
    return true;
}

void SwapManager::HdOpenBackpack(int side, bool right) {
    const int left = parent->x + (parent->fullScreen ? 0 : Layout().centerX) + kBoxX + side * kBoxStep;
    const int top = parent->y + (parent->fullScreen ? 0 : Layout().centerY) + parent->height - kBoxAboveBottom;
    for (bool shadow = true;; shadow = false) {
        const int index = RunHdBackpack(world, H(side), left, top, shadow);
        if (index == HdBackpackWindow::kChanged) {
            HdRefresh(false);
            continue;
        }
        if (index < 0) break;
        if (HdMayChange(side) && H(side).backpack[index].id >= 0 && state.dragged.id == kNone) {
            if (HdBackpackKey(side, index)) {
                HdRefresh(false);
                continue;
            }
        } else if (HdHeld(kVkControl) || HdHeld(kVkShift) || HdHeld(kVkAlt)) {
            HdRefresh(false);
            continue;
        }
        HandleBackpackClick(side, index, right);
        SendHeroUpdate();  // 0x010328cb: once more with the refresh below
        UpdateAllSlots();
        break;
    }
    HdCompactBackpack(H(side));
    HdRefresh(true);
}

bool SwapManager::HdChooseForSlot(int side, int id) {
    const Widget* w = parent->GetWidget(id);
    if (!w) return false;
    const int left = parent->x + (parent->fullScreen ? 0 : Layout().centerX), top = parent->y + (parent->fullScreen ? 0 : Layout().centerY);
    RunHdSlotArtifacts(world, H(side), id - (side ? kDollRight0 : kDoll0), left - kSlotEdge + w->x,
                       top + w->y - kSlotEdge + uint16_t(w->height));
    HdRefresh(true);
    return true;
}

// A released button. false: the original's.
bool SwapManager::HdDeselect(Message& msg, int& result) {
    const int id = msg.codeY;
    result = kConsume;
    if (id == kBackpackLeft || id == kBackpackRight) {
        HdOpenBackpack(id - kBackpackLeft, (msg.qualifier & kModRight) != 0);
    } else if (id == kReceive) {
        result = MainOriginal(msg);
        parent->HdEnableGiving(0, false);
        parent->HdEnableGiving(1, false);
        HdRefresh(true);
    } else if (id == kArmyToRight || id == kArmyToLeft) {
        const int side = id == kArmyToLeft;
        if (!HdMayChange(side)) return true;
        town::hdqam::Context c = HdArmyContext(world);
        town::hdqam::MoveAllKeepOne(c, Army(H(1 - side)), Army(H(side)), sourceSlot);
        if (c.refused) world.Refuse(__LINE__);
        HdRefresh(true);
    } else if (id == kArmySwap) {
        if (!HdMayChange(0) || !HdMayChange(1)) return true;
        for (int i = 0; i < kArmy; ++i) town::hdqam::Exchange(Army(H(0)), i, Army(H(1)), i);
        HdRefresh(true);
    } else if (InRange(id, kStackToRight0, kArmy) || InRange(id, kStackToLeft0, kArmy)) {
        const int side = id >= kStackToLeft0, slot = id - (side ? kStackToLeft0 : kStackToRight0);
        if (!HdMayChange(side)) return true;
        const town::ArmyRef from = Army(H(side)), to = Army(H(1 - side));
        town::hdqam::Context c = HdArmyContext(world);
        if (HdHeld(kVkAlt))
            town::hdqam::MoveAllKeepOne(c, to, from, slot);
        else if (HdHeld(kVkControl))
            GiveOne(to, from, slot);
        else if (HdHeld(kVkShift))
            AddOne(to, from, slot);
        else
            town::hdqam::MoveStackKeepOne(c, to, from, slot);
        if (c.refused) world.Refuse(__LINE__);
        HdRefresh(true);
    } else if (id == kArtsToRight || id == kArtsToLeft) {
        const int side = id == kArtsToLeft;
        if (!HdMayChange(side)) return true;
        HdGiveArtifacts(side);
        HdRefresh(true);
    } else if (id == kArtsSwap) {
        if (!HdMayChange(0) || !HdMayChange(1)) return true;
        HdExchangeArtifacts();
        HdRefresh(true);
    } else if (id == kPickRight) {
        msg.codeY = kDone;
        if (HdMayChange(1)) {
            world.host->SelectHero(heroes[1]);
            // setHeroContext GOG 0x417b20 ends with forceMouseMove: the screen under the meeting (the town's, with the
            // ExchangeHeroesCastle pack) shows its hint at once. The host selects the hero later, so it is queued here.
            world.ui->input->ForceMouseMove();
        }
        result = MainOriginal(msg);
    } else if (id == kPickLeft || id == kPickLeftEsc) {
        msg.codeY = kDone;
        result = MainOriginal(msg);
    } else {
        return false;
    }
    return true;
}

// A left click. false: the original's.
bool SwapManager::HdSelect(const Message& msg) {
    const int id = msg.codeY;
    const bool free = state.dragged.id == kNone;
    if (id >= kBag0 && id <= kBagLast) {
        const int side = id >= kBagRight0, index = id - (side ? kBagRight0 : kBag0);
        if (!HdMayChange(side) || H(side).backpack[index].id == kNone || !free || !HdBackpackKey(side, index)) return false;
        HdRefresh(true);
        return true;
    }
    if (InRange(id, kDoll0, kSides * kSlots)) {
        const int side = id >= kDollRight0, slot = id - (side ? kDollRight0 : kDoll0);
        if (!HdMayChange(side)) return false;
        if (HdHeld(kVkShift) && HdChooseForSlot(side, id)) return true;
        const HeroArtifact& a = H(side).bodyArtifacts[slot];
        if (slot != kWarMachine4 && slot != kSpellbookSlot && a.id != kNone && free &&
            (HdHeld(kVkControl) ? HdGiveOne(side, a) : HdHeld(kVkAlt) && PutInBackpack(H(side), a, 0))) {
            HdRemoveWorn(side, slot);
            HdRefresh(true);
            return true;
        }
        if (slot != kSpellbookSlot) return false;
        if (a.id != kNone) RunSpellbook(world, heroes[side], world.host->HeroMagicTerrain(heroes[side]));
        return true;
    }
    const bool counts = InRange(id, kCount0, kSides * kArmy);
    if (!counts && !InRange(id, kArmy0, kSides * kArmy)) return false;
    const int cell = id - (counts ? kCount0 : kArmy0), side = cell >= kArmy, slot = cell % kArmy;
    if (selectionPending >= 0 && sourceSlot >= 0 && sourceHero >= 0 && (msg.qualifier & kModShift) &&
        (sourceSlot != slot || sourceHero != side)) {
        const int type = H(side).armyTypes[slot];
        if (type == H(sourceHero).armyTypes[sourceSlot] || type == kNone) return false;  // the original's split
    }
    if (!HdMayChange(side)) return false;
    town::hdqam::Context c = HdArmyContext(world);
    const town::ArmyRef other = Army(H(1 - side));
    const int32_t done = town::hdqam::Dispatch(c, msg.qualifier, Army(H(side)), slot, &other, H(side).id, -1);
    if (c.refused) world.Refuse(__LINE__);
    if (done) HdRefresh(true);
    return done != 0;
}

int SwapManager::Main(Message& msg) {
    if (SodSpEatsSwapClick(msg, &H(0), &H(1))) return kConsume;  // SoD_SP's link 0x5b0100 is outside HD's
    if (!parent || !parent->hd) return MainOriginal(msg);
    if (msg.id == kMsgKeyDown || msg.id == kMsgKeyUp) {
        int mx = 0, my = 0;
        world.ui->host->MouseCoords(mx, my);
        HdHover(parent->FindWidget(mx, my));
    } else if (msg.id == kMsgMouseMove) {
        HdHover(parent->FindWidget(msg.mouseX, msg.mouseY));
    }
    if (msg.id == kMsgHdMouse && msg.codeX == kHdMiddleUp) {
        const int id = parent->FindWidget(msg.mouseX, msg.mouseY);
        if (InRange(id, kDoll0, kSides * kSlots)) {
            const int side = id >= kDollRight0;
            if (!HdMayChange(side)) return MainOriginal(msg);
            if (HdChooseForSlot(side, id)) return kConsume;
        }
    }
    if (msg.id == kHdWheel) {
        const uint32_t mx = uint32_t(msg.mouseX), my = uint32_t(msg.mouseY);
        const uint32_t left = uint32_t(parent->x), top = uint32_t(parent->y), w = uint32_t(parent->width), h = uint32_t(parent->height);
        if (left <= mx && mx <= left + w && top <= my && my <= top + h) {
            const int side = mx > left + (w >> 1);
            msg.codeY = (msg.codeX < 1 ? kBagLeftR : kBagLeftL) + side;
            msg.id = kMsgWidget;
            msg.codeX = kEvDeselect;
            msg.qualifier = 0;
        }
        return MainOriginal(msg);
    }
    if (msg.id == kMsgKeyDown || msg.id == kMsgKeyUp) HdShowKeys(msg.id == kMsgKeyDown);
    if (msg.id != kMsgWidget) return MainOriginal(msg);
    int result = kConsume;
    if (msg.codeX == kEvDeselect && HdDeselect(msg, result)) return result;
    if (msg.codeX == kEvRightSelect && msg.codeY >= kBag0 && msg.codeY <= kBagLast) {
        const int side = msg.codeY >= kBagRight0;
        if (!HdMayChange(side)) return MainOriginal(msg);
        if (HdBackpackRightClick(world, H(side), msg.codeY - (side ? kBagRight0 : kBag0))) HdRefresh(true);
        return kConsume;
    }
    if (msg.codeX == kEvSelect && HdSelect(msg)) return kConsume;
    return MainOriginal(msg);
}

}  // namespace h3::ui::screens
