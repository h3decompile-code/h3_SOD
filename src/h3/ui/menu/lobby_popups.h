#pragma once
// The lobby's right-click popups (homm3-decomp singleselectionpopups.cpp; GOG addresses):
//   CSingleSelPopup (a TDialogBox of type 0x12; handleMessage 0x575430: a right button up ends it),
//   CBonusDlg 0x575410 with createWin(title, sprite, frame, bottom, description) 0x5754f0 and
//   createWin(title, bitmap, bottom, description) 0x5757e0, CSpriteWidget (draw 0x575750; the
//   constructor inlined: frame %= the sprite's frames of sequence 0), CBitmapWidget (draw 0x575a20),
//   CHeroDlg 0x575a70 / createWin 0x575a90, CTownDlg 0x575e10 / createWin 0x575e60, CTeamAlignmentDlg 0x5764d0 with
//   getTeams 0x576930 / createWin 0x576540;
//   singleselectionwindow.cpp: getResourceBonusCaption 0x576e00, getResourceBonusDescription 0x576e80 and
//   TSingleSelectionWindow::processRightSelect 0x5822d0 (LobbyWindow::ProcessRightSelect).
#include <cstdint>

#include "h3/res/def.h"
#include "h3/ui/dialog.h"
#include "h3/ui/screens/screen.h"

namespace h3::ui::menu {

// CSpriteWidget: a DEF frame of sequence 0 drawn with tblit.
// CSpriteWidget::main GOG 0x575a10 only forwards: SpriteWidget inherits Widget::Main (widget::main GOG 0x5fe4f0).
class SpriteWidget : public Widget {
public:
    SpriteWidget(Ui& ui, int x, int y, res::Def* sprite, int frame);
    void Draw() const override;
    res::Def* sprite;
    int frame;
};

// CBitmapWidget: a 256-colour picture drawn with tblit.
class BitmapWidget : public Widget {
public:
    BitmapWidget(Ui& ui, int x, int y, res::Pcx8Resource* image);
    void Draw() const override;
    res::Pcx8Resource* image;
};

class SingleSelPopup : public DialogBox {
public:
    // CBonusDlg::CBonusDlg GOG 0x575410, CHeroDlg::CHeroDlg GOG 0x575a70, CTownDlg::CTownDlg GOG 0x575e10 (BonusDlg, HeroDlg and TownDlg inherit this constructor)
    SingleSelPopup(Ui& ui, bool newGameMode) : DialogBox(ui, 0x12), gameMode(newGameMode) {}
    int HandleMessage(Message& msg) override;
    template <class T>
    T* Add(std::unique_ptr<T> w) {
        T* p = Own(std::move(w));
        AddWidget(p, -1);
        return p;
    }
    bool gameMode;
    // g_remoteOn && g_dPlay: the session's current handler (the network lobby's; null outside a network game).
    static inline screens::NetPopupPump* netPump = nullptr;
};

class BonusDlg : public SingleSelPopup {
public:
    using SingleSelPopup::SingleSelPopup;
    // false: the frame count of the sprite is 0 (the original divides by it).
    bool CreateWin(const char* title, res::Def* sprite, int frame, const char* bottom, const char* description);
    bool CreateWin(const char* title, res::Pcx8Resource* image, const char* bottom, const char* description);
};

class HeroDlg : public SingleSelPopup {
public:
    using SingleSelPopup::SingleSelPopup;
    bool CreateWin(res::Pcx8Resource* heroPic, const char* heroName, res::Def* specialtyIcon, int frame,
                   const char* specialtyName, const char* className, const char* caption, const char* specialtyCaption);
};

class TownDlg : public SingleSelPopup {
public:
    using SingleSelPopup::SingleSelPopup;
    // creatures: the town's seven base creatures' names (akCreatureTypeTraits' singular names) and ids.
    bool CreateWin(res::Def* town, int frame, const char* townName, const char* caption, const char* creaturesCaption,
                   const int32_t* creatures, const char* const* creatureNames);
};

class TeamAlignmentDlg : public SingleSelPopup {
public:
    // getTeams: the seated players (playerPos >= 0) grouped by onSameTeam.
    template <class SameTeam>
    // CTeamAlignmentDlg::CTeamAlignmentDlg GOG 0x5764d0 (with getTeams GOG 0x576930 inlined below)
    TeamAlignmentDlg(Ui& ui, bool newGameMode, const uint8_t* playerPos, SameTeam sameTeam) : SingleSelPopup(ui, newGameMode) {
        uint8_t assigned[8] = {};
        for (int p = 0; p < 8; ++p) {
            if (int8_t(playerPos[p]) < 0 || assigned[p]) continue;
            assigned[p] = 1;
            teamMasks[numTeams] = 1 << p;
            for (int o = p + 1; o < 8; ++o) {
                if (int8_t(playerPos[o]) < 0) continue;
                if (sameTeam(p, o)) {
                    assigned[o] = 1;
                    teamMasks[numTeams] |= 1 << o;
                }
            }
            ++numTeams;
        }
    }
    bool CreateWin(const char* caption, const char* numberFormat);
    int teamMasks[8] = {};
    int numTeams = 0;
};

}  // namespace h3::ui::menu
