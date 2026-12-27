#pragma once
// The hand-over of the turn from one player to the next and the start of a turn, on the shared state (the human turn
// block, 2026-10-29). Reference is the original English GOG exe (ENG HD addresses in parentheses); ported from
// homm3-decomp's source (src/game.cpp, event_record.cpp, town.cpp, advmgr.cpp), checked against the instructions and
// the end-to-end test with human players (tests/difftest/diff_e2e_human.cpp, which runs the image's own nextPlayer):
//  - game::nextPlayer 0x4c6fe0 (0x4c6ca0): the victory sweep and checkEndGame at the end of a turn
//    (game::EndOfTurnChecks), the old player's tavern heroes' reservation (flag 0x20000) cleared, the local player's
//    death countdown, deactivateCurrTown / deactivateCurrHero, the next player — the humans first, then the computers,
//    game::perDay after the last computer —, clearEventRecords(player), every hero, tavern hero and garrison hero of
//    the new player at full movement (hero::getMobility), the garrison heroes awake; a computer's turn clears
//    g_completeDrawEnabled, a human's sets g_mapVisibilityBit; then doNewTurn;
//  - game::doNewTurn 0x4cc7d0 (0x4cc490): a computer's time and town events; a local human's checks (game::
//    NewTurnChecks), events, the death countdown's message, the first mobile hero (playerData::nextHero) or the first
//    town as the context, and the new week's or month's message;
//  - game::setupFirstPlayer 0x4c0630 (0x4c02f0): the first human player starts;
//  - game::clearEventRecords(player) 0x49d6c0 (0x49d330): the records up to the end of that player's first run;
//  - game::checkForTimeEvent 0x4cd910 (0x4cd5d0), checkForTownEvent 0x4cda10 (0x4cd6d0) with the inlined
//    giveTownEventReward, giveTimeEventReward 0x4cd710 (0x4cd3d0), town::giveEventReward 0x5bfeb0 (0x5c02b0) with
//    showBuildingRewards 0x5c0220 and showCreatureRewards 0x5c0400 (their texts are recorded, not drawn).
// The screen (the pointer, the route, the music, the bottom view, the computer screen, the resource bar, the map's
// origin and redraws, the next-hero button, the hover, the turn timer, the sounds) and network play are not modelled.
// A local human's windows are recorded: normalDialog in AiTurnHooks::dialogs (the formatted text and its arguments),
// extendedDialog through TurnHooks::extended (the text and the rewards).
#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "h3/adv/new_day.h"
#include "h3/game/texts.h"
#include "h3/play/ai_turn.h"
#include "h3/play/headless.h"

