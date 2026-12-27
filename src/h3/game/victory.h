#pragma once
// The scenario's victory and loss conditions and the end of the game, without the screen. Reference is the original
// English GOG exe (ENG HD addresses in parentheses); ported from homm3-decomp's source (src/victorylossconditions.cpp,
// src/kb.cpp, src/game.cpp), checked against the instructions:
//  - VictoryConditionStruct (mapInfo +0x30, 0x4c bytes): appliesToPlayer 0x5f15a0 (0x5f1940), checkForArtifactWin
//    0x5f1610 (0x5f19b0), checkForTotalCreatures 0x5f1b10 (0x5f1eb0), checkForTotalResources 0x5f1c80 (0x5f2020),
//    checkForUpgradedTown 0x5f1d40 (0x5f20e0), checkForGrailBuildingWin 0x5f1ef0 (0x5f2290), checkForHeroDefeatWin
//    0x5f2100 (0x5f24a0), isGrailTarget 0x5f2160 (0x5f2500), isTownCaptureTarget 0x5f2260 (0x5f2600),
//    checkForTownCaptureWin 0x5f22a0 (0x5f2640), checkForDefeatedMonsterWin 0x5f2390 (0x5f2730),
//    checkForFlaggedGeneratorWin 0x5f2600 (0x5f29a0), checkForFlaggedMineWin 0x5f2720 (0x5f2ac0), checkForTimeSurvival
//    0x5f2810 (0x5f2bb0), checkForArtifactTransportWin 0x5f2860 (0x5f2c00);
//  - LossConditionStruct (mapInfo +0x7c, 0x24 bytes): checkForDefeatedHeroLoss 0x5f2a40 (0x5f2de0), heroKilled 0x5f2e10
//    (0x5f31b0), checkForDefeatedTownLoss 0x5f2e40 (0x5f31e0), checkForTimeLimitExpired 0x5f2f20 (0x5f32c0);
//  - the end of the game: checkEndGame 0x4f2ce0 (0x4f3370) with the inlined checkPlayerLoss (the standard loss: no
//    heroes and no towns, the seven days without a town) and getEnemyCount (the standard victory), displayVCWinLoss
//    0x4f15e0 (0x4f1c70), displayLCWinLoss 0x4f2960 (0x4f2ff0), playerDead 0x4f11a0 (0x4f1830); game::getPlayerName
//    0x4ceb60, getLocalPlayerGamePos 0x4cea20, isLocalHuman 0x4ce970, isHuman 0x4ce940;
//  - the claims playerDead makes during play: game::claimMine 0x4c66e0 (0x4c63a0) with recordClaimMine 0x49bf90,
//    claimGenerator 0x4c67b0 (0x4c6470) with generator::updateBonus 0x4b87a0, claimGarrison 0x4c6960 (0x4c6620),
//    claimShipyard 0x4c6a30 (0x4c66f0);
//  - the scenario's score from the result: game::getBaseMapScore 0x4f3e30 (0x4f44c0), getMapScore 0x4f3eb0 (0x4f4540)
//    with g_mapScoreDifficultyFactor 0x67f558 (0x67f5b4);
//  - the call sites of game.cpp: game::nextPlayer 0x4c6fe0 (0x4c6ca0)'s sweep at the end of a turn and its death
//    countdown, game::doNewTurn 0x4cc7d0 (0x4cc490)'s checks at the start of a local human's turn. The call sites
//    inside the adventure manager (advManager::DoEvent, the battles' aftermath, the town visit, heroLoses) and the
//    other modules' inlined checks (h3/adv/ownership, new_day, town_buy, adv_events) stay where they are; their
//    checkEndGame callback can be bound to CheckEndGame.
// Not ported (the screen and the network): normalDialog (recorded into VictoryContext::dialogs with its arguments and
// the formatted text instead), (the remote checks of displayVCWinLoss/displayLCWinLoss are DisplayWinLoss's remoteCheck;
// checkEndGame passes false). The network's arms (g_remoteOn) are ported: sendPlayerWon /
// sendPlayerLost (CPlayerWonMsg / CPlayerLostMsg, the game over), checkEndGame's CNormalWinMsg and playerDead's
// handleRemoteDeadPlayerExit or CMCDeadPlayer, the claims' map changes; the messages go through VictoryContext::net and
// OwnershipContext::sendMapChange (the host binds them to h3/net: transmitRemoteData, handleRemoteDeadPlayerExit,
// sendMapChange).
#include <functional>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "h3/adv/ownership.h"
#include "h3/game/creatures.h"
#include "h3/game/game_ids.h"
#include "h3/map/newmap.h"
#include "h3/model/game.h"

