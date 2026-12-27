#pragma once
// The adventure manager's input: advManager::main 0x4087b0 (ENG 0x408710) and the handlers it calls for a human's turn -
// processKeyPress 0x408c40, processSelect 0x4097e0, processDeSelect 0x409a70, processMapSelect 0x40a5d0,
// processRadarSelect 0x40a0c0 (homm3-decomp advmgr.cpp; GOG addresses) - with the helpers the exe expands inside them:
// hideRoute 0x419300, reseed 0x40ec80, forceNewHover 0x419570, checkDimHero, checkDimNextHeroBut 0x419450,
// overrideBottomView 0x415d60, getMapCenter, the keypad move's path target and advManager::updateScreen 0x40f270 (the
// animation tick); playerData::nextTown 0x4bab40.
//
// The port decides what the original decides and calls the same functions in the same order through AdvInputHost:
// what the handlers change themselves (the advManager fields, g_gameCommand, the hero's path target and sleep flag,
// the animation timer) is in AdvInputState and the game; everything the original calls as a function is the host's
// (the contexts, doAdvCommand, doEvent, the windows, the dialogs, the drawing, the time). processHover is ported in
// h3/ui/advmap/adv_hover.h and reached through the host. Network play (g_remoteOn's handlers, the turn timer) is
// read as flags only.
#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "h3/adv/pathfinder.h"
#include "h3/map/player_record.h"
#include "h3/map/newmap.h"
#include "h3/mod/sodsp_state.h"
#include "h3/town/hd_qam.h"
#include "h3/ui/message.h"

