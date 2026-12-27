// HD Mod's artifact merchants' window (HD.UI.Ext.ArtMerchantDlg bit 2, mod::Options::Hd::artMerchant; HD_SOD.dll with
// the DLL at 0x01000000): the fifth miscellaneous slot, which the original's window does not show, can be sold too.
// 0x010356e0 after TSellArtifactWindow's constructor, 0x01035a20 around its update, 0x01035d50 its windowHandler and
// 0x01036430 its destructor; bit 1, the mouse wheel (0x01035ce0). While the fifth artifact is chosen it lies in the first miscellaneous slot (whose own
// artifact is kept here), so the original's rates and sale work on it. After a sale from the backpack the next
// artifact of the same cell stays chosen.
// HD.Fix.Crit.ArtMerchantDlg.Backpack (0x010356b0, fixMerchantBackpack): the backpack's gaps closed first.
#include "h3/mod/options.h"
#include "h3/game/player_did.h"
#include "h3/ui/hd_spell_scroll.h"
#include "h3/ui/screens/hd_backpack.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/market_window.h"

namespace h3::ui::screens {

using game::HeroArtifact;
using game::HeroState;

namespace {
constexpr int kNone = -1, kMisc1 = 9, kMisc5 = 18, kWornShown = 18, kCells = 5;
constexpr int kIcon0 = 0x54, kFrame0 = 0x6b, kFrameLast = 0x81, kLeftArrowId = 0x82, kRightArrowId = 0x83;
constexpr int kFifthX = 0x12, kFifthY = 0x153, kFifthFrameSize = 0x30, kIconStyle = 0x10;  // the place; the picture 1 in, the frame 1 out
constexpr int kFifthIcon = 0x466, kFifthFrame = 0x467, kFifthPlace = 0x84e;
constexpr int kScroll = 1, kPicture = 0x800, kActiveDrawn = kStActive | kStDrawn;
}  // namespace

void SellArtifactWindow::HdMakeWidgets() {
    hd_ = mod::Current().hd.artMerchant;
    const HeroState* h = Hero();
    if (!hd_ || !h) return;
    const size_t added = widgets.size();
    auto* place = Own(std::make_unique<BitmapBorder>(ui, kFifthX, kFifthY, 0, 0, kFifthPlace, "artslot.pcx", kPicture));
    if (place->image) place->width = int16_t(place->image->pcx.width), place->height = int16_t(place->image->pcx.height);
    const HeroArtifact& fifth = h->bodyArtifacts[kMisc5];
    if (fifth.id != kNone) {
        auto* icon = Own(std::make_unique<IconWidget>(ui, kFifthX + 1, kFifthY + 1, 0, 0, kFifthIcon, "artifact.def", fifth.id, 0, false, 0, kIconStyle));
        if (fifth.id == kScroll && mod::Current().hd.spellScroll) icon->hdSprite = HdSpellScrollArt(ui), icon->frame = fifth.extra;
        const res::Def* def = icon->hdSprite ? icon->hdSprite : icon->sprite;
        if (def) icon->width = int16_t(def->width), icon->height = int16_t(def->height);
        Own(std::make_unique<BitmapBorder>(ui, kFifthX - 1, kFifthY - 1, kFifthFrameSize, kFifthFrameSize, kFifthFrame, "TPMrkSe3.pcx", kPicture));
    }
    for (size_t i = added; i < widgets.size(); ++i) AddWidget(widgets[i], -1);
}

void SellArtifactWindow::HdCompact(const town::Market& market, ScreenWorld& w) {
    if (mod::Current().hd.fixMerchantBackpack && market.hero >= 0 && size_t(market.hero) < w.game->heroes.size())
        HdCompactBackpack(w.game->heroes[size_t(market.hero)]);
}

void SellArtifactWindow::HdPutBack() {
    if (!fifthChosen_) return;
    if (HeroState* h = Hero()) h->bodyArtifacts[kMisc1] = kept_;
    fifthChosen_ = false;
}

SellArtifactWindow::~SellArtifactWindow() { HdPutBack(); }

void SellArtifactWindow::HdUpdate(bool update) {
    if (!hd_ || !fifthChosen_) {
        if (hd_) {
            BroadcastMessage(kMsgWidget, kCmdClearStatus, kFifthFrame, kStDrawn);
            // (HD: its broadcastMessage hook 0x5ff3a0 gives the icon artifact.def back.)
            static_cast<IconWidget*>(GetWidget(kIcon0 + kMisc1))->hdSprite = nullptr;
        }
        UpdateOriginal(update);
        return;
    }
    UpdateOriginal(false);
    BroadcastMessage(kMsgWidget, kCmdSetStatus, kFifthFrame, kStDrawn);
    BroadcastMessage(kMsgWidget, kCmdClearStatus, kFrame0 + kMisc1, kStDrawn);
    auto* icon = static_cast<IconWidget*>(GetWidget(kIcon0 + kMisc1));
    const bool scroll = kept_.id == kScroll && mod::Current().hd.spellScroll;
    icon->hdSprite = scroll ? HdSpellScrollArt(ui) : nullptr;
    if (kept_.id == kNone)
        BroadcastMessage(kMsgWidget, kCmdClearStatus, kIcon0 + kMisc1, kActiveDrawn);
    else
        icon->frame = scroll ? kept_.extra : kept_.id;
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);  // whatever `update` says
}