namespace h3::game {

// The victory types (mapInfo +0x30) and the loss types (+0x7c).
enum VictoryType : int8_t {
    kVictoryNone = -1,
    kVictoryArtifact = 0,
    kVictoryCreatures = 1,
    kVictoryResources = 2,
    kVictoryUpgradeTown = 3,
    kVictoryGrail = 4,
    kVictoryDefeatHero = 5,
    kVictoryCaptureTown = 6,
    kVictoryDefeatMonster = 7,
    kVictoryFlagDwellings = 8,
    kVictoryFlagMines = 9,
    kVictoryTransportArtifact = 10,
    kVictoryAllMonsters = 11,
    kVictorySurvive = 12,
};
enum LossType : int8_t { kLossNone = -1, kLossTown = 0, kLossHero = 1, kLossTime = 2 };

// The end-of-game globals and the player fields checkEndGame keeps (the end-of-scenario result for the caller is
// gameOver with defeatedAllPlayers: 1 the local side won, 0 it lost).
struct EndGameState {
    int32_t gameOver = 0;            // g_gameOver [0x6972b8] (0x697308)
    int32_t defeatedAllPlayers = 0;  // [0x699510] (0x699560): 1 a victory, 0 a defeat
    uint8_t normalVictory = 0;       // [0x69951c] (0x69956c): the standard victory (every enemy defeated)
    uint8_t inCheckEndGame = 0;      // [0x69958c] (0x6995dc): checkEndGame's re-entry latch
    uint8_t goSolo = 0;              // [0x691209] (0x691259)
    int32_t soloPos = 0;             // [0x69120c] (0x69125c)
    int32_t grailOwner = -1;         // g_grailOwner [0x69950c] (0x69955c): the player who built the grail (the score)
    // playerData +0x3d: the days left without a town (−1: none counting)
    std::array<int8_t, kPlayerCount> deathCountDown{};
    std::array<uint8_t, kPlayerCount> isLocal{};  // playerData +0xe1 (isLocalHuman: +0xe2 and this)
};

// normalDialog(text, type, x, y, iconType1, icon1, iconType2, icon2, iconType3, icon3, timeout, extra) 0x4f6570
// (0x4f6c00): the formatted text and the eleven arguments after it.
struct EndGameDialog {
    std::string text;
    std::array<int32_t, 11> args{};
};

// What these functions read besides the game state.
struct VictoryContext {
    adv::OwnershipContext* own = nullptr;  // tables, localPlayer (g_netLocalGamePos; g_currentPlayer is that player's
                                           // record when activePlayer), activePlayer, replaying, the battle flags
                                           // (playerDead clears them), the hero tables for hero::deallocate
    EndGameState* state = nullptr;
    std::vector<EndGameDialog>* dialogs = nullptr;  // the dialogs shown, in order (none recorded when null)
    // A host that shows the dialogs as they come (normalDialog GOG 0x4f6570; h3_game's human turn): called after the
    // record.
    std::function<void(const EndGameDialog&)> show;
    bool adventureControl = true;  // g_thisNetGotAdventureControl [0x697788] (0x6977d8)
    bool remoteOn = false;         // g_remoteOn [0x69954c] (0x69959c): the network's arms
    // What the network's arms call (unset: nothing is sent).
    struct Net {
        // not ported (the host's): transmitRemoteData GOG 0x5545f0 (msg, toWho, 0, 1): the whole message
        std::function<void(const std::vector<uint8_t>& msg, int32_t toWho)> transmit;
        // not ported (the host's): handleRemoteDeadPlayerExit GOG 0x4f4c00 (h3/net HandleRemoteDeadPlayerExit). Returns
        // the globals after it (nullopt: unchanged): g_netLocalGamePos (the seat it may move: checkPlayerLoss reads it
        // afresh), g_remoteOn (its own arm's remoteCleanup clears it) and g_curPlayerBit (its own arm's next seat;
        // handlePlayerDead's arm keeps the dead seat's: doNewTurn's events go on testing it).
        struct AfterExit {
            int32_t netLocalGamePos = 0;
            bool remoteOn = true;
            uint8_t curPlayerBit = 0;
        };
        std::function<std::optional<AfterExit>(int32_t player, uint8_t showMsg)> remoteDeadPlayerExit;
        // (the map changes - CMCDeadPlayer, the claims' - go through own->sendMapChange)
    } net;
    int32_t curPlayerBitAfterExit = -1;  // g_curPlayerBit after remoteDeadPlayerExit (-1: none ran)
    int32_t mpProtocol = 0;        // g_mpNetProtocol [0x6989f0] (0x698a40): 3 is hot seat
    int32_t localGamePos = 0;      // g_localGamePos [0x699554] (0x6995a4)
    // g_currentPlayer's index when it is not own->localPlayer's record (the checks read its heroes, towns and
    // resources); -1: the local player's record.
    int32_t currentPlayer = -1;
    int32_t lastCreatureType = kCreatureCount;  // getArmyName's bound (displayVCWinLoss compares with 150)
    const std::vector<std::string>* general = nullptr;  // genrltxt.txt (g_generalText [0x6a5d5c])
    std::array<std::string, kPlayerCount> playerColors;    // the colour names [0x6a7df8] (getPlayerName's default)
    std::array<std::string, kResourceCount> resourceNames;  // g_resourceNames
    std::string emptyPlayerName;                        // [0x677d30]: a human player's name that is replaced
    // Set by PlayerDataName when a default-named player's colour byte is outside 0..7 (GF-GAME-11): the original
    // strcpy's from g_colors[colour], the run-time .bss pointers around the table (text buffers, heap, or NULL: a
    // fault). Not reproduced; the name is left as it was. The same when the colour name does not fit m_name[21]
    // (the unbounded strcpy runs into the record's next fields). Never cleared here: the host clears and checks it.
    mutable bool playerNameRefused = false;
    std::string allMonstersText = "You have defeated all of the monsters plaguing this land!";  // [0x67f7b8]
    std::string survivedText = "You have managed to survive!";                                  // [0x67f798]
    const std::vector<std::string>* directions = nullptr;  // g_directions [0x6a5c48] (arraytxt's cDirections, 9)
};

// --- the victory conditions (VictoryConditionStruct on g.map.header +0x30). 1 met (won +0x78 and the winner +0x79
// set), 0 not, kNotReproduced where the original reads through NULL or past its tables. "The current player" is
// g_currentPlayer (own->activePlayer; its record is own->localPlayer's), "the local player" g_netLocalGamePos. ---

// appliesToPlayer(player): the condition also applies to computers (+0x32), or the player's team has a human.
bool AppliesToPlayer(const map::NewMapGame& g, int32_t player);
// checkForArtifactWin: in campaign 7 map 1 and campaign 18 maps 8 and 9 (game+0x1f45c, +0x1f45a; not only in a
// campaign) a human current player whose heroes together carry the three pieces wins; otherwise the "acquire an
// artifact" victory (0) for a living local player whose team is human or with +0x32: one of the current player's
// heroes carries the artifact (+0x34), or all the parts of the combination it is.
int CheckForArtifactWin(map::NewMapGame& g, const VictoryContext& c);
// checkForTotalCreatures: "accumulate creatures" (1): the creature (+0x38) in the current player's heroes' and towns'
// armies (a town's or its garrison hero's) at least +0x3c.
int CheckForTotalCreatures(map::NewMapGame& g, const VictoryContext& c);
// checkForTotalResources: "accumulate resources" (2): the current player's resource +0x40 at least +0x44.
int CheckForTotalResources(map::NewMapGame& g, const VictoryContext& c);
// checkForUpgradedTown: "upgrade a town" (3): the town at +0x48 owned, with the hall (+0x54) and fort (+0x55) levels
// (built or included); its owner wins.
int CheckForUpgradedTown(map::NewMapGame& g, const VictoryContext& c);
// checkForGrailBuildingWin: "build the grail" (4): a town of a player on the local player's team at the condition's
// position (or any town when the position is (−1, −1, −1); the points compare as 10/10/4-bit fields) with the grail
// (26) built or included; its owner wins.
int CheckForGrailBuildingWin(map::NewMapGame& g, const VictoryContext& c);
// checkForHeroDefeatWin(winningPlayer, loser): "defeat a hero" (5): the loser is the hero (+0x64). loser: an index into
// g.heroes or −1 (NULL).
int CheckForHeroDefeatWin(map::NewMapGame& g, int32_t winningPlayer, int32_t loser, const VictoryContext& c);
// checkForHeroDefeatWin's guards before it reads loser->m_id (a "defeat a hero" condition, g_currentPlayer set, the
// local player alive): true when a non-null loser is read. nullopt: the local player outside 0..7.
std::optional<bool> HeroDefeatReadsLoser(const map::NewMapGame& g, const VictoryContext& c);
// isGrailTarget(town): the town is at the condition's position, or the position is (−1, −1, −1).
bool IsGrailTarget(const map::NewMapGame& g, const TownState& t);
// isTownCaptureTarget(town): "capture a town" (6) and the town is the one at +0x48.
bool IsTownCaptureTarget(const map::NewMapGame& g, const TownState& t);
// checkForTownCaptureWin: "capture a town": the town at +0x48 exists; its owner wins.
int CheckForTownCaptureWin(map::NewMapGame& g, const VictoryContext& c);
// checkForDefeatedMonsterWin(hero, monsterLoc): "defeat all monsters" (11): no monster entrance other than at
// monsterLoc is left on the map (won set, no winner); "defeat a monster" (7): monsterLoc is the condition's (+0x68),
// the hero's owner wins. hero: an index into g.heroes (read only for type 7).
int CheckForDefeatedMonsterWin(map::NewMapGame& g, int32_t hero, int32_t x, int32_t y, int32_t z,
                               const VictoryContext& c);
// checkForFlaggedGeneratorWin / checkForFlaggedMineWin: "flag all dwellings" (8) / "flag all mines" (9): every
// dwelling / mine (lighthouses included) is owned by the local player's team.
int CheckForFlaggedGeneratorWin(map::NewMapGame& g, const VictoryContext& c);
int CheckForFlaggedMineWin(map::NewMapGame& g, const VictoryContext& c);
// checkForTimeSurvival: "survive" (12): the day number (a 16-bit sum) past +0x74 (won set, no winner).
int CheckForTimeSurvival(map::NewMapGame& g);
// checkForArtifactTransportWin(hero, townLoc): "transport an artifact" (10): townLoc is the condition's town and the
// hero carries the artifact (its owner wins) or all the parts of its combination (the local player wins).
int CheckForArtifactTransportWin(map::NewMapGame& g, int32_t hero, int32_t x, int32_t y, int32_t z,
                                 const VictoryContext& c);

// --- the loss conditions (LossConditionStruct on g.map.header +0x7c) ---

// checkForDefeatedHeroLoss(loser): the campaigns' own heroes and artifacts, then "lose a hero" (1) on this hero.
bool CheckForDefeatedHeroLoss(const map::NewMapGame& g, const HeroState& loser, const HeroTables& t);
//  LossConditionStruct::heroKilled GOG 0x5f2e10 (loser): when it is lost, the type becomes 1, the hero +0x98 and lost
// +0x9e (the caller sets the loser).
bool HeroKilled(map::NewMapGame& g, const HeroState& loser, const HeroTables& t);
// checkForDefeatedTownLoss(oldOwner, town): "lose a town" (0) at this town's position: lost, the loser oldOwner.
bool CheckForDefeatedTownLoss(map::NewMapGame& g, int32_t oldOwner, const TownState& t);
// checkForTimeLimitExpired: "time expires" (2): (week + 4·month − 5)·7 + day past +0x9c: lost, the loser the local
// player.
bool CheckForTimeLimitExpired(map::NewMapGame& g, const VictoryContext& c);

// --- the players on the model facade (h3/model/game.h): these rules run on both storages - a classic game through
// model::GameOf (the functions on map::NewMapGame below delegate to them) and an extended one with more players than
// eight. Their loops are bounded by the game's player count, never by 8. ---

// game::isHuman: a player outside the game reads player 0.
bool IsHuman(const model::Game& g, int32_t p);
// game::isLastHuman: no human player after the position.
bool IsLastHuman(const model::Game& g, int32_t gamePos);
// getNextHumanPlayer: the seats after start, modulo the player count (see the classic overload).
std::optional<int32_t> NextHumanPlayer(const model::Game& g, int32_t start);
// game::onSameTeam (false for a negative player; the classic team bytes are read unbounded above, as the original's).
bool OnSameTeam(const model::Game& g, int32_t a, int32_t b);
// The inlined isHumanAlly loop: a player of this team is human (the team compared with each player's).
bool TeamHasHuman(const model::Game& g, int32_t team);
// getEnemyCount (checkEndGame's): the living players not on pos's team; every living player for pos outside the game.
int32_t EnemyCount(const model::Game& g, int32_t pos);
// checkPlayerLoss's step for one living player (checkEndGame): no heroes and no towns - eliminated; no towns - the
// countdown starts at 7 (when it is -1), ends at 0 (eliminated) or goes on; a town - the countdown is reset to -1.
// The caller applies it (playerDead, the dialogs, the countdown's new value: StepCountdown).
enum class LossStep : int32_t { Alive, Eliminated, CountdownStarts, CountdownExpired, Counting };
LossStep PlayerLossStep(int32_t heroCount, int32_t townCount, int8_t countdown);
// The countdown after a step (Alive -1, CountdownStarts 7, otherwise unchanged).
int8_t StepCountdown(LossStep step, int8_t countdown);

// --- the players ---

// game::isHuman(p) (a player outside 0..7 reads player 0), isLocalHuman(p) (false outside 0..7),
// getLocalPlayerGamePos (hot seat: the local player when human, else the last human, else 0; otherwise
// g_localGamePos), onSameTeam(a, b) (false for a negative player).
bool IsHuman(const map::NewMapGame& g, int32_t p);
// hero::belongsToHuman GOG 0x4d9050: the owner (signed) not negative and human (game::isHuman).
bool BelongsToHuman(const map::NewMapGame& g, const HeroState& h);
// playerData::isHuman.
bool PlayerIsHuman(const map::PlayerState& ps);
// game::isLastHuman(gamePos): no human player after the position. A negative position starts at 0 (or further: the
// players before 0 are read as player 0 by isHuman).
bool IsLastHuman(const map::NewMapGame& g, int32_t gamePos);
bool IsLocalHuman(const map::NewMapGame& g, int32_t p, const VictoryContext& c);
int32_t LocalPlayerGamePos(const map::NewMapGame& g, const VictoryContext& c);
bool OnSameTeam(const map::NewMapGame& g, int32_t a, int32_t b);
// game::getPlayerName(p) (player 0 outside 0..7): a computer named like genrltxt 469, or a human named
// emptyPlayerName, gets its colour's name; the first letter upper-cased (toupper, "C" locale). Changes the name.
std::string GetPlayerName(map::NewMapGame& g, int32_t p, const VictoryContext& c);
// playerData::getName of one record (the rules above; the name compared without case).
std::string PlayerDataName(map::PlayerState& ps, const VictoryContext& c);
// game::getLocalPlayer GOG 0x4ce9b0 (m_players[getLocalPlayerGamePos()]) then playerData::getName: the high score's
// default name (highScoreManager::addScoreToHighScore GOG 0x4e91d0; hot seat: the net seat when human, else the last
// human). nullopt: a position outside the players (the original reads past m_players, L2B-D02).
std::optional<std::string> LocalPlayerName(map::NewMapGame& g, const VictoryContext& c);
// getNextHumanPlayer GOG 0x4f4ba0 (start): the next seat after start (mod 8) that is human and not dead, -1 when
// none is within the eight checks or it is start itself. nullopt for a negative start: (start + 1) % 8 is negative and
// the original reads the dead flags before their array.
std::optional<int32_t> NextHumanPlayer(const map::NewMapGame& g, int32_t start);
// getTeamNames GOG 0x4f1460 (player, names): the names of the player's team (game::getTeamMask: the players whose team
// byte equals the player's; none outside 0..7) that are not dead. One of them: its getPlayerName, false. Else the
// names joined (" & " for two; ", " and ", & " before the last), true. getPlayerName renames the records as it does.
bool TeamNames(map::NewMapGame& g, int32_t player, const VictoryContext& c, std::string& names);

// game::claimMine GOG 0x4c66e0 (mine, owner, actionType) in play: a claim record with actionType 1; the owner;
// visibility (radius 3) for an owner other than −1; with actionType other than 0 the "flag all mines" check and
// checkEndGame.
int ClaimMineInPlay(map::NewMapGame& g, int32_t mine, int32_t owner, int32_t actionType, VictoryContext& c);
// game::claimGenerator GOG 0x4c67b0 (dwelling, owner) in play: a new owner moves the dwelling bonus of its first
// creature from the old owner's towns of the creature's town type (−1) to the new owner's (+1; RoE elementals skipped);
// visibility for an owner other than −1; the "flag all dwellings" check and checkEndGame.
int ClaimGeneratorInPlay(map::NewMapGame& g, int32_t dwelling, int32_t owner, VictoryContext& c);
// game::claimGarrison GOG 0x4c6960 (garrison, owner): the owner; visibility for an owner other than −1.
int ClaimGarrisonInPlay(map::NewMapGame& g, int32_t garrison, int32_t owner, VictoryContext& c);
// game::claimShipyard GOG 0x4c6a30 (point, owner) in play: a hero standing on the cell is taken off it and put back
// after (its cell data saved again); an owner change moves the point between the players' shipyard lists (visibility
// for the new one) and sets the low byte of the cell's data.
int ClaimShipyardInPlay(map::NewMapGame& g, int32_t x, int32_t y, int32_t z, int32_t owner, VictoryContext& c);

// playerDead(player): the battle flags cleared, the player dead (game+0x1f636); its shipyards (cells of type 87 with an
// entrance whose data's low byte is the player), mines (claimMine(−1, 1)), dwellings and garrisons released; its
// heroes deallocated (from the last; hero::deallocate(true, false)); its tavern heroes still in the pool (0x40)
// unavailable (0xff).
int PlayerDead(map::NewMapGame& g, int32_t player, VictoryContext& c);

// --- the end of the game ---

// checkEndGame(forceWin) (0 normal, 1 a forced victory, 2 a forced defeat): nothing without adventure control, in
// newMap (g.newMapFlag), after the game is over or while it runs. The players (in order) with no heroes and no towns
// die; without towns the countdown starts at 7 (a warning to a local human on its own turn) and at 0 the player dies;
// with a town it is −1. Then the victory condition's result (displayVCWinLoss), else the loss condition's
// (displayLCWinLoss), the standard victory when allowed (no condition or +0x31) and no enemy of the local player's team
// is alive, or the defeat when no local human is alive; forceWin last. The goSolo seat is made local and human for the
// check and back after unless the game is over. 0 or kNotReproduced.
int CheckEndGame(map::NewMapGame& g, int32_t forceWin, VictoryContext& c);
// displayVCWinLoss GOG 0x4f15e0 (victory true) / displayLCWinLoss GOG 0x4f2960 (condition, gameWon, gameLost,
// remoteCheck): the met condition's result and message as checkEndGame shows it (remoteCheck false: CPlayerWonMsg /
// CPlayerLostMsg sent) or as the network's player-won / player-lost handlers do (remoteCheck true: the winner's name or
// its team's names in the texts, the game over without a message). true: a result; nullopt: not reproduced.
std::optional<bool> DisplayWinLoss(map::NewMapGame& g, bool victory, int32_t& won, int32_t& lost, VictoryContext& c,
                                   bool remoteCheck);

// game::getBaseMapScore GOG 0x4f3e30: the turn number (16 bits) and the local player's (getLocalPlayer) towns give
// (grailOwner is the local player ? 25 : 0) − (turn + 10) / (towns + 5) + (normalVictory ? 25 : 0) + 200, 16 bits.
// nullopt: the local player outside 0..7 or a division by zero.
std::optional<int16_t> BaseMapScore(const map::NewMapGame& g, const VictoryContext& c);
// game::getMapScore GOG 0x4f3eb0: the base score as a float times the difficulty's factor (0.8, 1, 1.3, 1.6, 2),
// truncated. nullopt: BaseMapScore's, or a difficulty outside 0..4.
std::optional<int16_t> MapScore(const map::NewMapGame& g, const VictoryContext& c);

// game::nextPlayer's head: the victory sweep at the end of a turn (artifact, creatures, resources, upgraded town,
// grail; then checkEndGame) and, when the game goes on, the local player's death countdown decremented when positive.
// 0 or kNotReproduced.
int EndOfTurnChecks(map::NewMapGame& g, VictoryContext& c);
// The sweep alone (no death countdown): the head of nextPlayer from an overlaid player (h3/map/overlaid_player.h),
// whose countdown is a byte of the game object the caller decrements.
int EndOfTurnVictoryChecks(map::NewMapGame& g, VictoryContext& c);
// game::doNewTurn's checks for a local human current player: the time limit, the resources and the survival, then
// checkEndGame. 0 or kNotReproduced.
int NewTurnChecks(map::NewMapGame& g, VictoryContext& c);

// The scenario information's texts (homm3-decomp newgame.cpp; CScenarioInfoDlg reads them). text is the caller's
// buffer, in and out: a condition type the switch does not know leaves it as it was (the victory's "standard victory
// too" is appended even then). 0, or kNotReproduced where the original reads past its tables or before them (a town
// or hero that is not there, an artifact, creature, resource or direction past its table).
// game::getLossConditionText GOG 0x513800 (text): lose a town (genrltxt 225 with "castle" (318) for a town with a
// fort, citadel or castle, else "town" (49), and the town's name), lose a hero (226, its name), the time limit (227:
// month, week, day of numDays), none (-1): the standard loss (228).
int LossConditionText(const map::NewMapGame& g, const VictoryContext& c, std::string& text);
// game::getVictoryConditionText GOG 0x5139e0 (text): capture a town (229), defeat a hero (230), an artifact (the Grail
// 231, else 232 with its name), resources (233: the amount, the resource's name), upgrade a town (319), build the Grail
// (320 in a town, 321 anywhere for the point -1), defeat a monster (322, underground 669: its plural name, the
// direction of its position by thirds of the map's size), creatures (323: the count, the plural), flag the dwellings
// (324) or mines (325), transport an artifact (326: its name, the town's); then "or the standard victory" (234) when
// allowed; none (-1): the standard victory (235).
int VictoryConditionText(const map::NewMapGame& g, const VictoryContext& c, std::string& text);

}  // namespace h3::game
