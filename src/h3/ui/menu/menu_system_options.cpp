#include "h3/ui/menu/menu_system_options.h"

#include <vector>

#include "h3/mod/options.h"

namespace h3::ui::menu {

namespace {
constexpr int kMiddleButtonUp = 0x208;  // WM_MBUTTONUP
constexpr int kKeyF5 = 0x3f;      // scan code
// The panel over the five buttons' places: x, y, width, height; its picture is a message box's background.
constexpr int kPanel[4] = {0xeb, 0x10d, 0xe7, 0xca};
constexpr int kPanelLess = 8;  // with our seventh check box the line over the panel stands lower (mods::TallOptionsBack)
constexpr const char* kPanelPicture = "DiBoxBck.pcx";
constexpr int kPanelId = -2;
constexpr int kPanelStyle = 0x800;
constexpr int kNoId = -1;
}  // namespace

bool IsSystemOptionsRequest(const Message& msg) {
    return (msg.id == kMsgHdMouse && msg.codeX == kMiddleButtonUp) || (msg.id == kMsgKeyDown && msg.codeX == kKeyF5);
}

void SystemOptionsHook(MenuWorld& w, const Message& msg) {
    if (!mod::Current().hd.mainMenuSysMenu || !IsSystemOptionsRequest(msg)) return;
    w.Screens().VideoPause();
    w.host->OpenSystemOptions();
    w.Screens().VideoResume();
}

void MakeMenuSystemOptions(Window& window) {
    using Options = screens::SystemOptionsWindow;
    // HD rebuilds the window's list for every change (HD_SOD 0x010cb4b0, 0x010cb240): the priorities are numbered anew.
    std::vector<Widget*> order;
    for (Widget* wd = window.headWidget; wd; wd = wd->next) {
        const int id = wd->id;
        if (id == Options::kLoadGame || id == Options::kSaveGame || id == Options::kRestart || id == Options::kMainMenu ||
            id == Options::kQuit)
            continue;
        order.push_back(wd);
    }
    if (Button* back = static_cast<Button*>(window.GetWidget(Options::kReturn))) {
        back->endDialog = 1;
        back->id = kNoId;
    }
    const int less = window.GetWidget(Options::kRecording) ? kPanelLess : 0;
    BitmapBorder* panel = window.Own(std::make_unique<BitmapBorder>(window.ui, kPanel[0], kPanel[1] + less, kPanel[2], kPanel[3] - less,
                                                                    kPanelId, kPanelPicture, kPanelStyle));
    order.insert(order.begin() + (order.empty() ? 0 : 1), panel);  // right over the background
    window.headWidget = window.tailWidget = nullptr;
    for (Widget* wd : order) window.AddWidget(wd, -1);
}

void RunMenuSystemOptions(screens::ScreenWorld& world, screens::SystemOptionsWorld& options) {
    {
        screens::SystemOptionsWindow window(world, options);
        MakeMenuSystemOptions(window);
        // HD runs the virtual doModal, the base's: the window's own, which writes the preferences too, is not one.
        window.AdvPopup::DoModal(false);
    }
    if (options.writePrefs) options.writePrefs();
}

}  // namespace h3::ui::menu
