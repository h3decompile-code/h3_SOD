// The window's menu bar in h3_game (app/app.h): the exe's menus on the platform's window, the commands of appCommand.
// The logic is the engine's (h3/ui/menubar.h, h3/adv/menu_cheat.h); here: the exe module, the Windows calls through
// Platform::Menus, the About box and the help.
#include "app/app.h"
#include "app/win.h"

#include "h3/game/prefs.h"
#include "h3/mod/options.h"

namespace app {

namespace {

// appAbout GOG 0x4f8140 as the About box's dialog procedure (h3::ui::AppAbout).
INT_PTR CALLBACK AboutProc(HWND dialog, UINT message, WPARAM wParam, LPARAM) {
    return h3::ui::AppAbout(
        message, uint32_t(wParam), [dialog] { EndDialog(dialog, 1); },
        [] {
            if (App* a = CurrentApp()) a->PollSound();
        });
}

}  // namespace

// earlySetup's initVars loads the menus (StartupHost::loadMenu: LoadMenuA on the exe loaded as a data file, as the
// original loads its own resources); the handles are the menu bar's globals.
void App::OpenMenuBar() {
    if (!exeModule) return;
    menuBar.defaultMenu = data.early.vars.defaultMenu;
    menuBar.gameMenu = data.early.vars.gameMenu;
    menuBar.fullScreen = platform.Fullscreen() ? 1 : 0;
    menuBarOn = menuBar.defaultMenu != 0;
    Log(menuBarOn ? "menu bar: the exe's menus (" + std::string(data.early.commandLine.cheatMenus ? "cheats" : "plain") + ")"
                  : "menu bar: the exe has no menu 0x6e / 0x6f");
    platform.command = [this](unsigned wp) { MenuCommand(wp); };
    platform.fullscreenChanged = [this](bool on) {
        // setFullScreenStatus (wingraph.cpp): the flag, then kbChangeMenu(0).
        menuBar.fullScreen = on ? 1 : 0;
        KbChangeMenu(0);
    };
}

// appExit GOG 0x4f7fa0's cleanUpMenus GOG 0x4f4b50 (before the window goes), then the exe module.
void App::CloseMenuBar() {
    if (menuBarOn) h3::ui::CleanUpMenus(menuBar, platform.Menus());
    menuBarOn = false;
    if (exeModule) FreeLibrary(static_cast<HMODULE>(exeModule));
    exeModule = nullptr;
}

void App::PostCloseMessage() {
    if (platform.Hwnd()) PostMessageA(static_cast<HWND>(platform.Hwnd()), WM_CLOSE, 0, 0);
}

void App::KeyCommand(int scanCode) {
    if (opt.headless) return;
    if (scanCode == h3::ui::kKeyF1) platform.PostCommand(h3::ui::kMenuHelp);
    if (scanCode == h3::ui::kKeyF4) platform.PostCommand(h3::ui::kMenuFullScreen);
}

void App::SetNoDialogMenus(int on) {
    if (menuBarOn) h3::ui::SetNoDialogMenus(on, menuBar, platform.Menus());
}

void App::KbChangeMenu(uint32_t menu) {
    if (menuBarOn) h3::ui::KbChangeMenu(menu, menuBar, platform.Menus());
}

void App::CheckMenuItem(uint32_t id, uint32_t flags) {
    if (menuBarOn) platform.Menus().CheckMenuItem(menuBar.activeMenu, id, flags);
}

// advManager::open GOG 0x406fd0's menus (after its first redraw).
void App::AdvOpenMenus(bool multiplayer) {
    if (!menuBarOn) return;
    const auto load = [this](int id) { return startupHost.LoadMenu(id); };
    if (multiplayer) {
        menuBar.defaultMenu = load(0x6e);
        menuBar.gameMenu = load(0x70);
    } else if (data.early.commandLine.cheatMenus) {
        menuBar.defaultMenu = load(0x6f);
        menuBar.gameMenu = load(0x71);
    }
    KbChangeMenu(menuBar.defaultMenu);
}

// appCommand GOG 0x4f8060 (h3::ui::AppCommand) for the menu's WM_COMMAND.
void App::MenuCommand(unsigned wParam) {
    h3::ui::AppCommandHooks h;
    // not ported: mouseManager::showSystemCursor GOG 0x50da20 — the platform's pointer: Windows shows its cursor over
    // the About box by itself.
    h.aboutBox = [this] {
        if (opt.Unattended()) return Log("about box: not opened in a test run");
        DialogBoxParamA(static_cast<HMODULE>(exeModule), MAKEINTRESOURCEA(0x67), static_cast<HWND>(platform.Hwnd()),
                        &AboutProc, 0);
    };
    h.foregroundDesktop = [this] {
        if (!opt.Unattended()) SetForegroundWindow(GetDesktopWindow());
    };
    h.winHelp = [this](const char* file, uint32_t cmd, uint32_t dataArg) {
        if (opt.Unattended()) return Log(std::string("WinHelp ") + file + ": not opened in a test run");
        WinHelpA(static_cast<HWND>(platform.Hwnd()), file, cmd, dataArg);
    };
    // setFullScreenStatus GOG 0x6019a0 (g_fullScreenChangesDisabled 0x6989d4 is never set: not modelled) and
    // ddSetFullScreenStatus GOG 0x601a00's answer: the same state is a success; full screen always switches; windowed
    // only on a desktop getDesktopInfo accepts (else full screen kept, false: appCommand's colour-mode message). The
    // DirectDraw teardown and rebuild are the platform's borderless switch (both outputs); writePrefs keeps the state.
    h.setFullScreenStatus = [this](int32_t newStatus) {
        if (newStatus == menuBar.fullScreen) return true;
        h3::game::Prefs& prefs = data.early.startup.prefs;
        int32_t bpp = 0, width = 0, height = 0;
        const bool haveDc = startupHost.DesktopDeviceCaps(&bpp, &width, &height);
        const bool desktopOk = h3::game::GetDesktopInfo(prefs, haveDc, bpp, width, height);
        int32_t status = newStatus;
        bool changed = true;
        if (status == 0 && !desktopOk) {
            status = 1;
            changed = false;
        }
        prefs.config.window.fullScreen = status;
        platform.SetFullscreen(status != 0);
        DisplayToggled();
        h3::game::WritePrefsToRegistry(prefs, startupHost);
        if (HWND w = static_cast<HWND>(platform.Hwnd())) {
            RECT r;
            GetWindowRect(w, &r);
            Log(std::string(platform.Fullscreen() ? "full screen" : "windowed") + (changed ? "" : " (the desktop refused)") +
                ": the window " + std::to_string(r.right - r.left) + "x" + std::to_string(r.bottom - r.top));
        }
        return changed;
    };
    h.normalDialog = [this](const char* text) {
        h3::ui::screens::NormalDialogArgs a;
        a.text = text;
        a.type = 1;
        RunNormalDialog(a);
    };
    h.appSpecific = [this](uint32_t command) -> long {
        if (appSpecificMenuCommand) return appSpecificMenuCommand(command);
        // No human turn on the screen (the menus, a computer's turn): Exit only; the game's commands need the turn's
        // worlds (not reproduced there).
        if (command == h3::adv::kMenuExit) {
            PostCloseMessage();
            return 0;
        }
        Log("menu command " + std::to_string(command) + ": no human turn (not reproduced)");
        return 0;
    };
    h3::ui::AppCommand(wParam, menuBar.fullScreen, h);
}

}  // namespace app
