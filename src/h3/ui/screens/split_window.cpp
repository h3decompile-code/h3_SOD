#include "h3/ui/screens/split_window.h"

#include <cstdio>
#include <cstdlib>
#include <string>

#include "h3/town/strips.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_fusion.h"

namespace h3::ui::screens {

namespace {
constexpr int kTextSplitCreature = 257, kTextSplitOther = 258;  // genrltxt.txt: GENERAL_TEXT_SPLIT_*_ROLLOVER
// g_creatureBackgroundNames GOG 0x68290c: by the creature's town + 1 (-1 neutral).
const char* const kCreatureBackgrounds[10] = {"CrBkgNeu.pcx", "CrBkgCas.pcx", "CrBkgRam.pcx", "CrBkgTow.pcx",
                                               "CrBkgInf.pcx", "CrBkgNec.pcx", "CrBkgDun.pcx", "CrBkgStr.pcx",
                                               "CrBkgFor.pcx", "CrBkgEle.pcx"};

// g_splitWindow GOG 0x6a3cf4 (the slider's callback reaches the window through it).
SplitWindow* g_splitWindow = nullptr;
const RegisterWindowGlobal kRegister_g_splitWindow(&g_splitWindow);

// game::getAlignment: on an RoE map the four base elementals (112..115) have no town.
int Alignment(const ScreenWorld& w, int creature) {
    if (w.game->mapKind == 0 && creature >= 112 && creature <= 115) return -1;
    return (*w.heroTables->creatures)[size_t(creature)].town;
}

// The plural name in genrltxt 257's "Split %s" (sprintf into g_text).
std::string SplitTitle(const ScreenWorld& w, int creature) {
    char buf[768];
    std::snprintf(buf, sizeof buf, w.General(kTextSplitCreature),
                  (*w.heroTables->creatures)[size_t(creature)].namePlural.c_str());
    return buf;
}

// splitSliderCallback GOG 0x4496c0 (state): the destination gets the minimum transfer plus the slider's state, the source the
// rest; the entries redrawn.
void SplitSliderCallback(int state, Window*) {
    SplitWindow& w = *g_splitWindow;
    w.destinationTroops = w.minimumTransfer + state;
    w.sourceTroops = w.totalTroops - w.destinationTroops;
    w.UpdateSplitArmy(true);
}

int32_t Limit(int32_t low, int32_t v, int32_t high) { return v < low ? low : v > high ? high : v; }
}  // namespace

// TSplitWindow::TSplitWindow GOG 0x449790 (x, y, creature): CAdvPopup(x, y, 0x12a, 0x151, 0x12) and its 13 widgets.
SplitWindow::SplitWindow(ScreenWorld& w, int x0, int y0, int type)
    : AdvPopup(w, x0, y0, 0x12a, 0x151, 0x12), creature(type) {
    Ui& u = *w.ui;
    // m_widgets.reserve(13): std::vector's helper GOG 0x54d120 (the vector's own).
    Own(std::make_unique<BitmapBorder>(u, 0, 0, width, height, kBackground, "GPuCrDiv.pcx", kPictureBorder));
    Own(std::make_unique<TextWidget>(u, 0, 20, width, 30, w.G(SplitTitle(w, creature)).c_str(), "bigfont.fnt", 7,
                                     kTitle, 1, 0, kTextKind));
    const char* background = kCreatureBackgrounds[Alignment(w, creature) + 1];
    w.G(background);  // strcpy(g_text, ...)
    Own(std::make_unique<BitmapBorder>(u, 20, 54, 100, 130, -1, background, kPictureBorder));
    Own(std::make_unique<BitmapBorder>(u, 177, 54, 100, 130, -1, background, kPictureBorder));
    const std::string& def = w.G((*w.heroTables->creatures)[size_t(creature)].defName);
    Own(std::make_unique<IconWidget>(u, 20, 54, 100, 130, kSourceIcon, def.c_str(), 0, 2, false, 0, IconWidget::kCreature));
    Own(std::make_unique<IconWidget>(u, 177, 54, 100, 130, kDestinationIcon, def.c_str(), 0, 2, false, 0,
                                     IconWidget::kCreature));
    sourceEntry = Own(std::make_unique<TextEntry>(u, 20, 218, 101, 37, 10, "99999", "bigfont.fnt", 4, 5, nullptr, 0,
                                                  kSourceEntry, 0, TextEntry::kReadInset, 0, 0));
    destinationEntry = Own(std::make_unique<TextEntry>(u, 177, 218, 101, 37, 10, "99999", "bigfont.fnt", 4, 5, nullptr,
                                                       0, kDestinationEntry, 0, TextEntry::kReadInset, 0, 0));
    splitSlider = Own(std::make_unique<Slider>(u, 21, 194, 257, 16, kSlider, 10, &SplitSliderCallback, Slider::kBrown,
                                               0, false));
    Own(std::make_unique<BitmapBorder>(u, 8, 312, 282, 17, kStatusBorder, "StatBar.pcx", kPictureBorder));
    Own(std::make_unique<TextWidget>(u, 8, 312, 282, 17, nullptr, "smalfont.fnt", 1, kStatusText, 1, 0, kTextKind));
    Own(std::make_unique<Button>(u, 20, 263, 64, 32, kAccept, "iOk6432.def", 0, 1, true, 0x1c, kButtonStyle));
    Own(std::make_unique<Button>(u, 214, 263, 64, 30, kCancel, mod::SodSpCancelPicture(), 0, 1, true, 1, kButtonStyle));
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

// TSplitWindow::~TSplitWindow GOG 0x449e20: every widget deleted.
SplitWindow::~SplitWindow() { DeleteWidgets(); }

void SplitWindow::UpdateSplitArmy(bool update) {
    // Inlined here: TSplitWindow::updateSplitArmy (DC 0x04db08).
    Message m;
    m.id = kMsgWidget;
    m.codeX = kCmdSetText;
    m.codeY = kSourceEntry;
    m.text = world.G(std::to_string(sourceTroops)).c_str();
    BroadcastMessage(m);
    m.codeY = kDestinationEntry;
    m.text = world.G(std::to_string(destinationTroops)).c_str();
    BroadcastMessage(m);
    if (update) DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

void SplitWindow::SetRolloverText(int codeY) {
    // Inlined here: TSplitWindow::setRolloverText (DC 0x04e388).
    std::string text;
    if (codeY == kCancel) {
        char buf[768];
        std::snprintf(buf, sizeof buf, "%s", world.General(kTextSplitOther));
        text = buf;
    } else if (codeY == kAccept) {
        text = SplitTitle(world, creature);
    }
    world.G(text);
    Message m;
    m.id = kMsgWidget;
    m.codeX = kCmdSetText;
    m.codeY = kStatusText;
    m.text = text.c_str();
    BroadcastMessage(m);
    DrawWindow(false, kStatusBorder, kStatusText);
    ui.wm->UpdateScreen(x + 8, y + 0x138, 0x11a, 0x11);
}

// TSplitWindow::windowHandler GOG 0x44a180: CAdvPopup's first; a selected entry's number (clamped to the total) sets
// both and the slider (the destination's, not less the minimum transfer); OK, Cancel or the close end the dialog with
// their id; a mouse move shows the hovered button's rollover.
int SplitWindow::WindowHandler(Message& msg) {
    bool closeDialog = false, updateArmy = false;
    const int result = AdvPopup::WindowHandler(msg);
    if (result) return result;
    switch (msg.id) {
    case kMsgWidget:
        if (msg.codeX == kEvSelect) {
            msg.codeX = kCmdGetText;
            BroadcastMessage(msg);
            if (msg.codeY == kSourceEntry) {
                sourceTroops = Limit(0, std::atoi(msg.text ? msg.text : ""), totalTroops);
                destinationTroops = totalTroops - sourceTroops;
                destinationEntry->SetFocus(false);
            } else if (msg.codeY == kDestinationEntry) {
                destinationTroops = Limit(0, std::atoi(msg.text ? msg.text : ""), totalTroops);
                sourceTroops = totalTroops - destinationTroops;
                sourceEntry->SetFocus(false);
            }
            splitSlider->SetState(destinationTroops);  // not less the minimum transfer (the original's)
            updateArmy = true;
        } else if (msg.codeX == kEvDeselect) {
            switch (msg.codeY) {
            case kClose:
            case kCancel:
            case kAccept:
                ui.wm->dialogReturn = msg.codeY;
                break;
            default:
                return kConsume;
            }
            closeDialog = true;
        }
        break;
    case kMsgMouseMove:
        ui.wm->ConvertToHover(msg);
        if (msg.codeY != ui.wm->lastHover) {
            ui.wm->lastHover = msg.codeY;
            SetRolloverText(msg.codeY);
        }
        return kConsume;
    }
    if (closeDialog) {
        msg.codeY = kEvEndDialog;
        msg.codeX = kEvEndDialog;
        return kForward;
    }
    if (updateArmy) UpdateSplitArmy(true);
    return kConsume;
}

// armyGroup::splitArmy GOG 0x449e90.
void SplitArmy(ScreenWorld& world, town::ArmyRef src, int srcIndex, town::ArmyRef dest, int destIndex,
               bool srcRestricted, bool destRestricted) {
    // SoD_SP's HeroFusion (HiHook 0x449b60, handler 0x1001ba00): in single player a stack is not split onto itself
    // (the same army and slot: two records of one hero meeting), without a window.
    if (mod::HeroFusionSp() && src.types == dest.types && srcIndex == destIndex) {
        mod::NoteChange("HeroFusion: splitArmy onto itself");
        return;
    }
    // HD+ (the chain's other link, handler 0x0109d780): no window when the army has one creature and the other stack
    // is empty or its army's only creature.
    if (mod::HdMapRules()) {
        const auto creatures = [](const town::ArmyRef& a) {
            int32_t n = 0;
            for (int k = 0; k < game::kArmySlotCount; ++k)
                if (a.types[k] != -1) n += a.counts[k];
            return n;
        };
        if (creatures(src) <= 1 && (dest.types[destIndex] == -1 || creatures(dest) <= 1)) {
            mod::NoteChange("HD+: nothing to split");
            return;
        }
    }
    const int type = src.types[srcIndex];
    if (type < 0 || size_t(type) >= world.heroTables->creatures->size()) {
        world.Refuse(__LINE__);
        return;
    }
    const town::SplitLimits l = town::SplitArmyLimits(src, srcIndex, dest, destIndex, srcRestricted, destRestricted);
    SplitWindow w(world, 0xb1, 0x14, type);
    g_splitWindow = &w;
    w.sourceTroops = l.source;
    w.destinationTroops = l.destination;
    w.totalTroops = l.total;
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.localPlayer, host-supplied).
    w.BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, 0, world.localPlayer);
    w.sourceMustKeep = l.sourceMustKeep;
    w.BroadcastMessage(kMsgWidget, kCmdSetSliderResolution, SplitWindow::kSlider,
                       l.sourceMustKeep ? l.total : l.total + 1);
    w.minimumTransfer = l.minimumTransfer;
    w.BroadcastMessage(kMsgWidget, kCmdSetSliderState, SplitWindow::kSlider, w.destinationTroops - w.minimumTransfer);
    w.destinationEntry->SetFocus(true);
    w.UpdateSplitArmy(false);
    w.DoModal(false);
    if (world.ui->wm->dialogReturn == SplitWindow::kAccept)
        town::SplitArmyAccept(src, srcIndex, dest, destIndex, l, w.destinationTroops);
    g_splitWindow = nullptr;
}

}  // namespace h3::ui::screens
