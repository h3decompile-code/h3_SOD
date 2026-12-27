#include "h3/ui/screens/market_window.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

#include "h3/mod/options.h"
#include "h3/ui/hd_spell_scroll.h"
#include "h3/ui/screens/hero_screen.h"

namespace h3::ui::screens {

namespace {
constexpr int kWorn = 18, kBackpackShown = 5;  // the selling window's slots: the worn ones, then the backpack's cells
// genrltxt.txt lines.
constexpr int kTextCannotTrade = 22, kTextOfferFormat = 158, kTextMarketplace = 159, kTextTradingPost = 160,
              kTextUnits = 161, kTextUnit = 162, kTextAccepted = 163, kTextInstructions = 164, kTextNotAvailable = 165,
              kTextGiveFormat = 166, kTextGiveMore = 167, kTextGiveInstructions = 168, kTextAvailable = 169,
              kTextPlayers = 170, kTextPlayerFormat = 198, kTextArtifactForResource = 268,
              kTextResourceForArtifact = 269, kTextCreatureForResource = 270, kTextKingdomResources = 271,
              kTextHeroArtifacts = 272, kTextHeroCreatures = 273, kTextBlackMarket = 350;
// help.txt blocks: Trade Window, Give Resource Window, Buy / Sell Artifact Window, Sell Creature Window.
constexpr int kHelpTrade = 17, kHelpGive = 18, kHelpBuy = 19, kHelpSellArtifact = 20, kHelpSellCreature = 21;
constexpr int kObjFreelancersGuild = 213;  // objnames.txt
constexpr int kTower = 2, kDungeon = 5, kStronghold = 6, kArtifactMerchants = 17, kFreelancersGuild = 21;
// g_resourceValueWidgetY 0x68c4a0, g_creatureRowY 0x68c4c0.
constexpr int kResourceValueY[7] = {230, 230, 230, 309, 309, 309, 388};
constexpr int kCreatureRowY[7] = {191, 191, 191, 289, 289, 289, 387};
// Widget ids of the columns.
constexpr int kLeftIcons = 0x15, kLeftValues = 0x23, kRightIcons = 0x2a, kRightValues = 0x4d, kCrests = 0x31,
              kRecipients = 0x46, kForSale = 0x38, kHeroArtifacts = 0x54, kBackpackIcons = 0x66,
              kArtifactSlots = 0x6b, kLeftArrow = 0x82, kRightArrow = 0x83, kArmyIcons = 0x84, kArmySlots = 0x8b,
              kBuyArtifactIcon = 8, kSellArtifactIcon = 9, kSellCreatureIcon = 10, kBuyArtifactTab3 = 0x13;
constexpr int kArtifactNone = -1;
// The resource columns' x: the left icons (kColX in the constructors), values and cells; the right icons.
constexpr int kLeftTextX[7] = {41, 124, 207, 41, 124, 207, 124}, kLeftCellX[7] = {37, 120, 203, 37, 120, 203, 120};
constexpr int kRightIconX[7] = {346, 429, 512, 346, 429, 512, 429};

std::string Fmt(const char* f, ...) {
    char buf[1024];
    va_list a;
    va_start(a, f);
    std::vsnprintf(buf, sizeof buf, f ? f : "", a);
    va_end(a);
    return buf;
}

std::string Num(int v) { return std::to_string(v); }

}  // namespace

// ---- the shared parts ----

MarketWindow::MarketWindow(ScreenWorld& w, town::Market& market, const town::MarketWorld& world2)
    : AdvPopup(w, 0x64, 3, 601, 593, 0x12), m(market), mw(world2) {}

void MarketWindow::On(int id) {
    BroadcastMessage(kMsgWidget, kCmdSetStatus, id, kStActive | kStDrawn);
    BroadcastMessage(kMsgWidget, kCmdClearStatus, id, kStDimmedNoDraw);
}
void MarketWindow::Off(int id) { BroadcastMessage(kMsgWidget, kCmdClearStatus, id, kStDimmedNoDraw | kStActive | kStDrawn); }
void MarketWindow::Disabled(int id) { BroadcastMessage(kMsgWidget, kCmdSetStatus, id, kStDimmedNoDraw); }

void MarketWindow::SetText(int id, const std::string& text) {
    world.G(text);
    Message msg;
    msg.id = kMsgWidget;
    msg.codeX = kCmdSetText;
    msg.codeY = id;
    msg.text = text.c_str();
    BroadcastMessage(msg);
}

void MarketWindow::SetRolloverText(int codeY) {
    SetText(kStatusText, Rollover(codeY));
    DrawWindow(false, kStatusBorder, kStatusText);
    ui.wm->UpdateScreen(x + 8, y + 0x238, 0x249, 0x12);
}

void MarketWindow::Hover(Message& msg) {
    ui.wm->ConvertToHover(msg);
    if (msg.codeY != lastHover) {
        lastHover = msg.codeY;
        SetRolloverText(msg.codeY);
    }
}

void MarketWindow::Tab(int window) {
    ui.wm->dialogReturn = window;
    m.left = -1;
    m.selected = -1;
    m.leftDenominated = 0;
}

map::PlayerState& MarketWindow::Player() const { return world.game->players[size_t(mw.currentPlayer)]; }

game::HeroState* MarketWindow::Hero() const {
    if (m.hero < 0 || size_t(m.hero) >= world.game->heroes.size()) return nullptr;
    return &world.game->heroes[size_t(m.hero)];
}

const char* MarketWindow::ResourceName(int r) const { return TextLine(world.db->texts, game::TextFileId::ResourceNames, r); }

namespace {

// The title of the resource windows by the source (none for the others: g_text as it was).
void SourceTitle(const ScreenWorld& w, int source, std::string& text) {
    if (source == town::kMarketplace)
        text = w.General(kTextMarketplace);
    else if (source == town::kTradingPost)
        text = w.General(kTextTradingPost);
    else if (source == town::kFreelancerOnMap)
        text = TextLine(w.db->texts, game::TextFileId::AdvObjNames, kObjFreelancersGuild);
}

const char* ArtifactName(const ScreenWorld& w, int id, bool& bad) {
    const auto& a = *w.heroTables->artifacts;
    if (id < 0 || size_t(id) >= a.size()) {
        bad = true;
        return "";
    }
    return a[size_t(id)].name.c_str();
}

}  // namespace

// ---- TTradeResourceWindow ----

namespace {
void TradeSlider(int state, Window* parent) {
    TradeResourceWindow* w = static_cast<TradeResourceWindow*>(parent);
    town::Slider(w->m, state);
    w->Update(true);
}
}  // namespace

// TTradeResourceWindow::TTradeResourceWindow GOG 0x5df5f0
TradeResourceWindow::TradeResourceWindow(ScreenWorld& w, town::Market& market, const town::MarketWorld& world2)
    : MarketWindow(w, market, world2) {
    Ui& u = *w.ui;
    auto text = [&](int x0, int y0, int wd, int h, const char* font, int color, int id, uint32_t justify) {
        Own(std::make_unique<TextWidget>(u, x0, y0, wd, h, nullptr, font, color, id, justify, 0, kTextKind));
    };
    auto icon = [&](int x0, int y0, int wd, int h, int id, const char* def, int frame) {
        Own(std::make_unique<IconWidget>(u, x0, y0, wd, h, id, def, frame, 0, false, 0, 0x10));
    };
    auto button = [&](int x0, int y0, int id, const char* def) {
        Own(std::make_unique<Button>(u, x0, y0, 64, 32, id, def, 0, 1, false, 0, kButtonStyle));
    };
    auto border = [&](int x0, int y0, int wd, int h, int id, const char* pcx) {
        Own(std::make_unique<BitmapBorder>(u, x0, y0, wd, h, id, pcx, kPictureBorder));
    };
    border(0, 0, width, height, 0, "TPMrkReS.pcx");
    text(0, 15, width, 30, "bigfont.fnt", 7, kTitle, 1);
    text(319, 47, 250, 77, "smalfont.fnt", 1, kOffer, 5);
    icon(141, 457, 32, 32, kLeftIcon, "resource.def", 0);
    icon(429, 457, 32, 32, kRightIcon, "resource.def", 0);
    text(124, 497, 66, 20, "smalfont.fnt", 1, kLeftAmount, 1);
    text(411, 497, 66, 20, "smalfont.fnt", 1, kRightAmount, 1);
    text(28, 140, 257, 20, "smalfont.fnt", 1, kLeftCaption, 1);
    text(317, 139, 257, 20, "smalfont.fnt", 1, kRightCaption, 1);
    button(306, 520, kDeal, "TPMrkB.def");
    button(18, 521, kTabGive, "TPMrkBu1.def");
    button(18, 451, kTabBuyArtifact, "TPMrkBu2.def");
    button(515, 451, kTabSellCreature, "TPMrkBu4.def");
    button(228, 520, kMaximum, "TPMrkBu6.def");
    static const int kColX[7] = {58, 141, 223, 58, 141, 223, 141}, kColY[7] = {190, 190, 190, 269, 269, 269, 348};
    for (int i = 0; i < 7; ++i) icon(kColX[i], kColY[i], 32, 32, kLeftIcons + i, "resource.def", i);
    for (int i = 0; i < 7; ++i) text(kLeftTextX[i], kColY[i] + 40, 66, 20, "smalfont.fnt", 1, kLeftValues + i, 1);
    for (int i = 0; i < 7; ++i) border(kLeftCellX[i], kColY[i] - 10, 74, 70, kSell0 + i, "TPMrkSe1.pcx");
    for (int i = 0; i < 7; ++i) icon(kRightIconX[i], kColY[i], 32, 32, kRightIcons + i, "resource.def", i);
    for (int i = 0; i < 7; ++i) text(kRightIconX[i] - 18, kColY[i] + 40, 66, 20, "smalfont.fnt", 1, kRightValues + i, 1);
    for (int i = 0; i < 7; ++i) border(kRightIconX[i] - 21, kColY[i] - 10, 74, 70, kBuy0 + i, "TPMrkSe1.pcx");
    slider = Own(std::make_unique<Slider>(u, 231, 490, 137, 16, kSlider, 11, &TradeSlider, Slider::kBrown, 0, false));
    border(8, 568, 585, 18, kStatusBorder, "StatBar.pcx");
    text(8, 568, 585, 18, "smalfont.fnt", 1, kStatusText, 1);
    Button* ok = Own(std::make_unique<Button>(u, 515, 520, 64, 32, kCommand, "iOk6432.def", 0, 1, true, 28, kButtonStyle));
    ok->SetHotkey(1);
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

// TTradeResourceWindow::update GOG 0x5ea6e0
void TradeResourceWindow::Update(bool update) {
    const bool trade = m.selected != -1 && m.left != -1 && m.selected != m.left;
    std::string text;
    if (trade) {
        const int qtyLeft = m.ratioInverted ? m.giveQuantity : 1, qtyRight = m.ratioInverted ? 1 : m.giveQuantity;
        text = Fmt(world.General(kTextOfferFormat), qtyLeft, world.General(qtyLeft > 1 ? kTextUnits : kTextUnit),
                   ResourceName(m.left), qtyRight, world.General(qtyRight > 1 ? kTextUnits : kTextUnit),
                   ResourceName(m.selected));
    } else {
        text = Fmt(world.General(m.leftDenominated ? kTextAccepted : kTextInstructions));
    }
    SetText(kOffer, text);
    SourceTitle(world, m.source, text);
    SetText(kTitle, text);
    SetText(kLeftCaption, Fmt(world.General(kTextKingdomResources)));
    SetText(kRightCaption, world.General(kTextAvailable));
    if (trade) {
        On(kDeal);
        On(kMaximum);
        On(kLeftIcon);
        On(kLeftAmount);
        On(kRightIcon);
        On(kRightAmount);
        slider->Enable(true);
    } else {
        Disabled(kDeal);
        Disabled(kMaximum);
        Off(kRightIcon);
        Off(kLeftAmount);
        Off(kLeftIcon);
        Off(kRightAmount);
        slider->SetState(0);
        Disabled(kSlider);
    }
    const game::TownState* t = nullptr;
    const bool fromTown = m.source != town::kTradingPost && m.hero != -1 && m.source != town::kFreelancerOnMap;
    if (fromTown) t = &world.Town();
    if (!fromTown || (t->type != kTower && t->type != kDungeon) || !game::IsBuildingBuilt(*t, kArtifactMerchants, false))
        Off(18);
    else
        On(18);
    if (!fromTown || t->type != kStronghold || !game::IsBuildingBuilt(*t, kFreelancersGuild, false))
        Off(20);
    else
        On(20);
    for (int side = 0; side < 2; ++side) {
        if (trade) {
            if (side == 0) {
                BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kLeftIcon, m.selected);
                SetText(kLeftAmount, Num(m.ratioInverted ? m.rightAmount : m.rightAmount * m.giveQuantity));
            } else {
                BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kRightIcon, m.left);
                SetText(kRightAmount, Num(m.ratioInverted ? m.rightAmount * m.giveQuantity : m.rightAmount));
            }
        }
        for (int i = 0; i < 7; ++i) {
            if (side == 0) {
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kLeftIcons + i, kStActive | kStDrawn);
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kSell0 + i, kStActive | kStDrawn);
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kLeftValues + i, 6);
                SetText(kLeftValues + i, Num(Player().resources[size_t(i)]));
                BroadcastMessage(kMsgWidget, kCmdSetY, kLeftValues + i, kResourceValueY[i]);
                BroadcastMessage(kMsgWidget, m.selected == i ? kCmdSetStatus : kCmdClearStatus, kSell0 + i, kStDrawn);
            } else {
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kRightIcons + i, kStActive | kStDrawn);
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kBuy0 + i, kStActive | kStDrawn);
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kRightValues + i, 6);
                if (m.selected != -1) {
                    if (m.selected == i) {
                        text = Fmt(world.General(kTextNotAvailable));
                    } else {
                        town::Market rate = m;
                        rate.left = -1;
                        if (town::TradeSelectBuy(rate, mw, i) != 0) {
                            world.Refuse(__LINE__);
                            return;
                        }
                        text = rate.ratioInverted || rate.giveQuantity == 1 ? Num(rate.giveQuantity)
                                                                            : "1/" + Num(rate.giveQuantity);
                    }
                } else {
                    text.clear();
                }
                SetText(kRightValues + i, text);
                BroadcastMessage(kMsgWidget, m.left == i ? kCmdSetStatus : kCmdClearStatus, kBuy0 + i, kStDrawn);
            }
        }
    }
    if (update) DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

