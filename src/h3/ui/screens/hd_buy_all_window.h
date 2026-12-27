#pragma once
// HD Mod's window that recruits the creatures of every dwelling of a town at once (HD_SOD 0x0100e1c0, opened from the
// town screen's creature panel, HD.UI.Ext.TownMgr): a column per dwelling with its creature (a click swaps the upgraded
// one for the plain one), the amount, a slider, none / all and the price; the total price; all, buy and cancel.
//   the window 0x0100e1c0, its handler 0x0100dce0, the refresh 0x0100d410, the sliders' functions 0x011145e0, the
//   amounts' field 0x010ccdc0 (its main 0x010cca10 with the digits' flag 2).
// As in HD, digits typed into an amount's field change the field only: the next step of the slider or a button puts
// the amount back.
#include <array>
#include <vector>

#include "h3/town/hd_buy_all.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

class HdBuyAllWindow : public AdvPopup {
public:
    enum : int {
        kBuy = 1, kCancel = 2, kAll = 3, kBackground0 = 10, kCreature0 = 20, kAmount0 = 20, kSlider0 = 40, kNone0 = 50,
        kMost0 = 60, kBox0 = 70, kTotalIcon0 = 100, kTotal0 = 110, kStatus = 0x309, kAvailable0 = 0x456,
        kPriceIcon = 1000, kPrice = 1100  // times the number of the creature's resources, plus the level
    };
    static constexpr int kLevels = town::hdbuy::kLevels;
    HdBuyAllWindow(ScreenWorld& world, const town::hdbuy::Buyer& buyer);
    ~HdBuyAllWindow() override;
    int WindowHandler(Message& msg) override;
    // Modal; pays and fills the army when the player bought.
    void Run();
    void SetAmount(int level, int n);

    town::hdbuy::BuyAllOrder order;
    bool bought = false;

private:
    void MakeColumn(int level, int x);
    void MakeTotals();
    void MakeButtons();
    void Refresh(int level);
    void Toggle(int level);
    void Hover(const Message& msg);
    void Animate();

    town::hdbuy::Buyer buyer_;
    bool mayBuy_;
    std::vector<int> resources_;  // the totals' row
    std::array<IconWidget*, kLevels> creature_{};
    std::array<TextWidget*, kLevels> available_{};
    std::array<TextEntry*, kLevels> amount_{};
    std::array<Slider*, kLevels> slider_{};
    std::array<std::array<TextWidget*, 2>, kLevels> price_{};  // the first resource and the last one after it
    TextWidget* status_ = nullptr;
};

// HD_SOD 0x0100e1c0: the window, when the town is the local player's.
void RunHdBuyAll(ScreenWorld& world, const town::hdbuy::Buyer& buyer);

}  // namespace h3::ui::screens
