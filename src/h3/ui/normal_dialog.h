#pragma once
// The standard message box (normalDialog; homm3-decomp kb.cpp, GOG addresses): normalDialog 0x4f6570 fills a
// TNormalDialogInfo (0x2a0 bytes: the text, the box, the text rectangle, eight type_dialog_icon records of 0x4c,
// the box type, the special line, the timeout), type_dialog_icon::set 0x4f4eb0 picks each icon's sprite, frame and
// caption and measures them, calculateNormalDialogSize 0x4f5d80 lays the box out, and doNormalDialog 0x4f6990 builds
// a TDialogBox with the text (or a scrolling text past 200 pixels), the buttons of the box type, the icons with
// captions and their right-click frames (type_normal_dialog_frame), and runs it. getQuickviewSize 0x4f62a0 sizes a
// popup.
//
// Here the layout is data: NormalDialogWidgets lists the widgets doNormalDialog creates, in its order, and
// BuildNormalDialog makes them in a DialogBox (the scrolling text is the TextScroller of widgets.h). Running the
// dialog (timeouts, network checks, the pointer, video pause) stays with the caller. The icon captions come from the game's tables through DialogTextSource.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "h3/adv/turn_duration.h"
#include "h3/res/font.h"
#include "h3/ui/dialog.h"
#include "h3/ui/widgets.h"

namespace h3::ui {

// EGameResource (the icon kinds).
enum DialogResource : int {
    kResNone = -1,
    kResWood = 0,
    kResGold = 6,
    kResArtifact = 8,
    kResSpell = 9,
    kResColor = 10,
    kResGoodLuck = 11,
    kResNeutralLuck = 12,
    kResBadLuck = 13,
    kResGoodMorale = 14,
    kResNeutralMorale = 15,
    kResBadMorale = 16,
    kResExperience = 17,
    kResSecondarySkill = 20,
    kResMonster = 21,
    kResBuilding0 = 22,  // .. 30, one per town type
    kResBuilding8 = 30,
    kResAttack = 31,     // .. 34: attack, defense, power, knowledge
    kResKnowledge = 34,
    kResMana = 35,
    kResSmallGold = 36,
};

// EMBType.
enum MessageBoxType : int {
    kMbOk = 1,
    kMbYesNo = 2,
    kMbOkCancel = 3,
    kMbPopup = 4,
    kMbWait = 5,
    kMbCancel = 6,
    kMbChoose = 7,
    kMbChooseOptional = 10,
};

// Whether a box of the type can be closed: doNormalDialog gives the types above a button, the popup closes on the
// right button's release. Any other type builds a box without one (the original never asks for it).
inline bool NormalDialogClosable(int type) {
    return (type >= kMbOk && type <= kMbChoose) || type == kMbChooseOptional;
}

// Dialog return codes (EDialogReturnType).
enum DialogReturn : int { kReturnCancel = 0x7801, kReturnOk = 0x7802, kReturnAccept = 0x7805, kReturnDecline = 0x7806 };

// The game's texts an icon caption needs (all come from the text tables; formatString is sprintf).
class DialogTextSource {
public:
    virtual ~DialogTextSource() = default;
    virtual std::string BuildingName(int townType, int building) = 0;  // getBuildingName
    virtual std::string ArtifactName(int artifact) = 0;                // akArtifactTraits[a].name
    virtual std::string SpellName(int spell) = 0;                      // akSpellTraits[s].name
    virtual std::string ColorName(int player) = 0;                     // g_colors
    virtual std::string StatName(int stat) = 0;                        // g_statNames
    virtual std::string ArmyName(int creature, int count) = 0;         // getArmyName
    virtual std::string SkillLevel(int level) = 0;                     // g_secondarySkillLevels
    virtual std::string SkillName(int skill) = 0;                      // akSSkillTraits[s].name
    virtual std::string PerDayFormat() = 0;                            // GENERAL_TEXT_PER_DAY_FORMAT
    virtual std::string OneLevelBonus() = 0;                           // GENERAL_TEXT_ONE_LEVEL_BONUS
    virtual std::string SpellPointsLabel() = 0;                        // GENERAL_TEXT_SPELL_POINTS_LABEL
};

struct DialogIcon {
    int resource = kResNone;
    int qualifier = 0;
    std::string spriteName;
    std::string text;
    int frame = 0;
    int spriteX = 0, spriteY = 0, spriteHeight = 0, spriteWidth = 0;
    int textX = 0, textY = 0, textHeight = 0, textWidth = 0;
    // BT2-B4: the caption reads a name table past its rows, where the image holds the game's other globals (heap
    // pointers and runtime values, never modelled) or row 150 of the creature traits (name pointers 8 / 10: strlen
    // faults). Set reports it here instead of an empty caption; the caller refuses the box.
    bool captionUndefined = false;