// TTradeResourceWindow::windowHandler GOG 0x5ecfe0
int TradeResourceWindow::WindowHandler(Message& msg) {
    const int r = AdvPopup::WindowHandler(msg);
    if (r) return r;
    if (msg.id == kMsgMouseMove) {
        Hover(msg);
        return 1;
    }
    if (msg.id != kMsgWidget) return 1;
    bool exit = false;
    if (msg.codeX == kEvDeselect) {
        switch (msg.codeY) {
        case kDeal:
            if (m.rightAmount == 0) return 1;
            if (town::TradeExecute(m, mw) != 0) {
                world.Refuse(__LINE__);
                return 1;
            }
            break;
        case kMaximum:
            town::TradeMaximum(m);
            slider->SetState(m.maxTradeUnits);
            break;
        case kTabGive:
        case kTabBuyArtifact:
        case kTabSellCreature:
            Tab(msg.codeY - kTab0);
            exit = true;
            break;
        default:
            return 1;
        }
    } else if (msg.codeX == kEvSelect) {
        if (msg.codeY >= kSell0 && msg.codeY < kSell0 + game::kResourceCount) {
            const int r2 = msg.codeY - kSell0;
            if (r2 == m.selected) return 1;
            if (town::TradeSelectSell(m, mw, r2) != 0) {
                world.Refuse(__LINE__);
                return 1;
            }
            if (m.left != -1) slider->SetResolution(m.maxTradeUnits + 1);
        } else if (msg.codeY >= kBuy0 && msg.codeY < kBuy0 + game::kResourceCount) {
            const int r2 = msg.codeY - kBuy0;
            if (r2 == m.left) return 1;
            if (town::TradeSelectBuy(m, mw, r2) != 0) {
                world.Refuse(__LINE__);
                return 1;
            }
            if (m.selected != -1) slider->SetResolution(m.maxTradeUnits + 1);
        } else {
            return 1;
        }
    } else {
        return 1;
    }
    Update(true);
    if (exit) {
        msg.codeX = msg.codeY = kEvEndDialog;
        return 2;
    }
    return 1;
}

std::string TradeResourceWindow::Rollover(int codeY) {
    const game::GameTexts& t = world.db->texts;
    switch (codeY) {
    case kDeal: return HelpText(t, kHelpTrade, 0, false);
    case kMaximum: return HelpText(t, kHelpTrade, 1, false);
    case kTabGive: return HelpText(t, kHelpTrade, 2, false);
    case kTabBuyArtifact: return HelpText(t, kHelpTrade, 3, false);
    case kTabSellCreature: return HelpText(t, kHelpTrade, 4, false);
    case kCommand: return HelpText(t, kHelpTrade, 5, false);
    }
    if (codeY >= kSell0 && codeY < kSell0 + game::kResourceCount) return ResourceName(codeY - kSell0);
    if (codeY >= kBuy0 && codeY < kBuy0 + game::kResourceCount) return ResourceName(codeY - kBuy0);
    return "";
}

// ---- TGiveResourceWindow ----

namespace {
void GiveSlider(int state, Window* parent) {
    GiveResourceWindow* w = static_cast<GiveResourceWindow*>(parent);
    town::Slider(w->m, state);
    w->Update(true);
}
}  // namespace

