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
#include <functional>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "app/game_data.h"
#include "app/platform.h"
#include "h3/adv/menu_cheat.h"
#include "h3/adv/turn_duration.h"
#include "h3/campaign/score.h"
#include "h3/ui/executive.h"
#include "h3/ui/menu/progress_bar.h"
#include "h3/game/victory.h"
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

namespace h3::combat {
struct Battle;
}
namespace h3::mod {
class ModRuntime;
}

namespace app {

class Av;
namespace control {
class GameControl;
}

struct Options {
    std::string gameDir;
    std::string exePath;
    std::string userDir;   // the writable folder (saves, generated maps): the game folder, as the original; h3_user only for the reference copy
    std::string commandLine;
    int scale = 1;
    bool hidden = false;   // no visible window (the script's checks)
    std::string scriptFile;
    std::string logFile;
    int timeLimitMs = 0;   // quit after this long (0: none)
    std::string mapFile;   // g_mapFileName at start (the lobby selects it)
    // No window: the platform's headless mode (Platform::headless; the end-to-end test drives the game).
    bool headless = false;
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
    // Third-party mods (app/mods.cpp, docs/mod-settings.md): the folder of the mod packages (--mods; default
    // <game>\Mods) and how the Mods window fits long labels (--mod-labels cut|wrap; default cut, or H3_MODS_LABELS).
    std::string modsDir;
    std::string modLabels;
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
    // Window code's mouseManager::setPointer(frame, DEFAULT_SET): every such call in the original names the default
    // set, so a dialog over the combat screen gets the arrow, not the combat set's frame.
    void SetPointer(int frame) override { SetPointer(frame, 0); }
    void ShowPointer(bool on) override;
    void HidePointer() override;
    bool VideoPlaying() override;           // videoPlaying 0x597990 (UiHost and MenuHost)
    void VideoDrawCurrentFrame() override;  // videoDrawCurrentFrame 0x597740
    void ClickSound() override;             // button::select's click sample
    void HelpPopup(const char* text) override;
    void ResourceHelp(int resource, int qualifier) override;
    int CurrentQualifiers() override { return platform.Qualifiers(); }
    // pollSound 0x4ed490: the sound poll (not modelled) and its 60 ms arm (g_timers[5]: pollRemote, the turn timer's
    // checkForWarning), which the adventure screen sets (onPoll).
    void PollSound() override;
    std::function<void()> onPoll;
    // pollSound's colour-cycling arm (g_timers[7]): the adventure screen's water, lava and rivers
    // (ui::advmap::CycleAdvMapColors), set while the map is open; colorCyclingEnabled is g_colorCyclingEnabled.
    std::function<void()> onColorCycle;
    bool colorCyclingEnabled = true;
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
    void VideoRestart();  // videoRestart GOG 0x597900
    // openCampaignVideo (kb.cpp, inlined at each site): videoOpen(33, 0, y, 800, 600, 1, 0, 1), y by the data's
    // edition (Av::CampaignVideoY; 0 without the playback host).
    void OpenCampaignVideo();
    // playFramedVideo GOG 0x4ee1b0 (app/oldmain.cpp): the intro's and the last campaign's framed video.
    void PlayFramedVideo(int videoId, const char* frameName);
    void ThievesGuild(int numGuilds) override;
    int HeroView(int hero, int noDismiss, int alreadyFaded, bool quickView) override;
    void QuickViewRecruit(int creature, int count) override;
    void QuickTown(int town) override;
    void University(int hero) override;
    int TownGate(int town) override;
    void SkeletonTransformer(int hero, int town) override;
    void SplitStacks(int srcHero, int srcTown, int srcSlot, int destHero, int destTown, int destSlot, bool srcRestricted,
                     bool destRestricted) override;
    void StartMusic(const char* name) override;
    int32_t LoadPlaySample(const char* name) override;
    void WaitEndSample(int32_t sample) override;
    std::vector<std::pair<uint32_t, uint32_t>> playedSamples;  // LoadPlaySample's handles: (resource, Miles handle)

