// The game after newMap (oldmain's runGame arm): game::setupFirstPlayer, the first doNewTurn, then the original's loop
// (play::RunGame: each player's turn, game::nextPlayer between them, perDay after the last computer). A computer's turn
// is philAI::doAI (play::AiTurn); a local human's turn is the adventure screen below.
//
// The adventure screen is advManager's executive loop (executive::mainLoop over the window manager and the adventure
// manager, screens::ExecutiveDialog) with the ported pieces of the screen: TAdventureMapWindow (the frame, its buttons,
// locators and the bottom view), redrawAdvScreen, completeDraw, updateRadar, the animation tick, setInitialMapOrigin.
// AdvManager::Main is the ported advManager::main with its handlers (h3/adv/adv_manager.h); InputHost below carries
// their calls to play::HumanTurn's commands and the screen. re/notes/app.md lists what is still a stub.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>

#include "app/combat.h"
#include "h3/map/player_record.h"
#include "app/app.h"
#include "app/av.h"
#include "app/net.h"
#include "h3/game/game_unsaved.h"
#include "h3/adv/ai_creatures.h"
#include "h3/net/net_combat.h"
#include "h3/adv/event_replay.h"
#include "h3/adv/env_sounds.h"
#include "h3/adv/hero_magic.h"
#include "h3/adv/new_day.h"
#include "h3/adv/adv_manager.h"
#include "h3/combat/battle_stack.h"
#include "h3/play/ai_turn.h"
#include "h3/play/human_turn.h"
#include "h3/play/next_player.h"
#include "h3/ui/advmap/adv_cells.h"
#include "h3/ui/advmap/adv_control.h"
#include "h3/ui/advmap/adv_hover.h"
#include "h3/ui/advmap/adv_options.h"
#include "h3/ui/advmap/adv_view.h"
#include "h3/ui/advmap/adv_window.h"
#include "h3/ui/advmap/computer_screen.h"
#include "h3/res/gzip_writer.h"
#include "h3/save/save_game.h"
#include "h3/ui/menu/campaign_brief.h"
#include "h3/ui/net_dialogs.h"
#include "h3/ui/screens/scenario_info.h"
#include "h3/ui/screens/adventure_options.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/map_pick.h"
#include "h3/ui/screens/overview.h"
#include "h3/ui/screens/level_up.h"
#include "h3/ui/screens/spellbook.h"
#include "h3/ui/screens/system_options.h"
#include "h3/ui/screens/town_screen.h"
#include "h3/ui/screens/view_world.h"
#include "h3/ui/screens/visit_windows.h"
#include "h3/content/text.h"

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
    void LaunchSample(const char* name, int time, int channel) override {
        if (app.av) return app.av->LaunchSample(name, time, channel);
        app.Stub(std::string("launchSample ") + (name ? name : ""));
    }
    void CheckCheatCode(std::string& chatString) override;
    void SendChat(const char* text, int toWho) override;
    App& app;
    Game* game = nullptr;
};

