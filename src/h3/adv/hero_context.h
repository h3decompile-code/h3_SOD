#pragma once
// The adventure manager's current hero (its "context"): the hero the screen and the moves act on, taken off its cell
// while it is mobile. Reference is the original English GOG exe (ENG HD addresses in parentheses); ported from
// homm3-decomp's source (src/advmgr.cpp, cursor.cpp, game.cpp, hero.cpp, findpath.cpp), checked against the
// instructions and the diff tests of the AI's moves (tests/difftest/diff_ai_move.cpp, which run the image's functions
// with their screen calls patched):
//  - advManager::demobilizeCurrHero 0x417680 (0x4175e0), deactivateCurrHero 0x4175a0 (0x417500), the inlined
//    deactivateCurrTown, mobilizeCurrHero 0x4175e0 (0x417540), setTownContext 0x417830 (0x417790), setHeroContext
//    0x417b20 (0x417a80) with the inlined mapExtraPosAndAdjacentsSet and getMapExtra 0x4f79b0, stopCursor 0x47f7d0
//    (0x47f0f0), reseed 0x4194a0;
//  - playerData::nextHero 0x4baa40 (0x4ba700), nextTown 0x4bab40 (0x4ba800), hero::isMobile 0x4e5f30 (0x4e6210) with
//    minimumTerrainCost 0x4b1880 (0x4b15e0).
// The screen is not modelled: the adventure window's buttons, locators and elevation image, the route's arrows (showRoute
// and seedTo act for the local human only), the radar, completeDraw and the screen updates, the environment sounds and the
// ambient music, the mouse, the walk sample, the cursor's sprite sequence (hero::getStandSequence) and the timing of
// demobilizeCurrHero's redraw. Network play (g_remoteOn): setHeroContext's early return (HeroContextWorld::remoteOn).
#include <array>
#include <functional>
#include <cstdint>
#include <optional>

#include "h3/adv/pathfinder.h"
#include "h3/map/newmap.h"

