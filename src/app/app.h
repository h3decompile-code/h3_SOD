#pragma once
// h3_game: the game on our code. App owns what initMainClasses and oldmain set up (the window manager, the input
// manager, the pointer, the game, the menus' state) and implements the hosts the ported subsystems call outside
// themselves (UiHost, screens::ScreenHost, menu::MenuHost, menu::LobbyHost). What the original does there through
// DirectDraw, the Miles sound system, Smacker/Bink and the Windows API is either our platform layer
// (app/platform.h) or a recorded stub (sound, music, video: re/notes/app.md lists them).
//
// oldmain 0x4ee3e0 (homm3-decomp kb.cpp) is ported in app/oldmain.cpp: the menu loop, doNewGame 0x4ef... with the game
// type window and the single-player lobby, doLoadGame, and the game itself (app/adventure.cpp).
#include <array>
#include <atomic>
#include <functional>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "app/game_data.h"
#include "app/host_effects.h"
#include "app/platform.h"
#include "app/win_wrappers.h"
#include "h3/av/poll_sound.h"
#include "h3/av/sound_manager.h"
#include "h3/adv/ai_player.h"
#include "h3/adv/menu_cheat.h"
#include "h3/adv/turn_duration.h"
#include "h3/av/game_sound.h"
#include "h3/av/video.h"
#include "h3/campaign/score.h"
#include "h3/ui/executive.h"
#include "h3/res/loader.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/menu/progress_bar.h"
#include "h3/game/victory.h"
#include "h3/mod/saved_rules.h"
#include "h3/ui/screens/system_options.h"
#include "h3/save/save_extension.h"
#include "h3/map/h3m_library.h"
#include "h3/map/newmap.h"
#include "h3/play/game_state.h"
#include "h3/campaign/campaign_file.h"
#include "h3/campaign/campaign_state.h"
#include "h3/ui/menu/campaign_brief.h"
#include "h3/ui/menu/campaign_window.h"
#include "h3/ui/menu/custom_campaign.h"
#include "h3/ui/menu/high_scores.h"
#include "h3/ui/menu/lobby.h"
#include "h3/ui/menu/main_menu.h"
#include "h3/ui/mouse_thread.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/screens/quest_log.h"
#include "h3/ui/screens/quick_views.h"
#include "h3/ui/screens/screen.h"
#include "h3/ui/window.h"
#include "h3/ui/hd_pictures.h"

namespace h3::combat {
struct Battle;
}
namespace h3::mod {
class ModRuntime;
}

namespace app {

class Av;
class Recorder;
struct RecordedPlace;
namespace replay {
class Player;
struct PlayOptions;
}  // namespace replay
namespace control {
class GameControl;
struct BattleAccess;
struct AdventureAccess;
}

struct Options {
    std::string gameDir;
    std::string exePath;
    std::string userDir;   // the writable folder (saves, generated maps): the game folder, as the original; h3_user only for the reference copy
    std::string commandLine;
    bool hidden = false;   // no visible window (the script's checks)
    bool firstStart = false;  // a hidden first start switches the mods on, as a visible one
    bool recommendedOutput = false;  // a hidden first start takes the monitor's recommended graphics, as a visible one
    bool menuBar = false;  // the exe's menu bar shown on the window (--menu); loaded and run either way
    std::string scriptFile;
    // A test plays, not a person: nothing outside the game's own window is opened or touched (Windows shows WinHelp's
    // absence as a page in the browser).
    bool Unattended() const { return hidden || headless || !scriptFile.empty(); }
    std::string logFile;
    int timeLimitMs = 0;   // quit after this long (0: none)
    // The generator's seed at the window's creation (appWndProc's WM_CREATE srand): the clock unless --seed N is given.
    // The headless mode never seeds (the end-to-end stand's game starts at holdrand 1).
    std::string viewerCommands;  // --viewer-commands: the test commands of a viewer opened from the menu
    bool fixedSeed = false;
    uint32_t seed = 0;
    std::string mapFile;   // g_mapFileName at start (the lobby selects it)
    // No window: the platform's headless mode (Platform::headless; the end-to-end test drives the game).
    bool headless = false;
    // The headless mode with h3_mod.ini in force, as in a game with a window (the network test's two games; tests/replay:
    // a live game recorded and repeated with the mods). Off: the headless stands set the options in force themselves.
    bool headlessMods = false;
    // The lobby's maps folder (default: <game>\Maps).
    std::string mapsDir;
    // The output options of the command line (gpu_layout.h), over h3_game.ini's [Output].
    OutputArgs output;

