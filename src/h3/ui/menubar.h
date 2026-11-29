#pragma once
// The Windows menu bar of the game's window (homm3-decomp kbwin.cpp / kb.cpp): kbChangeMenu GOG 0x4f8180,
// setNoDialogMenus GOG 0x4f81e0, setMenus GOG 0x4f8220, cleanUpMenus GOG 0x4f4b50, appCommand GOG 0x4f8060 (WM_COMMAND
// of appWndProc GOG 0x4f7c00: About, Help, Full Screen, else handleAppSpecificMenuCommands GOG 0x4f4350, h3/adv/
// menu_cheat.h) and appAbout GOG 0x4f8140 (the About box's dialog procedure).
//
// The menus are the exe's own resources (LoadMenuA 0x6e / 0x70, with the /cheats switch 0x6f / 0x71: earlySetup's
// initVars, h3/game/startup.h); the handles and every Windows call go through MenuApi, so the logic runs the same on the
// platform (app/platform.cpp) and on a test's recorder. Handles are 32-bit values (HMENU in the x86 build).
#include <cstdint>
#include <functional>

namespace h3::ui {

// The Windows calls of the menu code (g_hwndApp's menu).
class MenuApi {
public:
    virtual ~MenuApi() = default;
    virtual void SetMenu(uint32_t menu) = 0;  // SetMenu(g_hwndApp, menu)
    virtual void DrawMenuBar() = 0;           // DrawMenuBar(g_hwndApp)
    virtual void DestroyMenu(uint32_t menu) = 0;
    virtual int GetMenuItemCount(uint32_t menu) = 0;
    virtual uint32_t GetMenuItemID(uint32_t menu, int position) = 0;  // -1: a popup (or an error)
    virtual uint32_t GetSubMenu(uint32_t menu, int position) = 0;
    virtual void EnableMenuItem(uint32_t menu, uint32_t id, uint32_t flags) = 0;  // MF_BYCOMMAND | MF_ENABLED 0 / MF_GRAYED 1
    virtual void CheckMenuItem(uint32_t menu, uint32_t id, uint32_t flags) = 0;
};

// The menus' globals.
struct MenuBarState {
    uint32_t defaultMenu = 0;      // g_dfltMenu [0x6989e4]
    uint32_t gameMenu = 0;         // g_gameMenu [0x6989e8] (the combat screen's)
    uint32_t currMenu = 0;         // g_currMenu [0x6995bc]: the last menu kbChangeMenu was given
    uint32_t activeMenu = 0;       // g_activeMenu [0x699604]: the menu the window has (0: none)
    int32_t menusSuppressed = 0;   // g_menusSuppressed [0x699618]: 1 while a modal dialog greys the menus
    int32_t inSetupDialog = 0;     // g_inSetupDialog [0x6989d0]: setMenus reads the table's setup column
    int32_t fullScreen = 0;        // g_config.m_windowConfig.m_fullScreen [0x6987b8]: no menu bar
};

// g_menuEnableStatus [0x67f930] (5 rows of 8 bytes): the commands a modal dialog leaves enabled.
struct MenuEnableStatus {
    uint32_t command;
    // +4: kept enabled outside the setup dialog, +5: in it (the asm reads +5 when g_inSetupDialog; homm3-decomp names
    // the two the other way round). Equal in every row.
    uint8_t enabled, enabledInSetup;
};
extern const MenuEnableStatus kMenuEnableStatus[5];

// The window commands appCommand takes itself.
enum : uint32_t { kMenuFullScreen = 0x9c49, kMenuHelp = 0x9c74, kMenuAbout = 0x9c75 };

// kbChangeMenu GOG 0x4f8180 (newMenu; 0: the current one again): g_activeMenu set; windowed, the window gets it (a
// null menu leaves the window's as it is); full screen, the window loses its menu.
void KbChangeMenu(uint32_t newMenu, MenuBarState& s, MenuApi& api);
// setNoDialogMenus GOG 0x4f81e0 (noMenus): a modal dialog's start (0) greys the active menu's items but the few the
// table keeps, its end (1) enables them again; nothing when already so or without a menu.
void SetNoDialogMenus(int32_t noMenus, MenuBarState& s, MenuApi& api);
// setMenus GOG 0x4f8220 (menu, enabled): every item, the popups' items too; enabled: each enabled; else each one the
// table does not keep enabled (the last matching row; no match: row 0) greyed.
void SetMenus(uint32_t menu, int32_t enabled, const MenuBarState& s, MenuApi& api);
// cleanUpMenus GOG 0x4f4b50 (appExit's): with an active menu the window loses it and both menus are destroyed;
// g_activeMenu 0.
void CleanUpMenus(MenuBarState& s, MenuApi& api);

// appCommand's other calls.
struct AppCommandHooks {
    // mouseManager::showSystemCursor(on) GOG 0x50da20 around the About box.
    std::function<void(bool on)> showSystemCursor;
    // DialogBoxParamA(g_instance, 0x67, window, appAbout, 0): the About box (modal).
    std::function<void()> aboutBox;
    // SetForegroundWindow(GetDesktopWindow()) before the help in full screen.
    std::function<void()> foregroundDesktop;
    // WinHelpA(g_hwndApp, ".\\HEROES3.HLP", HELP_FINDER 0xb, 0).
    std::function<void(const char* file, uint32_t command, uint32_t data)> winHelp;
    // setFullScreenStatus(newStatus) GOG 0x6019a0 (ddSetFullScreenStatus): false shows the colour mode text.
    std::function<bool(int32_t newStatus)> setFullScreenStatus;
    // normalDialog(text, 1, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0) GOG 0x4f6570.
    std::function<void(const char* text)> normalDialog;
    // handleAppSpecificMenuCommands(command) GOG 0x4f4350: what appCommand returns for every other command.
    std::function<long(uint32_t command)> appSpecific;
};
extern const char kHelpFile[];        // [0x67fa20] ".\\HEROES3.HLP"
extern const char kColorModeText[];   // [0x67f9b8]
// appCommand GOG 0x4f8060 (window, WM_COMMAND, wParam, lParam): the command is wParam's low word. 0 but the default
// arm's result.
long AppCommand(uint32_t wParam, int32_t fullScreen, const AppCommandHooks& h);
// appAbout GOG 0x4f8140 (dialog, message, wParam, lParam): WM_INITDIALOG 1; WM_COMMAND 1, IDOK's (the low word 1)
// EndDialog(dialog, 1) first; anything else pollSound GOG 0x4ed490, 0.
int AppAbout(uint32_t message, uint32_t wParam, const std::function<void()>& endDialog,
             const std::function<void()>& pollSound);

}  // namespace h3::ui