// The visit windows over the screens, with the town screen (townManager over the executive) and the hero screen.
class AppVisitWindows : public ui::screens::ScreenVisitWindows {
public:
    AppVisitWindows(Game& g, ui::screens::ScreenWorld& w, const town::RecruitWorld& rw, const town::MarketWorld& mw)
        : ScreenVisitWindows(w, rw, mw), game(g) {}
    int TownScreen(int32_t town) override;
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
            if (!app.av) return app.Stub("soundManager::stopSample (environment)");
            if (res::SampleResource* s = Sample(id)) app.av->StopSample(s->hsample);
        }
        void ModifySample(int32_t id, int function, int32_t value) override {
            if (!app.av) return app.Stub("soundManager::modifySample (environment)");
            if (res::SampleResource* s = Sample(id)) app.av->ModifySample(s->hsample, int16_t(function), value);
        }
        void MemorySample(int32_t id) override {
            if (!app.av) return app.Stub("soundManager::memorySample (environment)");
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
            if (id < 0 || id >= adv::kEnvSoundCount || !samples[size_t(id)]) return;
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
        w.host = &envHost;
        return w;
    }
    // setEnvironmentOrigin (point, reset) over the game (adv::SetEnvironmentOrigin).
    void EnvironmentOrigin(int32_t x, int32_t y, int32_t z, int32_t reset) {
        if (adv::SetEnvironmentOrigin(EnvWorld(), envSounds, x, y, z, reset) != 0)
            app.Log("setEnvironmentOrigin not reproduced");
    }
    // trimLoopingSounds (maxSoundsAllowed) over the game (adv::TrimLoopingSounds).
    void TrimSounds(int32_t max) { adv::TrimLoopingSounds(EnvWorld(), envSounds, max); }

    // The screen.
    ui::advmap::AdvMapSprites sprites;
    std::array<uint8_t, 256> cloudType{};
    std::array<uint8_t, 10> terrainMusic{};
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
    int32_t scrollSpeed = 1;
    uint32_t lastScroll = 0;

    // The human's turn.
    play::HumanTurn* human = nullptr;
    std::unique_ptr<AppVisitWindows> visitWindows;
    ui::screens::HeroScreenState heroScreen;
    ui::screens::OverviewState overview;  // the kingdom overview's globals (they outlive the window)
    void Overview(int32_t& action, int32_t& town);
    int TownScreen(int32_t town);
    void HeroScreen(int32_t hero);
    map::OwnedArtifactContext ownedArtifacts;
    game::HeroWorld heroWorld;
    uint32_t lastTarget = 0xffffffffu;
    int humanTurns = 0, aiTurnCount = 0;
    bool leave = false;  // the turn ended
    bool quitToMenu = false;
    bool advManagerActive = false;  // the adventure manager's status is STATUS_ACTIVE (in the executive's loop)

    void Redraw();
    void RefreshWorld(int32_t player);
    void SelectHero(int32_t hero);
    void CenterOn(int x, int y, int z);
    void SyncView();
    void RouteArrows();
    std::vector<uint16_t> route;
    std::vector<uint32_t> routeDrawnPath;  // g_searchArray's path the arrows were made from
    std::array<int32_t, 3> routeDrawnHero{};  // and the hero's id, movement and maximum (the arrows' colours)
    bool routeDrawnValid = false;
    // A walk keeps the route's arrows as showRoute built them before it (the original's array), less the cells it
    // stepped onto (moveHero's *getRouteArrayPtr(next) = 0); the route is rebuilt from the search otherwise.
    bool walking = false;
    // processHover's world.
    ui::advmap::HoverTexts hoverTexts;
    ui::advmap::HoverWorld hover;
    ui::advmap::HoverControl hoverControl;
    ui::advmap::HoverHost hoverHost;
    std::vector<std::string> bankNames;
    // The quests' texts (setDefaultText's context over this game): the hover line, quickInfo and the quest log.
    map::QuestTextContext questCtx;
    bool hoverRefused = false;
    void SetupHover();
    void Hover(int mx, int my);
    void OpenScreen(int32_t player);
    void CloseScreen();
    void InitialOrigin();
    adv::HeroContextWorld* openContext = nullptr;  // advManager::open's hero context (the start of the game)
    bool routeButton = false;  // the route's redraw sets the move button (showRoute's changeButton)
    void ReportFailure(const char* what);

    // advManager's input (h3/adv/adv_manager.h).
    adv::AdvInputState input;
    adv::AdvInputWorld inWorld;
    std::vector<const char*> generalLines;
    void PullInput();
    void PushInput();
    void InputWorld();
    const map::MapCell* HoverCell() const;
    void SaveGame();
    int lastImHover = -1;  // g_lastImHoverId 0x65f46c (the adventure options' hover latch)
    // The quick views' world with the adventure manager's fields (h3/ui/screens/quick_views.h).
    ui::screens::QuickViewWorld QuickViews();
    void QuickInfo(int x, int y, int z);
    // advManager::checkCastSpell with the spells' windows (viewWorld: advManager::viewWorld's window, the input's).
    void CastSpell(const std::function<void(int32_t spell, int32_t level)>& viewWorld);
    void PickCell(int32_t spell, play::HumanTurn::SpellWindows& out);
    int32_t PickTown(const std::vector<int32_t>& towns);
    int CastleGate(int town);
    // The chat line (g_chatMan): the turn timer's warnings (h3/adv/turn_duration.h) go there.
    ui::advmap::ChatManager chat;
    ui::advmap::ChatHost chatHost;
    void TurnTimerPoll();
    // The sound calls the ported steps leave to the screen, made from the 60 ms poll of a local human's screen when
    // their trigger is seen there:
    //  - soundManager::switchAmbientMusic GOG 0x59a1e0 with g_terrainMusicIds[terrain] where a step or a context
    //    changes m_lastTerrain (hero_context.cpp, adv_step.cpp);
    //  - advManager::setEnvironmentOrigin GOG 0x4183d0 of the view's centre where setHeroContext / setTownContext
    //    (reset 1) and moveHero's step (reset 0) move it.
    void FollowTerrainMusic();
    int32_t musicTerrain = -1;
    uint32_t envCenter = 0xffffffffu;
    void WalkStep();
    void AnimateMove(int direction, int dx, int dy);
    void MapDraw();
    void AdvUpdateScreen();
    void WalkEnded();
    void ComputerStep(int32_t hero);
    // game::showComputerScreen / cancelComputerScreen / waitForPlayer's world (h3/ui/advmap/computer_screen.h).
    ui::advmap::ComputerScreen ComputerScreenWorld();
    void WaitForPlayer(const std::string& text, int32_t player);

    // --- the network game (app/net: remote.cpp's and advmgr.cpp's network parts over the session) ---
    // CAdvMgrNetMsgHandler GOG 0x405e30 (the adventure manager's handler while its game runs).
    h3::net::AdvMgrNetMsgHandler netHandler;
    bool netReceived = false;  // a game came in (RS_GAME_TRANSMIT_INIT): the screen ends and starts again with it
    int netHandling = 0;       // NetPoll is handling a message: the session's mirror holds the game (no sync)
    // The session's mirror (NetGameState: the players' records, the dead flags, the calendar, the seats) from the
    // game, and what the session's handlers changed in it (a dropped player's seat, the end of the game) back.
    void NetSync();
    void NetSyncBack();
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
        if (td.mpProtocol == 3) {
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
    data.adventureControl = app.adventureControl;  // g_thisNetGotAdventureControl: checkEndGame acts only with it
    // A network game: the victory checks' messages and the map changes go to the session (app/net).
    if (Net(app).RemoteOn()) {
        NetSession& net = Net(app);
        data.remoteOn = true;
        data.victoryNet.transmit = [&net](const std::vector<uint8_t>& m, int32_t toWho) {
            net.Transmit(reinterpret_cast<const h3::net::NetMsg*>(m.data()), toWho, false, true);
        };
        data.victoryNet.remoteDeadPlayerExit = [&net](int32_t player, uint8_t show) {
            h3::net::HandleRemoteDeadPlayerExit(net.st, net, player, show);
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
    th.answer = [this](const game::EndGameDialog& e) -> int32_t {
        dialogs.clear();
        return app.ShowRecordedDialog(e, [this](int32_t town) { return TownScreen(town); });
    };
    th.levelUp = [this](const game::HeroState& h, int32_t primary, int32_t icon1, int32_t icon2) -> int32_t {
        // hero::checkLevel's window: launchSample("nwherolv.82m", -1, 3), TLevelUpWindow(hero, primary, icon1, icon2)
        // with doModal(0); its g_dialogDeadline: 15 s with the turn timer close (the solo seat's 2 s: no solo play
        // here). The dialog return: 2010 / 2011 the skill, 9999 the timeout.
        if (app.av)
            app.av->LaunchSample("nwherolv.82m", -1, 3);
        else
            app.Stub("launchSample nwherolv.82m");
        if (human) g.lastSeed = human->LevelSeed();  // checkLevel's sRand seed, as the original's global holds it
        ui::screens::LevelUpTimes times;  // the constructor's g_dialogDeadline (no solo seat in h3_game)
        times.remoteOn = app.world.remoteOn;
        times.currentLocalHuman = app.world.LocalHuman(app.world.currentPlayer);
        times.turn = &app.turnDuration;
        times.turnWorld = app.TurnWorld();
        const uint32_t deadline = ui::screens::LevelUpDeadline(0, times);
        ui::screens::LevelUpWindow window(app.world, h, primary, icon1, icon2, deadline);
        window.DoModal(false);
        return app.ui.wm->dialogReturn;
    };
    th.extendedDialog = [this](const std::string& text, const std::vector<std::pair<int32_t, int32_t>>& rewards) {
        app.RunExtendedDialog(text, rewards);  // extendedDialog(text, rewards, -1, -1, 0)
    };
    th.onHeroStep = [this](int32_t hero) { ComputerStep(hero); };
    th.humanCombat = [this](const adv::VisitWorld::HumanBattle& b) {  // the combat screen (app/combat.cpp)
        CombatHostData host;
        host.app = &app;
        host.game = &g;
        host.ai = &data;
        host.stats = &stats;
        host.localPlayer = app.lobby.localGamePos;
        host.owned = &ownedArtifacts;
        // executive::callManager GOG 0x4b0c70 (h3/ui/executive.h) from the adventure manager: it is suspended, the combat
        // manager runs (RunHumanBattle), then on the return to the adventure manager redrawAdvScreen(1, 0), forceNewHover
        // (the hover cell forgotten, processHover at the pointer), overrideBottomView(BOTTOM_VIEW_DEFAULT, -1) and the
        // fade in when the screen waits for it, kbChangeMenu(g_dfltMenu) GOG 0x4f8180 (the window's menu bar).
        // sleepAllWidgets is not modelled.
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
            void MainLoop() override { result = RunHumanBattle(data, battle); }
            void AdvSuspended() override { gm.view.heroLogoShowing = 0; }
            void AdvRestored() override {
                if (!gm.window) return;
                gm.Redraw();
                gm.app.KbChangeMenu(gm.app.menuBar.defaultMenu);
                gm.session.adv.lastHoverX = -1;
                gm.view.lastHoverX = -1;
                int mx = 0, my = 0;
                gm.app.MouseCoords(mx, my);
                gm.Hover(mx, my);
                ui::advmap::OverrideBottomView(gm.bv, gm.window->world, ui::advmap::BottomViewState::kDefault, -1);
                if (gm.app.wm->waitingForFadeIn) gm.app.wm->FadeScreen(0, 4, false);
            }
        } call(*this, host, b);
        app.executive.current = &app.advNode;  // the adventure manager dispatches the visit
        app.executive.CallManager(call, &app.combatNode);
        return call.result;
    };
    // doNewTurn's screen part: the view at the turn's start and the new turn's bottom view ("day N", 3 seconds).
    tt.newTurnScreen = [this] {
        if (!window) return;
        RefreshWorld(st.currentPlayer);
        InitialOrigin();
        Redraw();
        ui::advmap::OverrideBottomView(bv, window->world, ui::advmap::BottomViewState::kNewTurn, -1);
        ui::advmap::UpdBottomView(bv, *window, true, true, false);
        app.wm->UpdateScreen(0, 0, 800, 600);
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
    // The turn timer: the lobby's duration (updateTurnDuration in beginNewGame / beginSavedGame: setDuration), cleared
    // at a local human's turn end and started before its doNewTurn (game::nextPlayer).
    app.turnDuration.SetDuration(app.lobby.turnDurationMs);
    tt.turnDurationClear = [this] { app.turnDuration.Clear(); };
    tt.turnDurationStart = [this] { app.turnDuration.Start(app.TurnWorld()); };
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
            app.adventureControl = net.st.thisNetGotAdventureControl != 0;
            NetSync();
            return net.TransmitSaveGame(toWho, 0, true, makeOrig) ? 1 : 0;
        };
        // updateRadar(1, 1, 0, 0, 0) is the screen's.
    }
    chatHost.time = [this] { return app.Time(); };
    chatHost.samplePlaying = [](uint32_t) { return false; };
    chatHost.memorySample = [](int) { return 0u; };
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
    dc.checkEndGame = [] { return 0; };
    aiTurns = play::AiTurns(st, data, session, th);

    // The screen's DEFs and tables.
    ui::advmap::ConstructAdvMapView(view, sprites, world.completeDrawEnabled);  // advManager::advManager GOG 0x406df0
    if (!ui::advmap::LoadAdvMapSprites(d.rc, sprites)) app.Log("some adventure map sprites are missing");
    // Both exe layouts (the tables were read for the GOG exe only: with HD Mod's exe every shroud cell was the full
    // shroud frame - hard fog edges - and the terrain music ids were zero).
    if (const uint8_t* p = d.exe.At(kCloudType, 256)) std::memcpy(cloudType.data(), p, 256);
    if (const uint8_t* p = d.exe.At(kTerrainMusic, 10)) std::memcpy(terrainMusic.data(), p, 10);
    for (const std::string& line : d.general) generalLines.push_back(line.c_str());
    return true;
}

