#pragma once
// A hero leaving the game and a town changing hands during play. Reference is the original English GOG exe (ENG HD
// addresses in parentheses); ported from homm3-decomp's source, checked against the instructions:
//  - hero::deallocate 0x4d9ec0 (0x4da130) with game::getTownId 0x4bb870 (0x4bb530), game::recordHideHero 0x49c720,
//    game::getHeroBoat 0x4ce900, the inlined type_obscuring_object::restoreCell and hero::getMaxMana,
//    armyGroup::dismiss 0x44ab60, playerData::findHero 0x4ba9e0, game::setRandomHeroArmies 0x4c9730 (0x4c93f0);
//  - advManager::heroLoses 0x4ac930 (0x4ac620) with the inlined advManager::fizzleCenter and
//    LossConditionStruct::heroKilled 0x5f2e10 (checkForDefeatedHeroLoss 0x5f2a40 outside a campaign);
//  - game::claimTown 0x4c61e0 (0x4c5ea0) in play with town::deallocate 0x5be2d0 (0x5be6d0), game::recordClaimTown
//    0x49c190, game::isHumanTeam 0x42b9e0, VictoryConditionStruct::isTownCaptureTarget 0x5f2260 and
//    checkForTownCaptureWin 0x5f22a0.
// Not ported (the adventure screen): advManager::completeDraw, updateScreen, updateRadar, mobilizeCurrHero, hideRoute,
// the hero and town locators of the adventure window, the fizzle's sound and animation (its RNG draw is kept);
// sendMapChange (network play only);
// checkEndGame (a callback).
#include <cstdint>
#include <functional>
#include <vector>

#include "h3/game/hero_state.h"
#include "h3/map/newmap.h"
#include "h3/map/town_setup.h"

