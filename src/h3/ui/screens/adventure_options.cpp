#include "h3/ui/screens/adventure_options.h"

#include "h3/ui/normal_dialog.h"

namespace h3::ui::screens {

namespace {
constexpr int kHelpAdventureOptions = 6;  // Help.txt's block (g_adventureOptionsHelp, 7 entries)
constexpr int kViewHotkey = 47, kPuzzleHotkey = 25, kDigHotkey = 32, kInfoHotkey = 23, kTurnHotkey = 19;
constexpr int kAcceptHotkey1 = 28, kAcceptHotkey2 = 1;

// convertID2HelpID (inlined into the handler).
int HelpId(int id) {
    switch (id) {
    case AdventureOptionsWindow::kViewWorld: return 0;
    case AdventureOptionsWindow::kViewPuzzle: return 1;
    case AdventureOptionsWindow::kViewScenario: return 2;
    case AdventureOptionsWindow::kDig: return 3;
    case AdventureOptionsWindow::kReplay: return 4;
    case AdventureOptionsWindow::kAccept: return 6;
    default: return -1;
    }
}
}  // namespace

// TAdventureOptionsWindow::TAdventureOptionsWindow GOG 0x4051d0 (CAdvPopup's constructor, bitmapBorder, button and
// textWidget are ours; game::replayAvailable, getCurrHeroId and isLocalHuman are the caller's flags).
AdventureOptionsWindow::AdventureOptionsWindow(ScreenWorld& w, bool hasCurrentHero, bool replayAvailable, bool localHuman,
                                               int& hover)
    : AdvPopup(w, 255, 106, 289, 387, 0x12), lastHoverId(hover) {
    // bitmapBorder 0x4502d0, button 0x455ef0, iconWidget 0x4ea720, textWidget 0x5bc280 and heroWindow::broadcastMessage
    // 0x5fede0 (Widget::SendMessage) are ours. CAdvPopup::CAdvPopup 0x41b040 is AdvPopup's; the vector's push_back 0x54d120 ours; memError 0x4f42c0 (an
    // allocation failure) cannot happen here; game::getLocalPlayerGamePos 0x4cea20 is the world's, game::replayAvailable
    // 0x49da70, getCurrHeroId and playerData::isLocalHuman 0x4bad80 the caller's flags.
    Ui& u = *w.ui;
    widgets.reserve(8);
    BitmapBorder* background = Own(std::make_unique<BitmapBorder>(u, 0, 0, 289, 387, kBackground, "AdvOpts.pcx", kPictureBorder));
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (w.localPlayer, host-supplied).
    background->SetPlayerColors(w.localPlayer);
    struct Spec {
        int y, id;
        const char* def;
        int hotkey;
    };
    static const Spec kButtons[5] = {{24, kViewWorld, "AdvView.def", kViewHotkey},
                                     {82, kViewPuzzle, "AdvPuz.def", kPuzzleHotkey},
                                     {140, kDig, "AdvDig.def", kDigHotkey},
                                     {198, kViewScenario, "AdvInfo.def", kInfoHotkey},
                                     {256, kReplay, "AdvTurn.def", kTurnHotkey}};
    for (const Spec& b : kButtons) {
        Button* action = Own(std::make_unique<Button>(u, 25, b.y, 49, 51, b.id, b.def, 0, 1, false, 0, kButtonStyle));
        if (b.id == kReplay) action->Enable(replayAvailable);
        action->SetHotkey(b.hotkey);
    }
    Button* accept = Own(std::make_unique<Button>(u, 203, 313, 64, 32, kAccept, "iOk6432.def", 0, 1, true, 0, kButtonStyle));
    accept->SetHotkey(kAcceptHotkey1);
    accept->SetHotkey(kAcceptHotkey2);
    rollover = Own(std::make_unique<TextWidget>(u, 6, 360, 275, 20, "", "smalfont.fnt", kColorPrimary, kRollover, 5, 0, kTextKind));
    for (Widget* wd : widgets) AddWidget(wd, -1);
    if (!hasCurrentHero) GetWidget(kDig)->Enable(false);
    if (!localHuman) {
        GetWidget(kReplay)->Enable(false);
        GetWidget(kDig)->Enable(false);
    }
}

// TAdventureOptionsWindow::~TAdventureOptionsWindow GOG 0x4056c0.
AdventureOptionsWindow::~AdventureOptionsWindow() {
    DeleteWidgets();  // then CAdvPopup::~CAdvPopup 0x41b120 (AdvPopup's)
}

// TAdventureOptionsWindow::windowHandler GOG 0x405730.
int AdventureOptionsWindow::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);  // CAdvPopup::windowHandler 0x41b1c0
    if (result) return result;
    bool closeDialog = false;
    ui.host->PollSound();
    if (msg.qualifier & kModRight) {
        if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
            const int help = HelpId(msg.codeY);
            if (help != -1) {
                NormalDialogArgs a;
                a.text = HelpText(world.db->texts, kHelpAdventureOptions, help, true);
                a.type = kMbPopup;
                world.host->NormalDialog(a);
            }
        }
    } else if (msg.id == kMsgWidget) {
        if (msg.codeX == kEvDeselect && (msg.codeY == kAccept || (msg.codeY > 0 && msg.codeY <= 5))) closeDialog = true;
    } else if (msg.id == kMsgMouseMove) {
        const int hover = FindWidget(msg.mouseX, msg.mouseY);
        if (hover != lastHoverId) {
            lastHoverId = hover;
            const char* text = "";
            if (hover != -1) {
                world.host->SetPointer(1, 0);
                const int help = HelpId(hover);
                if (help != -1) text = HelpText(world.db->texts, kHelpAdventureOptions, help, false);
            } else {
                world.host->SetPointer(0, 0);
            }
            rollover->SetText(text);
            DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        }
    }
    if (closeDialog) {
        msg.id = kMsgWidget;
        ui.wm->dialogReturn = msg.codeY;
        msg.codeY = kEvEndDialog;
        msg.codeX = kEvEndDialog;
        return kForward;
    }
    return kConsume;
}

}  // namespace h3::ui::screens
