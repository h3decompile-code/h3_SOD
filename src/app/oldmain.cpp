// oldmain 0x4ee3e0 and its menu helpers (homm3-decomp kb.cpp; GOG addresses): the main menu loop with the commands
// the adventure screen leaves in g_gameCommand (new game, load, quit, restart; the main menu), doNewGame
// (TGameTypeWindow, then the single-player lobby or the campaigns), doSinglePlayerWindow, doLoadGame, the high scores,
// runGame and the end of a game (app/campaign.cpp: App::EndOfGame), the multiplayer window (the hot seat; the network
// protocols have no DirectPlay transport in h3_game yet), the intro and playFramedVideo (through the playback host,
// app/av.h). Not ported: the DirectPlay lobby launch. The tutorial: doNewGame's arm is ported (StartTutorial); a tutorial game itself is played
// as any map.
#include <utility>
#include <cstring>

#include "app/app.h"
#include "app/av.h"
#include "app/host_effects.h"
#include "app/net.h"
#include "app/win.h"
#include "h3/ui/menu/high_scores.h"
#include "h3/ui/menu/multiplayer_window.h"
#include "h3/ui/sodsp_frames.h"
#include "h3/ui/sprite.h"

namespace app {

namespace {
using h3::ui::menu::GameTypeWindow;
using h3::ui::menu::LobbyWindow;
using h3::ui::menu::MainMenu;

// Bitmap16::Draw of a 16-bit picture onto the screen (g_gameSelectBack->Draw(0, 0, w, h, screen, 0, 0, false)).
void DrawPicture(App& app, const h3::res::Pcx16Resource* p) {
    if (!p) return;
    h3::ui::DrawPcx16(*p, p->width, p->height, app.ui.Screen(), 0, 0);
}

struct Backgrounds {
    App& app;
    h3::res::Pcx16Resource* mainBack = nullptr;        // g_mainBack: mainmenu.pcx
    h3::res::Pcx16Resource* gameSelectBack = nullptr;  // g_gameSelectBack: GamSelBk.pcx
    explicit Backgrounds(App& a) : app(a) {}
    void Load() {
        if (mainBack) return;
        mainBack = app.ui.GetBitmap16("mainmenu.pcx");
        gameSelectBack = app.ui.GetBitmap16("GamSelBk.pcx");
        app.OpenCampaignVideo();
    }
    void Dispose() {
        if (mainBack) app.ui.Dispose(mainBack);
        if (gameSelectBack) app.ui.Dispose(gameSelectBack);
        mainBack = gameSelectBack = nullptr;
        app.VideoClose();
    }
};

constexpr int kRestartCommand = 107, kMainMenuCommand = 108;  // TMainMenu::RESTART_ID, MAIN_MENU_ID

// The multiplayer window's outside world in h3_game. The hot seat is played; the network protocols run over the app's
// session (app/net: the ported CDPlayHeroes over our own DirectPlay transport, TCP by default): remote.cpp's
// initRemote / initConnection / remoteCleanup are the ported ones (h3/net/net_game).
class AppMultiPlayerHost : public h3::ui::menu::MultiPlayerHost {
public:
    AppMultiPlayerHost(App& a, h3::ui::menu::MultiPlayerState& s) : app(a), st(s) {}
    // remote.cpp's initRemote GOG 0x554410 (h3/net/net_game InitRemote) on the session's globals.
    bool InitRemote(int32_t type, const char* userName) override {
        NetSession& n = Net(app);
        std::memcpy(n.st.networkDefaultName, st.config->networkDefaultName, sizeof n.st.networkDefaultName);
        n.st.videoGameState = st.videoGameState;
        if (!h3::net::InitRemote(n.st, n, type, userName)) return false;
        std::memcpy(&st.thisNetPlayerInfo, &n.st.thisNetPlayerInfo, sizeof st.thisNetPlayerInfo);
        return true;
    }
    // initConnection GOG 0x5556e0 (h3/net/net_game InitConnection): g_dPlay created and its connection initialized.
    bool InitConnection(const char* address, void* comportInfo) override {
        NetSession& n = Net(app);
        n.st.mpNetProtocol = st.mpNetProtocol;
        return h3::net::InitConnection(n.st, n, address, uintptr_t(comportInfo)) != 0;
    }
    // remoteCleanup GOG 0x5544b0 (its network part, then the local one).
    void RemoteCleanup() override {
        NetSession& n = Net(app);
        n.st.mpNetProtocol = st.mpNetProtocol;
        h3::net::RemoteCleanupNet(n.st, n);
        st.mpNetProtocol = n.st.mpNetProtocol;
        std::memcpy(&st.thisNetPlayerInfo, &n.st.thisNetPlayerInfo, sizeof st.thisNetPlayerInfo);
    }
    h3::net::DPlayHeroes* DPlay() override { return Net(app).dplay.get(); }
    void SetCursorShown(bool) override {}
    void SleepMs(uint32_t ms) override { ::Sleep(ms); }
    void RemoveFile(const char*) override {}  // the remote player's temporary save: never written here
    int16_t ShiftKeyState() override { return ::GetKeyState(VK_SHIFT); }
    void PollSound() override { app.PollSound(); }
    void ChDir(const char*) override {}
    void ShellOpen(const char*, const char* file) override { app.Stub(std::string("the online launcher ") + file); }
    void ShutDown() override { app.Stub("shutDown after the online launcher"); }
    int WsaStartup(uint16_t) override { return -1; }
    int Socket(int, int, int) override { return -1; }
    int Bind(int, const uint8_t*, int) override { return -1; }
    int IoctlSocketNonBlocking(int) override { return -1; }
    int GetHostName(char*, int) override { return -1; }
    bool HostAddress(const char*, uint8_t*) override { return false; }
    const char* InetNtoa(const uint8_t*) override { return ""; }
    int CloseSocket(int) override { return 0; }
    h3::ui::MouseThreadState& MouseThread() override { return app.mouseThread; }
    h3::ui::MouseThreadHost& MouseThreadPrimitives() override { return app; }

private:
    App& app;
    h3::ui::menu::MultiPlayerState& st;
};

// The multiplayer window (h3/ui/menu/multiplayer_window: DoMultiPlayerWindow) over the app's globals: the protocol and
// the hot seat's roster go to the lobby. true unless it was cancelled.
bool RunMultiPlayerWindow(App& app) {
    h3::ui::menu::MultiPlayerState st;
    st.config = &app.data.early.startup.prefs.config;
    st.videoGameState = app.lobby.videoGameState;
    st.mpNetProtocol = app.lobby.netProtocol;
    AppMultiPlayerHost host(app, st);
    h3::ui::menu::MultiPlayerWorld world{&app.menuWorld, &host, &st};
    const bool ok = h3::ui::menu::DoMultiPlayerWindow(world);
    NetSession& n = Net(app);
    std::memcpy(&n.st.thisNetPlayerInfo, &st.thisNetPlayerInfo, sizeof st.thisNetPlayerInfo);
    n.st.mpNetProtocol = st.mpNetProtocol;
    n.session.thisDpid = n.st.thisNetPlayerInfo.dpid;
    n.session.remoteOn = n.st.remoteOn;
    app.lobby.remoteOn = ok && n.st.remoteOn;
    app.lobby.netProtocol = st.mpNetProtocol;
    app.lobby.hotSeatMan = std::move(st.hotSeatMan);
    app.lobby.networkDefaultName = st.config->networkDefaultName;
    if (app.lobby.remoteOn) {
        // g_thisNetPlayerInfo (initRemote made it: the session's id, the name typed, the version): the lobby's own seat.
        app.lobby.thisDpid = n.st.thisNetPlayerInfo.dpid;
        std::memset(app.lobby.thisName, 0, sizeof app.lobby.thisName);
        std::strncpy(app.lobby.thisName, n.st.thisNetPlayerInfo.name, sizeof app.lobby.thisName - 1);
        app.lobby.thisVersion = n.st.thisNetPlayerInfo.version;
    }
    n.AttachLobby();  // the lobby's session, chat and save transfer (null outside a network game)
    return ok;
}

// doSinglePlayerWindow GOG 0x4f0490: no tutorial, the single-player lobby (TSingleSelectionWindow(0)); true unless
// cancelled.
bool DoSinglePlayerWindow(App& app) {
    app.state.game.tutorial = false;
    {
        // The window edits game::m_setup (LobbyGame::setup in the model): after a game, the game's own.
        if (app.gameReady) app.lobby.setup = app.GameSetup();
        LobbyWindow w(app.lobbyWorld, LobbyWindow::kNewGame);
        w.DoModal(false);
    }
    // not ported here: NewSMapHeader::get GOG 0x4c5e00 — the header's check and g_mapName (strcpy of the setup's file
    // name) are the lobby's (LobbyGame::mapName).
    return app.wm->dialogReturn != h3::ui::kReturnCancel;
}

// doNewGame's TUTORIAL_ID arm (inlined into oldmain, GOG 0x4eed32..0x4eeed5): the tutorial flag, the adventure
// pointer and the progress bar, the setup's file "maps\tutorial.tut", the combat grid options on (g_config +0x68 and
// +0x6c), resetGame(0, 0, 0), the first player local and human with the network default name, every seat's bonus 3
// (g_newMapStartingBonus and the setup's) and no starting hero, turn duration 10, g_localGamePos 0,
// setupFirstPlayer (RunAdventure's here, as the restart's), then newMap(path, file, NULL, -1). A missing tutorial map
// (the reference install has none) is genrltxt line 743 in a box after the default pointer. true: a game was made.
bool StartTutorial(App& app) {
    namespace setup = h3::ui::menu::setup;
    h3::map::NewMapGame& g = app.state.game;
    g.tutorial = true;
    app.SetPointer(1, 1);   // mouseManager::setPointer(1, ADVENTURE_SET)
    app.ProgressBar(true);   // showProgressBar
    app.ProgressBar(false);  // incProgressBar(1)
    char* path = reinterpret_cast<char*>(app.lobby.setup.data() + setup::kPath);
    char* file = reinterpret_cast<char*>(app.lobby.setup.data() + setup::kFilename);
    std::strcpy(path, "maps");
    std::strcpy(file, "tutorial.tut");
    h3::game::Config& config = app.data.early.startup.prefs.config;
    config.showCombatMouseHex = 1;
    config.combatShadeLevel = 1;
    if (!app.ResetGame(0, 0, nullptr)) app.Log("tutorial: initNewGame not reproduced");
    app.ProgressBar(false);
    g.players[0].human = 1;
    app.world.playerIsLocal[0] = 1;
    app.state.rest.players[0].raw[0xe1] = 1;
    // strcpy(m_name, g_config.m_networkDefaultName): both 21 bytes.
    static_assert(sizeof config.networkDefaultName == std::tuple_size<decltype(g.players[0].name)>::value);
    std::memcpy(g.players[0].name.data(), config.networkDefaultName,
                std::min(strnlen(config.networkDefaultName, sizeof config.networkDefaultName) + 1,
                         sizeof config.networkDefaultName));  // the bytes after the terminator stay
    for (size_t i = 0; i < 8; ++i) {
        app.lobby.newMapStartingBonus[i] = 3;
        app.lobby.setup[setup::kStartingBonus + i] = 3;
        h3::ui::menu::SetSetupI32(app.lobby.setup, setup::kStartingHero + 4 * i, -1);
    }
    app.lobby.setup[setup::kTurnDuration] = 10;
    app.lobby.localGamePos = 0;
    app.gameReady = false;
    if (app.NewMapWith(path, file, nullptr, -1)) {
        app.ProgressBar(false);
        app.ProgressBar(false);
        return app.gameReady;
    }
    app.SetPointer(0, 1);  // mouseManager::setPointer(0, ADVENTURE_SET)
    h3::ui::screens::NormalDialogArgs a;
    a.text = app.world.General(743);  // GENERAL_TEXT_TUTORIAL_MAP_MISSING
    app.RunNormalDialog(a);
    return false;
}

// showCredits: mainmenu.pcx at x 460 before and after creditsWait.
void ShowCredits(App& app, Backgrounds& b) {
    const auto drawBack = [&] {
        if (!b.mainBack) return;
        h3::ui::DrawPcx16(*b.mainBack, b.mainBack->width, b.mainBack->height, app.ui.Screen(), 460, 0);
    };
    app.VideoDrawCurrentFrame();
    drawBack();
    const auto& lines = app.data.early.db.texts.File(h3::game::TextFileId::Credits).lines;
    app.creditsRunning = true;
    app.lastVideoFrame = app.Time();
    if (lines.size() >= 2 && lines[0] && lines[1]) h3::ui::menu::CreditsWait(app.menuWorld, lines[0], lines[1]);
    app.creditsRunning = false;
    app.VideoDrawCurrentFrame();
    drawBack();
}

// The mod version's Options menu (OptionsMenu), until the player goes back; false: the screen has to be made anew first.
bool DoOptionsMenu(App& app, Backgrounds& b) {
    using h3::ui::menu::OptionsMenu;
    for (;;) {
        DrawPicture(app, b.gameSelectBack);
        {
            OptionsMenu w(app.menuWorld);
            w.DoModal(false);
        }
        switch (app.wm->dialogReturn) {
        case OptionsMenu::kCredits:
            ShowCredits(app, b);
            break;
        case MainMenu::kRebuildScreen:
            return false;
        default:
            app.VideoRestart();
            return true;
        }
    }
}

// doNewGame 0x4ef0f0 (inlined into oldmain at +0x834).
bool DoNewGame(App& app, Backgrounds& b) {
    app.lobby.inCampaign = false;
    app.state.game.campaign = false;  // g_inCampaign is one global: the game model's flag follows it
    app.lobby.numHumanPlayers = 1;
    app.state.game.tutorial = false;
    DrawPicture(app, b.gameSelectBack);
    bool exitNewGame = false;
    while (!exitNewGame) {
        {
            app.state.game.tutorial = false;  // the window's constructor 0x4d54c0: "Tutorial" was left again
            GameTypeWindow w(app.menuWorld, false);
            w.DoModal(false);
        }
        const int16_t r = int16_t(app.wm->dialogReturn);
        if (r != GameTypeWindow::kBack && r != GameTypeWindow::kCampaign) app.VideoPause();
        switch (r) {
        case GameTypeWindow::kSingle:
            if (DoSinglePlayerWindow(app)) exitNewGame = true;
            break;
        case GameTypeWindow::kCampaign:
            DrawPicture(app, b.gameSelectBack);
            if (app.DoCampaignWindow([&] { DrawPicture(app, b.gameSelectBack); })) {
                exitNewGame = true;
            } else {
                // `test al,al; jnz; mov [g_inCampaign],al` (GOG 0x4eed09): backing out of the campaigns clears the flag.
                app.lobby.inCampaign = false;
                app.state.game.campaign = false;
            }
            break;
        case GameTypeWindow::kMultiplayer:
            if (RunMultiPlayerWindow(app) && DoSinglePlayerWindow(app)) exitNewGame = true;
            break;
        case GameTypeWindow::kTutorial:
            if (StartTutorial(app)) exitNewGame = true;
            break;
        case GameTypeWindow::kBack:
            app.VideoRestart();  // videoRestart GOG 0x597900
            exitNewGame = true;
            break;
        default:
            break;
        }
        if (!exitNewGame) {
            app.VideoResume();
            app.VideoRestart();
            DrawPicture(app, b.gameSelectBack);
        }
    }
    return app.wm->dialogReturn != GameTypeWindow::kBack;
}

// pickLoadGame GOG 0x4f0610: the lobby in its load mode (TSingleSelectionWindow(1)); true unless cancelled.
bool PickLoadGame(App& app) {
    {
        // The window backs up and edits game::m_setup (LobbyGame::setup in the model): after a game, the game's own.
        if (app.gameReady) app.lobby.setup = app.GameSetup();
        LobbyWindow w(app.lobbyWorld, LobbyWindow::kLoadGame);
        w.DoModal(false);
    }
    const bool loaded = app.wm->dialogReturn != h3::ui::kReturnCancel;
    // game::load read the save's setup into game::m_setup, the one setup the original has: the next windows (a scored
    // campaign scenario's campaign window and briefing) start from it, not from the load window's copy.
    if (loaded && app.gameReady) app.lobby.setup = app.GameSetup();
    return loaded;
}

// doLoadGame 0x4f0600: the game type window in its load mode, then the lobby's load mode.
bool DoLoadGame(App& app, Backgrounds& b) {
    int quick = std::exchange(app.quickLoad, 0);  // SoD_SP's quick load (0x68c0's hook 0x100068c0)
    app.lobby.inCampaign = false;
    app.state.game.campaign = false;  // g_inCampaign is one global: the game model's flag follows it
    app.lobby.numHumanPlayers = 1;
    app.state.game.tutorial = false;
    DrawPicture(app, b.gameSelectBack);
    bool exitLoadGame = false;
    while (!exitLoadGame) {
        if (quick) {
            app.wm->dialogReturn = quick;
            quick = 0;
        } else {
            app.state.game.tutorial = false;  // the window's constructor 0x4d54c0: "Tutorial" was left again
            GameTypeWindow w(app.menuWorld, true);
            w.DoModal(false);
        }
        if (app.wm->dialogReturn != GameTypeWindow::kBack) app.VideoPause();
        const int16_t r = int16_t(app.wm->dialogReturn);
        switch (r) {
        case GameTypeWindow::kSingle:
            if (PickLoadGame(app)) exitLoadGame = true;
            break;
        case GameTypeWindow::kCampaign:
            if (PickLoadGame(app)) {
                app.lobby.inCampaign = true;  // g_inCampaign
                app.state.game.campaign = true;
                exitLoadGame = true;
            }
            break;
        case GameTypeWindow::kMultiplayer:
            if (RunMultiPlayerWindow(app) && PickLoadGame(app)) exitLoadGame = true;
            break;
        case GameTypeWindow::kTutorial:
            app.state.game.tutorial = true;  // g_game->m_isTutorial
            if (PickLoadGame(app)) exitLoadGame = true;
            break;
        case GameTypeWindow::kBack:
        case int16_t(h3::ui::kReturnCancel):
            app.VideoRestart();  // videoRestart GOG 0x597900
            exitLoadGame = true;
            break;
        default:
            break;
        }
        if (std::exchange(app.toMainMenu, false)) {
            app.wm->dialogReturn = GameTypeWindow::kBack;
            app.VideoRestart();
            break;
        }
        if (!exitLoadGame) {
            app.VideoResume();
            app.VideoRestart();
            DrawPicture(app, b.gameSelectBack);
        }
    }
    return app.wm->dialogReturn != h3::ui::kReturnCancel && app.wm->dialogReturn != GameTypeWindow::kBack &&
           app.gameReady;
}
}  // namespace

// oldmain's start (kb.cpp, GOG 0x4ee3e0 after g_chatMan.init; the DirectPlay lobby launch is never ours), in two parts
// around the screen's clearing: the first run's Bink speed test (video 27: Bink is kept when it played in time and the
// decompression, blitting and reading took under 40%, 25% and 10% of it); then, without a lobby launch, the pointer
// hidden and, with "Show Intro" or on the first run, the intro (28 and 29, then 30 framed by introrim.pcx) - each step
// only if the one before played to its end - and the first run is over (writePrefs). The videos play through the
// playback host; without it (the headless mode included) nothing of this runs but the first run's end.
static void BinkSpeedTest(App& app) {
    h3::game::Prefs& p = app.data.early.startup.prefs;
    if (!app.av || !p.firstTimeThrough || app.menuState.noCdRom) return;
    p.config.binkVideo = 0;
    app.av->VideoPlay(27, 0, 0, 800, 600);
    const BinkSummary& s = app.av->Summary();
    // The ratios in floats as the original's (a zero total time: the x87 conversion's 0x80000000).
    const float total = float(s.totalTime);
    const int testDecomp = total != 0 ? int(float(s.totalDecompTime * 100) / total) : int(0x80000000u);
    const int testBlit = total != 0 ? int(float(s.totalBlitTime * 100) / total) : int(0x80000000u);
    const int testRead = total != 0 ? int(float(s.totalReadTime * 100) / total) : int(0x80000000u);
    const uint32_t seconds = s.frameRate ? s.totalFrames / s.frameRate : 0;
    if (total <= float(1000 * seconds + 500) && testDecomp < 40 && testBlit < 25 && testRead < 10) p.config.binkVideo = 1;
    app.Log("the Bink speed test: binkVideo " + std::to_string(p.config.binkVideo));
}
static void PlayIntro(App& app) {
    h3::game::Prefs& p = app.data.early.startup.prefs;
    // videoPlay(id, 0, 0, 800, 600): a host effect with or without the playback host (without one: not played).
    const auto play = [&app](int32_t id) {
        constexpr int32_t kWidth = 800, kHeight = 600;
        app.HostEffect(fx::VideoPlay(id, 0, 0, kWidth, kHeight));
        return app.av && app.av->VideoPlay(id, 0, 0, kWidth, kHeight);
    };
    if (app.av) app.HidePointer();
    if ((p.showIntro || p.firstTimeThrough) && play(28) && play(29)) app.PlayFramedVideo(30, "introrim.pcx");
    if (p.firstTimeThrough) {
        p.firstTimeThrough = 0;
        app.WritePrefs();
    }
}

// The intro's and the last campaign's framed video: h3::ui::menu::PlayFramedVideo (playFramedVideo GOG 0x4ee1b0).
void App::PlayFramedVideo(int videoId, const char* frameName) {
    if (!h3::ui::menu::PlayFramedVideo(menuWorld, videoId, frameName, data.early.startup.prefs.firstTimeThrough != 0))
        Log(std::string("playFramedVideo: no ") + frameName + " (the original draws through NULL)");
}

// oldmain's first steps, the viewer's too (App::ViewRecording): the executive with its managers, the menu bar.
void InitExecutive(App& app) {
    // executive::initSystem GOG 0x4b0910: the input manager is App's (opened with the window), the mouse and window
    // managers join the executive's list.
    {
        struct InitHost : h3::ui::ExecutiveHost {
            App& app;
            explicit InitHost(App& a) : app(a) {}
            int InputOpen(int) override { return 0; }
            void InputClose() override {}
            void ShutDown(int line) override { app.Log("executive: shutDown (genrltxt line " + std::to_string(line) + ")"); }
            void SoundClose() override {}
            void EarlyShutDownSystem() override {}
            void MainLoop() override {}
            void AdvSuspended() override {}
            void AdvRestored() override {}
        } host(app);
        app.executive.mouse = &app.mouseNode;
        app.executive.window = &app.windowNode;
        app.executive.adv = &app.advNode;
        app.executive.InitSystem(host);
    }
    app.KbChangeMenu(app.menuBar.defaultMenu);  // kbChangeMenu(g_dfltMenu) GOG 0x4f8180
}

int OldMain(App& app) {
    // not ported: testIfLobbyLaunched GOG 0x555920 and lobbyLaunchConnect GOG 0x555ef0 - the DirectPlay lobby launch
    // not ported: NewSMapHeader::get GOG 0x4c5e00 - doSinglePlayerWindow's inlined copy: the header's check and
    // g_mapName are the lobby's (LobbyGame::mapName)
    InitExecutive(app);
    // oldmain's palettes (game.pal, Players.pal 565 and 24-bit) are loaded before OldMain, in GameData::Load
    // (app/game_data.cpp), so this port skips ResourceManager::GetPalette GOG 0x55b3e0 and GetPalette24 GOG 0x55b470.
    // CTurnDuration::start GOG 0x557d90 before the executive loop runs in RunAdventure (app/adventure.cpp, Game::Run).
    h3::ui::WindowManager& wm = *app.wm;
    app.SetPointer(0, 0);
    BinkSpeedTest(app);
    wm.ClearAtStart();
    PlayIntro(app);
    app.ShowPointer(false);
    Backgrounds b(app);
    bool quit = false, sodSpFrames = false;
    bool optionsOpen = false;  // the screen was made anew for the graphics window of the Options menu
    while (!quit) {
        // SoD_SP adds its frames at the game's start; here also when it was turned on in the menu since.
        if (!sodSpFrames && h3::mod::SodSpLoaded()) {
            sodSpFrames = true;
            h3::ui::AddSodSpFrames(app.data.rc, h3::ui::FindSodSpArchive(app.data.gameDir));
        }
        b.Load();
        if (app.av) app.av->VideoNextFrame();  // videoNextFrame GOG 0x5976e0
        app.VideoDrawCurrentFrame();
        DrawPicture(app, b.gameSelectBack);
        app.SetPointer(0, 0);
        if (app.gameCommand != MainMenu::kQuit) wm.colorCyclingOn = 1;
        // The command the adventure screen left the game with runs at once (g_gameCommand: new game, load, quit,
        // restart); the main menu otherwise.
        int command;
        if (app.gameCommand != -1 && app.gameCommand != kMainMenuCommand) {
            command = app.gameCommand;
            app.gameCommand = -1;
        } else if (optionsOpen) {
            command = MainMenu::kOptions;
        } else {
            MainMenu menu(app.menuWorld);
            menu.DoModal(false);
            command = wm.dialogReturn;
        }
        app.Log("main menu: " + std::to_string(command));
        bool play = false;
        switch (command) {
        case MainMenu::kRebuildScreen:  // the graphics settings' new size or colours: nothing is open here
            b.Dispose();
            app.RebuildScreen();
            continue;
        case MainMenu::kNewGame:
            app.gameReady = false;
            app.loadedGame = false;
            app.menuLoadGame = false;
            if (!DoNewGame(app, b)) continue;
            play = app.gameReady;
            break;
        case MainMenu::kLoadGame:
            app.gameReady = false;
            app.menuLoadGame = true;
            if (!DoLoadGame(app, b)) continue;
            play = app.gameReady;
            break;
        case MainMenu::kHighScore:
            app.VideoPause();
            app.ViewHighScores();
            app.VideoResume();
            app.VideoRestart();
            DrawPicture(app, b.mainBack);
            continue;
        case MainMenu::kCredits:
            ShowCredits(app, b);
            continue;
        case MainMenu::kOptions:
            optionsOpen = !DoOptionsMenu(app, b);
            if (!optionsOpen) continue;
            b.Dispose();
            app.RebuildScreen();
            continue;
        case MainMenu::kQuit:
            quit = true;
            break;
        case kRestartCommand:  // TMainMenu::RESTART_ID: the same map (or campaign scenario) again
            app.loadedGame = false;
            play = app.RestartGame();
            break;
        default:
            // Any other command (0x6a, a stray g_gameCommand) falls to runGame with the current game (JA 0x4eec04 ->
            // 0x4ef80b -> runGame 0x4efc58, DI-Q8-10).
            play = app.gameReady;
            if (!play) app.Log("oldmain: command " + std::to_string(command) + " runs runGame without a game");
            break;
        }
        b.Dispose();
        // runGame: the game (a campaign scenario scored already - a won scenario's save loaded - skips it with
        // g_defeatedAllPlayers = g_gameResultCampaignMapScored), then oldmain's end of it; the next campaign scenario
        // goes back to runGame. (play: ours made a game; newMap or loadGame not reproduced leaves none.)
        // not ported: g_gameInitialized, waitForReadyToPlayMsg and the combat type
        // message (the network). The progress bar: a scored campaign scenario shows it full (g_progressCount 20,
        // showProgressBar GOG 0x4ed350) and unloads it; otherwise unloadProgressBar GOG 0x4ed450 follows the adventure
        // manager's open, which shows the bar a last time, full (11 segments of the map's loading, 9 of its own), and
        // fades it out.
        for (int scoredRuns = 0; play;) {
            bool campaignScored = false;
            wm.colorCyclingOn = 1;
            app.adventureControl = true;  // computeAdvNetControl GOG 0x41a660: no network, the control is ours
            app.SoundStopAllSamples(true);  // soundManager::stopAllSamples(1) GOG 0x599d90
            if (app.onRunGame) app.onRunGame();
            if (app.lobby.inCampaign && app.CampaignMapScored()) {
                app.loadingBar.count = 20;
                // (inlined at GOG 0x4efa5e..: HD's hook of the function, its frame around the picture, is not there)
                h3::ui::ShowProgressBar(app.ui, app.loadingBar, false);
                app.state.defeatedAllPlayers = 2;  // g_gameResultCampaignMapScored
                // The lobby's local seats are playerData +0xe1 in the original (Game::Setup copies them into the
                // game's records when a game runs; a scored scenario runs none).
                for (size_t p = 0; p < 8; ++p) app.state.rest.players[p].raw[0xe1] = app.world.playerIsLocal[p];
                h3::ui::UnloadProgressBar(app.ui, app.loadingBar);
                campaignScored = true;
            } else {
                RunAdventure(app);  // unloads the loading bar after advManager::open
                app.UnloadProgressBar();  // nothing, unless the adventure's setup failed
                wm.FadeScreen(1, 4, false);  // after the adventure manager is removed
                // remoteCleanup GOG 0x5544b0 unless the command is restart: its local part (the hot seat ends).
                if (app.gameCommand != kRestartCommand) app.RemoteCleanupLocal();
            }
            play = (campaignScored || app.state.gameOver) && app.EndOfGame(campaignScored) && app.gameReady;
            // The last campaign finished leaves its last window's dialogReturn: unless CANCEL, the original runs the
            // scored scenario again and again (goto runGame); h3_game stops after a hundred rounds.
            if (play && campaignScored && ++scoredRuns >= 100) {
                app.Log("oldmain: the scored campaign scenario's runGame loop (the original's) stopped");
                play = false;
            }
        }
    }
    b.Dispose();
    return 0;
}

// --- the high scores ---

namespace {
constexpr int kMonsterObject = 54;
}  // namespace

// The text load's resetHighScores, then highScoreManager::open 0x4e90a0 (.\DATA\HiScore.dat: a short file leaves the
// rest as reset).
void App::DrawMenuBackground() {
    h3::res::Pcx16Resource* p = ui.GetBitmap16("GamSelBk.pcx");
    DrawPicture(*this, p);
    if (p) ui.Dispose(p);
}

void App::LoadHighScores() {
    h3::ui::menu::ResetHighScores(data.early.db.texts.highScores, highScores);
    h3::campaign::ScoreExeData layout;
    if (!data.Layout(layout) || !h3::campaign::LoadScoreConstants(data.exe, layout, scoreConstants))
        Log("the score tables did not load");
    highScoreWorld.menu = &menuWorld;
    highScoreWorld.state = &highScores;
    highScoreWorld.scores = &scoreConstants;
    highScoreWorld.monsterImage = [this](int creature) { return MonsterImage(creature); };
    highScoreWorld.writeHighScores = [this] { WriteHighScores(); };
    highScoreWorld.showHighScore = &showHighScore;
    for (const std::string& path : {opt.userDir + "\\DATA\\HiScore.dat", opt.gameDir + "\\DATA\\HiScore.dat"}) {
        FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) continue;
        std::vector<uint8_t> b(h3::ui::menu::kHighScoreFileBytes);
        const size_t got = std::fread(b.data(), 1, b.size(), f);
        std::fclose(f);
        h3::ui::menu::HighScoresFromBytes(b.data(), got, highScores);
        Log("high scores: " + path);
        break;
    }
}