void Game::RefreshWorld(int32_t player) {
    world.game = &g;
    world.sprites = &sprites;
    world.screen = &app.ui.Screen();
    world.blend = app.ui.blend;
    world.systemPalette = &app.data.systemPalette;
    world.cloudType = cloudType.data();
    world.mapWidth = g.map.scenario.mapWidth;
    world.mapHeight = g.map.scenario.mapHeight;
    world.visibilityBit = uint8_t(session.visibilityBit);
    world.currentPlayer = st.currentPlayer;
    world.localPlayer = player;
    const map::PlayerState& ps = g.players[size_t(player)];
    world.currentHero = g.players[size_t(st.currentPlayer)].currentHero;
    world.localHero = ps.currentHero;
    world.currentPlayerHuman = g.players[size_t(st.currentPlayer)].human != 0;
    world.currentPlayerLocalHuman = world.currentPlayerHuman && st.currentPlayer == player;
    world.radarRect = {630, 26, 144, 144};
    world.res = &app.data.rc;
    world.updateScreen = [this](int x, int y, int w, int h) { app.wm->UpdateScreen(x, y, w, h); };
    world.pollSound = [] {};
    world.netPopupBlocks = [] { return false; };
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
    app.world.watchPlayer = td.mpProtocol == 3 ? session.curWatchPlayer : player;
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
}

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
    view.cursorSequence = ui::advmap::StandSequence(a.cursorDirection);
    view.showRoute = a.routeShown;
    view.movingObjectIndex = a.movingObjectIndex;
    view.movingObjectSequence = a.movingObjectSequence;
    view.movingObjectFrame = a.movingObjectFrame;
}

// showRoute's arrows from the path the ported context built (h3/adv/hero_context.h ShowRoute: seedTo, buildPath into
// g_searchArray): the steps' directions from each cell's parent, the costs from the cells' spent points.
void Game::RouteArrows() {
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
        routeDrawnValid = false;
        std::fill(route.begin(), route.end(), uint16_t(0));
        view.showRoute = 0;
        // showRoute's changeButton without a route: its hideRoute(_, 1, 1) dims the move button.
        if (routeButton) app.wm->BroadcastMessage(ui::kMsgWidget, 5, adv::kAdvMoveId, 0x4008);
        return;
    }
    // The arrows stay as they were made until buildPath writes another path (the original draws them from the arrays
    // showRoute filled): the hover's seedTo after a reseed (the hero screen's) rewrites g_searchArray's cells but not
    // its path, and the arrows rebuilt from those cells vanished on the next redraw.
    std::array<int32_t, 3> heroKey{-1, 0, 0};
    {
        const int32_t id = g.players[size_t(world.localPlayer & 7)].currentHero;
        if (id >= 0 && size_t(id) < g.heroes.size()) heroKey = {id, g.heroes[size_t(id)].movement, g.heroes[size_t(id)].maxMovement};
    }
    if (routeDrawnValid && routeDrawnPath == session.search.path && routeDrawnHero == heroKey) {
        view.showRoute = 1;
        return;
    }
    routeDrawnValid = true;
    routeDrawnPath = session.search.path;
    routeDrawnHero = heroKey;
    const adv::SearchArray& sa = session.search;
    auto unpack = [](uint32_t o) {
        auto sx = [](uint32_t v, int bits) { return int(int32_t(v << (32 - bits)) >> (32 - bits)); };
        return Point::Make(sx(o, 10), sx(o >> 16, 10), sx(o >> 26, 4));
    };
    std::vector<int> steps;
    std::vector<int> costs;
    for (uint32_t index : sa.path) {
        if (index >= sa.cells.size()) return;
        const adv::PathCell& c = sa.cells[index];
        const Point to = unpack(c.pos), from = unpack(c.parent);
        int dir = -1;
        for (int d = 0; d < 8; ++d)
            if (from.x + ui::advmap::kDirectionSteps[d][0] == to.x && from.y + ui::advmap::kDirectionSteps[d][1] == to.y) dir = d;
        if (dir < 0) return;
        steps.push_back(dir);
        costs.push_back(c.cost);
    }
    // The costs of the steps, the first step first (the path holds the last step first).
    std::vector<int> stepCost(costs.size());
    for (size_t i = 0; i < costs.size(); ++i) stepCost[i] = costs[i] - (i + 1 < costs.size() ? costs[i + 1] : 0);
    size_t next = costs.size();
    advHost.seedTo = [](Point) {};
    advHost.buildPath = [&steps] { return int(steps.size()); };
    advHost.pathSteps = [&steps] { return steps; };
    advHost.terrainCost = [&stepCost, &next](const game::HeroState&, Point, int, int) {
        return next > 0 ? stepCost[--next] : 0;
    };
    ui::advmap::ShowRoute(view, world, control, advHost, false, false, routeButton);
    advHost.buildPath = nullptr;
    advHost.pathSteps = nullptr;
    advHost.terrainCost = nullptr;
}

void Game::Redraw() {
    SyncView();
    RefreshWorld(world.localPlayer);
    RouteArrows();
    ui::advmap::RedrawAdvScreen(view, world, advHost, app.data.playerPalette, true, false);
}

// The view centred on a cell (setHeroContext / setTownContext move the origin there: the cell - (9, 8)).
void Game::CenterOn(int x, int y, int z) { view.radarOrigin = Point::Make(x - 9, y - 8, z); }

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
    for (int p = 0; p < 8; ++p) w.teams[size_t(p)] = int8_t(g.map.header.U8(0x0d + size_t(p)));
    w.foregroundApp = true;
    const game::Config& config = app.data.early.startup.prefs.config;  // g_config
    w.noSound = !app.av;                // g_noSound: no playback host, no sound
    w.musicVolume = config.musicVolume;  // g_config.m_musicVolume
    w.showRouteOption = config.showRoute != 0;
    w.moveReminder = config.moveReminder != 0;
    w.curWatchPlayer = session.curWatchPlayer;
    w.topHero = window ? window->topHero : 0;
    w.topTown = window ? window->topTown : 0;
    // processKeyPress's first test reads m_advWindow->m_chatEdit->m_hasFocus: the keys typed into the chat line are not
    // the map's hot keys.
    w.chatHasFocus = window && window->chatEdit && window->chatEdit->hasFocus;
    w.radar = {630, 26, 144, 144};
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
void Game::FollowTerrainMusic() {
    if (!app.av || !window) return;
    const int32_t t = session.adv.lastTerrain;
    if (t == musicTerrain) return;
    const bool first = musicTerrain < 0;
    musicTerrain = t;
    if (!first && t >= 0 && t < int32_t(terrainMusic.size())) app.av->SwitchAmbientMusic(terrainMusic[size_t(t)]);
    const uint32_t o = session.adv.radarOrigin;
    const uint32_t center = adv::MakePoint(adv::PointX(o) + 9, adv::PointY(o) + 8, adv::PointZ(o));
    if (center != envCenter) {
        const bool jump = envCenter == 0xffffffffu || adv::PointZ(center) != adv::PointZ(envCenter);
        envCenter = center;
        EnvironmentOrigin(adv::PointX(center), adv::PointY(center), adv::PointZ(center), jump ? 1 : 0);
    }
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
    qw.curWatchPlayer = session.curWatchPlayer;
    qw.netLocalGamePos = world.localPlayer;
    qw.debugViewAll = view.debugViewAll != 0;
    const uint32_t o = session.adv.radarOrigin;
    auto sx = [](uint32_t v, int bits) { return int(int32_t(v << (32 - bits)) >> (32 - bits)); };
    qw.radarOriginX = sx(o, 10), qw.radarOriginY = sx(o >> 16, 10), qw.radarOriginZ = sx(o >> 26, 4);
    return qw;
}