namespace h3::adv {

// The advManager fields and the globals the context reads and writes.
struct AdvContext {
    uint8_t curHeroMobile = 0;      // advManager +0x20c: the current hero is off its cell (mobile)
    uint8_t drawCursor = 0;         // +0x1ec
    int32_t cursorType = 0;         // +0x1f0: 34 a hero, 8 a boat
    int32_t cursorDirection = 0;    // +0x1f4: the current hero's facing while mobile
    int32_t cursorFrameCount = 0;   // +0x200
    int32_t cursorTurning = 0;      // +0x204
    // +0x1fc: the cursor's sequence of its DEF, set where the original sets it: startCursor's walking one from a step on,
    // getStandSequence of the hero's own facing at a stop. It is not always the one of cursorDirection: turning the
    // cursor (moveHero) keeps the sequence, and a stop takes the hero's facing.
    int32_t cursorSequence = 0;
    SearchFlags seeding;            // +0x50 m_seedingValid (reseed clears it), +0x54 m_fullySeeded: seedPosition
    int32_t lastTerrain = 0;        // +0x58: the terrain of the ambient music
    int32_t status = 0;             // +0x34: 1 while the screen is active
    int32_t lastHoverX = 0;         // +0xec
    uint8_t heroMoving = 0;         // +0x390
    uint32_t radarOrigin = 0;       // +0xe4: the view's top left cell (x, y, z bits; the centre is +9, +8)
    int32_t forceCompleteDraw = 0;  // +0x214
    uint8_t heroMoveTriggeredEvent = 0;  // g_heroMoveTriggeredEvent [0x69777c] (ENG 0x6977cc)
    int32_t completeDrawEnabled = 0;  // g_completeDrawEnabled [0x6989c0] (ENG 0x698a10)
    int32_t blackoutComputer = 1;   // g_config.blackoutComputer [0x698790] (ENG 0x6987e0)
    int32_t inViewWorld = 0;        // g_inViewWorld [0x6aac3c] (ENG 0x6aaca4)
    uint8_t messageBypass = 0;      // g_completeDrawMessageBypass [0x696a04] (ENG 0x696a54): no locator update
    int32_t routeShown = 0;         // +0x4c (m_showRoute): hideRoute clears it
    // What showRoute filled m_routeArray from, the last step first; routeMade: a new one the screen has not taken yet.
    // The arrows stay as made until the next showRoute, whatever others (a computer's turn) do with g_searchArray.
    struct RouteStep { int32_t direction, cost; };
    std::vector<RouteStep> route;
    bool routeMade = false;
    // g_debugLevel [0x6989c8] (ENG 0x698a18): hideRoute also acts for a computer player with it and
    // g_aiHeroMoveActive set.
    int32_t debugLevel = 0;
    // +0x218..+0x220: the monster doEventWanderingMonster draws with avwattak.def facing the hero (-1: none).
    int32_t movingObjectIndex = -1, movingObjectSequence = -1, movingObjectFrame = 0;
    // +0x38 m_netMsgHandler (a network game's CNetMsgHandler) with its m_inPopup byte (+4) set: moveHero draws nothing
    // (the inlined CNetMsgHandler::isInPopup). false: no handler, or one not in a popup.
    bool netHandlerInPopup = false;
    // g_newWalkSample: the ground set (10: flying) whose step sample moveHero left for drawCursor's frame 0 (-1: none).
    int32_t newWalkSample = -1;
};

// What the context reads besides the advManager fields.
struct HeroContextWorld {
    map::NewMapGame* game = nullptr;
    SearchWorld* sw = nullptr;      // type_obscuring_object's cells and towns, the terrain costs (isMobile)
    AdvContext* adv = nullptr;
    int32_t currentPlayer = 0;      // g_currentPlayer (-1: NULL)
    int32_t localPlayer = 0;        // game::getLocalPlayer's record (getLocalPlayerGamePos: the waiting player)
    uint16_t visibilityBit = 0;     // g_mapVisibilityBit [0x69ccbc] (ENG 0x69cd08): the local team's vision bits
    std::array<uint8_t, game::kPlayerCount> isLocal{};  // playerData +0xe1 (isLocalHuman: +0xe2 and this)
    const int32_t* aiHeroMoveActive = nullptr;  // g_aiHeroMoveActive [0x69ccd4] (ENG 0x69cd20); null: 0
    SearchArray* search = nullptr;  // g_searchArray (seedTo); null: seedTo is not modelled
    // demobilizeCurrHero's screen with drawChanges (not in the view world, g_completeDrawEnabled):
    // advManager::completeDraw(0) and updateScreen(0, 0). Null: not drawn.
    std::function<void()> completeDraw;
    // setHeroContext's screen with drawChanges for a local human (the logic's own calls: a visit's mobilizeCurrHero):
    // the locators, the spell and sleep buttons, the resource bar and the window; showRoute(0, 0, 1) unless inMove
    // (routeShown); updBottomView(1, 1, 0); updateRadar, completeDraw(0) and the screen. Null: not drawn.
    std::function<void(int32_t hero, bool routeShown)> heroContextShown;
    // setHeroContext's screen where heroContextShown's full set does not apply (a computer's hero in view, the waiting
    // player of a network game, g_completeDrawMessageBypass, g_completeDrawEnabled 0): advmgr.cpp's separate
    // conditions, each piece in the original's order. locators: updateHeroLocators(found, drawChanges, 0),
    // updateTownLocators(-1, drawChanges, 0), the spell button, setSleepImage, the sleep button,
    // updateResourceDisplay(1, 0), drawWindow; route (a local human's showRoute(0, 0, 1)): the move button by
    // routeShown and the arrows; bottomView: updBottomView(1, 1, 0); draw: updateRadar(0, 1, 0, 0, 0), completeDraw(0),
    // heroWindowManager::updateScreen(0, 0, 800, 600). Null: not drawn.
    struct ContextScreen {
        int32_t found = 0;  // playerData::findHero's slot (0 when not found)
        bool locators = false, drawChanges = false, route = false, routeShown = false, bottomView = false, draw = false;
    };
    std::function<void(int32_t hero, const ContextScreen& s)> contextScreen;
    // setTownContext's screen for the waiting player or a local human: updateTownLocators(slot, 1, 0) (slot: the
    // town's place in the player's list), updateHeroLocators(-1, 1, 0), the spell and sleep buttons of no hero,
    // hideRoute(0, 0, 1)'s move button, redrawAdvScreen(update, 0). Null: not drawn.
    std::function<void(int32_t slot, bool update)> townContextShown;
    // advManager::setEnvironmentOrigin GOG 0x4183d0 (the view's centre, reset 1) at the end of setHeroContext and
    // setTownContext: the environment sounds (h3/adv/env_sounds.h, the host's). Null: none.
    std::function<void(uint32_t center, int32_t reset)> environmentOrigin;
    // m_advWindow->setElevationToggleImage(m_radarOrigin.m_z) GOG 0x403c40: setTownContext's (always) and
    // setHeroContext's when the hero is seen (redraw: redrawAdvScreen(0, 0) when the image changed). Null: none.
    std::function<void(int32_t level, bool redraw)> elevationImage;
    // soundManager::switchAmbientMusic GOG 0x59a1e0 of g_terrainMusicIds[terrain] where m_lastTerrain changes
    // (setHeroContext, setTownContext, moveHero's step, teleportTo): the host's music. Null: none.
    std::function<void(int32_t terrain)> terrainMusic;
    // SoD_SP's maximum movement of a hero again (hero::getMobility GOG 0x4e4c00-like CalcMaxMovement into +0x49): its
    // LoHook at town::view's visitor branch. False: not reproduced. Null: not refreshed.
    std::function<bool(map::NewMapGame& g, int32_t hero)> maxMovementAgain;
    // inputManager::forceMouseMove GOG 0x4ecc00 at the end of setHeroContext / setTownContext (a mouse move at the
    // pointer queued: the hover's rollover text again). Null: none.
    std::function<void()> forceMouseMove;
    // advManager::eraseAndFizzle's screen before the erase: completeDraw(0) and updateScreen(0, 0) with the animation
    // counter paused and the colour cycling off. Null: not drawn.
    std::function<void()> eraseDraw;
    // advManager::fizzleCenter's screen with g_completeDrawEnabled (after its sample): hidePointer,
    // saveFizzleSourceX(0xc0, 0xa0, 0xe0, 0xe0), completeDraw(0), fizzleForwardX(.., 0x41), showPointer(0). Null: not
    // drawn. It stands for heroWindowManager::saveFizzleSourceX GOG 0x602cc0 and fizzleForwardX GOG 0x602dc0.
    std::function<void()> fizzleDraw;
    // advManager::teleportTo's end with g_completeDrawEnabled: updateRadar(1, 1, 0, 0, 0) GOG 0x413790, completeDraw(0)
    // and forceNewHover (the minimap and the view after the hero moved). Null: not drawn.
    std::function<void()> teleportShown;
    // teleportTo's completeDraw(0) GOG 0x40f870 after its sample (drawChanges or a local human current player): the
    // view as it is before the move, the source of its fizzle (ADV-F44). Null: not drawn.
    std::function<void()> teleportStart;
    // A fizzle over a rectangle of the adventure screen: heroWindowManager::saveFizzleSourceX GOG 0x602cc0 (x, y,
    // width, height), the view drawn again - completeDraw(0) GOG 0x40f870, or redrawAdvScreen(0, 0) GOG 0x417420 with
    // `redraw` -, fizzleForwardX GOG 0x602dc0 (.., -1), then updateScreen(0, 0) with `updateScreen`: teleportTo's whole
    // view and summonBoat's / skuttleBoat's boat (ADV-F44). Null: not drawn.
    struct FizzleArea {
        int32_t x = 0, y = 0, width = 0, height = 0;
        bool redraw = false, updateScreen = false;
    };
    std::function<void(const FizzleArea& area)> areaFizzle;
    // The hero's step sample g_walkSample (the host's: cursorSamples[set], "horse%02d.wav", memLooping 0):
    // walkSampleStart - soundManager::stopSample(g_walkSample) when stopOld, then g_walkSample =
    // soundManager::memorySample(the set's sample); walkSampleStop - stopCursor(1)'s stopSample(g_walkSample) and
    // g_walkSample = 0. Null: none.
    std::function<void(int32_t set, bool stopOld)> walkSampleStart;
    // soundManager::stopSample GOG 0x599e80 (g_walkSample), g_walkSample = 0. Null: none.
    std::function<void()> walkSampleStop;
    // hero::giveResource GOG 0x4e3600's m_advWindow->updateResourceDisplay(1, 1) when the hero's owner is the current
    // player and the adventure manager is active. Null: not drawn.
    std::function<void()> resourceDisplay;
    // hero::useSpell GOG 0x4d92d0's m_advWindow->updateHeroLocator(-1, 1, 1) when the adventure manager is active and
    // g_currentPlayer is a local human (the hero list's mana bars). Null: not drawn.
    std::function<void()> heroLocatorRedraw;
    int heroLocatorRedraws = 0;  // counted (also when the callback is unset)
    uint8_t advActive = 1;       // g_advManager->m_status == STATUS_ACTIVE (the adventure screen runs)
    // An overlaid current player (g_currentPlayer = &m_players[p] for p outside 0..7, h3/map/overlaid_player.h): the
    // fields of its record the context reads and writes (the hero list, the current hero and town), held by the caller,
    // which reads them from the game object's bytes before and writes them back after; its isLocalHuman. Null: the
    // current player's record is the model's (0..7).
    map::PlayerState* overlaidRecord = nullptr;
    bool overlaidLocalHuman = false;
    // setHeroContext's network arm (advmgr.cpp:7573-7581): with g_remoteOn [0x69954c], g_followPlayerMode [0x682a38] 0
    // and g_completeDrawMessageBypass (adv->messageBypass) 0, a non-local human current player - or a computer one while
    // g_goSolo [0x691209] is 0 and game::isLastHuman(getLocalPlayerGamePos()) is false - keeps its hero on its cell
    // (no restoreCell) and the context returns there. localGamePos: getLocalPlayerGamePos GOG 0x4cea20.
    uint8_t remoteOn = 0;
    uint8_t followPlayerMode = 0;
    uint8_t goSolo = 0;
    int32_t localGamePos = 0;
};

// advManager::getMapCenter: the view's centre, the radar origin + (9, 8).
uint32_t MapCenterOf(const AdvContext& a);

// advManager::stopCursor(standEnd): with standEnd the cursor's frame count 0 (and the walk sample stopped); turning 0.
// stopCursor's m_cursorSequence: the standing one of the current hero's own facing.
constexpr int32_t kNoHeroSequence = 2;
int32_t CurrentStandSequence(HeroContextWorld& w);
void StopCursor(HeroContextWorld& w, bool standEnd);

// advManager::turnTo GOG 0x47ffe0 and advManager::getMoveShowIt GOG 0x480000: TurnTo, GetMoveShowIt (adv_step.h).

// advManager::deactivateCurrTown GOG 0x417570 (waitingPlayer): the local player's (waitingPlayer) or the current
// player's current town is none (0xff). kNotReproduced: the player is past the table.
int DeactivateCurrTown(HeroContextWorld& w, bool waitingPlayer);

// advManager::demobilizeCurrHero(waitingPlayer, drawChanges): nothing for the waiting player, without a current
// player, hero or mobility; else not mobile, stopCursor(1), the hero back on its cell (obscureCell(HERO, id)), its
// facing the cursor's direction, no cursor. 0 or kNotReproduced (a hero or cell past the arrays).
int DemobilizeCurrHero(HeroContextWorld& w, bool waitingPlayer, bool drawChanges);
// Its body for the current hero id the caller read (an overlaid player's m_currHeroId, h3/map/overlaid_player.h):
// nothing for -1 or without mobility.
int DemobilizeHero(HeroContextWorld& w, int32_t heroId, bool drawChanges);

// advManager::setHeroContext(hero, inMove, waitingPlayer, drawChanges): nothing for hero -1; the player's (the
// local one when waiting) current town 0xff, demobilizeCurrHero(waiting, 0), current hero -1 then this hero; unless
// waiting: mobile, the cursor's type (a boat 8, else 34) and direction (the hero's facing), frame count 0, the hero off
// its cell; with drawChanges and the hero or a neighbour seen by the local team (and a local human player or no
// blackout): completeDrawEnabled 1 and (unless waiting) the cursor drawn; a local human current player draws the
// cursor; reseed when drawing outside a move with the screen active or a local human, and then seedTo the hero's
// destination when it has one, and showRoute(0, 0, 1) (ShowRoute); the ambient terrain and the hover with drawChanges. 0 or
// kNotReproduced.
int SetHeroContext(HeroContextWorld& w, int32_t hero, int32_t inMove, bool waitingPlayer, bool drawChanges);

// town::view GOG 0x5be210's end, after the town screen (townManager::setTown, executive::callManager): the town's
// visitor (+0x10), when it is a hero of the watched player (g_curWatchPlayer [0x69778c]), becomes the context:
// setHeroContext(visitor, 0, 0, 1). 0 or kNotReproduced (a visitor past the heroes).
int TownViewEnd(HeroContextWorld& w, int32_t visitor, int32_t curWatchPlayer);

// advManager::setTownContext(town, waitingPlayer, update): deactivateCurrHero (demobilizeCurrHero(waiting, 0), the
// current hero -1), the player's current town, the ambient terrain of the town's cell, the hover. 0 or
// kNotReproduced.
int SetTownContext(HeroContextWorld& w, int32_t town, bool waitingPlayer, bool update);

// advManager::mobilizeCurrHero(inMove, waitingPlayer, drawChanges): nothing when mobile (unless waiting); without a
// current hero the player's next mobile hero (nextHero), else its next town (nextTown) becomes the context; else the
// current hero's. 0 or kNotReproduced.
int MobilizeCurrHero(HeroContextWorld& w, int32_t inMove, bool waitingPlayer, bool drawChanges);

// advManager::seedTo(target) 0x4194a0 (0x419400): for a local human current player with a current hero, the
// movement search (type 0) from the hero's position to target, limit 59999, in a boat when the cursor is a boat's,
// with the hero's movement points: a new search unless the last one is still valid, else the rest of it unless it
// ran out of cells. 0 or kNotReproduced (SeedPosition's refusals, no search array).
int SeedTo(HeroContextWorld& w, uint32_t target);

// advManager::showRoute(updateScreen, reseed, changeButton) 0x418dd0 (0x418d30) without the drawing (the arrows in
// m_routeArray, the move button, the redraw): for a local human current player; no current hero: hideRoute (the route
// gone); no destination (x -1): hideRoute with the destination dropped; else seedTo(the destination) and
// buildPath(hero, 59999): a path of at least one step shows the route (+0x4c 1), none hides it with the destination
// dropped. 0 or kNotReproduced.
int ShowRoute(HeroContextWorld& w);

// playerData::nextHero 0x4baa40 (0x4ba700) of player p: after its current hero (findHero: its index in the list, -1
// when not there) the next hero of the list that isMobile and is not asleep, then from the first up to the current
// one; -1 when none. nullopt: a hero past the list or isMobile's refusal.
std::optional<int32_t> NextHero(HeroContextWorld& w, int32_t p);

// advManager::checkDimNextHeroBut GOG 0x419450's test for the current player p: the next-hero button enabled (true)
// when p is the local human (playerData::isLocalHuman GOG 0x4bad80) with a mobile hero (playerData::hasMobileHero
// GOG 0x4bab90: nextHero finds one); false: dimmed. nullopt: nextHero's refusal (L2B-B02).
std::optional<bool> NextHeroButtonEnabled(HeroContextWorld& w, int32_t p);

// h3_game while a recording is watched with the whole map shown: SeenAround answers true for every cell, so that the
// computers' moves are drawn. What the player saw still counts for the rules' numbers: a pickup that was heard drew its
// sample's number (Visit::FizzleCenter), so a move shown only to the viewer has completeDrawEnabled kShownToViewer.
enum class Reveal : uint8_t {
    kOff,
    kOn,
    kOnOverBlackout
};  // the last: the player had the computers' turns blacked out
extern Reveal g_reveal;
inline constexpr int32_t kShownToViewer = 2;
// completeDrawEnabled for something at the cell (or, `dx`, `dy`, moving to the one beside it) that SeenAround calls
// seen.
int32_t ShownAt(const HeroContextWorld& w, int32_t x, int32_t y, int32_t z, int32_t dx = 0, int32_t dy = 0);
// mapExtraPosAndAdjacentsSet(x, y, z, g_mapVisibilityBit) 0x41a750 with getMapExtra 0x4f79b0: the cell, else one of
// its neighbours on the map, seen by the local team (the visibility word's bit). nullopt: a cell past the array.
std::optional<bool> SeenAround(const HeroContextWorld& w, int32_t x, int32_t y, int32_t z);

// hero::isMobile GOG 0x4e5f30: the hero's movement reaches minimumTerrainCost of its cell (calcTerrainCost with the
// cell's own road and terrain; in a boat without flight and water walking). nullopt: not reproduced.
std::optional<bool> HeroIsMobile(const game::HeroState& h, HeroContextWorld& w);

}  // namespace h3::adv