// TGiveResourceWindow::TGiveResourceWindow GOG 0x5e16c0
GiveResourceWindow::GiveResourceWindow(ScreenWorld& w, town::Market& market, const town::MarketWorld& world2)
    : MarketWindow(w, market, world2) {
    Ui& u = *w.ui;
    auto text = [&](int x0, int y0, int wd, int h, const char* font, int color, int id, uint32_t justify) {
        Own(std::make_unique<TextWidget>(u, x0, y0, wd, h, nullptr, font, color, id, justify, 0, kTextKind));
    };
    auto icon = [&](int x0, int y0, int wd, int h, int id, const char* def, int frame) {
        Own(std::make_unique<IconWidget>(u, x0, y0, wd, h, id, def, frame, 0, false, 0, 0x10));
    };
    auto button = [&](int x0, int y0, int id, const char* def) {
        Own(std::make_unique<Button>(u, x0, y0, 64, 32, id, def, 0, 1, false, 0, kButtonStyle));
    };
    auto border = [&](int x0, int y0, int wd, int h, int id, const char* pcx) {
        Own(std::make_unique<BitmapBorder>(u, x0, y0, wd, h, id, pcx, kPictureBorder));
    };
    border(0, 0, width, height, 0, "TPMrkPtS.pcx");
    text(0, 15, width, 30, "bigfont.fnt", 7, kTitle, 1);
    text(33, 47, 250, 77, "smalfont.fnt", 1, kOffer, 5);
    icon(141, 457, 32, 32, kLeftIcon, "resource.def", 0);
    icon(416, 451, 58, 64, 13, "crest58.def", 0);
    text(124, 497, 66, 20, "smalfont.fnt", 1, kLeftAmount, 1);
    text(411, 517, 66, 20, "smalfont.fnt", 1, kRightAmount, 1);
    text(28, 140, 257, 20, "smalfont.fnt", 1, kLeftCaption, 1);
    text(317, 48, 257, 20, "smalfont.fnt", 1, kRightCaption, 1);
    button(306, 520, kDeal, "TPMrkB.def");
    button(515, 451, kTabTrade, "TPMrkBu5.def");
    button(18, 451, kTabBuyArtifact, "TPMrkBu2.def");
    button(228, 520, kMaximum, "TPMrkBu6.def");
    static const int kColX[7] = {58, 141, 223, 58, 141, 223, 141}, kColY[7] = {190, 190, 190, 269, 269, 269, 348};
    for (int i = 0; i < 7; ++i) icon(kColX[i], kColY[i], 32, 32, kLeftIcons + i, "resource.def", i);
    for (int i = 0; i < 7; ++i) text(kLeftTextX[i], kColY[i] + 40, 66, 20, "smalfont.fnt", 1, kLeftValues + i, 1);
    for (int i = 0; i < 7; ++i) border(kLeftCellX[i], kColY[i] - 10, 74, 70, kSell0 + i, "TPMrkSe1.pcx");
    static const int kCrestX[7] = {333, 416, 499, 333, 416, 499, 416}, kCrestY[7] = {84, 84, 84, 202, 202, 202, 320};
    for (int i = 0; i < kRecipientCount; ++i) icon(kCrestX[i], kCrestY[i], 58, 64, kCrests + i, "crest58.def", i);
    static const int kNameY[7] = {151, 151, 151, 269, 269, 269, 387};
    for (int i = 0; i < 7; ++i) text(kCrestX[i] - 5, kNameY[i], 66, 20, "smalfont.fnt", 1, kRightValues + i, 1);
    for (int i = 0; i < kRecipientCount; ++i) border(kCrestX[i] - 7, kCrestY[i] - 3, 72, 91, kRecipients + i, "TPMrkSe2.pcx");
    slider = Own(std::make_unique<Slider>(u, 231, 490, 137, 16, kSlider, 11, &GiveSlider, Slider::kBrown, 0, false));
    border(8, 568, 585, 18, kStatusBorder, "StatBar.pcx");
    text(8, 568, 585, 18, "smalfont.fnt", 1, kStatusText, 1);
    Button* ok = Own(std::make_unique<Button>(u, 515, 520, 64, 32, kCommand, "iOk6432.def", 0, 1, true, 28, kButtonStyle));
    ok->SetHotkey(1);
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

// TGiveResourceWindow::update GOG 0x5eaf50
void GiveResourceWindow::Update(bool update) {
    const bool both = m.selected != -1 && m.left != -1;
    const game::GameTexts& tx = world.db->texts;
    auto color = [&](int slot) { return TextLine(tx, game::TextFileId::PlayerColors, m.recipients[size_t(slot)]); };
    std::string text;
    if (both)
        text = Fmt(world.General(kTextGiveFormat), ResourceName(m.selected), color(m.left));
    else
        text = Fmt(world.General(m.leftDenominated ? kTextGiveMore : kTextGiveInstructions));
    SetText(kOffer, text);
    SourceTitle(world, m.source, text);
    SetText(kTitle, text);
    SetText(kLeftCaption, Fmt(world.General(kTextKingdomResources)));
    SetText(kRightCaption, world.General(kTextPlayers));
    if (both) {
        On(kDeal);
        On(kLeftAmount);
        On(kRightAmount);
        On(kMaximum);
        On(kLeftIcon);
        On(13);
        slider->Enable(true);
    } else {
        Disabled(kDeal);
        Off(kLeftAmount);
        Off(kRightAmount);
        Disabled(kMaximum);
        Off(kLeftIcon);
        Off(13);
        slider->SetState(0);
        Disabled(kSlider);
    }
    const bool fromTown = m.source != town::kTradingPost && m.hero != -1 && m.source != town::kFreelancerOnMap;
    const game::TownState* t = fromTown ? &world.Town() : nullptr;
    if (fromTown && (t->type == kTower || t->type == kDungeon) && game::IsBuildingBuilt(*t, kArtifactMerchants, false))
        On(18);
    else
        Off(18);
    for (int side = 0; side < 2; ++side) {
        if (both) {
            if (side == 0) {
                BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kLeftIcon, m.selected);
                SetText(kLeftAmount, Num(m.ratioInverted ? m.rightAmount : m.rightAmount * m.giveQuantity));
            } else {
                BroadcastMessage(kMsgWidget, kCmdSetIconFrame, 13, m.recipients[size_t(m.left)]);
                SetText(kRightAmount, color(m.left));
            }
        }
        for (int i = 0; i < 7; ++i) {
            if (side == 0) {
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kLeftIcons + i, kStActive | kStDrawn);
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kSell0 + i, kStActive | kStDrawn);
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kLeftValues + i, 6);
                SetText(kLeftValues + i, Num(Player().resources[size_t(i)]));
                BroadcastMessage(kMsgWidget, kCmdSetY, kLeftValues + i, kResourceValueY[i]);
                BroadcastMessage(kMsgWidget, m.selected == i ? kCmdSetStatus : kCmdClearStatus, kSell0 + i, kStDrawn);
            } else {
                int codeX;
                if (i < m.recipientCount) {
                    SetText(kRightValues + i, color(i));
                    BroadcastMessage(kMsgWidget, kCmdSetStatus, kRightValues + i, 6);
                    BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kCrests + i, m.recipients[size_t(i)]);
                    BroadcastMessage(kMsgWidget, kCmdSetStatus, kCrests + i, kStActive | kStDrawn);
                    codeX = kCmdSetStatus;
                } else {
                    BroadcastMessage(kMsgWidget, kCmdClearStatus, kRightValues + i, 6);
                    BroadcastMessage(kMsgWidget, kCmdClearStatus, kCrests + i, kStActive | kStDrawn);
                    codeX = kCmdClearStatus;
                }
                BroadcastMessage(kMsgWidget, codeX, kRecipients + i, kStActive);
                BroadcastMessage(kMsgWidget, m.left == i ? kCmdSetStatus : kCmdClearStatus, kRecipients + i, kStDrawn);
            }
        }
    }
    if (update) DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

// TGiveResourceWindow::windowHandler GOG 0x5ed550
int GiveResourceWindow::WindowHandler(Message& msg) {
    const int r = AdvPopup::WindowHandler(msg);
    if (r) return r;
    bool exit = false, update = false;
    if (msg.id == kMsgWidget) {
        if (msg.codeX == kEvSelect) {
            if (msg.codeY >= kSell0 && msg.codeY < kSell0 + game::kResourceCount) {
                const int r2 = msg.codeY - kSell0;
                if (r2 != m.selected) {
                    update = true;
                    if (town::GiveSelectResource(m, mw, r2) != 0) {
                        world.Refuse(__LINE__);
                        return 1;
                    }
                    if (m.left != -1) slider->SetResolution(m.maxTradeUnits + 1);
                }
            } else if (msg.codeY >= kRecipients && msg.codeY < kRecipients + kRecipientCount) {
                const int slot = msg.codeY - kRecipients;
                if (slot != m.left) {
                    update = true;
                    if (town::GiveSelectRecipient(m, mw, slot) != 0) {
                        world.Refuse(__LINE__);
                        return 1;
                    }
                    if (m.selected != -1) slider->SetResolution(m.maxTradeUnits + 1);
                }
            }
        } else if (msg.codeX == kEvDeselect) {
            switch (msg.codeY) {
            case kDeal:
                if (m.rightAmount == 0) break;
                if (town::GiveExecute(m, mw) != 0) {
                    world.Refuse(__LINE__);
                    return 1;
                }
                update = true;
                break;
            case kMaximum:
                update = true;
                town::GiveMaximum(m);
                slider->SetState(m.maxTradeUnits);
                break;
            case kTabTrade:
            case kTabBuyArtifact:
                update = exit = true;
                Tab(msg.codeY - kTab0);
                break;
            }
        }
    } else if (msg.id == kMsgMouseMove) {
        Hover(msg);
        return 1;
    }
    if (update) Update(true);
    if (exit) {
        msg.codeX = msg.codeY = kEvEndDialog;
        return 2;
    }
    return 1;
}

