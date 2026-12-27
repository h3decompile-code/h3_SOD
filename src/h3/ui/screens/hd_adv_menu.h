#pragma once
// HD Mod's popup menu of the adventure map (HD_SOD 0x0101b490; HD.UI.Ext.AdvMgr bit 1): opened with F5 or the middle
// mouse button at the pointer. It closes on a button of its own, or on the release of the right or the middle mouse
// button (its handler 0x0101b3c0). The caller does what was chosen, after the adventure screen is drawn again.
// Ours beyond HD's (the wishes, 2026-12-25; off with Setup::asHd, which the test against HD sets): a left click
// beside the box closes it too, the button under the pointer is explained in the status line, and the box's shadow goes
// with the box (HD's stays for a frame).
#include <cstdint>
#include <functional>
#include <string>

#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

class HdAdvMenu : public AdvPopup {
public:
    enum Choice : int {
        kNothing = -1, kMarketplace = 10, kThievesGuild = 11, kDimensionDoorRect = 12, kQuickCombat = 13,
        kReplayOwnTurn = 14, kMapGrid = 15
    };
    struct Setup {
        int x = 0, y = 0;             // the pointer
        bool quickCombat = false;     // the button's state
        bool ownTurn = false;         // the local player's turn: the replay's button
        bool asHd = false;            // exactly HD's: no additions of ours
        std::function<void(const std::string&)> hint;  // the status line: what the button does, empty beside them
    };
    HdAdvMenu(ScreenWorld& world, const Setup& setup);
    int Open(int newPriority, bool update) override;
    int WindowHandler(Message& msg) override;
    void PlaceFrom(const ScreenLayout& was, int& x, int& y) const override;  // the box is by the pointer
    // The window run modally: the choice.
    int Run();

    int choice = kNothing;
    int boxX = 0, boxY = 0, boxH = 0;  // the box in the screen-wide window

private:
    void DrawShadow();
    bool InBox(int mouseX, int mouseY) const;
    std::string HintOf(int id) const;

    int BoxX(const ScreenLayout& l, int pointerX) const;
    int BoxY(const ScreenLayout& l, int pointerY) const;

    int pointerX_, pointerY_;
    bool asHd, quickCombat;
    std::function<void(const std::string&)> hint;
    int hinted = kNothing;
    bool pressedBeside = false;  // the left button went down beside the box: its release closes the menu
};

// What the caller does with the choice, after the adventure screen is drawn again (HD_SOD 0x0101b490's tail): the
// marketplace (0x010ca980(0)), the thieves' guild (0x010cab00), the quick combat setting flipped and the configuration
// saved (0x50c370), the own turn replayed (0x01049f80), HD.DimDoor.ShowRect or HD.DrawMapGrid flipped.
struct HdAdvMenuActions {
    std::function<void()> marketplace, thievesGuild, saveConfig, replayOwnTurn;
    int32_t* quickCombat = nullptr;
};
void DoHdAdvMenuChoice(int choice, const HdAdvMenuActions& actions);

}  // namespace h3::ui::screens
