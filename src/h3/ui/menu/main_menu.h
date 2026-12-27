#pragma once
// The main menu and the game type window (homm3-decomp mainmenu.cpp, gametypewindow.cpp; GOG addresses):
// TMainMenu constructor 0x4fb2a0, destructor 0x4fb660, doModal 0x4fb6e0, mainMenuHandler 0x4fb710;
// TGameTypeWindow constructor 0x4d54c0, destructor 0x4d5890, doModal 0x4d5910, gameTypeWindowHandler 0x4d5940.
// Both are full-screen heroWindows of five big buttons drawn over the menu background oldmain left on the screen; the
// handlers highlight the button under the pointer, show the right-click help (Help.txt blocks 0 and 1), ask before
// quitting and end the dialog with the button's id. oldmain's loop around them (doNewGame, doLoadGame, the commands)
// is in lobby_flow.h.
// The lobby-launched (DirectPlay lobby) paths: the host's hidden buttons and the main menu's ten-second auto start
// (MenuState::lobbyLaunched / dplayIsHost / lastDiskSpaceCheck).
#include <cstdint>
#include <string>

#include "h3/ui/screens/screen.h"
#include "h3/ui/widgets.h"
#include "h3/ui/window.h"

namespace h3::ui {
struct LetterMask;  // h3/ui/layer.h
}
namespace h3::ui::menu {

// What the menus call outside the window system and the screens' host.
class MenuHost {
public:
    virtual ~MenuHost() = default;
    // getAvailableDiskSpace 0x50c7a0: the free bytes of the game's drive.
    virtual uint32_t AvailableDiskSpace() = 0;
    // videoNeedsUpdate 0x597930 (the menu's background video has a new frame) and videoDrawRects 0x5979d0.
    virtual bool VideoNeedsUpdate() { return false; }
    virtual void VideoDrawRects() {}
    // videoPlaying 0x597990 (the menu's background video still runs: the credits scroll while it does).
    virtual bool VideoPlaying() { return false; }
    // videoDrawCurrentFrame GOG 0x597740 (congratsWait draws the video's frame before its columns).
    virtual void VideoDrawCurrentFrame() {}
    // videoNextFrame GOG 0x5976e0 (playFramedVideo decodes the first frame before its screen update).
    virtual void VideoNextFrame() {}
    // The letters of the menus' own entries (h3/ui/layer.h LetterMaker).
    virtual bool Letters(const std::string&, int, int, LetterMask&) { return false; }
    // The mod version's Mods window (h3/ui/mods/mods_window.h), from the Options menu (OptionsMenu).
    virtual void OpenMods() {}
    // Its graphics settings window, and whether the picture's settings changed so that the menu has to close for the
    // screen to be made anew (asked with every message; it may run a question of its own over the menu).
    virtual void OpenGraphics() {}
    virtual bool PictureIdle() { return false; }
    // HD.UI.MainMenu.ShowSysMenu: the system options window over the menu (MakeMenuSystemOptions), then writePrefs.
    virtual void OpenSystemOptions() {}
};

// Where the main menu and the game type window put their buttons. The buttons' pictures (mmenu*.def, gt*.def) have the
// menu background painted into them around the art, so each localized build of the exe has its own button rectangles,
// fitted to its own pictures: Reference is the GOG exe's (the diff tests' image), Russian the Russian SoD 3.2 exe's
// (Buka, Heroes3.exe 2,727,936 bytes). The pictures at another build's places show a band of mismatched background
// around every button. MegaPack: the places SUPER_RUS.DLL writes for the Russian MegaPack's pictures
// (mod::Options::superRus).
enum class MenuLayout : uint8_t { Reference, Russian, MegaPack };
inline constexpr int kMenuLayouts = 3;

struct MenuRect {
    int x, y, w, h;
};
// The places of one layout, in the exe's tables' order.
struct MenuPlaces {
    static constexpr int kButtons = 5;
    MenuRect mainMenu[kButtons];                       // g_mainMenuButtonRects GOG 0x63ff28: new, load, scores, credits, quit
    MenuRect gameType[kButtons];                       // g_gameTypeButtonRects 0x63e6b0: single, multi, campaign, tutorial, back
    MenuRect newLoad;                           // the game type window's new / load picture
    MenuRect setSod, setAb, setRoe, setCustom, setExit;  // the campaign set window's plates
};
const MenuPlaces& PlacesOf(MenuLayout layout);
// The layout the installed data's pictures were drawn for (the frame sizes of the main menu's five buttons): Russian
// when they are the Russian pictures' sizes, else Reference. MegaPack while its module is in force, whatever the sizes.
MenuLayout DetectMenuLayout(Ui& ui);

// The menus' globals (each the original's static or game field).
struct MenuState {
    bool noCdRom = false;         // g_noCdRom 0x698a2c
    int cdDriveNumber = 0;        // g_cdDriveNumber 0x69957c (5 RoE, 6 AB: the wrong edition)
    bool cdMessageShown = false;  // g_cdMessageShown 0x699674
    bool checkDiskSpace = true;   // g_checkDiskSpace 0x67fa64
    int mainMenuHover = -1;       // mainmenu.cpp g_lastImHoverId 0x67fa60
    int gameTypeHover = -1;       // gametypewindow.cpp g_lastImHoverId 0x6780f0
    int campaignSetHover = -1;    // campaign.cpp g_campaignSetHoverId 0x660dc8
    bool lobbyLaunched = false;   // g_lobbyLaunched 0x69d80c
    bool dplayIsHost = false;     // g_dPlay && g_dPlay->isHost() (TMainMenu's constructor with lobbyLaunched)
    uint32_t lastDiskSpaceCheck = 0;  // mainmenu.cpp g_lastDiskSpaceCheck 0x699678 (the lobby's start timer)
    bool isTutorial = false;      // game +0x1f69d m_isTutorial
    // The build whose button rectangles the menus use (the game: DetectMenuLayout; the diff tests: Reference).
    MenuLayout layout = MenuLayout::Reference;
    // The mod version's Options entry (not the original's: off in the diff tests): it stands third, the high scores take
    // the credits' place, and the credits are in the Options menu.
    bool optionsEntry = false;
};

struct MenuWorld {
    screens::ScreenWorld* screens = nullptr;  // the UI, the texts, NormalDialog, video pause/resume, music
    MenuHost* host = nullptr;
    MenuState* state = nullptr;
    Ui& UI() const { return *screens->ui; }
    screens::ScreenHost& Screens() const { return *screens->host; }
};

class MainMenu : public Window {
public:
    enum : int { kNewGame = 101, kLoadGame, kHighScore, kCredits, kQuit, kSaveGame, kRestart, kMainMenu };
    enum : int { kOptions = 121 };  // the mod version's entry (MenuState::optionsEntry)
    enum : int { kRebuildScreen = 122 };  // the dialog's return for MenuHost::PictureIdle, no widget
    explicit MainMenu(MenuWorld& world);
    ~MainMenu() override;
    // doModal: the "MainMenu" music, then the dialog; the command is the window manager's dialogReturn.
    void DoModal(bool fadeIn = false) override;
    // mainMenuHandler GOG 0x4fb710 (g_mainMenu is the running menu).
    static int MenuHandler(Message& msg);