std::string GiveResourceWindow::Rollover(int codeY) {
    const game::GameTexts& t = world.db->texts;
    switch (codeY) {
    case kDeal: return HelpText(t, kHelpGive, 0, false);
    case kMaximum: return HelpText(t, kHelpGive, 1, false);
    case kTabTrade: return HelpText(t, kHelpGive, 2, false);
    case kTabBuyArtifact: return HelpText(t, kHelpGive, 3, false);
    case kCommand: return HelpText(t, kHelpGive, 4, false);
    }
    if (codeY >= kSell0 && codeY < kSell0 + game::kResourceCount) return ResourceName(codeY - kSell0);
    if (codeY >= kRecipients && codeY < kRecipients + 7)
        return Fmt(world.General(kTextPlayerFormat),
                   TextLine(t, game::TextFileId::PlayerColors, m.recipients[size_t(codeY - kRecipients)]));
    return "";
}

// ---- TBuyArtifactWindow ----

// TBuyArtifactWindow::TBuyArtifactWindow GOG 0x5e3730
BuyArtifactWindow::BuyArtifactWindow(ScreenWorld& w, town::Market& market, const town::MarketWorld& world2)
    : MarketWindow(w, market, world2) {
    Ui& u = *w.ui;
    auto text = [&](int x0, int y0, int wd, int h, const char* font, int color, int id, uint32_t justify) {
        Own(std::make_unique<TextWidget>(u, x0, y0, wd, h, nullptr, font, color, id, justify, 0, kTextKind));
    };
    auto icon = [&](int x0, int y0, int wd, int h, int id, const char* def, int frame) {
        Own(std::make_unique<IconWidget>(u, x0, y0, wd, h, id, def, frame, 0, false, 0, 0x10));
    };
    auto button = [&](int x0, int y0, int id, const char* def) {
        Own(std::make_unique<Button>(u, x0, y0, 64, 32, id, def, 0, 1, false, 0, kButtonStyle));
    };
    auto border = [&](int x0, int y0, int wd, int h, int id, const char* pcx) {
        Own(std::make_unique<BitmapBorder>(u, x0, y0, wd, h, id, pcx, kPictureBorder));
    };
    border(0, 0, width, height, 0, "TPMrkAbS.pcx");
    text(0, 15, width, 30, "bigfont.fnt", 7, kTitle, 1);
    text(319, 50, 250, 77, "smalfont.fnt", 1, kOffer, 5);
    icon(141, 457, 32, 32, kLeftIcon, "resource.def", 0);
    icon(424, 448, 44, 44, kBuyArtifactIcon, "artifact.def", 0);
    text(124, 497, 66, 20, "smalfont.fnt", 1, kLeftAmount, 1);
    text(411, 497, 66, 20, "smalfont.fnt", 1, kRightAmount, 1);
    text(28, 140, 257, 20, "smalfont.fnt", 1, kLeftCaption, 1);
    text(317, 139, 257, 20, "smalfont.fnt", 1, kRightCaption, 1);
    button(268, 520, kDeal, "TPMrkB.def");
    button(515, 451, kTabTrade, "TPMrkBu5.def");
    button(18, 521, kTabGive, "TPMrkBu1.def");
    button(18, 451, kBuyArtifactTab3, "TPMrkBu3.def");
    static const int kColX[7] = {58, 141, 223, 58, 141, 223, 141}, kColY[7] = {190, 190, 190, 269, 269, 269, 348};
    for (int i = 0; i < 7; ++i) icon(kColX[i], kColY[i], 32, 32, kLeftIcons + i, "resource.def", i);
    for (int i = 0; i < 7; ++i) text(kLeftTextX[i], kColY[i] + 40, 66, 20, "smalfont.fnt", 1, kLeftValues + i, 1);
    for (int i = 0; i < 7; ++i) border(kLeftCellX[i], kColY[i] - 10, 74, 70, kSell0 + i, "TPMrkSe1.pcx");
    static const int kArtX[7] = {341, 424, 506, 341, 424, 506, 424}, kArtY[7] = {182, 182, 182, 261, 261, 261, 340};
    for (int i = 0; i < 7; ++i) icon(kArtX[i], kArtY[i], 44, 44, kForSale + i, "artifact.def", 0);
    static const int kValX[7] = {328, 411, 494, 328, 411, 494, 411};
    for (int i = 0; i < 7; ++i) text(kValX[i], kColY[i] + 40, 66, 20, "smalfont.fnt", 1, kRightValues + i, 1);
    static const int kCellX[7] = {325, 408, 491, 325, 408, 491, 408};
    for (int i = 0; i < 7; ++i) border(kCellX[i], kColY[i] - 10, 74, 70, kBuy0 + i, "TPMrkSe1.pcx");
    border(8, 568, 585, 18, kStatusBorder, "StatBar.pcx");
    text(8, 568, 585, 18, "smalfont.fnt", 1, kStatusText, 1);
    Button* ok = Own(std::make_unique<Button>(u, 515, 520, 64, 32, kCommand, "iOk6432.def", 0, 1, true, 28, kButtonStyle));
    ok->SetHotkey(1);
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

// TBuyArtifactWindow::update GOG 0x5eb6a0
void BuyArtifactWindow::Update(bool update) {
    HdPlusBefore();
    UpdateOriginal(update);
    HdPlusAfter();
}

void BuyArtifactWindow::UpdateOriginal(bool update) {
    const bool both = m.selected != -1 && m.left != -1;
    bool bad = false;
    std::string text;
    if (both) {
        const int qty = m.ratioInverted ? 1 : m.giveQuantity;
        text = Fmt(world.General(kTextArtifactForResource), ArtifactName(world, m.artifacts[m.left], bad), qty,
                   world.General(qty > 1 ? kTextUnits : kTextUnit), ResourceName(m.selected));
    } else {
        text = Fmt(world.General(m.leftDenominated ? kTextAccepted : kTextInstructions));
    }
    SetText(kOffer, text);
    if (m.source == town::kMarketplace)
        text = BuildingName(world.db->texts, kTower, kArtifactMerchants);
    else if (m.source == town::kBlackMarket)
        text = Fmt(world.General(kTextBlackMarket));
    SetText(kTitle, text);
    SetText(kLeftCaption, Fmt(world.General(kTextKingdomResources)));
    SetText(kRightCaption, world.General(kTextAvailable));
    if (!both) {
        Disabled(kDeal);
        Off(kLeftAmount);
        Off(kBuyArtifactIcon);
        Off(kRightAmount);
        Off(kLeftIcon);
    } else {
        if (m.rightAmount != 0)
            On(kDeal);
        else
            Disabled(kDeal);
        On(kLeftAmount);
        On(kLeftIcon);
        On(kBuyArtifactIcon);
        On(kRightAmount);
    }
    if (m.source == town::kBlackMarket || m.source == town::kFreelancerOnMap) {
        Off(16);
        Off(17);
        Off(kBuyArtifactTab3);
    } else {
        On(16);
        On(17);
        On(kBuyArtifactTab3);
    }
    for (int col = 0; col < 2; ++col) {
        if (both) {
            if (col == 0) {
                BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kLeftIcon, m.selected);
                SetText(kLeftAmount, Num(m.ratioInverted ? m.rightAmount : m.rightAmount * m.giveQuantity));
            } else {
                BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kBuyArtifactIcon, m.artifacts[m.left]);
                SetText(kRightAmount, Num(m.rightAmount));
            }
        }
        for (int i = 0; i < 7; ++i) {
            if (col == 0) {
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kLeftIcons + i, kStActive | kStDrawn);
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kSell0 + i, kStActive | kStDrawn);
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kLeftValues + i, 6);
                SetText(kLeftValues + i, Num(Player().resources[size_t(i)]));
                BroadcastMessage(kMsgWidget, kCmdSetY, kLeftValues + i, kResourceValueY[i]);
                BroadcastMessage(kMsgWidget, m.selected == i ? kCmdSetStatus : kCmdClearStatus, kSell0 + i, kStDrawn);
            } else {
                if (m.artifacts[i] != kArtifactNone) {
                    BroadcastMessage(kMsgWidget, kCmdSetStatus, kForSale + i, kStActive | kStDrawn);
                    BroadcastMessage(kMsgWidget, kCmdSetStatus, kRightValues + i, 6);
                    BroadcastMessage(kMsgWidget, kCmdSetStatus, kBuy0 + i, kStActive);
                    if (m.selected != -1) {
                        town::Market rate = m;
                        rate.left = -1;
                        if (town::BuySelectArtifact(rate, mw, i) != 0) {
                            world.Refuse(__LINE__);
                            return;
                        }
                        text = "1/" + Num(rate.giveQuantity);
                    } else {
                        text.clear();
                    }
                    SetText(kRightValues + i, text);
                    BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kForSale + i, m.artifacts[i]);
                } else {
                    BroadcastMessage(kMsgWidget, kCmdClearStatus, kForSale + i, kStActive | kStDrawn);
                    BroadcastMessage(kMsgWidget, kCmdClearStatus, kRightValues + i, 6);
                    BroadcastMessage(kMsgWidget, kCmdClearStatus, kBuy0 + i, kStActive);
                }
                BroadcastMessage(kMsgWidget, m.left == i ? kCmdSetStatus : kCmdClearStatus, kBuy0 + i, kStDrawn);
            }
        }
    }
    if (bad) world.Refuse(__LINE__);
    if (update) DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