// advManager::quickInfo (h3/ui/advmap/adv_hover.h QuickInfoText): the text sized by getQuickviewSize and shown as
// normalDialog(text, 4, x, y).
void Game::QuickInfo(int x, int y, int z) {
    SyncView();
    RefreshWorld(world.localPlayer);
    hover.netLocalGamePos = world.localPlayer;
    hover.curWatchPlayer = session.curWatchPlayer;
    const std::optional<std::string> text = ui::advmap::QuickInfoText(world, hover, view.radarOrigin, x, y, z);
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
    app.RunNormalDialog(a);
}

// sendChat GOG 0x5547c0 (h3/ui/advmap/adv_chat.h SendChat): the line into the chat list with the local player's name
// - game::getPlayerName, which gives a human still named "Player" its colour's name in the game too.
// not ported (the network's): transmitRemoteData of the CChatMsg / CPingMsg (nothing is sent outside a network game).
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
    const int r = gm.human->CheatCode(chatString, hooks);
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
    ui::advmap::CompleteDraw(view, world, false);
    AdvUpdateScreen();
}

// advManager::updateScreen(0, 0) GOG 0x40f270 inside a command (the view holds the animation counter there): the map's
// rectangle, the animation tick when its timer is past (at least 180 ms on), process1WindowsMessage.
void Game::AdvUpdateScreen() {
    app.wm->UpdateScreen(0, 8, 0x260, 0x220);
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
void Game::WalkEnded() {
    walking = false;
    routeButton = true;
    RouteArrows();
    routeButton = false;
}

// advManager::animateMove GOG 0x480380's frames (the logic has moved the hero and the origin): startCursor(direction)'s
// walk sequence (hs_walk_*: the stand sequence + 5), the view scrolled from the old cell in steps of the walk speed
// (g_walkSpeedPixels 0x63d6c8, the 10-pixel speed's middle step 12) with completeDraw(0), the map's update (0, 8, 608,
// 544) and GameTime::delayTil (g_scrollDelayValues 0x63d6dc) each frame; the instant speed draws once.
void Game::AnimateMove(int direction, int dx, int dy) {
    static const int kWalkPixels[5] = {2, 8, 10, 16, 32};
    static const int kDelays[5] = {100, 50, 50, 50, 100};
    static const int kStart[3] = {-32, 0, 32};
    constexpr int kInstant = 4, kIrregular = 10, kIrregularMiddle = 12, kTile = 32;
    SyncView();
    RefreshWorld(world.localPlayer);
    RouteArrows();
    view.cursorSequence = ui::advmap::StandSequence(direction) + 5;
    view.heroMoving = 1;
    view.scrollX = view.scrollY = 0;
    const int speed = app.data.early.startup.prefs.config.walkSpeed[1];
    if (speed == kInstant || speed < 0 || speed > kInstant) {
        ui::advmap::CompleteDraw(view, world, false);
        app.wm->UpdateScreen(0, 8, 608, 544);
    } else {
        const int step = kWalkPixels[speed], iterations = kTile / step;
        view.scrollX = kStart[dx + 1];
        view.scrollY = kStart[dy + 1];
        for (int i = 0; i < iterations; ++i) {
            const uint32_t next = app.Time() + uint32_t(kDelays[speed]);
            const int by = step == kIrregular && i == 1 ? kIrregularMiddle : step;
            view.scrollX -= dx * by;
            view.scrollY -= dy * by;
            ui::advmap::CompleteDraw(view, world, false);
            app.wm->UpdateScreen(0, 8, 608, 544);
            app.ui.DelayTil(next);
        }
    }
    view.heroMoving = 0;
    session.adv.cursorFrameCount = view.cursorFrameCount;
}

// A computer's step on the screen when the local human sees the hero's cell and the computers' turns are not blacked
// out (g_config's "Blackout Computer"): the view centred on the hero for the step, at the "Computer Walk Speed". The
// original draws the step's frames inside moveHero (not ported); the view's origin is put back after the drawing.
void Game::ComputerStep(int32_t hero) {
    if (!window || hero < 0 || size_t(hero) >= g.heroes.size()) return;
    const game::Config& config = app.data.early.startup.prefs.config;
    if (config.blackoutComputer) return;
    const game::HeroState& h = g.heroes[size_t(hero)];
    const std::vector<uint8_t>& tv = g.map.map.body.tileVision;
    const size_t at = (size_t(h.z) * size_t(world.mapHeight) + size_t(h.y)) * size_t(world.mapWidth) + size_t(h.x);
    if (h.x < 0 || h.y < 0 || h.z < 0 || at * 2 + 1 >= tv.size()) return;
    const uint16_t seen = uint16_t(tv[at * 2] | tv[at * 2 + 1] << 8);
    if (!(seen & (1u << (world.localPlayer & 7)))) return;
    const uint32_t origin = session.adv.radarOrigin;
    session.adv.radarOrigin = adv::MakePoint(h.x - 9, h.y - 8, h.z);
    Redraw();
    session.adv.radarOrigin = origin;
    const int speed = config.walkSpeed[0];
    static const uint32_t kStepMs[4] = {200, 130, 80, 40};
    const uint32_t until = app.Time() + kStepMs[speed >= 0 && speed < 4 ? speed : 1];
    while (int32_t(app.Time() - until) < 0) app.ProcessWindowsMessage();
}

ui::advmap::ComputerScreen Game::ComputerScreenWorld() {
    ui::advmap::ComputerScreen c;
    c.window = window.get();
    c.bottomView = &bv;
    c.completeDrawEnabled = &session.adv.completeDrawEnabled;
    c.blackoutComputer = app.data.early.startup.prefs.config.blackoutComputer != 0;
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
    // The sounds (stopMP3 GOG 0x59b010, loadPlaySample GOG 0x59a470 of NewWeek.wav, waitEndSample GOG 0x59a4c0) are
    // the sound manager's (not ported here).
    c.loadPlaySample = [this](const char* name) {
        app.Stub(std::string("loadPlaySample ") + name);
        return uint64_t(0);
    };
    return c;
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
    RefreshWorld(td.mpProtocol == 3 ? ScreenPlayer() : world.localPlayer);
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
    if (hero < 0) return;
    int32_t spell = ui::kReturnCancel;
    {
        ui::screens::SpellbookWindow book(app.world, hero, nullptr, ui::screens::kContextAdventure, -1);
        book.DoModal(false);
        spell = app.wm->dialogReturn;
    }
    play::HumanTurn::SpellWindows c;
    c.spell = spell;
    c.viewWorld = viewWorld;
    c.pickCell = [this](int32_t s, play::HumanTurn::SpellWindows& out) { PickCell(s, out); };
    c.pickTown = [this](const std::vector<int32_t>& towns) { return PickTown(towns); };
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
        app.wm->UpdateScreen(0, 8, 0x260, 0x220);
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
    ui::screens::TownGateWindow w(app.world, true);
    for (const int32_t t : towns) w.AddTown(t);
    const int chosen = w.Run();
    for (size_t i = 0; i < towns.size(); ++i)
        if (towns[i] == chosen) return int32_t(i);
    return -1;
}

// townManager::doTownGate GOG 0x5d8480: TTownGateWindow(0) with setWinText(24) over the local player's other Inferno
// towns with the Castle Gate and no visitor, then the visitor's move (HumanTurn::TownCastleGate). The town viewed
// afterwards.
int Game::CastleGate(int town) {
    if (!human) return town;
    ui::screens::TownGateWindow w(app.world, false);
    ui::screens::SetWinText(app.world, w, 24);
    const std::vector<int32_t> towns = human->TownGateTowns(town);
    for (const int32_t t : towns) w.AddTown(t);
    const int chosen = w.Run();
    int32_t index = -1;
    for (size_t i = 0; i < towns.size(); ++i)
        if (towns[i] == chosen) index = int32_t(i);
    const int32_t to = human->TownCastleGate(town, index);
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
        f();
        gm.PullInput();
        // g_gameOver as advManager::main reads it after the command (its end: the executive's loop terminated): a
        // walk's battle or visit whose checkEndGame ends the game.
        gm.inWorld.gameOver = gm.human && gm.human->GameOver() ? 1 : 0;
    }
    void Report(int r) {
        if (r == map::kNotReproduced) gm.ReportFailure(gm.human->failed());
        if (r == play::kStop) gm.leave = true;
    }

    bool IsMultiplayer() override { return false; }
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
    void NextPlayer() override { gm.leave = true; }  // play::RunGame runs game::nextPlayer after the turn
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
        gm.session.adv.radarOrigin = adv::MakePoint(o.x, o.y, o.z);
        gm.PullInput();
    }
    void SwitchAmbientMusic(int32_t music) override {
        if (gm.app.av) gm.app.av->SwitchAmbientMusic(music);
    }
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
    void WmUpdateScreen(int x, int y, int w, int h) override { gm.app.wm->UpdateScreen(x, y, w, h); }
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
        Command([&] { Report(gm.human->SelectHero(hero)); });
        // setHeroContext's screen part with drawChanges: the spell and sleep buttons by the hero, hideRoute(0, 0, 1) and
        // showRoute(0, 0, 1) setting the move button (the route's redraw).
        if (gm.window) {
            gm.window->UpdateSpellButton(hero);
            gm.window->SetSleepImage(gm.g.heroes[size_t(hero)].isSleeping ? 1 : 0);
            gm.window->UpdateSleepButton(hero);
        }
        gm.routeButton = true;
        gm.Redraw();
        gm.routeButton = false;
    }
    void SetTownContext(int32_t town, bool, bool) override {
        if (town == -1) return;
        Command([&] { Report(gm.human->SelectTown(town)); });
        // setTownContext's screen part (a local human): the spell and sleep buttons without a hero, hideRoute(0, 0, 1)
        // dims the move button; redrawAdvScreen.
        if (gm.window) {
            gm.window->UpdateSpellButton(-1);
            gm.window->UpdateSleepButton(-1);
        }
        Broadcast(ui::kMsgWidget, 5, adv::kAdvMoveId, 0x4008);
        gm.Redraw();
    }
    // doAdvCommand's arms through the turn's commands (each runs doEvent itself: no event cell comes back).
    int32_t DoAdvCommand(uint32_t& triggerPoint) override {
        triggerPoint = adv::MakePoint(-1, 0, 0);
        const int32_t command = gm.input.advCommand;
        Command([&] {
            bool moved = false;
            switch (command) {
            // The walk arms end, after the event (a battle, a visit), with soundManager::switchAmbientMusic GOG 0x59a1e0
            // of g_terrainMusicIds[m_lastTerrain] (the terrain's music back after a battle's): the playback host's.
            case adv::kAdvCommandMoveHero:
                gm.walking = true;
                Report(gm.human->MoveHero(gm.input.lastMapHover, moved));
                gm.walking = false;  // the route's end was drawn before the event (HumanTurn::routeEnded)
                if (gm.app.av) gm.app.av->AdjustTerrainMusic();
                break;
            case adv::kAdvCommandWalkRoute:
                gm.walking = true;
                Report(gm.human->WalkRoute(moved));
                gm.walking = false;
                if (gm.app.av) gm.app.av->AdjustTerrainMusic();
                break;
            case adv::kAdvCommandViewHero: {
                // heroView 0x4e1800: the adventure map's part (the current hero demobilized, then reseed and the
                // hero's maximum movement) around the window.
                const std::optional<int32_t> hero = gm.human->HeroScreenOpen();
                if (!hero) {
                    Report(map::kNotReproduced);
                    break;
                }
                if (*hero != -1) gm.HeroScreen(*hero);
                Report(gm.human->HeroScreenClose());
                break;
            }
            case adv::kAdvCommandViewTown:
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
                if (gm.app.av) gm.app.av->AdjustTerrainMusic();  // the arm's switchAmbientMusic (the host's)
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
        gm.input.advCommand = -1;
        gm.input.lastHoverX = gm.input.lastHoverY = -1;
        gm.Redraw();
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
    int32_t MoveHero(int32_t, bool, uint32_t& triggerPoint) override {
        triggerPoint = adv::MakePoint(-1, 0, 0);
        const int32_t id = gm.g.players[size_t(gm.st.currentPlayer)].currentHero;
        if (id < 0 || size_t(id) >= gm.g.heroes.size()) return -1;
        const game::HeroState& h = gm.g.heroes[size_t(id)];
        const uint32_t target = adv::MakePoint(h.destX, h.destY, h.destZ);
        Command([&] {
            bool moved = false;
            Report(gm.human->MoveHero(target, moved));
        });
        gm.Redraw();
        return -1;
    }
    void ProcessSearch(int, int, int) override {
        Command([&] { Report(gm.human->Dig()); });
        gm.Redraw();
    }
    void ViewPuzzle() override {
        Command([&] { Report(gm.human->ViewPuzzle(gm.visitWindows.get())); });
        gm.Redraw();
    }
    // advManager::viewWorld GOG 0x5fbf90 (whatToDraw, level): the reveal switch, VWsymbol.def and the 64 x 64 scratch
    // bitmap, the hero demobilized, the window (h3/ui/screens/view_world.h) over the map's centre with the view's
    // drawing, then the radar and the adventure screen back (ViewWorldWindow). The colour cycling and g_combatActive
    // are not modelled.
    void ViewWorld(int what, int mastery) override { ViewWorldWindow(what, mastery, true); }
    // demobilize: advManager::viewWorld's own demobilizeCurrHero (the spells' cast has done it in its context).
    void ViewWorldWindow(int what, int mastery, bool demobilize) {
        // advManager::viewWorld GOG 0x5fbf90's callees: ResourceManager::GetSprite 0x55c7b0, Bitmap16Bit::Bitmap16Bit
        // 0x44df70, TViewWorldWindow 0x5fa600 (CAdvPopup::~CAdvPopup 0x41b120 with it), advManager::vwCompleteDraw
        // 0x5fc4c0 and advManager::updateRadar 0x413790 / 0x412c40 through the view (VwCompleteDraw, UpdateRadar).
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
        gm.world.inViewWorld = 1;  // g_inViewWorld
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
        h.fadeScreen = [] {};
        const uint32_t o = gm.session.adv.radarOrigin;  // getMapCenter: the origin + (9, 8)
        auto sx = [](uint32_t v, int bits) { return int(int32_t(v << (32 - bits)) >> (32 - bits)); };
        ui::screens::RunViewWorld(gm.app.world, h, sx(o, 10) + 9, sx(o >> 16, 10) + 8, sx(o >> 26, 4));
        gm.world.inViewWorld = 0;
        gm.SyncView();
        ui::advmap::UpdateRadar(gm.view, gm.world, false, true, vs.viewMines, vs.viewHeroes, vs.viewTowns);
        gm.app.ui.Dispose(const_cast<res::Def*>(vs.icons));
        gm.Redraw();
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
            std::string text;
            if (game::VictoryConditionText(gm.g, vc, text) == 0) d.victoryText = text;
            else app.Log("getVictoryConditionText not reproduced");
            if (game::LossConditionText(gm.g, vc, text) == 0) d.lossText = text;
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
    void QuestLog(int32_t player) override { gm.app.QuestLog(player); }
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
            ui::screens::SystemOptionsWorld o;
            o.config = &gm.app.data.early.startup.prefs.config;
            o.tutorial = gm.g.tutorial;
            o.writePrefs = [this] { gm.app.WritePrefs(); };
            // g_soundManager->m_ds: without a driver a volume raised from 0 shows "sound unavailable".
            o.soundAvailable = gm.app.av && gm.app.av->SoundActive();
            if (Av* av = gm.app.av.get()) {
                o.clickSample = [av] { av->ClickSound(); };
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
            if (!gm.app.opt.headless) o.openMods = [this] { gm.app.OpenModsWindow(); };  // the mod version's Mods button
            ui::screens::SystemOptionsWindow w(gm.app.world, o);
            w.DoModal(false);
        }
        int32_t& DialogReturn() override { return gm.app.wm->dialogReturn; }
        void ViewWorld(int a, int b) override { in.ViewWorld(a, b); }
        void ViewPuzzle() override { in.ViewPuzzle(); }
        void PlayRecordedEvents() override {  // game::playRecordedEvents: HumanTurn::ReplayEvents (h3/adv/event_replay.h)
            in.Command([&] { in.Report(gm.human->ReplayEvents(gm.app.data.early.startup.prefs.config.walkSpeed[0])); });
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
    bool SystemOptions() override {
        OptionsHost h(*this);
        return ui::advmap::DoSystemOptions(h, OptionsState(&gm.app.data.early.startup.prefs.config.walkSpeed[1]));
    }
    void TrimLoopingSounds(int max) override { gm.TrimSounds(max); }
    void Overview(int32_t& action, int32_t& town) override { gm.Overview(action, town); }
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

// advManager as an executive manager: its main for a human's turn.
class AdvManager : public ui::screens::Manager {
public:
    explicit AdvManager(Game& gm) : game(gm), host(gm) {}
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
    if (std::getenv("H3_GAME_TRACE") && msg.id && msg.id != kMsgMouseMove)
        gm.app.Log("adv msg " + std::to_string(msg.id) + " " + std::to_string(msg.codeX) + " " + std::to_string(msg.codeY) +
                   " at " + std::to_string(msg.mouseX) + "," + std::to_string(msg.mouseY));
    // A mod's quick panel on its hotkey (docs/mod-settings.md 14.1; not in the headless stands: their screens are
    // compared with the original's).
    if (msg.id == kMsgKeyDown && !gm.app.opt.headless && gm.app.OpenModPanelForKey(msg.codeX)) return kConsume;
    gm.PullInput();
    gm.InputWorld();
    gm.inWorld.turnExpired = gm.app.TurnExpired();  // g_turnDuration.isExpired()
    const int r = adv::AdvMain(gm.input, gm.inWorld, host, msg);
    gm.PushInput();
    if (gm.input.refused) {
        gm.ReportFailure(gm.input.refused);
        gm.input.refused = nullptr;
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
// the map view's (LoadAdvMapSprites); not ported: the sounds (adjustSoundVolumes, getCursorSampleSet), the AI music,
// setNoDialogMenus, fadeScreen.
void Game::OpenScreen(int32_t player) {
    // Its computer arm before the screen: game::turnOnAIMusic (the AI theme's random draw) and setNoDialogMenus(0)
    // (the Windows menus: not ported) for a current player not a local human - a hot-seat save loaded on a
    // computer's turn, a network game opened on another seat's turn.
    {
        const size_t cp = size_t(st.currentPlayer & 7);
        const bool localHuman = g.players[cp].human && (!td.remoteOn || st.rest.players[cp].raw[0xe1]);
        if (!localHuman) play::TurnOnAiMusicAtOpen(g);
    }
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
    RefreshWorld(player);
    // The window's function-local statics outlive the game (the next game's window starts with them).
    aw.lastHover = app.advStatics.lastHover;
    aw.elevationLevel = app.advStatics.elevationLevel;
    aw.sleepImage = app.advStatics.sleepImage;
    window = std::make_unique<AdvWindow>(aw);
    app.wm->AddWindow(window.get(), -1, false);
    // A map of one level: the elevation button dimmed (widgetSetStatus(4, 8)).
    if (!g.map.header.HasUnderground()) window->WidgetSetStatus(ui::advmap::kElevationToggleId, ui::kStDimmed);
    advHost.time = [this] { return app.Time(); };
    advHost.processMessage = [this] { app.ProcessWindowsMessage(); };
    advHost.animationTimer = &animationTimer();
    advHost.scrollSpeed = &scrollSpeed;
    advHost.lastScrollTime = &lastScroll;
    advHost.mouseCoords = [this](int& x, int& y) { app.MouseCoords(x, y); };
    advHost.pointerFrame = [this] { return app.pointerFrame; };
    advHost.setPointer = [this](int f) { app.SetPointer(f, 1); };
    advHost.demobilizeCurrHero = [] {};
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
    InitialOrigin();
    app.SetPointer(0, 1);
    // advManager::open GOG 0x406fd0: game::showComputerScreen for a player not of this machine (before the redraw).
    if (!app.world.LocalHuman(st.currentPlayer)) {
        ui::advmap::ComputerScreen c = ComputerScreenWorld();
        ui::advmap::ShowComputerScreen(c);
    }
    Redraw();
    // advManager::open's menus: LoadMenuA again (a multiplayer game's plain menus, else the cheat menus with /cheats),
    // kbChangeMenu(g_dfltMenu) GOG 0x4f8180.
    app.AdvOpenMenus(app.world.remoteOn || app.world.hotseat);  // game::isMultiplayer
    // Its hot seat arm: g_blackoutPlayer (td's), g_completeDrawEnabled of the current player, the first player's
    // blackout and message box - waitForPlayer(text, g_netLocalGamePos) with fadeScreen's wait dropped -,
    // redrawAdvScreen(1, 0) and overrideBottomView(BOTTOM_VIEW_1, -1).
    if (app.world.hotseat) {
        session.adv.completeDrawEnabled = app.world.LocalHuman(st.currentPlayer) ? 1 : 0;
        app.wm->waitingForFadeIn = false;
        // (the current player: on a hot-seat load the screen's player is the last human when a computer plays)
        WaitForPlayer(play::PlayerTurnText(st, td, session, th, st.currentPlayer), st.currentPlayer);
        Redraw();
        ui::advmap::OverrideBottomView(bv, window->world, ui::advmap::BottomViewState::kNewTurn, -1);
    }
    app.mapAnimCounter = &view.animCtr;
    app.redrawMapView = [this] {
        SyncView();
        RefreshWorld(world.localPlayer);
        ui::advmap::CompleteDraw(view, world, false);
        // The windows over the adventure window (an open dialog) drawn again over the map.
        bool above = false;
        for (ui::Window* w = app.wm->headWindow; w; w = w->nextWindow) {
            if (above) w->DrawWindow(false, -65535, 65535);
            if (w == window.get()) above = true;
        }
    };
}

void Game::CloseScreen() {
    app.mapAnimCounter = nullptr;
    app.redrawMapView = nullptr;
    if (!window) return;
    // The bottom view's widgets leave the window while they are in its chain (removeWindow's close empties the chain
    // and ~BottomView would unlink them again).
    window->ClearBottomView();
    app.wm->RemoveWindow(window.get());
    window.reset();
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
    h.switchAmbientMusic = [this](int music) {
        if (app.av) app.av->SwitchAmbientMusic(music);
    };
    h.setEnvironmentOrigin = [this](Point c) { EnvironmentOrigin(c.x, c.y, c.z, 1); };
    // checkDimNextHeroBut GOG 0x419450 (setInitialMapOrigin's end): the next-hero button (11) dimmed unless the current
    // player is the local human with a mobile hero. Only the computer's arm is taken here - a hot-seat save loaded on
    // a computer's turn opens with the button dimmed; a local human's state is set again by the setHeroContext that
    // follows open (its checkDimNextHeroBut), as before.
    h.hasMobileHero = [] { return true; };
    h.nextHeroButton = [this](bool dim) {
        if (window && dim && !app.world.LocalHuman(st.currentPlayer))
            window->WidgetSetStatus(ui::advmap::kNextHeroId, ui::kStUpdate | ui::kStDimmed);
    };
    h.terrainMusic = terrainMusic.data();
    ui::advmap::InitialOriginState s;
    SyncView();
    if (!ui::advmap::SetInitialMapOrigin(view, world, h, s)) app.Log("setInitialMapOrigin not reproduced");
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
        if (ht.TeleportForTest(hero, adv::MakePoint(x, y, z)) != 0) return false;
        CenterOn(x, y, z);
        Redraw();
        return true;
    };
    // The walk shown step by step (the original animates each step's frames: not ported) and its input poll: a key or
    // a mouse button stops it.
    ht.stepShown = [this] { WalkStep(); };
    ht.mapDrawn = [this] { MapDraw(); };
    // advManager::heroLoses after the hero is gone: updateRadar(1, 1, 0, 0, 0) GOG 0x413790, then the adventure
    // window's updateHeroLocators(-1, 1, 1) GOG 0x4032e0 (the list redrawn and shown before a retreat's message).
    ht.heroLostShown = [this] {
        if (!window) return;
        SyncView();
        RefreshWorld(world.localPlayer);
        ui::advmap::UpdateRadar(view, world, true, true, false, false, false);
        window->UpdateHeroLocators(-1, true, true);
    };
    ht.heroContextShown = [this](int32_t hero, bool routeShown) {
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
        app.wm->UpdateScreen(0, 0, 800, 600);
    };
    ht.eventSample = [this](const char* name) {  // advManager::eventSound's launchSample(name, -1, 3)
        if (app.av) app.av->LaunchSample(name, -1, 3);
    };
    ht.environmentOrigin = [this](uint32_t c, int32_t reset) {
        EnvironmentOrigin(adv::PointX(c), adv::PointY(c), adv::PointZ(c), reset);
    };
    ht.routeEnded = [this] { WalkEnded(); };
    ht.walkStarting = [this](bool routeDrawn) {
        if (routeDrawn) MapDraw();
        app.input->Flush();  // hidePointer: the pointer is not drawn here
    };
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
    InitialOrigin();
    app.SetPointer(0, 1);
    Redraw();
    AdvManager manager(*this);
    ui::screens::ExecutiveDialog(app.world, manager);
    human = nullptr;
    app.appSpecificMenuCommand = nullptr;
    app.testTeleport = nullptr;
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
    hover.texts = &hoverTexts;
    hover.drawRolloverText = [this](const std::string& text) {
        if (window) window->SetRolloverLine(text.c_str());
    };
    hoverControl.mapRect = {8, 8, 592, 544};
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
    hoverHost.windowHover = [this](int x, int y) {
        if (window) window->ProcessHover(x, y);
    };
}

void Game::Hover(int mx, int my) {
    if (!window) return;
    hover.netLocalGamePos = world.localPlayer;
    hover.curWatchPlayer = world.localPlayer;
    // setRolloverText's first test reads m_advWindow->m_chatEdit->m_hasFocus: while the chat line (Tab) is typed, the
    // map hover leaves the rollover bar (the edit lies over it at y 556) alone.
    hover.chatHasFocus = window->chatEdit && window->chatEdit->hasFocus;
    hoverControl.curPlayerBit = uint8_t(1u << (st.currentPlayer & 7));
    for (int p = 0; p < 8; ++p) hoverControl.localHuman[size_t(p)] = g.players[size_t(p)].human && app.world.playerIsLocal[size_t(p)];
    SyncView();
    if (!ui::advmap::ProcessHover(view, world, hover, hoverControl, hoverHost, mx, my) && !hoverRefused) {
        hoverRefused = true;
        app.Log("processHover not reproduced (once)");
    }
}

int AppVisitWindows::TownScreen(int32_t town) { return game.TownScreen(town); }

// town::view's window: townManager over the executive (its purchases and commands are h3/town's through the
// contexts). HumanTurn::ViewTown has recorded the visit.
int Game::TownScreen(int32_t town) {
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
    rw.artifacts = &oc;
    rw.rng = &g.rng;
    town::MarketWorld mw;
    mw.game = &g;
    mw.currentPlayer = st.currentPlayer;
    mw.localPlayer = services.localPlayer;
    mw.tables = &app.data.heroTables;
    mw.artifacts = &oc;
    ui::screens::TownScreenWorld tw;
    tw.buildAllBuildings = app.buildAllBuildings != 0;
    tw.recruit = &rw;
    tw.services = &services;
    tw.market = &mw;
    tw.marketState = &visitWindows->MarketState();
    tw.artifacts = &oc;
    app.world.townToView = town;
    app.world.refused = false;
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
    {
        ui::screens::TownManager m(app.world, tw);
        struct Track {  // g_townManager while the screen exists (gameUnsaved GOG 0x4f4310)
            App& app;
            Track(App& a, const int* status) : app(a) { app.townManagerStatus = status; }
            ~Track() { app.townManagerStatus = nullptr; }
        } track(app, &m.status);
        ui::screens::ExecutiveDialog(app.world, m);
    }
    services.buy->effectMessage = nullptr;
    app.world.castleOpen = 0;
    if (app.world.refused) app.Log("the town screen met what is not reproduced (line " + std::to_string(app.world.refusedAt) + ")");
    Redraw();
    // executive::callManager GOG 0x4b0c70 back to the adventure manager: redrawAdvScreen, then fadeScreen(0, 4, 0)
    // when the window manager waits for a fade in (townManager's close faded out with expectFadeIn: without it the
    // pointer stayed hidden on the adventure screen).
    if (app.wm->waitingForFadeIn) app.wm->FadeScreen(0, 4, false);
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
    rw.artifacts = &oc;
    rw.rng = &g.rng;
    ui::screens::OverviewWorld ow;
    ow.screens = &app.world;
    ow.recruit = &rw;
    ow.state = &overview;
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
    Redraw();
}

// heroView's window (RunHeroView: the hero screen); the adventure map's part is the context's.
void Game::HeroScreen(int32_t hero) {
    app.world.refused = false;
    ui::screens::RunHeroView(app.world, heroScreen, hero, 0, false);
    if (app.world.refused) app.Log("the hero screen met what is not reproduced (line " + std::to_string(app.world.refusedAt) + ")");
    Redraw();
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
    rw.artifacts = &ownedArtifacts;
    rw.rng = &g.rng;
    town::MarketWorld mw;
    mw.game = &g;
    mw.currentPlayer = st.currentPlayer;
    mw.localPlayer = st.currentPlayer;
    mw.tables = &app.data.heroTables;
    mw.artifacts = &ownedArtifacts;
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
        if (g.players[size_t(st.currentPlayer)].human && localTurn) {
            opening = std::make_unique<play::HumanTurn>(st, td, session, th, visitWindows.get(), config);
            opening->buildAllBuildings = &app.buildAllBuildings;
            openContext = &opening->ContextWorld();
        }
        OpenScreen(ScreenPlayer());
        if (openContext) {
            const int32_t first = g.players[size_t(st.currentPlayer)].heroes[0];
            if (first != -1 && adv::SetHeroContext(*openContext, first, 0, false, true) != 0)
                app.Log("advManager::open: setHeroContext not reproduced");
            session.visibilityBit = openContext->visibilityBit;
        }
        openContext = nullptr;
        if (window) Redraw();
        // setHeroContext's screen part with drawChanges (the logic's port does not draw): hideRoute(0, 0, 1) dims the
        // move button, then showRoute(0, 0, 1) shows the hero's route and sets the button by it.
        if (window && localTurn && g.players[size_t(st.currentPlayer)].heroes[0] != -1)
            ui::advmap::ShowRoute(view, world, control, advHost, false, false, true);
    }
    // oldmain's runGame in a network game: computeAdvNetControl GOG 0x41a660, then (the adventure manager added)
    // waitForReadyToPlayMsg GOG 0x554f10, the local player's quick combat and CCombatTypeMsg to every player. A game
    // received during play (advManager::loadRemote) skips them: it starts the local player's turn below.
    NetSession* net = td.remoteOn ? &Net(app) : nullptr;
    const bool resumed = net && app.netResume.pending;
    if (net) {
        net->adventure.saveGame = [this](const char* file) { app.WriteSavedGame(file, false, false, false, true); };
        net->adventure.loadGame = [](const char*, int32_t, int32_t) { return true; };  // loaded before the screen opened
        net->adventure.redraw = [this] {
            if (window) Redraw();
        };
        net->adventure.computeControl = [this] { ComputeAdvNetControl(); };
        net->adventure.doNetCombat = [this](h3::net::NetMsg* msg) { NetCombat(msg); };
        // CLevelPickWaitDlg writes the winner's skills into the hero's record: a scratch record here (the three
        // fields go into the game's hero after the wait).
        net->adventure.heroRecord = [this](int32_t hero) -> uint8_t* {
            if (hero < 0 || size_t(hero) >= g.heroes.size()) return nullptr;
            heroScratchId = hero;
            const game::HeroState& h = g.heroes[size_t(hero)];
            std::memcpy(heroScratch.data() + 0xc9, h.secSkill, 28);
            std::memcpy(heroScratch.data() + 0x476, h.primarySkill, 4);
            std::memcpy(heroScratch.data() + 0x101, &h.secSkillCount, 4);
            return heroScratch.data();
        };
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
        app.netResume = {};
        net->adventure.doNewTurn = [this, &start] {
            const int v = play::DoNewTurn(st, td, session, th, tt);
            if (v != 0) start = v;
        };
        h3::net::LoadRemote(net->st, *net, makeOrig);
        net->adventure.doNewTurn = nullptr;
        NetSyncBack();
        app.adventureControl = net->st.thisNetGotAdventureControl != 0;
        if (start == map::kNotReproduced) {
            ReportFailure(tt.failed);
            return 0;
        }
    }
    // oldmain before the executive loop: CTurnDuration::start GOG 0x557d90 (the first turn's timer).
    app.onPoll = [this] {
        TurnTimerPoll();
        FollowTerrainMusic();
    };
    if (app.av) app.av->lastTerrain = [this] { return session.adv.lastTerrain; };
    app.onColorCycle = [this] { ui::advmap::CycleAdvMapColors(sprites); };
    // advManager::open's g_dPlay->setNetMsgHandler(m_netMsgHandler): a box opened during the network game asks the
    // adventure manager's handler (normalDialogHandler's arm: checkHandleNet(1, &received), getAbortPopupMsg); what it
    // parks waits for the next NetPoll.
    if (td.remoteOn)
        app.dialogNetHandler = [this](uint8_t& received) {
            NetSession& net = Net(app);
            if (!netHandling) NetSync();
            netHandler.CheckHandleNet(net.st, net, 1, &received);
            if (!netHandling) NetSyncBack();
            return netHandler.GetAbortPopupMsg() != nullptr;
        };
    app.onTownGate = [this](int town) { return CastleGate(town); };
    app.turnDuration.Start(app.TurnWorld());
    play::LoopHooks hooks;
    hooks.turn = [this](int32_t p, int32_t day) -> int {
        app.Log("day " + std::to_string(g.date.month) + "/" + std::to_string(g.date.week) + "/" +
                std::to_string(g.date.day) + ": player " + std::to_string(p) + (g.players[size_t(p)].human ? " (human)" : " (computer)"));
        // A remote human's turn: this machine sent the game (nextPlayer) and waits without control for it to come back
        // (CAdvMgrNetMsgHandler GOG 0x405e30 over the session, receiveSaveGame, advManager::loadRemote GOG 0x41a100).
        if (td.remoteOn && g.players[size_t(p)].human && !app.world.playerIsLocal[size_t(p)]) return RemoteTurn(p);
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
    if (start == 0) play::RunGame(st, dc, td, session, th, tt, kDays, false, hooks, lr);
    app.Log("the game ended: " + std::to_string(lr.days) + " days, " + std::to_string(lr.turns) + " turns, result " +
            std::to_string(lr.result) + (lr.stopped ? std::string(" (") + lr.stopped + ")" : "") +
            (tt.failed ? std::string(" failed: ") + tt.failed : ""));
    if (lr.result == map::kNotReproduced && !quitToMenu) ReportFailure(tt.failed ? tt.failed : lr.perDayStep ? lr.perDayStep : lr.stopped);
    app.onTownGate = nullptr;
    return 0;
}
}  // namespace

// --- the network game ---

// The session's NetGameState is the image's own layout (raw player records): the game's records, the dead flags, the
// calendar, the teams and the seats go there before remote.cpp's functions run.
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
    app.adventureControl = net.st.thisNetGotAdventureControl != 0;
}

// waitForReadyToPlayMsg GOG 0x554f10 (h3/ui/net_dialogs): CWaitForReadyPlayersDlg until every human seat is ready -
// the clients send CReadyToPlayMsg every second, the host ends the wait and tells everyone (CAllReadyToPlayMsg).
void Game::WaitForReadyToPlay() {
    std::vector<std::string> sprites;
    int32_t seed = 0;
    ui::NetDialogWorld w = NetDialogs(sprites, seed);
    app.Log("net: waiting for the players to be ready");
    app.SetPhase("ready");
    ui::WaitForReadyToPlayMsg(app.ui, w);
    g.lastSeed = uint32_t(seed);
    NetSyncBack();
}

// CNetMsgHandler::checkHandleNet GOG 0x557860 over the session: each queued message goes to CAdvMgrNetMsgHandler
// GOG 0x405e30. Its RS_GAME_TRANSMIT_INIT arm is taken apart here: receiveSaveGame and the sender's death are
// handled now; advManager::loadRemote's loadGame replaces the whole game, so the screen ends first and RunAdventure
// loads the file and opens the screen again, which then runs the rest of loadRemote (Game::Run).
bool Game::NetPoll() {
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
                netReceived = true;
                return true;
            }
            continue;
        }
        netHandler.HandleNetMsg(net.st, net, m);
        NetSyncBack();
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
    app.adventureControl = false;
    net.st.thisNetGotAdventureControl = 0;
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
            app.Log("the adventure: setup failed");
            return 0;
        }
        // g_advManager's status for gameUnsaved GOG 0x4f4310: active for the whole game (suspended under a battle
        // or a town screen in the original, where that manager is the active one: the answer is the same).
        static const int kAdvActive = h3::game::kManagerStatusActive;
        app.advManagerStatus = &kAdvActive;
        game.Run();
        app.advManagerStatus = nullptr;
        app.playerRecord = nullptr;  // it reads the game's state
        map::SetPlayerRecordSource(nullptr);
        app.onPoll = nullptr;
        if (app.av) app.av->lastTerrain = nullptr;
        app.onColorCycle = nullptr;
        app.dialogNetHandler = nullptr;
        app.questLog = {};
        if (Net(app).RemoteOn()) Net(app).adventure = {};
        game.CloseScreen();
        app.advStatics.lastHover = game.aw.lastHover;
        app.advStatics.elevationLevel = game.aw.elevationLevel;
        app.advStatics.sleepImage = game.aw.sleepImage;
        // advManager::close GOG 0x4077e0 (g_adventureGraphicsPreserveMode 0), then the star tileset the original keeps
        // cached for good.
        ui::advmap::CloseAdvMapSprites(app.data.rc, game.sprites, 0);
        ui::advmap::ReleaseAdvMapSprites(app.data.rc, game.sprites);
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