    // --- MenuHost ---
    uint32_t AvailableDiskSpace() override { return 0x7fffffff; }
    // The main menu's Mods button (and the system options window's): the Mods window over the screen.
    void OpenMods() override { OpenModsWindow(); }
    // Third-party mods (app/mods.cpp): the packages of the mods folder loaded and validated (errors logged, a broken
    // mod disabled), their texts added, h3_mod.ini read; the Mods window run modally and h3_mod.ini written after a
    // change.
    void LoadMods();
    // The Mods window, callable from any screen (the main menu, the system options window, later the built-in
    // settings window's Mods button: docs/mod-settings.md 14.2).
    void OpenModsWindow();
    // A mod's quick panel (14.1); OpenModPanelForKey: the panels whose hotkey is this key press (the adventure
    // screen's keys come first: a chord the game uses opens nothing); true when one opened.
    void OpenModPanel(int mod, int panel);
    bool OpenModPanelForKey(int scanCode);
    void FlushModLog();     // the mod runtime's lines into the log
    void SyncModContext();  // the store's game context from gameReady
    std::string modIniPath;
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
    std::vector<std::string> FindFiles(const std::string& dir, const char* spec) override;
    std::vector<std::pair<std::string, int32_t>> FindFilesWithTimes(const std::string& dir, const char* spec) override;
    std::unique_ptr<h3::map::MapFile> OpenGz(const std::string& dir, const std::string& name) override;
    bool FileTime(const std::string& dir, const std::string& name, uint64_t& time) override;
    void LocalTime(uint64_t time, int out[5]) override;
    void MouseThread(bool on) override;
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
    bool ReadGz(const std::string& dir, const std::string& name, std::vector<uint8_t>& data, size_t* errorAt) override;
    void RemoveFile(const std::string& dir, const std::string& name) override;
    void LoadGame(const std::string& filename) override;
    int GenerateRandomMap(h3::rmg::GeneratorRequest& request, const std::string& path) override;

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
    // While the adventure screen is open: its animation tick (advManager +0x100) and a redraw of the map's view
    // (completeDraw). The end-to-end test aligns the tick where the walk's animation (not ported) let it drift.
    int32_t* mapAnimCounter = nullptr;
    // The CRT's time() where the game reads it (the random map's seed); set: the end-to-end test's clock.
    std::function<int32_t()> timeSeconds;
    std::function<void()> redrawMapView;
    std::function<int(int town)> onTownGate;  // the town screen's Castle Gate (the adventure game's)
    // The players' whole records during an adventure (ScreenHost::PlayerRecord; set by the adventure game).
    std::function<bool(int player, std::array<uint8_t, 0x168>& record)> playerRecord;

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
    int pointerHide = 0;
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
    // The quick views' world (h3/ui/screens/quick_views.h): the screens' world, the lobby's alignments, the exe's word
    // before the creature table; the adventure manager's fields are the adventure screen's (adventure.cpp).
    h3::ui::screens::QuickViewWorld QuickViews();
    // saveGame(campaignWinMode) GOG 0x418160 and game::saveGame GOG 0x4beea0 (app/new_game.cpp). The adventure
    // screen's parts (advManager's buttons, its redraw, demobilizeCurrHero) are set by the screen while it is open.
    bool SaveGame(bool campaignWinMode);
    bool WriteSavedGame(const std::string& filename, bool determineSuffix, bool campaignWinMode, bool compressIt,
                        bool xferFile);
    struct AdvSaveHooks {
        std::function<void(bool enable)> buttons;
        std::function<void()> redraw, demobilize;
    } advSave;
    // The adventure window's statics, kept from one game to the next as in the original: g_lastAdventureHover 0x65f228,
    // setElevationToggleImage's previousLevel 0x65f234, setSleepImage's previousImage 0x65f240.
    struct AdvWindowStatics {
        int32_t lastHover = -1, elevationLevel = -1, sleepImage = -1;
    } advStatics;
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
    // The battles the combat screen ran (the two-instance test compares both machines' outcomes).
    int battlesFought = 0, lastBattleWinner = -2;
    // A test aid (set while a local human's adventure screen runs): the hero teleported to a cell (as a spell's
    // teleport), the view centred on it.
    std::function<bool(int hero, int x, int y, int z)> testTeleport;
    bool netStartEvents = false;
    bool menuLoadGame = false;  // oldmain's command was LOAD_GAME (the lobby in its load mode)
    struct NetResume {
        bool pending = false;
        uint8_t makeOrig = 0;
    } netResume;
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
    bool CampaignMapScored() const;              // the campaign's current scenario is scored already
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
    static int NormalDialogHandler(h3::ui::Message& msg);
    static int EventWindowHandler(h3::ui::Message& msg);
    static int WaitHandler(h3::ui::Message& msg);
    h3::ui::Window* normalDialogWindow_ = nullptr;
    FILE* logFile_ = nullptr;
    ObjectsTable objects_;
    bool campaignTablesTried_ = false, campaignTablesOk_ = false;
    int campaignHover_ = -1;                   // g_lastCampaignHoverId
    h3::campaign::Scenario campaignScenario_;  // the scenario newMap runs (it changes the scenario's creature plane)
};

App& TheApp();
App* CurrentApp();  // null before and after the game
// The App the static handlers (normalDialogHandler, ...) serve: the two-instance test switches it with the fiber it runs.
void SetCurrentApp(App* app);

// oldmain (app/oldmain.cpp): the menus until Quit; each game started runs through RunAdventure.
int OldMain(App& app);
// The game after newMap / loadGame: the turns of the players until the game ends or the player leaves to the menu
// (app/adventure.cpp).
int RunAdventure(App& app);

}  // namespace app