// TBuyArtifactWindow::windowHandler GOG 0x5ed9e0
int BuyArtifactWindow::WindowHandler(Message& msg) {
    const int r = AdvPopup::WindowHandler(msg);
    if (r) return r;
    if (msg.id == kMsgMouseMove) {
        Hover(msg);
        return 1;
    }
    if (msg.id != kMsgWidget) return 1;
    bool exit = false;
    if (msg.codeX == kEvDeselect) {
        switch (msg.codeY) {
        case kDeal:
            if (m.rightAmount == 0) return 1;
            if (town::BuyExecute(m, mw) != 0) {
                world.Refuse(__LINE__);
                return 1;
            }
            break;
        case kTabTrade:
        case kTabGive:
        case kBuyArtifactTab3:
            Tab(msg.codeY - kTab0);
            exit = true;
            break;
        default:
            return 1;
        }
    } else if (msg.codeX == kEvSelect) {
        if (msg.codeY >= kSell0 && msg.codeY < kSell0 + game::kResourceCount) {
            const int r2 = msg.codeY - kSell0;
            if (r2 == m.selected) return 1;
            if (town::BuySelectResource(m, mw, r2) != 0) {
                world.Refuse(__LINE__);
                return 1;
            }
        } else if (msg.codeY >= kBuy0 && msg.codeY < kBuy0 + game::kResourceCount) {
            const int slot = msg.codeY - kBuy0;
            if (slot == m.left) return 1;
            if (town::BuySelectArtifact(m, mw, slot) != 0) {
                world.Refuse(__LINE__);
                return 1;
            }
        } else {
            return 1;
        }
    } else if (msg.codeX == kEvRightSelect) {
        if (msg.codeY < kBuy0 || msg.codeY >= kBuy0 + game::kResourceCount) return 1;
        ViewArtifact(world, {m.artifacts[msg.codeY - kBuy0], -1}, true);
        return 1;
    } else {
        return 1;
    }
    Update(true);
    if (exit) {
        msg.codeX = msg.codeY = kEvEndDialog;
        return 2;
    }
    return 1;
}

std::string BuyArtifactWindow::Rollover(int codeY) {
    const game::GameTexts& t = world.db->texts;
    switch (codeY) {
    case kDeal: return HelpText(t, kHelpBuy, 0, false);
    case kTabTrade: return HelpText(t, kHelpBuy, 1, false);
    case kTabGive: return HelpText(t, kHelpBuy, 2, false);
    case kBuyArtifactTab3: return HelpText(t, kHelpBuy, 3, false);
    case kCommand: return HelpText(t, kHelpBuy, 4, false);
    }
    if (codeY >= kSell0 && codeY < kSell0 + game::kResourceCount) return ResourceName(codeY - kSell0);
    if (codeY >= kBuy0 && codeY < kBuy0 + 7) {
        const int a = m.artifacts[codeY - kBuy0];
        if (a == kArtifactNone) return "";
        bool bad = false;
        std::string name = ArtifactName(world, a, bad);
        if (bad) world.Refuse(__LINE__);
        return name;
    }
    return "";
}

// ---- TSellArtifactWindow ----

// TSellArtifactWindow::TSellArtifactWindow GOG 0x5e5730
SellArtifactWindow::SellArtifactWindow(ScreenWorld& w, town::Market& market, const town::MarketWorld& world2)
    : MarketWindow(w, market, world2) {
    Ui& u = *w.ui;
    auto text = [&](int x0, int y0, int wd, int h, const char* font, int color, int id, uint32_t justify) {
        Own(std::make_unique<TextWidget>(u, x0, y0, wd, h, nullptr, font, color, id, justify, 0, kTextKind));
    };
    auto icon = [&](int x0, int y0, int wd, int h, int id, const char* def, int frame) {
        Own(std::make_unique<IconWidget>(u, x0, y0, wd, h, id, def, frame, 0, false, 0, 0x10));
    };
    auto button = [&](int x0, int y0, int id, const char* def) {
        Own(std::make_unique<Button>(u, x0, y0, 64, 32, id, def, 0, 1, false, 0, kButtonStyle));
    };
    auto border = [&](int x0, int y0, int wd, int h, int id, const char* pcx) {
        Own(std::make_unique<BitmapBorder>(u, x0, y0, wd, h, id, pcx, kPictureBorder));
    };
    border(0, 0, width, height, 0, "TPMrkAsS.pcx");
    text(0, 15, width, 30, "bigfont.fnt", 7, kTitle, 1);
    text(319, 50, 250, 77, "smalfont.fnt", 1, kOffer, 5);
    icon(429, 480, 32, 32, kRightIcon, "resource.def", 0);
    icon(135, 469, 44, 44, kSellArtifactIcon, "artifact.def", 0);
    text(124, 519, 66, 20, "smalfont.fnt", 1, kLeftAmount, 1);
    text(411, 520, 66, 20, "smalfont.fnt", 1, kRightAmount, 1);
    text(28, 48, 257, 20, "smalfont.fnt", 1, kLeftCaption, 1);
    text(317, 139, 257, 20, "smalfont.fnt", 1, kRightCaption, 1);
    button(268, 520, kDeal, "TPMrkB.def");
    button(515, 471, kTabTrade, "TPMrkBu5.def");
    button(18, 521, kTabGive, "TPMrkBu1.def");
    button(18, 471, kTabBuyArtifact, "TPMrkBu2.def");
    static const int kColX[7] = {346, 429, 512, 346, 429, 512, 429}, kColY[7] = {190, 190, 190, 269, 269, 269, 348};
    for (int i = 0; i < 7; ++i) icon(kColX[i], kColY[i], 32, 32, kRightIcons + i, "resource.def", i);
    for (int i = 0; i < 7; ++i) text(kColX[i] - 18, kColY[i] + 40, 66, 20, "smalfont.fnt", 1, kRightValues + i, 1);
    for (int i = 0; i < 7; ++i) border(kColX[i] - 21, kColY[i] - 10, 74, 70, kBuy0 + i, "TPMrkSe1.pcx");
    // The worn slots 0..17, then the backpack's five.
    static const int kSlotX[23] = {148, 207, 148, 22, 201, 148, 70, 249, 154, 22, 38, 54,
                                   70,  203, 249, 249, 249, 249, 42, 88, 134, 180, 226};
    static const int kSlotY[23] = {76,  288, 126, 115, 230, 177, 115, 230, 341, 189, 239, 290,
                                   341, 76,  76,  122, 168, 357, 411, 411, 411, 411, 411};
    for (int i = 0; i < 23; ++i) icon(kSlotX[i], kSlotY[i], 44, 44, kHeroArtifacts + i, "artifact.def", 0);
    Own(std::make_unique<Button>(u, 18, 410, 22, 46, kLeftArrow, "hsbtns3.def", 0, 1, false, 75, kButtonStyle));
    Own(std::make_unique<Button>(u, 271, 410, 22, 46, kRightArrow, "hsbtns5.def", 0, 1, false, 77, kButtonStyle));
    for (int i = 0; i < 23; ++i) border(kSlotX[i] - 2, kSlotY[i] - 2, 48, 48, kArtifactSlots + i, "TPMrkSe3.pcx");
    border(8, 568, 585, 18, kStatusBorder, "StatBar.pcx");
    text(8, 568, 585, 18, "smalfont.fnt", 1, kStatusText, 1);
    Button* ok = Own(std::make_unique<Button>(u, 515, 520, 64, 32, kCommand, "iOk6432.def", 0, 1, true, 28, kButtonStyle));
    ok->SetHotkey(1);
    for (Widget* wd : widgets) AddWidget(wd, -1); HdMakeWidgets();
}

game::HeroArtifact SellArtifactWindow::SlotArtifact(int slot) const {
    const game::HeroState& h = *Hero();
    if (slot < 18) return h.bodyArtifacts[slot];
    const int n = int8_t(h.backpackCount);  // Inlined here: hero::getNumberInBackpack GOG 0x4d90c0
    if (n < 6) return h.backpack[slot - 18];
    return h.backpack[(m.backpackStart + slot - 18) % n];
}

// HD_SOD 0x0103a410 (HiHook 0x5ff3a0, for the four calls 0x5eaaa0, 0x5ec6b1, 0x5ee5e6, 0x5ee723 of this window): the
// frame of a scroll for a backpack icon or the icon of the chosen artifact shows the spell instead, and the message is
// not sent; any other artifact gives the icon artifact.def back first. HD counts at least the five shown cells where
// the original takes the backpack's count.
void SellArtifactWindow::SetArtifactFrame(Message& msg) {
    const int id = msg.codeY;
    const bool cell = id >= kBackpackIcons && id < kBackpackIcons + kBackpackShown;
    if (!mod::Current().hd.spellScroll || msg.codeX != kCmdSetIconFrame || (!cell && id != kSellArtifactIcon)) {
        BroadcastMessage(msg);
        return;
    }
    auto* icon = static_cast<IconWidget*>(GetWidget(id));
    if (msg.extra != kHdSpellScroll) {
        HdHideSpellScroll(icon);
        BroadcastMessage(msg);
        return;
    }
    const game::HeroState& h = *Hero();
    const auto shown = [&](int at) {
        at = (m.backpackStart + at) % std::max(kBackpackShown, int(uint8_t(h.backpackCount)));
        if (at < game::kBackpackSize) return h.backpack[at].extra;
        world.Refuse(__LINE__);  // a hacked count: HD reads past the backpack
        return 0;
    };
    HdShowSpellScroll(icon, cell                   ? shown(id - kBackpackIcons)
                            : m.selected >= kWorn ? shown(m.selected - kWorn)
                                                   : h.bodyArtifacts[m.selected].extra);
}