    // type_dialog_icon::set: the sprite (its size + 2 on each axis) and the caption measured in the small font,
    // at most 110 pixels wide. A null source is enough for the kinds without table texts (resources with a count,
    // luck, morale, experience, empty captions). A read past a name table sets captionUndefined (nothing else).
    void Set(Ui& ui, int resource, int qualifier, const res::Font& smallFont, DialogTextSource* texts);
};

struct NormalDialogInfo {
    std::string text;
    int x = 0, y = 0, width = 0, height = 0;
    int textX = 0, textY = 0, textWidth = 0, textHeight = 0;
    bool textExpansion = false;
    DialogIcon icons[8];
    // A larger screen only: the box has the caller's place or is larger than the 800x600 canvas. x and y are then the
    // surface's, else the canvas's.
    bool wholeScreen = false;
    int type = kMbOk;
    int special = 0;
    int timeout = 0;
    // While a recording made at another size is watched: the box as it was there (Window::Played).
    std::shared_ptr<const NormalDialogInfo> played;
    // Set when the original's layout reads or writes past what is modelled (its frame); the rest is not computed.
    bool layoutUndefined = false;
};

// normalDialog's filling: the 256x128 box with the text at (20, 30), icons 0..2 from the arguments, the rest empty.
NormalDialogInfo MakeNormalDialogInfo(Ui& ui, const char* text, int type, int x, int y, int res1, int extra1, int res2,
                                      int extra2, int special, int timeout, int res3, int extra3,
                                      const res::Font& smallFont, DialogTextSource* texts);
// extendedDialog GOG 0x4f7690 (text, rewards, x, y, timeout), one page: the 256x128 box with the text at (25, 30)
// (only the first page's: the caller passes "" after it), type OK, special -1, the next (at most) eight rewards from
// index i on (i advances) and the rest empty, measured. The caller runs doNormalDialog per page while i < size (at
// least one page).
NormalDialogInfo ExtendedDialogPage(Ui& ui, const std::string& text, const std::vector<std::pair<int32_t, int32_t>>& rewards,
                                    size_t& i, int x, int y, int timeout, const res::Font& smallFont,
                                    const res::Font& mediumFont, DialogTextSource* texts);
// calculateNormalDialogSize: the text in the medium font, the icons in up to two rows of four.
void CalculateNormalDialogSize(NormalDialogInfo& info, const res::Font& mediumFont);
void CalculateNormalDialogSize(NormalDialogInfo& info, const res::Font& mediumFont, const ScreenLayout& screen);  // for a given size
// getQuickviewSize GOG 0x4f62a0: a popup with no icons.
void QuickviewSize(Ui& ui, const char* text, const res::Font& mediumFont, int& width, int& height);

// A widget doNormalDialog creates.
struct DialogWidgetSpec {
    enum Kind { kText, kScroller, kPicture, kButton, kIcon, kFrame } kind = kText;
    int x = 0, y = 0, w = 0, h = 0, id = 0;
    std::string image;  // PCX or DEF
    std::string text, font;
    int frame = 0;      // icon frame
    int hotkey = 0;     // button hot key
    bool enabled = true;
    bool visible = true;
    int resource = kResNone, qualifier = 0;  // the right-click frame's icon
};

// doNormalDialog's widgets in creation order. levelUpOr: GENERAL_TEXT_LEVEL_UP_OR (the special line).
std::vector<DialogWidgetSpec> NormalDialogWidgets(const NormalDialogInfo& info, const res::Font& mediumFont,
                                                  const char* levelUpOr);

// type_normal_dialog_frame (0x40): the icon's rollover frame (palette colour 45, style 0x400, hidden); a right press
// asks the host for the resource's help popup.
class NormalDialogFrame : public ColoredBorderFrame {
public:
    NormalDialogFrame(Ui& ui, int x, int y, int w, int h, int id, int resource, int qualifier);
    bool HandleClick(bool down, bool right) override;
    int resource, qualifier;
};

// What doNormalDialog GOG 0x4f6990 reads for its deadline (g_dialogDeadline 0x697784).
struct NormalDialogTimes {
    bool remoteOn = false;  // g_remoteOn 0x69954c
    bool goSolo = false;    // g_goSolo 0x691209
    bool gameOver = false;  // g_gameOver 0x6972b8
    const adv::TurnDuration* turn = nullptr;  // g_turnDuration 0x69d630 (nullptr: off)
    adv::TurnDurationWorld turnWorld;         // its time is GameTime::get 0x4f82e0
    // g_dPlay 0x69d808's getNetMsgHandler() 0x5537a0 (+0xf0) and the handler's getAbortPopupMsg() (vtable +8); empty:
    // g_dPlay or the handler is NULL.
    std::function<bool()> abortPopup;
};
// doNormalDialog's deadline before the box is built: without network play, a turn timer or solo mode no timeout; a
// timeout of 2..19999 ms from now, any other as it is; none: 15 s when the turn timer is that close to its end or the
// network handler holds an abort-popup message; none at the game's end.
uint32_t NormalDialogDeadline(const NormalDialogTimes& w, int32_t timeout);
// Its solo arm right before the window runs (after g_normalDialogStart and the widgets): 2 s from now.
inline void NormalDialogSoloDeadline(const NormalDialogTimes& w, uint32_t& deadline) {
    if (w.goSolo) deadline = w.turnWorld.time() + 2000;
}

// The box (TDialogBox 0x12) with its frame recoloured for the local player (game::getLocalPlayerGamePos) and the
// widgets of the list added.
std::unique_ptr<DialogBox> BuildNormalDialog(Ui& ui, const NormalDialogInfo& info,
                                             const std::vector<DialogWidgetSpec>& specs, int localPlayer);

}  // namespace h3::ui
