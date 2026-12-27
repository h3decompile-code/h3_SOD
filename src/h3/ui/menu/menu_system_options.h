#pragma once
// HD.UI.MainMenu.ShowSysMenu (Options::Hd::mainMenuSysMenu): the system options opened from the main menu, the game
// type menu and the campaign choice. HD puts one handler (HD_SOD.dll 0x01039080) before the three windows' handlers
// (HiHooks 0x4fbda0, 0x4d5b50, 0x456fd0): on F5 or the middle mouse button's release it runs the system options window
// without its game commands, writes the preferences, and lets the menu handle the message too.
#include "h3/ui/menu/main_menu.h"
#include "h3/ui/screens/system_options.h"

namespace h3::ui::menu {

// F5, or HD's mouse message with WM_MBUTTONUP.
bool IsSystemOptionsRequest(const Message& msg);

// The hook at a menu handler's start: opens the window (MenuHost::OpenSystemOptions) when the option is on and the
// message asks for it, the background video paused meanwhile.
void SystemOptionsHook(MenuWorld& w, const Message& msg);

// The system options window as HD changes it: the load, save, restart, main menu and quit buttons taken out, a blank panel in their
// place behind the return button, and the return button ending the dialog itself (id -1, its end-dialog flag set).
void MakeMenuSystemOptions(Window& window);
// The window over the menu, then the preferences written (HD_SOD 0x01039080 between the video's pause and its end).
void RunMenuSystemOptions(screens::ScreenWorld& world, screens::SystemOptionsWorld& options);

}  // namespace h3::ui::menu
