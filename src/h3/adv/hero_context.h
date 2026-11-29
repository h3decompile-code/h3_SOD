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
// demobilizeCurrHero's redraw. Network play (g_remoteOn) is not modelled.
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
    // g_debugLevel [0x6989c8] (ENG 0x698a18): hideRoute also acts for a computer player with it and
    // g_aiHeroMoveActive set.
    int32_t debugLevel = 0;
    // +0x218..+0x220: the monster doEventWanderingMonster draws with avwattak.def facing the hero (-1: none).
    int32_t movingObjectIndex = -1, movingObjectSequence = -1, movingObjectFrame = 0;
    // +0x38 m_netMsgHandler (a network game's CNetMsgHandler) with its m_inPopup byte (+4) set: moveHero draws nothing
    // (the inlined CNetMsgHandler::isInPopup). false: no handler, or one not in a popup.
    bool netHandlerInPopup = false;
};

// What the context reads besides the advManager fields.
struct HeroContextWorld {
    map::NewMapGame* game = nullptr;
    SearchWorld* sw = nullptr;      // type_obscuring_object's cells and towns, the terrain costs (isMobile)
    AdvContext* adv = nullptr;
    int32_t currentPlayer = 0;      // g_currentPlayer (-1: NULL)
    int32_t localPlayer = 0;        // g_netLocalGamePos (the waiting player's record)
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
    // advManager::setEnvironmentOrigin GOG 0x4183d0 (the view's centre, reset 1) at the end of setHeroContext and
    // setTownContext: the environment sounds (h3/adv/env_sounds.h, the host's). Null: none.
    std::function<void(uint32_t center, int32_t reset)> environmentOrigin;
    // An overlaid current player (g_currentPlayer = &m_players[p] for p outside 0..7, h3/map/overlaid_player.h): the
    // fields of its record the context reads and writes (the hero list, the current hero and town), held by the caller,
    // which reads them from the game object's bytes before and writes them back after; its isLocalHuman. Null: the
    // current player's record is the model's (0..7).
    map::PlayerState* overlaidRecord = nullptr;
    bool overlaidLocalHuman = false;
};

// advManager::stopCursor(standEnd): with standEnd the cursor's frame count 0 (and the walk sample stopped); turning 0.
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

// mapExtraPosAndAdjacentsSet(x, y, z, g_mapVisibilityBit) 0x41a750 with getMapExtra 0x4f79b0: the cell, else one of
// its neighbours on the map, seen by the local team (the visibility word's bit). nullopt: a cell past the array.
std::optional<bool> SeenAround(const HeroContextWorld& w, int32_t x, int32_t y, int32_t z);

// hero::isMobile: the hero's movement reaches minimumTerrainCost of its cell (calcTerrainCost with the cell's own
// road and terrain; in a boat without flight and water walking). nullopt: not reproduced.
std::optional<bool> HeroIsMobile(const game::HeroState& h, HeroContextWorld& w);

}  // namespace h3::adv