namespace h3::adv {

// TAdventureMapWindow's widget ids (the handlers' switch cases).
enum AdvWidgetId : int32_t {
    kAdvMapId = 0, kAdvRadarId = 1, kAdvKingdomOverviewId = 3, kAdvElevationToggleId = 4, kAdvQuestLogId = 5,
    kAdvSleepId = 6, kAdvMoveId = 7, kAdvCastSpellId = 8, kAdvAdventureOptionsId = 9, kAdvSystemOptionsId = 10,
    kAdvNextHeroId = 11, kAdvEndTurnId = 12, kAdvHeroUpId = 13, kAdvHeroDownId = 14, kAdvHero0Id = 15,
    kAdvTownUpId = 30, kAdvTownDownId = 31, kAdvTown0Id = 32, kAdvChatTextId = 37, kAdvHeroLocator0Id = 39,
    kAdvHdViewWorldId = 0x3f, kAdvHdReplayId = 0x40, kAdvHdPuzzleId = 0x41, kAdvHdDigId = 0x42, kAdvHdScenarioInfoId = 0x43,
    kAdvHelpFirstId = 2000, kAdvHelpLastId = 2200,  // the right-click help band (genrltxt 110)
};
// m_advCommand (doAdvCommand's switch).
enum AdvCommand : int32_t {
    kAdvCommandMoveHero = 1, kAdvCommandViewHero = 2, kAdvCommandViewTown = 3, kAdvCommandWalkRoute = 7,
};
// g_gameCommand values the handlers latch (oldmain reads them after the game loop).
enum GameCommand : int32_t {
    kGameCommandNewGame = 101, kGameCommandLoadGame = 102, kGameCommandQuit = 107, kGameCommandMainMenu = 108,
};

// The advManager fields and the globals the input reads and writes. Points are type_point's packed words (x: 10 bits,
// y: 10 bits from bit 16, z: 4 bits from bit 26; PointX / MakePoint of h3/adv/pathfinder.h).
struct AdvInputState {
    int32_t status = 1;             // +0x34 (2: suspended)
    int32_t advCommand = -1;        // +0x40: what processHover chose a map click does
    int32_t showRoute = 0;          // +0x4c
    int32_t seedingValid = 0;       // +0x50 (reseed clears it)
    int32_t lastTerrain = 0;        // +0x58: the ambient music's terrain
    uint32_t radarOrigin = 0;       // +0xe4
    uint32_t lastMapHover = 0;      // +0xe8
    int32_t lastHoverX = 0, lastHoverY = 0;  // +0xec, +0xf0
    int32_t animCtr = 0;            // +0x100
    uint8_t animCtrPaused = 0;      // +0x104
    int32_t cursorFrameCount = 0;   // +0x200
    uint8_t curHeroMobile = 0;      // +0x20c
    uint8_t debugViewAll = 0;       // +0x3d
    int32_t bottomViewType = 0;     // +0x394
    int32_t bottomViewOverride = 0; // +0x398
    uint32_t bottomViewDeadline = 0;  // +0x39c
    uint32_t animationTimer = 0;    // g_timers[GLOBAL_ADVENTURE_ANIMATION_TIMER_SLOT] 0x698998
    int32_t gameCommand = 0;        // g_gameCommand 0x6976d8
    uint32_t forceSwitchMusic = 0;  // g_forceSwitchMusic 0x699544
    uint8_t mapVisibilityBit = 0;   // g_mapVisibilityBit 0x69ccbc (main's solo branch sets 0xff)
    int32_t hdPanelSlot = -1;       // HD's chosen stack of the lower right panel (HD_SOD 0x011145d8; h3/adv/hd_adv_input.h)
    bool exitFlag = false;          // main's exitFlag (the turn loop ends with g_gameCommand)
    // Not the original's: what the original does past its arrays (a hero -1 dereferenced, ...); nothing more is done.
    const char* refused = nullptr;
};

// What the input reads besides its state.
struct AdvInputWorld {
    map::NewMapGame* game = nullptr;
    int32_t currentPlayer = 0;      // g_currentPlayer's index
    int32_t localPlayer = 0;        // game::getLocalPlayerGamePos (and getLocalPlayer's record)
    std::array<uint8_t, game::kPlayerCount> isLocal{};  // playerData +0xe1 (isLocalHuman: +0xe2 and this)
    int32_t mapWidth = 0, mapHeight = 0;  // g_mapWidth / g_mapHeight
    int32_t levels = 1;             // game::getNumMapLevels (the header's underground byte + 1)
    bool tutorial = false;          // game+0x1f69d
    std::array<int8_t, game::kPlayerCount> teams{};  // game+0x1f879: the players' teams (onSameTeam)
    bool netMsgHandler = false;     // advManager +0x38 is set (network play)
    int32_t gameOver = 0;           // g_gameOver 0x6972b8
    bool turnExpired = false;       // g_turnDuration.isExpired()
    bool foregroundApp = true;      // g_foregroundApp 0x6783d0
    bool noSound = false;           // g_noSound 0x699290
    int32_t musicVolume = 0;        // g_config.m_musicVolume 0x698760
    int32_t remoteOn = 0;           // g_remoteOn 0x69954c
    bool goSolo = false;            // g_goSolo 0x691209
    int32_t soloPos = 0;            // g_soloPos 0x69120c
    int32_t netLocalGamePos = 0;    // g_netLocalGamePos 0x69cca8
    int32_t debugLevel = 0;         // g_debugLevel 0x6989c8
    int32_t aiHeroMoveActive = 0;   // g_aiHeroMoveActive 0x69ccd4
    int32_t lowMemory = 0;          // g_lowMemory 0x699560
    bool showRouteOption = false;   // g_config.m_showRoute 0x698774
    bool moveReminder = true;       // g_config.m_moveReminder 0x698778
    int32_t curWatchPlayer = 0;     // g_curWatchPlayer 0x69778c
    bool chatHasFocus = false;      // m_advWindow->m_chatEdit->m_hasFocus
    int32_t topHero = 0, topTown = 0;  // m_advWindow->m_topHero +0x64, m_topTown +0x68
    struct Rect {
        int16_t x = 0, y = 0, w = 0, h = 0;
    } radar;                        // m_advWindow->m_radarWidget (+0x18 x, +0x1a y, +0x1c width, +0x1e height)
    const uint8_t* terrainMusic = nullptr;  // g_terrainMusicIds 0x678330 (indexed by m_lastTerrain)
    const char* const* general = nullptr;   // genrltxt.txt (normalDialog's texts: 55, 56, 68, 69, 70, 110)
    size_t generalCount = 0;
};

// The functions the handlers call (each one the original's; the arguments as the original passes them). A cell is
// its index in the map's cells (-1: none); a point the packed type_point word.
class AdvInputHost {
public:
    virtual ~AdvInputHost() = default;
    // The game's queries the handlers call as functions.
    virtual bool IsMultiplayer() = 0;                       // game::isMultiplayer
    virtual bool HasMobileHero(int32_t player) = 0;         // playerData::hasMobileHero
    virtual int32_t NextHero(int32_t player) = 0;           // playerData::nextHero
    virtual int32_t NextTown(int32_t player) = 0;           // playerData::nextTown
    virtual bool IsMobile(int32_t hero) = 0;                // hero::isMobile
    virtual int ValidMove(int32_t hero, int32_t dir) = 0;   // advManager::validMove(hero, dir, 0, 1)
    virtual bool PathVisited(uint32_t point) = 0;           // g_searchArray->getCell(point, 0)->m_visited (a search)
    virtual bool HasSearchArray() = 0;                      // g_searchArray's cells exist
    // The turn's loop.
    virtual void TurnExpiredDialog(const char* text) = 0;   // normalDialogTimeOut(genrltxt 202, 1, 15000, ...)
    virtual void ClearTurnDuration() = 0;                   // g_turnDuration.clear
    virtual void NextPlayer() = 0;                          // game::nextPlayer
    virtual void CheckHandleNet() = 0;                      // m_netMsgHandler->checkHandleNet(0, 0)
    virtual void DoAI(int32_t player) = 0;                  // philAI::doAI
    virtual void CheckScreenScroll() = 0;                   // advManager::checkScreenScroll
    virtual void SwitchAmbientMusic(int32_t music) = 0;     // soundManager::switchAmbientMusic
    virtual void SetEnvironmentOrigin(uint32_t point, int32_t reset) = 0;  // advManager::setEnvironmentOrigin
    // The screen.
    virtual uint32_t Time() = 0;                            // GameTime::get
    virtual void CompleteDraw(int x, int y, int z, bool force, bool updateBottomView) = 0;  // advManager::completeDraw
    virtual void WmUpdateScreen(int x, int y, int w, int h) = 0;  // heroWindowManager::updateScreen
    virtual void ProcessMessage() = 0;                      // process1WindowsMessage
    virtual void Broadcast(int msg, int code, int id, int flags) = 0;  // heroWindowManager::broadcastMessage
    virtual void WidgetSetStatus(int id, int status) = 0;   // m_advWindow->widgetSetStatus
    virtual void WidgetClearStatus(int id, int status) = 0; // m_advWindow->widgetClearStatus
    virtual void UpdateRadar(uint32_t origin, int a, int b, int c, int d, int e) = 0;  // advManager::updateRadar
    virtual void RedrawAdvScreen(int update, int forceSaveBorder) = 0;  // advManager::redrawAdvScreen
    virtual void FadeScreen(int inOut, int speed, int expectFadein) = 0;  // heroWindowManager::fadeScreen
    virtual void UpdBottomView(int force, int draw, int update) = 0;  // advManager::updBottomView
    virtual void UpdateHeroLocator(int which, int draw, int update) = 0;   // m_advWindow->updateHeroLocator
    virtual void UpdateHeroLocators(int top, int draw, int update) = 0;    // m_advWindow->updateHeroLocators
    virtual void SetSleepImage(int image) = 0;              // m_advWindow->setSleepImage
    virtual void SetElevationToggleImage(int level) = 0;    // m_advWindow->setElevationToggleImage
    virtual void DoHeroKnob(bool up) = 0;                   // m_advWindow->doHeroKnob
    virtual void DoTownKnob(bool up) = 0;                   // m_advWindow->doTownKnob
    virtual bool ProcessRightSelect(const ui::Message& msg) = 0;  // m_advWindow->processRightSelect
    virtual int ProcessHover(int x, int y) = 0;             // advManager::processHover
    virtual void MouseCoords(int& x, int& y) = 0;           // mouseManager::mouseCoords
    virtual void HidePointer() = 0;                         // mouseManager::hidePointer
    virtual void ShowPointer(int force) = 0;                // mouseManager::showPointer
    virtual void SetPointer(int frame, int set) = 0;        // mouseManager::setPointer
    virtual void MouseMain(const ui::Message& msg) = 0;     // g_mouseManager->main (the radar's drag)
    virtual ui::Message GetEvent() = 0;                     // inputManager::getEvent
    // The dialogs: the window manager's m_dialogReturn after them.
    virtual int32_t NormalDialog(const char* text, int type) = 0;  // normalDialog(text, type, -1, -1, ...)
    virtual void VideoPause() = 0;
    virtual void VideoResume() = 0;
    // The commands.
    virtual void SetHeroContext(int32_t hero, int32_t inMove, bool waiting, bool draw) = 0;
    virtual void SetTownContext(int32_t town, bool waiting, bool update) = 0;
    // doAdvCommand(triggerPoint) with state.advCommand: the event cell (-1 none) and the trigger point it leaves.
    virtual int32_t DoAdvCommand(uint32_t& triggerPoint) = 0;
    virtual void DoEvent(int32_t cell, uint32_t point) = 0;
    virtual void ShowRoute(int updateScreen, int reseed, int changeButton) = 0;
    virtual void StopCursor(bool standEnd) = 0;
    virtual void DemobilizeCurrHero(bool waiting, bool draw) = 0;
    virtual void ScreenScroll(int dir, int changeMouse) = 0;
    // moveHero(dir, standEnd, triggerPoint, &noMove, 0, &foughtBattle, 0): the event cell (-1 none).
    virtual int32_t MoveHero(int32_t dir, bool standEnd, uint32_t& triggerPoint) = 0;
    virtual void ProcessSearch(int x, int y, int z) = 0;
    virtual void ViewPuzzle() = 0;
    virtual void ViewWorld(int what, int mastery) = 0;
    virtual void SaveGame(bool campaignWin) = 0;
    virtual int32_t ShowScenInfo() = 0;                     // game::showScenInfo: m_dialogReturn
    virtual void QuestLog(int32_t player) = 0;              // doQuestLog
    virtual int32_t AdventureOptions() = 0;                 // doAdventureOptions: m_dialogReturn
    virtual void ReplayEvents() {}                          // game::playRecordedEvents (HD's own button)
    virtual bool SystemOptions() = 0;                       // doSystemOptions: leave the game
    virtual void TrimLoopingSounds(int max) = 0;
    // game::overview: g_overviewReturnAction (2: a town's button) and g_overviewReturnActionExtra (the town).
    virtual void Overview(int32_t& action, int32_t& town) = 0;
    virtual void ViewTown(int32_t town, int alreadyFaded) = 0;  // town::view (-1: the original's call on a null town)
    virtual void CheckCastSpell() = 0;
    virtual void QuickInfo(int x, int y, int z) = 0;
    virtual void HeroQuickView(int32_t hero, int x, int y, bool shadow) = 0;
    virtual void TownQuickView(int32_t town, int x, int y, bool shadow) = 0;
    virtual void GarrisonQuickView(int32_t id, int x, int y) = 0;
    virtual void MonsterQuickView(int32_t cell, int x, int y) = 0;
    // HD Mod's adventure manager (h3/adv/hd_adv_input.h; Options::Hd::extAdvMgr).
    virtual town::hdqam::Context HdQuickArmy() { return {}; }  // what the quick army keys read
    virtual void HdSplitArmy(const town::ArmyRef& army, int from, int to) { (void)army, (void)from, (void)to; }
    virtual void HdViewArmy(const town::ArmyRef& army, int slot, int hero, bool showDismiss, bool rightMouse) {
        (void)army, (void)slot, (void)hero, (void)showDismiss, (void)rightMouse;
    }
    virtual int32_t HdMobility(int32_t hero) { return (void)hero, 0; }  // hero::getMobility()
    virtual void HdPanelFrame(int slot) { (void)slot; }  // the frame around a stack of the panel, on the screen
    virtual void HdDrawPanel() {}                        // advManager::drawBottomView(1)
    virtual void HdThievesGuild() {}
    virtual void HdMarketplace() {}
    virtual void HdWearSuit(int32_t hero, int suit, bool keepOthers) { (void)hero, (void)suit, (void)keepOthers; }
    virtual void HdMenu(int x, int y) { (void)x, (void)y; }
    virtual bool HdAskDig() { return true; }  // the question before a whole day of digging
    // SoD_SP's keys and click (h3/adv/sodsp_adv_input.h).
    virtual int KeysHeld() { return 0; }  // getCurrQuals (a widget's message of a right click does not carry them)
    virtual void SodSpQuickSave() {}
    virtual void SodSpQuickLoad() {}       // the main menu then opens the load list of this kind of game
    virtual void SodSpOptions(bool colours) { (void)colours; }  // its option windows: F12, Ctrl + F12
    virtual void SodSpNameQuickSaves() {}  // the window with the quick saves' prefix
    virtual void SodSpBiography(int32_t hero) { (void)hero; }
    // SoD_SP's window of what an object holds (Alt + right click; h3/ui/screens/sodsp_dialogs.h). false: not one of its
    // objects, the original's view follows.
    virtual bool SodSpDialog(int32_t cellIndex) { return (void)cellIndex, false; }
    // The search's window, then the search (h3/adv/sodsp_find.h): how many were found and what they are called;
    // nullopt: nothing was chosen.
    virtual std::optional<int32_t> SodSpFind(mod::SodSpFind& find, std::string& name) {
        return (void)find, (void)name, std::nullopt;
    }
};

// advManager::main(msg): the message rewritten into the executive's terminate (MESSAGE_EXECUTIVE,
// EXECUTIVE_COMMAND_TERMINATE_LOOP) when the game is over or a handler ends the turn loop. Returns the dispatch result
// (0 suspended or the turn expired, 1 consumed, 2 forwarded).
int AdvMain(AdvInputState& s, AdvInputWorld& w, AdvInputHost& host, ui::Message& msg);
// The main menu's command a key of the map leaves the game with; -1: none.
int CommandOfKey(int scanCode);
int ProcessKeyPress(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg,
                    uint32_t& triggerPoint, int32_t& eventCell);
int ProcessSelect(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg,
                  uint32_t& triggerPoint, int32_t& eventCell);
int ProcessDeSelect(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg,
                    uint32_t& triggerPoint, int32_t& eventCell);
void ProcessMapSelect(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg,
                      uint32_t& triggerPoint, int32_t& eventCell);
// The radar's pixels per map cell of a click on it, by the map's height.
float RadarScale(int32_t mapHeight);
void ProcessRadarSelect(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg);
// playerData::nextTown 0x4bab40 (ENG 0x4ba800) of player p: its first town when the current player (g_currentPlayer,
// not p) has no current town, else the town after the current player's current town in p's list (wrapping); -1 when
// p has no towns or the current town is not in its list.
// kTownListRefused: the loop reached unknown memory past the list (a hacked town count; map::PlayerTownAt).
constexpr int32_t kTownListRefused = INT32_MIN;
int32_t NextTown(const map::NewMapGame& g, int32_t p, int32_t currentPlayer);
// The inlined helpers (also used by the host's own commands).
void HideRoute(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, bool updateScreen, bool removeTarget,
               bool changeButton, bool runsWhenPaused = false);
// advManager::updateScreen(0, 0) 0x40f270. `runsWhenPaused`: HD's own copy of it in its town click tests the pause the
// wrong way round (HD_SOD 0x0101cbf4).
void UpdateScreen(AdvInputState& s, AdvInputHost& host, bool runsWhenPaused = false);
void CheckDimNextHeroBut(const AdvInputWorld& w, AdvInputHost& host);
void ForceNewHover(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host);

}  // namespace h3::adv
