// The game after newMap (oldmain's runGame arm): game::setupFirstPlayer, the first doNewTurn, then the original's loop
// (play::RunGame: each player's turn, game::nextPlayer between them, perDay after the last computer). A computer's turn
// is philAI::doAI (play::AiTurn); a local human's turn is the adventure screen below.
//
// The adventure screen is advManager's executive loop (executive::mainLoop over the window manager and the adventure
// manager, screens::ExecutiveDialog) with the ported pieces of the screen: TAdventureMapWindow (the frame, its buttons,
// locators and the bottom view), redrawAdvScreen, completeDraw, updateRadar, the animation tick, setInitialMapOrigin.
// AdvManager::Main is the ported advManager::main with its handlers (h3/adv/adv_manager.h); InputHost below carries
// their calls to play::HumanTurn's commands and the screen. re/notes/app.md lists what is still a stub.
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <tuple>
#include <utility>

#include "h3/mod/hdplus.h"
#include "h3/map/overlaid_player.h"
#include "h3/map/player_record.h"
#include "app/app.h"
#include "app/control/access.h"
#include "app/av.h"
#include "app/combat.h"
#include "app/net.h"
#include "app/replay/player.h"
#include "h3/adv/adv_manager.h"
#include "app/recorder.h"
#include "h3/ui/combat/combat_manager.h"
#include "h3/game/game_unsaved.h"
#include "h3/adv/ai_creatures.h"
#include "h3/adv/ai_hire.h"
#include "h3/adv/battle_saver.h"
#include "h3/adv/env_sounds.h"
#include "h3/adv/event_replay.h"
#include "h3/adv/hd_adv_input.h"
#include "h3/adv/hd_map_repair.h"
#include "h3/adv/hero_magic.h"
#include "h3/adv/new_day.h"
#include "h3/adv/sodsp_adv_input.h"
#include "h3/adv/sodsp_find.h"
#include "h3/combat/battle_stack.h"
#include "h3/content/ids.h"
#include "h3/content/text.h"
#include "h3/game/game_unsaved.h"
#include "h3/game/hd_suits.h"
#include "h3/game/remote_local.h"
#include "h3/map/overlaid_player.h"
#include "h3/map/player_record.h"
#include "h3/net/net_combat.h"
#include "h3/play/ai_turn.h"
#include "h3/play/human_turn.h"
#include "h3/play/next_player.h"
#include "h3/play/remote_turn.h"
#include "h3/res/gzip_writer.h"
#include "h3/res/lod.h"
#include "h3/res/pcx.h"
#include "h3/save/save_game.h"
#include "h3/ui/advmap/adv_cells.h"
#include "h3/ui/advmap/adv_control.h"
#include "h3/ui/advmap/adv_hover.h"
#include "h3/ui/advmap/adv_options.h"
#include "h3/ui/advmap/adv_view.h"
#include "h3/ui/advmap/adv_window.h"
#include "h3/ui/advmap/computer_screen.h"
#include "h3/ui/menu/campaign_brief.h"
#include "h3/ui/menu/lobby_popups.h"
#include "h3/ui/net_dialogs.h"
#include "h3/ui/screens/adventure_options.h"
#include "h3/ui/screens/hd_adv_menu.h"
#include "h3/ui/screens/hd_artifact_view.h"
#include "h3/ui/screens/hd_quest_log.h"
#include "h3/ui/screens/hd_town_portal.h"
#include "h3/ui/screens/hero_meeting.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/level_up.h"
#include "h3/ui/screens/map_pick.h"
#include "h3/ui/screens/overview.h"
#include "h3/ui/screens/scenario_info.h"
#include "h3/ui/screens/sodsp_dialogs.h"
#include "h3/ui/screens/sodsp_find_window.h"
#include "h3/ui/screens/sodsp_save_name.h"
#include "h3/ui/screens/spellbook.h"
#include "h3/ui/screens/split_window.h"
#include "h3/ui/screens/system_options.h"
#include "h3/ui/screens/town_screen.h"
#include "h3/ui/screens/view_world.h"
#include "h3/ui/screens/visit_windows.h"
#include "h3/ui/sprite.h"

namespace app {

namespace {
using namespace h3;
using h3::ui::advmap::AdvMapView;
using h3::ui::advmap::AdvMapWorld;
using h3::ui::advmap::AdvWindow;
using h3::ui::advmap::AdvWindowWorld;
using h3::ui::advmap::Point;

constexpr uint32_t kHeroGoldCostEng = 0x67814c;       // g_heroGoldCost
constexpr uint32_t kEventBuildingsTailEng = 0x688ed4;  // the words after g_eventBuildingIds [9][41]
constexpr uint32_t kGetPlayerNameEng = 0x4ce820;      // getPlayerName: its empty name's pointer at +0x5f
// The same address in the GOG and the ENG HD exe (the bytes compared in both builds):
constexpr uint32_t kCloudType = 0x65f694;     // g_cloudType: 256 shroud edge frames
constexpr uint32_t kTerrainMusic = 0x678330;  // g_terrainMusicIds (setInitialMapOrigin reads 10 bytes)
constexpr int kDays = 1000000;
constexpr int32_t kHotSeatProtocol = 3;  // g_mpNetProtocol of a hot seat game

class Game;

// The adventure window's host: the quick views, the quest test, the sounds, the cheats and the chat.
class WindowHost : public h3::ui::advmap::AdvWindowHost {
public:
    explicit WindowHost(App& a) : app(a) {}
    void HeroQuickView(int hero, int x, int y, bool shadow) override;
    void TownQuickView(int town, int x, int y, bool shadow) override;
    bool QuestActive(int player) override {  // updateQuestLogButton's scan
        return app.questLog.quests && ui::screens::AnyQuestActive(app.world, app.questLog, player);
    }
    // launchSample(name, time, channel): the new day's sound.
    void LaunchSample(const char* name, int time, int channel) override { app.SoundLaunchSample(name, time, channel); }
    void CheckCheatCode(std::string& chatString) override;
    void SendChat(const char* text, int toWho) override;
    App& app;
    Game* game = nullptr;
};

// The visit windows over the screens, with the town screen (townManager over the executive) and the hero screen.
class AppVisitWindows : public ui::screens::ScreenVisitWindows {
public:
    AppVisitWindows(Game& g, ui::screens::ScreenWorld& w, const town::RecruitWorld& rw, const town::MarketWorld& mw)
        : ScreenVisitWindows(w, rw, mw), game(g) {
        redrawAdvScreen = [this] { Redraw(); };
        drawAdventureMapGems = [this] { Gems(); };
        puzzleDraw = [this](int x, int y, int z) { PuzzleBoard(x, y, z); };
    }
    void Redraw();  // Game::Redraw: advManager::redrawAdvScreen(1, 0)
    void Gems();    // advManager::drawAdventureMapGems
    void PuzzleBoard(int x, int y, int z);  // advManager::puzzleDraw(x, y, z, the grail's x, y)
    int TownScreen(int32_t town) override;
    Game& game;
};

// g_dPlay->getNetMsgHandler() GOG 0x5537a0 as the screens' popups and boxes use it (ScreenWorld::netPump during the
// network adventure): the session's current handler - the adventure manager's (advManager::open's setNetMsgHandler),
// a meeting's swap handler (swapManager::open) or a save transfer's pause (CNetMsgHandlerPause) - with its latch,
// checkHandleNet over the session's mirror and its parked abort. Without a session object: the adventure's handler.
class AdvNetPump : public ui::screens::NetPopupPump {
public:
    explicit AdvNetPump(Game& g) : game(g) {}
    uint8_t& InPopup() override;
    void CheckHandleNet(uint8_t inPopup, uint8_t* msgReceived) override;
    bool AbortPopupMsg() override;
    h3::net::NetMsgHandlerBase& Current();
    Game& game;
};

// What a human's commands and the computers' turns read: built once per game.
class Game {
public:
    explicit Game(App& a) : app(a), st(a.state), g(a.state.game), windowHost(a) { windowHost.game = this; }
    bool Setup();
    int Run();

    // A local human's turn: the adventure screen until the turn ends. 0, play::kStop or kNotReproduced.
    int HumanScreen(int32_t player);
    // handleAppSpecificMenuCommands GOG 0x4f4350 during the local human's turn (App::appSpecificMenuCommand).
    long MenuCommand(uint32_t id);
    int Message(const std::string& text, int type = 1, int res1 = -1, int extra1 = 0, int res2 = -1, int extra2 = 0);

    App& app;
    play::GameState& st;
    map::NewMapGame& g;
    play::AiData data;
    play::TurnData td;
    play::AiSession session;
    play::AiTurnHooks th;
    play::TurnHooks tt;
    adv::WeekContext wc;
    adv::NewDayContext dc;
    adv::VisitTexts texts;
    std::vector<combat::CreatureStats> stats;
    std::vector<std::string> arrayText;
    std::vector<uint8_t> hireLimits;  // adv::HireWorld::limitsData
    std::vector<game::EndGameDialog> dialogs;
    std::function<int(int32_t, int32_t)> aiTurns;
    // The environment sounds (advManager +0x224..+0x35f, h3/adv/env_sounds.h): the original's decisions; the playback
    // host plays them (m_loopedSample[id]: GetSample of the sound's name, memSample's volume / looping / channel as
    // insertSound set them, memorySample, stopSample / modifySample of its Miles handle). Without the host: logged
    // stubs. LoadSample answers "loaded" either way (the decisions do not depend on the sample's bytes).
    class EnvHost : public adv::EnvSoundHost {
    public:
        EnvHost(App& a, adv::EnvSounds& s) : app(a), sounds(s) {}
        ~EnvHost() override {
            for (int32_t id = 0; id < adv::kEnvSoundCount; ++id) DisposeSample(id);
        }
        res::SampleResource* Sample(int32_t id) const {
            return id >= 0 && id < adv::kEnvSoundCount ? samples[size_t(id)] : nullptr;
        }
        void StopSample(int32_t id) override {
            if (app.soundHeld) return;
            if (!app.av) return app.Stub("soundManager::stopSample (environment)");
            if (res::SampleResource* s = Sample(id)) app.av->StopSample(s->hsample);
        }
        void ModifySample(int32_t id, int function, int32_t value) override {
            if (app.soundHeld) return;
            if (!app.av) return app.Stub("soundManager::modifySample (environment)");
            if (res::SampleResource* s = Sample(id)) app.av->ModifySample(s->hsample, int16_t(function), value);
        }
        void MemorySample(int32_t id) override {
            if (id >= 0 && id < adv::kEnvSoundCount)
                app.SoundMemorySampleNamed(adv::kLoopingSoundNames[size_t(id)], sounds.channel[size_t(id)],
                                           sounds.volume[size_t(id)], sounds.looping[size_t(id)]);
            if (!app.av) return;
            res::SampleResource* s = Sample(id);
            if (!s) return;
            s->param0 = sounds.channel[size_t(id)];
            s->param1 = sounds.volume[size_t(id)];
            s->param2 = sounds.looping[size_t(id)];
            app.av->MemorySample(s);
        }
        bool LoadSample(int32_t id) override {
            if (app.av && id >= 0 && id < adv::kEnvSoundCount && !samples[size_t(id)])
                samples[size_t(id)] = app.av->GetSample(adv::kLoopingSoundNames[size_t(id)]);
            return true;
        }
        void DisposeSample(int32_t id) override {
            if (id < 0 || id >= adv::kEnvSoundCount || !samples[size_t(id)] || app.soundHeld) return;
            if (app.av) {
                app.av->StopSample(samples[size_t(id)]->hsample);
                app.av->DisposeSample(samples[size_t(id)]);
            }
            samples[size_t(id)] = nullptr;
        }
        App& app;
        adv::EnvSounds& sounds;
        std::array<res::SampleResource*, adv::kEnvSoundCount> samples{};
    };
    adv::EnvSounds envSounds;
    EnvHost envHost{app, envSounds};
    adv::EnvSoundWorld EnvWorld() {
        adv::EnvSoundWorld w;
        w.game = &g;
        w.mapWidth = w.mapHeight = g.map.map.body.size;  // g_mapWidth / g_mapHeight
        w.soundVolume = app.data.early.startup.prefs.config.soundVolume;
        w.playSounds = app.playSounds;  // g_soundManager->m_playSounds (0 during the computers' turns)
        w.host = &envHost;
        w.tables = &app.data.heroTables;
        return w;
    }
    // setEnvironmentOrigin (point, reset) over the game (adv::SetEnvironmentOrigin).
    void EnvironmentOrigin(int32_t x, int32_t y, int32_t z, int32_t reset) {
        if (app.soundHeld) return;  // what is heard stays, and so does what is known of it
        if (adv::SetEnvironmentOrigin(EnvWorld(), envSounds, x, y, z, reset) != 0)
            app.Log("setEnvironmentOrigin not reproduced");
    }
    // trimLoopingSounds (maxSoundsAllowed) over the game (adv::TrimLoopingSounds).
    void TrimSounds(int32_t max) { adv::TrimLoopingSounds(EnvWorld(), envSounds, max); }

    // The screen.
    ui::advmap::AdvMapSprites sprites;
    std::array<uint8_t, 256> cloudType{};
    std::array<uint8_t, 10> terrainMusic{};
    std::optional<res::Pcx8> eventPicture;  // SoD_SP's FMEvent.pcx (LoadEventPicture)
    AdvMapWorld world;
    AdvMapView view;
    ui::advmap::AdvMapHost advHost;
    ui::advmap::AdvControlWorld control;
    WindowHost windowHost;
    AdvWindowWorld aw;
    ui::advmap::BottomViewState bv;
    std::unique_ptr<AdvWindow> window;
    uint8_t visibility = 0;
    uint32_t& animationTimer() { return app.ui.timers[0]; }
    uint32_t lastScroll = 0;

    // The human's turn.
    play::HumanTurn* human = nullptr;
    adv::HdMapRepairLatch mapRepair;
    int32_t replayKey = 0;  // the key of the replay's last input
    std::unique_ptr<AppVisitWindows> visitWindows;
    ui::screens::HeroScreenState heroScreen;
    ui::screens::OverviewState overview;  // the kingdom overview's globals (they outlive the window)
    void Overview(int32_t& action, int32_t& town);
    int TownScreen(int32_t town, bool look = false);
    void WithHeroOnCell(const std::function<void()>& run);
    void ViewerHooks();
    void KeepHooks();
    void LeftForMap();
    void ViewerArrows();
    void OwnRouteArrows();
    bool HeroScreen(int32_t hero);  // true: the hero is dismissed
    map::OwnedArtifactContext ownedArtifacts;
    game::HeroWorld heroWorld;
    uint32_t lastTarget = 0xffffffffu;
    int humanTurns = 0, aiTurnCount = 0;
    bool leave = false;  // the turn ended
    bool quitToMenu = false;
    bool advManagerActive = false;  // the adventure manager's status is STATUS_ACTIVE (in the executive's loop)

    void Redraw();
    // executive::callManager GOG 0x4b0c70's arms for the adventure manager (the only callers: the human's battle and
    // town::view GOG 0x5be210's town screen): suspended, then restored after the other manager's loop.
    void AdvSuspended();
    void AdvRestored();
    bool suspended = false;
    std::optional<int32_t> waitingLevel;  // ElevationImage's while suspended
    void HeroContextShown(int32_t hero, bool routeShown);
    void TownContextShown(int32_t slot, bool update);
    void ContextScreen(int32_t hero, const adv::HeroContextWorld::ContextScreen& s);
    void HeroLosingShown();
    void HeroLostShown();
    void TownLostShown();
    void HeroDeallocatedShown();
    void FizzleDraw();
    void AreaFizzle(const adv::HeroContextWorld::FizzleArea& f);
    void RefreshWorld(int32_t player);
    void LoadEventPicture();
    std::string SodSpArchive() const { return app.data.gameDir + "\\_HD3_Data\\Packs\\SoD_SP\\SoD_SP.lod"; }
    void SelectHero(int32_t hero);
    int32_t selectAfter = -1;  // the hero to select when the command under way ends (App::SelectHero)
    void CenterOn(int x, int y, int z);
    void SyncView();
    void SyncBlackout();
    bool BlackoutComputer() const;
    void ElevationImage(int32_t level, bool redraw);
    bool Multiplayer() const { return td.remoteOn || td.mpProtocol == kHotSeatProtocol; }  // game::isMultiplayer
    void RouteArrows();
    std::vector<uint16_t> route;
    // A walk keeps the route's arrows as showRoute built them before it (the original's array), less the cells it
    // stepped onto (moveHero's *getRouteArrayPtr(next) = 0); the route is rebuilt from the search otherwise.
    bool walking = false;
    // The walk's hidePointer ran (HumanTurn::walkStarting) / its tail after the event is due (HumanTurn::walkEnd):
    // InputHost::DoAdvCommand's forceNewHover, showPointer(1) and the ambient music (ADV-F44).
    bool walkPointerHidden = false;
    // HD's save before each battle (h3/adv/battle_saver.h).
    h3::adv::BattleSaver battleSaver;
    App::HeldSave heldBattle;
    template <class F>
    void SaveBeforeBattle(F f) {
        if (!h3::mod::Current().hd.battleSaver) return;
        h3::adv::BattleSaverWorld w;
        w.game = &g;
        w.currentPlayer = st.currentPlayer;
        w.localPlayer = world.localPlayer;
        w.mapWidth = world.mapWidth, w.mapHeight = world.mapHeight;
        w.saveToDisk = [this] { app.WriteSavedGame("BATTLE", true, true, true, false); };
        w.saveToMemory = [this] { app.WriteSavedGame("BATTLE", true, true, true, false, &heldBattle); };
        w.writeToDisk = [this] { app.WriteHeldSave(heldBattle); };
        f(w);
    }
    bool testTeleporting = false;  // app.testTeleport running (a test aid outside the loop: no fizzle)
    bool walkEndPending = false;
    // processHover's world.
    ui::advmap::HoverTexts hoverTexts;
    control::AdventureAccess access;
    ui::advmap::HoverWorld hover;
    ui::advmap::HoverControl hoverControl;
    ui::advmap::HoverHost hoverHost;
    std::vector<std::string> bankNames;
    // The quests' texts (setDefaultText's context over this game): the hover line, quickInfo and the quest log.
    map::QuestTextContext questCtx;
    bool hoverRefused = false;
    void SetupHover();
    void Hover(int mx, int my);
    void HoverTextAgain();  // the hovered cell's text again (SoD_SP's Alt)
    void PrepareHover();
    void OpenScreen(int32_t player);
    void CloseScreen();
    void InitialOrigin();
    adv::HeroContextWorld* openContext = nullptr;  // advManager::open's hero context (the start of the game)
    bool routeButton = false;  // the route's redraw sets the move button (showRoute's changeButton)
    void ReportFailure(const char* what);
    void NetRefusal();

    // advManager's input (h3/adv/adv_manager.h).
    adv::AdvInputState input;
    adv::AdvInputWorld inWorld;
    std::vector<const char*> generalLines;
    void PullInput();
    void PushInput();
    int commandDepth = 0;  // InputHost::Command under way: the turn's context is the newer one, PushInput leaves it
    void InputWorld();
    const map::MapCell* HoverCell() const;
    void SaveGame();
    int lastImHover = -1;  // g_lastImHoverId 0x65f46c (the adventure options' hover latch)
    // The quick views' world with the adventure manager's fields (h3/ui/screens/quick_views.h).
    ui::screens::QuickViewWorld QuickViews();
    void QuickInfo(int x, int y, int z);
    bool HdArtifactInfo(int x, int y, int z);  // HD.TE's box of an artifact (h3/ui/screens/hd_artifact_view.h)
    // The map drawn on the centred 800x600 canvas (View World, the puzzle map) while above 0: RefreshWorld.
    int centredView = 0;
    void CentredFrame();
    void BindScreen();
    void RebuildScreen(bool atOnce = false);
    void PlaceHover() { hoverControl.mapRect = {8, 8, 592 + ui::Layout().dx, 544 + ui::Layout().dy}; }
    // advManager::checkCastSpell with the spells' windows (viewWorld: advManager::viewWorld's window, the input's).
    void CastSpell(const std::function<void(int32_t spell, int32_t level)>& viewWorld);
    void PickCell(int32_t spell, play::HumanTurn::SpellWindows& out);
    int32_t PickTown(const std::vector<int32_t>& towns);
    int CastleGate(int town);
    // The chat line (g_chatMan): the turn timer's warnings (h3/adv/turn_duration.h) go there.
    ui::advmap::ChatManager chat;
    ui::advmap::ChatHost chatHost;
    void TurnTimerPoll();
    void PollRemote();  // pollRemote GOG 0x5546b0 (pollSound's 60 ms arm)
    // soundManager::switchAmbientMusic(g_terrainMusicIds[terrain]) where the logic changed m_lastTerrain (the exe's
    // table of ten; past it the .data around the table, av::TerrainMusicAt).
    void TerrainMusic(int32_t terrain) {
        if (terrain >= 0 && terrain < int32_t(terrainMusic.size())) {
            app.SoundSwitchAmbientMusic(terrainMusic[size_t(terrain)]);
        } else if (const std::optional<uint8_t> id = h3::av::TerrainMusicAt(terrain)) {
            app.SoundSwitchAmbientMusic(*id);  // the .data around the table (ADV-F33)
        }
    }
    // switchAmbientMusic(g_terrainMusicIds[m_lastTerrain]) (the walk arms' end): nothing for a terrain past the table.
    void AdjustTerrainMusic() {
        const int32_t t = session.adv.lastTerrain;
        if (const std::optional<uint8_t> id = h3::av::TerrainMusicAt(t)) app.SoundSwitchAmbientMusic(*id);
    }
    void WalkStep();
    void AnimateMove(int direction, int dx, int dy);
    // The hero's steps (g_walkSample): advManager::getCursorSampleSet's "horse%02d.wav" of the hero's cell's ground
    // set (10 when flying), played looping (memLooping 0) from the move command (doAdvCommand) and switched when the
    // ground changes (moveHero); stopped with the cursor (stopCursor) at the walk's end.
    void WalkSound();
    void StopWalkSound();
    void WalkSampleStart(int32_t set, bool stopOld);
    static constexpr size_t kWalkSampleSets = 11;  // horse00..10: the ten ground sets and flying
    std::array<h3::res::SampleResource*, kWalkSampleSets> walkSamples{};
    h3::av::MilesHandle walkHandle = 0;
    void MapDraw();
    void AdvUpdateScreen();
    void WalkEnded();
    // game::showComputerScreen / cancelComputerScreen / waitForPlayer's world (h3/ui/advmap/computer_screen.h).
    ui::advmap::ComputerScreen ComputerScreenWorld();
    void WaitForPlayer(const std::string& text, int32_t player);
    void CheckDimNextHero(adv::HeroContextWorld& hc);