void SellArtifactWindow::SetArtifactFrame(int id, int artifact) {
    Message msg;
    msg.id = kMsgWidget;
    msg.codeX = kCmdSetIconFrame;
    msg.codeY = id;
    msg.extra = artifact;
    SetArtifactFrame(msg);
}

void SellArtifactWindow::UpdateSlotWidget(Message& msg, int slot) {
    if (!mod::Current().hd.spellScroll) return UpdateSlotWidgetOriginal(msg, slot);
    // HD_SOD 0x0103a370 (HiHook 0x5ea9d0): artifact.def back, the original, then a worn scroll's spell.
    auto* icon = static_cast<IconWidget*>(GetWidget(slot + kHeroArtifacts));
    HdHideSpellScroll(icon);
    UpdateSlotWidgetOriginal(msg, slot);
    if (slot < kWorn && Hero()->bodyArtifacts[slot].id == kHdSpellScroll)
        HdShowSpellScroll(icon, Hero()->bodyArtifacts[slot].extra);
}

// TSellArtifactWindow::updateSellArtifactWidget GOG 0x5ea5d0
void SellArtifactWindow::UpdateSlotWidgetOriginal(Message& msg, int slot) {
    const game::HeroArtifact art = SlotArtifact(slot);
    if (art.id == kArtifactNone) {
        msg.codeY = slot + kHeroArtifacts;
    } else {
        msg.codeX = kCmdSetStatus;
        msg.extra = kStActive;
        BroadcastMessage(msg);
        msg.codeX = kCmdSetStatus;
        msg.codeY = slot + kHeroArtifacts;
        msg.extra = kStActive | kStDrawn;
        BroadcastMessage(msg);
        msg.codeX = kCmdSetIconFrame;
        msg.extra = art.id;
    }
    SetArtifactFrame(msg);
    msg.codeX = m.selected == slot ? kCmdSetStatus : kCmdClearStatus;
    msg.extra = kStDrawn;
    msg.codeY = slot + kArtifactSlots;
}

void SellArtifactWindow::UpdateMarketBackpack() {
    const game::HeroState& h = *Hero();
    const int n = int8_t(h.backpackCount);
    for (int k = 0; k < 5 && k < n; ++k)
        SetArtifactFrame(kBackpackIcons + k, h.backpack[(m.backpackStart + k) % n].id);
}

// TSellArtifactWindow::update GOG 0x5ebe80
void SellArtifactWindow::UpdateOriginal(bool update) {
    const game::HeroState* h = Hero();
    if (!h) {
        world.Refuse(__LINE__);
        return;
    }
    const bool both = m.selected != -1 && m.left != -1;
    bool bad = false;
    auto selectedArtifact = [&] {
        if (m.selected < 18) return h->bodyArtifacts[m.selected].id;
        const int n = int8_t(h->backpackCount);
        if (n <= 0) {
            bad = true;
            return -1;
        }
        return h->backpack[(m.backpackStart + m.selected - 18) % n].id;
    };
    std::string text;
    if (both) {
        const int qty = m.ratioInverted ? m.giveQuantity : 1;
        text = Fmt(world.General(kTextResourceForArtifact), qty, world.General(qty > 1 ? kTextUnits : kTextUnit),
                   ResourceName(m.left), ArtifactName(world, selectedArtifact(), bad));
    } else {
        text = Fmt(world.General(m.leftDenominated ? kTextAccepted : kTextInstructions));
    }
    SetText(kOffer, text);
    SetText(kTitle, BuildingName(world.db->texts, kTower, kArtifactMerchants));
    SetText(kLeftCaption, Fmt(world.General(kTextHeroArtifacts), game::HeroNameText(*h).c_str()));
    SetText(kRightCaption, world.General(kTextAvailable));
    if (both) {
        On(kDeal);
        On(kLeftAmount);
        On(kRightIcon);
        On(kRightAmount);
        On(kSellArtifactIcon);
    } else {
        Disabled(kDeal);
        Off(kLeftAmount);
        Off(kRightIcon);
        Off(kRightAmount);
        Off(kSellArtifactIcon);
    }
    // Inlined here: hero::getNumberInBackpack GOG 0x4d90c0 (with 1: the signed count byte, int8_t(backpackCount)).
    if (int8_t(h->backpackCount) < 6) {
        Disabled(kLeftArrow);
        Disabled(kRightArrow);
    }
    for (int side = 0; side < 2; ++side) {
        if (both) {
            if (side == 0) {
                SetArtifactFrame(kSellArtifactIcon, selectedArtifact());
                SetText(kLeftAmount, Num(m.ratioInverted ? m.rightAmount : m.rightAmount * m.giveQuantity));
            } else {
                BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kRightIcon, m.left);
                SetText(kRightAmount, Num(m.ratioInverted ? m.rightAmount * m.giveQuantity : m.rightAmount));
            }
        }
        if (side == 1) {
            for (int i = 0; i < 7; ++i) {
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kRightIcons + i, kStActive | kStDrawn);
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kBuy0 + i, kStActive | kStDrawn);
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kRightValues + i, 6);
                if (m.selected != -1) {
                    town::Market rate = m;
                    rate.left = -1;
                    if (town::SellArtifactSelectResource(rate, mw, i) != 0) {
                        world.Refuse(__LINE__);
                        return;
                    }
                    text = Num(rate.giveQuantity);
                } else {
                    text.clear();
                }
                SetText(kRightValues + i, text);
                BroadcastMessage(kMsgWidget, m.left == i ? kCmdSetStatus : kCmdClearStatus, kBuy0 + i, kStDrawn);
            }
        } else {
            for (int slot = 0; slot < 23; ++slot) {
                Message msg;
                msg.id = kMsgWidget;
                msg.codeX = kCmdClearStatus;
                msg.codeY = slot + kArtifactSlots;
                msg.extra = kStActive | kStDrawn;
                BroadcastMessage(msg);
                UpdateSlotWidget(msg, slot);
                BroadcastMessage(msg);
            }
        }
    }
    if (bad) world.Refuse(__LINE__);
    if (update) DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

// TSellArtifactWindow::windowHandler GOG 0x5edf60
int SellArtifactWindow::WindowHandlerOriginal(Message& msg) {
    // Inlined here: hero::getNumberInBackpack GOG 0x4d90c0 (with 1: m_backpackCount, int8_t(h->backpackCount) below).
    const int r = AdvPopup::WindowHandler(msg);
    if (r) return r;
    game::HeroState* h = Hero();
    bool exit = false, update = false;
    if (msg.id == kMsgWidget) {
        const int slot = msg.codeY - kArtifactSlots;
        const bool artifactSlot = slot >= 0 && slot < 23;
        if (msg.codeX == kEvSelect) {
            if (msg.codeY >= kBuy0 && msg.codeY < kBuy0 + game::kResourceCount) {
                const int r2 = msg.codeY - kBuy0;
                if (r2 != m.left) {
                    update = true;
                    if (town::SellArtifactSelectResource(m, mw, r2) != 0) {
                        world.Refuse(__LINE__);
                        return 1;
                    }
                }
            } else if (artifactSlot) {
                if (slot >= 13 && slot <= 17) {
                    NormalDialogArgs a;
                    a.text = world.General(kTextCannotTrade);
                    world.host->NormalDialog(a);
                } else if (slot != m.selected) {
                    update = true;
                    const std::optional<bool> ok = town::SellArtifactSelectSlot(m, mw, slot);
                    if (!ok) {
                        world.Refuse(__LINE__);
                        return 1;
                    }
                }
            }
        } else if (msg.codeX == kEvRightSelect) {
            if (artifactSlot && slot != 17) {
                if (!h) {
                    world.Refuse(__LINE__);
                    return 1;
                }
                game::HeroArtifact art;
                if (slot < 18) {
                    art = h->bodyArtifacts[slot];
                } else {
                    const int n = int8_t(h->backpackCount);
                    if (n <= 0) {
                        world.Refuse(__LINE__);
                        return 1;
                    }
                    art = h->backpack[(m.backpackStart + slot - 18) % n];
                }
                ViewArtifact(world, art, true);
            }
        } else if (msg.codeX == kEvDeselect) {
            switch (msg.codeY) {
            case kDeal:
                if (m.rightAmount == 0) break;
                if (town::SellArtifactExecute(m, mw) != 0) {
                    world.Refuse(__LINE__);
                    return 1;
                }
                update = true;
                break;
            case kLeftArrow:
            case kRightArrow: {
                if (!h) {
                    world.Refuse(__LINE__);
                    return 1;
                }
                const int n = int8_t(h->backpackCount);
                const auto before = m.backpackStart;
                if (n > 5) {
                    m.backpackStart = uint8_t(msg.codeY == kRightArrow ? (m.backpackStart + 1) % n
                                                                       : (m.backpackStart + n - 1) % n);
                    UpdateMarketBackpack();
                }
                update = true;
                // setupNewTrade: the rates of the selection and rightAmount 1. Without both sides the original reads
                // the slot -1 (the hero's bytes before the worn artifacts) or divides by the zero market value of
                // "no resource"; what it writes is rewritten by the next selection before anything reads it.
                if (m.selected != -1 && m.left != -1) {
                    // SellArtifactArrow makes the move (done above) itself, before the rates (HD+'s are of the moved cell).
                    if (n > 5) m.backpackStart = before;
                    if (town::SellArtifactArrow(m, mw, msg.codeY == kRightArrow) != 0) {
                        world.Refuse(__LINE__);
                        return 1;
                    }
                } else if (m.selected == -1 && mod::SodSpLoaded()) {
                    town::SellArtifactNoSlot(m);
                }
                m.rightAmount = 1;
                break;
            }
            case kTabTrade:
            case kTabGive:
            case kTabBuyArtifact:
                Tab(msg.codeY - kTab0);
                exit = update = true;
                break;
            }
        }
    } else if (msg.id == kMsgMouseMove) {
        Hover(msg);
        return 1;
    }
    if (update) Update(true);
    if (exit) {
        msg.codeX = msg.codeY = kEvEndDialog;
        return 2;
    }
    return 1;
}