// writeHighScores (inlined in addScoreToHighScore and highScoreWindowHandler): the two
// tables into the per-user folder's DATA\HiScore.dat (never the game folder).
void App::WriteHighScores() {
    const auto b = h3::ui::menu::HighScoresToBytes(highScores);
    CreateDirectoryA(opt.userDir.c_str(), nullptr);
    CreateDirectoryA((opt.userDir + "\\DATA").c_str(), nullptr);
    const std::string path = opt.userDir + "\\DATA\\HiScore.dat";
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) {
        Log("writeHighScores: cannot write " + path);
        // fileError GOG 0x4f3a60 (g_highScoreFileName): genrltxt line 11 with "HiScore.dat" in an OK box.
        if (const auto a = h3::ui::screens::FileErrorDialog(world.General(11), "HiScore.dat")) RunNormalDialog(*a);
        return;
    }
    std::fwrite(b.data(), 1, b.size(), f);
    std::fclose(f);
}

// NewfullMap::findObjectType(MONSTER, creature): objects.txt's last record of the creature.
std::string App::MonsterImage(int creature) {
    const ObjectsTable& o = Objects();
    std::string name;
    if (!o.ok) return name;
    for (const h3::map::ObjectTypeRecord& r : o.records)
        if (r.type == kMonsterObject && r.subtype == creature) name = o.images.names[r.image];
    return name;
}

// highScoreManager::viewHiScore GOG 0x4e9110: the high score window, modal.
void App::ViewHighScores() {
    h3::ui::menu::HighScoreWindow w(highScoreWorld);
    w.DoModal();
}

}  // namespace app