    // Sound and video (app/av.h): on with a visible window; `sound` forces it on (a hidden window), `noSound` off.
    // Never in the headless mode.
    // `mute` (and a hidden window, always): the playback runs silent (the driver's master volume 0).
    bool sound = false, noSound = false, mute = false;
    // h3_game keeps the registry in memory, so every start would be the original's first run (its Bink speed test and
    // the intro that cannot be skipped): firstRun asks for that; otherwise a start is a later one (oldmain's intro,
    // skippable, unless the command line's /I0).
    bool firstRun = false;
    // The control API's pipe (app/control, re/notes/mcp-control.md): --control NAME serves \\.\pipe\NAME. Empty: off.
    std::string controlPipe;
    std::shared_ptr<replay::PlayOptions> replay;  // --replay FOLDER: a recording is watched (app/replay/player.h)
    std::string recycleFolder;  // --recycle-to FOLDER: a deleted recording goes there and not into the recycle bin (tests)
    std::string recordFolder;  // --record FOLDER: the live game recorded there (app/recorder.h)
    // Third-party mods (app/mods.cpp, docs/mod-settings.md): the folder of the mod packages (--mods; default
    // <game>\H3SOD_Data\Mods).
    std::string modsDir;
};

// objects.txt's records (TObjectTypeTable) and their image names.
struct ObjectsTable {
    std::vector<h3::map::ObjectTypeRecord> records;
    h3::map::ObjectImageRegistry images;
    bool tried = false, ok = false;
};

class App : public h3::ui::UiHost,
            public h3::ui::screens::ScreenHost,
            public h3::ui::menu::MenuHost,
            public h3::ui::menu::LobbyHost,
            public h3::ui::menu::CampaignHost,
            public h3::ui::menu::CustomCampaignHost,
            public h3::ui::menu::CampaignBriefHost,
            public h3::ui::DialogTextSource,
            public h3::ui::MouseThreadHost {
public:
    explicit App(Options o);
    ~App() override;
    int Run();  // WinMain's body after the window: earlySetup, then oldmain

    void Log(const std::string& line);

    // --- UiHost / InputHost ---
    uint32_t Time() override { return platform.Time(); }
    void Blit(int left, int top, int right, int bottom) override { platform.Present(left, top, right, bottom); }
    void CanvasChanged(int x, int y, int w, int h, bool beyond) override { platform.SetCanvas(x, y, w, h, beyond); }
    // Window code's mouseManager::setPointer(frame, DEFAULT_SET): every such call in the original names the default
    // set, so a dialog over the combat screen gets the arrow, not the combat set's frame.
    void SetPointer(int frame) override { SetPointer(frame, 0); }
    void ShowPointer(bool on) override;
    void HidePointer() override;
    int TakeWheel() override { return platform.TakeWheelNotches(); }
    void QuickViewPointer(bool on) override { platform.QuickViewPointer(on); }
    bool VideoPlaying() override;           // videoPlaying 0x597990 (UiHost and MenuHost)
    void VideoDrawCurrentFrame() override;  // videoDrawCurrentFrame 0x597740
    void ClickSound() override;             // button::select's click sample
    bool DoubleClick(bool byClock) override;
    void HelpPopup(const char* text) override;
    int DialogPlayer() override { return world.localPlayer; }
    void ResourceHelp(int resource, int qualifier) override;
    int CurrentQualifiers() override { return platform.Qualifiers(); }
    bool VirtualKeyHeld(int virtualKey) override { return platform.KeyHeld(virtualKey); }
    // HD.UI.Ext.TextEditBox (app/hd_window.h). Headless: neither the keyboard's layout nor the clipboard is touched.
    // A recording knows what the key typed: it is played the same under any layout.
    int LayoutCharacter(int virtualKey, bool shift) override;
    int typedCharacter = -1;  // the tests' stand: what the recorded key typed; -1: not said
    bool ReadClipboard(std::string& text, int maxChars) override {
        return !opt.headless && app::ReadClipboard(platform.Hwnd(), text, maxChars);
    }
    bool WriteClipboard(const std::string& text) override {
        return !opt.headless && app::WriteClipboard(platform.Hwnd(), text);
    }
    void OpenWebAddress(const std::string& address) override {
        if (opt.Unattended()) return Log("web address: not opened in a test run");
        app::OpenWebAddress(platform.Hwnd(), address);
    }
    // pollSound GOG 0x4ed490 (h3::av::PollSound over the app): the re-entry latch g_inPollSound, the colour-cycling arm
    // (g_timers[7]: 110 ms while g_combatActive is 1 or 3, else 200) and the 60 ms arm (g_timers[5]: pollRemote, the
    // turn timer's checkForWarning), which the adventure screen sets (onPoll).
    void PollSound() override;
    std::function<void()> onPoll;         // pollRemote GOG 0x5546b0
    std::function<void()> onTurnWarning;  // CTurnDuration::checkForWarning GOG 0x557af0 on g_turnDuration
    // TAdventureMapWindow::animateBottomView GOG 0x402b90 on g_advManager->m_advWindow (normalDialogHandler's (1)); unset
    // while there is no adventure window (the handler's g_advManager && m_advWindow test).
    std::function<void(bool inBackground)> advAnimateBottomView;
    // The colour-cycling arm's tilesets: the adventure screen's water, lava and rivers (ui::advmap::AdvMapCycleSprite /
    // CycleAdvMapSprite), set while the map is open; colorCyclingEnabled is g_colorCyclingEnabled GOG 0x67f574.
    std::function<bool(h3::av::CycleSprite)> hasCycleSprite;
    std::function<void(h3::av::CycleSprite, int32_t, int32_t)> colorCycle;
    bool colorCyclingEnabled = true;
    // g_inPollSound GOG 0x699578, g_timers[7] / g_timers[5] (only pollSound reads and writes those two slots).
    h3::av::PollSoundState pollState;
    // g_combatActive GOG 0x698a18: the battle's StartGlobals::combatActive while a battle runs (open's m_combatCycleType
    // .. close's 0), else none (0).
    const int32_t* combatActive = nullptr;
    void ProcessWindowsMessage() override;
    void MouseCoords(int& x, int& y) override { platform.MouseCoords(x, y); }
    // The window's menu bar (h3/ui/menubar.h; app/app_menu.cpp): the exe's menus (earlySetup's LoadMenuA of the exe
    // loaded as a data file) on a visible window; none headless (MenuBar() null, the calls do nothing).
    void SetNoDialogMenus(int on) override;  // setNoDialogMenus GOG 0x4f81e0
    // The keyboard handler's F1 / F4 (keyboardMessageHandler GOG 0x4ec0e0): appCommand(g_hwndApp, WM_COMMAND, Help /
    // Full Screen, 0), run as the menu's commands are (after the dispatch). Headless: nothing (no window).
    void KeyCommand(int scanCode) override;
    h3::ui::MenuBarState* MenuBar() override { return menuBarOn ? &menuBar : nullptr; }
    void KbChangeMenu(uint32_t menu) override;  // kbChangeMenu GOG 0x4f8180
    void CheckMenuItem(uint32_t id, uint32_t flags) override;
    h3::ui::MenuBarState menuBar;
    bool menuBarOn = false;
    void* exeModule = nullptr;  // the exe as a data file (its menus and the About box)
    // advManager::open's menus: a multiplayer game's 0x6e / 0x70, else with the cheat menus 0x6f / 0x71 loaded again
    // (the earlier handles kept, as the original), then kbChangeMenu(g_dfltMenu).
    void AdvOpenMenus(bool multiplayer);
    // appCommand GOG 0x4f8060 for a WM_COMMAND of the menu (Platform::command); its default arm is
    // handleAppSpecificMenuCommands GOG 0x4f4350 in the running game (app/adventure.cpp: Game's human turn, the
    // battle on the screen), set by the game while it runs.
    void MenuCommand(unsigned wParam);
    std::function<long(uint32_t command)> appSpecificMenuCommand;
    // The battle on the screen fills the combat manager's part of a menu command (its heroes, side, debug flags,
    // cheatKillSide, placeAllObstacles, drawFrame) while it runs (app/combat.cpp); unset: the manager is not active.
    std::function<void(h3::adv::MenuCheatWorld& w)> battleMenuWorld;
    // The inactive combat manager's debug flags (+0x13d74) and m_backgroundDrawn: the menu toggles them between battles
    // (the next battle's initNonVisualVars clears them).
    std::array<uint8_t, 3> idleCombatFlags{};
    int32_t idleBackgroundDrawn = 0;
    void PostCloseMessage();  // PostMessageA(g_hwndApp, WM_CLOSE, 0, 0)
    void OpenMenuBar();   // after earlySetup: the exe module, the menus' handles from initVars
    void CloseMenuBar();  // appExit's cleanUpMenus GOG 0x4f4b50, the exe module freed

    // --- ScreenHost ---
    int NormalDialog(const h3::ui::screens::NormalDialogArgs& a) override;
    bool TurnExpired() override { return turnDuration.IsExpired(TurnWorld()); }
    // townManager::setupTown's g_turnDuration.pause() / resume() (CTurnDuration GOG 0x557dd0 / 0x557df0).
    void TurnTimerPause() override { turnDuration.Pause(TurnWorld()); }
    void TurnTimerResume() override { turnDuration.Resume(TurnWorld()); }
    // normalDialogHandler's network arm: with g_remoteOn, g_dPlay and g_dPlay's message handler,
    // CNetMsgHandler::checkHandleNet(1, &received) then getAbortPopupMsg (abort: a message waits for the box to close).
    // False when there is no handler to ask. The handler is dialogNetHandler, set by the screen that owns it.
    virtual bool DialogNetCheck(uint8_t& received, bool& abort);
    // The network message handler g_dPlay holds while a box is open (advManager::open's setNetMsgHandler: the adventure
    // screen's network game): checks the queue in the popup mode, sets received, returns getAbortPopupMsg() != NULL.
    std::function<bool(uint8_t& received)> dialogNetHandler;
    bool PlayerRecord(int player, std::array<uint8_t, 0x168>& record) override {
        return playerRecord && playerRecord(player, record);
    }
    void SetPointer(int frame, int set) override;
    void ViewArmy(int hero, int slot, int x, int y, bool showDismiss, bool rightMouse) override;
    void ViewCreatureCentered(int creature, int x, int y, bool buttons, bool quickView) override;
    void ViewArmyOf(const h3::town::ArmyRef& group, int slot, int hero, int town, int x, int y, bool showDismiss,
                    bool rightMouse) override;
    void MoraleInfo(int hero, int type) override;
    void LuckInfo(int hero, int type) override;
    void QuestLog(int player) override;
    void QuickHero(int hero) override;
    void SplitArmy(int hero, int srcSlot, int destSlot) override;
    void SplitArmyBetween(int srcHero, int srcSlot, int destHero, int destSlot) override;
    void AdvButtons(bool enable) override;
    void AdvBottomView() override;
    void ViewCreature(int creature, int x, int y, bool buttons, bool quickView) override;
    int HeroMagicTerrain(int hero) override;
    int BuyBuild(int building, bool infoOnly, bool quickView) override;
    void VideoPlay(int index, int x, int y) override;
    void VideoOpen(int id, int x, int y, int w, int h, int a6, int a7, int a8) override;
    void VideoClose() override;
    void VideoPause() override;
    void VideoResume() override;
    // SoD_SP's option window (F12), its colours (Ctrl + F12); `inBattle`: opened over a battle, told what changed.
    void SodSpOptions(bool colours) override { SodSpOptions(colours, {}); }
    void SodSpOptions(bool colours, const std::function<void(int option)>& inBattle);
    void VideoRestart();  // videoRestart GOG 0x597900
    // openCampaignVideo (kb.cpp, inlined at each site): videoOpen(33, 0, y, 800, 600, 1, 0, 1), y by the data's
    // edition (Av::CampaignVideoY; 0 without the playback host).
    void OpenCampaignVideo();
    // playFramedVideo GOG 0x4ee1b0 (app/oldmain.cpp): the intro's and the last campaign's framed video.
    void PlayFramedVideo(int videoId, const char* frameName);
    void ThievesGuild(int numGuilds) override;
    int HeroView(int hero, int noDismiss, int alreadyFaded, bool quickView) override;
    // SoD_SP's look at a hero from a battle (0x10022990): the hero screen, where nothing can be changed.
    void LookAtHero(int hero);
    void LookAtTavern();
    bool lookOnly = false;
    void SelectHero(int hero) override { if (onSelectHero) onSelectHero(hero); }
    void QuickViewRecruit(int creature, int count) override;
    void QuickTown(int town) override;
    void University(int hero) override;
    int TownGate(int town) override;
    void SkeletonTransformer(int hero, int town) override;
    // The screens' cached samples (the skeleton transformer's death samples): ResourceManager::GetSample,
    // soundManager::memorySample / stopSample, the resource's dispose.
    void* GetSample(const char* name) override;
    void MemorySample(void* sample) override;
    void StopSample(void* sample) override;
    void DisposeSample(void* sample) override;
    void SplitStacks(int srcHero, int srcTown, int srcSlot, int destHero, int destTown, int destSlot, bool srcRestricted,
                     bool destRestricted) override;
    void StartMusic(const char* name) override;
    // CChatManager's samples (init 0x5537b0: chat.wav, playexit.wav, sysmsg.wav, timeover.wav, playcome.wav by
    // ui::advmap::ChatSample) through memorySample: a handle of ours (0: none) and whether it still plays
    // (getSampleInfo(handle, SAMPLE_INFO_PLAYING)).
    uint32_t ChatMemorySample(int sample);
    bool ChatSamplePlaying(uint32_t handle);
    std::vector<uintptr_t> chatHandles;  // the Miles handles (h3::av::MilesHandle)
    int32_t LoadPlaySample(const char* name) override;
    void WaitEndSample(int32_t sample) override;
    std::vector<h3::av::Sample2> playedSamples;  // LoadPlaySample's handles (x64 blocker N6: pointers, not dwords)

    // --- MenuHost ---
    // getAvailableDiskSpace GOG 0x50c7a0 (app::GetAvailableDiskSpace): the current drive's free bytes, through
    // `getDiskFreeSpace` (null: the system's GetDiskFreeSpaceA; the E2E stand sets its fixed drive).
    // The original counts the bytes in 32 bits: a drive with a little over a multiple of 4 GB free is told to be full, by the chance of the
    // day. A run without a user has a drive with room.
    uint32_t AvailableDiskSpace() override {
        constexpr uint32_t kRoom = 0x7ffff000;
        return opt.Unattended() && !getDiskFreeSpace ? kRoom : app::GetAvailableDiskSpace(getDiskFreeSpace);
    }
    app::GetDiskFreeSpaceFn getDiskFreeSpace = nullptr;
    // The Options menu's Mods entry (and the system options window's): the Mods window over the screen.
    // The menus' own entries' letters (app/menu_letters.cpp).
    bool Letters(const std::string& text, int size, int spacing, h3::ui::LetterMask& out) override;
    void OpenMods() override { OpenModsWindow(); }
    void OpenGraphics() override { OpenGraphicsWindow(); }
    // The recordings (app/replay/replay_menu.cpp), from the load window's tab.
    bool ReplaysListed() override;
    h3::ui::menu::SaveReplay ReplayOf(const std::string& dir, const std::string& name) override;
    Watched WatchReplay(const std::string& dir, const std::string& name) override;
    bool toMainMenu = false;  // a replay was watched and closed: no window for loading again
    // The recording of the game being played (app/recording_switch.cpp): the switch is of this game only, no setting keeps it.
    bool RecordingOn() const;
    std::string RecordingForbidden();  // why a game cannot be recorded now, in the game's code page; empty: it can
    void RecordNewGame();                         // off
    void RecordLoadedGame(const std::string& save);  // on when a recording knows the save, and goes on in it; else off
    void RecordFromHere();                        // a replay played on: on
    void RecordLeftGame();                        // to the menus
    Watched WatchRecording(const std::string& file, const std::string& save);
    void DrawMenuBackground();  // the menus' picture alone, onto the screen
    std::string RecordingsFolder() const;
    void OpenSystemOptions() override;  // HD.UI.MainMenu.ShowSysMenu
    // Third-party mods (app/mods.cpp): the packages of the mods folder loaded and validated (errors logged, a broken
    // mod disabled), their texts added, h3_mod.ini read; the Mods window run modally and h3_mod.ini written after a
    // change.
    void LoadMods();
    void RefreshTextColours();  // after the HD Mod group was switched on or off
    // Before the archives open: HD's file options (Options::Hd::commonFiles, defFallback, lodNotFoundOff, textFilesBugs,
    // firstRunDefaults) and the packs in use from h3_mod.ini, as HD installs them before the game's start-up. The other options come with LoadMods.
    void ApplyFileOptions();
    // HD's fopen hook 0x619691 for the files the game reads itself (maps, saves, campaigns): a file of HD's folders
    // with the same name is read instead. Reading only: HD would also write a save into such a file.
    std::string HdFile(const std::string& path) const;
    // The Mods window, callable from any screen (the main menu, the system options window, later the built-in
    // settings window's Mods button: docs/mod-settings.md 14.2).
    bool AskYesNo(const std::string& question);  // the game's question box: Yes
    void OpenModsWindow();
    // --- the graphics settings (app/graphics.cpp) ---
    void ReadOutputSettings(const std::string& ini);
    bool OpenGraphicsWindow();  // true: closed for a change that needs PictureIdle's caller
    // Asked again and again by the main menu and the adventure screen's loop while nothing is open over them: runs the
    // question "keep these settings?" that waits, opens the graphics window again after its change, and says whether the
    // screen has to be rebuilt.
    bool PictureIdle() override;
    void PictureWindows();
    void RebuildScreen();  // with no window open
    void ResizeScreen();   // under open ones (Game::RebuildScreen): the same colours, another size
    // Block B0 part 3: HD's system options check box "Show object messages": the HD group's skipMapMessages row set
    // (the option follows through the store's listener) and h3_mod.ini saved, as HD writes UI.AdvMgr.SkipMapMsgs.
    // The player's own set put aside while the mod's is in force: ask before a new one takes its place (a window), or keep
    // it with this change in it (a key in a battle, HD's menu of the map: a question there would be in the way).
    enum class OwnSet { kAsk, kKeep };
    void SetHdSwitch(const char* key, bool h3::mod::Options::Hd::*member, bool on, OwnSet own);
    // A mod's quick panel (14.1); OpenModPanelForKey: the panels whose hotkey is this key press (the adventure
    // screen's keys come first: a chord the game uses opens nothing); true when one opened.
    void OpenModPanel(int mod, int panel);
    bool OpenModPanelForKey(int scanCode);
    void FlushModLog();     // the mod runtime's lines into the log
    void SyncModContext();  // the store's game context from gameReady
    // The built-in groups SoD_SP and HD Mod (h3/mod/builtin_options.h) drive h3::mod::Current(): applied at start-up,
    // on each change of a value and when a group switches. A new game (newMap, loadGame, a campaign scenario) ends
    // the previous game's copy of the rules (a mid-game change goes back to the menu's value), takes the new copy
    // and puts the Naga Bank's table as read back before SoD_SP's NagaBank (which acts per new game here).
    void ModsBeforeGame();
    void EndModGame();
    // What follows the game's data in a save (docs/save-extension.md), only while SoD_SP or HD Mod is on: a loaded
    // save's part taken (the game's own rules restored, HD's tail and unknown entries kept), and the part to write.
    void TakeSaveTail(const std::vector<uint8_t>& afterGame);
    std::vector<uint8_t> SaveTailToWrite(bool transfer) const;  // transfer: a file for the other players
    std::vector<uint8_t> HdTailToWrite() const;
    h3::save::SaveTail saveTail;
    h3::mod::RuleChangeDays ruleChangeDays;
    // A network game's rules, the host's (h3/mod/net_rules.h): put into the game's copy at once and at every game that
    // comes over the network after it. Empty outside a network game.
    void SetNetRules(const std::vector<h3::save::SavedRule>& rules);
    void UseNetRules();
    std::vector<h3::save::SavedRule> netRules;
    void DriveOptionsFromMods();   // the store's events and the game's mode wired to h3::mod::Current()
    bool modsDriveOptions = false;  // not in the headless stands (their tests set the options themselves)
    std::vector<h3::game::CreatureBankSetup> banksAsRead;  // the creature bank table before any option
    std::string modIniPath;  // UTF-8, as ModStore takes it
    std::unique_ptr<h3::mod::ModRuntime> modRuntime;  // loads and unloads mods as their switches change
    // The menu's videos play through the playback host (app/av.h); without it, while the credits run, a
    // 15-frames-per-second tick stands for their video (creditsWait scrolls once per video frame and ends when the
    // video stops).
    bool VideoNeedsUpdate() override;
    void VideoDrawRects() override;
    void VideoNextFrame() override;
    bool creditsRunning = false;
    uint32_t lastVideoFrame = 0;

    // --- LobbyHost ---
    bool MapFileGone();  // the current scenario's map file is not there (HD asks before a restart)
    std::vector<std::string> FindFiles(const std::string& dir, const char* spec) override;
    std::vector<std::string> FindFolders(const std::string& dir) override;
    bool FolderExists(const std::string& dir) override;
    std::string DiskDir(const std::string& dir) const;  // where a directory of the lobby ("maps", "games\a") is
    std::vector<std::pair<std::string, int32_t>> FindFilesWithTimes(const std::string& dir, const char* spec) override;
    std::unique_ptr<h3::map::MapFile> OpenGz(const std::string& dir, const std::string& name) override;
    bool FileTime(const std::string& dir, const std::string& name, uint64_t& time) override;
    void LocalTime(uint64_t time, int out[5]) override;
    void MouseThread(bool on) override;
    // getGameVersion (inlined into the lobby window's constructor): the ProductVersion of the exe (app::FileVersionInfo,
    // TFileVersionInfo GOG 0x5eeda0 / 0x5eee00, its destructor GOG 0x5eedf0 at the local's scope end), "" when it has
    // none. The exe is the original's (App::opt.exePath, "4.0" for the GOG exe), not h3_game.exe: GetModuleFileNameA(0)
    // names the running exe, which is the original's in the original. Read once.
    const char* GameVersion() override;
    bool gameVersionRead = false;
    std::string gameVersionText;  // getGameVersion's text
    // startMouseThread's primitives (h3/ui/mouse_thread.h). The platform's pointer is the system cursor, which follows
    // the mouse by itself: processMouse's checkUpdate (the software pointer redrawn at the mouse) has nothing to do,
    // so no thread is started; the event and the thread only exist as the state's flags.
    void SetThreadPointer(int frame, int set) override { SetPointer(frame, set); }
    bool CreateEndEvent() override { return true; }
    void ServiceSounds() override;  // soundManager::serviceSounds GOG 0x59a7d0 (the playback host's)
    bool BeginThread() override { return true; }
    void SignalEnd() override {}
    void WaitThread() override {}
    void CloseThread() override {}
    void CloseEndEvent() override {}
    h3::ui::MouseThreadState mouseThread;  // g_mouseThread / g_endMouseThreadEvent
    void ProgressBar(bool show) override;
    void UnloadProgressBar() override;
    // The loading screen's progress bar (kb.obj's g_loadBar, g_progDots, g_progressCount).
    h3::ui::LoadingProgressBar loadingBar;
    // The executive's manager list (h3/ui/executive.h) over stand-ins for the managers h3_game runs with its own loops:
    // they open at the priority they are given.
    class ManagerNode : public h3::ui::BaseManager {
    public:
        int Open(int newPriority) override {
            priority = newPriority;
            status = kStatusActive;
            return 0;
        }
        void Close() override { status = 0; }
    };
    h3::ui::Executive executive;
    ManagerNode mouseNode, windowNode, advNode, combatNode;
    // gameUnsaved GOG 0x4f4310's managers: the adventure manager's and the town manager's status while they exist
    // (g_advManager / g_townManager; set by their screens), the battle's is combatNode's.
    const int* advManagerStatus = nullptr;
    const int* townManagerStatus = nullptr;
    // appWndProc GOG 0x4f7c00's WM_CLOSE: during a game (gameUnsaved) videoPause, normalDialog(GENERAL_TEXT_QUIT, 2:
    // yes / no), videoResume; the window closes on ACCEPT. Outside a game it closes at once. true: close.
    bool CloseQuestion();
    bool NewMap(const std::string& path, const std::string& name, const std::array<int32_t, 8>& heroFaces,
                int gameVersion) override;
    bool NewMapWith(const std::string& path, const std::string& name, const std::array<int32_t, 8>* heroFaces,
                    int gameVersion);
    bool ReadGz(const std::string& dir, const std::string& name, std::vector<uint8_t>& data, size_t* errorAt,
                size_t most) override;
    void RemoveFile(const std::string& dir, const std::string& name) override;
    void LoadGame(const std::string& filename) override;
    void LoadGameFrom(const std::string& dir, const std::string& name) override { LoadGame(DiskDir(dir) + "\\" + name); }
    int GenerateRandomMap(h3::rmg::GeneratorRequest& request, const std::string& path,
                          h3::rmg::ProgressBar* progress) override;
    // HD's templates (_HD3_Data\\Templates) and the scenario window's choices, kept in h3_game.ini.
    std::vector<std::string> HdTemplates() override;
    void ReadRmgTable(const std::string& templateName, h3::res::TextTable& table) override;
    std::vector<int32_t> LoadScenarioSettings() override;
    void SaveScenarioSettings(const std::vector<int32_t>& settings) override;
    std::tm UtcNow() override;

    // --- DialogTextSource ---
    std::string BuildingName(int townType, int building) override;
    std::string ArtifactName(int artifact) override;
    std::string SpellName(int spell) override;
    std::string ColorName(int player) override;
    std::string StatName(int stat) override;
    std::string ArmyName(int creature, int count) override;
    std::string SkillLevel(int level) override;
    std::string SkillName(int skill) override;
    std::string PerDayFormat() override;
    std::string OneLevelBonus() override;
    std::string SpellPointsLabel() override;

    // normalDialog 0x4f6570 with doNormalDialog 0x4f6990 and its handlers (kb.cpp): the box built by the ported
    // layout (h3/ui/normal_dialog.h), run modally. The result is the window manager's dialogReturn.
    int RunNormalDialog(const h3::ui::screens::NormalDialogArgs& a);
    // doNormalDialog 0x4f6990 over a filled and measured box (normalDialog's and extendedDialog's second half).
    int DoNormalDialog(const h3::ui::NormalDialogInfo& info);
    // extendedDialog(text, resources, x, y, timeout) 0x4f7690 (kb.cpp): the rewards in pages of eight icons, each page
    // a doNormalDialog of the 256x128 box with the text at (25, 30); only the first page shows the text.
    void RunExtendedDialog(const std::string& text, const std::vector<std::pair<int32_t, int32_t>>& rewards, int x = -1,
                           int y = -1, int timeout = 0);
    // A dialog the visits and the turn recorded (h3/adv/recorded_dialog.h), shown as the original's own window: a
    // normalDialog, extendedDialog's rewards, the shipyard (doShipyard) or the town screen (townScreen(town)); the
    // bottom view's message is not a window. A record no window stands for is logged, never a box without a button.
    // The result is the window manager's dialogReturn.
    int32_t ShowRecordedDialog(const h3::game::EndGameDialog& e, const std::function<int(int32_t)>& townScreen);
    // Called with every normalDialog's arguments before its box is built, and with every extendedDialog's text and
    // rewards (the end-to-end test records them).
    std::function<void(const h3::ui::screens::NormalDialogArgs&)> onNormalDialog;
    std::function<void(const std::string&, const std::vector<std::pair<int32_t, int32_t>>&)> onExtendedDialog;
    // Called with every normalDialog's answer (the window manager's dialogReturn when its box closes).
    std::function<void(int32_t)> onNormalDialogAnswer;
    // Every mouseManager::setPointer(frame, set) (the end-to-end test keeps the shape it leaves).
    std::function<void(int, int)> onSetPointer;
    // Every log line (the end-to-end test takes a refusal - "not reproduced", "refused" - as a failure).
    std::function<void(const std::string&)> onLog;
    // Host effects (app/host_effects.h, parity P2): every sound, music and video request in the original's terms,
    // recorded before the playback host is asked (with or without one: the headless App records what a window with
    // sound would play). The Sound* calls below record, then forward to av when there is one.
    std::function<void(const std::string&)> onHostEffect;
    // A sample requested while soundManager::m_playSounds is 0 (the computers' turns) is marked "silent ".
    void HostEffect(const std::string& record) {
        if (onHostEffect) onHostEffect(!playSounds && fx::Kind(record) == "sample" ? "silent " + record : record);
    }
    void SoundLaunchSample(const char* name, int32_t maxTime, int32_t channel);
    void SoundStartMp3(const char* name, int32_t loopCount, bool stopSamples);
    h3::av::Sample2 SoundLoadPlaySample(const char* name);
    // soundManager::memorySample of a loaded sample (its name and the channel, volume and loop its caller set), or of
    // a sample named only (the headless App loads none: the record still says what the original plays).
    void SoundMemorySample(h3::res::SampleResource* sample);
    h3::av::MilesHandle SoundMemorySampleHandle(h3::res::SampleResource* sample);  // the same, its handle
    void SoundMemorySampleNamed(const char* name, int32_t channel, int32_t volume, int32_t looping);
    // soundManager::switchAmbientMusic(id) GOG 0x59a1e0: startMP3(g_terrainMusic[id - 2], 0, 0) for ids 2..10.
    void SoundSwitchAmbientMusic(int32_t musicFileId);
    void SoundStopAllSamples(bool stopMusicToo);
    void SoundStopMp3();
    std::function<void()> musicNow;  // asks for the music that plays once more; empty: none does
    // What the game asked of the music last, heard or not: the viewer keeps to it (SoundAgain, KeepMusic).
    struct Music {
        enum Kind : uint8_t { kNone, kStops, kPlays } kind = kNone;
        std::string name;
        int32_t loops = 0;  // 0: without end
        bool stopSamples = false;
    } asked;
    void AskMusic(Music m);
    void KeepMusic();                    // at the viewer's pumps: what plays is what was asked for
    std::function<void()> battleMusic;   // HD's theme once the opening sound has ended, for a battle that is paused there
    // appWndProc's WM_ACTIVATEAPP arm (GOG 0x4f7c00): pauseSamples (the music too) and videoPause when another program
    // comes to the front, resumeStream, resumeSamples and videoResume when ours is back; no video part in a network
    // game (g_remoteOn).
    void Activated(bool active);
    bool deactivated = false;  // g_appDeactivated
    bool foreground = true;    // g_foregroundApp: false, no track starts and the map does not scroll at the edges
    void SoundResumeStream();  // soundManager::resumeStream GOG 0x59ac00 (a host effect)
    // soundManager::musicPlaying GOG 0x59a3f0 (no request: a query; 0 without the playback host).
    bool SoundMusicPlaying();
    // The computers' turn music without a playback host (Av is the sink when it runs): startAITheme's request recorded.
    // The logic's sound sink (h3/av/game_sound.h: the computers' music, the adventure logic's samples), set for the
    // App's whole life: the one seam where those requests are recorded (App::Sound*) before av plays them.
    struct GameSoundSeam : h3::av::GameSoundSink {
        App& app;
        explicit GameSoundSeam(App& a) : app(a) {}
        void PlayAiTheme(int32_t drawn) override;
        void SetPlaySounds(int32_t on) override;
        void LaunchSample(const char* name, int32_t maxTime, int32_t channel) override;
        int32_t LoadPlaySampleHandle(const char* name) override;
        void WaitEndSampleHandle(int32_t handle, int32_t milliWait) override;
        void ClearSampleHandle(int32_t handle) override;
    };
    // soundManager::m_playSounds (+0x84): 1 once the sound manager is open (the original on a machine with sound; the
    // end-to-end stand gives the image the same), 0 during the computers' turns (turnOnAIMusic / turnOffAIMusic).
    int32_t playSounds = 1;
    bool soundHeld = false;  // what goes on is heard, nothing of the game is: the viewer plays ahead unseen
    GameSoundSeam gameSound{*this};
    // advManager::m_lastTerrain while the adventure screen is open (the briefing's end switches its music back).
    std::function<int32_t()> advLastTerrain;
    // While the adventure screen is open: its animation tick (advManager +0x100) and a redraw of the map's view
    // (completeDraw). The end-to-end test aligns the tick where the walk's animation (not ported) let it drift.
    int32_t* mapAnimCounter = nullptr;
    const uint8_t* curHeroMobile = nullptr;  // the turn context's advManager +0x20c (the E2E stand's trace)
    // The CRT's time() where the game reads it (the random map's seed); set: the end-to-end test's clock.
    std::function<int32_t()> timeSeconds;
    // The adventure screen is open: `run` with the current hero down on its cell, as in a saved game; all is put back after it.
    std::function<void(const std::function<void()>& run)> withHeroOnCell;
    std::function<void()> redrawMapView;   // the replay viewer's: the map, the radar and the windows over them
    std::function<void()> redrawMapAlone;  // the end-to-end test's: as the original's completeDraw, the radar stays as the game left it
    std::function<void()> redrawBattle;  // a shown battle runs: its whole frame drawn again
    // The surface has another size now: the battle's panels are placed on it; its window drawn (false: it is not the battle's).
    std::function<void()> battleResized;
    std::function<bool(const h3::ui::Window& w)> drawBattleWindow;
    // The adventure screen is open and the game waits: the screen of the window's new size at once, whatever is open over the map. False:
    // something stands there that is made for its size; it is remade when only the map is open (AdvManager::Main).
    std::function<bool()> resizeOpen;
    // While it waits for the player's order: everything of the fight itself (not the game around it), and the fight as
    // it was then. False: it cannot be put back.
    // The same of the open map while it waits for its player: the turn's session, the view, the window's lists and buttons.
    std::function<std::shared_ptr<const void>()> keepMap;
    std::function<bool(const void* kept)> putMap;  // after the game's own state was put back; false: another turn's
    std::function<std::shared_ptr<const void>()> keepBattle;
    std::function<bool(const void* kept)> putBattle;
    // advManager::bvMessage GOG 0x416210 on the open adventure screen (the game transfer's line; null: no screen).
    std::function<void(const char* text)> bvMessage;
    // While the adventure screen is open: advManager's bottom view (+0x394 type, +0x398 override), the hover's view
    // cell (+0xec, +0xf0) and the click's command (+0x40) - the end-to-end test's check of a town screen's return
    // (MC-Q8-2).
    std::function<std::array<int32_t, 5>()> advReturnFields;
    std::function<int(int town)> onTownGate;  // the town screen's Castle Gate (the adventure game's)
    // heroView's adventure-manager parts (trimLoopingSounds, demobilizeCurrHero, reseed, the dismissal; the
    // adventure game's while it runs; HeroView fills the rest of the frame).
    h3::ui::screens::HeroViewFrame heroViewHooks;
    std::function<void(int hero)> onSelectHero;  // HD's meeting closed with "select the right hero" (the adventure game's)
    std::function<void()> onHeroViewDone;  // the adventure game's worlds refreshed after the window
    // The players' whole records during an adventure (ScreenHost::PlayerRecord; set by the adventure game).
    std::function<bool(int player, std::array<uint8_t, 0x168>& record)> playerRecord;
    // ADV-F43: philAI::doAI's new long[] danger map as the heap left it (read when the current hero moves first, e.g.
    // a hot-seat save loaded on a computer's turn). Unset: zeros (any value is the original's); the E2E stand gives
    // the image's block.
    std::function<bool(std::vector<int32_t>& dangerZones)> aiUninitializedDanger;

    Options opt;
    Platform platform;
    // The sound and video playback (app/av.h); null when off (App::Run keeps it only when it started).
    std::unique_ptr<Av> av;
    // The control API (app/control/game_control.h) while h3_game runs with --control; null otherwise.
    std::unique_ptr<control::GameControl> controlApi;
    StartupHost startupHost;
    GameData data;
    h3::ui::Ui ui;
    std::unique_ptr<h3::ui::InputManager> input;
    std::unique_ptr<h3::ui::WindowManager> wm;
    std::unique_ptr<h3::ui::HdPictures> hdPictures;  // ui.hd
    void MakeHdPictures();
    // [Output] of h3_game.ini as it is stored: platform.output has the command line's options over it.
    OutputSettings storedOutput;
    void SaveOutput(const std::vector<std::pair<std::string, std::string>>& values);
    void SaveGameSetting(const std::string& section, const std::string& key, const std::string& value);  // h3_game.ini
    void SaveGameIni(const std::string& section, const std::vector<std::pair<std::string, std::string>>& values);
    void DisplayToggled();
    void StepFilter(int step);  // Ctrl with + and - of the numeric pad
    void DrawNote(h3::ui::Bitmap16& picture, const std::string& text) const;
    void DrawCounter(h3::ui::Bitmap16& picture, int fps) const;
    bool SurfaceOutdated() const;
    bool ApplyGraphics(const OutputSettings& wanted, std::string& message);
    bool AskToKeepPicture();
    bool keepAsked = false;       // the question waits for a safe place
    bool graphicsAgain = false;   // the graphics window closed only for the new screen and opens over it again
    std::string graphicsSaid;     // what it says then
    OutputSettings outputBefore;  // what a refusal brings back
    // The next message box's place on the whole surface (the adventure map's right-click texts on a screen larger than
    // 800x600); unset: normalDialog's own place on the canvas.
    std::optional<std::pair<int, int>> popupAt;
    std::string lastBox;  // the last message box, its place and text: for the crash report
    h3::play::GameState state;
    h3::ui::screens::ScreenWorld world;
    h3::ui::menu::MenuState menuState;
    h3::ui::menu::MenuWorld menuWorld;
    h3::ui::menu::LobbyGame lobby;
    h3::ui::menu::LobbyWorld lobbyWorld;
    h3::res::Font* smallFont = nullptr;
    h3::res::Font* mediumFont = nullptr;
    // The pointer (mouseManager): the set's sprite and the hot spots of the exe's table.
    std::array<h3::res::Def*, 5> pointerSprites{};
    std::vector<std::array<int32_t, 2>> hotSpots;
    int pointerFrame = 0, pointerSet = 0;
    // HD.UI.Ext.SpellScroll's pointer (0x50cea0 -> HD_SOD 0x01039f30): the artifacts' set shows def.SpScrArt, its frame
    // the spell. HeldArtifact: what the window on top holds; -1 none.
    bool pointerScroll = false;
    h3::game::HeroArtifact HeldArtifact() const;
    int pointerHide = 0;
    uint32_t pointerAnimateTime = 0;
    void AnimatePointer();  // mouseManager::checkUpdate GOG 0x50d680's second half: the spell set's frames
    void DrawPointerFrame();
    // Stubs met (sound, music, video, windows not ported): counted by name.
    std::vector<std::pair<std::string, int>> stubs;
    void Stub(const std::string& what);
    // remoteCleanup's local part (h3/game/remote_local RemoteCleanup: the game mode and the protocol back to single;
    // the adventure's chat is cleared with the adventure): the hot seat ends.
    void RemoteCleanupLocal() {
        lobby.netProtocol = 0;
        world.hotseat = false;
    }
    bool gameReady = false;  // newMap or loadGame made a game
    int gamesMade = 0;       // the games newMap or loadGame made so far (the end-to-end test adopts each one's garbage)
    // What the running screens lend the control API's "look" methods (app/control/access.h).
    const control::BattleAccess* battleAccess = nullptr;
    const control::AdventureAccess* adventureAccess = nullptr;
    h3::combat::Battle* battle = nullptr;  // the visible battle while its combat manager runs (the E2E stand compares it)
    // newMap's context: the game's tables and texts the later steps read (perWeek, the AI's object types).
    std::unique_ptr<h3::map::NewMapContext> newMapContext;
    std::string ResourceName(int k);
    void BuildNewMapContext(int32_t currentPlayer);
    void ReleaseNewMapTexts();  // the context's texts of this game's database (the destructor's)
    // g_turnDuration 0x69d630 (h3/adv/turn_duration.h): the lobby's duration (LobbyGame::turnDurationMs) is set when
    // the game begins; the adventure screen starts and clears it.
    h3::adv::TurnDuration turnDuration;
    h3::adv::TurnDurationWorld TurnWorld();
    bool goSolo = false;  // g_goSolo (no network play: always off)
    // g_thisNetGotAdventureControl 0x697788: set by computeAdvNetControl GOG 0x41a660 when oldmain runs a game (single
    // player: 1), cleared by resetGame; checkEndGame does nothing without it.
    bool adventureControl = false;
    // The quest log's texts (set by the adventure screen for its game; quests null: none).
    h3::ui::screens::QuestLogWorld questLog;
    int gameCommand = -1;  // g_gameCommand 0x6976d8: what the adventure screen left the game for (oldmain runs it)
    // g_buildAllBuildings 0x6aaa5c (nwczion toggles it; the town screen's setupExtraStuff reads it): cleared by
    // resetGame only, so it outlives a game loaded from the adventure screen.
    uint8_t buildAllBuildings = 0;
    // writePrefs 0x50c1b0: the preferences into the registry (StartupHost's, in memory).
    void WritePrefs() override;
    void LoadPreferences();
    void ScreenPreferences();
    // The quick views' world (h3/ui/screens/quick_views.h): the screens' world, the lobby's alignments, the exe's word
    // before the creature table; the adventure manager's fields are the adventure screen's (adventure.cpp).
    h3::ui::screens::QuickViewWorld QuickViews();
    // saveGame(campaignWinMode) GOG 0x418160 and game::saveGame GOG 0x4beea0 (app/new_game.cpp). The adventure
    // screen's parts (advManager's buttons, its redraw, demobilizeCurrHero) are set by the screen while it is open.
    bool SaveGame(bool campaignWinMode);
    void SaveGameBegin() override;
    std::string OwnSaveFolder() override;
    std::string DaySavePlace(bool folders) const;  // where HD keeps the saves of this map, under games
    void CopyDaySave(const std::string& autosave);  // HD.Misc.TournamentSaver
    // memory: the file's bytes go there instead of the disk (HD's save before a battle), written by WriteHeldSave.
    struct HeldSave {
        std::string path;
        std::vector<uint8_t> bytes;
    };
    bool WriteSavedGame(const std::string& filename, bool determineSuffix, bool campaignWinMode, bool compressIt,
                        bool xferFile, HeldSave* memory = nullptr);
    bool WriteHeldSave(const HeldSave& held);
    // Where WriteSavedGame puts a file: games, or the folder of it open in the save window while its save is written
    // (HD's folders; its flag 0x0111810f). An automatic save goes to games itself.
    std::string saveDir = "games";
    struct AdvSaveHooks {
        std::function<void(bool enable)> buttons;
        std::function<void()> redraw, demobilize;
    } advSave;
    // The adventure window's statics, kept from one game to the next as in the original: g_lastAdventureHover 0x65f228,
    // setElevationToggleImage's previousLevel 0x65f234, setSleepImage's previousImage 0x65f240; and the global
    // advManager's animation tick (+0x100: advManager::open does not reset it).
    struct AdvWindowStatics {
        int32_t lastHover = -1, elevationLevel = -1, sleepImage = -1;
        int32_t animCtr = 0;
    } advStatics;
    // AI-20 (re/notes/ai-20.md): the computer players' state the original holds in exe globals that no game start, save
    // or load touches - g_aiPlayers GOG 0x692950 (aiInitialize at startup sets only the team words), type_AI_player's
    // attack bonuses 0x6604f8 / 0x6604fc (0.5 in .data until a getTurnAIVars), g_curHourGlassPhase 0x691684 and
    // g_aiHeroMoveActive 0x69ccd4 - kept from one game to the next in the process (a new game, a load) as the original
    // keeps them; a restarted process starts from the startup's values (a fresh play::AiSession). kept: a game ran.
    struct AiStatics {
        bool kept = false;
        std::array<h3::adv::AiPlayerState, 8> ai{};
        float attackComputerBonus = 0, attackHumanBonus = 0;
        int32_t hourGlass = 0, moveActive = 0;
    } aiStatics;
    bool loadedGame = false;  // the game came from a save: no setupFirstPlayer / first doNewTurn
    // A network game. netStartEvents: this client's new game came as a save from the host, but oldmain's command is
    // NEW_GAME - the start events run. netResume: a game came in during play (RS_GAME_TRANSMIT_INIT): the adventure
    // screen ends, RunAdventure loads the received file and opens the screen again, which runs the rest of
    // advManager::loadRemote (makeOrig: orig.dat is written).
    // What the game loop is doing, for the logs and the two-instance test: "human <p>", "computer <p>",
    // "remote <p>" (another machine's human plays), "ready" (the wait for the players), "start" (the start events).
    std::string phase;
    // phase changed (adventure.cpp sets it only through here) and onPhase told: the control API's turn events, which a
    // computer turn that never pumps would otherwise hide.
    void SetPhase(const std::string& p) {
        phase = p;
        if (onPhase) onPhase(phase);
    }
    std::function<void(const std::string&)> onPhase;
    // A line of the battle's log (the control API's events).
    int32_t startTurnOf = -1;  // a state of a recording's "turn" line was loaded: this player's turn begins, not the human's
    std::array<std::pair<int32_t, int8_t>, 8> startTurnSelected{};  // and the players' heroes and towns selected in it: opening the map selects anew
    std::unique_ptr<Recorder> recorder;  // the game is recorded (--record)
    // The replay viewer (app/replay): a recording played in this window. All of it is off in a normal game.
    struct Viewer {
        std::unique_ptr<replay::Player> player;
        std::string workDir;  // the folder of this viewer's own, removed at the end
        std::string userDir;  // the player's own writable folder (opt.userDir is one of the viewer's own meanwhile)
        bool wholeMap =
            false;  // the map drawn without its shroud; a drawing's option, the game's state knows nothing of it
        bool redrawMap = false;  // to be drawn again at the next stop
        bool overBattle = false;  // a battle's picture is on the screen, its results' window included: the map waits
        bool quitsAll = false;   // the window was closed: the menu under it ends too
        bool toLoad = false;     // left by "load game": the menu under it stays in its load window
        bool failed = false;     // the saved game did not load: the menu stays where it was
        bool away = false;       // the camera is not where the game left it
        // The open map's view: its origin and level (BindScreen sets them).
        std::function<bool(int& x, int& y, int& z)> view;
        std::function<void(int x, int y, int z)> setView;
        std::function<void(int x, int y, int z)> scrolled;  // the game's own scroll to there: the hero is put on its cell
        std::function<void(int x, int y, int z)> look;  // the same within the map's limits, and drawn
        std::function<bool(int gameX, int gameY, int& x, int& y)> onRadar;  // the map's cell under the radar's pixel
        // What of the player's own stands under a pixel, on the map or in the lists.
        struct Own {
            int hero = -1, town = -1;
            bool listed = false;
        };
        std::function<Own(int gameX, int gameY)> own;
        std::function<void(int gameX, int gameY)> glance;  // the right click there: its window, until the release
        // A recording from before 2026-12-26: a hero that walked into a town was selected at its end once, by the walk alone.
        std::function<bool()> townEndOnce;
        std::function<bool(int hero, int town)> select;    // as by a click in the lists; -1: none
        std::function<void()> mobilize;                    // the current hero off its cell again, after a scroll put it down
        std::function<bool(const char* why)> refuses;      // in a trial on a pause: said why not, a text's key
        std::function<bool(int command)> leaves;           // there too, a way out of the game by its command: the viewer's own, or refused; true: done with
        bool keepWay = false;                              // the map's own loop draws `way` too
        // On a pause, until the player's own click: a route the recorded player had left on the map is not seen beside a row that goes nowhere.
        bool noRoute = false;
        std::function<void()> showTurn;                    // another player's turn as it begins: his banner, a full hourglass
        std::function<void()> soundsHere;                  // the music and the sounds of where the map is, after a selection unheard (soundHeld)
        std::function<void(int hero)> showHero;            // drawn as the selected one; -1: as it is
        int framed = -1;                                   // the hero that is drawn so on a pause
        std::function<void(int town)> openTown;            // App::lookOnly's town screen
        struct Cell {
            int x = 0, y = 0, z = 0;
        };
        std::vector<Cell> way;  // drawn as the route's green arrows instead of the game's own
        std::vector<uint16_t> arrows;
        std::function<void()> redrawAll;  // the whole adventure screen
    } viewer;
    bool ViewerRefuses(const char* why) { return viewer.refuses && viewer.refuses(why); }
    bool ViewerLeaves(int command) { return viewer.leaves && viewer.leaves(command); }
    // A recording's settings ("option=value" lines): into the running game, into a h3_mod.ini.
    void SetModOptions(const std::vector<std::string>& lines);
    void WriteModIni(const std::string& path, const std::vector<std::string>& lines);
    bool PrepareViewer();  // before the settings are read: the recording, its settings, a folder of our own for them
    void CannotView(const std::string& why);
    void StartViewer();    // before the first saved game is loaded: the player's hooks, the window's place
    void LeaveViewer();    // "play on from here": the picture and the folder are the player's again
    void ViewRecording();  // oldmain's part: the game loaded and played, again for every save of the line
    // A cheat code was used (as it was typed), or a menu's cheat: a step of the recording, a row of the viewer.
    void NoteCheat(const std::string& text);
    h3::ui::screens::SystemOptionsWorld::OwnCheck RecordingCheck();  // the system options' "Record the replay"
    std::function<void(const std::string& text)> onCheat;
    std::function<void(const std::string& text)> onBattleLog;  // a line the battle's log keeps
    // What a muted time asked of the music, asked again (Platform::sound).
    void SoundAgain() {
        if (std::exchange(musicOwed_, false)) PlayAsked();
    }
    void StartRecorder(const std::string& folder, bool ownNumbers = true, bool late = false);
    void SetRecording(bool on);  // by hand: asks first
    bool DeleteRecording(const std::string& path);  // into the recycle bin, with what the viewer made of it
    std::shared_ptr<RecordedPlace> standing;     // the save the game stands at, of a recording switched off there
    void RecordingFailed();  // the disk is full: said once
    void StopRecorder();
    // Attempts whose saves are long gone go out of the recording played last (app/replay/clean_old.h), in the background of the main menu.
    void RecordingPlayed(const std::string& path);
    void CleanRecording();
    void StopCleaning();  // before a game begins or a recording is watched: the file is free again
    struct Cleaning {
        std::atomic<bool> stop = false;
        std::string told;
        std::thread thread;
        ~Cleaning() {
            stop = true;
            if (thread.joinable()) thread.join();
        }
    };
    std::unique_ptr<Cleaning> cleaning;
    std::string lastSaved;        // the file the last WriteSavedGame made
    bool savingByWindow = false;  // it was asked for by the save window
    // The battles the combat screen ran (the two-instance test compares both machines' outcomes).
    int battlesFought = 0, lastBattleWinner = -2;
    // The display held while a battle's window closes, until the next whole picture (RunHumanBattle).
    std::optional<Platform::Hold> battleHold;
    // The games oldmain's end of a game took (EndOfGame past its first test): the tests' sign that a game ended.
    int gamesEnded = 0;
    // A test aid: called at each entry of OldMain's runGame (soundManager::stopAllSamples(1), GOG 0x4efc7b in the
    // original), before the scored campaign scenario's progress bar (OORR-Q7-3's round counter).
    std::function<void()> onRunGame;
    // processMapChangeNew's completeDraw on a network map change: drawn, or left by its popup gate (the tests' count).
    int netMapDraws = 0, netMapDrawsBlocked = 0;
    // The end-of-game texts another machine's CPlayerWonMsg / CPlayerLostMsg showed here (the tests' record).
    std::vector<std::string> netEndTexts;
    // The game as each of those messages left it (g_gameOver, g_defeatedAllPlayers, the map header).
    struct NetEnd {
        int32_t gameOver = 0, defeatedAllPlayers = 0;
        std::vector<uint8_t> header;
    };
    std::vector<NetEnd> netEnds;
    // The swap windows another machine's CTradeRequestMsg opened here, and those closed again (the tests' count).
    int netSwapsOpened = 0, netSwapsClosed = 0;
    // A test aid (set while a local human's adventure screen runs): the hero teleported to a cell (as a spell's
    // teleport), the view centred on it.
    std::function<bool(int hero, int x, int y, int z)> testTeleport;
    // A test aid (the same screen): the network death of this machine's player (handleRemoteDeadPlayerExit).
    std::function<void(int32_t player)> testPlayerDeadExit;
    // A test aid (the same screen): g_thisNetGotAdventureControl as the turn's victory checks read it.
    std::function<bool()> testVictoryControl;
    bool netStartEvents = false;
    // SoD_SP's Shift + F9: the game type window's button (GameTypeWindow::kSingle...) pressed in its stead once, so that
    // the load list opens at once; 0 none.
    int quickLoad = 0;
    bool menuLoadGame = false;  // oldmain's command was LOAD_GAME (the lobby in its load mode)
    struct NetResume {
        bool pending = false;
        uint8_t makeOrig = 0;
        // RS_GAME_TRANSMIT_END's g_monthType, g_monthTypeExtra, g_weekType, g_weekTypeExtra (the sender's): loadRemote
        // keeps them across its loadGame (setupOrigData clears them), so the received game's turn shows the sender's
        // week and month.
        int32_t monthType = 0, monthTypeExtra = 0, weekType = 0, weekTypeExtra = 0;
    } netResume;
    // GF-NETSTUB-11: the player in turn dropped (onPlayerDropUpdateMsg): the adventure screen ends, RunAdventure loads
    // `file` (the session's sc file, else its rc file, of the DATA folder) and opens the screen again, which runs the
    // rest of the handler for the dropped player's dpid (OnPlayerDropUpdateResume).
    struct NetDrop {
        bool pending = false;
        uint32_t dpid = 0;
        std::string file;
    } netDrop;
    const ObjectsTable& Objects();

    // highScoreManager (g_highScoreManager): the tables reset from CampHigh.txt, then open() reads DATA\HiScore.dat
    // (ours in the per-user folder, else the game folder's, read only); writeHighScores writes the per-user folder's.
    h3::ui::menu::HighScoreState highScores;
    h3::campaign::ScoreConstants scoreConstants;
    h3::ui::menu::HighScoreWorld highScoreWorld;
    int showHighScore = 0;  // g_showHighScore
    void LoadHighScores();
    void WriteHighScores();
    void ViewHighScores();  // highScoreManager::viewHiScore
    std::string MonsterImage(int creature);  // NewfullMap::findObjectType(MONSTER, creature)->m_imageName

    // --- the campaigns (app/campaign.cpp) ---
    // CampaignHost, CustomCampaignHost.
    std::optional<int> ScenarioCount(const char* file) override;
    // The campaign window's preview videos (BinkManager's state each row keeps; Av::Preview*).
    bool PreviewNeedsUpdate() override;
    void PreviewRect(int& x, int& y, int& w, int& h) override;
    void PreviewPlay(int campaign) override;
    void PreviewPause() override;
    void PreviewKeep(int campaign) override;
    void PreviewsClose() override;
    std::string MapsFolder() const;
    std::vector<std::string> CampaignFiles() override;
    std::optional<h3::ui::menu::CustomCampaignEntry> LoadCampaign(const std::string& file, bool& refused) override;
    // CampaignBriefHost.
    std::vector<uint8_t> CampaignFile(const std::string& name) override;
    void StartCampaignMusic(int music) override;
    void PlayPrologue(int scenario) override;
    // MapTextStruct::play GOG 0x488fb0: a scenario's prologue or epilogue (video, speech, music, subtitles).
    void PlayCampaignText(const h3::campaign::MapText& t);
    void StopMusic() override;
    int MusicVolume() override;
    void SetMusicVolume(int volume) override;
    void SwitchAmbientMusic() override;
    void StopAllSamples() override;
    bool ResetGame(int difficulty, int scenario, const h3::map::MapHeader& header) override;
    bool ResetGame(int difficulty, int scenario, const h3::map::MapHeader* header);
    // oldmain's RESTART_ID arm: the game of the same setup again. true: a game to play.
    bool RestartGame();
    h3::ui::menu::SetupOptions GameSetup() const;  // game::m_setup as the game holds it
    void SyncCampaignRecord();        // the game's SCampaign record (state.rest.campaignInfo) from campaignState
    void CampaignStateFromRecord();   // the other way (a campaign save loaded)
    void StartScenario(const h3::campaign::Campaign& c, const std::vector<uint8_t>& file, int scenario, int choice) override;
    void CampaignChanged() override;
    void GameSetupChanged() override;
    void GameSetupWritten() override { GameSetupChanged(); }
    bool LoadCampaignTables();
    std::optional<h3::campaign::Campaign> LoadCampaignFile(const std::string& name, std::vector<uint8_t>& bytes);
    // doCampaignWindow 0x4f00a0 (the set chooser); drawGameSelectBack draws g_gameSelectBack (GamSelBk.pcx) over the
    // screen, as each round of the original's loop ends.
    int DoCampaignWindow(const std::function<void()>& drawGameSelectBack);
    int DoCampaignWindow(bool newGame, int set);  // the campaign window, then the briefing
    void ShowCongrats(int hsType);               // showCongrats 0x4f3f60
    void CongratsWait(const std::string& rank, int base, int score, int days);  // congratsWait 0x4f3ab0
    void LostGame();                             // lostGame 0x4ee2b0
    bool CampaignMapScored();                    // the campaign's current scenario is scored already
    // oldmain after the game (campaignScored: the scenario was scored already, no game ran): true when the game runs
    // again (the next scenario; oldmain's goto runGame).
    bool EndOfGame(bool campaignScored);
    h3::campaign::CampaignState campaignState;   // game +0x1f458 (SCampaign)
    h3::campaign::CampaignConstants campaignConstants;
    h3::ui::menu::CampaignBriefTables briefTables;
    h3::ui::menu::CampaignBriefWorld briefWorld;

private:
    friend struct NormalDialogHandlerProbe;  // the diff test of the handlers (tests/difftest/diff_menu_edges.cpp)
    // Normal dialog state (g_normalDialogMbType, g_normalDialogSelection, g_dialogDeadline).
    int dialogType_ = 1;
    int dialogSelection_ = -1;
    uint32_t dialogDeadline_ = 0;
    uint32_t normalDialogStart_ = 0;  // g_normalDialogStart
    void PlayAsked();
    bool musicOwed_ = false;    // asked for while platform.sound was off
    uint32_t musicWrong_ = 0;  // since when something else plays (KeepMusic)
    static int NormalDialogHandler(h3::ui::Message& msg);
    static int EventWindowHandler(h3::ui::Message& msg);
    static int WaitHandler(h3::ui::Message& msg);
    h3::ui::Window* normalDialogWindow_ = nullptr;
    FILE* logFile_ = nullptr;
    ObjectsTable objects_;
    bool campaignTablesTried_ = false, campaignTablesOk_ = false;
    int campaignHover_ = -1;                   // g_lastCampaignHoverId
    static constexpr size_t kCampaignPreviewSlots = 20;  // the length of g_campaignPreviews[]
    std::array<h3::av::VideoState::Bink, kCampaignPreviewSlots> campaignPreviews_{};  // g_campaignPreviews[].m_binkState 0x66c498
    h3::campaign::Scenario campaignScenario_;  // the scenario newMap runs (it changes the scenario's creature plane)
    std::vector<std::unique_ptr<h3::res::SampleResource>> noDeviceSamples_;  // GetSample without a sound device
};

App& TheApp();
App* CurrentApp();  // null before and after the game
// The App the static handlers (normalDialogHandler, ...) serve: the two-instance test switches it with the fiber it runs.
void SetCurrentApp(App* app);

// oldmain (app/oldmain.cpp): the menus until Quit; each game started runs through RunAdventure.
int OldMain(App& app);
void InitExecutive(App& app);
// The game after newMap / loadGame: the turns of the players until the game ends or the player leaves to the menu
// (app/adventure.cpp).
int RunAdventure(App& app);

}  // namespace app
