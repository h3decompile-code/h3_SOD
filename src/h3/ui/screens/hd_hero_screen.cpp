// HD Mod's hero screen (HD.UI.Ext.HeroDlg, mod::Options::Hd::heroScreen; HD_SOD.dll with the DLL at 0x01000000):
// 0x01033c70 after THeroScreenWindow's constructor, 0x01012140 around its windowHandler, 0x01005800 the redraw; and
// the specialty's line of HD.Misc.Misc (0x4ded18, 0x4e11f2, 0x4e11f4, 0x4e11f6: hero_screen.cpp's constructor).
#include "h3/adv/ai_artifact.h"
#include "h3/content/ids.h"
#include "h3/game/hd_suits.h"
#include "h3/game/hero_level.h"
#include "h3/mod/options.h"
#include "h3/res/loader.h"
#include "h3/town/hd_qam.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/screens/hd_backpack.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/sodsp_options_window.h"

namespace h3::ui::screens {

using game::HeroArtifact;
using game::HeroState;

namespace {
constexpr int kNoArtifact = -1, kSpellbookSlot = 17;
constexpr int kBackpackX = 0x1ab, kBackpackY = 0x1ae, kDismissX = 0x21a, kButtonStyle = 2;
constexpr int kManaIcon = 0x6e, kLuckIcon = 0x6f;  // the two captions HD hides under its buttons
constexpr int kBoxX = 0xf5, kBoxY = 10;            // the backpack window's place in the hero window
constexpr int kSlotEdge = 0x12;                    // the fitting artifacts' window beside the slot
constexpr int kDismissLine = 13;                   // genrltxt.txt: dismiss the stack?
}  // namespace

bool HdHeroScreen(Ui& ui) { return mod::Current().hd.heroScreen && res::HasPcx8(*ui.res, "BkPack.pcx"); }

town::hdqam::Context HdArmyContext(ScreenWorld& world) {
    town::hdqam::Context c;
    c.creatures = world.heroTables ? world.heroTables->creatures : nullptr;
    c.mode1 = mod::Current().hd.quickArmyMode;
    c.askDismiss = [&world] {
        NormalDialogArgs a;
        a.text = world.General(kDismissLine);
        a.type = kMbYesNo;
        const int r = world.host->NormalDialog(a);
        world.Unknown();
        return r == kReturnAccept;
    };
    return c;
}

void HeroScreenWindow::HdMakeWidgets() {
    if (Widget* crest = GetWidget(kCrest)) ++crest->x, ++crest->y;
    if (Widget* dismiss = GetWidget(kDismiss)) dismiss->x = kDismissX;
    for (int id : {kManaIcon, kLuckIcon})
        if (Widget* w = GetWidget(id)) w->SendMessage(kCmdClearStatus, kStActive | kStDrawn);
    Button* b = Own(std::make_unique<Button>(ui, kBackpackX, kBackpackY, 0, 0, kHdOpenBackpack, "bckpck.def", 0, 1, false, 0,
                                             kButtonStyle));
    if (b->icon) b->width = int16_t(b->icon->width), b->height = int16_t(b->icon->height);
    AddWidget(b, -1);
}

void HeroScreenWindow::HdRefresh(bool draw) {
    UpdateAllSlots();
    UpdateBackpack();
    UpdateStats();
    UpdateArmies();
    ui.wm->BroadcastMessage(kMsgWidget, kCmdSetStatus, kMixedArmy, kStUpdate | kStDimmed);
    if (draw) DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

bool HeroScreenWindow::HdPutOnFromBackpack(int index) {
    HeroState& h = Hero();
    const HeroArtifact a = h.backpack[index];
    const game::HeroWorld hw = world.HeroWorld();
    if (!game::CanPlaceArtifact(h, a.id, -1, *world.heroTables, hw)) return false;
    game::EquipArtifact(h, a, -1, *world.heroTables, hw);
    game::RemoveBackpackArtifact(h, int16_t(index));
    return true;
}

// The button's click: the backpack's window until something is taken from it or put into it.
void HeroScreenWindow::HdOpenBackpackWindow(const Message& msg) {
    const int left = x + Layout().centerX + kBoxX, top = y + Layout().centerY + kBoxY;
    bool shadow = true;
    int index;
    for (;; shadow = false) {
        index = RunHdBackpack(world, Hero(), left, top, shadow);
        if (index == HdBackpackWindow::kChanged) {
            HdRefresh(false);
            continue;
        }
        if (state.dragged.id != kNoArtifact || index < 0 || Hero().backpack[index].id < 0 || !ui.host->VirtualKeyHeld(kVkAlt)) break;
        if (HdPutOnFromBackpack(index)) HdRefresh(false);
    }
    HeroState& h = Hero();
    if (state.dragged.id != kNoArtifact) {
        // Closed without a cell too: the artifact goes to the first free one.
        if (!(msg.qualifier & kModRight) && PutInBackpack(h, state.dragged, index)) {
            UpdateBackpack();
            state.dragged.id = kNoArtifact;
            UpdateAllSlots();
            world.host->SetPointer(0, 0);
        }
    } else if (index >= 0 && h.backpack[index].id >= 0) {
        state.dragged = h.backpack[index];
        game::RemoveBackpackArtifact(h, int16_t(index));
        UpdateBackpack();
        UpdateAllSlots();
        world.host->SetPointer(state.dragged.id, 4);
    }
    HdCompactBackpack(h);
    HdRefresh(false);
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

bool HeroScreenWindow::HdChooseForSlot(int id) {
    const int slot = id - kArtifactSlot0;
    Widget* w = slot >= 0 && slot < game::kArtifactSlotCount ? GetWidget(id) : nullptr;
    if (!w) return false;
    RunHdSlotArtifacts(world, Hero(), slot, x + Layout().centerX - kSlotEdge + w->x,
                       y + Layout().centerY + w->y - kSlotEdge + uint16_t(w->height));
    HdRefresh(true);
    return true;
}

// A left click of the player whose turn it is. True: taken.
bool HeroScreenWindow::HdSelect(const Message& msg, bool& original) {
    HeroState& h = Hero();
    const int id = msg.codeY;
    const bool alt = ui.host->VirtualKeyHeld(kVkAlt), free = state.dragged.id == kNoArtifact;
    const int slot = id - kArtifactSlot0, cell = id - kBackpack0, army = id - kArmySlot0;
    if (slot >= 0 && slot < game::kArtifactSlotCount && slot != kSpellbookSlot && h.bodyArtifacts[slot].id >= 0 && free && alt) {
        if (PutInBackpack(h, h.bodyArtifacts[slot], 0)) {
            if (!game::RemoveArtifact(h, slot, *world.heroTables)) world.Refuse(__LINE__);
            HdRefresh(true);
        }
        return true;
    }
    if (cell >= 0 && cell < hero_screen_ids::kVisibleBackpackSlots && h.backpack[cell].id >= 0 && free && alt) {
        if (HdPutOnFromBackpack(cell)) HdRefresh(true);
        return true;
    }
    if (army < 0 || army >= game::kArmySlotCount) return false;
    const int from = state.armySlot;
    if (from != -1 && (msg.qualifier & kModShift) && from != army &&
        (h.armyTypes[army] == h.armyTypes[from] || h.armyTypes[army] == -1))
        return original = true;  // the original's split
    town::hdqam::Context c = HdArmyContext(world);
    const int32_t done = town::hdqam::Dispatch(c, msg.qualifier, {h.armyTypes, h.armyCounts}, army, nullptr, h.id, -1);
    if (c.refused) world.Refuse(__LINE__);
    if (!done) return false;
    state.armySlot = -1;
    HdRefresh(true);
    return true;
}

// HD.UI.Suits' hook on the handler (0x010b0090): Ctrl + 1..9 remembers what is worn, the key's release puts a set on.
bool HeroScreenWindow::HdSuitKey(const Message& msg) {
    if (msg.id != kMsgKeyDown && msg.id != kMsgKeyUp) return false;
    const int suit = game::HdSuitOfKey(msg.codeX);
    if (suit < 0 || state.viewOnly || world.localPlayer != world.currentPlayer || Hero().owner != world.localPlayer)
        return false;
    const bool ctrl = (msg.qualifier & kModControl) != 0;
    if (msg.id == kMsgKeyDown) {
        if (ctrl && suit < game::kHdSuitBefore && ui.clickSample) ui.host->ClickSound();
        return false;
    }
    if (ctrl) {
        if (suit < game::kHdSuitBefore) game::HdSuitsState().Remember(suit, Hero());
        return false;
    }
    mod::NoteChange("HD.UI.Suits");
    if (!game::HdSuitsState().Wear(suit, Hero(), (msg.qualifier & kModShift) == 0, *world.heroTables, world.HeroWorld()))
        world.Refuse(__LINE__);
    HdRefresh(true);
    return true;
}

int HeroScreenWindow::WindowHandler(Message& msg) {
    SodSpOptionsKey(*world.host, msg, kMsgKeyUp);
    if (SodSpEatsHeroClick(msg, Hero())) return 0;  // SoD_SP's link 0x4dd540 is outside HD's
    if (mod::Current().hd.suits && HdSuitKey(msg)) return kConsume;
    if (!hdWidgets_ || Hero().owner != world.localPlayer) return WindowHandlerOriginal(msg);
    if (msg.id == kHdWheel) {
        msg.codeY = msg.codeX < 1 ? kBackpackRight : kBackpackLeft;
        msg.id = kMsgWidget;
        msg.codeX = kEvDeselect;
        msg.qualifier = 0;
        return WindowHandlerOriginal(msg);
    }
    if (msg.id == kMsgMouseMove) {
        if (FindWidget(msg.mouseX, msg.mouseY) == kHdOpenBackpack) {
            const std::string text = HdWindowText("hd.backpack.open", "Open Backpack");
            Message set;
            set.id = kMsgWidget;
            set.codeX = kCmdSetText;
            set.codeY = kStatusBar;
            set.text = text.c_str();
            BroadcastMessage(set);
            DrawWindow(true, kStatusBorder, kStatusBar);
            return kConsume;
        }
        const uint32_t mx = uint32_t(msg.mouseX), my = uint32_t(msg.mouseY);
        if (mx < uint32_t(x) || my < uint32_t(y) || uint32_t(x + width) < mx || uint32_t(y + height) < my) {
            HdRefresh(true);
            return kConsume;
        }
    }
    if (world.localPlayer == world.currentPlayer && !state.viewOnly) {  // SoD_SP's look moves g_currentPlayer
        if (msg.id == kMsgHdMouse && msg.codeX == kHdMiddleUp && HdChooseForSlot(FindWidget(msg.mouseX, msg.mouseY)))
            return kConsume;
        if (msg.id == kMsgWidget) {
            if (msg.codeX == kEvSelect && ui.host->VirtualKeyHeld(kVkShift) && HdChooseForSlot(msg.codeY)) return kConsume;
            if (msg.codeX == kEvDeselect && msg.codeY == kHdOpenBackpack) {
                HdOpenBackpackWindow(msg);
                return kConsume;
            }
            bool original = false;
            if (msg.codeX == kEvSelect && !(msg.qualifier & kModRight) && HdSelect(msg, original))
                return original ? WindowHandlerOriginal(msg) : int(kConsume);
        }
    }
    if (msg.id == kMsgWidget && msg.codeX == kEvDeselect && msg.codeY == kQuestLog) {
        const int result = WindowHandlerOriginal(msg);
        return world.hdQuestLogPlace ? ExitDialog(msg) : result;
    }
    const int cell = msg.codeY - kBackpack0;
    if (msg.id == kMsgWidget && msg.codeX == kEvRightSelect && cell >= 0 && cell < hero_screen_ids::kVisibleBackpackSlots) {
        if (HdBackpackRightClick(world, Hero(), cell)) HdRefresh(true);
        return kConsume;
    }
    return WindowHandlerOriginal(msg);
}

}  // namespace h3::ui::screens