int SellArtifactWindow::HdSendSelect(int id) {
    Message select;
    select.id = kMsgWidget;
    select.codeX = kEvSelect;
    select.codeY = id;
    return WindowHandlerOriginal(select);
}

// The backpack's cell the window shows at a slot; HD counts at least the five shown ones.
int SellArtifactWindow::HdCell(const HeroState& h, int slot) const {
    return (m.backpackStart - kWornShown + slot) % std::max(kCells, int(uint8_t(h.backpackCount)));
}

// Deal with nothing chosen (the button stays on after the fifth artifact is put back by a click on an empty slot): HD
// pays and calls removeArtifact(-1), which takes the 8 bytes before the worn artifacts (hero +0x125, +0x129) for one.
static void SellNothing(HeroState& h, ScreenWorld& world) {
    constexpr int kStandIn = 1;  // (not the head or slot 3: SoD_SP keeps their second dword)
    const HeroArtifact worn = h.bodyArtifacts[kStandIn];
    h.bodyArtifacts[kStandIn] = {int32_t(h.visitedTowns[1]), h.visionPower};
    if (!game::RemoveArtifact(h, kStandIn, *world.heroTables)) world.Refuse(__LINE__);
    h.visitedTowns[1] = uint32_t(h.bodyArtifacts[kStandIn].id);
    h.visionPower = h.bodyArtifacts[kStandIn].extra;
    h.bodyArtifacts[kStandIn] = worn;
}

void SellArtifactWindow::HdSell() {
    HeroState* h = Hero();
    if (!h) return world.Refuse(__LINE__);
    if (m.rightAmount == 0) return;
    const game::Doing doing(game::Did::kSellArtifact, h->id);
    if (m.ratioInverted) {
        if (fifthChosen_) h->bodyArtifacts[kMisc5].id = kNone;
        if (m.left < 0 || m.left >= game::kResourceCount || m.selected < kNone) return world.Refuse(__LINE__);
        int32_t& money = Player().resources[size_t(m.left)];
        const int32_t before = money;
        money += m.rightAmount * m.giveQuantity;
        // SoD_SP's link (0x1000e3d0) is outside HD's in the chain at 0x5ee360: it looks at this sale too.
        money = mod::FixSoldResource(before, money, mw.currentPlayer, mw.localGamePos);
        if (m.selected == kNone) {
            SellNothing(*h, world);
        } else if (m.selected < kWornShown) {
            if (!game::RemoveArtifact(*h, m.selected, *world.heroTables)) world.Refuse(__LINE__);
        } else {
            game::RemoveBackpackArtifact(*h, int16_t(HdCell(*h, m.selected)));
        }
    }
    if (m.selected >= kWornShown && h->backpackCount != 0) {
        if (uint8_t(h->backpackCount) <= kCells && m.backpackStart != 0) {
            HdCompactBackpack(*h);
            m.backpackStart = 0;
        }
        const int slot = m.selected;
        if (h->backpack[HdCell(*h, slot)].id != kNone) {
            m.selected = kNone;
            HdSendSelect(kFrame0 + slot);
            if (m.selected - kWornShown < int(uint8_t(h->backpackCount))) return Update(true);
        }
    }
    m.leftDenominated = 1;
    m.left = m.selected = kNone;
    if (fifthChosen_) {
        HdPutBack();
        for (int id : {kFifthIcon, kFifthFrame}) GetWidget(id)->SendMessage(kCmdClearStatus, kActiveDrawn);
    }
    Update(true);
}

