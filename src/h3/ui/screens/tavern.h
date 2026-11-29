#pragma once
// The tavern window (homm3-decomp townmgr.cpp; GOG addresses): TTavernWindow's constructor 0x5d70b0, destructor
// 0x5d78b0, setRolloverText 0x5d7920, windowHandler 0x5d7b30, open 0x5d7e20, close 0x5d7e70, and doTavern 0x5d7ec0
// (the window over the two heroes the local player's taverns offer). What the hire does (doMapTavern 0x5d7e90,
// doTownTavern) is the caller's: h3/town/town_services.h has the town's rule.
// The constructor leaves the hover latch (+0x64, +0x68) uninitialized; the port starts it at 0.
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

class TavernWindow : public AdvPopup {
public:
    enum : int {
        // kRecruit0 stays first: MSVC names an unnamed enum after its first enumerator (template symbols)
        kRecruit0 = 5, kRecruit1 = 6, kThievesGuild = 11, kHire = 12, kRumor = 15, kCancel = 0x7800,
        kRumorText = 2, kPrice = 4, kSummary = 7, kSelector0 = 8, kSelector1 = 9
    };
    TavernWindow(ScreenWorld& world, int x, int y);
    int Open(int newPriority, bool update) override;
    void Close(bool update) override;
    int WindowHandler(Message& msg) override;
    void SetRolloverText(int codeY);

    int selectedRecruit = 0;
    // +0x64, +0x68: the constructor leaves them unset (the heap's old bytes); -1 here.
    int lastHover = -1, lastQualifier = -1;
    int tavernHero = -1;  // g_tavernHero 0x6aa628 (an index into the heroes)
    bool mapTavern = false;  // g_mapTavern 0x6aaa48
    TextWidget* rolloverText = nullptr;
};

// doTavern GOG 0x5d7ec0: g_castleOpen set for its duration, the window with setWinText(0x16), the rumour (for the local
// human), the price (g_heroGoldCost 0x67814c, 2500), the two portraits and the first offered hero's summary, the hire
// button dimmed (and disabled for others than the local human) when it cannot be used; true when the hire was chosen.
// tavernHero: the hero shown last (g_tavernHero), -1 for none.
bool RunTavern(ScreenWorld& world, bool mapTavern, int& tavernHero);

constexpr int kHeroGoldCost = 2500;

}  // namespace h3::ui::screens
