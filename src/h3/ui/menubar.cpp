// The Windows menu bar (h3/ui/menubar.h).
#include "h3/ui/menubar.h"

#include "h3/mod/options.h"

namespace h3::ui {

namespace {
constexpr uint32_t kSubMenuItemId = 0xffffffffu;  // GetMenuItemID's answer for an item that opens a submenu
constexpr uint32_t kWmInitDialog = 0x110, kWmCommand = 0x111;
constexpr uint32_t kIdOk = 1;
}  // namespace

// g_menuEnableStatus [0x67f930]: a zero row (the scan's default), then Full Screen, Help, About and Exit.
const MenuEnableStatus kMenuEnableStatus[5] = {
    {0, 0, 0}, {kMenuFullScreen, 1, 1}, {kMenuHelp, 1, 1}, {kMenuAbout, 1, 1}, {0x9ccc, 1, 1},
};

const char kHelpFile[] = ".\\HEROES3.HLP";
const char kColorModeText[] =
    "This game runs in 65536 color mode. You must switch the desktop to this mode before playing the game.";

// kbChangeMenu GOG 0x4f8180 (newMenu in ECX).
void KbChangeMenu(uint32_t newMenu, MenuBarState& s, MenuApi& api) {
    if (!newMenu)
        newMenu = s.currMenu;
    else
        s.currMenu = newMenu;
    s.activeMenu = newMenu;
    if (!s.fullScreen) {
        if (newMenu) {
            api.SetMenu(newMenu);
            api.DrawMenuBar();
        }
    } else {
        api.SetMenu(0);
        api.DrawMenuBar();
    }
}

// setNoDialogMenus GOG 0x4f81e0 (noMenus in ECX): its tail jumps to setMenus.
void SetNoDialogMenus(int32_t noMenus, MenuBarState& s, MenuApi& api) {
    if (s.menusSuppressed && !noMenus) return;
    if (!s.menusSuppressed && noMenus) return;
    if (!s.activeMenu) return;
    s.menusSuppressed = 1 - noMenus;
    SetMenus(s.activeMenu, noMenus, s, api);
}

// setMenus GOG 0x4f8220 (menu in ECX, enabled in EDX).
void SetMenus(uint32_t menu, int32_t enabled, const MenuBarState& s, MenuApi& api) {
    const int count = api.GetMenuItemCount(menu);
    for (int index = 0; index < count; ++index) {
        const uint32_t commandId = api.GetMenuItemID(menu, index);
        if (commandId == kSubMenuItemId) {
            SetMenus(api.GetSubMenu(menu, index), enabled, s, api);
            continue;
        }
        if (!enabled) {
            size_t row = 0;
            for (size_t q = 0; q < 5; ++q)
                if (kMenuEnableStatus[q].command == commandId) row = q;
            const uint8_t keep = s.inSetupDialog ? kMenuEnableStatus[row].enabledInSetup : kMenuEnableStatus[row].enabled;
            if (1 - int32_t(keep) == 0) continue;
        }
        api.EnableMenuItem(menu, commandId, enabled == 0 ? 1u : 0u);  // MF_GRAYED / MF_ENABLED
    }
}

// cleanUpMenus GOG 0x4f4b50.
void CleanUpMenus(MenuBarState& s, MenuApi& api) {
    if (s.activeMenu) {
        api.SetMenu(0);
        if (s.defaultMenu) api.DestroyMenu(s.defaultMenu);
        if (s.gameMenu) api.DestroyMenu(s.gameMenu);
    }
    s.activeMenu = 0;
}

// appCommand GOG 0x4f8060 (window in ECX, message in EDX, wParam, lParam).
long AppCommand(uint32_t wParam, int32_t fullScreen, const AppCommandHooks& h) {
    const uint32_t command = wParam & 0xffff;
    switch (command) {
    case kMenuAbout:
        if (h.showSystemCursor) h.showSystemCursor(true);
        if (h.aboutBox) h.aboutBox();
        if (h.showSystemCursor) h.showSystemCursor(false);
        break;
    case kMenuHelp:
        // SoD_SP writes a JMP over this arm (0x4f8758 = eb 63): F1 and the menu's Help do nothing, the game keeps the screen.
        if (mod::SodSpLoaded()) {
            mod::NoteChange("SoD_SP: no Windows help");
            break;
        }
        if (fullScreen && h.foregroundDesktop) h.foregroundDesktop();
        if (h.winHelp) h.winHelp(kHelpFile, 0xb, 0);  // HELP_FINDER
        break;
    case kMenuFullScreen:
        if (!(h.setFullScreenStatus && h.setFullScreenStatus(1 - fullScreen)) && h.normalDialog)
            h.normalDialog(kColorModeText);
        break;
    default:
        return h.appSpecific ? h.appSpecific(command) : 0;
    }
    return 0;
}

// appAbout GOG 0x4f8140 (stdcall: dialog, message, wParam, lParam).
int AppAbout(uint32_t message, uint32_t wParam, const std::function<void()>& endDialog,
             const std::function<void()>& pollSound) {
    switch (message) {
    case kWmInitDialog:
        return 1;
    case kWmCommand:
        if ((wParam & 0xffff) == kIdOk && endDialog) endDialog();  // IDOK: EndDialog(dialog, 1)
        return 1;
    default:
        if (pollSound) pollSound();
        return 0;
    }
}

}  // namespace h3::ui