void SellArtifactWindow::HdHover(Message& msg) {
    const auto name = [&](int id) {
        const auto& all = *world.heroTables->artifacts;
        if (id == kNone) return;
        if (id < 0 || size_t(id) >= all.size()) return world.Refuse(__LINE__);
        SetText(kStatusText, all[size_t(id)].name);
        DrawWindow(true, kStatusBorder, kStatusText);
    };
    const uint32_t dx = uint32_t(msg.mouseX) - uint32_t(x), dy = uint32_t(msg.mouseY) - uint32_t(y);
    if (dx >= uint32_t(width) || dy >= uint32_t(height)) return;
    ui.wm->ConvertToHover(msg);
    if (msg.codeY == lastHover) return;
    lastHover = msg.codeY;
    if (msg.codeY == kFifthFrame)
        name(Hero() ? Hero()->bodyArtifacts[kMisc5].id : kNone);
    else if (fifthChosen_ && msg.codeY == kFrame0 + kMisc1)
        name(kept_.id);
    else
        SetRolloverText(msg.codeY);
}

int SellArtifactWindow::WindowHandler(Message& msg) {
    HeroState* h = Hero();
    if (!hd_ || !h) return WindowHandlerOriginal(msg);
    const int id = msg.codeY;
    constexpr int kFirst = kFrame0 + kMisc1;
    // Bit 1 (HD_SOD 0x01035ce0): the wheel is a click on one of the backpack's arrows, wherever the pointer is.
    if (msg.id == kMsgHdWheel) {
        msg.id = kMsgWidget;
        msg.codeY = msg.codeX > 0 ? kLeftArrowId : kRightArrowId;
        msg.codeX = kEvDeselect;
        msg.qualifier = 0;
        return WindowHandlerOriginal(msg);
    }
    // (AdvPopup's handler first where HD calls it: its answer is not looked at.)
    if (msg.id == kMsgMouseMove) {
        AdvPopup::WindowHandler(msg);
        HdHover(msg);
        return 1;
    }
    if (msg.id == kMsgWidget && msg.codeX == kEvRightSelect && (id == kFifthFrame || (fifthChosen_ && id == kFirst))) {
        AdvPopup::WindowHandler(msg);
        const HeroArtifact& a = id == kFifthFrame ? h->bodyArtifacts[kMisc5] : kept_;
        if (id == kFifthFrame || a.id != kNone) ViewArtifact(world, a, true);
        return 1;
    }
    if (msg.id == kMsgWidget && msg.codeX == kEvSelect) {
        if (id == kFifthFrame) {
            AdvPopup::WindowHandler(msg);
            if (!fifthChosen_) {
                fifthChosen_ = true;
                kept_ = h->bodyArtifacts[kMisc1];
                h->bodyArtifacts[kMisc1] = h->bodyArtifacts[kMisc5];
                m.selected = kNone;
                HdSendSelect(kFirst);
            }
            return 1;
        }
        if (fifthChosen_ && id >= kFrame0 && id <= kFrameLast) {
            if (id == kFirst && kept_.id == kNone) return 1;
            HdPutBack();
            m.selected = kNone;
        }
    }
    if (msg.id == kMsgWidget && msg.codeX == kEvDeselect && id == kDeal) {
        AdvPopup::WindowHandler(msg);
        HdSell();
        return 1;
    }
    return WindowHandlerOriginal(msg);
}

}  // namespace h3::ui::screens
