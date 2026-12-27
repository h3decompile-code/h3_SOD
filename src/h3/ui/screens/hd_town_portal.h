#pragma once
// HD Mod's window of the Town Portal spell and of the Castle Gate (HD_SOD 0x01036ce0, HD.UI.Ext.TownPortalDlg) in the
// place of TTownGateWindow: nine towns with their pictures, the chosen one framed. The towns another hero stands in are
// in the Town Portal's list too, in another colour; they cannot be travelled to. While a town of the Town Portal is
// chosen the radar shows its place (updateRadar), Cancel puts the view's back.
//   the window 0x01036ce0(castleGate), its handler 0x010366a0, the scroll bar's function 0x01036a10.
#include <functional>
#include <vector>

#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

// The windows' towns. Town Portal: the local player's in the list's order, then the allies' in the game's order; the
// town the current hero stands in gets the hero as its visitor (HD writes it into the game). Castle Gate: the local
// player's Inferno towns with a Castle Gate.
// not ported: the allies' towns of the Castle Gate (HD_SOD 0x01036fec), which need HD+ (HD+.On).
std::vector<int> HdTownPortalTowns(ScreenWorld& world);
std::vector<int> HdCastleGateTowns(const ScreenWorld& world);

class HdTownPortalWindow : public AdvPopup {
public:
    enum : int {
        kIcon = 3, kPicture0 = 10, kName0 = 100, kFrame0 = 300, kSlider = 1000, kCancel = 0x7801, kOk = 0x7802
    };
    static constexpr int kRows = 9;
    HdTownPortalWindow(ScreenWorld& world, bool castleGate, std::vector<int> towns);
    ~HdTownPortalWindow() override;
    int WindowHandler(Message& msg) override;
    // Modal: the chosen town, -1 for Cancel.
    int Run();
    void Scroll(int first);

    // The radar with the view's origin so that the town is in its middle; -1: the view's own origin.
    std::function<void(int town)> showOnRadar;
    std::vector<int> towns;
    int top = 0;       // the first row's town
    int chosen = -1;   // an index into towns

private:
    const game::TownState& Town(int index) const { return world.game->towns[size_t(towns[size_t(index)])]; }
    int Shown() const { return int(towns.size()) < kRows ? int(towns.size()) : kRows; }
    void MarkChosen();
    bool castleGate_;
};

}  // namespace h3::ui::screens