namespace h3::play {

// What the hand-over reads besides the state and the AI turn's tables.
struct TurnData {
    const AiData* ai = nullptr;                          // the worlds' tables
    const std::vector<std::string>* arrayText = nullptr;  // arraytxt.txt (g_monthNames 32, g_weekNames 43, g_newTurn 128)
    const game::GameTexts* texts = nullptr;               // getBuildingName (the town events' windows)
    // g_eventBuildingIds 0x6888c0 (ENG 0x688910) is read with 44 columns of a 41-column table: row 8's columns 41..43
    // are the three words after the table.
    std::array<int32_t, 3> eventBuildingsTail{};
    // g_dwellingType 0x6747b4 (ENG 0x6747b4, RUS 0x6737d4) read by town::giveEventReward with the town's type as a
    // signed byte (movsx [town+4]): a hacked save's type 9..127 reads the .data after the 9 rows (to 0x676168: tables
    // the game never writes - the exe's bytes, checked against the running image by Diff_E2E_HumanCrashProbes - then
    // the strings and pointer tables from 0x675514). kDwellingTypeRows rows of 14 words from the table's start (rows
    // 0..8 the table itself). A type -128..-1 reads the run-time globals before the table (refused). Empty: a type
    // outside 0..8 is refused (the app fills it from the exe file, the tests from the image).
    std::vector<int32_t> dwellingTypeRows;
    bool autosave = false;        // g_config.m_autosave: a local human's turn ends with an autosave
    bool blackoutPlayer = false;  // g_blackoutPlayer: the "player's turn" window between human players
    int32_t numHumanPlayers = 1;  // g_numHumanPlayers 0x699274 (the lobby's count of human players)
    int32_t mpProtocol = 0;       // g_mpNetProtocol (3: hot seat), g_localGamePos: getLocalPlayerGamePos
    int32_t localGamePos = 0;
    bool remoteOn = false;        // g_remoteOn: nextPlayer's network arms (TurnHooks::net*)
    // getPlayerName's texts and the resources' names (the end of the game's windows; VictoryContext).
    std::array<std::string, 8> playerColors;
    std::array<std::string, 7> resourceNames;
    std::string emptyPlayerName;
};

// See TurnData::dwellingTypeRows: rows 0..127 of 14 words from g_dwellingType (GOG / ENG 0x6747b4).
constexpr size_t kDwellingTypeRows = 128 * 14;
constexpr uint32_t kDwellingTypeRowsAddress = 0x6747b4;

// extendedDialog(text, rewards, ...) of a local human: the text and the rewards (type_dialog_resource: resource,
// qualifier).
struct RewardDialog {
    std::string text;
    std::vector<std::pair<int32_t, int32_t>> rewards;
};

struct TurnHooks {
    std::function<void(const RewardDialog&)> extended;  // extendedDialog GOG 0x4f7690 of a local human (recorded)
    // giveTimeEventReward's m_advWindow->updateResourceDisplay(1, 1) before a local human's extendedDialog.
    std::function<void()> resourceDisplay;
    // mouseManager::setPointer GOG 0x50cca0 (frame, DEFAULT_SET): nextPlayer's computer arm (2) and doNewTurn's new
    // week message (0) (ADV-F44). Unset: nothing.
    std::function<void(int32_t frame)> defaultPointer;
    // doNewTurn's new week message: g_advManager->m_advWindow->setBackgroundAnimation(1) before the normalDialog and
    // (0) after it (inlined: the window's m_animateInBackground +0x6c, 0x4ccdab / 0x4ccdbc; the window is not checked),
    // so normalDialogHandler's animateBottomView(1) runs the bottom view's animation while the box waits. Unset: nothing.
    std::function<void(uint8_t on)> backgroundAnimation;
    // doNewTurn's screen part for a local human after the events (h3_game): updateResourceDisplay, setInitialMapOrigin,
    // redrawAdvScreen(0, 0), overrideBottomView(BOTTOM_VIEW_1, -1), updBottomView(1, 1, 0), the screen's update.
    // context: the turn's hero context, for setInitialMapOrigin's mobilizeCurrHero(0, 0, 0).
    std::function<void(adv::HeroContextWorld& context)> newTurnScreen;
    // doNewTurn's re-test of isLocalHuman after its checks, set before newTurnScreen: false when checkEndGame banished
    // this machine's human in a network game and g_currentPlayer moved to a remote seat (m_playSounds stays as it was).
    bool newTurnLocalHuman = true;
    // nextPlayer's end for a local human: advManager::forceNewHover GOG 0x419570 (the pointer and the rollover line of
    // the cell under the pointer). Unset: nothing.
    std::function<void()> forceNewHover;
    std::function<void(int32_t player)> autosave;      // game::saveGame(autosave name) at a local human's turn end
    // g_turnDuration.clear (GOG 0x557d60) at a local human's turn end and .start (GOG 0x557d90) before a local
    // human's doNewTurn (h3/adv/turn_duration.h; the real-time timer lives with the screen). Unset: not modelled.
    std::function<void()> turnDurationClear, turnDurationStart;
    // nextPlayer's network arms (g_remoteOn; the session's, app/net):
    //  - after perDay: m_lossCondition.checkForTimeLimitExpired and checkEndGame(0); true: g_gameOver (the turn stops);
    //    unset: NextPlayer runs them itself (the usual case; the tests' recorders replace them);
    //  - a computer's turn: CTurnUpdateMsg(pos) to every player (transmitRemoteData(msg, 0x7f, 0, 1));
    //  - a remote human's turn: g_thisNetGotAdventureControl cleared, the game sent with game::transmitSaveGame GOG
    //    0x4cafd0 (toWho, 0, 1, makeOrig: to that player; to all after a drop (g_playerDrop) or when this machine has
    //    the last human, with orig.dat then) - transmitSaveGame returns its result (0 not sent, -1 refused); not sent
    //    with g_playerDrop set: the drop cleared and nextPlayer runs again from the old player; else
    //    advManager::updateRadar(1, 1, 0, 0, 0) and g_playerTurn.
    std::function<bool()> netEndGameChecks;
    std::function<void(int32_t pos)> netTurnUpdate;
    std::function<int(int32_t toWho, bool makeOrig)> transmitSaveGame;
    std::function<void()> updateRadar;
    int32_t* adventureControl = nullptr;  // g_thisNetGotAdventureControl GOG 0x697788
    uint8_t* playerDrop = nullptr;        // g_playerDrop GOG 0x69d80d (the session's)
    int32_t* playerTurn = nullptr;        // g_playerTurn GOG 0x69d810
    // The solo mode (the "gosolo" chat command: g_goSolo 0x691209, g_soloPos 0x69120c; the host's flags). After a day
    // passed in a game with one machine's human (or no network game) nextPlayer autosaves and asks: normalDialogTimeOut
    // (genrltxt 663, type 2, 2 seconds; g_remoteOn forced on around it so that the dialog times out) - soloQuestion
    // returns the dialog's answer. A decline (0x7806) gives the solo seat back to the human (human, local, the map
    // seen as its player's) and ends the mode; anything else keeps it. Unset: no solo mode.
    uint8_t* goSolo = nullptr;
    int32_t* soloPos = nullptr;
    std::function<int32_t()> soloQuestion;
    // The screen's half of the computer's turns and of the hot seat (h3/ui/advmap/computer_screen.h, h3_game's):
    // game::showComputerScreen GOG 0x4ca5b0 before a computer's (or remote human's) turn, game::cancelComputerScreen
    // GOG 0x4ca530 before a local human's, and game::waitForPlayer GOG 0x4ca840's blackout screen with its message
    // box (the text and the next player; called only when the blackout applies). Unset: no screen, the message box
    // recorded (AiTurnHooks::dialogs).
    std::function<void()> showComputerScreen, cancelComputerScreen;
    // nextPlayer's menus and input (L2B-B03): setNoDialogMenus GOG 0x4f81e0 (0 in the computer's arm after the AI
    // music, 1 first in a local human's arm) and inputManager::flush GOG 0x4ec570 right after the 1 (the keys and
    // clicks queued during the computers' turns or the previous human's are dropped). Unset: nothing.
    std::function<void(int32_t on)> noDialogMenus;
    // doNewTurn's advManager::checkDimNextHeroBut GOG 0x419450 after the new context (every player; the button is
    // enabled only for the local human with a mobile hero: playerData::hasMobileHero over `hc`). Unset: nothing
    // (L2B-B02).
    std::function<void(adv::HeroContextWorld& hc)> nextHeroButton;
    std::function<void()> flushInput;
    std::function<void(const std::string& text, int32_t player)> waitForPlayer;
    const char* failed = nullptr;                      // the step not reproduced
    int timeEvents = 0, townEvents = 0, messages = 0;  // counted: the events given, the new turn's messages
};

// nextPlayer's turn order on the model facade (both storages; NextPlayer runs it):
//  - NextOfKind: the next living player after pos whose kind (human or computer) is `human`; the player count when
//    there is none;
//  - AdvanceTurn: from prev, the next player of prev's kind; past the last one the other kind, and when that wraps to
//    the humans again a new day (newDay: 0 to go on, else the value AdvanceTurn returns). The loop is the original's:
//    a game with no living player never ends it.
//  - FirstHuman: setupFirstPlayer's first human player, the player count when there is none.
int32_t NextOfKind(const model::Game& g, int32_t pos, bool human);
int AdvanceTurn(const model::Game& g, int32_t prev, const std::function<int()>& newDay, int32_t& next);
int32_t FirstHuman(const model::Game& g);

// game::clearEventRecords(player): the first record of that player (none: nothing) and the run of its records after
// it end the prefix that is deleted. The records are newMap's shroud records, its show-hero records, then the play
// records (their +0x04 byte is the player).
void ClearEventRecords(map::NewMapGame& g, int32_t player);

// formatString GOG 0x50c600: vsprintf into its function-static char[512] at 0x6996cc. A text of 512 characters or more
// writes its tail and terminator past the buffer, over the bss after it (from 0x6998e0 the monsters' animation frame
// table): memory the port does not model - nullopt (refused, L2B-B04). A town event's reward text can get there with a
// hacked map's long town name, or many long building names.
constexpr int kFormatStringBuffer = 512;
template <class... A>
std::optional<std::string> FormatString(const std::string& format, A... args) {
    const int n = std::snprintf(nullptr, 0, format.c_str(), args...);
    if (n < 0 || n >= kFormatStringBuffer) return std::nullopt;
    std::string s(size_t(n) + 1, char(0));
    std::snprintf(s.data(), s.size(), format.c_str(), args...);
    s.resize(size_t(n));
    return s;
}

// game::setupFirstPlayer: the first human player (0..7) becomes the current one and the map is seen as the local
// player's (getLocalPlayerGamePos); false when there is no human (the original then points at playerData[8]).
// playerTurn: g_playerTurn GOG 0x69d810 (the session's; null: not kept), set to that player.
bool SetupFirstPlayer(GameState& st, const TurnData& data, AiSession& session, int32_t* playerTurn = nullptr);

// The hot seat's "player's turn" text: sprintf(genrltxt 14, playerData::getName) (getName renames a default-named
// player, as the original's does) - nextPlayer's and advManager::open's waitForPlayer text.
std::string PlayerTurnText(GameState& st, const TurnData& data, AiSession& session, AiTurnHooks& ai, int32_t p);
// The same text of any player's record, as nextPlayer's sprintf into its char[256] makes it: an overlaid player's
// (outside 0..7, h3/map/overlaid_player.h) by playerData::getName over the game object's bytes (it may rename the
// record there). nullopt: an unknown byte read or written, a colour outside 0..7, or a text of 256 bytes or more (the
// image's stack overrun).
std::optional<std::string> RecordTurnText(GameState& st, const TurnData& data, AiSession& session, AiTurnHooks& ai,
                                          int32_t p);
// advManager::open GOG 0x406fd0's computer arm: game::turnOnAIMusic GOG 0x4c6f80 (startAITheme's random(1, 3), the
// sound manager's m_playSounds 0) when the game opens on a player not a local human.
void TurnOnAiMusicAtOpen(map::NewMapGame& g);
// advManager::startLocalPlayerTurn GOG 0x419e00's network arm (0x419fa8): startAITheme GOG 0x4c6f40 alone (random(1, 3)
// on the game's generator and the theme; the caller sets m_playSounds around it).
void StartLocalTurnAiTheme(map::NewMapGame& g);

// oldmain's start of a game (GOG 0x4ee3e0, its runGame arm for NEW_GAME and RESTART or g_runStartEventsOnEntry):
// game::checkForTimeEvent 0x4cd910 and checkForTownEvent 0x4cda10 for st.currentPlayer - the first turn of a new game
// has no doNewTurn. 0 or map::kNotReproduced (hooks.failed).
int StartEvents(GameState& st, const TurnData& data, AiSession& session, AiTurnHooks& ai, TurnHooks& hooks);

// game::doNewTurn for st.currentPlayer. 0, kStop (the game is over) or map::kNotReproduced (hooks.failed).
int DoNewTurn(GameState& st, const TurnData& data, AiSession& session, AiTurnHooks& ai, TurnHooks& hooks);

// game::nextPlayer from st.currentPlayer: dc is perDay's context (its currentPlayer is set here); dayPassed: perDay
// ran. 0, kStop (the game is over) or map::kNotReproduced (hooks.failed).
int NextPlayer(GameState& st, adv::NewDayContext& dc, const TurnData& data, AiSession& session, AiTurnHooks& ai,
               TurnHooks& hooks, bool& dayPassed);

// The game loop as the original runs it: the current player's turn (hooks.turn), then nextPlayer, until `days` days
// have passed (hooks.afterDay after each nextPlayer that ran perDay) or the game is over. startTurn: doNewTurn of the
// current player first (the start of the game). Returns LoopResult::result.
int RunGame(GameState& st, adv::NewDayContext& dc, const TurnData& data, AiSession& session, AiTurnHooks& ai,
            TurnHooks& turnHooks, int32_t days, bool startTurn, LoopHooks& hooks, LoopResult& r);

}  // namespace h3::play