std::string SellArtifactWindow::Rollover(int codeY) {
    const game::GameTexts& t = world.db->texts;
    switch (codeY) {
    case kDeal: return HelpText(t, kHelpSellArtifact, 0, false);
    case kTabTrade: return HelpText(t, kHelpSellArtifact, 1, false);
    case kTabGive: return HelpText(t, kHelpSellArtifact, 2, false);
    case kTabBuyArtifact: return HelpText(t, kHelpSellArtifact, 3, false);
    case kCommand: return HelpText(t, kHelpSellArtifact, 4, false);
    }
    if (codeY >= kBuy0 && codeY < kBuy0 + game::kResourceCount) return ResourceName(codeY - kBuy0);
    const int slot = codeY - kArtifactSlots;
    if (slot >= 0 && slot < 23) {
        const game::HeroState* h = Hero();
        bool bad = !h;
        int id = -1;
        if (h) {
            if (slot < 18) {
                id = h->bodyArtifacts[slot].id;
            } else {
                // Inlined here: hero::getNumberInBackpack GOG 0x4d90c0 (with 1: the signed count byte, int8_t(backpackCount)).
                const int n = int8_t(h->backpackCount);
                if (n <= 0)
                    bad = true;
                else
                    id = h->backpack[(m.backpackStart + slot - 18) % n].id;
            }
        }
        std::string name = bad ? "" : ArtifactName(world, id, bad);
        if (bad) world.Refuse(__LINE__);
        return name;
    }
    return "";
}

// ---- TSellCreatureWindow ----

namespace {
void SellCreatureSlider(int state, Window* parent) {
    SellCreatureWindow* w = static_cast<SellCreatureWindow*>(parent);
    town::Slider(w->m, state);
    w->Update(true);
}
}  // namespace

// TSellCreatureWindow::TSellCreatureWindow GOG 0x5e7c80
SellCreatureWindow::SellCreatureWindow(ScreenWorld& w, town::Market& market, const town::MarketWorld& world2)
    : MarketWindow(w, market, world2) {
    Ui& u = *w.ui;
    auto text = [&](int x0, int y0, int wd, int h, const char* font, int color, int id, uint32_t justify) {
        Own(std::make_unique<TextWidget>(u, x0, y0, wd, h, nullptr, font, color, id, justify, 0, kTextKind));
    };
    auto icon = [&](int x0, int y0, int wd, int h, int id, const char* def, int frame) {
        Own(std::make_unique<IconWidget>(u, x0, y0, wd, h, id, def, frame, 0, false, 0, 0x10));
    };
    auto button = [&](int x0, int y0, int id, const char* def) {
        Own(std::make_unique<Button>(u, x0, y0, 64, 32, id, def, 0, 1, false, 0, kButtonStyle));
    };
    auto border = [&](int x0, int y0, int wd, int h, int id, const char* pcx) {
        Own(std::make_unique<BitmapBorder>(u, x0, y0, wd, h, id, pcx, kPictureBorder));
    };
    border(0, 0, width, height, 0, "TPMrkCrS.pcx");
    text(0, 15, width, 30, "bigfont.fnt", 7, kTitle, 1);
    text(319, 47, 250, 77, "smalfont.fnt", 1, kOffer, 5);
    icon(429, 457, 32, 32, kRightIcon, "resource.def", 0);
    icon(128, 450, 58, 64, kSellCreatureIcon, "twcrport.def", 0);
    text(124, 518, 66, 20, "smalfont.fnt", 1, kLeftAmount, 1);
    text(411, 497, 66, 20, "smalfont.fnt", 1, kRightAmount, 1);
    text(28, 93, 257, 20, "smalfont.fnt", 1, kLeftCaption, 1);
    text(317, 139, 257, 20, "smalfont.fnt", 1, kRightCaption, 1);
    button(306, 520, kDeal, "TPMrkB.def");
    button(515, 451, kTabTrade, "TPMrkBu5.def");
    button(18, 521, kTabGive, "TPMrkBu1.def");
    button(228, 520, kMaximum, "TPMrkBu6.def");
    static const int kValX[7] = {41, 124, 207, 41, 124, 207, 124}, kValY[7] = {230, 230, 230, 309, 309, 309, 388};
    for (int i = 0; i < 7; ++i) text(kValX[i], kValY[i], 66, 20, "smalfont.fnt", 1, kLeftValues + i, 1);
    static const int kColX[7] = {346, 429, 512, 346, 429, 512, 429}, kColY[7] = {190, 190, 190, 269, 269, 269, 348};
    for (int i = 0; i < 7; ++i) icon(kColX[i], kColY[i], 32, 32, kRightIcons + i, "resource.def", i);
    for (int i = 0; i < 7; ++i) text(kColX[i] - 18, kColY[i] + 40, 66, 20, "smalfont.fnt", 1, kRightValues + i, 1);
    for (int i = 0; i < 7; ++i) border(kColX[i] - 21, kColY[i] - 10, 74, 70, kBuy0 + i, "TPMrkSe1.pcx");
    static const int kArmyX[7] = {45, 128, 211, 45, 128, 211, 128}, kArmyY[7] = {123, 123, 123, 221, 221, 221, 319};
    for (int i = 0; i < game::kArmySlotCount; ++i) icon(kArmyX[i], kArmyY[i], 58, 64, kArmyIcons + i, "twcrport.def", 0);
    for (int i = 0; i < game::kArmySlotCount; ++i) border(kArmyX[i] - 7, kArmyY[i] - 3, 72, 90, kArmySlots + i, "TPMrkSe4.pcx");
    slider = Own(std::make_unique<Slider>(u, 231, 490, 137, 16, kSlider, 11, &SellCreatureSlider, Slider::kBrown, 0,
                                          false));
    border(8, 568, 585, 18, kStatusBorder, "StatBar.pcx");
    text(8, 568, 585, 18, "smalfont.fnt", 1, kStatusText, 1);
    Button* ok = Own(std::make_unique<Button>(u, 515, 520, 64, 32, kCommand, "iOk6432.def", 0, 1, true, 28, kButtonStyle));
    ok->SetHotkey(1);
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

// TSellCreatureWindow::update GOG 0x5ec550
void SellCreatureWindow::Update(bool update) {
    HdPlusBefore();
    UpdateOriginal(update);
    HdPlusAfter();
}

void SellCreatureWindow::UpdateOriginal(bool update) {
    const game::HeroState* h = Hero();
    if (!h) {
        world.Refuse(__LINE__);
        return;
    }
    const bool both = m.selected != -1 && m.left != -1;
    std::string text;
    if (both) {
        const int leftQty = m.ratioInverted ? m.giveQuantity : 1, rightQty = m.ratioInverted ? 1 : m.giveQuantity;
        text = Fmt(world.General(kTextCreatureForResource), leftQty,
                   world.General(leftQty > 1 ? kTextUnits : kTextUnit), ResourceName(m.left), rightQty,
                   ArmyName(world, h->armyTypes[m.selected], rightQty > 1 ? 2 : 1));
    } else {
        text = Fmt(world.General(m.leftDenominated ? kTextAccepted : kTextInstructions));
    }
    SetText(kOffer, text);
    SetText(kTitle, BuildingName(world.db->texts, kStronghold, kFreelancersGuild));
    SetText(kLeftCaption, Fmt(world.General(kTextHeroCreatures), game::HeroNameText(*h).c_str()));
    SetText(kRightCaption, world.General(kTextAvailable));
    if (both) {
        On(kDeal);
        On(kMaximum);
        On(kLeftAmount);
        On(kRightIcon);
        On(kRightAmount);
        On(kSellCreatureIcon);
        slider->Enable(true);
    } else {
        Disabled(kDeal);
        Disabled(kMaximum);
        Off(kLeftAmount);
        Off(kRightIcon);
        Off(kRightAmount);
        Off(kSellCreatureIcon);
        slider->SetState(0);
        Disabled(kSlider);
    }
    if (m.source == town::kFreelancerOnMap) {
        Off(16);
        Off(17);
        Off(18);
        Off(19);
    }
    for (int side = 0; side < 2; ++side) {
        if (both) {
            if (side == 0) {
                BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kSellCreatureIcon, h->armyTypes[m.selected] + 2);
                SetText(kLeftAmount, Num(m.ratioInverted ? m.rightAmount : m.rightAmount * m.giveQuantity));
            } else {
                BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kRightIcon, m.left);
                SetText(kRightAmount, Num(m.ratioInverted ? m.rightAmount * m.giveQuantity : m.rightAmount));
            }
        }
        for (int i = 0; i < 7; ++i) {
            if (side == 0) {
                BroadcastMessage(kMsgWidget, kCmdClearStatus, kArmySlots + i, kStActive | kStDrawn);
                if (h->armyCounts[i] == 0) {
                    BroadcastMessage(kMsgWidget, kCmdClearStatus, kArmyIcons + i, kStActive | kStDrawn);
                    BroadcastMessage(kMsgWidget, kCmdClearStatus, kLeftValues + i, 6);
                } else {
                    BroadcastMessage(kMsgWidget, kCmdSetStatus, kArmySlots + i, kStActive);
                    BroadcastMessage(kMsgWidget, kCmdSetStatus, kArmyIcons + i, kStActive | kStDrawn);
                    BroadcastMessage(kMsgWidget, kCmdSetStatus, kLeftValues + i, 6);
                    BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kArmyIcons + i, h->armyTypes[i] + 2);
                    SetText(kLeftValues + i, Num(h->armyCounts[i]));
                    BroadcastMessage(kMsgWidget, kCmdSetY, kLeftValues + i, kCreatureRowY[i]);
                }
                BroadcastMessage(kMsgWidget, m.selected == i ? kCmdSetStatus : kCmdClearStatus, kArmySlots + i, kStDrawn);
            } else {
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kRightIcons + i, kStActive | kStDrawn);
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kBuy0 + i, kStActive | kStDrawn);
                BroadcastMessage(kMsgWidget, kCmdSetStatus, kRightValues + i, 6);
                if (m.selected != -1) {
                    town::Market rate = m;
                    rate.left = -1;
                    // covers: TSellCreatureWindow::computeTradeRatios GOG 0x5ece80 via SellCreatureSelectResource -> SellCreatureRates
                    if (const int rc = town::SellCreatureSelectResource(rate, mw, i); rc != 0) {
                        // The original divides the stack by a rate of 0 (computeTradeRatios GOG 0x5ecf33): it faults there.
                        if (rc == town::kOriginalFaults) world.Crash(__LINE__);
                        else world.Refuse(__LINE__);
                        return;
                    }
                    text = !rate.ratioInverted && rate.giveQuantity != 1 ? "1/" + Num(rate.giveQuantity)
                                                                         : Num(rate.giveQuantity);
                } else {
                    text.clear();
                }
                SetText(kRightValues + i, text);
                BroadcastMessage(kMsgWidget, m.left == i ? kCmdSetStatus : kCmdClearStatus, kBuy0 + i, kStDrawn);
            }
        }
    }
    if (update) DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

