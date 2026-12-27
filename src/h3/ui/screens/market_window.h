#pragma once
// The marketplace's five windows (homm3-decomp tradpost.cpp; GOG addresses), over h3/town/market.h's state and trades:
//   TTradeResourceWindow: constructor 0x5df5f0, tradeResourceSlider 0x5e1600, update, windowHandler,
//   setRolloverText 0x5ed3a0; TGiveResourceWindow: 0x5e16c0, giveResourceSlider 0x5e3670, update,
//   windowHandler, setRolloverText 0x5ed850; TBuyArtifactWindow: 0x5e3730, update, windowHandler,
//   setRolloverText 0x5eddd0; TSellArtifactWindow: 0x5e5730, update, updateSellArtifactWidget,
//   windowHandler (the inlined updateMarketBackpack and backpack arrows), setRolloverText 0x5ee6c0;
//   TSellCreatureWindow: 0x5e7c80, sellCreatureSlider 0x5e9c60, update, windowHandler,
//   setRolloverText 0x5eebd0 (the updates and handlers claimed at their definitions); the destructors; doMarket 0x5ea130 (the windows one after another by the tabs).
// The gift to a remote human player (CGiftMsg) is not modelled. The windows' last hovered widget (+0x60/+0x64/+0x88)
// is left uninitialized by the original constructors; it starts at 0 here.
#include "h3/town/market.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

class MarketWindow : public AdvPopup {
public:
    enum : int {
        kTitle = 1, kOffer = 2, kLeftIcon = 3, kLeftAmount = 4, kDeal = 5, kSlider = 6, kMaximum = 7, kRightIcon = 11,
        kRightAmount = 12, kLeftCaption = 14, kRightCaption = 15, kTab0 = 16, kStatusBorder = 146, kStatusText = 147,
        kSell0 = 0x1c, kBuy0 = 0x3f, kCommand = 0x7802,
        // the tab buttons: kTab0 + the window they open (town::MarketWindow)
        kTabTrade = kTab0 + town::kTradeWindow, kTabGive = kTab0 + town::kGiveWindow,
        kTabBuyArtifact = kTab0 + town::kBuyWindow, kTabSellArtifact = kTab0 + town::kSellArtifactWindow,
        kTabSellCreature = kTab0 + town::kSellCreatureWindow,
        kRecipientCount = 7  // the give window's crests: the other players
    };
    MarketWindow(ScreenWorld& world, town::Market& market, const town::MarketWorld& mw);
    // update(bUpdate): the texts, the widgets' states and, with bUpdate, the window drawn.
    virtual void Update(bool update) = 0;

protected:
    // HD+ (HiHooks 0x5ebaa0, 0x5ec280, 0x5ec950; 0x010997e0) around the update of the artifact and creature windows: the
    // tabs of the trade and of the gifts stand last with a hero of the town's owner; with another's they are hidden.
    void HdPlusBefore();
    void HdPlusAfter();
    std::optional<bool> HdOwnersHero() const;

public:
    void SetRolloverText(int codeY);

    town::Market& m;
    town::MarketWorld mw;
    Slider* slider = nullptr;
    int lastHover = -1;

protected:
    // setWidgetOn / setWidgetOff / setWidgetDisabled.
    void On(int id);
    void Off(int id);
    void Disabled(int id);
    void SetText(int id, const std::string& text);
    // The rollover text of a widget (g_text before the status bar's update).
    virtual std::string Rollover(int codeY) = 0;
    // The hover part of the handlers.
    void Hover(Message& msg);
    // The tab buttons: g_windowManager->m_dialogReturn, the selection reset.
    void Tab(int window);
    map::PlayerState& Player() const;
    game::HeroState* Hero() const;
    const char* ResourceName(int r) const;
};

class TradeResourceWindow : public MarketWindow {
public:
    TradeResourceWindow(ScreenWorld& world, town::Market& market, const town::MarketWorld& mw);
    void Update(bool update) override;
    int WindowHandler(Message& msg) override;

private:
    std::string Rollover(int codeY) override;
};

class GiveResourceWindow : public MarketWindow {
public:
    GiveResourceWindow(ScreenWorld& world, town::Market& market, const town::MarketWorld& mw);
    void Update(bool update) override;
    int WindowHandler(Message& msg) override;

private:
    std::string Rollover(int codeY) override;
};

class BuyArtifactWindow : public MarketWindow {
public:
    BuyArtifactWindow(ScreenWorld& world, town::Market& market, const town::MarketWorld& mw);
    void Update(bool update) override;
    int WindowHandler(Message& msg) override;

private:
    void UpdateOriginal(bool update);
    std::string Rollover(int codeY) override;
};

class SellArtifactWindow : public MarketWindow {
    friend struct HdWinTestAccess;  // the HD stand (tests/difftest/hd_diff_hero_windows.cpp)
public:
    SellArtifactWindow(ScreenWorld& world, town::Market& market, const town::MarketWorld& mw);
    ~SellArtifactWindow() override;
    void Update(bool update) override;
    int WindowHandler(Message& msg) override;
    // HD.Fix.Crit.ArtMerchantDlg.Backpack (HD_SOD 0x010356b0), before the window's constructor.
    static void HdCompact(const town::Market& market, ScreenWorld& world);

private:
    // HD.UI.Ext.ArtMerchantDlg bit 2: hd_sell_artifact.cpp.
    void HdMakeWidgets();
    void HdPutBack();
    int HdSendSelect(int id);
    int HdCell(const game::HeroState& h, int slot) const;
    void HdSell();
    void HdHover(Message& msg);
    void UpdateOriginal(bool update);
    void HdUpdate(bool update);
    int WindowHandlerOriginal(Message& msg);
    bool hd_ = false, fifthChosen_ = false;  // HD's 0x011168d0
    game::HeroArtifact kept_;                // HD's 0x011168c4: the first miscellaneous slot's own artifact
    std::string Rollover(int codeY) override;
    // The artifact a slot shows (0..17 worn, 18..22 the backpack's five from the start).
    game::HeroArtifact SlotArtifact(int slot) const;
    void UpdateSlotWidget(Message& msg, int slot);  // with HD.UI.Ext.SpellScroll's hook around the original
    void UpdateSlotWidgetOriginal(Message& msg, int slot);
    // heroWindow::broadcastMessage of an artifact's frame, with HD.UI.Ext.SpellScroll's hook for this window's callers.
    void SetArtifactFrame(Message& msg);
    void SetArtifactFrame(int id, int artifact);
    void UpdateMarketBackpack();
};

class SellCreatureWindow : public MarketWindow {
public:
    SellCreatureWindow(ScreenWorld& world, town::Market& market, const town::MarketWorld& mw);
    void Update(bool update) override;
    int WindowHandler(Message& msg) override;

private:
    void UpdateOriginal(bool update);
    std::string Rollover(int codeY) override;
};

// doMarket GOG 0x5ea130: the pointer, then each window m.window names (OpenWindow's reset, the player colours,
// update(0), doModal) until the exit command; m.window becomes the window manager's dialog return after each. The entry
// points (town::Open*) set the market up before.
void RunMarket(ScreenWorld& world, town::Market& m, const town::MarketWorld& mw);

}  // namespace h3::ui::screens