    MenuWorld& world;
    bool showCdMessage = false;  // +0x4c
};

class GameTypeWindow : public Window {
public:
    enum : int { kSingle = 100, kCampaign, kMultiplayer, kTutorial, kBack, kNewLoad };
    GameTypeWindow(MenuWorld& world, bool loadGameMode);
    ~GameTypeWindow() override;
    void DoModal(bool fadeIn = false) override;
    static int TypeHandler(Message& msg);

    MenuWorld& world;
};

// The mod version's second level behind the main menu's Options, made as the game type window: Graphics, Mods, the
// credits and the way back. The two windows open over it; the credits and the way back end the dialog, as does
// MainMenu::kRebuildScreen.
class OptionsMenu : public Window {
public:
    enum : int { kGraphics = 130, kMods, kCredits, kBack, kTitle };
    explicit OptionsMenu(MenuWorld& world);
    ~OptionsMenu() override;
    void DoModal(bool fadeIn = false) override;
    static int OptionsHandler(Message& msg);

    MenuWorld& world;

private:
    bool LightUnder(int mouseX, int mouseY);  // the entry under the pointer is lit; true: another one than before
    int hover_ = -1;
};

// creditsWait 0x4edda0: the credits scrolled at (460, 10) while the menu's video plays (staff: Credits.txt's staff
// text, legal: its legal text).
void CreditsWait(MenuWorld& w, const char* staff, const char* legal);

// congratsWait GOG 0x4f3ab0: the five columns (labels: genrltxt 439, 440, 441, 442, 677; values: the days, the base
// score, the difficulty's name, the final score, the rank) in HiScore.fnt at y 450 and 540 over the video's current
// frame, then the wait while the video plays: a button or a key other than F4 ends it, each new video frame redraws
// the columns over it. difficulty: g_difficulty[g_game->m_setup.m_difficulty] (null: the index is past the table).
void CongratsWait(MenuWorld& w, const char* const labels[5], const char* difficulty, const char* rank, int base, int score,
                  int days);

// lostGame GOG 0x4ee2b0's wait (after the defeat video's open, the music and three half-second sound services): the
// input flushed, the video's frame drawn when it has a new one, then while the video plays: a key other than F4 or a
// button press ends it unless the game runs for the first time (g_firstTimeThrough); each new frame is drawn. true:
// ended by the player (the caller then does not wait for the music).
bool LostGameWait(MenuWorld& w, bool firstTimeThrough);

// What the menus' handlers show again of the buttons' column when HD's pictures are in use: HD widens the original's
// rectangles (0x4fc185, 0x4d5cee, 0x45724e) to the column of the menu's picture.
struct HdMenuColumn {
    static constexpr int kX = 0x1e0, kY = 0, kW = 0x140, kH = 600;
};

// playFramedVideo GOG 0x4ee1b0 (kb.cpp; the intro's 30 framed by introrim.pcx, the last campaign's 32): the frame
// picture (ResourceManager::GetBitmap16), the video opened at (80, 187) at its own size, not looping, not drawing its
// rects by itself, advancing (videoOpen(id, 80, 187, 0, 0, 0, 0, 1)), the picture drawn over the whole screen, the
// first frame (videoNextFrame), the input flushed and the screen updated; then while the video plays: the messages,
// a key other than F4 or a button press ends it unless the game runs for the first time (g_firstTimeThrough), a new
// frame is drawn (videoNeedsUpdate / videoDrawRects); the video closed and the picture disposed. A frame picture that
// does not load: the original draws through NULL (a fault): refused (false) before anything.
bool PlayFramedVideo(MenuWorld& w, int videoId, const char* frameName, bool firstTimeThrough);

}  // namespace h3::ui::menu