// TSellCreatureWindow::windowHandler GOG 0x5ee890
int SellCreatureWindow::WindowHandler(Message& msg) {
    const int r = AdvPopup::WindowHandler(msg);
    if (r) return r;
    if (msg.id == kMsgMouseMove) {
        Hover(msg);
        return 1;
    }
    if (msg.id != kMsgWidget) return 1;
    bool exit = false;
    if (msg.codeX == kEvRightSelect) {
        if (msg.codeY >= kArmySlots && msg.codeY < kArmySlots + game::kArmySlotCount)
            world.host->ViewArmyOf({world.game->heroes[size_t(m.hero)].armyTypes, world.game->heroes[size_t(m.hero)].armyCounts},
                                   msg.codeY - kArmySlots, m.hero, -1, 0x77, 0x14, false, true);
        return 1;
    }
    if (msg.codeX == kEvDeselect) {
        switch (msg.codeY) {
        case kDeal:
            if (m.rightAmount == 0) return 1;
            if (town::SellCreatureExecute(m, mw) != 0) {
                world.Refuse(__LINE__);
                return 1;
            }
            break;
        case kMaximum:
            town::SellCreatureMaximum(m);
            slider->SetState(m.rightAmount);
            break;
        case kTabTrade:
        case kTabGive:
            Tab(msg.codeY - kTab0);
            exit = true;
            break;
        default:
            return 1;
        }
    } else if (msg.codeX == kEvSelect) {
        if (msg.codeY >= kBuy0 && msg.codeY < kBuy0 + game::kResourceCount) {
            const int r2 = msg.codeY - kBuy0;
            if (r2 == m.left) return 1;
            // covers: TSellCreatureWindow::computeTradeRatios GOG 0x5ece80 via SellCreatureSelectResource -> SellCreatureRates
            if (const int rc = town::SellCreatureSelectResource(m, mw, r2); rc != 0) {
                // The original divides the stack by a rate of 0 (computeTradeRatios GOG 0x5ecf33): it faults there.
                if (rc == town::kOriginalFaults) world.Crash(__LINE__);
                else world.Refuse(__LINE__);
                return 1;
            }
            if (m.selected != -1) slider->SetResolution(m.maxTradeUnits + 1);
        } else if (msg.codeY >= kArmySlots && msg.codeY < kArmySlots + game::kArmySlotCount) {
            const int slot = msg.codeY - kArmySlots;
            if (slot == m.selected) return 1;
            if (const int rc = town::SellCreatureSelectStack(m, mw, slot); rc != 0) {
                // The original divides the stack by a rate of 0 (computeTradeRatios GOG 0x5ecf33): it faults there.
                if (rc == town::kOriginalFaults) world.Crash(__LINE__);
                else world.Refuse(__LINE__);
                return 1;
            }
            if (m.left != -1) slider->SetResolution(m.maxTradeUnits + 1);
        } else {
            return 1;
        }
    } else {
        return 1;
    }
    Update(true);
    if (exit) {
        msg.codeX = msg.codeY = kEvEndDialog;
        return 2;
    }
    return 1;
}

std::string SellCreatureWindow::Rollover(int codeY) {
    const game::GameTexts& t = world.db->texts;
    switch (codeY) {
    case kDeal: return HelpText(t, kHelpSellCreature, 0, false);
    case kMaximum: return HelpText(t, kHelpSellCreature, 1, false);
    case kTabTrade: return HelpText(t, kHelpSellCreature, 2, false);
    case kTabGive: return HelpText(t, kHelpSellCreature, 3, false);
    case kCommand: return HelpText(t, kHelpSellCreature, 4, false);
    }
    if (codeY >= kBuy0 && codeY < kBuy0 + game::kResourceCount) return ResourceName(codeY - kBuy0);
    if (codeY >= kArmySlots && codeY < kArmySlots + game::kArmySlotCount) {
        const game::HeroState* h = Hero();
        if (!h) {
            world.Refuse(__LINE__);
            return "";
        }
        return Fmt(ArmyName(world, h->armyTypes[codeY - kArmySlots], 2));
    }
    return "";
}

// ---- doMarket ----

void RunMarket(ScreenWorld& world, town::Market& m, const town::MarketWorld& mw) {
    // not reproduced: memError GOG 0x4f42c0 (only when operator new returns NULL; an allocation failure throws here)
    const ScreenWorld::OwnRefusals own(world);
    world.host->SetPointer(0, 1);
    world.ui->host->ShowPointer(true);
    while (m.window != MarketWindow::kCommand) {
        std::unique_ptr<MarketWindow> w;
        switch (m.window) {
        case town::kTradeWindow: w = std::make_unique<TradeResourceWindow>(world, m, mw); break;
        case town::kGiveWindow: w = std::make_unique<GiveResourceWindow>(world, m, mw); break;
        case town::kBuyWindow: w = std::make_unique<BuyArtifactWindow>(world, m, mw); break;
        case town::kSellArtifactWindow: SellArtifactWindow::HdCompact(m, world); w = std::make_unique<SellArtifactWindow>(world, m, mw); break;
        case town::kSellCreatureWindow: w = std::make_unique<SellCreatureWindow>(world, m, mw); break;
        default: m.window = MarketWindow::kCommand; continue;
        }
        // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.localPlayer, host-supplied).
        w->BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, 0, world.localPlayer);
        town::OpenWindow(m, mw);
        w->Update(false);
        if (world.refused) return;
        w->DoModal(false);
        w.reset();
        if (world.refused) return;
        m.window = world.ui->wm->dialogReturn;
    }
}

// TSellArtifactWindow::update GOG 0x5ebe80: the original's (UpdateOriginal) with HD's own around it.
void SellArtifactWindow::Update(bool update) {
    HdPlusBefore();
    HdUpdate(update);
    HdPlusAfter();
}

// The town the town manager shows (or showed last: g_townManager outlives the screen) against the market's hero.
std::optional<bool> MarketWindow::HdOwnersHero() const {
    if (!mod::Current().hd.plus || world.townToView < 0 || size_t(world.townToView) >= world.game->towns.size()) return std::nullopt;
    const game::HeroState* h = Hero();
    if (!h) return std::nullopt;
    return int8_t(h->owner) == int8_t(world.game->towns[size_t(world.townToView)].owner);
}

void MarketWindow::HdPlusBefore() {
    if (HdOwnersHero() != true) return;
    for (int id : {int(kTabTrade), int(kTabGive)}) HdMoveWidget(GetWidget(id), false);
}

void MarketWindow::HdPlusAfter() {
    if (HdOwnersHero() != false) return;
    constexpr int kHidden = 0x1000 | kStActive | kStDrawn;
    for (int id : {int(kTabTrade), int(kTabGive)}) HdMoveWidget(GetWidget(id), true);
    for (int id : {int(kTabTrade), int(kTabGive)}) BroadcastMessage(kMsgWidget, kCmdClearStatus, id, kHidden);
}

}  // namespace h3::ui::screens