namespace h3::adv {

struct AdvContext;  // h3/adv/hero_context.h

// The session's globals and callbacks these functions read.
struct OwnershipContext {
    const game::HeroTables* tables = nullptr;
    const game::TownConstants* townConstants = nullptr;  // setVisibility's margin
    bool rus = false;                // HeroWorldOf (setRandomHeroArmies' artifacts)
    bool combatRetreated = false;    // u8 [0x6985a3] (ENG 0x6985f3): the hero goes back to the tavern pool
    bool combatSurrendered = false;  // u8 [0x697744] (ENG 0x697794): also keeps its army and gets no new troops
    int32_t localPlayer = 0;         // g_netLocalGamePos [0x69cca8] (ENG 0x69ccf4): the records' player
    bool activePlayer = true;        // g_currentPlayer [0x69ccb0] (ENG 0x69ccfc) != NULL
    bool completeDraw = false;       // g_completeDrawEnabled [0x6989c0] (ENG 0x698a10): heroLoses' fizzle runs
    bool replaying = false;          // u8 [0x696a54] (0x695a74): setVisibility drops its records
    // checkEndGame(0) 0x4f2ce0 (ENG 0x4f3370) after a loss (heroLoses) or a town-capture victory (claimTown); unset:
    // kNotReproduced when it would be called.
    std::function<int()> checkEndGame;
    int checkEndGameCalls = 0;       // counted (also when the callback is unset)
    // The adventure manager's hero context: a hero leaving the local player's current-hero slot clears its cursor
    // and mobility latches (+0x1ec, +0x20c). Null: not modelled.
    AdvContext* adv = nullptr;
    // game::getLocalPlayerGamePos GOG 0x4cea20 (outside a hot-seat game g_localGamePos [0x699554], not the
    // current player): hero::giveArtifact asks it, and only it, to assemble a completed combination. Unset: localPlayer
    // (the stands where the local player is the current one).
    std::function<int32_t()> localGamePos;
    // hero::deallocate's advManager::mobilizeCurrHero(0, 0, 1) and hideRoute(0, 0, 0) with gameLoaded (before the hero
    // leaves its owner's list). Unset: not modelled.
    std::function<int()> mobilize;
    // not ported (the host's): sendMapChange GOG 0x482390 - a map change for the other machines (it is sent only with
    // adventure control and g_remoteOn): the change's bytes (a CNetMsg header, the payload). Unset: nothing is sent.
    std::function<void(const std::vector<uint8_t>& change)> sendMapChange;
    // heroLoses' screen after the hero is gone (the host's): updateRadar(1, 1, 0, 0, 0) GOG 0x413790 and
    // m_advWindow->updateHeroLocators(-1, 1, 1) GOG 0x4032e0 - the hero list redrawn before what follows (a
    // retreat's or a defeat's message). Unset: nothing.
    std::function<void()> heroLost;
    // heroLoses' screen before the hero is deallocated (the host's): advManager::completeDraw(0) GOG 0x40f870 and
    // updateScreen(0, 0) GOG 0x40f270 - the beaten hero still on the map. Unset: nothing.
    std::function<void()> heroLosing;
    // heroLoses' inlined fizzleCenter screen with g_completeDrawEnabled and a known sound (0 or 1): hidePointer,
    // saveFizzleSourceX(0xc0, 0xa0, 0xe0, 0xe0), completeDraw(0), fizzleForwardX(.., 0x41), showPointer (the host's;
    // the map without the hero faded in). Unset: nothing. It stands for heroWindowManager::saveFizzleSourceX GOG
    // 0x602cc0 and fizzleForwardX GOG 0x602dc0.
    std::function<void()> fizzleDraw;
    // town::deallocate GOG 0x5be2d0's g_advManager->m_advWindow->updateTownLocators(0, 1, 1) GOG 0x403420: the town
    // list redrawn after the town left its owner's list, before the owner is cleared (the host's). Unset: nothing.
    std::function<void()> townLost;
    int townLostCalls = 0;  // counted (also when the callback is unset)
    // hero::deallocate GOG 0x4d9ec0's g_advManager->m_advWindow->updateHeroLocators(0, 1, 1) GOG 0x4032e0 (every call,
    // after the hero left its owner's list and the current-hero slot, before its availability is cleared): the hero
    // list redrawn (the host's; ADV-F44). Unset: nothing.
    std::function<void()> heroDeallocated;
    int heroDeallocatedCalls = 0;  // counted (also when the callback is unset)
};

// hero::deallocate GOG 0x4d9ec0 (gameLoaded, remoteMove) on g.heroes[hero]: a town whose garrison slot (+0x0c) holds
// the hero frees it; with gameLoaded and not remoteMove a hide-hero record (new owner −1, the garrison flag); the
// hero's boat (getHeroBoat(id, true)) released and the boat flag cleared; the hero taken off its cell (restoreCell);
// without a surrender its army dismissed; out of its owner's hero list (the current hero −1 when it was this one);
// available −1 (game+0x4df18); after a retreat or surrender it goes into one of its owner's two tavern slots (Range(0,
// 1); a hero there already flagged 0x20000 makes it the other slot, whose hero leaves the tavern pool) and is flagged
// 0x20000; the campaign heroes kept for the next map; owner −1, no destination; unless flagged 0x20000 full mana and
// movement; without a surrender new starting troops (setRandomHeroArmies(id, oneUnit)). 0 or kNotReproduced: a hero or
// owner outside the arrays, a boat flag without the boat, a town under the hero past the towns, or the refusals of the
// functions called (the state is then partly changed).
int DeallocateHero(map::NewMapGame& g, int hero, bool gameLoaded, bool remoteMove, OwnershipContext& c);

// advManager::heroLoses(hero, vanishSound): deallocate(true, false); with completeDraw and vanishSound 1 the fizzle's
// pickup sound draws Range(1, 7); then the loss condition "lose a hero" for this hero: the condition's hero, lost
// (+0x9e), the loser (+0x9f) is the hero's former owner, checkEndGame. 0 or kNotReproduced (DeallocateHero's refusals,
// a campaign's loss checks, checkEndGame unset when called).
int HeroLoses(map::NewMapGame& g, int hero, int vanishSound, OwnershipContext& c);

// game::getTownId(x, y, z) 0x4bb870 (ENG 0x4bb530): the first town whose entrance bytes equal the arguments, else -1.
int32_t TownIdAt(const map::NewMapGame& g, int32_t x, int32_t y, int32_t z);

// game::isHumanAlly(player), inlined as game::isHumanTeam 0x42b9e0 of the player's team: a player 0..7 on the player's
// team is human (a negative player is its own team).
bool IsHumanAlly(const map::NewMapGame& g, int32_t player);

// The town world of the game during play (records into g.playRecords).
map::TownWorld PlayTownWorld(map::NewMapGame& g, const OwnershipContext& c);

// ADV-F10: the removal from a hero list whose count byte is outside 0..8 (a hacked map or save), over the game
// object's bytes (map::GameMemory: the records through the registered source and sink). The original's
// `for (i = pos; i < m_numHeroes - 1; ++i) m_heroes[i] = m_heroes[i + 1]; m_heroes[m_numHeroes - 1] = -1;` (the count
// byte re-read at each step: hero::deallocate (DeallocateHero), playerData::addGarrisonHero 0x4ba0a3) writes the
// record's next fields (past +0x28) or those before the list (+0x04, +0x00, the previous record).
// HeroListShiftWritable: every slot it reads and writes is held (the pre-check before the first change);
// HeroListShift: the shift itself (call it only after the check).
bool HeroListShiftWritable(map::NewMapGame& g, int32_t player, int pos);
void HeroListShift(map::NewMapGame& g, int32_t player, int pos);
// playerData::findHero GOG 0x4ba9e0: its loop over the same bytes (the callers that do not search id -1 test it
// first): the slot or -1; nullopt when a slot read is not held.
std::optional<int> FindHeroInRecord(map::NewMapGame& g, int32_t player, int32_t id);

// type_obscuring_object::restoreCell 0x4d76e0 (ENG 0x4d7950) for a hero: nothing unless it is on its cell; the cell's
// object type, entrance flag and data back from the hero, a town entrance's visiting hero -1. false: a cell outside
// the array or a town underneath past the towns (the original writes through NULL).
bool RestoreHeroCell(map::NewMapGame& g, game::HeroState& h);

// hero::placeInMap(player, point, resetFlags) 0x4d7900 during play (map::PlaceHero with its show-hero record into
// g.playRecords). 0 or kNotReproduced (PlaceHero's refusals).
int PlaceHeroInPlay(map::NewMapGame& g, int hero, int32_t player, uint32_t point, bool resetFlags,
                    const OwnershipContext& c);

// The heroes' look during play (game::HeroLook): setVisibility around the hero for its owner, recorded.
std::function<void(const game::HeroState&)> LookInPlay(map::NewMapGame& g, const OwnershipContext& c,
                                                       const game::HeroLevelConstants* levels);

// The map changes these functions send through c.sendMapChange (sendMapChange GOG 0x482390 transmits them only with
// adventure control and g_remoteOn): CMCHideHero (RS_HIDE_HERO 0x426, 0x18 bytes, the hero id at +0x14; town::swapHeroes
// and playerData::add_garrison_hero) and CMCRecruitHero (RS_RECRUIT_HERO 0x424, 0x20 bytes: the hero id at +0x14, the
// point at +0x18, g_netLocalGamePos at +0x1c; hero::placeInMap's last step). Nothing when unset.
void SendHideHero(int32_t heroId, const OwnershipContext& c);
void SendRecruitHero(int32_t heroId, uint32_t point, const OwnershipContext& c);

// game::claimTown(number, owner, isRemoteMove false, checkEndGame) during play (map::ClaimTown is the setup case):
// nothing when the owner stays; the claim recorded unless newMap; unk32 = 0; the bonus of the old and new owners'
// dwellings taken from their towns (−1); for an owned town builtThisTurn = 0 when it passes from a team without
// humans to one with a human, and town::deallocate (out of the old owner's list, its current town −1 when it was this
// one); the owner set, the army (or the garrison hero's) cleared; for a new owner 0..7: into its list, the
// capture-town victory (won +0x78, the winner +0x79 of mapInfo; checkEndGame), visibility (radius 5; a Tower's lookout
// 20 and grail the whole map); the bonus given back (+1). 0 or kNotReproduced: a town or owner outside the arrays, an
// old owner's list without the town (the original shifts through its current-town byte), a full list, checkEndGame
// unset when called, or the refusals of the functions called.
// isRemoteMove (advManager::onClaimTown's 1, 1 on the machine that receives CMCClaimTown): nothing recorded or sent, no
// bonus taken, and after the owner is written it returns - no list, army, victory, visibility or bonus (GF-NETSTUB-3).
// Without it (and outside newMap) the claim goes to the others as CMCClaimTown (c.sendMapChange) before its record.
int ClaimTown(map::NewMapGame& g, int32_t number, int32_t owner, bool isRemoteMove, bool checkEndGame,
              OwnershipContext& c);

}  // namespace h3::adv