    // --- the network game (app/net: remote.cpp's and advmgr.cpp's network parts over the session) ---
    // CAdvMgrNetMsgHandler GOG 0x405e30 (the adventure manager's handler while its game runs).
    h3::net::AdvMgrNetMsgHandler netHandler;
    AdvNetPump netPump{*this};                           // the session's handler for the screens (app.world.netPump)
    ui::screens::NetPopupPump* savedNetPump = nullptr;   // app.world.netPump before the game installed netPump
    bool netReceived = false;  // a game came in (RS_GAME_TRANSMIT_INIT): the screen ends and starts again with it
    bool inLoadRemote = false;  // advManager::loadRemote runs: its loadGame's file was loaded before the screen opened
    bool dropNextPlayer = false;  // onPlayerDropUpdateMsg's nextPlayer: the first turn of RunGame is the one it ends
    int netHandling = 0;       // NetPoll is handling a message: the session's mirror holds the game (no sync)
    // The session's mirror (NetGameState: the players' records, the dead flags, the calendar, the seats) from the
    // game, and what the session's handlers changed in it (a dropped player's seat, the end of the game) back.
    void NetSync();
    void NetSyncBack();
    // g_thisNetGotAdventureControl GOG 0x697788: the app's copy and the turn data's (VictoryContext::adventureControl,
    // read by checkEndGame). Setup copies it once; a network game changes it after Setup (computeAdvNetControl, a
    // received game's startLocalPlayerTurn, a remote turn), so both change together.
    void SetAdventureControl(bool v) {
        app.adventureControl = v;
        data.adventureControl = v;
    }
    // One pass of the session's queue (CNetMsgHandler::checkHandleNet): true when a game was received.
    bool NetPoll();
    // A remote human's turn: the adventure without control until the game comes back (or ends).
    int RemoteTurn(int32_t player);
    void ComputeAdvNetControl();
    void WaitForReadyToPlay();
    // doCombat's network arms for this machine's attacks (VisitWorld::NetBattle) and advManager::doNetCombat GOG
    // 0x4acd70 for an attack on this machine's player (RS_COMBAT_INIT).
    adv::VisitWorld::NetBattle netBattle;
    void SetupNetBattle();
    void NetCombat(h3::net::NetMsg* msg);
    ui::NetDialogWorld NetDialogs(std::vector<std::string>& sprites, int32_t& seed);
    std::array<uint8_t, h3::net::kHeroRecordSize> heroScratch{};
    int32_t heroScratchId = -1;
    // game::getLocalPlayerGamePos GOG 0x4cea20: in the hot seat the current player when human, else
    // game::getLastHuman (the last human seat, 0 without one; a hot-seat save loaded on a computer's turn); a network
    // game's own seat; else the current player (the local human).
    int32_t ScreenPlayer() const {
        if (td.mpProtocol == kHotSeatProtocol) {
            const int32_t pos = st.currentPlayer;
            if (pos >= 0 && pos < 8 && g.players[size_t(pos)].human) return pos;
            for (int32_t i = 7; i >= 0; --i)
                if (g.players[size_t(i)].human) return i;
            return 0;
        }
        return td.remoteOn ? td.localGamePos : st.currentPlayer;
    }
};

int Game::Message(const std::string& text, int type, int res1, int extra1, int res2, int extra2) {
    ui::screens::NormalDialogArgs a;
    a.text = text;
    a.type = type;
    a.res1 = res1, a.extra1 = extra1, a.res2 = res2, a.extra2 = extra2;
    return app.RunNormalDialog(a);
}

void Game::ReportFailure(const char* what) {
    app.Log(std::string("not reproduced: ") + (what ? what : "?"));
    Message(h3::content::CoreGameText("game.notReproduced", {{"what", what ? what : "?"}}));
}

bool Game::Setup() {
    const game::GameDatabase& db = app.data.early.db;
    // AI-20: the computer players' globals as the previous game of this process left them (App::aiStatics).
    if (app.aiStatics.kept) {
        session.ai = app.aiStatics.ai;
        session.attackComputerBonus = app.aiStatics.attackComputerBonus;
        session.attackHumanBonus = app.aiStatics.attackHumanBonus;
        session.hourGlass = app.aiStatics.hourGlass;
        session.moveActive = app.aiStatics.moveActive;
    }
    // The lobby's local seats (playerData +0xe1) into the saved record the turn's worlds read.
    for (int p = 0; p < 8; ++p) st.rest.players[size_t(p)].raw[0xe1] = app.world.playerIsLocal[size_t(p)];
    // The players' whole records for the unchecked reads past the model's arrays (playerData::findTown).
    app.playerRecord = [this](int p, std::array<uint8_t, 0x168>& record) {
        if (p < 0 || p >= 8) return false;
        record = st.rest.players[size_t(p)].raw;
        play::PutPlayerRecord(g.players[size_t(p)], g.playerTowns[size_t(p)], g.visits.players[size_t(p)], record);
        return true;
    };
    // The same records for the hero and town loops that run past their lists (map::PlayerHeroAt, player_record.h).
    map::SetPlayerRecordSource(app.playerRecord);
    // The writes past the lists (ADV-F10, map::GameMemory): the changed record back into the saved bytes and the model.
    map::SetPlayerRecordSink([this](int p, const std::array<uint8_t, 0x168>& record) {
        if (p < 0 || p >= 8) return false;
        st.rest.players[size_t(p)].raw = record;
        play::GetPlayerRecord(record, g.players[size_t(p)], g.playerTowns[size_t(p)], g.visits.players[size_t(p)]);
        return true;
    });
    GameData& d = app.data;
    if (!app.newMapContext) return false;
    // The visits' texts (diff_object_visit.cpp's VisitStand builds the same from the same loaders).
    using game::TextFileId;
    auto lines = [&db](TextFileId id, std::vector<std::string>& out, size_t limit) {
        if (const res::TextFileResource* f = db.texts.File(id).res)
            for (size_t i = 0; i < f->text.Count() && i < limit; ++i) out.push_back(f->text.Line(i));
    };
    lines(TextFileId::AdventureEvent, texts.adventureEvents, ~size_t(0));
    lines(TextFileId::ArtifactEvent, texts.artifactEvents, 144);
    lines(TextFileId::RandomSign, texts.randomSigns, 25);
    lines(TextFileId::MineEvent, texts.mineEvents, 8);
    lines(TextFileId::CrGen1, texts.dwellingNames, ~size_t(0));
    lines(TextFileId::CrGen4, texts.dwellingNames4, ~size_t(0));
    lines(TextFileId::AdvObjNames, texts.objectNames, ~size_t(0));
    texts.general = d.general;
    {
        const game::TextFileSlot& at = db.texts.File(TextFileId::ArrayText);
        size_t from = 0;
        for (int b = 0; b < 14; ++b) from += size_t(game::kArrayTextBlocks[b].count);
        for (size_t k = 0; k < 27 && from + k < at.lines.size(); ++k) texts.armySizes.push_back(at.lines[from + k] ? at.lines[from + k] : "");
        if (at.res)
            for (size_t i = 0; i < at.res->text.Count(); ++i) arrayText.push_back(at.res->text.Line(i));
    }
    for (int k = 0; k < 7; ++k) texts.resources[size_t(k)] = app.ui.res ? app.ResourceName(k) : "";
    for (const game::SecondarySkillText& t : db.secondarySkills) texts.secondarySkills.push_back(t.name);
    for (const game::CreatureBankSetup& b : db.creatureBanks) texts.creatureBanks.push_back(b.name);
    for (const game::CreatureInfo& c : db.creatures) stats.push_back(combat::StatsFromInfo(c));

    data.tables = &d.heroTables;
    data.levels = &d.levelConstants;
    data.townConstants = &d.townConstants;
    data.creatures = &db.creatures;
    data.costs = &db.buildingCosts;
    data.general = &d.general;
    data.puzzles = &d.puzzles;
    data.texts = &texts;
    data.newMap = app.newMapContext.get();
    data.effects = &d.early.artifactEffects;
    data.constants = &d.combatConstants;
    data.attack = &d.attackConstants;
    data.masks = &d.buildingMasks;
    data.stats = &stats;
    for (int k = 0; k < 8; ++k) data.colors[size_t(k)] = app.ColorName(k);
    for (int k = 0; k < 7; ++k) data.resourceNames[size_t(k)] = texts.resources[size_t(k)];
    if (const uint8_t* p = d.exe.At(d.Address(kHeroGoldCostEng), 4)) std::memcpy(&data.heroGoldCost, p, 4);
    if (const uint8_t* p = d.exe.At(d.Address(adv::kHireLimitsWindowVa), adv::kHireLimitsWindowSize)) {
        hireLimits.assign(p, p + adv::kHireLimitsWindowSize);
        data.hireLimits = &hireLimits;
    }
    data.adventureControl = app.adventureControl;  // g_thisNetGotAdventureControl: checkEndGame acts only with it
    // A network game: the victory checks' messages and the map changes go to the session (app/net).
    if (Net(app).RemoteOn()) {
        NetSession& net = Net(app);
        data.remoteOn = true;
        data.victoryNet.transmit = [&net](const std::vector<uint8_t>& m, int32_t toWho) {
            net.Transmit(reinterpret_cast<const h3::net::NetMsg*>(m.data()), toWho, false, true);
        };
        // The session's mirror of the game first (the next human's lists), the seats and the end of the game back
        // after (NetSync / NetSyncBack).
        data.victoryNet.remoteDeadPlayerExit = [&net, this](int32_t player, uint8_t show) {
            NetSync();
            h3::net::HandleRemoteDeadPlayerExit(net.st, net, player, show);
            NetSyncBack();
            // g_currentPlayer moved to the next human with this machine's seat (doNewTurn goes on with it, OORR-Q7-6).
            if (net.st.currentPlayer >= 0 && net.st.currentPlayer < 8) st.currentPlayer = net.st.currentPlayer;
            // The own arm's remoteCleanup clears g_remoteOn (a global): the rest of doNewTurn (the moved seat's
            // setHeroContext network arm, the victory checks) runs as a single machine's.
            if (!net.st.remoteOn) data.remoteOn = td.remoteOn = false;
            return std::optional<h3::game::VictoryContext::Net::AfterExit>(
                {net.st.netLocalGamePos, net.st.remoteOn != 0, net.st.curPlayerBit});
        };
        data.sendMapChange = [&net, this](const std::vector<uint8_t>& m) {
            net.st.thisNetGotAdventureControl = app.adventureControl;
            h3::net::SendMapChange(net.st, net, reinterpret_cast<const h3::net::NetMsg*>(m.data()));
        };
    }

    td.ai = &data;
    td.arrayText = &arrayText;
    td.texts = &db.texts;
    if (const uint8_t* p = d.exe.At(d.Address(kEventBuildingsTailEng), 12)) std::memcpy(td.eventBuildingsTail.data(), p, 12);
    // g_dwellingType's rows 0..127 (a hacked save's town type in town::giveEventReward), the exe's .data bytes.
    if (const uint8_t* p = d.exe.At(d.Address(h3::play::kDwellingTypeRowsAddress), h3::play::kDwellingTypeRows * 4)) {
        td.dwellingTypeRows.resize(h3::play::kDwellingTypeRows);
        std::memcpy(td.dwellingTypeRows.data(), p, h3::play::kDwellingTypeRows * 4);
    }
    td.localGamePos = app.lobby.localGamePos;
    td.mpProtocol = app.lobby.netProtocol;  // g_mpNetProtocol (3: the hot seat)
    app.world.hotseat = app.lobby.netProtocol == 3;
    // g_blackoutPlayer (interpretCommandLine sets it; advManager::open again for the hot seat) and g_numHumanPlayers
    // (the lobby's): game::waitForPlayer's gate.
    td.blackoutPlayer = app.data.early.commandLine.blackoutPlayer != 0 || app.world.hotseat;
    td.numHumanPlayers = app.lobby.numHumanPlayers;
    for (int k = 0; k < 8; ++k) td.playerColors[size_t(k)] = data.colors[size_t(k)];
    for (int k = 0; k < 7; ++k) td.resourceNames[size_t(k)] = data.resourceNames[size_t(k)];
    td.emptyPlayerName = d.exe.CString(d.exe.U32(d.Address(kGetPlayerNameEng) + 0x5f));

    // The computers' turns and what the ported turn hands to the screen.
    th.modelVisit = [this](int32_t hero, map::MapCell* cell, uint32_t) {
        app.Stub("a visit not ported (object type " + std::to_string(cell ? cell->objectType : -1) + ")");
        (void)hero;
        return 0;
    };
    // The computer's shown steps hide the pointer and its move shows it again (attemptStep / moveHero, BT2-A2 / B2).
    th.pointerVisible = [this] { return app.pointerHide == 0; };
    th.hidePointer = [this] { app.HidePointer(); };
    th.showPointer = [this] { app.ShowPointer(false); };
    th.turnEndPointer = [this] { app.ShowPointer(true); };
    th.noDialogMenus = [this](int32_t on) { app.SetNoDialogMenus(on); };
    // checkEndGame(0) GOG 0x4f2ce0 from a visit or a battle's end (heroLoses, giveArtifact's checkForArtifactWin, a
    // town's capture, adv_events, town_buy) inside the local human's turn; the computers' turns keep theirs (0).
    th.checkEndGame = [this] { return human ? human->CommandCheckEndGame() : 0; };
    th.portedMapEvent = true;  // advManager::handleMapEvent: adv::MapEvent
    // A computer's dig (aiAttemptMove at its grail guess): th.processSearch unset, the turn's own port
    // (AiTurn::ProcessSearch, advManager::processSearch GOG 0x40ec90).
    th.dialogs = &dialogs;
    // doCombat's "under attack" message of the hot seat: waitForPlayer's screen (computer_screen.h).
    th.blackoutPlayer = td.blackoutPlayer;
    th.numHumanPlayers = td.numHumanPlayers;
    th.waitForPlayer = [this](const std::string& text, int32_t player) { WaitForPlayer(text, player); };
    // overrideBottomView(BOTTOM_VIEW_DEFAULT, -1) and updBottomView(0, 1, 1): a human's visit before its question.
    th.bottomViewDefault = [this] {
        if (!window) return;
        ui::advmap::OverrideBottomView(bv, window->world, ui::advmap::BottomViewState::kDefault, -1);
        ui::advmap::UpdBottomView(bv, *window, false, true, true);
    };
    // advManager::bvResMsg(msg, resType, resQty) 0x416060: the bottom view's resource message.
    th.bottomViewMessage = [this](const std::string& text, int32_t resource, int32_t amount) {
        if (window) ui::advmap::BvResMsg(bv, *window, text.c_str(), resource, amount);
    };
    // Block B0 part 3: HD.TE's status line instead of a visit's message box (Options::Hd::skipMapMessages):
    // mouseManager::showPointer(1), HD's two icon records, then status(text, type, value, 7000) FUN_010b1fe0.
    th.hdStatus = [this](const adv::HdStatusMessage& m) {
        app.ShowPointer(true);
        if (!window) return;
        ui::advmap::HdStatusIconRecord records[2];
        if (!app.smallFont || !ui::advmap::MakeHdStatusRecords(app.ui, m, *app.smallFont, &app, records)) {
            app.Stub("HD status line: an icon's caption past its table");
            return;
        }
        app.Log("HD status line (type " + std::to_string(m.type) + ", value " + std::to_string(m.value) + "): " + m.text);
        bv.hdIcons[0] = records[0], bv.hdIcons[1] = records[1];
        ui::advmap::HdStatus(bv, *window, m.text, m.type, m.value, 7000);
    };
    th.answer = [this](const game::EndGameDialog& e) -> int32_t {
        dialogs.clear();
        return app.ShowRecordedDialog(e, [this](int32_t town) { return TownScreen(town); });
    };
    // The messages nextPlayer / doNewTurn record without an answer (the new week's or month's, the death countdown's,
    // waitForPlayer's without its screen): normalDialog GOG 0x4f6570 shows each, as the original does (they were
    // recorded and never shown).
    th.messageRecorded = [this](const game::EndGameDialog& e) {
        dialogs.clear();
        app.ShowRecordedDialog(e, [this](int32_t town) { return TownScreen(town); });
    };
    th.levelUp = [this](const game::HeroState& h, int32_t primary, int32_t icon1, int32_t icon2) -> int32_t {
        // hero::checkLevel's window (its launchSample("nwherolv.82m", -1, 3) is the logic's, through the sound sink):
        // TLevelUpWindow(hero, primary, icon1, icon2) with doModal(0); its g_dialogDeadline: 15 s with the turn timer
        // close (the solo seat's 2 s: no solo play here). The dialog return: 2010 / 2011 the skill, 9999 the timeout.
        if (human) g.lastSeed = human->LevelSeed();  // checkLevel's sRand seed, as the original's global holds it
        ui::screens::LevelUpTimes times;  // the constructor's g_dialogDeadline (no solo seat in h3_game)
        times.remoteOn = app.world.remoteOn;
        times.currentLocalHuman = app.world.LocalHuman(app.world.currentPlayer);
        times.turn = &app.turnDuration;
        times.turnWorld = app.TurnWorld();
        uint32_t deadline = ui::screens::LevelUpDeadline(0, times);
        // checkLevel's own g_dialogDeadline = 15000 in a multiplayer game whose turn timer ran out (TH-T3).
        deadline = ui::screens::CheckLevelDeadline(deadline, app.world.remoteOn || app.world.hotseat,
                                                   [this] { return app.turnDuration.IsExpired(app.TurnWorld()); });
        ui::screens::LevelUpWindow window(app.world, h, primary, icon1, icon2, deadline);
        window.DoModal(false);
        return app.ui.wm->dialogReturn;
    };
    // hero::giveExperience GOG 0x4e33b0's level-limit window: normalDialog(text, 1, -1, -1, 0x11, 0, -1, 0, -1, 0, -1, 0).
    th.experienceLimit = [this](const game::HeroState& h) {
        ui::screens::NormalDialogArgs a;
        a.text = game::ExperienceLimitText(h, app.data.general);
        a.res1 = 0x11;
        a.extra1 = 0;
        app.NormalDialog(a);
    };
    th.extendedDialog = [this](const std::string& text, const std::vector<std::pair<int32_t, int32_t>>& rewards,
                               int32_t timeout) {
        app.RunExtendedDialog(text, rewards, -1, -1, timeout);  // extendedDialog(text, rewards, -1, -1, timeout)
    };
    th.turnTimerOn = [this] { return app.turnDuration.IsOn(app.TurnWorld()); };
    // A computer's step shown where the local player sees it (getMoveShowIt: g_completeDrawEnabled): animateMove's
    // frames and, at the step's end, completeDraw(0) and updateScreen(0, 0) - the original's own drawing inside
    // moveHero, so the view follows the computer's hero as it does there.
    th.animateMove = [this](int32_t direction, int32_t dx, int32_t dy) {
        if (window) AnimateMove(direction, dx, dy);
    };
    th.terrainMusic = [this](int32_t terrain) { TerrainMusic(terrain); };
    // setHeroContext / setTownContext's forceMouseMove (doNewTurn's context of the local human): the queued move
    // reaches advManager::main, whose checkScreenScroll scrolls when the pointer rests at the screen's edge (parity P2
    // finding F18: hot seat, the pointer left at the bottom edge by a click under the turn's event message).
    th.forceMouseMove = [this] { app.input->ForceMouseMove(); };
    // advManager::teleportTo's end (drawn): updateRadar(1, 1, 0, 0, 0) GOG 0x413790, completeDraw(0) GOG 0x40f870.
    // teleportTo's completeDraw(0) after its sample: the view before the move, the fizzle's source (ADV-F44).
    th.teleportStart = [this] {
        if (!window) return;
        SyncView();
        RefreshWorld(world.localPlayer);
        RouteArrows();
        ui::advmap::CompleteDraw(view, world, false);
    };
    th.areaFizzle = [this](const adv::HeroContextWorld::FizzleArea& f) { AreaFizzle(f); };
    th.teleportShown = [this] {
        if (!window) return;
        SyncView();
        RefreshWorld(world.localPlayer);
        ui::advmap::UpdateRadar(view, world, true, true, false, false, false);
        RouteArrows();
        ui::advmap::CompleteDraw(view, world, false);
    };
    // A computer's or a remote player's step: endMoveHero's updateRadar(1, 1, 0, 0, 0) GOG 0x413790 (and a remote
    // move's team-mask call): the logo shown again when a redraw cleared it, or the radar redrawn (L1-05).
    th.radarUpdated = [this] {
        if (!window) return;
        SyncView();
        RefreshWorld(world.localPlayer);
        ui::advmap::UpdateRadar(view, world, true, true, false, false, false);
    };
    // doNewTurn's setHeroContext / setTownContext run in the turn's context (the computers' own draw nothing there).
    th.heroContextShown = [this](int32_t hero, bool routeShown) { HeroContextShown(hero, routeShown); };
    th.townContextShown = [this](int32_t slot, bool update) { TownContextShown(slot, update); };
    th.contextScreen = [this](int32_t hero, const adv::HeroContextWorld::ContextScreen& s) { ContextScreen(hero, s); };
    // The ownership screens in the computer's turn (ADV-F44): the same as the human turn's.
    th.heroLosingShown = [this] { HeroLosingShown(); };
    th.heroLostShown = [this] { HeroLostShown(); };
    th.fizzleDraw = [this] { FizzleDraw(); };
    th.townLostShown = [this] { TownLostShown(); };
    th.heroDeallocatedShown = [this] { HeroDeallocatedShown(); };
    th.walkSampleStart = [this](int32_t set, bool stopOld) { WalkSampleStart(set, stopOld); };
    th.walkSampleStop = [this] { StopWalkSound(); };
    th.environmentOrigin = [this](uint32_t c, int32_t reset) {
        EnvironmentOrigin(adv::PointX(c), adv::PointY(c), adv::PointZ(c), reset);
    };
    th.completeDraw = [this] {
        if (!window) return;
        SyncView();
        RefreshWorld(world.localPlayer);
        RouteArrows();
        ui::advmap::CompleteDraw(view, world, false);
        AdvUpdateScreen();
    };
    // philAI::doAI's updBottomView(0, 1, 1) at the computer's turn start: the enemy turn's view (a human's new-turn
    // view left from the hot seat's previous human is replaced; parity P2 finding F16).
    th.pollSound = [this] { app.PollSound(); };  // philAI::doAI's first call
    th.updateBottomView = [this] {
        if (!window) return;
        RefreshWorld(world.localPlayer);
        ui::advmap::UpdBottomView(bv, *window, false, true, true);
    };
    // The AI's searches: m_advWindow->animateBottomView(0) (the hourglass a frame on when its delay passed, ADV-F44).
    th.animateBottomView = [this] {
        if (window) window->AnimateBottomView(false);
    };
    th.elevationImage = [this](int32_t level, bool redraw) { ElevationImage(level, redraw); };
    // doCombat's setPointer(2, DEFAULT_SET) and showPointer(1) before a battle with a human side (C34: a quick
    // combat kept the adventure pointer).
    th.combatPointer = [this] {
        constexpr int kWaitFrame = 2, kDefaultSet = 0;
        app.SetPointer(kWaitFrame, kDefaultSet);
        app.ShowPointer(true);
    };
    // doCombat's setPointer(0, ADVENTURE_SET) and showPointer(1) after the battle (ADV-F44: the combat's pointer was
    // left in a computer's turn, where no hover sets one).
    th.combatAdventurePointer = [this] {
        constexpr int kAdventureFrame = 0, kAdventureSet = 1;
        app.SetPointer(kAdventureFrame, kAdventureSet);
        app.ShowPointer(true);
    };
    // CTurnDurationPause around every map battle (doCombat): the real-time turn timer stops (L2B-A01).
    th.turnPause = [this] {
        SaveBeforeBattle([this](const adv::BattleSaverWorld& w) { battleSaver.Combat(w); });  // doCombat's first hook
        app.TurnTimerPause();
    };
    th.turnResume = [this] { app.TurnTimerResume(); };
    th.combatEnd = [this](bool computerTurn, bool remoteOn) {
        if (computerTurn && !remoteOn && window) {
            ui::advmap::ComputerScreen c = ComputerScreenWorld();
            ui::advmap::ShowComputerScreen(c);
        }
        app.SetNoDialogMenus(computerTurn ? 0 : 1);
    };
    th.combatShowPointer = [this] { app.ShowPointer(true); };
    // dispatchEvent's screen calls (ADV-T08; adv::VisitWorld::ScreenCall).
    th.screen = [this](adv::VisitWorld::ScreenCall call) {
        using Call = adv::VisitWorld::ScreenCall;
        constexpr int kAdventureFrame = 0, kAdventureSet = 1;
        constexpr uint32_t kEyeDelayMs = 2000;
        if (call == Call::kMonsterRedraw) return;  // drawn by the step's completeDraw with the attack pose
        if (call == Call::kAdventurePointer) {
            app.SetPointer(kAdventureFrame, kAdventureSet);
            app.ShowPointer(true);
            return;
        }
        if (!window) return;
        SyncView();
        RefreshWorld(world.localPlayer);
        if (call == Call::kHeroLocators) {
            window->UpdateHeroLocators(-1, true, true);
            return;
        }
        if (call == Call::kHeroLocator) {  // doEventBoat's / doEventAnchor's updateHeroLocator(-1, 1, 1)
            window->UpdateHeroLocator(-1, true, true);
            return;
        }
        if (call == Call::kHeroLocatorsQuiet) {  // the Rally Flag's updateHeroLocators(-1, 0, 0)
            window->UpdateHeroLocators(-1, false, false);
            return;
        }
        if (call == Call::kBottomView) {  // the Rally Flag's advManager::updBottomView(1, 1, 1) GOG 0x415de0
            ui::advmap::UpdBottomView(bv, *window, true, true, true);
            return;
        }
        RouteArrows();
        ui::advmap::CompleteDraw(view, world, false);
        if (call == Call::kEyeView) ui::advmap::UpdateRadar(view, world, true, true, false, false, false);
        AdvUpdateScreen();
        if (call == Call::kEyeView) app.ui.DelayTil(app.Time() + kEyeDelayMs);
    };
    th.humanCombat = [this](const adv::VisitWorld::HumanBattle& b) {  // the combat screen (app/combat.cpp)
        CombatHostData host;
        host.app = &app;
        host.game = &g;
        host.ai = &data;
        host.stats = &stats;
        {  // game::getLocalPlayerGamePos GOG 0x4cea20 (hot seat: the net seat if human, else the last human player)
            game::VictoryContext vc;
            vc.mpProtocol = app.lobby.netProtocol;
            vc.localGamePos = app.lobby.localGamePos;
            adv::OwnershipContext own;
            own.localPlayer = app.lobby.netLocalGamePos;
            vc.own = &own;
            host.localPlayer = game::LocalPlayerGamePos(g, vc);
        }
        host.owned = &ownedArtifacts;
        host.chat = &chat;
        host.chatHost = &chatHost;
        host.multiplayer = app.world.remoteOn || app.world.hotseat;  // game::isMultiplayer
        host.sendChat = [this](const char* text, int toWho) { windowHost.SendChat(text, toWho); };
        host.cheater = &app.state.rest.cheater;
        if (app.lobby.inCampaign) host.campaignCheater = &app.campaignState.isCheater;
        // The combat cheat's checkForArtifactWin and checkEndGame(0) in the turn's worlds (a game it ended: g_gameOver,
        // read after the command).
        host.checkArtifactWin = [this] { return human ? human->ArtifactWin() : int(map::kNotReproduced); };
        host.checkEndGame = [this] {
            if (!human) return int(map::kNotReproduced);
            const int r = human->CheckEndGame(0);
            return r == play::kStop ? 0 : r;
        };
        // executive::callManager GOG 0x4b0c70 (h3/ui/executive.h) from the adventure manager: it is suspended, the combat
        // manager runs (RunHumanBattle), then on the return to the adventure manager redrawAdvScreen(1, 0), forceNewHover
        // (the hover cell forgotten, processHover at the pointer), overrideBottomView(BOTTOM_VIEW_DEFAULT, -1) and the
        // fade in when the screen waits for it, kbChangeMenu(g_dfltMenu) GOG 0x4f8180 (the window's menu bar). The
        // adventure window's widgets sleep while the battle runs (heroWindow::sleepAllWidgets GOG 0x5ff5b0): a quick
        // combat has no window over them, and the clicks during it reach none.
        struct CallHost : ui::ExecutiveHost {
            Game& gm;
            CombatHostData& data;
            const adv::VisitWorld::HumanBattle& battle;
            std::optional<adv::VisitWorld::HumanBattleResult> result;
            CallHost(Game& g, CombatHostData& d, const adv::VisitWorld::HumanBattle& b) : gm(g), data(d), battle(b) {}
            int InputOpen(int) override { return 0; }
            void InputClose() override {}
            void ShutDown(int line) override {
                gm.app.Log("executive: shutDown (genrltxt line " + std::to_string(line) + ")");
            }
            void SoundClose() override {}
            void EarlyShutDownSystem() override {}
            void MainLoop() override {
                const ui::WindowManager::BattleScope canvas(*gm.app.wm);
                result = RunHumanBattle(data, battle);
            }
            void AdvSuspended() override { gm.AdvSuspended(); }
            void AdvRestored() override { gm.AdvRestored(); }
        } call(*this, host, b);
        app.executive.current = &app.advNode;  // the adventure manager dispatches the visit
        app.executive.CallManager(call, &app.combatNode);
        return call.result;
    };
    // doNewTurn's screen part: the view at the turn's start and the new turn's bottom view ("day N", 3 seconds).
    tt.defaultPointer = [this](int32_t frame) { app.SetPointer(frame, 0); };  // setPointer(frame, DEFAULT_SET)
    tt.backgroundAnimation = [this](uint8_t on) {
        if (window) window->animateInBackground = on;  // setBackgroundAnimation (m_animateInBackground)
    };
    tt.newTurnScreen = [this](adv::HeroContextWorld& context) {
        if (!window) return;
        if (tt.newTurnLocalHuman) app.playSounds = 1;  // doNewTurn: m_playSounds = 1 for a local human, before the view
        RefreshWorld(st.currentPlayer);
        window->UpdateResourceDisplay(true, true);  // updateResourceDisplay(1, 1) before the origin (ADV-F44)
        // setInitialMapOrigin's mobilizeCurrHero(0, 0, 0) in the turn's context: setHeroContext of the current hero
        // moves the view there and sets the environment's sounds; without it the view stayed where the computers'
        // turns left it and the music followed that ground (parity P2 finding F10: the hot seat's next human).
        openContext = &context;
        InitialOrigin();
        openContext = nullptr;
        Redraw();
        ui::advmap::OverrideBottomView(bv, window->world, ui::advmap::BottomViewState::kNewTurn, -1);
        ui::advmap::UpdBottomView(bv, *window, true, true, false);
        app.wm->UpdateFull(0, 0, ui::Layout().w, ui::Layout().h);
    };
    // nextPlayer's forceNewHover for the local human whose turn begins.
    tt.forceNewHover = [this] {
        if (!window) return;
        int x = 0, y = 0;
        app.MouseCoords(x, y);
        view.lastHoverX = -1;
        session.adv.lastHoverX = -1;
        RefreshWorld(st.currentPlayer);
        Hover(x, y);
    };
    // game::nextPlayer's screens: the computer's turn screen, and between two humans of this machine the hot seat's
    // blackout with the next player's message box (h3/ui/advmap/computer_screen.h).
    // nextPlayer's computer arm: overrideBottomView(BOTTOM_VIEW_8, -1), showComputerScreen, ... and
    // overrideBottomView(BOTTOM_VIEW_DEFAULT, -1) at its end.
    tt.showComputerScreen = [this] {
        if (!window) return;
        ui::advmap::OverrideBottomView(bv, window->world, ui::advmap::BottomViewState::kOff, -1);
        ui::advmap::ComputerScreen c = ComputerScreenWorld();
        ui::advmap::ShowComputerScreen(c);
        ui::advmap::OverrideBottomView(bv, window->world, ui::advmap::BottomViewState::kDefault, -1);
    };
    tt.cancelComputerScreen = [this] {
        if (!window) return;
        ui::advmap::ComputerScreen c = ComputerScreenWorld();
        ui::advmap::CancelComputerScreen(c);
    };
    tt.waitForPlayer = [this](const std::string& text, int32_t player) { WaitForPlayer(text, player); };
    // nextPlayer's setNoDialogMenus (0: a computer's turn, 1: a local human's) and a local human's inputManager::flush:
    // what was queued during the other players' turns is dropped (L2B-B03).
    tt.noDialogMenus = [this](int32_t on) { app.SetNoDialogMenus(on); };
    tt.flushInput = [this] { app.input->Flush(); };
    // doNewTurn's checkDimNextHeroBut after the new context (L2B-B02).
    tt.nextHeroButton = [this](adv::HeroContextWorld& hc) { CheckDimNextHero(hc); };
    // The turn timer: the lobby's duration (updateTurnDuration in beginNewGame / beginSavedGame: setDuration), cleared
    // at a local human's turn end and started before its doNewTurn (game::nextPlayer).
    app.turnDuration.SetDuration(app.lobby.turnDurationMs);
    tt.turnDurationClear = [this] { app.turnDuration.Clear(); };
    tt.turnDurationStart = [this] { app.turnDuration.Start(app.TurnWorld()); };
    // nextPlayer's autosave after a local human's turn (g_config.m_autosave) and the solo mode's one:
    // drawRolloverText(genrltxt 108 "Autosaving..."), saveGame(genrltxt 77, 1, 0, 1, 0) GOG 0x4beea0,
    // drawRolloverText(""). (Left unset, h3_game never wrote AUTOSAVE: parity P2 finding F17.)
    td.autosave = app.data.early.startup.prefs.config.autosave != 0;
    tt.autosave = [this](int32_t) {
        const auto general = [this](size_t i) { return app.data.general.size() > i ? app.data.general[i] : std::string(); };
        constexpr size_t kTextAutosaveName = 77, kTextAutosaving = 108;
        if (window) window->SetRolloverLine(general(kTextAutosaving).c_str());
        app.WriteSavedGame(general(kTextAutosaveName), true, false, true, false);
        if (h3::mod::Current().hd.dayStampSaves) app.CopyDaySave(general(kTextAutosaveName));
        if (window) window->SetRolloverLine("");
    };
    // game::nextPlayer's network arms (app/net): the session's records follow the game's before each send.
    td.remoteOn = Net(app).RemoteOn();
    if (td.remoteOn) {
        NetSession& net = Net(app);
        tt.netTurnUpdate = [&net](int32_t pos) {
            h3::net::MsgPlayerPos m{h3::net::NetMsg(h3::net::kRsTurnUpdate, sizeof(h3::net::MsgPlayerPos)), pos};
            net.Transmit(&m.h, 0x7f, false, true);
        };
        SetupNetBattle();
        th.netBattle = &netBattle;
        // The solo mode's flags are the adventure window's ("gosolo" typed into its chat line); nextPlayer's question:
        // normalDialogTimeOut(genrltxt 663, 2, 2000, ...).
        tt.goSolo = &aw.goSolo;
        tt.soloPos = &aw.soloPos;
        tt.soloQuestion = [this] {
            const std::string text = app.data.general.size() > 663 ? app.data.general[663] : std::string();
            app.RunNormalDialog(ui::screens::NormalDialogTimeOut(text, 2, 2000));
            return int32_t(app.wm->dialogReturn);
        };
        // checkForTimeLimitExpired and checkEndGame after perDay are play::NextPlayer's own (no hook).
        // A remote human's turn (play::NextPlayer decides toWho and makeOrig): the session's flags and its transfer.
        tt.adventureControl = &net.st.thisNetGotAdventureControl;
        tt.playerDrop = &net.st.playerDrop;
        tt.playerTurn = &net.st.playerTurn;
        tt.transmitSaveGame = [this, &net](int32_t toWho, bool makeOrig) -> int {
            SetAdventureControl(net.st.thisNetGotAdventureControl != 0);
            NetSync();
            return net.TransmitSaveGame(toWho, 0, true, makeOrig) ? 1 : 0;
        };
        // updateRadar(1, 1, 0, 0, 0) is the screen's.
    }
    chatHost.time = [this] { return app.Time(); };
    chatHost.samplePlaying = [this](uint32_t h) { return app.ChatSamplePlaying(h); };
    chatHost.memorySample = [this](int sample) { return app.ChatMemorySample(sample); };
    chatHost.turnClose = [this](uint32_t howClose) { return app.turnDuration.IsClose(app.TurnWorld(), howClose); };
    chatHost.displayBlocked = [] { return false; };
    chatHost.turnPrefix = d.general.size() > 54 ? d.general[54].c_str() : "";
    chat.Init();
    tt.resourceDisplay = [this] {
        if (window) window->UpdateResourceDisplay(true, true);
    };
    tt.extended = [this](const play::RewardDialog& r) {
        app.RunExtendedDialog(r.text, r.rewards);  // extendedDialog(text, rewards, -1, -1, 0)
    };

    wc.game = app.newMapContext.get();
    dc.tables = &d.heroTables;
    dc.levelConstants = &d.levelConstants;
    dc.townConstants = &d.townConstants;
    dc.activePlayer = true;
    dc.week = &wc;
    // dc.checkEndGame unset: play::NextPlayer runs the game's checkEndGame(0) after perDay's resources victory.
    aiTurns = play::AiTurns(st, data, session, th);
    SyncBlackout();

    // The screen's DEFs and tables.
    ui::advmap::ConstructAdvMapView(view, sprites, world.completeDrawEnabled);  // advManager::advManager GOG 0x406df0
    if (!ui::advmap::LoadAdvMapSprites(d.rc, sprites, [this] { app.ProgressBar(false); })) app.Log("some adventure map sprites are missing");
    LoadEventPicture();
    // Both exe layouts (the tables were read for the GOG exe only: with HD Mod's exe every shroud cell was the full
    // shroud frame - hard fog edges - and the terrain music ids were zero).
    if (const uint8_t* p = d.exe.At(kCloudType, 256)) std::memcpy(cloudType.data(), p, 256);
    if (const uint8_t* p = d.exe.At(kTerrainMusic, 10)) std::memcpy(terrainMusic.data(), p, 10);
    for (const std::string& line : d.general) generalLines.push_back(line.c_str());
    return true;
}

// SoD_SP's picture of a hidden event: its pack's archive, in whatever folder of HD Mod's packs it lies (the loader
// 0x1000db40 takes the name from the pack's language file: FMEvent.pcx in each). None: hidden events are not shown.
void Game::LoadEventPicture() {
    std::error_code ec;
    for (const auto& pack : std::filesystem::directory_iterator(app.data.gameDir + "\\_HD3_Data\\Packs", ec)) {
        res::LodArchive lod;
        std::vector<uint8_t> bytes;
        if (!lod.Open((pack.path() / "SoD_SP.lod").string())) continue;
        const int at = lod.FindIndex("FMEvent.pcx");
        res::Pcx8 picture;
        if (at < 0 || !lod.Read(at, bytes) ||
            !res::ParsePcx8(bytes.data(), bytes.size(), "FMEvent.pcx", app.data.rc.format, picture))
            continue;
        eventPicture = std::move(picture);
        return;
    }
}

void Game::RefreshWorld(int32_t player) {
    world.game = &g;
    world.sprites = &sprites;
    world.eventPicture = eventPicture ? &*eventPicture : nullptr;
    // The adventure screen is laid out for the whole surface; View World and the puzzle map (windows made for 800x600)
    // draw the map on their own centred canvas.
    const ui::ScreenLayout layout = centredView ? ui::ScreenLayout() : ui::Layout();
    world.layout = layout;
    world.screen = centredView || !app.wm->Full() ? &app.ui.Screen() : app.wm->Full();
    world.blend = app.ui.blend;
    world.systemPalette = &app.data.systemPalette;
    world.cloudType = cloudType.data();
    world.mapWidth = g.map.scenario.mapWidth;
    world.mapHeight = g.map.scenario.mapHeight;
    world.visibilityBit = uint8_t(session.visibilityBit);
    world.wholeMap = app.viewer.wholeMap;
    adv::g_reveal = !app.viewer.wholeMap                                        ? adv::Reveal::kOff
                    : app.data.early.startup.prefs.config.blackoutComputer != 0 ? adv::Reveal::kOnOverBlackout
                                                                                : adv::Reveal::kOn;
    world.currentPlayer = st.currentPlayer;
    world.localPlayer = player;
    const map::PlayerState& ps = g.players[size_t(player)];
    world.currentHero = g.players[size_t(st.currentPlayer)].currentHero;
    world.localHero = ps.currentHero;
    world.currentPlayerHuman = g.players[size_t(st.currentPlayer)].human != 0;
    world.currentPlayerLocalHuman = world.currentPlayerHuman && st.currentPlayer == player;
    world.radarRect = {630 + layout.dx, 26, 144, 144};
    world.hd = app.ui.hd;  // HD's view frame on the radar
    world.res = &app.data.rc;
    world.updateScreen = [this](int x, int y, int w, int h) {
        if (centredView)
            app.wm->UpdateScreen(x, y, w, h);
        else
            app.wm->UpdateFull(x, y, w, h);
    };
    world.pollSound = [this] { app.PollSound(); };  // pollSound GOG 0x4ed490 (completeDraw's first and last call)
    // CDPlayHeroes::getNetMsgHandler()->isInPopup(): the session's current handler (the adventure manager's, or a
    // meeting's swap handler), through the screens' popup pump.
    world.netPopupBlocks = [this] { return app.world.netPump && app.world.netPump->InPopup() != 0; };
    // g_remoteOn: completeDraw draws without g_completeDrawEnabled (the waiting machine) and keeps the popup gate.
    world.remoteOn = td.remoteOn ? 1 : 0;
    world.messageBypass = &session.adv.messageBypass;
    // completeDraw's tail: g_chatMan.updateWidget(chat text, 1, 20), drawChatText(0).
    world.drawChat = [this] {
        if (!window || !window->chatTextWidget) return;
        chat.UpdateWidget(window->chatTextWidget, true, 20, chatHost);
        window->DrawChatText(false);
    };
    world.updateBottomView = [this] {
        if (window) ui::advmap::UpdBottomView(bv, *window, false, true, true);
    };
    world.showFps = [] {};
    app.world.localPlayer = player;
    // g_curWatchPlayer: the hot seat's is the session's (nextPlayer's human, the loaded game's current player - a
    // computer's on a hot-seat save loaded on its turn: the resource bar in its colour); else the screen's player.
    app.world.watchPlayer = td.mpProtocol == kHotSeatProtocol ? session.curWatchPlayer : player;
    app.world.currentPlayer = st.currentPlayer;
    app.world.netLocalPlayer = st.currentPlayer;  // g_netLocalGamePos: the acting player
    // A network game's local seat is the lobby's (playerData +0xe1); otherwise every human plays at this machine.
    for (int p = 0; p < 8; ++p)
        app.world.playerIsLocal[size_t(p)] = td.remoteOn ? st.rest.players[size_t(p)].raw[0xe1]
                                                         : uint8_t(p == player || g.players[size_t(p)].human);
    visibility = uint8_t(session.visibilityBit);
    aw.sw = &app.world;
    aw.host = &windowHost;
    aw.mapVisibilityBit = &visibility;
    aw.isDead = g.isDead;
    for (int p = 0; p < 8; ++p) aw.teams[size_t(p)] = int8_t(g.map.header.U8(0x0d + size_t(p)));
    // sendChat's g_game->isMultiplayer and g_remoteOn: no cheat codes in a hot seat or a network game. Left false,
    // ours took the cheats in a hot seat where the original ignores them.
    aw.multiplayer = Multiplayer();
    aw.remoteOn = td.remoteOn ? 1 : 0;
}

// g_config.m_blackoutComputer as the ported context reads it (AdvContext::blackoutComputer): the original's
// getMoveShowIt, setHeroContext, the AI's moves and its spells read the global itself, so the context's copy follows
// the preferences (and the system options window that sets them). Left at its default of 1, every computer move was
// treated as blacked out: the walking hero was lifted off its cell and never drawn as the cursor, so other players'
// heroes vanished from the screen while they moved.
bool Game::BlackoutComputer() const {
    return app.data.early.startup.prefs.config.blackoutComputer != 0 &&
           !app.viewer.wholeMap;  // a watched recording shows them
}
void Game::SyncBlackout() { session.adv.blackoutComputer = BlackoutComputer() ? 1 : 0; }

// The view's fields the ported context (h3/adv/hero_context.h) keeps as advManager's: the origin, the moving hero
// drawn as the cursor (its stand sequence from the facing), the route flag.
void Game::SyncView() {
    const adv::AdvContext& a = session.adv;
    const uint32_t o = a.radarOrigin;
    auto sx = [](uint32_t v, int bits) { return int(int32_t(v << (32 - bits)) >> (32 - bits)); };
    view.radarOrigin = Point::Make(sx(o, 10), sx(o >> 16, 10), sx(o >> 26, 4));
    view.drawCursor = a.drawCursor;
    view.cursorType = a.cursorType;
    view.cursorFrameCount = a.cursorFrameCount;
    view.cursorSequence = a.cursorSequence;
    view.showRoute = app.viewer.keepWay && app.viewer.way.size() > 1 ? 1 : app.viewer.noRoute ? 0 : a.routeShown;
    view.movingObjectIndex = a.movingObjectIndex;
    view.movingObjectSequence = a.movingObjectSequence;
    view.movingObjectFrame = a.movingObjectFrame;
    // g_completeDrawEnabled 0x6989c0 is one global in the original: completeDraw(force 0) draws nothing while it is 0
    // (a computer's turn, the hot seat's waitForPlayer before cancelComputerScreen; parity P2 finding F16).
    world.completeDrawEnabled = a.completeDrawEnabled;
}

// showRoute's arrows from the route the ported context built (h3/adv/hero_context.h ShowRoute: seedTo, buildPath).
void Game::RouteArrows() {
    OwnRouteArrows();
    // The replay viewer's pause: the game's own loop draws what the viewer shows, not the route the recorded player had left.
    if (app.viewer.keepWay && app.viewer.way.size() > 1)
        ViewerArrows();
    else if (app.viewer.noRoute)
        view.showRoute = 0;
}
void Game::OwnRouteArrows() {
    const int levels = g.map.header.HasUnderground() ? 2 : 1;
    control.levels = levels;
    const size_t cells = size_t(levels) * size_t(world.mapWidth) * size_t(world.mapHeight);
    if (route.size() != cells) route.assign(cells, 0);
    view.routeArray = route.data();
    view.routeCount = route.size();
    if (walking && session.adv.routeShown) {
        view.showRoute = 1;
        return;
    }
    if (!session.adv.routeShown) {
        std::fill(route.begin(), route.end(), uint16_t(0));
        view.showRoute = 0;
        // showRoute's changeButton without a route: its hideRoute(_, 1, 1) dims the move button.
        if (routeButton) app.wm->BroadcastMessage(ui::kMsgWidget, 5, adv::kAdvMoveId, 0x4008);
        return;
    }
    // The arrows stay as they were made until the next showRoute (the original draws them from the array it filled): the
    // hover's seedTo and a computer's turn rewrite g_searchArray meanwhile. This is the screen: it never touches the
    // hero's target (the arrows made here from a computer's path once dropped the route of several days).
    const std::vector<adv::AdvContext::RouteStep>& steps = session.adv.route;
    if (!session.adv.routeMade || steps.empty() || !world.currentPlayerLocalHuman) {
        view.showRoute = 1;
        return;
    }
    session.adv.routeMade = false;
    size_t next = steps.size();
    advHost.seedTo = [](Point) {};
    advHost.buildPath = [&steps] { return int(steps.size()); };
    advHost.pathSteps = [&steps] {
        std::vector<int> directions;
        for (const adv::AdvContext::RouteStep& s : steps) directions.push_back(s.direction);
        return directions;
    };
    advHost.terrainCost = [&steps, &next](const game::HeroState&, Point, int, int) {
        return next > 0 ? int(steps[--next].cost) : 0;
    };
    ui::advmap::ShowRoute(view, world, control, advHost, false, false, routeButton);
    advHost.buildPath = nullptr;
    advHost.pathSteps = nullptr;
    advHost.terrainCost = nullptr;
}

// m_advWindow->setElevationToggleImage(m_radarOrigin.m_z) GOG 0x403c40 from the context (setTownContext,
// setHeroContext with the hero seen); setHeroContext's redrawAdvScreen(0, 0) when the image changed. A computer's
// context reached it only once its moves were shown (heroes-invisible): the button kept the old level's image.
void Game::ElevationImage(int32_t level, bool redraw) {
    // Under a town (the Castle Gate to the other level) the original's redraw is covered at 800x600. On a larger screen
    // it shows around the town: the frame without the map, the lists and the resources, as in HD Mod. Ours leaves the
    // picture as it is; AdvRestored sets the image and draws everything.
    if (suspended && !ui::Layout().Original()) {
        waitingLevel = level;
        return;
    }
    if (!window || !window->SetElevationToggleImage(level) || !redraw) return;
    SyncView();
    RefreshWorld(world.localPlayer);
    RouteArrows();
    ui::advmap::RedrawAdvScreen(view, world, advHost, app.data.playerPalette, false, false);
}

// setHeroContext's screen with drawChanges for a local human (adv::HeroContextWorld::heroContextShown): the human
// turn's own contexts and doNewTurn's (the turn's context).
void Game::HeroContextShown(int32_t hero, bool routeShown) {
    if (!window || hero < 0 || size_t(hero) >= g.heroes.size()) return;
    const map::PlayerState& p = g.players[size_t(st.currentPlayer)];
    int found = 0;
    // The list up to the count as the original reads it (a hacked count reads the record's next fields).
    for (int k = 0; k < p.heroCount; ++k) {
        const std::optional<int32_t> id = map::PlayerHeroAt(p.heroes, st.currentPlayer, k);
        if (!id) break;
        if (*id == hero) found = k;
    }
    SyncView();
    RefreshWorld(world.localPlayer);
    window->UpdateHeroLocators(found, true, false);
    window->UpdateTownLocators(-1, true, false);
    window->UpdateSpellButton(hero);
    window->SetSleepImage(g.heroes[size_t(hero)].isSleeping ? 1 : 0);
    window->UpdateSleepButton(hero);
    window->UpdateResourceDisplay(true, false);
    window->DrawWindow(false, -65535, 65535);
    routeButton = routeShown;  // showRoute(0, 0, 1): the move button by the route (hideRoute's dimming before)
    if (!routeShown) app.wm->BroadcastMessage(ui::kMsgWidget, 5, adv::kAdvMoveId, 0x4008);
    RouteArrows();
    routeButton = false;
    ui::advmap::UpdBottomView(bv, *window, true, true, false);
    ui::advmap::UpdateRadar(view, world, false, true, false, false, false);
    ui::advmap::CompleteDraw(view, world, false);
    app.wm->UpdateFull(0, 0, ui::Layout().w, ui::Layout().h);
}

// setHeroContext's screen pieces outside heroContextShown's full set (adv::HeroContextWorld::contextScreen: a
// computer's hero in view, the waiting player, g_completeDrawMessageBypass), in the original's order (advmgr.cpp
// setHeroContext's tail).
void Game::ContextScreen(int32_t hero, const adv::HeroContextWorld::ContextScreen& s) {
    if (!window || hero < 0 || size_t(hero) >= g.heroes.size()) return;
    SyncView();
    RefreshWorld(world.localPlayer);
    if (s.locators) {
        window->UpdateHeroLocators(s.found, s.drawChanges, false);
        window->UpdateTownLocators(-1, s.drawChanges, false);
        window->UpdateSpellButton(hero);
        window->SetSleepImage(g.heroes[size_t(hero)].isSleeping ? 1 : 0);
        window->UpdateSleepButton(hero);
        window->UpdateResourceDisplay(true, false);
        window->DrawWindow(false, -65535, 65535);
    }
    if (s.route) {
        routeButton = s.routeShown;
        if (!s.routeShown) app.wm->BroadcastMessage(ui::kMsgWidget, 5, adv::kAdvMoveId, 0x4008);
        RouteArrows();
        routeButton = false;
    }
    if (s.bottomView) ui::advmap::UpdBottomView(bv, *window, true, true, false);
    if (s.draw) {
        ui::advmap::UpdateRadar(view, world, false, true, false, false, false);
        ui::advmap::CompleteDraw(view, world, false);
        app.wm->UpdateFull(0, 0, ui::Layout().w, ui::Layout().h);
    }
}

// advManager::heroLoses GOG 0x4ac930's first draw: completeDraw(0), updateScreen(0, 0) (the beaten hero still on the
// map).
void Game::HeroLosingShown() {
    if (window) MapDraw();
}

// heroLoses' screen after the hero is gone: updateRadar(1, 1, 0, 0, 0) and updateHeroLocators(-1, 1, 1).
void Game::HeroLostShown() {
    if (!window) return;
    SyncView();
    RefreshWorld(world.localPlayer);
    ui::advmap::UpdateRadar(view, world, true, true, false, false, false);
    window->UpdateHeroLocators(-1, true, true);
}

// town::deallocate GOG 0x5be2d0: the adventure window's updateTownLocators(0, 1, 1) GOG 0x403420 (a town lost).
void Game::TownLostShown() {
    if (!window) return;
    SyncView();
    RefreshWorld(world.localPlayer);
    window->UpdateTownLocators(0, true, true);
}

// hero::deallocate GOG 0x4d9ec0: the adventure window's updateHeroLocators(0, 1, 1) GOG 0x4032e0 (ADV-F44).
void Game::HeroDeallocatedShown() {
    if (!window) return;
    SyncView();
    RefreshWorld(world.localPlayer);
    window->UpdateHeroLocators(0, true, true);
}

// advManager::fizzleCenter GOG 0x4acbb0's screen: the centre's 224 x 224 saved, the map drawn, the fizzle into it
// (hidePointer / showPointer: the platform draws the pointer).
// A fizzle over a rectangle of the adventure screen (adv::HeroContextWorld::areaFizzle: teleportTo's view, the boats of
// summonBoat / skuttleBoat): saveFizzleSourceX, completeDraw(0) or redrawAdvScreen(0, 0), fizzleForwardX(.., -1),
// updateScreen(0, 0) (ADV-F44).
void Game::AreaFizzle(const adv::HeroContextWorld::FizzleArea& f) {
    if (!window || testTeleporting) return;
    SyncView();
    RefreshWorld(world.localPlayer);
    RouteArrows();
    const ui::WindowManager::CanvasScope canvas(app.wm.get(), true);
    app.wm->SaveFizzleSourceX(f.x, f.y, f.width, f.height);
    if (f.redraw)
        ui::advmap::RedrawAdvScreen(view, world, advHost, app.data.playerPalette, false, false);
    else
        ui::advmap::CompleteDraw(view, world, false);
    app.wm->FizzleForwardX(f.x, f.y, f.width, f.height, -1);
    if (f.updateScreen) AdvUpdateScreen();
}

void Game::FizzleDraw() {
    if (!window) return;
    SyncView();
    RefreshWorld(world.localPlayer);
    RouteArrows();
    const ui::WindowManager::CanvasScope canvas(app.wm.get(), true);
    constexpr int kSide = ui::ScreenLayout::kFizzleSide;
    const int x = ui::Layout().FizzleX(), y = ui::Layout().FizzleY();
    app.wm->SaveFizzleSourceX(x, y, kSide, kSide);
    ui::advmap::CompleteDraw(view, world, false);
    app.wm->FizzleForwardX(x, y, kSide, kSide, 0x41);
}

// setTownContext's screen for the waiting player or a local human (adv::HeroContextWorld::townContextShown):
// updateTownLocators(slot, 1, 0), updateHeroLocators(-1, 1, 0), updateSpellButton(0), updateSleepButton(0),
// hideRoute(0, 0, 1)'s dimmed move button, redrawAdvScreen(update, 0).
void Game::TownContextShown(int32_t slot, bool update) {
    if (!window) return;
    SyncView();
    RefreshWorld(world.localPlayer);
    window->UpdateTownLocators(slot, true, false);
    window->UpdateHeroLocators(-1, true, false);
    window->UpdateSpellButton(-1);
    window->UpdateSleepButton(-1);
    app.wm->BroadcastMessage(ui::kMsgWidget, 5, adv::kAdvMoveId, 0x4008);
    RouteArrows();
    ui::advmap::RedrawAdvScreen(view, world, advHost, app.data.playerPalette, update, false);
}

// View World's window covers only a part of its 800x600 canvas and shows the adventure screen's frame in the rest. The
// adventure screen of a larger size has no such frame in the canvas: the original's, and the resource bar's two ends.
void Game::CentredFrame() {
    if (ui::Layout().Original() || !centredView) return;
    const ui::ScreenLayout& l = ui::Layout();
    ui::Bitmap16& canvas = app.ui.Screen();
    constexpr int kBarX = 3, kBarY = 575, kBarH = 22, kResourcesW = 600, kDateX = 603, kDateW = 194;
    ui::Bitmap16 bar(l.w, kBarH);
    bar.Grab(*app.wm->Full(), 0, kBarY + l.dy);
    if (res::Pcx8Resource* frame = app.ui.GetBitmap816("AdvMap.pcx")) {
        res::Pcx8* p = &frame->pcx;
        ui::SetPlayerPaletteColors(p->pal16, app.data.playerPalette, world.localPlayer);
        ui::advmap::DrawAdvFrame(*p, ui::ScreenLayout(), canvas);
        app.ui.Dispose(frame);
    }
    bar.Draw(kBarX, 0, kResourcesW, kBarH, canvas, kBarX, kBarY, false);
    bar.Draw(kDateX + l.dx, 0, kDateW, kBarH, canvas, kDateX, kBarY, false);
}

void Game::Redraw() {
    if (centredView && !ui::Layout().Original()) {  // View World again after the puzzle map: its own part follows
        RefreshWorld(world.localPlayer);
        CentredFrame();
        return;
    }
    SyncView();
    RefreshWorld(world.localPlayer);
    RouteArrows();
    ui::advmap::RedrawAdvScreen(view, world, advHost, app.data.playerPalette, true, false);
}

// The view centred on a cell (setHeroContext / setTownContext move the origin there: the cell - (9, 8)).
void Game::CenterOn(int x, int y, int z) { 
    view.radarOrigin = Point::Make(x - ui::Layout().viewCX, y - ui::Layout().viewCY, z);
}

void Game::SelectHero(int32_t hero) {
    if (!human) return;
    if (human->SelectHero(hero) != 0) ReportFailure(human->failed());
    if (hero >= 0 && size_t(hero) < g.heroes.size()) {
        const game::HeroState& h = g.heroes[size_t(hero)];
        app.Log(std::string("hero ") + h3::game::HeroNameText(h) + " at " + std::to_string(h.x) + "," + std::to_string(h.y) + "," +
                std::to_string(h.z) + " movement " + std::to_string(h.movement));
    }
    lastTarget = 0xffffffffu;
    Redraw();
}

// The input's advManager fields live in three places here: the turn's context (session.adv: the origin, the route,
// the mobile hero, the seeding, the hover column), the view (processHover's command and hover cell, the animation)
// and the bottom view; the input keeps its own copy while a handler runs.
void Game::PullInput() {
    const adv::AdvContext& a = session.adv;
    input.radarOrigin = a.radarOrigin;
    input.showRoute = a.routeShown;
    input.curHeroMobile = a.curHeroMobile;
    input.seedingValid = a.seeding.calculated;
    input.lastTerrain = a.lastTerrain;
    input.advCommand = view.advCommand;
    input.lastMapHover = adv::MakePoint(view.lastMapHover.x, view.lastMapHover.y, view.lastMapHover.z);
    input.lastHoverX = a.lastHoverX == -1 ? -1 : view.lastHoverX;
    input.lastHoverY = view.lastHoverY;
    input.animCtr = view.animCtr;
    input.animCtrPaused = view.animCtrPaused;
    input.cursorFrameCount = a.cursorFrameCount;
    input.debugViewAll = view.debugViewAll;
    input.bottomViewType = bv.type;
    input.bottomViewOverride = bv.override_;
    input.bottomViewDeadline = bv.deadline;
    input.animationTimer = animationTimer();
    input.mapVisibilityBit = uint8_t(session.visibilityBit);
}

void Game::PushInput() {
    // Inside a walk (its battle's menu commands and drawing) the input's copy is the one from before it: a push would put
    // the hero the battle stood on its cell back to "mobile", and the cell kept a second hero for good.
    if (commandDepth > 0) return;
    adv::AdvContext& a = session.adv;
    a.radarOrigin = input.radarOrigin;
    a.routeShown = input.showRoute;
    a.curHeroMobile = input.curHeroMobile;
    a.seeding.calculated = input.seedingValid;
    a.lastHoverX = input.lastHoverX;
    a.cursorFrameCount = input.cursorFrameCount;
    view.advCommand = input.advCommand;
    view.lastMapHover = Point::Make(adv::PointX(input.lastMapHover), adv::PointY(input.lastMapHover),
                                    adv::PointZ(input.lastMapHover));
    view.lastHoverX = input.lastHoverX;
    view.lastHoverY = input.lastHoverY;
    view.animCtr = input.animCtr;
    view.cursorFrameCount = input.cursorFrameCount;
    bv.override_ = input.bottomViewOverride;
    bv.deadline = input.bottomViewDeadline;
    animationTimer() = input.animationTimer;
}

// The input's world for this message (the players, the options, the window's lists).
void Game::InputWorld() {
    adv::AdvInputWorld& w = inWorld;
    w.game = &g;
    w.currentPlayer = st.currentPlayer;
    w.localPlayer = world.localPlayer;
    w.gameOver = (human && human->GameOver()) || st.gameOver ? 1 : 0;  // g_gameOver (advManager::main's first test)
    for (int p = 0; p < 8; ++p) w.isLocal[size_t(p)] = app.world.playerIsLocal[size_t(p)];
    w.mapWidth = world.mapWidth;
    w.mapHeight = world.mapHeight;
    w.levels = g.map.header.HasUnderground() ? 2 : 1;
    w.tutorial = g.tutorial;
    // The session's messages are handled during the local player's own turn too (chat, a player who leaves).
    w.remoteOn = td.remoteOn ? 1 : 0;
    w.netMsgHandler = td.remoteOn && Net(app).dplay != nullptr;
    for (int p = 0; p < 8; ++p) w.teams[size_t(p)] = int8_t(g.map.header.U8(0x0d + size_t(p)));
    w.foregroundApp = app.foreground;
    const game::Config& config = app.data.early.startup.prefs.config;  // g_config
    // g_noSound: set by the command line's sound switch (or soundManager::close), not by a missing device - a game
    // without a playback host (the headless App) still makes every request, as the original without DirectSound.
    w.noSound = app.opt.noSound;
    w.musicVolume = config.musicVolume;  // g_config.m_musicVolume
    w.showRouteOption = config.showRoute != 0;
    w.moveReminder = config.moveReminder != 0;
    w.curWatchPlayer = session.curWatchPlayer;
    w.topHero = window ? window->topHero : 0;
    w.topTown = window ? window->topTown : 0;
    // processKeyPress's first test reads m_advWindow->m_chatEdit->m_hasFocus: the keys typed into the chat line are not
    // the map's hot keys.
    w.chatHasFocus = window && window->chatEdit && window->chatEdit->hasFocus;
    w.radar = {int16_t(630 + ui::Layout().dx), 26, 144, 144};
    w.terrainMusic = terrainMusic.data();
    w.general = generalLines.data();
    w.generalCount = generalLines.size();
}

const map::MapCell* Game::HoverCell() const {
    const Point p = view.lastMapHover;
    const map::MapBody& b = g.map.map.body;
    if (p.x < 0 || p.y < 0 || p.x >= world.mapWidth || p.y >= world.mapHeight) return nullptr;
    const size_t at = (size_t(p.z) * size_t(b.size) + size_t(p.y)) * size_t(b.size) + size_t(p.x);
    return at < b.cells.size() ? &b.cells[at] : nullptr;
}

// saveGame(0) GOG 0x418160 from the adventure screen (processKeyPress's S, the system options' Save): App::SaveGame
// with the screen's parts - advManager::disableButtons / enableButtons GOG 0x41a2e0 / 0x41a3a0 (the window's buttons
// made inactive around the save window, while the manager is active), redrawAdvScreen(1, 0) after it, and
// game::saveGame's demobilizeCurrHero(0, 1).
void Game::SaveGame() {
    if (app.ViewerRefuses("replay.trial.save")) return;
    static const int kButtons[] = {ui::advmap::kKingdomOverviewId, ui::advmap::kElevationToggleId, ui::advmap::kQuestLogId,
                                   ui::advmap::kSleepId, ui::advmap::kMoveId, ui::advmap::kCastSpellId,
                                   ui::advmap::kAdventureOptionsId, ui::advmap::kSystemOptionsId, ui::advmap::kNextHeroId,
                                   ui::advmap::kEndTurnId, ui::advmap::kHeroUpId, ui::advmap::kHeroDownId,
                                   ui::advmap::kTownUpId, ui::advmap::kTownDownId};
    app.advSave.buttons = [this](bool enable) {
        if (!window || !advManagerActive) return;
        for (int id : kButtons) {
            if (enable)
                window->WidgetSetStatus(id, ui::kStActive);
            else
                window->WidgetClearStatus(id, ui::kStActive);
        }
    };
    app.advSave.redraw = [this] {
        PushInput();
        Redraw();
    };
    app.advSave.demobilize = [this] {
        if (!human) return;
        PushInput();
        if (adv::DemobilizeCurrHero(human->ContextWorld(), false, true) == map::kNotReproduced)
            ReportFailure(human->failed());
        PullInput();
    };
    app.SaveGame(false);
    app.advSave = {};
}

// pollSound's 60 ms arm: the turn timer's checkForWarning (TurnDuration::CheckForWarning), its warnings into the chat
// line (g_chatMan.turnDurationMsg: the formats take the minutes or the seconds, formatted here first).
void Game::PollRemote() {
    if (!td.remoteOn) return;  // pollRemote's !g_remoteOn return (no session made for a single-player game)
    NetSession& net = Net(app);
    h3::game::RemoteGlobals rg;
    rg.remoteOn = net.st.remoteOn;
    rg.dplay = net.dplay ? 1u : 0u;
    rg.gameOver = (human && human->GameOver()) || st.gameOver ? 1 : 0;
    h3::game::PollRemoteWorld w;
    const int p = st.currentPlayer;
    w.hasCurrentPlayer = p >= 0 && p < map::kPlayerCount;
    w.currentLocalHuman = w.hasCurrentPlayer && g.players[size_t(p)].human && app.world.playerIsLocal[size_t(p)];
    w.time = [this] { return app.Time(); };
    w.sendPlayerActive = [&net] {
        const h3::net::NetMsg msg(h3::game::kRsPlayerActiveMsg, h3::game::kPlayerActiveMsgSize);
        net.Transmit(&msg, h3::net::kNetToAll, false, false);
    };
    w.dplayPoll = [&net] { net.dplay->PollRemote(); };
    h3::game::PollRemoteFull(rg, net.lastActiveUpdate, w);
}

void Game::TurnTimerPoll() {
    h3::adv::TurnDurationWorld w = app.TurnWorld();
    w.warn = [this](int line, double minutes, int seconds) {
        const std::string format = size_t(line) < app.data.general.size() ? app.data.general[size_t(line)] : "";
        char text[512];
        if (line == h3::adv::kTextTurnMinutesRemainingFormat)
            std::snprintf(text, sizeof text, format.c_str(), minutes);
        else if (line == h3::adv::kTextTurnSecondsRemainingFormat)
            std::snprintf(text, sizeof text, format.c_str(), seconds);
        else
            std::snprintf(text, sizeof text, "%s", format.c_str());
        std::string escaped;  // the formatted text goes on as the system line's format
        for (const char* c = text; *c; ++c) escaped += *c == '%' ? std::string("%%") : std::string(1, *c);
        chat.TurnDurationMsg(escaped.c_str(), {}, chatHost);
    };
    app.turnDuration.CheckForWarning(w);
}

ui::screens::QuickViewWorld Game::QuickViews() {
    ui::screens::QuickViewWorld qw = app.QuickViews();
    qw.wholeScreen = true;
    qw.curWatchPlayer = session.curWatchPlayer;
    qw.netLocalGamePos = world.localPlayer;
    qw.debugViewAll = view.debugViewAll != 0;
    const uint32_t o = session.adv.radarOrigin;
    auto sx = [](uint32_t v, int bits) { return int(int32_t(v << (32 - bits)) >> (32 - bits)); };
    qw.radarOriginX = sx(o, 10), qw.radarOriginY = sx(o >> 16, 10), qw.radarOriginZ = sx(o >> 26, 4);
    return qw;
}

bool Game::HdArtifactInfo(int x, int y, int z) {
    const int mx = view.radarOrigin.x + x, my = view.radarOrigin.y + y;
    if (mx < 0 || my < 0 || mx >= world.mapWidth || my >= world.mapHeight) return false;
    const size_t at = (size_t(z) * size_t(world.mapHeight) + size_t(my)) * size_t(world.mapWidth) + size_t(mx);
    const map::MapBody& body = g.map.map.body;
    if (at >= body.cells.size() || at * 2 >= body.tileVision.size()) return false;
    const map::MapCell& cell = body.cells[at];
    const size_t artifact = uint16_t(cell.objectSubtype);
    constexpr int kArtifactObject = h3::content::Raw(h3::content::ObjectType::Artifact);
    if (cell.objectType != kArtifactObject || !(body.tileVision[at * 2] & (1u << (world.localPlayer & 7))) ||
        artifact >= app.world.db->artifacts.size() || !hoverTexts.objectNames)
        return false;
    ui::screens::HdArtifactView w(app.world, int(artifact), hoverTexts.objectNames[kArtifactObject], x, y);
    app.wm->DoQuickView(&w);
    return true;
}

// advManager::quickInfo GOG 0x4137c0 (h3/ui/advmap/adv_hover.h QuickInfoText): the text sized by getQuickviewSize and
// shown as normalDialog(text, 4, x, y).
void Game::QuickInfo(int x, int y, int z) {
    // host: RunNormalDialog — normalDialog GOG 0x4f6570 (the text, 4, x, y: the App's box)
    SyncView();
    RefreshWorld(world.localPlayer);
    hover.netLocalGamePos = st.currentPlayer;  // g_netLocalGamePos: the acting player
    hover.curWatchPlayer = session.curWatchPlayer;
    const std::optional<std::string> text = ui::advmap::QuickInfoText(world, hover, view.radarOrigin, x, y, z);
    if (h3::mod::Current().hd.advMovementHints && HdArtifactInfo(x, y, z)) return;
    if (!text) {
        app.Log("quickInfo not reproduced");
        return;
    }
    int width = 0, height = 0, px = 0, py = 0;
    ui::QuickviewSize(app.ui, text->c_str(), *app.mediumFont, width, height);
    ui::advmap::QuickInfoPosition(x, y, width, height, px, py);
    ui::screens::NormalDialogArgs a;
    a.text = *text;
    a.type = ui::kMbPopup;
    a.x = px;
    a.y = py;
    if (ui::Layout().Original()) {
        app.RunNormalDialog(a);
        return;
    }
    // On a larger screen the place is the whole screen's, past what normalDialog's own test takes.
    a.x = a.y = -1;
    app.popupAt = std::make_pair(px, py);
    app.RunNormalDialog(a);
    app.popupAt.reset();
}

// sendChat GOG 0x5547c0 (h3/ui/advmap/adv_chat.h SendChat): the line into the chat list with the local player's name
// - game::getPlayerName, which gives a human still named "Player" its colour's name in the game too.
// transmitRemoteData of the CChatMsg / CPingMsg through the network session (GF-NET-02; nothing is sent outside a
// network game: the original's inlined g_remoteOn test).
void WindowHost::SendChat(const char* text, int toWho) {
    if (!game) return;
    Game& gm = *game;
    const GameData& d = app.data;
    game::VictoryContext vc;
    vc.general = &d.general;
    vc.playerColors = gm.td.playerColors;
    vc.emptyPlayerName = gm.td.emptyPlayerName;
    vc.mpProtocol = app.lobby.netProtocol;
    vc.localGamePos = app.lobby.localGamePos;
    adv::OwnershipContext own;
    own.localPlayer = app.lobby.netLocalGamePos;
    vc.own = &own;
    auto general = [&d](size_t id) { return d.general.size() > id ? d.general[id].c_str() : ""; };
    ui::advmap::ChatWorld w;
    w.chat = &gm.chat;
    w.host = &gm.chatHost;
    w.playerName = [&](int p) { return game::GetPlayerName(gm.g, p, vc); };
    w.playerHuman = [&](int p) { return p >= 0 && p < 8 && game::PlayerIsHuman(gm.g.players[size_t(p)]); };
    w.recordName = [&](int p) {
        const auto& n = gm.g.players[size_t(p >= 0 && p < 8 ? p : 0)].name;
        return std::string(n.data(), strnlen(n.data(), n.size()));
    };
    w.localPlayer = game::LocalPlayerGamePos(gm.g, vc);
    w.pingCommand = general(73);  // GENERAL_TEXT_CHAT_PING_COMMAND
    w.pingPlayer = general(74);   // GENERAL_TEXT_CHAT_PING_PLAYER_FORMAT
    w.pingAll = general(75);      // GENERAL_TEXT_CHAT_PING_ALL
    w.whisperWire = general(474);  // GENERAL_TEXT_CHAT_WHISPER_WIRE_TAG
    w.whisperLine = general(475);  // GENERAL_TEXT_CHAT_WHISPER_TO_LINE_TAG
    // host: transmitChat - CDPlayHeroes::transmitRemoteDataDPID GOG 0x553370 (transmitRemoteData's send, inlined in
    // sendChat; transmitPing the same for the ping).
    if (gm.td.remoteOn) {
        NetSession& net = Net(app);
        // host: Transmit — CDPlayHeroes::sendIt GOG 0x5533d0 (NetSession::Transmit -> DPlayHeroes::TransmitRemoteData
        // -> TransmitRemoteDataDpid -> SendIt; the exe inlines transmitRemoteData into sendChat)
        w.transmitChat = [&net](const std::string& t, int to) {
            std::vector<uint8_t> m = ui::advmap::ChatMsgBytes(t);  // the header stamped by the transmission
            net.Transmit(reinterpret_cast<const h3::net::NetMsg*>(m.data()), to, false, false);
        };
        w.transmitPing = [&net](uint32_t time, int to) {
            std::vector<uint8_t> m = ui::advmap::PingMsgBytes(time);
            net.Transmit(reinterpret_cast<const h3::net::NetMsg*>(m.data()), to, false, false);
        };
    }
    ui::advmap::SendChat(w, text, toWho);
}

// checkAdvCheatCode GOG 0x402450 (single player): the engine's port (play::HumanTurn::CheatCode, adv::CheckAdvCheatCode)
// in the human turn's worlds; the screen's parts here: updBottomView(1, 1, 1), redrawAdvScreen(1, 0) (gm.Redraw), the
// resource display, nwcphisherprice's remap or saturation of the resource cache, the experience limit's message,
// nwcoracle's puzzle window (the visit windows), the pills' checkEndGame (the turn's; a game ended leaves the turn).
// g_buildAllBuildings is App::buildAllBuildings (the town screen's setupExtraStuff reads it); a campaign's cheater
// mark is the campaign state's.
void WindowHost::CheckCheatCode(std::string& chatString) {
    Game& gm = *game;
    if (!gm.human) {
        app.Log("checkAdvCheatCode: no human turn");
        return;
    }
    h3::res::ResourceContext& rc = app.data.rc;
    uint8_t saturated = rc.fisherPrice ? 1 : 0;
    uint8_t campaignCheater = app.campaignState.isCheater;
    play::HumanTurn::CheatHooks hooks;
    hooks.windows = gm.visitWindows.get();
    hooks.buildAllBuildings = &gm.app.buildAllBuildings;
    hooks.saturated = &saturated;
    hooks.campaignCheater = &campaignCheater;
    hooks.updateBottomView = [&gm] {
        if (gm.window) ui::advmap::UpdBottomView(gm.bv, *gm.window, true, true, true);
    };
    hooks.redrawAdvScreen = [&gm] { gm.Redraw(); };
    hooks.updateResourceDisplay = [&gm] {
        if (gm.window) gm.window->UpdateResourceDisplay(true, true);
    };
    hooks.graphics = [this, &rc](bool on) {
        rc.fisherPrice = on;
        if (!(on ? h3::res::SaturateGraphics(rc) : h3::res::RemapGraphics(rc)))
            app.Log("nwcphisherprice: a picture from a disk file has no 888 palette (not reproduced)");
    };
    hooks.limitDialog = [this](const std::string& text) {
        ui::screens::NormalDialogArgs a;
        a.text = text;
        a.type = 1;
        a.res1 = 0x11;
        a.extra1 = 0;
        app.RunNormalDialog(a);
    };
    gm.PushInput();
    const std::string typed = chatString;
    const int r = gm.human->CheatCode(chatString, hooks);
    if (chatString != typed) app.NoteCheat(typed);  // a code that was used leaves the cheater's text in its place
    gm.PullInput();
    rc.fisherPrice = saturated != 0;
    if (app.lobby.inCampaign) app.campaignState.isCheater = campaignCheater;
    if (r == map::kNotReproduced) gm.ReportFailure(gm.human->failed());
    if (r == play::kStop) gm.leave = true;
}

// handleAppSpecificMenuCommands GOG 0x4f4350 (a menu command of the local human's turn): the engine's port
// (play::HumanTurn::MenuCommand, adv::HandleAppSpecificMenuCommands) in the human turn's worlds; the screen's parts
// here: m_debugViewAll (the view's), the menu's check marks, Exit's WM_CLOSE, the reveal's updateRadar(1, 1, 0, 0, 0),
// completeDraw(0) and updateScreen(0, 0), updBottomView(1, 1, 1), the resource display; a battle on the screen gives
// the combat manager's part (App::battleMenuWorld), else its flags are the idle manager's. A forced victory or defeat
// that ends the game leaves the turn.
long Game::MenuCommand(uint32_t id) {
    if (!human) return 0;
    adv::MenuCheatWorld w;
    w.viewAll = &view.debugViewAll;
    w.postClose = [this] { app.PostCloseMessage(); };
    w.checkMenuItem = [this](uint32_t item, uint32_t flags) { app.CheckMenuItem(item, flags); };
    w.updateRadar = [this] {  // advManager::updateRadar(1, 1, 0, 0, 0) GOG 0x413790
        SyncView();
        RefreshWorld(world.localPlayer);
        ui::advmap::UpdateRadar(view, world, true, true, false, false, false);
    };
    w.completeDraw = [this] {  // advManager::completeDraw(0) GOG 0x40f870
        SyncView();
        RefreshWorld(world.localPlayer);
        RouteArrows();
        ui::advmap::CompleteDraw(view, world, false);
    };
    w.updateScreen = [this] { AdvUpdateScreen(); };
    w.updateBottomView = [this] {
        if (window) ui::advmap::UpdBottomView(bv, *window, true, true, true);
    };
    if (window) w.updateResourceDisplay = [this] { window->UpdateResourceDisplay(true, true); };
    w.combatDebugFlags = app.idleCombatFlags.data();
    w.combatBackgroundDrawn = &app.idleBackgroundDrawn;
    if (app.battleMenuWorld) app.battleMenuWorld(w);
    uint8_t campaignCheater = app.campaignState.isCheater;
    w.campaignCheater = &campaignCheater;
    int32_t result = 0;
    PushInput();
    const int r = human->MenuCommand(int32_t(id), w, &result);
    PullInput();
    if (id != adv::kMenuExit) {
        app.NoteCheat("menu " + std::to_string(id));
        if (app.recorder) app.recorder->NotRecorded("menu " + std::to_string(id));  // it is no input: nothing plays it back
    }
    if (app.lobby.inCampaign) app.campaignState.isCheater = campaignCheater;
    if (r == map::kNotReproduced) ReportFailure(human->failed());
    if (r == play::kStop) leave = true;
    return result;
}

void WindowHost::HeroQuickView(int hero, int x, int y, bool shadow) {
    if (!game || !ui::screens::HeroQuickView(game->QuickViews(), hero, x, y, shadow)) app.Log("heroQuickView not reproduced");
}

void WindowHost::TownQuickView(int town, int x, int y, bool shadow) {
    if (!game || !ui::screens::TownQuickView(game->QuickViews(), town, x, y, shadow)) app.Log("townQuickView not reproduced");
}

// A step of the human's walk on the screen: the view redrawn around the moving hero, then the walk speed's pause
// (g_config's "Walk Speed": 0 slowest .. 3 fastest).
void Game::WalkStep() {
    // doAdvCommand's walk after each moveHero: m_advWindow->updateHeroLocator(-1, 1, 1) 0x403560 (the hero's bar). The
    // map's frames and the radar were drawn inside moveHero (AnimateMove, AdvStepWorld::radarUpdated).
    if (window) window->UpdateHeroLocator(-1, true, true);
}

// advManager::completeDraw(0) GOG 0x40f870 and updateScreen(0, 0) inside a command (the logic's draws during a walk or a
// visit: checkAdjacentMon, doEventWanderingMonster, demobilizeCurrHero, the walk's showRoute).
void Game::MapDraw() {
    SyncView();
    RefreshWorld(world.localPlayer);
    RouteArrows();
    // host: CompleteDraw - advManager::completeDraw GOG 0x40f3f0 (the view's x, y, z, 0, 1)
    ui::advmap::CompleteDraw(view, world, false);
    AdvUpdateScreen();
}

// advManager::updateScreen(0, 0) GOG 0x40f270 inside a command (the view holds the animation counter there): the map's
// rectangle, the animation tick when its timer is past (at least 180 ms on), process1WindowsMessage.
void Game::AdvUpdateScreen() {
    app.wm->UpdateFull(0, ui::ScreenLayout::kMapShownY, ui::Layout().MapShownW(), ui::Layout().MapShownH());
    const uint32_t now = app.Time();
    uint32_t& timer = animationTimer();
    if (int32_t(now - timer) >= 0 && !view.animCtrPaused) {
        ++view.animCtr;
        const int32_t elapsed = int32_t(now - timer);
        timer += uint32_t(elapsed > 180 ? elapsed : 180);
    }
    app.ProcessWindowsMessage();
}

// The end of a walk's moveHero loop: hideRoute(0, 1, 1) (the move button dimmed) or showRoute(0, 1, 1) (the rest of
// the route, the button by it) as the logic decided; the route is rebuilt from the search again.
void Game::WalkSound() {
    if (st.currentPlayer < 0 || st.currentPlayer >= map::kPlayerCount) return;
    const int32_t id = g.players[size_t(st.currentPlayer)].currentHero;
    if (id < 0 || size_t(id) >= g.heroes.size()) return;
    const game::HeroState& h = g.heroes[size_t(id)];
    // doAdvCommand's sample (play::WalkSampleSet): the ground set of the hero's cell (getCell of the packed point,
    // cell (0, 0, 0) for an off-map hero), 10 when hero::isFlying(0). A level past the cells reads unknown memory.
    const std::optional<int32_t> set = play::WalkSampleSet(g, h, app.data.heroTables);
    if (!set) {
        app.Log("walkSample: the hero's level past the cells is not reproduced");
        return;
    }
    WalkSampleStart(*set, false);  // g_walkSample = memorySample(...) (the previous one is not stopped)
}

// g_walkSample = soundManager::memorySample(cursorSamples[set]) (memLooping 0), the previous one stopped first when
// stopOld: the request (a host effect, with or without the playback host), then the playback.
void Game::WalkSampleStart(int32_t set, bool stopOld) {
    if (stopOld) StopWalkSound();
    if (set < 0 || set >= int32_t(walkSamples.size())) {
        // OOR-12: cursorSamples[m_groundSet] unchecked: a hacked terrain byte reads advManager's neighbouring fields
        // as a sample (and memorySample writes through it): not modelled, refused.
        app.Log("walkSample: the ground set " + std::to_string(set) + " outside cursorSamples is not reproduced");
        return;
    }
    constexpr size_t kNameSize = 16;
    char name[kNameSize];
    std::snprintf(name, sizeof name, "horse%02d.wav", set);
    {
        const h3::res::SampleResource defaults(name);
        app.SoundMemorySampleNamed(name, defaults.param0, defaults.param1, 0);
    }
    if (!app.av) return;
    h3::res::SampleResource*& s = walkSamples[size_t(set)];
    if (!s) s = app.av->GetSample(name);
    if (!s) return;
    s->param2 = 0;  // memLooping 0: until stopped
    walkHandle = app.av->MemorySample(s);
}

void Game::StopWalkSound() {
    if (walkHandle && app.av) app.av->StopSample(walkHandle);
    walkHandle = 0;
}

void Game::WalkEnded() {
    StopWalkSound();
    walking = false;
    routeButton = true;
    RouteArrows();
    routeButton = false;
}

// advManager::animateMove GOG 0x480380's frames (ui::advmap::WalkFrames) of a local human's walk and of a computer's
// shown step (AiTurnHooks::animateMove) alike.
void Game::AnimateMove(int direction, int dx, int dy) {
    SyncView();
    RefreshWorld(world.localPlayer);
    RouteArrows();
    ui::advmap::WalkHost host;
    host.time = [this] { return app.Time(); };
    host.delayTil = [this](uint32_t time) { app.ui.DelayTil(time); };
    if (h3::mod::Current().hd.smoothWalk) host.smoothPeriod = app.platform.RefreshPeriod();
    // drawCursor's frame 0 while the hero moves: the step sample moveHero left for it (g_newWalkSample).
    host.drawn = [this] {
        if (view.cursorFrameCount == 0 && session.adv.newWalkSample >= 0) {
            WalkSampleStart(session.adv.newWalkSample, true);
            session.adv.newWalkSample = -1;
        }
    };
    // g_config.m_walkSpeed[g_currentPlayer->isLocalHuman()]: a computer's shown step at the computers' speed.
    constexpr int kInstant = 4;
    const int speed = app.ui.skipBattleFrames || app.ui.mapOff.put ? kInstant : app.data.early.startup.prefs.config.walkSpeed[app.world.LocalHuman(st.currentPlayer) ? 1 : 0];
    ui::advmap::WalkFrames(view, world, host, speed, direction, dx, dy);
    session.adv.cursorFrameCount = view.cursorFrameCount;
}

ui::advmap::ComputerScreen Game::ComputerScreenWorld() {
    ui::advmap::ComputerScreen c;
    c.window = window.get();
    c.bottomView = &bv;
    c.completeDrawEnabled = &session.adv.completeDrawEnabled;
    c.blackoutComputer = BlackoutComputer();
    c.blackoutPlayer = td.blackoutPlayer ? 1 : 0;
    c.numHumanPlayers = td.numHumanPlayers;
    c.remoteOn = td.remoteOn ? 1 : 0;
    // advManager::completeDraw(force) GOG 0x40f870 over the view, with the screen's g_completeDrawAllCells and the
    // current player's local flag as the caller left them.
    c.completeDraw = [this](bool force) {
        const uint8_t local = app.world.playerIsLocal[size_t(st.currentPlayer)];  // showComputerScreen's override
        SyncView();
        RefreshWorld(world.localPlayer);
        app.world.playerIsLocal[size_t(st.currentPlayer)] = local;
        world.completeDrawAllCells = aw.completeDrawAllCells;
        world.currentPlayerLocalHuman = app.world.LocalHuman(st.currentPlayer);
        RouteArrows();
        ui::advmap::CompleteDraw(view, world, force);
        world.completeDrawAllCells = 0;
    };
    c.updateRadar = [this] {  // advManager::updateRadar(1, 1, 0, 0, 0) GOG 0x413790
        SyncView();
        RefreshWorld(world.localPlayer);
        ui::advmap::UpdateRadar(view, world, true, true, false, false, false);
    };
    c.advUpdateScreen = [this](int, int) { AdvUpdateScreen(); };  // advManager::updateScreen GOG 0x40f270
    c.showHeroesLogo = [this] { ui::advmap::ShowHeroesLogo(view, world); };
    // The sounds: stopMP3 GOG 0x59b010, loadPlaySample GOG 0x59a470 of NewWeek.wav, waitEndSample GOG 0x59a4c0 (a
    // handle of App::LoadPlaySample's, plus one: 0 is none).
    c.stopMp3 = [this] { app.SoundStopMp3(); };
    c.playSounds = &app.playSounds;  // g_soundManager->m_playSounds (waitForPlayer sets it 1)
    c.loadPlaySample = [this](const char* name) { return uint64_t(int64_t(app.LoadPlaySample(name)) + 1); };
    c.waitEndSample = [this](uint64_t sample, int) {
        if (sample) app.WaitEndSample(int32_t(sample - 1));
    };
    return c;
}

// advManager::checkDimNextHeroBut GOG 0x419450 (L2B-B02): the next-hero button (11) enabled while the current player
// is the local human with a mobile hero (adv::NextHeroButtonEnabled), else dimmed (widgetClearStatus /
// widgetSetStatus(11, WIDGET_UPDATE | WIDGET_DIMMED)).
void Game::CheckDimNextHero(adv::HeroContextWorld& hc) {
    if (!window) return;
    const std::optional<bool> enabled = adv::NextHeroButtonEnabled(hc, st.currentPlayer);
    if (!enabled) app.Log("checkDimNextHeroBut: nextHero not reproduced");
    if (enabled.value_or(false))
        window->WidgetClearStatus(ui::advmap::kNextHeroId, ui::kStUpdate | ui::kStDimmed);
    else
        window->WidgetSetStatus(ui::advmap::kNextHeroId, ui::kStUpdate | ui::kStDimmed);
}

// game::waitForPlayer GOG 0x4ca840: the hot seat's blackout and the next player's message box.
void Game::WaitForPlayer(const std::string& text, int32_t player) {
    if (!window) {
        Message(text, 1, 10, player);
        return;
    }
    // nextPlayer set g_curWatchPlayer (the window's, the buttons' and the resource bar's colours) and, in the hot seat,
    // the local player (getLocalPlayerGamePos: the current one, or the last human on a computer's turn) before it.
    const int32_t watch = session.curWatchPlayer;
    RefreshWorld(td.mpProtocol == kHotSeatProtocol ? ScreenPlayer() : world.localPlayer);
    app.world.watchPlayer = watch;
    ui::advmap::ComputerScreen c = ComputerScreenWorld();
    ui::advmap::WaitForPlayer(c, text.c_str(), player);
}

// checkCastSpell: the spellbook in the adventure context (TSpellbookWindow, ported) picks the spell; the turn casts it
// (HumanTurn::CastSpell). Dimension Door's and the town gate's windows are not ported: Dimension Door is left at once,
// Town Portal takes the first town.
void Game::CastSpell(const std::function<void(int32_t spell, int32_t level)>& viewWorld) {
    if (!human) return;
    const int32_t hero = g.players[size_t(st.currentPlayer)].currentHero;
    if (hero == -1) return;  // checkCastSpell returns only for -1
    if (hero < 0 || size_t(hero) >= g.heroes.size()) {
        // OOR-12: a hacked save's m_currHeroId: getCurrHero's &m_heroes[id] read unchecked, past the heroes.
        ReportFailure("checkCastSpell: the current hero past the heroes is not reproduced");
        return;
    }
    // checkCastSpell's start, before the spellbook: mobilizeCurrHero(0, 0, 1), completeDraw(0), updateScreen(0, 0),
    // setPointer(0, ADVENTURE_SET) (HumanTurn::CastSpell's mobilize after the book is then a no-op; q7-p2: a hero
    // demobilized by a save stayed on its cell under the book).
    PushInput();
    if (adv::MobilizeCurrHero(human->ContextWorld(), 0, false, true) == map::kNotReproduced)
        ReportFailure(human->failed());
    PullInput();
    MapDraw();
    app.SetPointer(0, 1);
    // TSpellbookWindow(hero, 0, eContextAdventure, hero->getSpecialTerrain()): the magic ground's lower costs and
    // its expert texts in the book.
    const std::optional<int32_t> terrain = human->SpellbookTerrain();
    if (!terrain) {
        ReportFailure("checkCastSpell: the hero's magic ground (getSpecialTerrain) is not reproduced");
        return;
    }
    int32_t spell = ui::kReturnCancel;
    {
        ui::screens::SpellbookWindow book(app.world, hero, nullptr, ui::screens::kContextAdventure, *terrain);
        book.DoModal(false);
        spell = app.wm->dialogReturn;
    }
    // A cancelled book returns at once (checkCastSpell GOG 0x41c2f0): no cast, no redraw. The screen keeps the map of
    // the completeDraw before the book and the radar as it was drawn last (ADV-F38: a redraw here drew the radar's
    // frame at the context's origin, the image's stayed where the last radar update left it).
    if (spell == ui::kReturnCancel) return;
    play::HumanTurn::SpellWindows c;
    c.spell = spell;
    c.viewWorld = viewWorld;
    c.pickCell = [this](int32_t s, play::HumanTurn::SpellWindows& out) { PickCell(s, out); };
    c.pickTown = [this](const std::vector<int32_t>& towns) { return PickTown(towns); };
    c.confirmTownPortal = [this](const std::string& text) {
        ui::screens::NormalDialogArgs a;
        a.text = text;
        a.type = 2;  // a question: OK (0x7805) or cancel
        app.RunNormalDialog(a);
        return app.wm->dialogReturn == ui::kReturnAccept;
    };
    PushInput();
    const int r = human->CastSpell(c);
    PullInput();
    if (r == map::kNotReproduced) ReportFailure(human->failed());
    if (r == play::kStop) leave = true;
    Redraw();
}

// advManager::dimensionDoor / skuttleBoat's windows (TDimensionDoorWindow, TSkuttleBoatWindow: h3/ui/screens/
// map_pick.h) over the adventure screen, the cast's context in place: the last hovered cell and whether the window
// ended on a pick (m_dialogReturn 1). The map's animation while it is up: completeDraw(0) and updateScreen(0, 0)'s map
// rectangle and animation tick.
void Game::PickCell(int32_t spell, play::HumanTurn::SpellWindows& out) {
    ui::screens::MapPickWorld p;
    p.mapX = hoverControl.mapRect.x;
    p.mapY = hoverControl.mapRect.y;
    p.mapWidth = hoverControl.mapRect.w;
    p.mapHeight = hoverControl.mapRect.h;
    int32_t hoverX = view.lastHoverX, hoverY = view.lastHoverY;
    p.lastHoverX = &hoverX;
    p.lastHoverY = &hoverY;
    p.radarOrigin = session.adv.radarOrigin;
    p.cellsWide = g.map.scenario.mapWidth;
    p.cellsHigh = g.map.scenario.mapHeight;
    p.body = &g.map.map.body;
    p.animationTimer = &input.animationTimer;
    p.completeDraw = [this] {
        SyncView();
        RefreshWorld(world.localPlayer);
        ui::advmap::CompleteDraw(view, world, false);
        app.wm->UpdateFull(0, ui::ScreenLayout::kMapShownY, ui::Layout().MapShownW(), ui::Layout().MapShownH());
        const uint32_t now = app.Time();
        if (int32_t(now - input.animationTimer) >= 0 && !input.animCtrPaused) {
            ++view.animCtr;
            input.animCtr = view.animCtr;
            const int32_t elapsed = int32_t(now - input.animationTimer);
            input.animationTimer += uint32_t(elapsed > 180 ? elapsed : 180);
        }
    };
    app.world.refused = false;
    {
        ui::screens::MapPickWindow w(app.world, p,
                                     spell == adv::kSpellDimensionDoor ? ui::screens::MapPickWindow::kDimensionDoor
                                                                      : ui::screens::MapPickWindow::kSkuttleBoat);
        w.DoModal(false);
    }
    if (app.world.refused) app.Log("the spell's cell window met what is not reproduced");
    out.hovered = true;
    out.hoverX = hoverX;
    out.hoverY = hoverY;
    out.click = app.wm->dialogReturn == 1;
    view.lastHoverX = hoverX;
    view.lastHoverY = hoverY;
    app.SetPointer(0, 1);
}

// advManager::townGate's TTownGateWindow(1) over the team's towns without a visitor: the chosen town's index.
int32_t Game::PickTown(const std::vector<int32_t>& towns) {
    app.world.currentPlayer = st.currentPlayer;
    int chosen = -1;
    if (h3::mod::Current().hd.townPortalDlg) {  // HD_SOD 0x01037a30 on the window's call 0x41d6db
        app.SetPointer(0, 0);
        ui::screens::HdTownPortalWindow w(app.world, false, ui::screens::HdTownPortalTowns(app.world));
        w.showOnRadar = [this](int town) {
            Point at = view.radarOrigin;
            if (town >= 0) {
                const game::TownState& t = g.towns[size_t(town)];
                at = Point::Make(t.x - ui::Layout().viewCX, t.y - ui::Layout().viewCY, t.z);
            }
            ui::advmap::UpdateRadar(view, world, at, true, true, false, false, false);
        };
        chosen = w.Run();
        h3::mod::NoteChange("townPortalDlg");
    } else {
        ui::screens::TownGateWindow w(app.world, true);
        for (const int32_t t : towns) w.AddTown(t);
        chosen = w.Run();
    }
    for (size_t i = 0; i < towns.size(); ++i)
        if (towns[i] == chosen) return int32_t(i);
    return -1;
}

// townManager::doTownGate GOG 0x5d8480: TTownGateWindow(0) with setWinText(24) over the local player's other Inferno
// towns with the Castle Gate and no visitor, then the visitor's move (HumanTurn::TownCastleGate). The town viewed
// afterwards. The new town's special building effects are the town screen's, after its changeTown(1) (L1-06).
// ui only: startMouseThread GOG 0x577790 / stopMouseThread GOG 0x577810 of the inlined changeTown(1) are the town
// screen's TownManager::ChangeTown, after this returns.
// ui only: setCommandAndText GOG 0x5c77a0 of the inlined changeTown(1) is the same TownManager::ChangeTown's.
// ui only: setupTown GOG 0x5c6870 of the inlined changeTown(1) and redrawTownScreen GOG 0x5d5410 (cancelled) are the
// ui only: town screen's (TownManager's Castle Gate arm), after this returns.
int Game::CastleGate(int town) {
    if (!human) return town;
    const std::vector<int32_t> towns = human->TownGateTowns(town);
    int chosen = -1;
    if (h3::mod::Current().hd.townPortalDlg) {  // the call 0x5d88a0
        app.SetPointer(0, 0);
        ui::screens::HdTownPortalWindow hd(app.world, true, ui::screens::HdCastleGateTowns(app.world));
        chosen = hd.Run();
        h3::mod::NoteChange("townPortalDlg");
        // (Its list has the allies' towns too; without a choice the original's end.)
        const int32_t to = chosen < 0 ? human->TownCastleGate(town, -1, false) : human->TownCastleGateTo(town, chosen, false);
        if (to == map::kNotReproduced) {
            ReportFailure(human->failed());
            return town;
        }
        return to;
    } else {
        ui::screens::TownGateWindow w(app.world, false);
        ui::screens::SetWinText(app.world, w, 24);
        for (const int32_t t : towns) w.AddTown(t);
        chosen = w.Run();
    }
    int32_t index = -1;
    for (size_t i = 0; i < towns.size(); ++i)
        if (towns[i] == chosen) index = int32_t(i);
    const int32_t to = human->TownCastleGate(town, index, false);
    if (to == map::kNotReproduced) {
        ReportFailure(human->failed());
        return town;
    }
    return to;
}

// advManager's input for a local human's turn: the ported advManager::main and its handlers (h3/adv/adv_manager.h)
// over this host. The commands go to play::HumanTurn (doAdvCommand's arms, the contexts, the visits, digging, the
// spells), the screen's parts to the ported adventure window and map view; the windows not ported yet are stubs
// (re/notes/app.md lists them).
class InputHost : public adv::AdvInputHost {
public:
    explicit InputHost(Game& g) : gm(g) {}
    Game& gm;
    adv::HeroContextWorld& Hc() { return gm.human->ContextWorld(); }
    // A command into the turn: the input's fields into the context first, the context's back after.
    template <class F>
    void Command(F f) {
        gm.PushInput();
        ++gm.commandDepth;
        f();
        --gm.commandDepth;
        // HD's meeting closed with "select the right hero": the current one from here on.
        const int32_t select = std::exchange(gm.selectAfter, -1);
        if (select != -1) Report(gm.human->SelectHero(select));
        gm.PullInput();
        if (select != -1) gm.Redraw();
        // g_gameOver as advManager::main reads it after the command (its end: the executive's loop terminated): a
        // walk's battle or visit whose checkEndGame ends the game.
        gm.inWorld.gameOver = gm.human && gm.human->GameOver() ? 1 : 0;
    }
    void Report(int r) {
        if (r == map::kNotReproduced) gm.ReportFailure(gm.human->failed());
        if (r == play::kStop) gm.leave = true;
    }

