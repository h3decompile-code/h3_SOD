// HD Mod's combat options window (HD.UI.Ext.CombatOptionsDlg, mod::Options::Hd::extCombatOptions; HD_SOD.dll with the
// DLL at 0x01000000): 0x01020870 after TCombatOptionsWindow's constructor - a higher window with the buttons load,
// restart and main menu -, 0x01020d10 around its handler. Each asks and leaves the battle with its game: HD closes the
// combat and jumps back into oldmain (0x01020cb0); ours closes the window with `leave` set.
#include "h3/mod/options.h"
#include "h3/res/loader.h"
#include "h3/ui/combat/combat_options.h"
#include "h3/ui/layout.h"
#include "h3/ui/screens/screen.h"

namespace h3::ui {

namespace {
constexpr int kHeight = 0x1eb, kDefaultX = 0x165, kRowY = 0x1a2;
constexpr int kMenuX = 0xf6, kLoadX = 0x18, kRestartX = 0x87;
constexpr int kKeyMenu = 0x32, kKeyLoad = 0x26, kKeyRestart = 0x13;  // M, L, R
constexpr int kTextLeaveQuestion = 0x243;
// Help.txt's "System Options" lines HD shows for the buttons.
constexpr int kHelpBlockSystemOptions = 5, kHelpMainMenu = 0, kHelpLoad = 1, kHelpRestart = 3;
constexpr const char* kPicture = "ComOpB2.pcx";
}  // namespace

void CombatOptionsWindow::HdMakeWidgets(BitmapBorder& background) {
    hd_ = mod::Current().hd.extCombatOptions && res::HasPcx8(*ui.res, kPicture);
    if (!hd_) return;
    height = kHeight;
    y = Layout().CentredY(kHeight);
    background.SetImage(kPicture);
    background.height = kHeight;
    if (in_.localPlayer >= 0 && in_.localPlayer < content::IdTraits<content::PlayerColor>::kOriginalCount)
        background.SetPlayerColors(in_.localPlayer);
    else
        refused = true;
    GetWidget(kDefault)->x = kDefaultX;
    GetWidget(kAccept)->y = kRowY;
    const auto button = [&](int bx, int id, const char* def, int key) {
        Button* b = Own(std::make_unique<Button>(ui, bx, kRowY, 0, 0, id, def, 1, 0, false, key, 2));
        if (b->icon) b->width = int16_t(b->icon->width), b->height = int16_t(b->icon->height);
        AddWidget(b, -1);
        return b;
    };
    button(kMenuX, kHdMainMenu, "somain.def", kKeyMenu);
    Button* load = button(kLoadX, kHdLoad, "soload.def", kKeyLoad);
    Button* restart = button(kRestartX, kHdRestart, "sorstrt.def", kKeyRestart);
    if (in_.network) load->Enable(false), restart->Enable(false);
    if (!in_.canRestart) restart->Enable(false);
}

bool CombatOptionsWindow::HdHandler(Message& msg) {
    if (!hd_ || msg.id != kMsgWidget) return false;
    const int id = msg.codeY;
    if (msg.codeX == kEvRightSelect) {
        const int help = id == kHdLoad ? kHelpLoad : id == kHdMainMenu ? kHelpMainMenu : id == kHdRestart ? kHelpRestart : -1;
        if (help >= 0) ui.host->HelpPopup(screens::HelpText(*in_.texts, kHelpBlockSystemOptions, help, true));
        return false;
    }
    if (msg.codeX != kEvDeselect || id < kHdLoad || id > kHdQuit) return false;
    const int command = id == kHdLoad ? kLeaveLoad : id == kHdMainMenu ? kLeaveMainMenu : kLeaveRestart;
    if (id != kHdQuit && in_.leaves && in_.leaves(command)) return false;
    if (!in_.question || !in_.question(screens::TextLine(*in_.texts, game::TextFileId::General, kTextLeaveQuestion)))
        return false;
    mod::NoteChange("HD.UI.Ext.CombatOptionsDlg");
    if (id == kHdQuit)
        quit = true;
    else
        leave = command;
    return true;
}

}  // namespace h3::ui