    // game::isMultiplayer GOG 0x4cec90: g_remoteOn or the hot seat (g_mpNetProtocol 3): the
    // N and L keys do nothing in a hot seat.
    bool IsMultiplayer() override { return gm.Multiplayer(); }
    // playerData::hasMobileHero GOG 0x4bab90: nextHero finds a hero.
    bool HasMobileHero(int32_t player) override { return NextHero(player) != -1; }
    int32_t NextHero(int32_t player) override {
        int32_t v = -1;
        Command([&] { v = adv::NextHero(Hc(), player).value_or(-1); });
        return v;
    }
    int32_t NextTown(int32_t player) override { return adv::NextTown(gm.g, player, gm.st.currentPlayer); }
    bool IsMobile(int32_t hero) override {
        if (hero < 0 || size_t(hero) >= gm.g.heroes.size()) return false;
        bool v = false;
        Command([&] { v = adv::HeroIsMobile(gm.g.heroes[size_t(hero)], Hc()).value_or(false); });
        return v;
    }
    int ValidMove(int32_t hero, int32_t dir) override {
        if (hero < 0 || size_t(hero) >= gm.g.heroes.size()) return 0;
        return adv::ValidMove(gm.human->StepWorld(), gm.g.heroes[size_t(hero)], dir, true).value_or(false) ? 1 : 0;
    }
    bool PathVisited(uint32_t p) override {
        const adv::SearchArray& sa = gm.session.search;
        const size_t w = size_t(gm.world.mapWidth), h = size_t(gm.world.mapHeight);
        const int x = adv::PointX(p), y = adv::PointY(p), z = adv::PointZ(p);
        const size_t at = ((2 * size_t(z)) * h + size_t(y)) * w + size_t(x);
        return x >= 0 && y >= 0 && z >= 0 && at < sa.cells.size() && (sa.cells[at].flags & adv::kCellReached);
    }
    bool HasSearchArray() override { return !gm.session.search.cells.empty(); }
    // advManager::main's expired turn: normalDialogTimeOut(text, 1, 15000, ...), g_turnDuration.clear.
    void TurnExpiredDialog(const char* text) override {
        gm.app.RunNormalDialog(ui::screens::NormalDialogTimeOut(text ? text : "", 1, 15000));
    }
    void ClearTurnDuration() override { gm.app.turnDuration.Clear(); }
    void NextPlayer() override {
        if (!gm.app.ViewerRefuses("replay.trial.endTurn")) gm.leave = true;
    }  // play::RunGame runs game::nextPlayer after the turn
    // CNetMsgHandler::checkHandleNet GOG 0x557860 from advManager::main: the session's queue (a game received ends the
    // screen: Game::NetPoll).
    void CheckHandleNet() override {
        if (gm.td.remoteOn && gm.NetPoll()) gm.leave = true;
    }
    void DoAI(int32_t) override { gm.leave = true; }
    void CheckScreenScroll() override {
        gm.PushInput();
        gm.SyncView();
        ui::advmap::CheckScreenScroll(gm.view, gm.world, gm.advHost);
        const Point o = gm.view.radarOrigin;
        const uint32_t origin = adv::MakePoint(o.x, o.y, o.z);
        if (origin != gm.session.adv.radarOrigin && gm.app.recorder) gm.app.recorder->ViewMoved();
        gm.session.adv.radarOrigin = origin;
        gm.PullInput();
    }
    void SwitchAmbientMusic(int32_t music) override { gm.app.SoundSwitchAmbientMusic(music); }
    void SetEnvironmentOrigin(uint32_t p, int32_t reset) override {
        gm.EnvironmentOrigin(adv::PointX(p), adv::PointY(p), adv::PointZ(p), reset);
    }
    uint32_t Time() override { return gm.app.Time(); }
    void CompleteDraw(int x, int y, int z, bool force, bool) override {
        gm.PushInput();
        gm.SyncView();
        gm.RefreshWorld(gm.world.localPlayer);
        gm.RouteArrows();
        ui::advmap::CompleteDraw(gm.view, gm.world, x, y, z, force, true);
    }
    void WmUpdateScreen(int x, int y, int w, int h) override { gm.app.wm->UpdateFull(x, y, w, h); }
    void ProcessMessage() override { gm.app.ProcessWindowsMessage(); }
    void Broadcast(int m, int c, int id, int f) override { gm.app.wm->BroadcastMessage(m, c, id, f); }
    void WidgetSetStatus(int id, int st) override { gm.window->WidgetSetStatus(id, st); }
    void WidgetClearStatus(int id, int st) override { gm.window->WidgetClearStatus(id, st); }
    void UpdateRadar(uint32_t origin, int a, int b, int c, int d, int e) override {
        gm.SyncView();
        ui::advmap::UpdateRadar(gm.view, gm.world,
                                Point::Make(adv::PointX(origin), adv::PointY(origin), adv::PointZ(origin)), a != 0,
                                b != 0, c != 0, d != 0, e != 0);
    }
    void RedrawAdvScreen(int, int) override {
        gm.PushInput();
        gm.Redraw();
    }
    // heroWindowManager::fadeScreen GOG 0x602c50 (the kingdom overview's return: fadeScreen(0, 4, 0)). It was empty:
    // the overview's destructor fades out with expectFadeIn (the pointer hidden, the window manager waiting), and
    // without this fade in the pointer stayed hidden on the adventure screen.
    // ui only: mouseManager::hidePointer GOG 0x50d540 / showPointer GOG 0x50d5b0 are WindowManager::FadeScreen's.
    void FadeScreen(int inOut, int speed, int expectFadeIn) override {
        gm.app.wm->FadeScreen(inOut, speed, expectFadeIn != 0);
    }
    void UpdBottomView(int a, int b, int c) override {
        gm.PushInput();
        ui::advmap::UpdBottomView(gm.bv, *gm.window, a != 0, b != 0, c != 0);
    }
    void UpdateHeroLocator(int a, int b, int c) override { gm.window->UpdateHeroLocator(a, b != 0, c != 0); }
    void UpdateHeroLocators(int a, int b, int c) override { gm.window->UpdateHeroLocators(a, b != 0, c != 0); }
    void SetSleepImage(int i) override { gm.window->SetSleepImage(i); }
    void SetElevationToggleImage(int l) override { gm.window->SetElevationToggleImage(l); }
    void DoHeroKnob(bool up) override { gm.window->DoHeroKnob(up); }
    void DoTownKnob(bool up) override { gm.window->DoTownKnob(up); }
    bool ProcessRightSelect(const ui::Message& msg) override { return gm.window->ProcessRightSelect(msg.codeY); }
    int ProcessHover(int x, int y) override {
        gm.PushInput();
        gm.Hover(x, y);
        gm.PullInput();
        return 1;
    }
    void MouseCoords(int& x, int& y) override { gm.app.MouseCoords(x, y); }
    void HidePointer() override { gm.app.HidePointer(); }
    void ShowPointer(int) override { gm.app.ShowPointer(true); }
    void SetPointer(int f, int set) override { gm.app.SetPointer(f, set); }
    void MouseMain(const ui::Message&) override {}  // the platform's pointer follows the mouse
    ui::Message GetEvent() override { return gm.app.input->GetEvent(); }
    int32_t NormalDialog(const char* text, int type) override { return gm.Message(text ? text : "", type); }
    void VideoPause() override {}
    void VideoResume() override {}
    void SetHeroContext(int32_t hero, int32_t, bool, bool) override {
        if (hero == -1) return;
        // setHeroContext's screen part with drawChanges is the context's (Game::HeroContextShown): the original redraws
        // no whole screen there - a redraw here built the new turn's bottom view again (parity P2 finding F13).
        Command([&] { Report(gm.human->SelectHero(hero)); });
    }
    void SetTownContext(int32_t town, bool, bool) override {
        if (town == -1) return;
        // setTownContext's screen part is the context's (Game::TownContextShown).
        Command([&] { Report(gm.human->SelectTown(town)); });
    }
    // doAdvCommand's arms through the turn's commands (each runs doEvent itself: no event cell comes back).
    int32_t DoAdvCommand(uint32_t& triggerPoint) override {
        triggerPoint = adv::MakePoint(-1, 0, 0);
        const int32_t command = gm.input.advCommand;
        Command([&] {
            bool moved = false;
            switch (command) {
            // The walk arms end, after the event (a battle, a visit), with soundManager::switchAmbientMusic GOG 0x59a1e0
            // of g_terrainMusicIds[m_lastTerrain] (the terrain's music back after a battle's): the playback host's,
            // after the command with the walk's forceNewHover (walkEndPending).
            case adv::kAdvCommandMoveHero:
                gm.walking = true;
                Report(gm.human->MoveHero(gm.input.lastMapHover, moved));
                gm.walking = false;  // the route's end was drawn before the event (HumanTurn::routeEnded)
                break;
            case adv::kAdvCommandWalkRoute:
                gm.walking = true;
                Report(gm.human->WalkRoute(moved));
                gm.walking = false;
                break;
            case adv::kAdvCommandViewHero: {
                // heroView 0x4e1800: the adventure map's part (the current hero demobilized, then reseed and the
                // hero's maximum movement) around the window.
                const std::optional<int32_t> hero = gm.human->HeroScreenOpen();
                if (!hero) {
                    Report(map::kNotReproduced);
                    break;
                }
                if (*hero != -1) {
                    // The arm's setPointer(0, ADVENTURE_SET) and trimLoopingSounds(0) before heroView (parity P2
                    // finding F6: the pointer the screen's close restores).
                    gm.app.SetPointer(0, 1);
                    gm.TrimSounds(0);
                    if (gm.HeroScreen(*hero)) gm.human->HeroScreenDismissed();
                    // g_remoteOn && g_dPlay: CDPlayHeroes::getNetMsgHandler()->setInPopup(0) after heroView - the
                    // messages parked while the screen was open are handled again; no session handler: nothing
                    // (L2B-B05).
                    h3::net::ViewHeroLeavePopup(gm.td.remoteOn ? 1 : 0, Net(gm.app).SessionHandlerSlot());
                }
                Report(gm.human->HeroScreenClose());
                break;
            }
            case adv::kAdvCommandViewTown:
                gm.app.SetPointer(0, 1);  // the arm's setPointer(0, ADVENTURE_SET) (after a demobilize that sets none)
                Report(gm.human->ViewTown(gm.visitWindows.get()));
                break;
            case 4:    // ADV_COMMAND_SELECT_HERO: the hero of the cell under the pointer
            case 5: {  // ADV_COMMAND_SELECT_TOWN
                if (gm.HoverCell()) {
                    const Point p = gm.view.lastMapHover;
                    Report(gm.human->SelectCommand(command, adv::MakePoint(p.x, p.y, p.z)));
                }
                break;
            }
            case 8: {  // ADV_COMMAND_SHIPYARD: doEventShipyard on the cell under the pointer
                if (gm.HoverCell()) {
                    const Point p = gm.view.lastMapHover;
                    Report(gm.human->ShipyardCommand(adv::MakePoint(p.x, p.y, p.z)));
                }
                gm.AdjustTerrainMusic();  // the arm's switchAmbientMusic (the host's)
                break;
            }
            // ADV_COMMAND_VIEW_OBSCURED_TOWN (6) is never set: no writer of m_advCommand stores 6 (the hover handlers set
            // 1 to 5 and 8, processDeSelect 7) - it falls to the default.
            case -1:  // ADV_COMMAND_NONE: no arm
                break;
            default:
                gm.app.Stub("doAdvCommand " + std::to_string(command));
                break;
            }
            gm.session.adv.lastHoverX = -1;
        });
        // The walk arms' forceNewHover (after the event, before switchAmbientMusic in the original): the pointer and
        // the rollover line of the cell under the pointer now (parity P2 finding F6: the pointer kept the route's).
        // Only when the walk got past its path check (HumanTurn::walkEnd): a path with no step breaks out of the arm
        // before it (ADV-F44). Then showPointer(1) and the terrain's music.
        if (gm.walkEndPending) {
            gm.RefreshWorld(gm.world.localPlayer);  // the hover reads the map as the walk and its event left it
            adv::ForceNewHover(gm.input, gm.inWorld, *this);
            gm.app.ShowPointer(true);
            gm.AdjustTerrainMusic();
        } else if (gm.walkPointerHidden) {
            gm.app.ShowPointer(true);  // a walk the port refused after its hidePointer: the pointer back
        }
        gm.walkEndPending = gm.walkPointerHidden = false;
        gm.input.advCommand = -1;
        gm.input.lastHoverX = gm.input.lastHoverY = -1;
        // The original's doAdvCommand redraws nothing at its end:
        //  - ADV_COMMAND_NONE: a click on a cell with no command (a route's cell when the route option is off) left the
        //    rollover line; the window's redraw here drew the chat edit over it (parity P2 finding F11);
        //  - the walk arms: the screen keeps animateMove's last frame (stopCursor(1) only resets the cursor's frame
        //    count, hideRoute(0, 1, 1) draws nothing); a redraw here showed the hero's standing frame and its flag at
        //    another frame (F12). What a walk's event shows draws itself.
        //  - ADV_COMMAND_VIEW_TOWN: town::view GOG 0x5be210's callManager already redrew the screen and ran
        //    forceNewHover (Game::AdvRestored); a redraw here wiped the rollover line that hover had drawn;
        //  - ADV_COMMAND_SELECT_HERO / SELECT_TOWN (4, 5): setHeroContext / setTownContext with drawChanges draw
        //    themselves (Game::HeroContextShown / TownContextShown); a redraw here rebuilt the new turn's bottom view
        //    once more in its 3 seconds and played its newday.wav again (as parity P2 finding F13).
        // The other arms' screens still need it.
        const bool walk = command == adv::kAdvCommandMoveHero || command == adv::kAdvCommandWalkRoute;
        //  - ADV_COMMAND_VIEW_HERO: its redrawAdvScreen(1, 0) is Game::HeroScreen's, after heroView only (no local
        //    player's current hero: the arm breaks before it) (ADV-F44).
        const bool drawsItself = command == adv::kAdvCommandViewTown || command == adv::kAdvCommandViewHero ||
                                 command == 4 || command == 5;
        if (command != -1 && !walk && !drawsItself) gm.Redraw();
        return -1;
    }
    void DoEvent(int32_t cell, uint32_t point) override {
        std::vector<map::MapCell>& cells = gm.g.map.map.body.cells;
        if (cell < 0 || size_t(cell) >= cells.size()) return;
        Command([&] { Report(gm.human->Visit(&cells[size_t(cell)], point)); });
        gm.Redraw();
    }
    void ShowRoute(int updateScreen, int, int changeButton) override {
        Command([&] { Report(adv::ShowRoute(Hc())); });
        // showRoute's screen part: the arrows, the move button by the route (changeButton) and, with updateScreen,
        // completeDraw(0) and the screen's update - not the whole window.
        gm.routeButton = changeButton != 0;
        gm.SyncView();
        gm.RefreshWorld(gm.world.localPlayer);
        gm.RouteArrows();
        gm.routeButton = false;
        if (updateScreen) {
            // completeDraw(0), then advManager::updateScreen(0, 0) 0x40f270: the map's rectangle, the animation tick
            // and process1WindowsMessage.
            const Point o = gm.view.radarOrigin;
            CompleteDraw(o.x, o.y, o.z, false, true);
            adv::UpdateScreen(gm.input, *this);
        }
    }
    void StopCursor(bool standEnd) override {
        Command([&] { adv::StopCursor(Hc(), standEnd); });
    }
    void DemobilizeCurrHero(bool waiting, bool draw) override {
        Command([&] { Report(adv::DemobilizeCurrHero(Hc(), waiting, draw)); });
    }
    void ScreenScroll(int dir, int change) override {
        gm.PushInput();
        gm.SyncView();
        ui::advmap::ScreenScroll(gm.view, gm.world, gm.advHost, dir, change != 0);
        const Point o = gm.view.radarOrigin;
        gm.session.adv.radarOrigin = adv::MakePoint(o.x, o.y, o.z);
        gm.PullInput();
    }
    // The keypad's step: the turn's walk to the neighbouring cell the handler set as the destination (its path is the
    // step validMove allowed).
    int32_t MoveHero(int32_t direction, bool, uint32_t& triggerPoint) override {
        triggerPoint = adv::MakePoint(-1, 0, 0);
        const int32_t id = gm.g.players[size_t(gm.st.currentPlayer)].currentHero;
        if (id < 0 || size_t(id) >= gm.g.heroes.size()) return -1;
        Command([&] { Report(gm.human->KeyStep(direction)); });
        gm.Redraw();
        return -1;
    }
    // processSearch draws no map after the dig (its screen is the dialogs, updBottomView(1, 1, 1) and checkDimHero's
    // locators: the turn's hooks); a redraw here showed the context's origin where the original's screen kept the
    // view as it was.
    void ProcessSearch(int, int, int) override {
        if (h3::mod::Current().hd.extAdvMgr && !adv::HdMayDig(gm.inWorld, *this)) return;
        Command([&] { Report(gm.human->Dig()); });
    }
    void ViewPuzzle() override {
        Command([&] { Report(gm.human->ViewPuzzle(gm.visitWindows.get())); });
        gm.Redraw();
    }
    // advManager::viewWorld GOG 0x5fbf90 (whatToDraw, level): the reveal switch, VWsymbol.def and the 64 x 64 scratch
    // bitmap, the hero demobilized, the window (h3/ui/screens/view_world.h) over the map's centre with the view's
    // drawing, then the radar and the adventure screen back (ViewWorldWindow). g_combatActive 2 only picks
    // pollSound's 200 ms period (the map's own): nothing to model. The window manager's m_colorCyclingOn (+0x44) is
    // set as the original does (0 before the window, 1 for doModal, 0 after updateRadar, 1 after the redraw), but no
    // code of the exe reads it (only stores and winmgr's save / restore pairs, SP-F51): the tiles' colour cycling is
    // pollSound's g_colorCyclingEnabled, which viewWorld leaves alone.
    void ViewWorld(int what, int mastery) override { ViewWorldWindow(what, mastery, true); }
    // demobilize: advManager::viewWorld's own demobilizeCurrHero (the spells' cast has done it in its context).
    void ViewWorldWindow(int what, int mastery, bool demobilize) {
        // advManager::viewWorld GOG 0x5fbf90's callees: ResourceManager::GetSprite 0x55c7b0, Bitmap16Bit::Bitmap16Bit
        // 0x44df70, TViewWorldWindow 0x5fa600, advManager::updateRadar 0x413790 / 0x412c40 through the view.
        // ui only: CAdvPopup::~CAdvPopup GOG 0x41b120 is ui::screens::ViewWorld's window's end
        // ui only: advManager::vwCompleteDraw GOG 0x5fc4c0 is ui::advmap::VwCompleteDraw (the h.completeDraw below)
        ui::advmap::ViewWorldState vs;
        ui::advmap::ViewWorldReveal(vs, what, mastery);
        vs.icons = gm.app.ui.GetSprite("VWsymbol.def");  // g_csVwIcons
        ui::Bitmap16 buffer(64, 64);                     // g_memoryBuffer
        vs.memoryBuffer = &buffer;
        std::vector<uint8_t> decorations;
        for (const game::ObjectTypeTraits& t : gm.app.data.early.db.objectTypes) decorations.push_back(t.decor);
        vs.decorations = &decorations;
        if (demobilize) Command([&] { Report(adv::DemobilizeCurrHero(Hc(), false, true)); });
        gm.SyncView();
        gm.RefreshWorld(gm.world.localPlayer);
        gm.world.inViewWorld = 1;  // g_inViewWorld (the view's and the context's copy: viewPuzzle reads it)
        gm.session.adv.inViewWorld = 1;
        ui::screens::ViewWorldHost h;
        h.mapWidth = gm.world.mapWidth;
        h.mapHeight = gm.world.mapHeight;
        h.levels = gm.g.map.header.HasUnderground() ? 2 : 1;
        h.layout = [&](int x, int y, int z, int& vw, int& vh, int& ox, int& oy) {
            ui::advmap::ViewWorldLayout out;
            ui::advmap::ViewWorldInit(vs, gm.world, Point::Make(x, y, z), out);
            vw = out.viewableWidth, vh = out.viewableHeight, ox = out.origin.x, oy = out.origin.y;
            h.halfWidth = vs.halfWidth, h.halfHeight = vs.halfHeight;
        };
        h.setScale = [&](int scale, float f) {
            vs.scale = scale, vs.scaleFloat = f;
            gm.world.viewWorldScale = f;
        };
        h.updateRadar = [&](int x, int y, int z, bool update) {
            ui::advmap::UpdateRadar(gm.view, gm.world, Point::Make(x, y, z), update, true, vs.viewMines, vs.viewHeroes,
                                    vs.viewTowns);
        };
        h.completeDraw = [&](int x, int y, int z, int w, int hh) { ui::advmap::VwCompleteDraw(gm.view, gm.world, vs, x, y, z, w, hh); };
        h.viewPuzzle = [this] { ViewPuzzle(); };
        h.redrawAdvScreen = [this] { gm.Redraw(); };
        // TViewWorldWindow puzzle arm GOG 0x5fcc75 / 0x5fcc91: fadeScreen(1, 4, 0) around viewPuzzle (MC-Q8-3).
        h.fadeScreen = [this] {
            constexpr int kFadeOut = 1, kFadeSpeed = 4;
            gm.app.wm->FadeScreen(kFadeOut, kFadeSpeed, false);
        };
        h.musicPlaying = [this] { return gm.app.SoundMusicPlaying(); };
        h.ambientMusic = [this] { gm.AdjustTerrainMusic(); };
        const uint32_t o = gm.session.adv.radarOrigin;  // getMapCenter: the origin + (9, 8)
        auto sx = [](uint32_t v, int bits) { return int(int32_t(v << (32 - bits)) >> (32 - bits)); };
        gm.app.wm->colorCyclingOn = 0;
        // With HD's pictures the window fills the surface and lies on the adventure screen's own frame.
        const int centredWindow = gm.app.ui.hd ? 0 : 1;
        auto centred = centredWindow ? std::make_unique<ui::WindowManager::CentredScope>(*gm.app.wm) : nullptr;
        gm.centredView += centredWindow;
        gm.RefreshWorld(gm.world.localPlayer);
        gm.CentredFrame();
        ui::screens::RunViewWorld(gm.app.world, h, sx(o, 10) + ui::Layout().viewCX, sx(o >> 16, 10) + ui::Layout().viewCY,
                                 sx(o >> 26, 4));
        gm.centredView -= centredWindow;
        centred.reset();
        gm.app.wm->colorCyclingOn = 1;  // after drawWindow, before doModal (write-only: see above)
        gm.world.inViewWorld = 0;
        gm.session.adv.inViewWorld = 0;
        gm.SyncView();
        gm.RefreshWorld(gm.world.localPlayer);
        ui::advmap::UpdateRadar(gm.view, gm.world, false, true, vs.viewMines, vs.viewHeroes, vs.viewTowns);
        gm.app.wm->colorCyclingOn = 0;
        gm.app.ui.Dispose(const_cast<res::Def*>(vs.icons));
        gm.Redraw();
        gm.app.wm->colorCyclingOn = 1;
    }
    void SaveGame(bool) override { gm.SaveGame(); }
    // game::showScenInfo GOG 0x513740: in a campaign the briefing viewed from the game (TCampaignBrief(0, 1); its
    // restart, NEWGAME_CAMPAIGN_BRIEF_EXIT 111, sets g_gameCommand NEWGAME_COMMAND_QUIT 107), else the scenario
    // information window (h3/ui/screens/scenario_info.h). m_dialogReturn.
    int32_t ShowScenInfo() override {
        App& app = gm.app;
        auto brief = [&]() -> int32_t {
            int32_t ret = 0;
            {
                ui::menu::CampaignBrief brief(app.briefWorld, false, true);
                brief.DoModal();
                ret = app.wm->dialogReturn;
            }
            gm.Redraw();  // the briefing's end: advManager::redrawAdvScreen(1, 0) (the brief's RedrawAdvScreen host call)
            return ret;
        };
        return ui::screens::ShowScenInfo(app.lobby.inCampaign, app.gameCommand, brief, [&] { return ScenarioInfo(); });
    }
    // CScenarioInfoDlg's half of game::showScenInfo.
    int32_t ScenarioInfo() {
        App& app = gm.app;
        ui::screens::ScenarioInfoData d;
        d.header = &app.state.game.map.header;
        // game::m_setup as the game holds it (the towns, starting heroes and bonuses newMap resolved), not the lobby's
        // copy.
        const ui::menu::SetupOptions gameSetup = app.GameSetup();
        d.setup = &gameSetup;
        {
            // game::getVictoryConditionText GOG 0x5139e0 / getLossConditionText GOG 0x513800 (h3/game/victory.h) into
            // the game's text buffer: the artifact and creature names, the resources, g_directions (arraytxt).
            game::VictoryContext vc;
            adv::OwnershipContext own;
            own.tables = &app.data.heroTables;
            vc.own = &own;
            vc.general = &app.data.general;
            vc.resourceNames = gm.td.resourceNames;
            std::vector<std::string> directions;
            const auto& lines = app.data.early.db.texts.File(game::TextFileId::ArrayText).lines;
            size_t at = 0;
            for (int b = 0; b < 11; ++b) at += size_t(game::kArrayTextBlocks[b].count);
            for (size_t k = 0; k < 9; ++k) directions.push_back(at + k < lines.size() && lines[at + k] ? lines[at + k] : "");
            vc.directions = &directions;
            // Two buffers, as the dialog's victoryText[1024] / lossText[1024]: a condition type outside the switches
            // leaves its own buffer as it was (the original's uninitialised stack; ours empty), never the other text.
            std::string victoryText, lossText;
            if (game::VictoryConditionText(gm.g, vc, victoryText) == 0) d.victoryText = victoryText;
            else app.Log("getVictoryConditionText not reproduced");
            if (game::LossConditionText(gm.g, vc, lossText) == 0) d.lossText = lossText;
            else app.Log("getLossConditionText not reproduced");
        }
        d.videoGameState = app.lobby.videoGameState;
        d.multiplayer = app.world.hotseat;
        app.world.refused = false;
        ui::screens::ShowScenarioInfo(app.world, d);
        if (app.world.refused) app.Log("the scenario information met what is not reproduced (line " +
                                       std::to_string(app.world.refusedAt) + ")");
        return app.wm->dialogReturn;
    }
    void QuestLog(int32_t player) override {
        const bool hd = ui::screens::HdQuestLogOn(*gm.app.world.ui);
        gm.app.QuestLog(player);
        if (hd) RedrawAdvScreen(1, 0);  // HD_SOD 0x0100c240 for this caller
    }
    // advManager::doAdventureOptions GOG 0x41ab00 / doSystemOptions GOG 0x41ac00 (h3/ui/advmap/adv_options.h) over the
    // app's windows and arms.
    struct OptionsHost : ui::advmap::AdvOptionsHost {
        InputHost& in;
        Game& gm;
        explicit OptionsHost(InputHost& i) : in(i), gm(i.gm) {}
        void TrimLoopingSounds(int max) override { gm.TrimSounds(max); }
        void SetPointer(int frame, int set) override { gm.app.SetPointer(frame, set); }
        void DemobilizeCurrHero(bool a, bool b) override {
            in.Command([&] { in.Report(adv::DemobilizeCurrHero(in.Hc(), a, b)); });
        }
        void MobilizeCurrHero(bool a, bool b, bool c) override {
            in.Command([&] { in.Report(adv::MobilizeCurrHero(in.Hc(), a ? 1 : 0, b, c)); });
        }
        void AdventureOptionsWindow() override {
            // game::replayAvailable 0x49da70: a recorded event of another player (newMap's shroud and show-hero
            // records, the play records).
            const int32_t current = gm.st.currentPlayer;
            const bool replay = adv::ReplayAvailable(gm.g, gm.world.localPlayer);
            ui::screens::AdventureOptionsWindow w(gm.app.world, gm.g.players[size_t(current)].currentHero != -1, replay,
                                                  gm.app.world.LocalHuman(current), gm.lastImHover);
            w.DoModal(false);
        }
        void SystemOptionsWindow() override {
            bool modsSeen = false;
            ui::screens::SystemOptionsWorld o;
            o.config = &gm.app.data.early.startup.prefs.config;
            o.tutorial = gm.g.tutorial;
            o.writePrefs = [this] { gm.app.WritePrefs(); };
            // g_soundManager->m_ds: without a driver a volume raised from 0 shows "sound unavailable".
            o.soundAvailable = gm.app.av && gm.app.av->SoundActive();
            o.clickSample = [this] { gm.app.ClickSound(); };  // button::select's click (a host effect)
            if (Av* av = gm.app.av.get()) {
                o.adjustMusicVolumes = [av] { av->AdjustMusicVolumes(); };
                o.adjustSoundVolumes = [av] { av->AdjustSoundVolumes(); };
            }
            // The network's quick combat (the session's player record and CCombatTypeMsg to every player).
            NetSession& net = Net(gm.app);
            o.remoteOn = net.RemoteOn();
            o.setLocalQuickCombat = [&net](int32_t q) {
                const int32_t pos = h3::net::GetLocalPlayerGamePos(net.st);
                if (pos >= 0 && pos < h3::net::kNumPlayers)
                    std::memcpy(net.st.Player(pos) + h3::net::player_field::kQuickCombat, &q, 4);
            };
            o.transmit = [&net](const uint8_t* m, uint32_t, int32_t toWho, bool compress, bool guaranteed) {
                net.Transmit(reinterpret_cast<const h3::net::NetMsg*>(m), toWho, compress, guaranteed);
            };
            if (!gm.app.opt.headless) {  // the mod version's buttons
                o.recording = gm.app.RecordingCheck();
                o.openMods = [this, &modsSeen] { gm.app.OpenModsWindow(), modsSeen = true; };
                o.openGraphics = [this] { return gm.app.OpenGraphicsWindow(); };
                o.letters = [this](const std::string& text, int size, int spacing, ui::LetterMask& out) {
                    return gm.app.Letters(text, size, spacing, out);
                };
            }
            // Block B0 part 3: HD's check box "Show object messages" sets the skipMapMessages row and saves h3_mod.ini.
            o.russian = h3::content::Texts().GameLanguage() == h3::content::kRussian;
            o.mapFileGone = [this] { return gm.app.MapFileGone(); };
            o.leaves = gm.app.viewer.leaves;
            if (gm.app.viewer.player && gm.app.viewer.player->InTrialNow()) o.closed = h3::content::CoreGameText("replay.trial.closed");
            o.setQuickCombat = [this](bool on) { gm.app.SetHdSwitch("quickCombat", &mod::Options::Hd::quickCombat, on, App::OwnSet::kAsk); };
            o.setSkipMapMessages = [this](bool on) {
                gm.app.SetHdSwitch("skipMapMessages", &mod::Options::Hd::skipMapMessages, on, App::OwnSet::kAsk);
            };
            {
                ui::screens::SystemOptionsWindow w(gm.app.world, o);
                w.DoModal(false);
            }
            // The mods' options say how the resources are written: the bar under the windows still has the old way.
            if (modsSeen && gm.window) gm.window->UpdateResourceDisplay(true, true);
        }
        int32_t& DialogReturn() override { return gm.app.wm->dialogReturn; }
        void ViewWorld(int a, int b) override { in.ViewWorld(a, b); }
        void ViewPuzzle() override { in.ViewPuzzle(); }
        void PlayRecordedEvents() override {  // game::playRecordedEvents: HumanTurn::ReplayEvents (h3/adv/event_replay.h)
            in.Replay(false);
        }
        void ShowScenInfo() override { in.ShowScenInfo(); }
        void ProcessSearch(int a, int b, int c) override { in.ProcessSearch(a, b, c); }
        void NormalDialog(const ui::screens::NormalDialogArgs& a) override { gm.app.RunNormalDialog(a); }
        // saveGame: its file dialog and naming are not ported (Game::SaveGame writes the state to the per-user folder).
        void SaveGame(bool) override { gm.SaveGame(); }
        // The hero step samples (getCursorSampleSet): the sound manager's, not ported here.
        void DisposeHeroSample(int) override {}
        void GetHeroSample(int, const char* name) override { gm.app.Stub(std::string("GetSample ") + name); }
    };
    ui::advmap::AdvOptionsState OptionsState(int32_t* walkSpeed) {
        ui::advmap::AdvOptionsState s;
        s.curHeroMobile = uint8_t(gm.session.adv.curHeroMobile != 0);
        s.walkSpeed = walkSpeed;
        s.gameCommand = &gm.input.gameCommand;
        s.restartPrompt = gm.generalLines.size() > 68 ? gm.generalLines[68] : "";
        return s;
    }
    int32_t AdventureOptions() override {
        OptionsHost h(*this);
        int32_t walkSpeed = gm.app.data.early.startup.prefs.config.walkSpeed[1];
        ui::advmap::DoAdventureOptions(h, OptionsState(&walkSpeed));
        return gm.app.wm->dialogReturn;
    }
    void ReplayEvents() override { OptionsHost(*this).PlayRecordedEvents(); }
    void Replay(bool ownTurn) {
        Command([&] {
            Report(gm.human->ReplayEvents(gm.app.data.early.startup.prefs.config.walkSpeed[0], ownTurn));
            if (h3::mod::Current().hd.mapRepair) {
                Report(gm.human->HdRepairMap());
                gm.Redraw();
                gm.mapRepair.Repaired();
            }
            gm.app.Log(gm.human->replayInterrupted ? "replay of the moves: stopped by the player" : "replay of the moves: to its end");
        });
    }
    // HD Mod's adventure manager (h3/adv/hd_adv_input.h).
    town::hdqam::Context HdQuickArmy() override {
        constexpr size_t kDismissLine = 13;  // genrltxt.txt: "Are you sure you want to dismiss this army?"
        town::hdqam::Context c;
        c.creatures = &gm.app.world.db->creatures;
        c.mode1 = h3::mod::Current().hd.quickArmyMode;
        c.askDismiss = [this] { return Ask(gm.generalLines.size() > kDismissLine ? gm.generalLines[kDismissLine] : ""); };
        return c;
    }
    bool Ask(const std::string& text) {
        ui::screens::NormalDialogArgs a;
        a.text = text;
        a.type = ui::kMbYesNo;
        gm.app.RunNormalDialog(a);
        return gm.app.wm->dialogReturn == ui::kReturnAccept;
    }
    // SoD_SP's keys and click (h3/adv/sodsp_adv_input.h).
    int KeysHeld() override { return gm.app.CurrentQualifiers(); }
    void SodSpQuickSave() override {
        if (gm.app.ViewerRefuses("replay.trial.save")) return;
        const auto& date = gm.g.date;
        const std::string name = adv::SodSpSaves().Next(h3::content::CoreGameText("sodsp.quicksave.prefix"), date.month,
                                                        date.week, date.day);
        if (name.empty()) {
            Box(h3::content::CoreGameText("sodsp.quicksave.late"));
            return;
        }
        gm.app.savingByWindow = true;  // the player's own save, as the window's: the recording goes on from it
        const bool saved = gm.app.WriteSavedGame(name, true, true, true, false);
        gm.app.savingByWindow = false;
        if (saved && gm.app.recorder) gm.app.recorder->Saved(gm.app.lastSaved, true);
        if (saved)
            gm.chat.SystemMsg(h3::content::CoreGameText("sodsp.quicksave.done").c_str(), {}, gm.chatHost);
    }
    void SodSpQuickLoad() override {
        if (gm.app.viewer.player && gm.app.viewer.player->InTrialNow()) return;  // the key's command asks (AdvManager::Main)
        using Kind = ui::menu::GameTypeWindow;
        gm.app.quickLoad = gm.app.lobby.inCampaign ? Kind::kCampaign : gm.g.tutorial ? Kind::kTutorial : Kind::kSingle;
    }
    void SodSpNameQuickSaves() override {
        std::string prefix = adv::SodSpSaves().Prefix();
        if (ui::screens::SodSpSaveNameWindow(gm.app.world, prefix).Run(prefix, gm.app.pointerFrame, gm.app.pointerSet)) adv::SodSpSaves().SetPrefix(prefix);
    }
    void SodSpOptions(bool colours) override { gm.app.SodSpOptions(colours); }
    void SodSpBiography(int32_t hero) override {
        if (hero < 0 || size_t(hero) >= gm.g.heroes.size()) return;
        const game::HeroState& h = gm.g.heroes[size_t(hero)];
        Box(ui::screens::SodSpBiographyBox(gm.app.world, h));
    }
    bool SodSpDialog(int32_t cellIndex) override {
        if (!ui::screens::SodSpDialogsOn(KeysHeld())) return false;
        const ui::screens::QuickViewWorld quick = gm.QuickViews();
        ui::screens::SodSpDialogWorld w;
        w.quick = &quick, w.texts = &gm.hoverTexts;
        w.quests = gm.questCtx.texts, w.randomSigns = &gm.texts.randomSigns;
        w.mapWidth = gm.world.mapWidth, w.mapHeight = gm.world.mapHeight;
        w.lookAtHero = [this](int32_t hero) { gm.app.LookAtHero(hero); };
        w.lookAtTavern = [this] { gm.app.LookAtTavern(); };
        gm.app.MouseCoords(w.mouseX, w.mouseY);
        w.pointerFrame = gm.app.pointerFrame, w.pointerSet = gm.app.pointerSet;
        using Result = ui::screens::SodSpDialogResult;
        const Result result = ui::screens::SodSpObjectDialog(w, cellIndex);
        if (result == Result::kNotReproduced) gm.app.Log("SoD_SP's window of an object not reproduced");
        if (result != Result::kOriginal) h3::mod::NoteChange("AdvancedDialogs");
        return result != Result::kOriginal;
    }
    std::optional<int32_t> SodSpFind(h3::mod::SodSpFind& find, std::string& name) override {
        ui::screens::SodSpFindWindow(gm.app.world, find, gm.hoverTexts, gm.SodSpArchive())
            .Run(gm.app.pointerFrame, gm.app.pointerSet);
        if (find.type == -1) return std::nullopt;
        name = ui::screens::SodSpFindName(gm.hoverTexts, find.chosen);
        adv::SodSpFindWorld w;
        w.game = &gm.g, w.mapSize = gm.world.mapWidth, w.localPlayer = gm.world.localPlayer;
        w.creatures = &gm.app.world.db->creatures, w.artifacts = &gm.app.world.db->artifacts;
        return adv::SodSpFindObjects(w, find);
    }
    void Box(const std::string& text) {
        ui::screens::NormalDialogArgs a;
        a.text = text;
        a.type = 1;
        gm.app.RunNormalDialog(a);
    }
    bool HdAskDig() override { return Ask(h3::content::CoreGameText("hd.dig.ask")); }
    // HD's place of the panel's windows: beside it, on the surface.
    static constexpr int kHdWindowFromRight = 0x202, kHdSplitY = 0x107, kHdArmyY = 0x121;
    void HdSplitArmy(const town::ArmyRef& army, int from, int to) override {
        gm.app.wm->placeNext = std::make_pair(ui::Layout().w - kHdWindowFromRight, kHdSplitY);
        ui::screens::SplitArmy(gm.app.world, army, from, army, to, false, false);
        gm.app.wm->placeNext.reset();
    }
    void HdViewArmy(const town::ArmyRef& army, int slot, int hero, bool showDismiss, bool rightMouse) override {
        const int x = ui::Layout().w - kHdWindowFromRight;
        gm.app.wm->placeNext = std::make_pair(x, kHdArmyY);
        gm.app.ViewArmyOf(army, slot, hero, -1, x, kHdArmyY, showDismiss, rightMouse);
        gm.app.wm->placeNext.reset();
    }
    int32_t HdMobility(int32_t hero) override {
        const game::HeroState& h = gm.g.heroes[size_t(hero)];
        return game::CalcMaxMovement(h, gm.app.data.heroTables, map::HeroWorldOf(gm.g, false)).value_or(h.maxMovement);
    }
    void HdPanelFrame(int slot) override {
        const adv::HdPanelCell at = adv::HdPanelFrameAt(slot);
        res::Pcx8Resource* frame = gm.app.ui.GetBitmap816("tradesel.pcx");
        if (!frame) return;
        ui::DrawPcx8(frame->pcx, 0, 0, at.kSide, at.kSide, *gm.app.wm->Full(), at.x, at.y, true);
        gm.app.ui.Dispose(frame);
        gm.app.wm->UpdateFull(at.x, at.y, at.kSide, at.kSide);
    }
    void HdDrawPanel() override { gm.window->DrawBottomView(true); }
    void HdThievesGuild() override { ui::screens::HdThievesGuild(gm.app.world); }
    void HdMarketplace() override { gm.visitWindows->HdMarket(); }
    void HdWearSuit(int32_t hero, int suit, bool keepOthers) override {
        if (hero < 0 || size_t(hero) >= gm.g.heroes.size()) return;
        h3::mod::NoteChange("HD.UI.Suits");
        game::HdSuitsState().Wear(suit, gm.g.heroes[size_t(hero)], !keepOthers, *gm.app.world.heroTables,
                                  gm.app.world.HeroWorld());
        gm.PushInput();
        ui::advmap::UpdBottomViewHero(gm.bv, *gm.window, true);
        HdDrawPanel();
        gm.app.ClickSound();
    }
    void HdMenu(int x, int y) override {
        using Menu = ui::screens::HdAdvMenu;
        // HD's button flips g_config's word, but HD+ puts HD.QuickCombat into that word before every battle, so with HD+
        // the button does nothing there. Ours is the switch the battles take, the one of the system options' box.
        int32_t& word = gm.app.data.early.startup.prefs.config.quickCombat;
        const bool hdSwitch = h3::mod::HdPlus();
        int32_t quickCombat = hdSwitch ? int32_t(h3::mod::Current().hd.quickCombat) : word;
        Menu::Setup setup;
        setup.x = x, setup.y = y;
        setup.quickCombat = quickCombat != 0;
        setup.ownTurn = gm.inWorld.localPlayer == gm.inWorld.currentPlayer;
        // The status line says what the button under the pointer does; the cell's text comes back with the map.
        const std::string line = gm.window->rolloverTextWidget->text;
        setup.hint = [this](const std::string& text) { gm.window->SetRolloverLineAsleep(text.c_str()); };
        const int choice = Menu(gm.app.world, setup).Run();
        gm.window->rolloverTextWidget->SetText(line.c_str());
        gm.Redraw();
        ui::screens::HdAdvMenuActions actions;
        actions.marketplace = [this] { HdMarketplace(); };
        actions.thievesGuild = [this] { HdThievesGuild(); };
        actions.saveConfig = [&] {
            word = quickCombat;
            if (hdSwitch)
                gm.app.SetHdSwitch("quickCombat", &h3::mod::Options::Hd::quickCombat, quickCombat != 0, App::OwnSet::kKeep);
            gm.app.WritePrefs();
        };
        actions.replayOwnTurn = [this] { Replay(true); };
        actions.quickCombat = &quickCombat;
        ui::screens::DoHdAdvMenuChoice(choice, actions);
    }
    bool SystemOptions() override {
        OptionsHost h(*this);
        const bool r = ui::advmap::DoSystemOptions(h, OptionsState(&gm.app.data.early.startup.prefs.config.walkSpeed[1]));
        gm.SyncBlackout();  // the window may have changed the computers' speed (and with it the blackout)
        return r;
    }
    void TrimLoopingSounds(int max) override { gm.TrimSounds(max); }
    // game::overview: its demobilizeCurrHero(0, 1) changes the context's advManager fields (the hero no longer
    // mobile), so the input's copy goes there first and comes back after - left stale, the next Enter took the hero
    // for a mobile one and opened his screen instead of setHeroContext (parity P2 finding F13).
    void Overview(int32_t& action, int32_t& town) override {
        gm.PushInput();
        gm.Overview(action, town);
        gm.PullInput();
    }
    void ViewTown(int32_t town, int) override {
        if (town < 0) return;
        Command([&] { Report(gm.human->KingdomOverview(town, gm.visitWindows.get())); });
        gm.Redraw();
    }
    void CheckCastSpell() override {
        gm.CastSpell([this](int32_t spell, int32_t level) { ViewWorldWindow(spell, level, false); });
    }
    void QuickInfo(int x, int y, int z) override { gm.QuickInfo(x, y, z); }
    void HeroQuickView(int32_t hero, int x, int y, bool shadow) override {
        gm.windowHost.HeroQuickView(hero, x, y, shadow);
    }
    void TownQuickView(int32_t town, int x, int y, bool shadow) override {
        gm.windowHost.TownQuickView(town, x, y, shadow);
    }
    void GarrisonQuickView(int32_t id, int x, int y) override {
        if (!ui::screens::GarrisonQuickView(gm.QuickViews(), id, x, y)) gm.app.Log("garrisonQuickView not reproduced");
    }
    void MonsterQuickView(int32_t cell, int x, int y) override {
        const std::vector<map::MapCell>& cells = gm.g.map.map.body.cells;
        if (cell < 0 || size_t(cell) >= cells.size()) return;
        if (!ui::screens::MonsterQuickView(gm.QuickViews(), cells[size_t(cell)], x, y))
            gm.app.Log("monsterQuickView not reproduced");
    }
};

constexpr int kKeyAlt = 0x38;  // the scan code of Alt

// advManager as an executive manager: its main for a human's turn.
class AdvManager : public ui::screens::Manager {
public:
    explicit AdvManager(Game& gm) : game(gm), host(gm) {}
    bool OwnWheel() const override { return true; }
    int Open() override {
        status = 1;
        game.advManagerActive = true;
        return 0;
    }
    void Close() override {
        status = 0;
        game.advManagerActive = false;
    }
    int Main(ui::Message& msg) override;
    Game& game;
    InputHost host;
    int mouseX = 0, mouseY = 0;  // the last mouse message's place
};

int AdvManager::Main(ui::Message& msg) {
    using namespace h3::ui;
    Game& gm = game;
    auto terminate = [&msg] {
        msg.id = kMsgExecutive;
        msg.codeX = screens::kExecTerminate;
        return kForward;
    };
    if (gm.leave) return terminate();
    // The graphics settings changed (their window, Alt+Enter): no window is open over the map here.
    if (gm.window && gm.app.wm->tailWindow == gm.window.get() && gm.app.PictureIdle()) gm.RebuildScreen();
    if (std::getenv("H3_GAME_TRACE") && msg.id && msg.id != kMsgMouseMove)
        gm.app.Log("adv msg " + std::to_string(msg.id) + " " + std::to_string(msg.codeX) + " " + std::to_string(msg.codeY) +
                   " at " + std::to_string(msg.mouseX) + "," + std::to_string(msg.mouseY));
    // A mod's quick panel on its hotkey (docs/mod-settings.md 14.1; not in the headless stands: their screens are
    // compared with the original's).
    if (msg.id == kMsgKeyDown && !gm.app.opt.headless && gm.app.OpenModPanelForKey(msg.codeX)) return kConsume;
    if (msg.id == kMsgMouseMove || (msg.id >= kMsgLeftDown && msg.id <= kMsgRightUp)) mouseX = msg.mouseX, mouseY = msg.mouseY;
    // HD's wheel over the towns' list; the map's other places do not use it.
    for (int notches = gm.app.platform.TakeWheelNotches(); notches && gm.window; notches += notches > 0 ? -1 : 1)
        gm.window->Wheel(mouseX, mouseY, notches);
    gm.PullInput();
    gm.InputWorld();
    gm.inWorld.turnExpired = gm.app.TurnExpired();  // g_turnDuration.isExpired()
    if (msg.id == kMsgKeyDown && msg.codeX == kKeyAlt && msg.qualifier == kModAlt &&
        h3::mod::SodSp(&h3::mod::Options::SodSp::adventureCoordinates) && !h3::mod::Multiplayer())
        gm.HoverTextAgain();
    constexpr int kKeySpace = 0x39;
    if (h3::mod::Current().hd.extAdvMgr && msg.codeX == kKeySpace && (msg.id == kMsgKeyDown || msg.id == kMsgKeyUp))
        gm.app.world.hdSpaceFromMap = msg.id == kMsgKeyDown;
    if (msg.id == kMsgKeyDown && gm.app.viewer.leaves && !gm.inWorld.chatHasFocus)
        if (const int command = adv::CommandOfKey(msg.codeX); command != -1 && gm.app.ViewerLeaves(command)) return msg.id = 0, kConsume;
    const int r = adv::AdvMain(gm.input, gm.inWorld, host, msg);
    gm.PushInput();
    if (gm.input.refused) {
        gm.ReportFailure(gm.input.refused);
        gm.input.refused = nullptr;
    }
    if (gm.input.exitFlag && gm.app.ViewerLeaves(gm.input.gameCommand)) {
        gm.input.exitFlag = false, gm.input.gameCommand = -1;
        return msg.id = 0, kConsume;  // AdvMain's answer ends the turn's loop
    }
    if (gm.input.exitFlag) {
        // g_gameCommand: 101 new game, 102 load game, 105 quit, 107 restart, 108 the main menu: oldmain runs it.
        gm.app.Log("left the game (g_gameCommand " + std::to_string(gm.input.gameCommand) + ")");
        gm.app.gameCommand = gm.input.gameCommand;
        gm.input.exitFlag = false;
        gm.leave = true;
        gm.quitToMenu = true;
        gm.st.game.isDead.fill(1);
    }
    if (gm.leave) return terminate();
    return r;
}

// advManager::open GOG 0x406fd0 (the screen's part): the adventure window over the screen for the whole game (the
// computers' turns keep it), the visibility reset, setInitialMapOrigin, the first redraw. The resources it caches are
// the map view's (LoadAdvMapSprites); not ported: getCursorSampleSet.
// ui only: ResourceManager::GetSprite GOG 0x55c7b0 (open's cached sprites: the map view's LoadAdvMapSprites)
void Game::OpenScreen(int32_t player) {
    // Inlined here: CNetMsgHandler::CNetMsgHandler GOG 0x5577f0 (m_netMsgHandler's base: Game::netHandler, built with
    // the Game)
    // Its incProgressBar GOG 0x4ed2a0 calls between the resource loads: LoadAdvMapSprites' progress (Game::Setup).
    // not called here: CDPlayHeroes::setNetMsgHandler GOG 0x553770 - Game::Run installs netHandler
    // (h3::net::SetSessionNetMsgHandler) after open's setHeroContext; copy() carries m_inPopup / m_abortPopupMsg over.
    // Its computer arm before the screen: game::turnOnAIMusic (the AI theme's random draw) and setNoDialogMenus(0)
    // (the Windows menus: not ported) for a current player not a local human - a hot-seat save loaded on a
    // computer's turn, a network game opened on another seat's turn.
    {
        const size_t cp = size_t(st.currentPlayer & 7);
        const bool localHuman = g.players[cp].human && (!td.remoteOn || st.rest.players[cp].raw[0xe1]);
        if (!localHuman) play::TurnOnAiMusicAtOpen(g);
        // setNoDialogMenus GOG 0x4f81e0: 0 for a computer's (or another seat's) turn, 1 for a local human's
        // (AUD-UI-13: was missing).
        app.SetNoDialogMenus(localHuman ? 1 : 0);
        // open's g_completeDrawEnabled = g_currentPlayer->isLocalHuman(). Without it only a hero's selection switched the drawing
        // on: a game loaded by a player without heroes showed a black map.
        session.adv.completeDrawEnabled = localHuman ? 1 : 0;
    }
    // g_timers[GLOBAL_ADVENTURE_ANIMATION_TIMER_SLOT] = GameTime::get() + ADVENTURE_ANIMATION_MAX_ELAPSED (180): the
    // first animation tick 180 ms on. Left as the previous game had it, a restarted game's map ticked at another time.
    constexpr uint32_t kAnimationMaxElapsed = 180;
    animationTimer() = app.Time() + kAnimationMaxElapsed;
    // showProgressBar GOG 0x4ed350 and heroWindowManager::fadeScreen GOG 0x602c50 (1, 4, 1): the loading screen faded
    // out, a fade in expected (AUD-UI-13: was missing).
    // Not for a game received during play: advManager::loadRemote GOG 0x41a100 loads it under the open screen.
    if (!app.netResume.pending && !app.netDrop.pending) {
        app.ProgressBar(true);
        app.Log("advManager::open: the loading bar at " + std::to_string(app.loadingBar.count));
        app.wm->FadeScreen(1, 4, true, true);
    }
    // soundManager::adjustSoundVolumes GOG 0x59a0c0 just before resetAllPlayerVisibility: the playing samples at the
    // prefs' sound volume (all silenced at volume 0).
    if (app.av) app.av->AdjustSoundVolumes();
    {
        // advManager::open's game::resetAllPlayerVisibility GOG 0x4c7c50 (before setInitialMapOrigin): every owned
        // hero, town, mine, dwelling, garrison and shipyard sees again; what it reveals goes into the event records.
        map::TownWorld w;
        w.constants = &app.data.townConstants;
        w.header = &g.map.header;
        w.body = &g.map.map.body;
        w.mapWidth = g.map.scenario.mapWidth;
        w.mapHeight = g.map.scenario.mapHeight;
        w.dwellings = &g.map.map.objects.dwellings;
        w.players = &g.playerTowns;
        w.records = &g.shroudRecords;
        w.playRecords = &g.playRecords;
        w.currentPlayer = uint8_t(player);
        w.heroes = &g.heroes;
        w.towns = &g.towns;
        if (adv::ResetAllPlayerVisibility(g, w, app.data.heroTables, app.data.levelConstants) != 0)
            app.Log("advManager::open: resetAllPlayerVisibility not reproduced");
    }
    world.hidden = [this] {
        if (app.ui.mapOff.put) app.ui.mapOff.owed = true;
        return app.ui.skipBattleFrames || app.ui.mapOff.put;
    };
    RefreshWorld(player);
    // The window's function-local statics outlive the game (the next game's window starts with them).
    aw.lastHover = app.advStatics.lastHover;
    aw.elevationLevel = app.advStatics.elevationLevel;
    aw.sleepImage = app.advStatics.sleepImage;
    view.animCtr = app.advStatics.animCtr;
    window = std::make_unique<AdvWindow>(aw);
    app.lobby.hdHotSeatSaved = false;
    app.wm->AddWindow(window.get(), -1, false);
    // A map of one level: the elevation button dimmed (widgetSetStatus(4, 8)).
    if (!g.map.header.HasUnderground()) window->WidgetSetStatus(ui::advmap::kElevationToggleId, ui::kStDimmed);
    advHost.time = [this] { return app.Time(); };
    advHost.processMessage = [this] { app.ProcessWindowsMessage(); };
    advHost.animationTimer = &animationTimer();
    advHost.scrollSpeed = &app.data.early.startup.prefs.config.windowScrollSpeed;
    advHost.lastScrollTime = &lastScroll;
    advHost.mouseCoords = [this](int& x, int& y) { app.MouseCoords(x, y); };
    advHost.pointerFrame = [this] { return app.pointerFrame; };
    advHost.setPointer = [this](int f) { app.SetPointer(f, 1); };
    // screenScroll's demobilizeCurrHero(0, 0) before the origin moves: the mobile hero back on its cell, the cursor off.
    // Left empty, the hero stayed mobile and was drawn as the cursor at the centre of the scrolled view, away from its
    // cell (a playtest's "my hero drawn at a random place"). The view's cursor fields follow the context (the origin is
    // still the pushed one here).
    advHost.demobilizeCurrHero = [this] {
        if (!human) return;
        if (adv::DemobilizeCurrHero(human->ContextWorld(), false, false) == map::kNotReproduced)
            ReportFailure(human->failed());
        SyncView();
    };
    advHost.broadcast = [this](int m, int st2, int id, int f) { app.wm->BroadcastMessage(m, st2, id, f); };
    advHost.redrawWindow = [this] {
        window->UpdateButtons(false, false);
        window->UpdateHeroLocators(-1, false, false);
        window->UpdateTownLocators(-1, false, false);
        window->UpdateQuestLogButton(false);
        ui::advmap::UpdBottomView(bv, *window, true, false, false);
        window->UpdateResourceDisplay(true, false);
        window->DrawWindow(false, -65535, 65535);
        window->HighlightLocators(false);
    };
    // advManager::forceNewHover GOG 0x419570 after the fade, before setInitialMapOrigin (g_currentPlayer is the screen's
    // player then): a local human's hover of the cell under the pointer (ADV-F44).
    // Inlined here: mouseManager::mouseCoords GOG 0x50d500 (App::MouseCoords)
    // HD+ (LoHooks 0x4074bb, 0x407550) does it after setInitialMapOrigin: the hint is the one of the cell on the screen.
    const auto newHover = [this, player] {
        if (player < 0 || player >= map::kPlayerCount || !app.world.LocalHuman(player)) return;
        session.adv.lastHoverX = -1;
        view.lastHoverX = -1;
        int mx = 0, my = 0;
        app.MouseCoords(mx, my);
        Hover(mx, my);
    };
    if (!h3::mod::HdMapRules()) newHover();
    InitialOrigin();
    if (h3::mod::HdMapRules()) newHover();
    // advManager::open GOG 0x406fd0: game::showComputerScreen for a player not of this machine (before the redraw).
    if (!app.world.LocalHuman(st.currentPlayer)) {
        ui::advmap::ComputerScreen c = ComputerScreenWorld();
        ui::advmap::ShowComputerScreen(c);
    }
    Redraw();
    // advManager::open's menus: LoadMenuA again (a multiplayer game's plain menus, else the cheat menus with /cheats),
    // kbChangeMenu(g_dfltMenu) GOG 0x4f8180.
    // Inlined here: game::isMultiplayer GOG 0x4cec90 (g_remoteOn or the hot seat).
    app.AdvOpenMenus(h3::mod::PlainMenus(app.world.remoteOn || app.world.hotseat));  // game::isMultiplayer
    // Its hot seat arm: g_blackoutPlayer (td's), g_completeDrawEnabled of the current player, the first player's
    // blackout and message box - waitForPlayer(text, g_netLocalGamePos) with fadeScreen's wait dropped -,
    // redrawAdvScreen(1, 0) and overrideBottomView(BOTTOM_VIEW_1, -1).
    if (app.world.hotseat) {
        session.adv.completeDrawEnabled = app.world.LocalHuman(st.currentPlayer) ? 1 : 0;
        app.wm->waitingForFadeIn = false;
        // (the current player: on a hot-seat load the screen's player is the last human when a computer plays)
        // covers: playerData::getName GOG 0x4badb0 via play::PlayerTurnText -> game::GetPlayerName -> game::PlayerDataName
        WaitForPlayer(play::PlayerTurnText(st, td, session, th, st.currentPlayer), st.currentPlayer);
        Redraw();
        ui::advmap::OverrideBottomView(bv, window->world, ui::advmap::BottomViewState::kNewTurn, -1);
    }
    // heroWindowManager::fadeScreen GOG 0x602c50 (0, 4, 0) outside the hot seat: the adventure screen faded in
    // (AUD-UI-13: was missing).
    if (!app.world.hotseat) app.wm->FadeScreen(0, 4, false, true);
    // open's setPointer(0, ADVENTURE_SET) after the hot seat's arm (its waitForPlayer sets the default set): the
    // pointer a closing dialog restores (parity P2 finding F6).
    app.SetPointer(0, 1);
    // HD+ (HiHook 0x406f60, handler 0x0109a290): the cheat menu's "view all" is off again whenever the map opens.
    if (h3::mod::HdMapRules()) view.debugViewAll = 0;
    BindScreen();
}

// What App asks the open screen for; CloseScreen takes it back.
void Game::BindScreen() {
    app.mapAnimCounter = &view.animCtr;
    app.curHeroMobile = &session.adv.curHeroMobile;
    app.withHeroOnCell = [this](const std::function<void()>& run) { WithHeroOnCell(run); };
    app.advReturnFields = [this] {
        return std::array<int32_t, 5>{bv.type, bv.override_, view.lastHoverX, view.lastHoverY, view.advCommand};
    };
    app.bvMessage = [this](const char* text) {
        if (window) ui::advmap::BvMessage(bv, *window, text);
    };
    app.wm->beforeDrawWindow = [this](ui::Window& w) {
        const bool ownTurn = app.world.LocalHuman(st.currentPlayer);
        if (!h3::mod::Current().hd.mapRepair || !mapRepair.BeforeDraw(&w == window.get(), ownTurn)) return;
        if (app.startTurnOf >= 0) return;  // a replay begins at a turn: the map was open there, and repaired, long before
        if (human) {
            if (human->HdRepairMap() != 0) ReportFailure(human->failed());
            return;
        }
        // The morning's drawings (doNewTurn, its events' boxes) come before the player's commands: the turn is the player's already.
        if (play::HdRepairMapBetweenTurns(st, *td.ai, session, th) != 0) ReportFailure("HD's repair of the map");
    };
    app.viewer.view = [this](int& x, int& y, int& z) {
        x = view.radarOrigin.x, y = view.radarOrigin.y, z = view.radarOrigin.z;
        return true;
    };
    app.viewer.setView = [this](int x, int y, int z) {
        session.adv.radarOrigin = adv::MakePoint(x, y, z);
        app.viewer.away = false;
        SyncView();
    };
    app.viewer.scrolled = [this](int x, int y, int z) {
        const Point now = view.radarOrigin;
        if (now.x == x && now.y == y && now.z == z) return;
        // screenScroll's demobilizeCurrHero(0, 0) and the origin. Between two messages the turn's context is the truth; the input's copy is
        // older before the map's first message.
        if (human && adv::DemobilizeCurrHero(human->ContextWorld(), false, false) == map::kNotReproduced) ReportFailure(human->failed());
        session.adv.radarOrigin = adv::MakePoint(x, y, z);
        PullInput();
        SyncView();
        RefreshWorld(world.localPlayer);
        ui::advmap::UpdateRadar(view, world, true, true, false, false, false);
        RouteArrows();
        ui::advmap::CompleteDraw(view, world, false);
        // Not AdvUpdateScreen: it reads the messages, and this is called from their reading.
        app.wm->UpdateFull(0, ui::ScreenLayout::kMapShownY, ui::Layout().MapShownW(), ui::Layout().MapShownH());
    };
    app.viewer.look = [this](int x, int y, int z) {
        const ui::ScreenLayout& l = ui::Layout();
        const auto within = [](int v, int centre, int size) { return std::clamp(v, -centre, size - 1 - centre); };
        app.viewer.setView(within(x, l.viewCX, world.mapWidth), within(y, l.viewCY, world.mapHeight),
                           std::clamp(z, 0, int(g.map.map.body.underground)));
        app.viewer.redrawMap = app.viewer.away = true;
    };
    app.viewer.onRadar = [this](int gameX, int gameY, int& x, int& y) {
        const auto& r = world.radarRect;
        if (r.w <= 0 || r.h <= 0 || gameX < r.x || gameY < r.y || gameX >= r.x + r.w || gameY >= r.y + r.h)
            return false;
        x = (gameX - r.x) * world.mapWidth / r.w, y = (gameY - r.y) * world.mapHeight / r.h;
        return true;
    };
    ViewerHooks();
    KeepHooks();
    const auto drawAgain = [this](bool mapAlone) {
        // The current hero is off the map while it is selected and drawn in the middle of the view, wherever that is.
        // For the viewer's own camera it stands on its cell, only while the picture is made.
        const int current = g.players[size_t(world.localPlayer)].currentHero;
        game::HeroState* const lifted = app.viewer.away && human && current >= 0 && !g.heroes[size_t(current)].isVisible
                                            ? &g.heroes[size_t(current)]
                                            : nullptr;
        std::optional<game::HeroState> hero;
        std::vector<game::TownState> towns;
        map::MapCell under{};
        size_t at = 0;
        if (lifted) {
            at = size_t(adv::AdvCellIndex(adv::MakePoint(lifted->x, lifted->y, lifted->z), world.mapWidth,
                                          world.mapHeight, g.map.map.body.size));
            hero = *lifted, towns = g.towns, under = g.map.map.body.cells[at];
            adv::ObscureCell(*lifted, *human->ContextWorld().sw);
        }
        SyncView();
        if (app.viewer.away) view.drawCursor = 0;
        RefreshWorld(world.localPlayer);
        ViewerArrows();
        // The shield lies there until the next human player's turn begins: updateRadar would take it off before the game does.
        const int shield = view.heroLogoShowing;
        if (mapAlone) {
            ui::advmap::CompleteDraw(view, world, false);
        } else if (window && app.wm->LookOverAnother()) {  // HD darkened the rest of the screen too, or put a shadow on it
            const auto repair = std::exchange(app.wm->beforeDrawWindow, nullptr);  // only a picture: the game does nothing here
            const int asleep = window->sleepCount;  // under a town: its lists and buttons do not draw themselves then
            for (int i = 0; i < asleep; ++i) window->SleepAllWidgets(false);
            ui::advmap::RedrawAdvScreen(view, world, advHost, app.data.playerPalette, false, false);
            window->DrawWindow(false, ui::advmap::kRolloverTextId, ui::advmap::kRolloverTextId);  // the chat's line has gone over it
            for (int i = 0; i < asleep; ++i) window->SleepAllWidgets(true);
            app.wm->beforeDrawWindow = repair;
        } else {
            if (!shield) ui::advmap::UpdateRadar(view, world, false, true, false, false, false);  // what is seen on it and where the view is
            // A computer's turn draws nothing by itself: a watched one that was gone to had no map at all.
            ui::advmap::CompleteDraw(view, world, bool(app.viewer.player));
        }
        if (shield && !mapAlone) {
            view.heroLogoShowing = 0;
            ui::advmap::ShowHeroesLogo(view, world);
            view.heroLogoShowing = shield;
        }
        if (lifted) *lifted = *hero, g.towns = towns, g.map.map.body.cells[at] = under;
        if (!app.viewer.keepWay || app.viewer.way.size() < 2) view.routeArray = route.data(), view.showRoute = app.viewer.noRoute ? 0 : session.adv.routeShown;
        // The windows over the adventure window (an open dialog) drawn again over the map.
        bool above = false;
        for (ui::Window* w = app.wm->headWindow; w; w = w->nextWindow) {
            if (above && !mapAlone) app.wm->LookAgain(*w);
            if (above) w->DrawWindow(false, -65535, 65535);
            if (w == window.get()) above = true;
        }
    };
    app.redrawMapView = [drawAgain] { drawAgain(false); };
    app.resizeOpen = [this] {
        if (!window || centredView || app.platform.output.deep != ui::Bitmap16::deep || app.wm->headWindow != window.get()) return false;
        for (const ui::Window* w = window->nextWindow; w; w = w->nextWindow)
            if (!w->StaysAtNewSize()) return false;
        RebuildScreen(true);  // (this function goes with the old screen's)
        return true;
    };
    app.redrawMapAlone = [drawAgain] { drawAgain(true); };
}

// What the replay viewer shows on a pause (app/replay/look.cpp): it looks at things past the adventure's own loop, so
// nothing of the turn's state moves.
void Game::ViewerHooks() {
    app.viewer.own = [this](int x, int y) {
        App::Viewer::Own own;
        const map::PlayerState& p = g.players[size_t(world.localPlayer)];
        const auto& towns = g.playerTowns[size_t(world.localPlayer)];
        const auto& m = hoverControl.mapRect;
        if (x >= m.x && y >= m.y && x < m.x + m.w && y < m.y + m.h) {
            const int cx = view.radarOrigin.x + (x - m.x) / ui::ScreenLayout::kTile,
                      cy = view.radarOrigin.y + (y - m.y) / ui::ScreenLayout::kTile, cz = view.radarOrigin.z;
            for (int i = 0; i < p.heroCount && i < int(p.heroes.size()); ++i) {
                const int id = p.heroes[size_t(i)];
                if (id < 0 || size_t(id) >= g.heroes.size()) continue;
                const game::HeroState& h = g.heroes[size_t(id)];
                if (h.x == cx && h.y == cy && h.z == cz) own.hero = id;
            }
            const int64_t at = adv::AdvCellIndex(adv::MakePoint(cx, cy, cz), world.mapWidth, world.mapHeight,
                                                 g.map.map.body.size);
            if (cx < 0 || cy < 0 || cx >= world.mapWidth || cy >= world.mapHeight || at < 0 ||
                at >= int64_t(g.map.map.body.cells.size()) || own.hero >= 0)
                return own;
            const map::MapCell& cell = g.map.map.body.cells[size_t(at)];
            constexpr int kTownObject = h3::content::Raw(h3::content::ObjectType::Town);
            if (cell.objectType == kTownObject && cell.setup < g.towns.size() &&
                g.towns[cell.setup].owner == world.localPlayer)
                own.town = int(cell.setup);
            return own;
        }
        if (!window) return own;
        const int id = window->FindWidget(x - window->x, y - window->y);
        const int hero = ui::Lists().HeroSlot(id), town = ui::Lists().TownSlot(id);
        own.listed = true;
        if (hero >= 0 && window->topHero + hero < p.heroCount) own.hero = p.heroes[size_t(window->topHero + hero)];
        if (town >= 0 && window->topTown + town < towns.count) own.town = towns.towns[size_t(window->topTown + town)];
        return own;
    };
    app.viewer.glance = [this](int x, int y) {
        const auto& m = hoverControl.mapRect;
        if (x < m.x || y < m.y || x >= m.x + m.w || y >= m.y + m.h) {
            const App::Viewer::Own own = app.viewer.own(x, y);
            if (own.hero >= 0) windowHost.HeroQuickView(own.hero, x, y, true);
            if (own.town >= 0) windowHost.TownQuickView(own.town, x, y, true);
            return;
        }
        const int vx = (x - m.x) / ui::ScreenLayout::kTile, vy = (y - m.y) / ui::ScreenLayout::kTile;
        const int cx = view.radarOrigin.x + vx, cy = view.radarOrigin.y + vy, cz = view.radarOrigin.z;
        if (cx < 0 || cy < 0 || cx >= world.mapWidth || cy >= world.mapHeight) return;
        const map::MapBody& body = g.map.map.body;
        const int64_t at = adv::AdvCellIndex(adv::MakePoint(cx, cy, cz), world.mapWidth, world.mapHeight, body.size);
        if (at < 0 || size_t(at) >= body.cells.size()) return;
        const map::MapCell& cell = body.cells[size_t(at)];
        const bool seen = app.viewer.wholeMap || (body.tileVision[size_t(at) * 2] & (1u << (world.localPlayer & 7)));
        const int px = vx * ui::ScreenLayout::kTile, py = vy * ui::ScreenLayout::kTile;
        const App::Viewer::Own own = app.viewer.own(x, y);  // the current hero may be off its cell
        using Type = h3::content::ObjectType;
        if (own.hero >= 0) return windowHost.HeroQuickView(own.hero, px, py, true);
        if (seen && cell.objectType == h3::content::Raw(Type::Hero))
            return windowHost.HeroQuickView(int(cell.setup), px, py, true);
        if (seen && cell.objectType == h3::content::Raw(Type::Town))
            return windowHost.TownQuickView(int(cell.setup), px, py, true);
        if (seen && cell.objectType == h3::content::Raw(Type::Monster)) {
            if (!ui::screens::MonsterQuickView(QuickViews(), cell, vx, vy)) app.Log("monsterQuickView not reproduced");
            return;
        }
        QuickInfo(vx, vy, cz);
    };
    app.viewer.select = [this](int hero, int town) {
        if (!human) return false;
        return hero >= 0 ? human->SelectHero(hero) == 0 : town >= 0 && human->SelectTown(town) == 0;
    };
    // Drawing only: the lists and the panel under them as if that hero were selected; -1: as it is.
    app.viewer.showHero = [this](int hero) {
        if (!window || suspended || st.currentPlayer != world.localPlayer) return;
        map::PlayerState& p = g.players[size_t(world.localPlayer)];
        const auto was = p.currentHero;
        if (hero >= 0 && size_t(hero) < g.heroes.size() && g.heroes[size_t(hero)].owner == world.localPlayer) p.currentHero = hero;
        RefreshWorld(world.localPlayer);
        window->UpdateHeroLocators(-1, true, false);
        ui::advmap::UpdBottomView(bv, *window, true, true, false);
        p.currentHero = was;
        RefreshWorld(world.localPlayer);
    };
    app.viewer.mobilize = [this] {
        if (!human) return;
        if (adv::MobilizeCurrHero(human->ContextWorld(), 0, false, false) == map::kNotReproduced) ReportFailure(human->failed());
        PullInput();
        SyncView();
    };
    // What philAI::doAI's first updBottomView and animateBottomView bring a moment later.
    app.viewer.showTurn = [this] {
        if (!window || human) return;
        RefreshWorld(world.localPlayer);
        ui::advmap::OverrideBottomView(bv, window->world, ui::advmap::BottomViewState::kDefault, -1);
        bv.type = ui::advmap::BottomViewState::kDefault;  // the one before may be a computer's as well, and would stay
        ui::advmap::UpdBottomView(bv, *window, true, true, true);
    };
    app.viewer.soundsHere = [this] {
        AdjustTerrainMusic();
        EnvironmentOrigin(view.radarOrigin.x + ui::Layout().viewCX, view.radarOrigin.y + ui::Layout().viewCY, view.radarOrigin.z, 1);
    };
    app.viewer.openTown = [this](int town) {
        TownScreen(town, true);
        AdjustTerrainMusic();
    };
    app.viewer.redrawAll = [this] { Redraw(); };
}

// The map as it waits for its player, kept and put back in a turn that has just been entered (app/replay/battle_back.cpp). The game's state is the caller's.
void Game::KeepHooks() {
    struct Kept {
        play::AiSession session;
        adv::AdvInputState input;
        std::vector<uint16_t> route;
        int32_t advCommand = 0, animCtr = 0;
        Point lastMapHover;
        int lastHoverX = 0, lastHoverY = 0;
        ui::advmap::BottomViewState bv;
        uint32_t lastTarget = 0;
        int topHero = 0, topTown = 0, sleepImage = 0, playSounds = 1;
        std::vector<std::pair<int, int>> buttons;  // id, status
        adv::EnvSounds envSounds;
        int viewCX = 0, viewCY = 0;  // of the screen it was seen on
        App::Music music;
    };
    static constexpr int kStatus = ui::kStDimmed | ui::kStActive | ui::kStDisabled;
    app.keepMap = [this]() -> std::shared_ptr<const void> {
        if (!window) return nullptr;
        auto k = std::make_shared<Kept>();
        k->session = session, k->input = input, k->route = route;
        k->advCommand = view.advCommand, k->animCtr = view.animCtr, k->lastMapHover = view.lastMapHover;
        k->lastHoverX = view.lastHoverX, k->lastHoverY = view.lastHoverY;
        k->bv = bv, k->lastTarget = lastTarget;
        k->topHero = window->topHero, k->topTown = window->topTown, k->sleepImage = aw.sleepImage;
        k->playSounds = app.playSounds;
        k->viewCX = ui::Layout().viewCX, k->viewCY = ui::Layout().viewCY;
        k->envSounds = envSounds;
        k->music = app.asked;
        for (const auto& [first, last] : {std::pair(ui::advmap::kKingdomOverviewId, ui::advmap::kEndTurnId), std::pair(ui::advmap::kViewWorldId, ui::advmap::kScenarioInfoId)})
            for (int id = first; id <= last; ++id)
                if (const ui::Widget* w = window->GetWidget(id)) k->buttons.push_back({id, w->status});
        return k;
    };
    app.putMap = [this](const void* kept) {
        const Kept& k = *static_cast<const Kept*>(kept);
        if (!window) return false;
        session = k.session, input = k.input, route = k.route;
        if (k.viewCX != ui::Layout().viewCX || k.viewCY != ui::Layout().viewCY) {  // another size by now: the same middle
            SyncView();
            const Point o = view.radarOrigin;
            session.adv.radarOrigin = input.radarOrigin = adv::MakePoint(o.x + k.viewCX - ui::Layout().viewCX, o.y + k.viewCY - ui::Layout().viewCY, o.z);
        }
        view.advCommand = k.advCommand, view.animCtr = k.animCtr, view.lastMapHover = k.lastMapHover;
        view.lastHoverX = k.lastHoverX, view.lastHoverY = k.lastHoverY;
        bv = k.bv, lastTarget = k.lastTarget;
        app.playSounds = k.playSounds;
        window->topHero = k.topHero, window->topTown = k.topTown;
        SyncView();
        RefreshWorld(world.localPlayer);
        window->UpdateHeroLocators(-1, true, false);
        window->UpdateTownLocators(-1, true, false);
        if (k.sleepImage >= 0) window->SetSleepImage(k.sleepImage);
        for (const auto& [id, status] : k.buttons)
            if (ui::Widget* w = window->GetWidget(id)) w->status = int16_t((w->status & ~kStatus) | (status & kStatus));
        window->SetElevationToggleImage(view.radarOrigin.z);
        window->UpdateResourceDisplay(true, false);
        if (!human) {  // a computer's turn begins
            app.SetNoDialogMenus(0);
            ui::advmap::ComputerScreen c = ComputerScreenWorld();
            ui::advmap::ShowComputerScreen(c);
        }
        ui::advmap::UpdBottomView(bv, *window, true, true, false);
        Redraw();
        if (app.soundHeld) {
            envSounds = k.envSounds;
        } else if (human) {
            AdjustTerrainMusic();
            EnvironmentOrigin(view.radarOrigin.x + ui::Layout().viewCX, view.radarOrigin.y + ui::Layout().viewCY, view.radarOrigin.z, 1);
        } else {
            const int32_t was = std::exchange(app.playSounds, 1);
            app.AskMusic(k.music);
            app.playSounds = was;
        }
        return true;
    };
}

// The game's loop was left from a window, a battle or another turn and is entered again on the same screen.
void Game::LeftForMap() {
    quitToMenu = leave = walking = walkEndPending = walkPointerHidden = testTeleporting = false;
    commandDepth = centredView = 0;
    selectAfter = -1;
    waitingLevel.reset();
    suspended = false;
    window->Awaken();
    StopWalkSound();
    view.animCtrPaused = 0;
    app.gameCommand = -1;
    app.playSounds = 1;
    app.colorCyclingEnabled = true;
    app.world.castleOpen = 0;
    app.world.lookOnly = app.lookOnly = false;
    app.wm->waitingForFadeIn = false;
    app.SetNoDialogMenus(1);
    app.ShowPointer(true);
}

// The viewer's way in the place of the route: showRoute's arrows (kRouteArrowFrames by the step in and the step out,
// +2; 1: the cross), all of them green.
void Game::ViewerArrows() {
    const std::vector<App::Viewer::Cell>& way = app.viewer.way;
    if (way.size() < 2) return;
    std::vector<uint16_t>& arrows = app.viewer.arrows;
    arrows.assign(size_t(g.map.header.HasUnderground() ? 2 : 1) * size_t(world.mapWidth) * size_t(world.mapHeight), 0);  // `route` is empty after a load
    const auto direction = [](const App::Viewer::Cell& a, const App::Viewer::Cell& b) {
        for (int d = 0; d < 8; ++d)
            if (adv::kDirections[size_t(d)].dx == b.x - a.x && adv::kDirections[size_t(d)].dy == b.y - a.y) return d;
        return -1;
    };
    for (size_t i = 1; i < way.size(); ++i) {
        const App::Viewer::Cell& c = way[i];
        const size_t at = (size_t(c.z) * size_t(world.mapHeight) + size_t(c.y)) * size_t(world.mapWidth) + size_t(c.x);
        if (c.x < 0 || c.y < 0 || c.z < 0 || c.x >= world.mapWidth || c.y >= world.mapHeight || at >= arrows.size())
            continue;
        const int in = direction(way[i - 1], c), out = i + 1 < way.size() ? direction(c, way[i + 1]) : -1;
        arrows[at] = in < 0 || out < 0 ? uint16_t(1) : uint16_t(ui::advmap::kRouteArrowFrames[out][in] + 2);
    }
    view.routeArray = arrows.data(), view.routeCount = arrows.size();
    view.showRoute = 1;
}

// The current hero is taken off its cell while it can walk. For `run` it stands there as demobilizeCurrHero puts it down for a save; nothing of
// the screen is touched and everything is as it was afterwards.
void Game::WithHeroOnCell(const std::function<void()>& run) {
    const int32_t player = st.currentPlayer;
    const int32_t id = player >= 0 && size_t(player) < g.players.size() ? g.players[size_t(player)].currentHero : -1;
    if (!human || id < 0 || size_t(id) >= g.heroes.size() || g.heroes[size_t(id)].isVisible) return run();
    h3::game::HeroState& hero = g.heroes[size_t(id)];
    h3::map::MapBody& body = g.map.map.body;
    const size_t at = (size_t(hero.z) * size_t(body.size) + size_t(hero.y)) * size_t(body.size) + size_t(hero.x);
    if (at >= body.cells.size()) return run();
    const h3::game::HeroState wasHero = hero;
    h3::map::MapCell& cell = body.cells[at];
    const auto wasSetup = cell.setup;
    const auto wasFlags = cell.flags;
    const auto wasType = cell.objectType;
    std::vector<int32_t> visitors;
    for (const auto& t : g.towns) visitors.push_back(t.visitingHero);
    adv::HeroContextWorld& world = human->ContextWorld();
    if (adv::ObscureCell(hero, *world.sw) == 0) hero.unk47 = uint8_t(world.adv->cursorDirection);
    run();
    hero = wasHero;
    cell.setup = wasSetup, cell.flags = wasFlags, cell.objectType = wasType;
    for (size_t i = 0; i < g.towns.size(); ++i) g.towns[i].visitingHero = visitors[i];
}

void Game::CloseScreen() {
    app.mapAnimCounter = nullptr;
    app.curHeroMobile = nullptr;
    app.withHeroOnCell = nullptr;
    app.redrawMapView = app.redrawMapAlone = nullptr;
    app.resizeOpen = nullptr;
    app.viewer.view = nullptr;
    app.viewer.setView = nullptr;
    app.viewer.look = nullptr;
    app.viewer.onRadar = nullptr;
    app.viewer.own = nullptr;
    app.viewer.glance = nullptr;
    app.viewer.select = nullptr;
    app.viewer.showHero = nullptr;
    app.viewer.mobilize = nullptr;
    app.viewer.openTown = nullptr;
    app.viewer.soundsHere = nullptr, app.viewer.showTurn = nullptr;
    app.viewer.redrawAll = nullptr;
    app.keepMap = nullptr, app.putMap = nullptr;
    app.wm->beforeDrawWindow = nullptr;
    app.bvMessage = nullptr;
    app.advReturnFields = nullptr;
    if (!window) return;
    // The bottom view's widgets leave the window while they are in its chain (removeWindow's close empties the chain
    // and ~BottomView would unlink them again).
    window->ClearBottomView();
    app.wm->RemoveWindow(window.get());
    window.reset();
}

// The adventure screen on a surface of another size or format (the graphics settings; not the original's), between two
// messages of advManager::main, with no other window open: the window closed, the surface made anew, the window opened
// again over the same middle of the map. No game state changes and nothing is drawn from the generator.
// atOnce: the replay viewer's, while the game waits for its player with windows, a town or a battle over the map: they stay as they are and are
// drawn again over it.
void Game::RebuildScreen(bool atOnce) {
    const Point middle = Point::Make(view.radarOrigin.x + ui::Layout().viewCX, view.radarOrigin.y + ui::Layout().viewCY,
                                     view.radarOrigin.z);
    const int topHero = window->topHero, topTown = window->topTown;
    const ui::Window* const was = window.get();
    ui::Window *const active = app.wm->activeWindow, *const last = app.wm->lastActive;
    const int priority = window->priority;
    const int asleep = window->sleepCount;  // under another window: awake its widgets keep and draw what they are
    for (int i = 0; i < asleep; ++i) window->SleepAllWidgets(false);
    // The buttons as they stand: which are dimmed depends on the selection, the turn and what was last done.
    constexpr int kKept = ui::kStDimmed | ui::kStActive | ui::kStDisabled;
    std::vector<std::pair<int, int>> buttons;  // id, status
    const auto keep = [&](int first, int last) {
        for (int id = first; id <= last; ++id)
            if (const ui::Widget* w = window->GetWidget(id)) buttons.push_back({id, w->status});
    };
    keep(ui::advmap::kKingdomOverviewId, ui::advmap::kEndTurnId);
    keep(ui::advmap::kViewWorldId, ui::advmap::kScenarioInfoId);
    const int sleepImage = aw.sleepImage;
    const auto* const hint = atOnce ? dynamic_cast<const ui::TextWidget*>(window->GetWidget(ui::advmap::kRolloverTextId)) : nullptr;
    const std::string hintText = hint ? hint->text : "";
    // A film in one of those windows (a battle's results, the tavern) stands still from here to the end: it draws only what changes, so a frame drawn
    // between the pictures taken here and put back below would be missing.
    struct FilmStands {
        App& app;
        explicit FilmStands(App& a) : app(a) { app.VideoPause(); }
        ~FilmStands() { app.VideoResume(); }
    } film{app};
    const auto pictures = atOnce ? app.wm->Pictures() : std::vector<ui::WindowManager::Picture>();
    CloseScreen();
    atOnce ? app.ResizeScreen() : app.RebuildScreen();
    RefreshWorld(world.localPlayer);
    PlaceHover();
    aw.lastHover = aw.elevationLevel = aw.sleepImage = -1;  // a new window shows none of them yet
    window = std::make_unique<AdvWindow>(aw);
    window->topHero = std::max(0, std::min(topHero, topHero + ui::AdvLists::kRows - ui::Lists().heroes));
    window->topTown = std::max(0, std::min(topTown, topTown + ui::AdvLists::kRows - ui::Lists().towns));
    app.wm->AddWindow(window.get(), atOnce ? priority : -1, false);
    if (atOnce) app.wm->Replaced(was, window.get(), active, last);
    window->SetElevationToggleImage(middle.z);
    if (sleepImage >= 0) window->SetSleepImage(sleepImage);
    for (const auto& [id, status] : buttons)
        if (ui::Widget* w = window->GetWidget(id)) w->status = int16_t((w->status & ~kKept) | (status & kKept));
    if (auto* const line = dynamic_cast<ui::TextWidget*>(window->GetWidget(ui::advmap::kRolloverTextId)); line && !hintText.empty()) line->SetText(hintText.c_str());
    CenterOn(middle.x, middle.y, middle.z);
    session.adv.radarOrigin = adv::MakePoint(view.radarOrigin.x, view.radarOrigin.y, view.radarOrigin.z);
    BindScreen();
    if (atOnce) {
        const auto repair = std::exchange(app.wm->beforeDrawWindow, nullptr);  // only a picture: the game does nothing here
        if (app.battleResized) app.battleResized();
        Redraw();
        window->DrawWindow(false, ui::advmap::kRolloverTextId, ui::advmap::kRolloverTextId);  // the chat's line has gone over it
        for (int i = 0; i < asleep; ++i) window->SleepAllWidgets(true);
        size_t at = 0;
        for (ui::Window* w = window->nextWindow; w; w = w->nextWindow, ++at) {
            app.wm->OpenAgain(*w);
            if (!app.drawBattleWindow || !app.drawBattleWindow(*w)) w->DrawWindow(false, -65535, 65535), app.wm->PutPicture(*w, pictures[at]);
        }
        app.wm->beforeDrawWindow = repair;
    } else {
        Redraw();
    }
    // The cell under the pointer is another one.
    session.adv.lastHoverX = view.lastHoverX = -1;
    app.wm->UpdateFull(0, 0, ui::Layout().w, ui::Layout().h);
}

// setInitialMapOrigin.
void Game::InitialOrigin() {
    ui::advmap::InitialOriginHost h;
    // advManager::mobilizeCurrHero(0, 0, 0) 0x4175e0: advManager::open's call (the turns' screens get the context
    // from doNewTurn).
    h.mobilizeCurrHero = [this] {
        if (!openContext) return;
        if (adv::MobilizeCurrHero(*openContext, 0, false, false) != 0)
            app.Log("setInitialMapOrigin: mobilizeCurrHero not reproduced");
        SyncView();  // the context moved the origin (one field, advManager::m_radarOrigin, in the original)
    };
    h.setElevationToggleImage = [this](int level) {
        if (window) window->SetElevationToggleImage(level);
    };
    h.switchAmbientMusic = [this](int music) { app.SoundSwitchAmbientMusic(music); };
    h.setEnvironmentOrigin = [this](Point c) { EnvironmentOrigin(c.x, c.y, c.z, 1); };
    // checkDimNextHeroBut GOG 0x419450 (setInitialMapOrigin's end): the next-hero button (11) dimmed unless the current
    // player is the local human with a mobile hero (L2B-B02: both arms; playerData::hasMobileHero GOG 0x4bab90 over
    // open's hero context).
    h.hasMobileHero = [this] {
        if (!openContext) return false;
        const std::optional<int32_t> next = adv::NextHero(*openContext, st.currentPlayer);
        if (!next) app.Log("setInitialMapOrigin: hasMobileHero's nextHero not reproduced");
        return next.value_or(-1) != -1;
    };
    h.nextHeroButton = [this](bool dim) {
        if (!window) return;
        if (dim) window->WidgetSetStatus(ui::advmap::kNextHeroId, ui::kStUpdate | ui::kStDimmed);
        else window->WidgetClearStatus(ui::advmap::kNextHeroId, ui::kStUpdate | ui::kStDimmed);
    };
    h.terrainMusic = terrainMusic.data();
    ui::advmap::InitialOriginState s;
    SyncView();
    if (!ui::advmap::SetInitialMapOrigin(view, world, h, s)) app.Log("setInitialMapOrigin not reproduced");
    // advManager::m_lastTerrain is one field: the context's (setHeroContext then switches the music only when the
    // ground changes; a stale value switched it again - parity P2, re/notes/parity-p2.md).
    session.adv.lastTerrain = s.lastTerrain;
    // setInitialMapOrigin's reseed(0, 0): m_seedingValid (+0x50) is the same field our turns' searches read (L1-03).
    session.adv.seeding.calculated = s.seedingValid;
    const Point o = view.radarOrigin;
    session.adv.radarOrigin = uint32_t(o.x & 0x3ff) | uint32_t(o.y & 0x3ff) << 16 | uint32_t(o.z & 0xf) << 26;
}

int Game::HumanScreen(int32_t player) {
    app.SetPhase("human " + std::to_string(player));
    ++humanTurns;
    leave = false;
    lastTarget = 0xffffffffu;
    play::HumanConfig config;
    config.showRoute = app.data.early.startup.prefs.config.showRoute != 0;
    config.moveReminder = app.data.early.startup.prefs.config.moveReminder != 0;
    play::HumanTurn ht(st, td, session, th, visitWindows.get(), config);
    ht.buildAllBuildings = &app.buildAllBuildings;
    human = &ht;
    app.appSpecificMenuCommand = [this](uint32_t id) { return MenuCommand(id); };
    app.testTeleport = [this, &ht](int hero, int x, int y, int z) {
        // The aid runs outside the game's loop (E2E_NetLobby's With, a frozen clock): no fizzle, whose frame delays
        // would wait for a clock that does not move there.
        testTeleporting = true;
        const int r = ht.TeleportForTest(hero, adv::MakePoint(x, y, z));
        testTeleporting = false;
        if (r != 0) return false;
        CenterOn(x, y, z);
        Redraw();
        return true;
    };
    // A test aid: playerDead's network arm for this machine's human (handleRemoteDeadPlayerExit(player, 0), as
    // checkEndGame's playerDead runs it once the player has nothing left).
    app.testPlayerDeadExit = [this](int32_t player) {
        if (data.victoryNet.remoteDeadPlayerExit) data.victoryNet.remoteDeadPlayerExit(player, 0);
    };
    // A test aid: the adventure control checkEndGame's VictoryContext sees in this turn (the turn data's copy).
    app.testVictoryControl = [this] { return data.adventureControl; };
    // The walk shown step by step (the original animates each step's frames: not ported) and its input poll: a key or
    // a mouse button stops it.
    ht.stepShown = [this] { WalkStep(); };
    ht.keyStepped = [this] { StopWalkSound(); };  // moveHero's stopCursor(1): the key's step is the last one
    ht.mapDrawn = [this] { MapDraw(); };
    // type_record_player_death::replay GOG 0x49bab0: normalDialog(text, 1, -1, -1, 10, player, -1, -1, -1, 5000, -1, 0),
    // the player's flag in a box that closes after 5 seconds.
    // game::playRecordedEvents' getEvent after each record: a key or a click stops the drawing (HD.SoD's replay: Esc).
    ht.replayInput = [this] {
        app.ProcessWindowsMessage();
        const ui::Message m = app.input->GetEvent();
        replayKey = m.id == ui::kMsgKeyDown ? int32_t(m.codeX) : 0;
        return int32_t(m.id);
    };
    ht.replayKey = [this] { return replayKey; };
    ht.replayDefeat = [this](int32_t player, const std::string& text) {
        app.RunNormalDialog(ui::screens::NormalDialogTimeOut(text, 1, 5000, -1, -1, 10, player, -1, -1, -1, -1, 0));
    };
    // advManager::heroLoses after the hero is gone: updateRadar(1, 1, 0, 0, 0) GOG 0x413790, then the adventure
    // window's updateHeroLocators(-1, 1, 1) GOG 0x4032e0 (the list redrawn and shown before a retreat's message).
    ht.radarShown = [this] {
        if (!window) return;
        SyncView();
        RefreshWorld(world.localPlayer);
        ui::advmap::UpdateRadar(view, world, true, true, false, false, false);
    };
    // advManager::heroLoses GOG 0x4ac930's first draw: completeDraw(0), updateScreen(0, 0) (the beaten hero still on
    // the map).
    ht.heroLosingShown = [this] { HeroLosingShown(); };
    ht.heroLostShown = [this] { HeroLostShown(); };
    ht.townLostShown = [this] { TownLostShown(); };
    ht.heroDeallocatedShown = [this] { HeroDeallocatedShown(); };
    // checkDimHero GOG 0x417c80's screen after a walk or a dig that left the current hero immobile:
    // updateHeroLocators(-1, 1, 1) and checkDimNextHeroBut (L2B-B02).
    // No map redraw (SyncView redraws the adventure screen): the original's checkDimHero draws only these.
    ht.heroDimmed = [this](adv::HeroContextWorld& hc) {
        if (!window) return;
        RefreshWorld(world.localPlayer);
        window->UpdateHeroLocators(-1, true, true);
        CheckDimNextHero(hc);
    };
    ht.digBottomView = [this] {
        if (window) ui::advmap::UpdBottomView(bv, *window, true, true, true);
    };
    ht.digMusic = [this] { AdjustTerrainMusic(); };
    ht.elevationImage = [this](int32_t level, bool redraw) { ElevationImage(level, redraw); };
    ht.heroContextShown = [this](int32_t hero, bool routeShown) { HeroContextShown(hero, routeShown); };
    ht.contextScreen = [this](int32_t hero, const adv::HeroContextWorld::ContextScreen& s) { ContextScreen(hero, s); };
    ht.eventSample = [this](const char* name) {  // advManager::eventSound's launchSample(name, -1, 3)
        app.SoundLaunchSample(name, -1, 3);
    };
    ht.resumeMusic = [this] {  // doEvent's `if (!m_mp3Playing) resumeStream()`
        if (!app.SoundMusicPlaying()) app.SoundResumeStream();
    };
    ht.environmentOrigin = [this](uint32_t c, int32_t reset) {
        EnvironmentOrigin(adv::PointX(c), adv::PointY(c), adv::PointZ(c), reset);
    };
    ht.terrainMusic = [this](int32_t terrain) { TerrainMusic(terrain); };
    ht.forceMouseMove = [this] { app.input->ForceMouseMove(); };
    // advManager::eraseAndFizzle GOG 0x49e170's first draw: completeDraw(0), updateScreen(0, 0) with
    // g_colorCyclingEnabled 0 and m_animCtrPaused 1 (restored after the fizzle in the original: nothing between them
    // reads either).
    ht.eraseDraw = [this] {
        const bool cycling = app.colorCyclingEnabled;
        const auto paused = view.animCtrPaused;
        app.colorCyclingEnabled = false;
        view.animCtrPaused = 1;
        MapDraw();
        view.animCtrPaused = paused;
        app.colorCyclingEnabled = cycling;
    };
    ht.eventShown = [this](int32_t hero) {
        if (!window) return;
        SyncView();
        RefreshWorld(world.localPlayer);
        ui::advmap::UpdateRadar(view, world, true, true, false, false, false);
        window->UpdateHeroLocators(-1, true, false);
        window->UpdateTownLocators(-1, true, false);
        window->UpdateQuestLogButton(true);
        window->UpdateSpellButton(hero);
        window->UpdateSleepButton(hero);
        ui::advmap::UpdBottomView(bv, *window, true, true, true);
        window->UpdateResourceDisplay(true, true);
    };
    // hero::giveResource's updateResourceDisplay(1, 1) (a visit's resources for the current player).
    ht.resourceDisplay = [this] {
        if (window) window->UpdateResourceDisplay(true, true);
    };
    // hero::useSpell GOG 0x4d92d0's m_advWindow->updateHeroLocator(-1, 1, 1) (the current hero's mana bar).
    ht.heroLocatorShown = [this] {
        if (window) window->UpdateHeroLocator(-1, true, true);
    };
    ht.fizzleDraw = [this] { FizzleDraw(); };
    ht.routeEnded = [this] { WalkEnded(); };
    ht.walkSample = [this] { WalkSound(); };  // doAdvCommand's memorySample of the hero's ground's step sample
    ht.battleWalk = [this](const std::vector<uint32_t>& way, bool flying) {
        SaveBeforeBattle([&](const adv::BattleSaverWorld& w) { battleSaver.WalkStarts(w, way, flying); });
    };
    ht.battleStep = [this](int32_t direction) {
        SaveBeforeBattle([&](const adv::BattleSaverWorld& w) { battleSaver.Step(w, direction); });
    };
    ht.battleEvent = [this] { SaveBeforeBattle([this](const adv::BattleSaverWorld& w) { battleSaver.Event(w); }); };
    ht.battleDoor = [this](uint32_t target) {
        SaveBeforeBattle([&](const adv::BattleSaverWorld& w) { battleSaver.DimensionDoor(w, target); });
    };
    ht.walkStarting = [this](bool routeDrawn) {
        if (routeDrawn) MapDraw();
        app.HidePointer();  // mouseManager::hidePointer: no pointer over the walk (ADV-F44)
        walkPointerHidden = true;
        app.input->Flush();
    };
    ht.sleepImage = [this](int image) {
        if (window) window->SetSleepImage(image);
    };
    ht.walkEnd = [this] { walkEndPending = true; };
    {
        adv::AdvStepWorld& sw = ht.StepWorld();
        sw.routeStepped = [this](uint32_t point) {
            // *advManager::getRouteArrayPtr GOG 0x41b010 (next) = 0.
            if (uint16_t* p = ui::advmap::RouteArrayPtr(route.data(), route.size(), world.mapWidth, world.mapHeight,
                                                        adv::PointX(point), adv::PointY(point), adv::PointZ(point)))
                *p = 0;
        };
        sw.animateMove = [this](int32_t direction, int32_t dx, int32_t dy) { AnimateMove(direction, dx, dy); };
        sw.environmentOrigin = [this](uint32_t c, int32_t reset) {
            EnvironmentOrigin(adv::PointX(c), adv::PointY(c), adv::PointZ(c), reset);
        };
        sw.radarUpdated = [this] {
            SyncView();
            ui::advmap::UpdateRadar(view, world, true, true, false, false, false);
        };
    }
    ht.interrupt = [this] {
        for (;;) {
            app.ProcessWindowsMessage();
            const ui::Message m = app.input->GetEvent();
            if (!m.id) return false;
            if (m.id == ui::kMsgKeyDown || m.id == ui::kMsgLeftDown || m.id == ui::kMsgRightDown) return true;
        }
    };
    RefreshWorld(player);
    // (No setInitialMapOrigin, setPointer or redraw here: the original sets the view and the pointer in
    // advManager::open and in doNewTurn for the local human - tt.newTurnScreen -, not again when the executive's loop
    // takes the turn. The extra calls switched the terrain's music, set the pointer twice and built the new turn's
    // bottom view once more (its newday.wav): parity P2, re/notes/parity-p2.md, findings X3 and F7.)
    AdvManager manager(*this);
    // The original runs the whole game in one executive::mainLoop (its inputManager::flush once, at the start): the
    // turns after the first go on in that loop, so the input queued between them - doNewTurn's setHeroContext
    // forceMouseMove, the click under the turn's messages - reaches advManager::main (parity P2 finding F18).
    if (app.viewer.player) app.viewer.player->MapBack();
    ui::screens::ExecutiveDialog(app.world, manager, humanTurns == 1);
    human = nullptr;
    app.appSpecificMenuCommand = nullptr;
    app.testTeleport = nullptr;
    app.testPlayerDeadExit = nullptr;
    app.testVictoryControl = nullptr;
    if (quitToMenu) return play::kStop;
    // The adventure manager's main terminates on g_gameOver: the game's loop ends with the turn.
    if (ht.GameOver()) return play::kStop;
    return 0;
}

// processHover (ported, h3/ui/advmap/adv_hover.h): the pointer's frame and the rollover line over the map. The search
// it reads is the one the context left (the hero's last seedTo).
void Game::SetupHover() {
    const game::GameDatabase& db = app.data.early.db;
    if (!ui::advmap::HoverTextsFrom(db.texts, hoverTexts)) app.Log("the hover texts are incomplete");
    hoverTexts.creatures = &db.creatures;
    hover.artifacts = &db.artifacts;
    hoverTexts.classes = &db.heroClasses;
    hoverTexts.spells = &db.spells;
    hoverTexts.skills = &db.secondarySkills;
    for (const game::CreatureBankSetup& b : db.creatureBanks) bankNames.push_back(b.name);
    hoverTexts.bankNames = &bankNames;
    if (app.newMapContext) questCtx.texts = app.newMapContext->questTexts;
    questCtx.artifacts = &db.artifacts;
    questCtx.creatures = &db.creatures;
    questCtx.heroes = &g.heroes;
    questCtx.monsterIds = &g.map.map.objects.monsterIds;
    questCtx.body = &g.map.map.body;
    questCtx.mapWidth = g.map.scenario.mapWidth;
    questCtx.mapHeight = g.map.scenario.mapHeight;
    if (questCtx.texts) {
        hoverTexts.questDescription = [this](const map::Quest& q) { return ui::advmap::QuestDescription(q, questCtx); };
        app.questLog.quests = &questCtx;
    }
    hoverTexts.seerName = [&db](const map::SeerHut& hut) { return ui::advmap::SeerName(hut, db.texts.seerHut.names); };
    app.questLog.seerNames = &db.texts.seerHut.names;
    app.questLog.moveView = [this](uint32_t origin) {
        PushInput();
        if (human && adv::DemobilizeCurrHero(human->ContextWorld(), false, false) == map::kNotReproduced)
            ReportFailure(human->failed());
        session.adv.radarOrigin = origin;
        PullInput();
        SyncView();
        ElevationImage(view.radarOrigin.z, false);
    };
    hover.texts = &hoverTexts;
    hover.drawRolloverText = [this](const std::string& text) {
        if (window) window->SetRolloverLine(text.c_str());
    };
    PlaceHover();
    hoverControl.objectTypes = &db.objectTypes;
    hoverHost.setPointer = [this](int f) { app.SetPointer(f, 1); };
    hoverHost.pointerFrame = [this] { return app.pointerFrame; };
    hoverHost.mouseCoords = [this](int& x, int& y) { app.MouseCoords(x, y); };
    hoverHost.seedTo = [this](Point p) {
        // advManager::seedTo on the turn's context (the input's fields are in it while processHover runs).
        if (human && adv::SeedTo(human->ContextWorld(), adv::MakePoint(p.x, p.y, p.z)) != 0) app.Log("seedTo not reproduced");
    };
    hoverHost.pathCell = [this](Point p) -> std::optional<ui::advmap::PathCellInfo> {
        const adv::SearchArray& sa = session.search;
        const size_t w = size_t(world.mapWidth), h = size_t(world.mapHeight);
        for (size_t layer = 0; layer < 2; ++layer) {
            const size_t at = ((layer + 2 * size_t(p.z)) * h + size_t(p.y)) * w + size_t(p.x);
            if (p.x < 0 || p.y < 0 || p.z < 0 || at >= sa.cells.size()) return std::nullopt;
            const adv::PathCell& c = sa.cells[at];
            if (c.flags & adv::kCellReached) return ui::advmap::PathCellInfo{true, c.cost};
        }
        return ui::advmap::PathCellInfo{false, 0};
    };
    hoverHost.clearPath = [] {};
    // SoD_SP's AdventureCoordinates with Alt held: seedTo 0x419400, then the search cell's cost.
    hover.movementCost = [this](Point p) -> std::optional<int32_t> {
        hoverHost.seedTo(p);
        const std::optional<ui::advmap::PathCellInfo> cell = hoverHost.pathCell(p);
        return cell && cell->visited ? std::optional<int32_t>(cell->cost) : std::nullopt;
    };
    // The control API's "look" methods ask what the pointer over a cell asks (app/control/access.h).
    access.origin = [this](int& x, int& y, int& z) {
        SyncView();
        x = view.radarOrigin.x, y = view.radarOrigin.y, z = view.radarOrigin.z;
    };
    access.window = [this]() -> const ui::Window* { return window.get(); };
    access.seek = [this](int x, int y, int z) {
        PushInput();
        hoverHost.seedTo(Point::Make(x, y, z));
        PullInput();
        return true;
    };
    access.search = &session.search;
    access.questText = [this](const map::Quest& q) {
        return questCtx.texts ? ui::advmap::QuestDescription(q, questCtx).value_or("") : std::string();
    };
    access.objectName = [this](int type) -> const char* {
        constexpr int kObjectNames = 232;  // HoverTexts::objectNames
        return hoverTexts.objectNames && type >= 0 && type < kObjectNames ? hoverTexts.objectNames[type] : nullptr;
    };
    app.adventureAccess = &access;
    hoverHost.windowHover = [this](int x, int y) {
        if (window) window->ProcessHover(x, y);
    };
}

void Game::AdvSuspended() {
    suspended = true;
    if (window) window->SleepAllWidgets(true);  // m_advWindow->sleepAllWidgets(1)
    view.heroLogoShowing = 0;
}

// redrawAdvScreen(1, 0), kbChangeMenu(g_dfltMenu) GOG 0x4f8180, forceNewHover, overrideBottomView(BOTTOM_VIEW_DEFAULT,
// -1) and fadeScreen(0, 4, 0) when the window manager waits for a fade in.
void Game::AdvRestored() {
    suspended = false;
    if (!window) {
        Redraw();
        if (app.wm->waitingForFadeIn) app.wm->FadeScreen(0, 4, false);
        return;
    }
    window->SleepAllWidgets(false);
    if (const std::optional<int32_t> level = std::exchange(waitingLevel, std::nullopt))
        window->SetElevationToggleImage(*level);
    Redraw();
    app.KbChangeMenu(app.menuBar.defaultMenu);
    // advManager::forceNewHover GOG 0x419570: only for the local human's turn (g_currentPlayer->isLocalHuman); a
    // computer's or remote player's battle leaves the hover state alone.
    const int32_t cp = st.currentPlayer;
    if (cp >= 0 && cp < map::kPlayerCount && app.world.LocalHuman(cp)) {
        session.adv.lastHoverX = -1;
        view.lastHoverX = -1;
        int mx = 0, my = 0;
        app.MouseCoords(mx, my);
        Hover(mx, my);
    }
    ui::advmap::OverrideBottomView(bv, window->world, ui::advmap::BottomViewState::kDefault, -1);
    if (app.wm->waitingForFadeIn) app.wm->FadeScreen(0, 4, false);
}

void Game::Hover(int mx, int my) {
    if (!window) return;
    PrepareHover();
    if (!ui::advmap::ProcessHover(view, world, hover, hoverControl, hoverHost, mx, my) && !hoverRefused) {
        hoverRefused = true;
        app.Log("processHover not reproduced (once)");
    }
}

// SoD_SP's processKeyPress hook 0x4089dc (handler 0x10006250) on Alt alone: the hovered cell's text again, now with
// the movement cost (AdventureCoordinates).
void Game::HoverTextAgain() {
    if (!window) return;
    PrepareHover();
    const Point at = view.lastMapHover;
    if (const map::MapCell* cell = HoverCell())
        ui::advmap::SetRolloverText(world, hover, *cell, at.x, at.y, at);
}

void Game::PrepareHover() {
    hover.altHeld = (app.CurrentQualifiers() & ui::kModAlt) != 0;
    hover.netLocalGamePos = st.currentPlayer;
    hover.curWatchPlayer = session.curWatchPlayer;
    // setRolloverText's first test reads m_advWindow->m_chatEdit->m_hasFocus: while the chat line (Tab) is typed, the
    // map hover leaves the rollover bar (the edit lies over it at y 556) alone.
    hover.chatHasFocus = window->chatEdit && window->chatEdit->hasFocus;
    hoverControl.curPlayerBit = uint8_t(1u << (st.currentPlayer & 7));
    for (int p = 0; p < 8; ++p) hoverControl.localHuman[size_t(p)] = g.players[size_t(p)].human && app.world.playerIsLocal[size_t(p)];
    SyncView();
}

int AppVisitWindows::TownScreen(int32_t town) { return game.TownScreen(town); }
void AppVisitWindows::Redraw() { game.Redraw(); }

namespace {
// The puzzle map's window is an 800x600 one: on the centred canvas. With HD's pictures it stands on the view's cells,
// and the view is drawn as it is (PuzzleDraw).
class PuzzleView {
public:
    explicit PuzzleView(Game& g) : game_(g) {
        game_.centredView += Centred();
    }
    ~PuzzleView() {
        game_.centredView -= Centred();
        game_.RefreshWorld(game_.world.localPlayer);
    }
    PuzzleView(const PuzzleView&) = delete;
    PuzzleView& operator=(const PuzzleView&) = delete;

private:
    int Centred() const { return game_.app.ui.hd ? 0 : 1; }
    Game& game_;
};
}  // namespace

void AppVisitWindows::Gems() {
    const PuzzleView view(game);
    game.RefreshWorld(game.world.localPlayer);
    ui::advmap::DrawAdventureMapGems(game.world);
}

// viewPuzzle's board: the view's state as completeDraw reads it, then the puzzle's terrain and the grail's mark.
void AppVisitWindows::PuzzleBoard(int x, int y, int z) {
    game.SyncView();
    const PuzzleView view(game);
    game.RefreshWorld(game.world.localPlayer);
    ui::advmap::PuzzleDraw(game.view, game.world, x, y, z, game.g.grail.x, game.g.grail.y);
}

// town::view's window: townManager over the executive (its purchases and commands are h3/town's through the
// contexts). HumanTurn::ViewTown has recorded the visit.
int Game::TownScreen(int32_t town, bool look) {
    if (!human || town < 0 || size_t(town) >= g.towns.size()) return 0;
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    town::ServicesWorld services = human->Services(oc, hw);
    town::RecruitWorld rw;
    rw.game = &g;
    rw.creatures = &app.data.early.db.creatures;
    rw.tables = &app.data.heroTables;
    rw.localPlayer = services.localPlayer;
    rw.currentPlayer = st.currentPlayer;
    rw.watchPlayer = app.world.watchPlayer;
    rw.artifacts = &oc;
    rw.rng = &g.rng;
    town::MarketWorld mw;
    mw.game = &g;
    mw.currentPlayer = st.currentPlayer;
    mw.localPlayer = services.localPlayer;
    mw.tables = &app.data.heroTables;
    mw.artifacts = &oc;
    mw.localGamePos = app.lobby.localGamePos;  // g_localGamePos
    if (Net(app).RemoteOn()) {  // the give window's gift to a remote human (CGiftMsg)
        NetSession& net = Net(app);
        mw.remoteOn = true;
        mw.mpProtocol = app.lobby.netProtocol;
        mw.transmit = [&net](const std::vector<uint8_t>& m, int32_t toWho) {
            net.Transmit(reinterpret_cast<const h3::net::NetMsg*>(m.data()), toWho, false, true);
        };
    }
    ui::screens::TownScreenWorld tw;
    tw.buildAllBuildings = app.buildAllBuildings != 0;
    tw.recruit = &rw;
    tw.services = &services;
    tw.market = &mw;
    tw.marketState = &visitWindows->MarketState();
    tw.artifacts = &oc;
    // Block B5, HD's pack ExchangeHeroesCastle: advManager::heroSwap over the town (the pack's LoHook 0x4aac1b leaves
    // out its redrawAdvScreen): the trade request to another human's hero, then the window.
    tw.heroSwap = [this](int garrisonHero, int visitingHero) {
        std::vector<uint8_t> trade;
        int32_t toWho = -1;
        if (adv::TradeRequest(g, garrisonHero, visitingHero, Net(app).RemoteOn(), app.world.LocalHuman(app.world.currentPlayer),
                              trade, toWho))
            Net(app).Transmit(reinterpret_cast<h3::net::NetMsg*>(trade.data()), toWho, true, true);
        ui::screens::RunHeroSwap(app.world, visitWindows->HeroState(), garrisonHero, visitingHero,
                                 visitWindows->SplitArmyMode());
    };
    tw.exchangeButton = true;
    app.world.townToView = town;
    app.world.refused = false;
    // A look: as in a network game while another player's turn goes on. The recruit windows' and the screens' own tests
    // of whose turn it is leave every window open and every change out.
    if (look) {
        for (int p = 0; p < map::kPlayerCount; ++p)
            if (!g.players[size_t(p)].human) app.world.currentPlayer = p;
        rw.localPlayer = -1;
        app.world.lookOnly = app.lookOnly = true;
    }
    // town::applySpecialBuildingEffect's messages for the local human (the screen's open, the heroes' moves, the
    // tavern, a new building).
    services.buy->effectMessage = [this](int32_t owner, int32_t text, int32_t pictureType, int32_t pictureExtra) {
        if (owner < 0 || owner >= 8 || !app.world.LocalHuman(owner)) return;
        ui::screens::NormalDialogArgs a;
        a.text = app.world.General(text);
        a.res1 = pictureType;
        a.extra1 = pictureExtra;
        app.NormalDialog(a);
    };
    // town::view's executive::callManager (GOG 0x5be25b, MC-Q8-2): the adventure manager suspended around the screen.
    AdvSuspended();
    {
        ui::screens::TownManager m(app.world, tw);
        struct Track {  // g_townManager while the screen exists (gameUnsaved GOG 0x4f4310)
            App& app;
            Track(App& a, const int* status) : app(a) { app.townManagerStatus = status; }
            ~Track() { app.townManagerStatus = nullptr; }
        } track(app, &m.status);
        ui::screens::ExecutiveDialog(app.world, m);
    }
    if (look) app.world.lookOnly = app.lookOnly = false, app.world.currentPlayer = st.currentPlayer;
    services.buy->effectMessage = nullptr;
    app.world.castleOpen = 0;
    if (app.world.refused) app.Log("the town screen met what is not reproduced (line " + std::to_string(app.world.refusedAt) + ")");
    // executive::callManager GOG 0x4b0c70 back to the adventure manager (MC-Q8-2: the whole return, as after a battle):
    // redrawAdvScreen, the menu, forceNewHover, the default bottom view, then fadeScreen(0, 4, 0) when the window
    // manager waits for a fade in (townManager's close faded out with expectFadeIn: without it the pointer stayed
    // hidden on the adventure screen).
    AdvRestored();
    // town::view's end: the hero in the gates of the town left (the screen's lists may have changed the town) becomes
    // the current one, whatever was selected before; SoD_SP counts its movement again there.
    const int32_t left = app.world.townToView;
    const bool older = app.viewer.townEndOnce && app.viewer.townEndOnce();
    if (!older && left >= 0 && size_t(left) < g.towns.size() && human->TownClose(left) != 0) return map::kNotReproduced;
    return 0;
}

// The kingdom overview (ui::screens::RunOverview: game::overview) over the local player's heroes and towns; its recruit dialogs pay from the current player. advManager::demobilizeCurrHero(0, 1) is the context's;
// trimLoopingSounds(4) (adv::TrimLoopingSounds) is the overview's call. action 2: a town's portrait (the caller views the town).
void Game::Overview(int32_t& action, int32_t& town) {
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    if (!human) {
        action = -1;
        town = -1;
        return;
    }
    town::ServicesWorld services = human->Services(oc, hw);
    town::RecruitWorld rw;
    rw.game = &g;
    rw.creatures = &app.data.early.db.creatures;
    rw.tables = &app.data.heroTables;
    rw.localPlayer = services.localPlayer;
    rw.currentPlayer = st.currentPlayer;
    rw.watchPlayer = app.world.watchPlayer;
    rw.artifacts = &oc;
    rw.rng = &g.rng;
    ui::screens::OverviewWorld ow;
    ow.screens = &app.world;
    ow.recruit = &rw;
    ow.state = &overview;
    ow.dwellingTypeRows = &td.dwellingTypeRows;
    ow.trimLoopingSounds = [this](int max) { TrimSounds(max); };
    ow.demobilizeCurrHero = [this] {
        const int r = adv::DemobilizeCurrHero(human->ContextWorld(), false, true);
        if (r != 0) app.Log("demobilizeCurrHero not reproduced");
    };
    app.world.refused = false;
    ui::screens::RunOverview(ow);
    if (app.world.refused)
        app.Log("the kingdom overview met what is not reproduced (line " + std::to_string(app.world.refusedAt) + ")");
    action = overview.returnAction;
    town = overview.returnExtra;
    // (No redraw here: game::overview ends with the window gone; the KINGDOM_OVERVIEW arm's redrawAdvScreen(1, 0)
    // follows. A second redraw built the new turn's bottom view again: parity P2 finding F13.)
}

// heroView's window (RunHeroView: the hero screen); the adventure map's part is the context's.
bool Game::HeroScreen(int32_t hero) {
    app.world.refused = false;
    ui::screens::RunHeroView(app.world, heroScreen, hero, 0, false);
    if (app.world.refused) app.Log("the hero screen met what is not reproduced (line " + std::to_string(app.world.refusedAt) + ")");
    const bool dismissed = app.wm->dialogReturn == ui::screens::kHeroViewDismissReturn;
    Redraw();
    return dismissed;
}

int Game::Run() {
    if (td.remoteOn && app.loadedGame) {
        // A network game came as a save (the lobby's onGameTransmitInitMsg / advManager::loadRemote): game::load keeps
        // g_curWatchPlayer in a network game - this machine's seat (g_localGamePos) is watched.
        session.visibilityBit = uint16_t(1u << (td.localGamePos & 7));
        session.curWatchPlayer = td.localGamePos;
    } else if (app.loadedGame) {
        // A saved game goes on with its current player (oldmain: g_runStartEventsOnEntry 0, no setupFirstPlayer).
        session.visibilityBit = uint16_t(1u << (st.currentPlayer & 7));
        session.curWatchPlayer = st.currentPlayer;
    } else if (!play::SetupFirstPlayer(st, td, session, td.remoteOn ? &Net(app).st.playerTurn : nullptr)) {
        Message(h3::content::CoreGameText("game.noHumanPlayer"));
        return 0;
    }
    if (std::getenv("H3_GAME_TEST_SPELLS")) {
        // A test aid of the script runs (not the game's): the human players' heroes get a spell book, the ten adventure
        // spells, expert magic schools and 999 spell points, so that the spells' windows can be reached.
        for (int32_t p = 0; p < map::kPlayerCount; ++p) {
            if (!g.players[size_t(p)].human) continue;
            for (int k = 0; k < g.players[size_t(p)].heroCount && k < 8; ++k) {
                const int32_t id = g.players[size_t(p)].heroes[size_t(k)];
                if (id < 0 || size_t(id) >= g.heroes.size()) continue;
                game::HeroState& h = g.heroes[size_t(id)];
                h.bodyArtifacts[17] = {0, -1};
                for (int s = 0; s <= adv::kSpellTownPortal; ++s) h.learnedSpells[s] = h.availableSpells[s] = 1;
                for (int s = 14; s <= 17; ++s) h.secSkill[s] = 3;
                h.spellPoints = 999;
            }
        }
        app.Log("test: the human heroes got the adventure spells");
    }
    // The visit windows over the screens (the recruit dialogs, the markets, ...).
    heroWorld = map::HeroWorldOf(g, false);
    ownedArtifacts.tables = &app.data.heroTables;
    ownedArtifacts.world = &heroWorld;
    ownedArtifacts.players = &g.players;
    ownedArtifacts.header = &g.map.header;
    ownedArtifacts.isDead = &g.isDead;
    ownedArtifacts.activePlayerSet = true;
    ownedArtifacts.currentPlayer = st.currentPlayer;
    ownedArtifacts.localPlayer = st.currentPlayer;
    ownedArtifacts.askAssembly = [this](int32_t) { return Message("Assemble?", ui::kMbYesNo) == ui::kReturnAccept; };
    ownedArtifacts.checkArtifactWin = [] { return 0; };
    town::RecruitWorld rw;
    rw.game = &g;
    rw.creatures = &app.data.early.db.creatures;
    rw.tables = &app.data.heroTables;
    rw.localPlayer = st.currentPlayer;
    rw.currentPlayer = st.currentPlayer;
    rw.watchPlayer = app.world.watchPlayer;
    rw.artifacts = &ownedArtifacts;
    rw.rng = &g.rng;
    town::MarketWorld mw;
    mw.game = &g;
    mw.currentPlayer = st.currentPlayer;
    mw.localPlayer = st.currentPlayer;
    mw.tables = &app.data.heroTables;
    mw.artifacts = &ownedArtifacts;
    mw.localGamePos = app.lobby.localGamePos;  // g_localGamePos
    if (Net(app).RemoteOn()) {  // the give window's gift to a remote human (CGiftMsg)
        NetSession& net = Net(app);
        mw.remoteOn = true;
        mw.mpProtocol = app.lobby.netProtocol;
        mw.transmit = [&net](const std::vector<uint8_t>& m, int32_t toWho) {
            net.Transmit(reinterpret_cast<const h3::net::NetMsg*>(m.data()), toWho, false, true);
        };
    }
    visitWindows = std::make_unique<AppVisitWindows>(*this, app.world, rw, mw);
    visitWindows->SetPuzzleTables(&app.data.puzzles);

    dc.currentPlayer = st.currentPlayer;
    SetupHover();
    {
        // advManager::open 0x406fd0 (oldmain adds the adventure manager to the executive): setInitialMapOrigin's
        // mobilizeCurrHero(0, 0, 0) for a local human without a current town, and at its end
        // setHeroContext(g_currentPlayer->m_heroes[0], 0, 0, 1) (g_currentPlayer: the local player).
        play::HumanConfig config;
        std::unique_ptr<play::HumanTurn> opening;
        const bool localTurn = !td.remoteOn || app.world.playerIsLocal[size_t(st.currentPlayer)];
        // ADV-F12: open's closing setHeroContext runs for whatever player g_currentPlayer is (players[g_netLocalGamePos]:
        // a hot seat's save loaded on a computer's turn opens on that computer's seat): its current hero set to
        // m_heroes[0], m_curHeroMobile 1 and the hero's cell restored (taken off the map until the computer's turn
        // moves it), the radar origin moved unless the computers are blacked out. Only the local human's open also
        // gives setInitialMapOrigin its context (mobilizeCurrHero, the next-hero button). A network game opened on
        // another seat's turn (g_netLocalGamePos the local seat, not the current one) is not modelled here.
        const bool humanOpen = g.players[size_t(st.currentPlayer)].human && localTurn;
        if (humanOpen || !td.remoteOn) {
            opening = std::make_unique<play::HumanTurn>(st, td, session, th, visitWindows.get(), config);
            opening->buildAllBuildings = &app.buildAllBuildings;
            // The contexts' sound calls: setHeroContext's setEnvironmentOrigin(getMapCenter(), 1) (setInitialMapOrigin's
            // mobilizeCurrHero, then open's own setHeroContext) and its switchAmbientMusic with drawChanges.
            opening->environmentOrigin = [this](uint32_t c, int32_t reset) {
                EnvironmentOrigin(adv::PointX(c), adv::PointY(c), adv::PointZ(c), reset);
            };
            opening->terrainMusic = [this](int32_t terrain) { TerrainMusic(terrain); };
            // open's setHeroContext(m_heroes[0], 0, 0, 1) draws its screen (the locators, the route and its button,
            // the bottom view, the radar and the map).
            opening->heroContextShown = [this](int32_t hero, bool routeShown) { HeroContextShown(hero, routeShown); };
            opening->contextScreen = [this](int32_t hero, const adv::HeroContextWorld::ContextScreen& s) {
                ContextScreen(hero, s);
            };
            // ADV-F43: its setElevationToggleImage(z) and redrawAdvScreen(0, 0) when the hero is seen on another level
            // (the redraw's updBottomView makes open's BOTTOM_VIEW_1 view, newday.wav before the terrain's music).
            opening->elevationImage = [this](int32_t level, bool redraw) { ElevationImage(level, redraw); };
            if (humanOpen) openContext = &opening->ContextWorld();
        }
        OpenScreen(ScreenPlayer());
        if (opening) {
            adv::HeroContextWorld& context = opening->ContextWorld();
            const int32_t first = g.players[size_t(st.currentPlayer)].heroes[0];
            if (first != -1 && adv::SetHeroContext(context, first, 0, false, true) != 0)
                app.Log("advManager::open: setHeroContext not reproduced");
            // A recording's computer turn begins next (App::startTurnOf): the human's hero stands on its cell there.
            if (app.startTurnOf >= 0 && adv::DemobilizeCurrHero(context, false, false) != 0)
                app.Log("the start of a computer's turn: demobilizeCurrHero not reproduced");
            // The human's own turn begins with the hero chosen before already taken off its cell (nextPlayer).
            if (app.startTurnOf >= 0 && g.players[size_t(app.startTurnOf)].human) {
                const int32_t chosen = app.startTurnSelected[size_t(app.startTurnOf)].first;
                if (chosen != -1 && adv::SetHeroContext(context, chosen, 0, false, true) != 0)
                    app.Log("the start of a player's turn: setHeroContext not reproduced");
            }
            session.visibilityBit = context.visibilityBit;
        }
        openContext = nullptr;
    }
    app.UnloadProgressBar();  // runGame's unloadProgressBar GOG 0x4ed450, once the manager is added (open returned)
    // oldmain's runGame in a network game: computeAdvNetControl GOG 0x41a660, then (the adventure manager added)
    // waitForReadyToPlayMsg GOG 0x554f10, the local player's quick combat and CCombatTypeMsg to every player. A game
    // received during play (advManager::loadRemote) skips them: it starts the local player's turn below.
    NetSession* net = td.remoteOn ? &Net(app) : nullptr;
    const bool dropResumed = net && app.netDrop.pending;
    const bool resumed = net && (app.netResume.pending || dropResumed);
    if (net) {
        // The session's chat lines into the adventure chat, as g_chatMan takes them in the original (they were only
        // logged). The lines arrive formatted: '%' is escaped for the chat's own format pass.
        auto escaped = [](const std::string& t) {
            std::string e;
            for (const char c : t) e += c == '%' ? std::string("%%") : std::string(1, c);
            return e;
        };
        net->adventure.chatSystemMsg = [this, escaped](const std::string& t) {
            chat.SystemMsg(escaped(t).c_str(), {}, chatHost);
        };
        net->adventure.chatPlayerDropMsg = [this, escaped](const std::string& t) {
            chat.PlayerDropMsg(escaped(t).c_str(), {}, chatHost);
        };
        net->adventure.receiveChat = [this](const char* text, int32_t from) {
            const GameData& d = app.data;
            game::VictoryContext vc;
            vc.general = &d.general;
            vc.playerColors = td.playerColors;
            vc.emptyPlayerName = td.emptyPlayerName;
            vc.mpProtocol = app.lobby.netProtocol;
            vc.localGamePos = app.lobby.localGamePos;
            adv::OwnershipContext own;
            own.localPlayer = app.lobby.netLocalGamePos;
            vc.own = &own;
            ui::advmap::ChatWorld w;
            w.chat = &chat;
            w.host = &chatHost;
            w.playerName = [&](int p) { return game::GetPlayerName(g, p, vc); };
            ui::advmap::ReceiveChat(w, text, from);
        };
        net->adventure.saveGame = [this](const char* file) { app.WriteSavedGame(file, false, false, false, true); };
        net->adventure.saveTurnBegin = [this] {
            if (app.WriteSavedGame("TURN_BEGIN", true, true, true, false)) h3::mod::NoteChange("HD+: the turn's save in a network game");
        };
        // SavedGameHeader's m_currentPlayer is g_netLocalGamePos (game.cpp:2689): transmitSaveGame's save writes the
        // session's (handleRemoteDeadPlayerExit moved it to the next human; the turn's transfer synced it first).
        net->adventure.swapCurrentPlayer = [this](int32_t player) {
            const int32_t old = st.currentPlayer;
            st.currentPlayer = player;
            return old;
        };
        // game::loadGame: loadRemote's file was loaded before the screen opened. onPlayerDropUpdateMsg's (the session's
        // sc file, else its rc file) is loaded once the screen ends (deferDropReload): false for a file that is not
        // there (the original's loadGame fails, and the handler tries the next one or goes on with the game as is).
        net->adventure.loadGame = [this](const char* file, int32_t, int32_t) {
            if (inLoadRemote) return true;
            const std::string path = Net(app).DataGamePath(file);
            std::error_code ec;
            if (!std::filesystem::is_regular_file(path, ec)) return false;
            app.netDrop.file = path;
            return true;
        };
        net->adventure.deferDropReload = [this](uint32_t dpid) {
            if (app.netDrop.file.empty()) return false;
            app.netDrop.pending = true;
            app.netDrop.dpid = dpid;
            return true;
        };
        net->adventure.redraw = [this] {
            if (window) Redraw();
        };
        // processMapChangeNew's completeDraw(0) GOG 0x40f870 (with g_remoteOn its popup gate: a box open on this
        // machine - the handler in popup mode - leaves the map under it) and updateScreen(0, 0) GOG 0x40f270
        // (GF-NETSTUB-7).
        net->adventure.completeDraw = [this](bool force) {
            if (!window) return;
            SyncView();
            RefreshWorld(world.localPlayer);
            RouteArrows();
            view.cursorDrawn = 1;
            ui::advmap::CompleteDraw(view, world, force);
            ++(view.cursorDrawn == 0 ? app.netMapDraws : app.netMapDrawsBlocked);
        };
        net->adventure.updateScreen = [this] {
            if (window) AdvUpdateScreen();
        };
        net->adventure.updateRadar = [this] {  // advManager::updateRadar(1, 1, 0, 0, 0) GOG 0x413790
            if (!window) return;
            SyncView();
            RefreshWorld(world.localPlayer);
            ui::advmap::UpdateRadar(view, world, true, true, false, false, false);
        };
        net->adventure.computeControl = [this] { ComputeAdvNetControl(); };
        net->adventure.startAiTheme = [this] { play::StartLocalTurnAiTheme(g); };
        net->adventure.doNetCombat = [this](h3::net::NetMsg* msg) { NetCombat(msg); };
        // CLevelPickWaitDlg writes the winner's skills into the hero's record: a scratch record here (the three
        // fields go into the game's hero after the wait).
        // handleTradeRequestMsg's m_heroes[id] = the trader's record (hero::operator=: every field; the biography, a
        // VC6 std::string whose pointer is the sender's, stays this machine's). The id comes from the message: the
        // original writes past m_heroes for one outside it (refused here).
        net->adventure.copyHero = [this](int32_t hero, const uint8_t* record) {
            if (hero < 0 || size_t(hero) >= g.heroes.size() || !record) {
                app.Log("net: copyHero not reproduced (a hero past m_heroes: " + std::to_string(hero) + ")");
                return;
            }
            game::HeroFromBytes(record, g.heroes[size_t(hero)]);
        };
        // handleTradeRequestMsg's advManager::heroSwap(left, right) GOG 0x4aadf0 (GF-NETSTUB-10): this machine's
        // swap window, the passive side (swapManager::open puts its CSwapMgrNetMsgHandler in as the session's; the
        // trader's RS_TRADE_REQUEST_DONE or this side's exit closes it), then redrawAdvScreen.
        net->adventure.heroSwap = [this](int32_t left, int32_t right) {
            if (!visitWindows) return app.Log("net: heroSwap without the adventure's windows");
            ++app.netSwapsOpened;
            if (visitWindows->HeroSwap(left, right) == map::kNotReproduced) {
                app.Log("net: heroSwap not reproduced (heroes " + std::to_string(left) + ", " + std::to_string(right) + ")");
                ReportFailure("heroSwap");
            }
            ++app.netSwapsClosed;
            if (window) Redraw();
        };
        // handleRemoteDeadPlayerExit (the local player died with another human left; BT-Q8-10): the next human's
        // heroes, recruits and garrison heroes get m_maxMovePoints = m_movePoints = hero::getMobility() GOG 0x4e4d90
        // (getMobility(in a boat)), a garrison hero also m_isSleeping 0, in the game's own heroes. The ids come from
        // the player's lists: one outside m_heroes / m_towns is not reproduced (the original reads past the arrays).
        net->adventure.heroMobility = [this](int32_t hero) -> int32_t {
            if (hero < 0 || size_t(hero) >= g.heroes.size()) {
                app.Log("net: hero::getMobility not reproduced (a hero past m_heroes: " + std::to_string(hero) + ")");
                ReportFailure("hero::getMobility");
                return 0;
            }
            const std::optional<int32_t> m =
                game::CalcMaxMovement(g.heroes[size_t(hero)], app.data.heroTables, map::HeroWorldOf(g, false));
            if (!m) {
                ReportFailure("hero::getMobility");
                return 0;
            }
            return *m;
        };
        net->adventure.resetHeroMobility = [this](int32_t hero, bool wake) {
            if (hero < 0 || size_t(hero) >= g.heroes.size()) {
                app.Log("net: hero::getMobility not reproduced (a hero past m_heroes: " + std::to_string(hero) + ")");
                ReportFailure("hero::getMobility");
                return;
            }
            game::HeroState& h = g.heroes[size_t(hero)];
            const std::optional<int32_t> m = game::CalcMaxMovement(h, app.data.heroTables, map::HeroWorldOf(g, false));
            if (!m) return ReportFailure("hero::getMobility");
            h.maxMovement = h.movement = *m;
            if (wake) h.isSleeping = 0;
        };
        net->adventure.townGarrisonHero = [this](int32_t town) -> int32_t {
            if (town < 0 || size_t(town) >= g.towns.size()) {
                app.Log("net: game::getTown not reproduced (a town past m_towns: " + std::to_string(town) + ")");
                ReportFailure("game::getTown");
                return -1;
            }
            return g.towns[size_t(town)].garrisonHero;
        };
        net->adventure.heroRecord = [this](int32_t hero) -> uint8_t* {
            if (hero < 0 || size_t(hero) >= g.heroes.size()) return nullptr;
            heroScratchId = hero;
            const game::HeroState& h = g.heroes[size_t(hero)];
            std::memcpy(heroScratch.data() + 0xc9, h.secSkill, 28);
            std::memcpy(heroScratch.data() + 0x476, h.primarySkill, 4);
            std::memcpy(heroScratch.data() + 0x101, &h.secSkillCount, 4);
            return heroScratch.data();
        };
        if (app.netResume.pending) {
            // advManager::loadRemote GOG 0x41a100: the week and month globals taken before its loadGame put back after
            // it (the received ones: the load above ran setupOrigData).
            g.monthType = app.netResume.monthType;
            g.monthCreature = app.netResume.monthTypeExtra;
            g.weekType = app.netResume.weekType;
            g.weekCreature = app.netResume.weekTypeExtra;
        }
        NetSync();
        ComputeAdvNetControl();
        if (!resumed) {
            WaitForReadyToPlay();
            if (app.gameCommand != -1) return 0;  // the session was lost while waiting
            const int32_t local = h3::net::GetLocalPlayerGamePos(net->st);
            const int32_t quick = app.data.early.startup.prefs.config.quickCombat;
            if (local >= 0 && local < 8) {
                std::memcpy(net->st.Player(local) + h3::net::player_field::kQuickCombat, &quick, 4);
                std::memcpy(st.rest.players[size_t(local)].raw.data() + h3::net::player_field::kQuickCombat, &quick, 4);
            }
            h3::net::MsgPlayerPos m{h3::net::NetMsg(h3::net::kRsCombatType, sizeof(h3::net::MsgPlayerPos)), quick};
            net->Transmit(&m.h, 0x7f, false, true);
        }
    }
    // oldmain's runGame for a new game (not a loaded one: g_runStartEventsOnEntry 0): checkForTimeEvent and
    // checkForTownEvent, then the executive's loop - the first turn has no doNewTurn.
    // (A network client's new game came as a save, but its command is NEW_GAME: the start events run there too.)
    app.SetPhase("start");
    const bool startEvents = !resumed && (!app.loadedGame || app.netStartEvents);
    app.netStartEvents = false;
    int start = startEvents ? play::StartEvents(st, td, session, th, tt) : 0;
    if (start == map::kNotReproduced) {
        ReportFailure(tt.failed);
        return 0;
    }
    if (resumed) {
        // advManager::loadRemote GOG 0x41a100 after its loadGame (RunAdventure loaded the received file before this
        // screen opened): orig.dat when asked, then startLocalPlayerTurn GOG 0x419e00 - the turn update to the others,
        // the turn timer, the "your turn" popup, doNewTurn.
        const uint8_t makeOrig = app.netResume.makeOrig;
        const uint32_t dropDpid = app.netDrop.dpid;
        app.netResume = {};
        app.netDrop = {};
        net->adventure.doNewTurn = [this, &start] {
            const int v = play::DoNewTurn(st, td, session, th, tt);
            if (v != 0) start = v;
        };
        if (dropResumed) {
            // onPlayerDropUpdateMsg after its loadGame: the current players, the dropped seat cleared, the turn to this
            // machine; then game::nextPlayer (g_weMoved: RunGame's first turn is this player's, already played) or
            // startLocalPlayerTurn (doNewTurn).
            net->adventure.nextPlayer = [this] { dropNextPlayer = true; };
            h3::net::OnPlayerDropUpdateResume(net->st, *net, dropDpid);
            net->adventure.nextPlayer = nullptr;
        } else {
            inLoadRemote = true;
            h3::net::LoadRemote(net->st, *net, makeOrig);
            inLoadRemote = false;
        }
        net->adventure.doNewTurn = nullptr;
        NetSyncBack();
        SetAdventureControl(net->st.thisNetGotAdventureControl != 0);
        if (start == map::kNotReproduced) {
            ReportFailure(tt.failed);
            return 0;
        }
    }
    // oldmain before the executive loop: CTurnDuration::start GOG 0x557d90 (the first turn's timer).
    app.onPoll = [this] { PollRemote(); };
    app.onTurnWarning = [this] { TurnTimerPoll(); };
    // normalDialogHandler's g_advManager->m_advWindow->animateBottomView(1) while the adventure window exists.
    app.advAnimateBottomView = [this](bool inBackground) {
        if (window) window->AnimateBottomView(inBackground);
    };
    app.advLastTerrain = [this] { return session.adv.lastTerrain; };
    if (app.av) app.av->lastTerrain = app.advLastTerrain;
    app.hasCycleSprite = [this](av::CycleSprite c) { return ui::advmap::AdvMapCycleSprite(sprites, c) != nullptr; };
    app.colorCycle = [this](av::CycleSprite c, int32_t first, int32_t last) {
        ui::advmap::CycleAdvMapSprite(sprites, c, first, last);
    };
    // ::sendChat GOG 0x5547c0 for the hero meeting's chat line (CSwapManagerChatEdit::sendChat).
    app.world.sendChat = [this](const char* text, int toWho) { windowHost.SendChat(text, toWho); };
    app.world.chat = &chat;
    app.world.chatHost = &chatHost;
    // advManager::open's g_dPlay->setNetMsgHandler(m_netMsgHandler): the session's handler is the adventure
    // manager's until a meeting (SwapManager::Open) or a save transfer's pause (CNetMsgHandlerPause: nothing handled,
    // the state copied in and back) swaps another in. A box opened during the network game asks the session's current
    // handler (normalDialogHandler's arm: checkHandleNet(1, &received), getAbortPopupMsg), and so do the CAdvPopup
    // windows (their latch, pump and abort exit), all through netPump; what it parks waits for the next NetPoll.
    if (td.remoteOn) {
        if (Net(app).dplay) h3::net::SetSessionNetMsgHandler(&Net(app).dplay->netMsgHandler_, &netHandler);
        savedNetPump = app.world.netPump;
        app.world.netPump = &netPump;
        // GF-F09: the session for the windows that run the network's messages themselves (the hero meeting's
        // swapManager::open installs its handler as the session's, its main loop pumps it).
        app.world.net = &Net(app).st;
        app.world.netHost = &Net(app);
        // g_remoteOn for the screens (the hero meeting's network arm - its trade request, its pump and its
        // RS_TRADE_REQUEST_DONE -, the popups' latch, the recruit window's remote arm, GF-NETSTUB-10).
        app.world.remoteOn = true;
        // CSingleSelPopup::handleMessage GOG 0x575430 asks it too (the scenario info's popups, game::showScenInfo).
        ui::menu::SingleSelPopup::netPump = &netPump;
        app.dialogNetHandler = [this](uint8_t& received) {
            netPump.CheckHandleNet(1, &received);
            return netPump.AbortPopupMsg();
        };
    }
    app.onTownGate = [this](int town) { return CastleGate(town); };
    // heroView's adventure-manager parts for the screens' hero views (App::HeroView, ui::screens::HeroViewFramed).
    app.heroViewHooks.trimLoopingSounds = [this](int max) { TrimSounds(max); };
    app.heroViewHooks.demobilizeCurrHero = [this] {
        return human ? adv::DemobilizeCurrHero(human->ContextWorld(), false, false) : 0;
    };
    app.heroViewHooks.reseed = [this] {
        if (human) human->HeroViewReseed();
    };
    app.heroViewHooks.dismissed = [this](int hero, bool alreadyFaded) {
        return human ? human->HeroViewDismissed(hero, alreadyFaded) : int(map::kNotReproduced);
    };
    app.onSelectHero = [this](int hero) { selectAfter = hero; };
    app.onHeroViewDone = [this] {
        if (human) human->HeroViewDone();
    };
    app.turnDuration.Start(app.TurnWorld());
    play::LoopHooks hooks;
    hooks.turn = [this](int32_t p, int32_t day) -> int {
        app.Log("day " + std::to_string(g.date.month) + "/" + std::to_string(g.date.week) + "/" +
                std::to_string(g.date.day) + ": player " + std::to_string(p) + (g.players[size_t(p)].human ? " (human)" : " (computer)"));
        SyncBlackout();
        if (app.viewer.player) app.viewer.player->AtTurn(p);
        if (app.recorder) app.recorder->Turn(p);
        // A remote human's turn: this machine sent the game (nextPlayer) and waits without control for it to come back
        // (CAdvMgrNetMsgHandler GOG 0x405e30 over the session, receiveSaveGame, advManager::loadRemote GOG 0x41a100).
        if (td.remoteOn && g.players[size_t(p)].human && !app.world.playerIsLocal[size_t(p)]) return RemoteTurn(p);
        if (dropNextPlayer) {  // the dropped player's turn ended on this machine: game::nextPlayer runs now
            dropNextPlayer = false;
            return 0;
        }
        if (g.players[size_t(p)].human) {
            ownedArtifacts.currentPlayer = p;
            ownedArtifacts.localPlayer = p;
            const int r = HumanScreen(p);
            return netReceived ? play::kStop : r;
        }
        ++aiTurnCount;
        app.SetPhase("computer " + std::to_string(p));
        (void)day;
        play::AiTurn turn(st, data, session, th, p);
        turn.SetLocalGamePos(td.mpProtocol, td.localGamePos);  // giveArtifact's assembly question
        turn.SetZeroUninitializedDanger(true);                  // a save's current hero moving first
        if (app.aiUninitializedDanger) turn.SetUninitializedDanger(app.aiUninitializedDanger);  // ADV-F43
        const int endlessBefore = h3::adv::EndlessSwapCount(), throwsBefore = h3::adv::SwapThrowCount();
        const int r = turn.Run();
        if (r == map::kNotReproduced)
            app.Log("a computer's turn not reproduced (player " + std::to_string(p) + "): " +
                    (turn.failed() ? turn.failed() : "?") +
                    (h3::adv::EndlessSwapCount() != endlessBefore
                         ? " (after a creature swap loop that never ends: the plain original hangs here; HD Mod hooks "
                           "valueOfAddingArmy)"
                     : h3::adv::SwapThrowCount() != throwsBefore
                         ? " (after the Angelic Alliance's test of a creature of no town: the plain original throws "
                           "std::out_of_range here and the game ends)"
                         : ""));
        return r == map::kNotReproduced ? 0 : r;
    };
    play::LoopResult lr;
    if (app.startTurnOf >= 0) {
        st.currentPlayer = std::exchange(app.startTurnOf, -1);
        for (size_t p = 0; p < g.players.size(); ++p) std::tie(g.players[p].currentHero, g.players[p].currentTown) = app.startTurnSelected[p];
    }
    // The managers' list as it is outside the windows and the battles.
    const ui::Executive managers = app.executive;
    ui::BaseManager* const nodes[] = {&app.mouseNode, &app.windowNode, &app.advNode};
    struct Links {
        ui::BaseManager *next, *prev;
        int32_t status;
    } links[std::size(nodes)];
    for (size_t i = 0; i < std::size(nodes); ++i) links[i] = {nodes[i]->next, nodes[i]->prev, nodes[i]->status};
    for (bool again = true; again;) try {
        again = false;
        if (start == 0) play::RunGame(st, dc, td, session, th, tt, kDays, false, hooks, lr);
    } catch (const LeaveGame& left) {
        app.Log("left the game (g_gameCommand " + std::to_string(left.command) + ")");
        if (app.viewer.player) {  // a replay goes to another place from wherever it is: windows and battles may have been open
            app.executive = managers;
            for (size_t i = 0; i < std::size(nodes); ++i)
                nodes[i]->next = links[i].next, nodes[i]->prev = links[i].prev, nodes[i]->status = links[i].status;
            app.battle = nullptr;
            app.battleMenuWorld = nullptr;
            ui::CombatManager::Forget();
            app.wm->KeepOnly(window ? std::vector<ui::Window*>{window.get()} : std::vector<ui::Window*>{});
        }
        app.gameCommand = left.command;
        quitToMenu = true;
        human = nullptr;
        app.appSpecificMenuCommand = nullptr;
        app.testTeleport = nullptr;
        app.testPlayerDeadExit = nullptr;
        app.testVictoryControl = nullptr;
        if (window && app.viewer.player && app.viewer.player->PutKeptMap()) {
            again = true;
            LeftForMap();
        }
    }
    if (app.recorder && st.gameOver)
        app.recorder->GameOver();
    else if (quitToMenu && !app.viewer.player)
        app.RecordLeftGame();
    app.Log("the game ended: " + std::to_string(lr.days) + " days, " + std::to_string(lr.turns) + " turns, result " +
            std::to_string(lr.result) + (lr.stopped ? std::string(" (") + lr.stopped + ")" : "") +
            (tt.failed ? std::string(" failed: ") + tt.failed : ""));
    if (lr.result == map::kNotReproduced && !quitToMenu) ReportFailure(tt.failed ? tt.failed : lr.perDayStep ? lr.perDayStep : lr.stopped);
    app.onTownGate = nullptr;
    app.heroViewHooks = {};
    app.onHeroViewDone = nullptr;
    app.onSelectHero = nullptr;
    return 0;
}
}  // namespace

// --- the network game ---

// The session's NetGameState is the image's own layout (raw player records): the game's records, the dead flags, the
// calendar, the teams and the seats go there before remote.cpp's functions run.
h3::net::NetMsgHandlerBase& AdvNetPump::Current() {
    NetSession& net = Net(game.app);
    void* h = net.dplay ? net.dplay->netMsgHandler_ : nullptr;
    return h ? *static_cast<h3::net::NetMsgHandlerBase*>(h) : game.netHandler;
}

uint8_t& AdvNetPump::InPopup() { return Current().inPopup; }

void AdvNetPump::CheckHandleNet(uint8_t inPopup, uint8_t* msgReceived) {
    NetSession& net = Net(game.app);
    h3::net::NetMsgHandlerBase& h = Current();
    if (!game.netHandling) game.NetSync();
    h.CheckHandleNet(net.st, net, inPopup, msgReceived);
    if (!game.netHandling) game.NetSyncBack();
    game.NetRefusal();
}

// A network handler's refused step (NetGameState::refused): reported as not reproduced.
void Game::NetRefusal() {
    h3::net::NetGameState& s = Net(app).st;
    if (s.refused.empty()) return;
    const std::string what = "network: " + s.refused;
    s.refused.clear();
    ReportFailure(what.c_str());
}

bool AdvNetPump::AbortPopupMsg() { return Current().GetAbortPopupMsg() != nullptr; }

void Game::NetSync() {
    NetSession& net = Net(app);
    h3::net::NetGameState& s = net.st;
    for (int p = 0; p < 8; ++p) {
        std::array<uint8_t, 0x168> r{};
        if (app.playerRecord && app.playerRecord(p, r)) {
            r[h3::net::player_field::kIsLocal] = app.world.playerIsLocal[size_t(p)];
            r[h3::net::player_field::kIsHuman] = g.players[size_t(p)].human;
            // The quick combat flag is the session's (CCombatTypeMsg writes it there).
            std::memcpy(r.data() + h3::net::player_field::kQuickCombat, s.Player(p) + h3::net::player_field::kQuickCombat, 4);
            std::memcpy(s.Player(p), r.data(), r.size());
        }
        s.playerDisabled[size_t(p)] = int8_t(g.isDead[size_t(p)]);
        s.teams[size_t(p)] = int8_t(g.map.header.raw[0x0d + size_t(p)]);
    }
    s.day = uint16_t(g.date.day), s.week = uint16_t(g.date.week), s.month = uint16_t(g.date.month);
    s.numPlayers = g.playerCount, s.numDeadPlayers = g.unk1f635;
    // g_monthType / g_monthTypeExtra / g_weekType / g_weekTypeExtra: transmitSaveGame's RS_GAME_TRANSMIT_END sends
    // them, loadRemote keeps them (the game's own, perWeek / perMonth set them).
    s.monthType = g.monthType, s.monthTypeExtra = g.monthCreature;
    s.weekType = g.weekType, s.weekTypeExtra = g.weekCreature;
    // A peer's position outside 0..7 reads the record laid over the game object (GF-NET-OOR-1).
    s.overlaidRecordByte = [this](int32_t p, uint32_t off) { return map::OverlaidPlayer(g, p).U8(off); };
    s.netLocalGamePos = s.currentPlayer = st.currentPlayer;
    s.curPlayerBit = uint8_t(1u << (st.currentPlayer & 7));
    s.localGamePos = td.localGamePos;
    s.curWatchPlayer = session.curWatchPlayer;
    s.mapVisibilityBit = uint8_t(session.visibilityBit);
    s.numHumanPlayers = td.numHumanPlayers;
    s.mpNetProtocol = td.mpProtocol;
    s.gameOver = st.gameOver;
    s.defeatedAllPlayers = st.defeatedAllPlayers;
    s.thisNetGotAdventureControl = app.adventureControl ? 1 : 0;
    net.session.remoteOn = s.remoteOn, net.session.thisDpid = s.thisNetPlayerInfo.dpid, net.session.localGamePos = s.localGamePos;
}

void Game::NetSyncBack() {
    NetSession& net = Net(app);
    h3::net::NetGameState& s = net.st;
    for (int p = 0; p < 8; ++p) {
        const uint8_t* r = s.Player(p);
        g.players[size_t(p)].human = r[h3::net::player_field::kIsHuman];
        app.world.playerIsLocal[size_t(p)] = r[h3::net::player_field::kIsLocal];
        st.rest.players[size_t(p)].raw[0xe1] = r[h3::net::player_field::kIsLocal];
        std::memcpy(st.rest.players[size_t(p)].raw.data() + h3::net::player_field::kDpid, r + h3::net::player_field::kDpid, 4);
        std::memcpy(st.rest.players[size_t(p)].raw.data() + h3::net::player_field::kQuickCombat,
                    r + h3::net::player_field::kQuickCombat, 4);
        std::memcpy(g.players[size_t(p)].name.data(), r + h3::net::player_field::kName, g.players[size_t(p)].name.size() - 1);
        g.isDead[size_t(p)] = uint8_t(s.playerDisabled[size_t(p)]);
    }
    if (s.gameOver) st.gameOver = s.gameOver;
    if (s.defeatedAllPlayers) st.defeatedAllPlayers = s.defeatedAllPlayers;
    session.curWatchPlayer = s.curWatchPlayer;
    // A dead player's position -2..13 writes these (handlePlayerDead's unchecked m_playerDisabled index).
    if (s.disabledNeighbourWritten) {
        g.playerCount = s.numPlayers, g.unk1f635 = s.numDeadPlayers;
        g.date.day = s.day, g.date.week = s.week, g.date.month = s.month;
        s.disabledNeighbourWritten = false;
    }
}

// The waits' world (h3/ui/net_dialogs).
ui::NetDialogWorld Game::NetDialogs(std::vector<std::string>& sprites, int32_t& seed) {
    NetSession& net = Net(app);
    ui::NetDialogWorld w;
    for (const auto& c : app.data.early.db.creatures) sprites.push_back(c.defName);
    seed = int32_t(g.lastSeed);
    w.general = [&net](int line) { return net.GeneralText(line); };
    w.creatureSprites = &sprites;
    w.rng = &g.rng;
    w.randomSeed = &seed;
    w.localPlayer = h3::net::GetLocalPlayerGamePos(net.st);
    w.mediumFont = app.mediumFont;
    w.pollSound = [this] { app.PollSound(); };
    w.net = &net.st;
    w.netHost = &net;
    return w;
}

// doCombat's network arms of this machine's battles (h3/adv Visit::HumanCombat).
void Game::SetupNetBattle() {
    // g_combatControlNetPos is the session's.
    netBattle.controlNetPos = &Net(app).st.combatControlNetPos;
    // advManager::sendHeroTownData GOG 0x4aeb50 to the defender's machine.
    netBattle.sendHeroTownData = [this](const adv::VisitWorld::HumanBattle& b) {
        NetSession& net = Net(app);
        if (b.leftHero < 0 || size_t(b.leftHero) >= g.heroes.size()) return false;
        const std::array<int32_t, 2> control = net.st.combatControlNetPos;
        NetSync();
        net.st.combatControlNetPos = control;
        game::HeroState& left = g.heroes[size_t(b.leftHero)];
        map::Army leftArmy, rightArmy;
        for (int k = 0; k < 7; ++k) {
            leftArmy.types[k] = left.armyTypes[k], leftArmy.counts[k] = left.armyCounts[k];
            rightArmy.types[k] = b.rightArmy->types[size_t(k)], rightArmy.counts[k] = b.rightArmy->counts[size_t(k)];
        }
        h3::net::NetCombatSides sides;
        sides.point = b.point;
        sides.leftHero = &left;
        sides.leftArmy = &leftArmy;
        sides.rightPlayer = b.rightPlayer;
        sides.rightTown = b.rightTown >= 0 && size_t(b.rightTown) < g.towns.size() ? &g.towns[size_t(b.rightTown)] : nullptr;
        sides.rightHero = b.rightHero >= 0 && size_t(b.rightHero) < g.heroes.size() ? &g.heroes[size_t(b.rightHero)] : nullptr;
        sides.rightArmy = &rightArmy;
        sides.seed = b.seed;
        h3::net::NetTransport t;
        t.transmit = [&net](h3::net::NetMsg* m, int32_t toWho, bool compress, bool guaranteed) {
            return net.Transmit(m, toWho, compress, guaranteed);
        };
        t.transmitDpid = [&net](h3::net::NetMsg* m, uint32_t dpid, bool compress, bool guaranteed) {
            return net.TransmitDpid(m, dpid, compress, guaranteed);
        };
        return h3::net::SendHeroTownData(net.st, net, t, sides, b.rightPlayer, 0, 0, 0);
    };
    // A computer's attack on another machine's human: CWaitForRemoteBattleDlg GOG 0x556f20 / wait GOG 0x557090 until
    // that machine's RS_COMBAT_INIT (NetSession::ReadCombatInit keeps it) or the player's drop.
    netBattle.remoteBattle = [this](const adv::VisitWorld::HumanBattle& b, h3::net::CombatInitMessage& out) {
        NetSession& net = Net(app);
        std::vector<std::string> sprites;
        int32_t seed = 0;
        ui::NetDialogWorld w = NetDialogs(sprites, seed);
        const std::array<int32_t, 2> control = net.st.combatControlNetPos;
        NetSync();
        net.st.combatControlNetPos = control;
        ui::RemoteBattleWaitDialog dialog(app.ui, w);
        dialog.Wait(b.rightPlayer);
        g.lastSeed = uint32_t(seed);
        NetSyncBack();
        if (!dialog.state.combatInitMsgReceived) return 0;
        out = net.combatInit;
        return 1;
    };
    // CHeroLevelUpdateMsg: transmitRemoteData(&msg, g_netLocalGamePos, 0, 1).
    netBattle.sendLevelUpdate = [this](const std::array<uint8_t, 0x3c>& msg, int32_t toWho) {
        std::array<uint8_t, 0x3c> m = msg;
        Net(app).Transmit(reinterpret_cast<h3::net::NetMsg*>(m.data()), toWho, false, true);
    };
    // The visits' CSetVisibilityMsg: transmitRemoteData(&msg, 0x7f, 0, 1).
    netBattle.sendVisibility = [this](uint32_t point, int32_t player, int32_t range) {
        struct {
            h3::net::NetMsg h;
            uint32_t point;
            int32_t player, range;
        } m{h3::net::NetMsg(h3::net::kRsSetVisibility, 0x20), point, player, range};
        static_assert(sizeof m == 0x20, "CSetVisibilityMsg");
        Net(app).Transmit(&m.h, 0x7f, false, true);
    };
    // heroSwap's CTradeRequestMsg: transmitRemoteData(&msg, the right hero's owner, 1, 1).
    netBattle.sendTradeRequest = [this](const std::vector<uint8_t>& msg, int32_t toWho) {
        std::vector<uint8_t> m = msg;
        Net(app).Transmit(reinterpret_cast<h3::net::NetMsg*>(m.data()), toWho, true, true);
    };
    // The Cover of Darkness' CResetVisibilityMsg: transmitRemoteData(&msg, 0x7f, 0, 1).
    netBattle.sendResetVisibility = [this](uint32_t point, int32_t player, int32_t range) {
        struct ResetVisibilityMsg {
            h3::net::NetMsg h;
            uint32_t point;
            int32_t player, range;
        };
        constexpr int32_t kToEveryone = 0x7f;  // NET_MESSAGE_RECIPIENT_ALL
        ResetVisibilityMsg m{h3::net::NetMsg(h3::net::kRsResetVisibility, sizeof(ResetVisibilityMsg)), point, player, range};
        Net(app).Transmit(&m.h, kToEveryone, false, true);
    };
    // The Hut of the Magi: g_dPlay->getNetMsgHandler()->setInPopup(0) (the adventure's handler).
    netBattle.clearPopup = [this] { netHandler.inPopup = 0; };
    // CLevelPickWaitDlg::waitForLevels GOG 0x556ba0: the winner's player picks its hero's level-ups at its machine.
    netBattle.waitForLevels = [this](int32_t owner) {
        std::vector<std::string> sprites;
        int32_t seed = 0;
        ui::NetDialogWorld w = NetDialogs(sprites, seed);
        NetSync();
        heroScratchId = -1;
        ui::LevelPickWaitDialog dialog(app.ui, w);
        dialog.WaitForLevels(owner);
        g.lastSeed = uint32_t(seed);
        if (heroScratchId >= 0 && size_t(heroScratchId) < g.heroes.size()) {
            game::HeroState& h = g.heroes[size_t(heroScratchId)];
            std::memcpy(h.secSkill, heroScratch.data() + 0xc9, 28);
            std::memcpy(h.primarySkill, heroScratch.data() + 0x476, 4);
            std::memcpy(&h.secSkillCount, heroScratch.data() + 0x101, 4);
        }
        NetSyncBack();
        return dialog.state.playerDropped != 0;
    };
}

// advManager::doNetCombat GOG 0x4acd70 (h3/net's DoNetCombat): another machine's player attacks this machine's. The
// message's copies of the heroes, the town and the armies stand in the game's records while the battle runs (the
// original fights with the copies and frees them: this machine's game keeps its own records).
void Game::NetCombat(h3::net::NetMsg* msg) {
    NetSession& net = Net(app);
    NetSync();
    h3::net::NetTransport t;
    t.transmit = [&net](h3::net::NetMsg* m, int32_t toWho, bool compress, bool guaranteed) {
        return net.Transmit(m, toWho, compress, guaranteed);
    };
    t.transmitDpid = [&net](h3::net::NetMsg* m, uint32_t dpid, bool compress, bool guaranteed) {
        return net.TransmitDpid(m, dpid, compress, guaranteed);
    };
    auto doCombat = [this, &net](const h3::net::NetCombatSides& sides) -> int8_t {
        const int32_t leftId = sides.leftHero ? sides.leftHero->id : -1;
        const int32_t rightId = sides.rightHero ? sides.rightHero->id : -1;
        const int32_t townId = sides.rightTown ? int32_t(sides.rightTown->number) : -1;
        if (leftId < 0 || size_t(leftId) >= g.heroes.size() || (rightId >= 0 && size_t(rightId) >= g.heroes.size()) ||
            (townId >= 0 && size_t(townId) >= g.towns.size())) {
            app.Log("net: doNetCombat with a record outside the game");
            return 0;
        }
        // The copies in, this machine's records kept aside.
        const game::HeroState savedLeft = g.heroes[size_t(leftId)];
        std::optional<game::HeroState> savedRight;
        std::optional<game::TownState> savedTown;
        g.heroes[size_t(leftId)] = *sides.leftHero;
        if (sides.leftArmy)
            for (int k = 0; k < 7; ++k) {
                g.heroes[size_t(leftId)].armyTypes[k] = sides.leftArmy->types[k];
                g.heroes[size_t(leftId)].armyCounts[k] = sides.leftArmy->counts[k];
            }
        if (rightId >= 0) savedRight = g.heroes[size_t(rightId)], g.heroes[size_t(rightId)] = *sides.rightHero;
        if (townId >= 0) savedTown = g.towns[size_t(townId)], g.towns[size_t(townId)] = *sides.rightTown;
        combat::AiArmy rightArmy;
        if (sides.rightArmy)
            for (int k = 0; k < 7; ++k) {
                rightArmy.types[size_t(k)] = sides.rightArmy->types[k];
                rightArmy.counts[size_t(k)] = sides.rightArmy->counts[k];
            }
        int winner = 0;
        adv::VisitWorld::HumanBattleResult result;
        {
            play::HumanConfig config;
            play::HumanTurn turn(st, td, session, th, visitWindows.get(), config);
            turn.buildAllBuildings = &app.buildAllBuildings;
            const std::string phase = app.phase;
            app.SetPhase("battle");
            if (turn.NetDefenderCombat(leftId, sides.point, sides.rightPlayer, townId, rightId, rightArmy, sides.seed, winner,
                                       &result) != 0)
                app.Log("net: doNetCombat: the battle not reproduced");
            app.SetPhase(phase);
        }
        net.st.combatRetreated = result.retreated;
        net.st.combatSurrendered = result.surrendered;
        // The battle's outcome back into the copies (a computer's attack gets them back), this machine's records again.
        *sides.leftHero = g.heroes[size_t(leftId)];
        if (sides.leftArmy)
            for (int k = 0; k < 7; ++k) {
                sides.leftArmy->types[k] = g.heroes[size_t(leftId)].armyTypes[k];
                sides.leftArmy->counts[k] = g.heroes[size_t(leftId)].armyCounts[k];
            }
        if (rightId >= 0) *sides.rightHero = g.heroes[size_t(rightId)];
        if (townId >= 0) *sides.rightTown = g.towns[size_t(townId)];
        if (sides.rightArmy)
            for (int k = 0; k < 7; ++k) {
                sides.rightArmy->types[k] = rightArmy.types[size_t(k)];
                sides.rightArmy->counts[k] = rightArmy.counts[size_t(k)];
            }
        g.heroes[size_t(leftId)] = savedLeft;
        if (savedRight) g.heroes[size_t(rightId)] = *savedRight;
        if (savedTown) g.towns[size_t(townId)] = *savedTown;
        return int8_t(winner);
    };
    if (!h3::net::DoNetCombat(net.st, net, t, msg, doCombat)) app.Log("net: doNetCombat refused");
    NetSyncBack();
    if (window) Redraw();
}

// computeAdvNetControl GOG 0x41a660: this machine has the adventure's control when the turn is (or, for a dead local
// player, will next be) a local human's.
void Game::ComputeAdvNetControl() {
    NetSession& net = Net(app);
    if (!h3::net::ComputeAdvNetControl(net.st)) net.st.thisNetGotAdventureControl = 0;  // refused: no control
    SetAdventureControl(net.st.thisNetGotAdventureControl != 0);
}

// waitForReadyToPlayMsg GOG 0x554f10 (h3/ui/net_dialogs): CWaitForReadyPlayersDlg until every human seat is ready -
// the clients send CReadyToPlayMsg every second, the host ends the wait and tells everyone (CAllReadyToPlayMsg).
void Game::WaitForReadyToPlay() {
    // not called: CDPlayHeroes::setNetMsgHandler GOG 0x553770 - the dialog's CNetMsgHandlerPause swaps a pause handler
    // in and the saved one back; copy() round-trips m_inPopup / m_abortPopupMsg unchanged (the dialog polls h3/net).
    std::vector<std::string> sprites;
    int32_t seed = 0;
    ui::NetDialogWorld w = NetDialogs(sprites, seed);
    app.Log("net: waiting for the players to be ready");
    app.SetPhase("ready");
    // host: Time - GameTime::get GOG 0x4f82e0 (CWaitForReadyPlayersDlg::wait's start time and sRand seed: ui.Time()).
    ui::WaitForReadyToPlayMsg(app.ui, w);
    g.lastSeed = uint32_t(seed);
    NetSyncBack();
}

// CNetMsgHandler::checkHandleNet GOG 0x557860 over the session: each queued message goes to CAdvMgrNetMsgHandler
// GOG 0x405e30. Its RS_GAME_TRANSMIT_INIT arm is taken apart here: receiveSaveGame and the sender's death are
// handled now; advManager::loadRemote's loadGame replaces the whole game, so the screen ends first and RunAdventure
// loads the file and opens the screen again, which then runs the rest of loadRemote (Game::Run).
bool Game::NetPoll() {
    // ui only: process1WindowsMessage GOG 0x4f7fb0 (an inlined handler's message pump: the host's input loop)
    NetSession& net = Net(app);
    if (!net.dplay || netReceived) return netReceived;
    for (int pass = 0; pass < 64; ++pass) {
        // checkHandleNet(0, 0): out of the popup mode; a message a box parked (getAbortPopupMsg) comes first.
        netHandler.inPopup = 0;
        h3::net::NetMsg* m = netHandler.abortPopupMsg;
        if (m)
            netHandler.abortPopupMsg = nullptr;
        else
            m = net.GetRemoteData();
        if (!m) break;
        NetSync();
        ++netHandling;  // a box the message opens asks the handler over the mirror (dialogNetHandler)
        struct Leave {
            int& depth;
            ~Leave() { --depth; }
        } leave{netHandling};
        if (m->subType == h3::net::kRsGameTransmitInit && !netHandler.inPopup) {
            const uint8_t* b = reinterpret_cast<const uint8_t*>(m);
            int32_t fileSize, crc, dead;
            std::memcpy(&fileSize, b + 0x14, 4);
            std::memcpy(&crc, b + 0x18, 4);
            std::memcpy(&dead, b + 0x1c, 4);
            const int32_t from = m->from;
            const uint8_t isDiff = b[0x20], makeOrig = b[0x21];
            h3::net::DestroyMsg(m);
            if (net.ReceiveSaveGame(fileSize, crc, from, 1, isDiff)) {
                if (dead) h3::net::HandleRemoteDeadPlayerExit(net.st, net, from, 1);
                NetSyncBack();
                app.netResume.pending = true;
                app.netResume.makeOrig = makeOrig;
                app.netResume.monthType = net.st.monthType;
                app.netResume.monthTypeExtra = net.st.monthTypeExtra;
                app.netResume.weekType = net.st.weekType;
                app.netResume.weekTypeExtra = net.st.weekTypeExtra;
                netReceived = true;
                return true;
            }
            continue;
        }
        const int32_t subType = m->subType;
        netHandler.HandleNetMsg(net.st, net, m);
        NetSyncBack();
        NetRefusal();
        // handlePlayerWon / handlePlayerLost set g_defeatedAllPlayers either way (NetSyncBack keeps only a 1).
        if (subType == h3::net::kRsPlayerWon || subType == h3::net::kRsPlayerLost) {
            st.defeatedAllPlayers = net.st.defeatedAllPlayers;
            app.netEnds.push_back({st.gameOver, st.defeatedAllPlayers,
                                   std::vector<uint8_t>(g.map.header.raw.begin(), g.map.header.raw.end())});
        }
        if (app.netDrop.pending) {  // onPlayerDropUpdateMsg's reload: the screen ends first
            netReceived = true;
            return true;
        }
        if (st.gameOver || app.gameCommand != -1) break;
    }
    return false;
}

// A remote human's turn: this machine sent the game on (game::nextPlayer) or has not had it yet, and stays in the
// adventure manager's loop without control - the session's messages are handled (the other players' map changes,
// chat, drops, the end of the game) until the game comes in for a local player (NetPoll).
// partial: the adventure screen's own commands without control (scrolling, the views, the chat line) are not run
// here: the screen keeps its picture and the input is dropped.
int Game::RemoteTurn(int32_t player) {
    NetSession& net = Net(app);
    app.Log("net: player " + std::to_string(player) + " plays at another machine");
    app.SetPhase("remote " + std::to_string(player));
    SetAdventureControl(false);
    net.st.thisNetGotAdventureControl = 0;
    // GF-NETSTUB-1: the waiting machine's game stays live (the original's advManager / game globals): the mover's turn
    // worlds without the adventure control serve processMapChangeNew's claims, boats and erasures. sendMapChange stays
    // bound and drops what they send (g_thisNetGotAdventureControl 0).
    play::RemoteTurnWorld world(st, data, session, th, player, td.mpProtocol, td.localGamePos);
    auto served = [this, &world](int r) {
        if (r != map::kNotReproduced) return;
        app.Log(std::string("net: a remote map change not reproduced: ") + (world.failed() ? world.failed() : "?"));
        ReportFailure(world.failed());
    };
    NetSession::Adventure& a = net.adventure;
    a.claimMine = [&](int32_t mine, int32_t owner, int32_t action) { served(world.ClaimMine(mine, owner, action)); };
    a.claimTown = [&](int32_t town, int32_t owner, bool remote, bool check) {
        served(world.ClaimTown(town, owner, remote, check));
    };
    a.createBoat = [&](int32_t x, int32_t y, int32_t z, int32_t owner, bool remote, int8_t type) {
        served(world.CreateBoat(x, y, z, owner, remote, type));
    };
    a.eraseObject = [&](uint32_t point) { served(world.EraseObject(point)); };
    a.claimGenerator = [&](int32_t id, int32_t owner) { served(world.ClaimGenerator(id, owner)); };
    a.claimGarrison = [&](int32_t id, int32_t owner) { served(world.ClaimGarrison(id, owner)); };
    a.claimShipyard = [&](uint32_t point, int32_t owner) { served(world.ClaimShipyard(point, owner)); };
    a.heroAt = [&](int32_t hero, uint32_t point) {
        bool at = false;
        served(world.HeroAt(hero, point, at));
        return at;
    };
    a.heroDeallocate = [&](int32_t hero, bool loaded, bool remote) { served(world.HeroDeallocate(hero, loaded, remote)); };
    a.setHeroContext = [&](int32_t hero, int32_t inMove, bool waiting, bool draw) {
        served(world.SetHeroContext(hero, inMove, waiting, draw));
    };
    a.teleportTo = [&](int32_t hero, uint32_t point, bool remote, bool draw, bool replay) {
        served(world.TeleportTo(hero, point, remote, draw, replay));
    };
    a.moveHero = [&](int32_t dir, bool standEnd, uint32_t& trigger) {
        int32_t type = -1;
        served(world.MoveHero(dir, standEnd, trigger, type));
        return type;
    };
    a.placeRecruit = [&](int32_t hero, int16_t x, int16_t y, int16_t z, int8_t owner) {
        served(world.PlaceRecruit(hero, x, y, z, owner));
    };
    a.heroRestoreCell = [&](int32_t hero) { served(world.RestoreHeroCell(hero)); };
    a.setVisibility = [&](int32_t x, int32_t y, int32_t z, int32_t p, int32_t range) {
        served(world.SetVisibility(x, y, z, p, range));
    };
    // GF-NETSTUB-9: handlePlayerWon / handlePlayerLost. The texts show as normalDialog does (the human turn's way);
    // remoteCheck's g_gameOver (displayLCWinLoss sets it itself) goes to the session's, which NetSyncBack carries.
    a.storeVictory = [&](const uint8_t* condition) { world.StoreVictoryCondition(condition); };
    a.winLoss = [&](bool victory, const uint8_t* condition, int32_t& won, int32_t& lost) {
        auto show = [this](const game::EndGameDialog& e) {
            app.netEndTexts.push_back(e.text);
            if (th.answer) th.answer(e);
        };
        served(world.DisplayWinLoss(victory, condition, won, lost, show, net.st.gameOver));
    };
    a.doAiEvent = [&](int32_t hero, uint32_t trigger) {
        // The remote step returns no event cell in network play (moveHero's early exit): logged if it ever comes.
        app.Log("net: doAIEvent after a remote step (hero " + std::to_string(hero) + ")");
        served(world.DoAiEvent(hero, trigger));
    };
    struct Unbind {
        NetSession::Adventure& a;
        ~Unbind() {
            a.claimMine = nullptr, a.claimTown = nullptr, a.createBoat = nullptr, a.eraseObject = nullptr;
            a.claimGenerator = nullptr, a.claimGarrison = nullptr, a.claimShipyard = nullptr;
            a.heroAt = nullptr, a.heroDeallocate = nullptr, a.setHeroContext = nullptr, a.teleportTo = nullptr;
            a.moveHero = nullptr, a.doAiEvent = nullptr, a.setVisibility = nullptr;
            a.placeRecruit = nullptr, a.heroRestoreCell = nullptr, a.storeVictory = nullptr, a.winLoss = nullptr;
        }
    } unbind{a};
    for (;;) {
        if (NetPoll()) return play::kStop;
        if (st.gameOver || app.gameCommand != -1 || quitToMenu) return play::kStop;
        net.Idle();
        app.PollSound();
    }
}

int RunAdventure(App& app) {
    for (;;) {
        Game game(app);
        if (!game.Setup()) {
            app.playerRecord = nullptr;
            map::SetPlayerRecordSource(nullptr);
            map::SetPlayerRecordSink(nullptr);
            app.Log("the adventure: setup failed");
            return 0;
        }
        // g_advManager's status for gameUnsaved GOG 0x4f4310: active for the whole game (suspended under a battle
        // or a town screen in the original, where that manager is the active one: the answer is the same).
        static const int kAdvActive = h3::game::kManagerStatusActive;
        app.advManagerStatus = &kAdvActive;
        game.Run();
        // runGame after executive::mainLoop (kb.cpp): soundManager::m_playSounds = 1, g_goSolo = 0 (no solo mode
        // here) and stopAllSamples(1) GOG 0x599d90, then removeManager(g_advManager). (Not after a game received over
        // the network: advManager::loadRemote reloads under the open screen.)
        if (!app.netResume.pending && !app.netDrop.pending) {
            app.playSounds = 1;
            // SoD_SP's LoHook on this stopAllSamples call (0x4f051b, FUN_1000da40): the game's SoD_SP state reset.
            if (h3::mod::SodSpLoaded()) h3::mod::SodSpResetOnGameEnd(h3::mod::SodSpSessionState());
            app.SoundStopAllSamples(true);
        }
        app.advManagerStatus = nullptr;
        app.adventureAccess = nullptr;
        app.playerRecord = nullptr;  // it reads the game's state
        map::SetPlayerRecordSource(nullptr);
        map::SetPlayerRecordSink(nullptr);
        app.onPoll = nullptr;
        app.onTurnWarning = nullptr;
        app.advAnimateBottomView = nullptr;
        app.advLastTerrain = nullptr;
        if (app.av) app.av->lastTerrain = nullptr;
        app.hasCycleSprite = nullptr;
        app.colorCycle = nullptr;
        app.world.sendChat = nullptr;
        app.world.chat = nullptr;
        app.world.chatHost = nullptr;
        app.dialogNetHandler = nullptr;
        if (game.td.remoteOn) {
            app.world.netPump = game.savedNetPump;
            ui::menu::SingleSelPopup::netPump = nullptr;
            app.world.net = nullptr;
            app.world.netHost = nullptr;
            app.world.remoteOn = false;
        }
        // advManager's handler destroyed (~CNetMsgHandler GOG 0x5578d0): detached when still the session's.
        if (Net(app).RemoteOn() && Net(app).dplay)
            h3::net::DestroySessionNetMsgHandler(&Net(app).dplay->netMsgHandler_, game.netHandler);
        app.questLog = {};
        if (Net(app).RemoteOn()) Net(app).adventure = {};
        game.CloseScreen();
        app.advStatics.lastHover = game.aw.lastHover;
        app.advStatics.elevationLevel = game.aw.elevationLevel;
        app.advStatics.sleepImage = game.aw.sleepImage;
        app.advStatics.animCtr = game.view.animCtr;
        app.aiStatics.kept = true;
        app.aiStatics.ai = game.session.ai;
        app.aiStatics.attackComputerBonus = game.session.attackComputerBonus;
        app.aiStatics.attackHumanBonus = game.session.attackHumanBonus;
        app.aiStatics.hourGlass = game.session.hourGlass;
        app.aiStatics.moveActive = game.session.moveActive;
        // advManager::close GOG 0x4077e0 (g_adventureGraphicsPreserveMode 0): switchAmbientMusic(-1) GOG 0x59a1e0
        // (no track) and stopAllSamples(1) GOG 0x599d90 (g_townViewActive 0: the town screen is closed here), the
        // sprites; then the star tileset the original keeps cached for good.
        app.SoundSwitchAmbientMusic(-1);
        app.SoundStopAllSamples(true);
        ui::advmap::CloseAdvMapSprites(app.data.rc, game.sprites, 0);
        ui::advmap::ReleaseAdvMapSprites(app.data.rc, game.sprites);
        if (app.netDrop.pending) {
            // onPlayerDropUpdateMsg's game::loadGame: the last save of this machine's DATA folder replaces the game.
            const std::array<uint8_t, 8> local = app.world.playerIsLocal;
            app.LoadGame(app.netDrop.file);
            app.world.playerIsLocal = local;
            if (!app.gameReady) {
                app.Log("net: the drop's reload did not load");
                app.netDrop = {};
                return 0;
            }
            continue;
        }
        if (!app.netResume.pending) return 0;
        // A game came in over the network (CAdvMgrNetMsgHandler's RS_GAME_TRANSMIT_INIT): advManager::loadRemote's
        // game::loadGame(g_config.m_rcFile, 0, 1) - the received file of the DATA folder replaces the game, and the
        // adventure opens again over it (the original reloads under the open screen).
        NetSession& net = Net(app);
        const std::array<uint8_t, 8> local = app.world.playerIsLocal;
        app.LoadGame(net.ReceivedGamePath());
        app.world.playerIsLocal = local;
        if (!app.gameReady) {
            app.Log("net: the received game did not load");
            app.netResume = {};
            return 0;
        }
    }
}

}  // namespace app
