#pragma once
// The computer player's turn on the shared state (the integration block, part 2).
//
// philAI::doAI (GOG 0x5262e0; h3/adv/ai_turn.h) reads the game through many worlds: the turn's (AiTurnContext with
// the purchases, the creatures and the level world), the valuations' (aiValueOfEvent's AiEventWorld,
// aiGetValueOfArtifact's AiArtifactWorld, the search's SearchAi), the destinations' and the moves' (the search world,
// the hero context, the step, doAIEvent, teleportTo and castSpell), the visits' (VisitWorld with the end of the game,
// the monsters' fights, aiEnterTown). AiTurn builds all of them from one play::GameState and the game's tables, for
// one player's turn, and runs doAI.
//
// The valuation worlds keep copies of the game's fields (the players' heroes, towns, resources and AI values; the towns'
// buildings and garrisons; the visit flags, keymasters and obelisks; the quests' run-time fields; the puzzle). The
// original reads them from the game object every time: AiTurn refreshes the copies after each step that changes
// them — startTurn, endTurn, a hiring or purchase that changes the players (playersChanged), every visit and every
// fight — so that a second hero of the turn values the world the first one left.
//
// What is not ported yet goes to the hooks (AiTurnHooks): the visits of object types DispatchEvent does not cover, the
// map events (handleMapEvent), the grail dig (processSearch), the end-game dialogs' answers. What persists from turn
// to turn (g_aiPlayers, the advManager's context, the hourglass, the attack bonuses) is the AiSession's.
#include <array>
#include <bitset>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "h3/adv/event_replay.h"
#include "h3/adv/adv_events.h"
#include "h3/adv/adv_spells.h"
#include "h3/adv/adv_step.h"
#include "h3/adv/ai_artifact.h"
#include "h3/adv/ai_creatures.h"
#include "h3/adv/ai_end_turn.h"
#include "h3/adv/ai_event.h"
#include "h3/adv/ai_hire.h"
#include "h3/adv/ai_move.h"
#include "h3/adv/ai_player.h"
#include "h3/adv/ai_start_turn.h"
#include "h3/adv/ai_turn.h"
#include "h3/adv/hero_context.h"
#include "h3/adv/object_visit.h"
#include "h3/adv/pathfinder.h"
#include "h3/adv/town_buy.h"
#include "h3/combat/auto_combat.h"
#include "h3/game/victory.h"
#include "h3/play/game_state.h"

namespace h3::play {

// The game's tables the AI turn reads (loaded once; none is game state).
struct AiData {
    const game::HeroTables* tables = nullptr;
    const game::HeroLevelConstants* levels = nullptr;
    const game::TownConstants* townConstants = nullptr;
    const std::vector<game::CreatureInfo>* creatures = nullptr;  // GameDatabase::creatures
    const game::BuildingCosts* costs = nullptr;
    const std::vector<std::string>* general = nullptr;  // genrltxt.txt (the end of the game)
    const adv::PuzzleTables* puzzles = nullptr;
    const adv::VisitTexts* texts = nullptr;
    const map::NewMapContext* newMap = nullptr;  // the object types, the resource mode, destroyExtraCapitol's map item
    // aiGetValueOfArtifact's and the combat valuations' tables.
    const adv::ArtifactEffects* effects = nullptr;
    const combat::CombatConstants* constants = nullptr;
    const combat::AttackConstants* attack = nullptr;
    const combat::BuildingMasks* masks = nullptr;
    const std::vector<combat::CreatureStats>* stats = nullptr;
    std::array<std::string, 8> colors;         // g_colors (the AI's gift windows)
    std::array<std::string, 7> resourceNames;  // g_resourceNames
    int32_t heroGoldCost = 2500;    // g_heroGoldCost 0x67814c
    const std::vector<uint8_t>* hireLimits = nullptr;  // adv::HireWorld::limitsData (the exe's bytes)
    bool adventureControl = false;  // VictoryContext::adventureControl (the network flag)
    // The network game (g_remoteOn): the victory checks' messages and the map changes (the host binds them to its
    // session: transmitRemoteData, handleRemoteDeadPlayerExit, sendMapChange). Off: nothing is sent.
    bool remoteOn = false;
    game::VictoryContext::Net victoryNet;
    std::function<void(const std::vector<uint8_t>& change)> sendMapChange;
    // The game object's address in the original (hire's uninitialized slot holds playerData p's address:
    // gameAddress + 0x20ad0 + p·0x168). Any address of
    // the original's heap does: it is far above every sum of artifact values, so a computer whose second place in the tavern is empty
    // hires nobody. (With 0, until 2026-12-26, ours weighed the first hero then.) A stand may give the real one.
    static constexpr uint32_t kSomeHeapAddress = 0x02000000;
    uint32_t gameAddress = kSomeHeapAddress;
};

// What persists between the AI's turns: g_aiPlayers, the advManager's fields of the hero context, the hourglass,
// aiHeroMoveActive, the visibility bit, type_AI_player's attack bonuses, the battlefield of the valuations, and
// g_oneUseEvents as the startup leaves it.
struct AiSession {
    AiSession();
    std::array<adv::AiPlayerState, 8> ai{};
    adv::AdvContext adv;
    int32_t hourGlass = 0;
    int32_t moveActive = 0;
    uint16_t visibilityBit = 0;
    // g_curWatchPlayer [0x69778c] (ENG 0x6977dc): the player the screen shows (setupFirstPlayer: the local player;
    // nextPlayer: a local human whose turn begins). Read by town::view's end.
    int32_t curWatchPlayer = 0;
    float attackComputerBonus;  // 0x6604f8 (getTurnAIVars sets it)
    float attackHumanBonus;     // 0x6604fc
    combat::BattleField field;
    std::array<uint8_t, 232> oneUse{};
    // g_searchArray: the movement searches' array lives as long as the game (a local human's seedTo goes on with the
    // last search while it is still valid).
    adv::SearchArray search;
};

// The parts of the turn not ported yet, and observers. A null model hook refuses (kNotReproduced).
struct AiTurnHooks {
    // Whether doAIEvent's visit of the object type runs DispatchEvent (default: DispatchEventPorted(type, false)).
    std::function<bool(int32_t type)> visitPorted;
    // The visit of an object type not ported (or no cell).
    std::function<int(int32_t hero, map::MapCell* cell, uint32_t point)> modelVisit;
    // handleMapEvent and processSearch.
    std::function<int(int32_t hero, map::MapCell* cell, uint32_t point, bool human)> mapEvent;
    // Unset mapEvent: the ported handleMapEvent (adv::MapEvent) when set, else kNotReproduced (h3_game sets it).
    bool portedMapEvent = false;
    // The computer's dig; unset: the port (AiTurn::ProcessSearch). The stands that only log the image's set it.
    std::function<int(int32_t x, int32_t y, int32_t z)> processSearch;
    // The end-game dialogs (normalDialog) and their answers; checkEndGame (default: 0).
    std::vector<game::EndGameDialog>* dialogs = nullptr;
    std::function<int32_t(const game::EndGameDialog&)> answer;
    // A message nextPlayer / doNewTurn records (waitForPlayer's dialog without its hook, the death countdown, the new
    // week), after it is put in dialogs: the original shows each with normalDialog GOG 0x4f6570 (h3_game's shows it);
    // also the victory and loss checks' messages of a turn that is not a local human's (HumanTurn answers its own).
    std::function<void(const game::EndGameDialog&)> messageRecorded;
    // The visits' bottom view message (advManager::bvResMsg; VisitWorld::bottomViewMessage).
    std::function<void(const std::string& text, int32_t resource, int32_t amount)> bottomViewMessage;
    std::function<void()> bottomViewDefault;  // VisitWorld::bottomViewDefault
    std::function<void(const adv::HdStatusMessage&)> hdStatus;  // VisitWorld::hdStatus (block B0 part 3)
    // A local human hero's level-up window (TLevelUpWindow with doModal; game::HeroLevelWorld::levelUpWindow): the
    // dialog's return (2010 the first skill, 2011 the second, 9999 a timeout). Unset: a human's level-up refuses.
    std::function<int32_t(const game::HeroState&, int32_t primary, int32_t icon1, int32_t icon2)> levelUp;
    // hero::giveExperience's level-limit window for a local human (game::HeroLevelWorld::limitWindow); unset: the
    // window due refuses.
    std::function<void(const game::HeroState&)> experienceLimit;
    // extendedDialog(text, rewards) of a local human (the AI's gifts): recorded when set.
    // timeout: extendedDialog's last argument (ms; 0: none).
    std::function<void(const std::string& text, const std::vector<std::pair<int32_t, int32_t>>& rewards, int32_t timeout)>
        extendedDialog;
    std::function<bool()> turnTimerOn;  // g_turnDuration.isOn() (unset: off)
    std::function<int()> checkEndGame;
    // The mouse manager for the computer's shown moves (adv::MoveWorld's pointer hooks; unset: a hidden pointer).
    std::function<bool()> pointerVisible;
    std::function<void()> hidePointer, showPointer;
    std::function<void()> turnEndPointer;
    // endMoveHero's setNoDialogMenus(1) for a local human (adv::AdvStepWorld::noDialogMenus). Unset: none.
    std::function<void(int32_t on)> noDialogMenus;  // doAI's showPointer(1) at its end (adv::MoveWorld::turnEndPointer)
    // VisitWorld::humanQuickCombat (h3_game without the combat screen; unset: a human side's battle refuses).
    std::function<void(int32_t hero, bool won)> humanQuickCombat;
    // VisitWorld::humanCombat: a human side's battle on the host's combat screen (h3_game).
    std::function<std::optional<adv::VisitWorld::HumanBattleResult>(const adv::VisitWorld::HumanBattle&)> humanCombat;
    std::function<void()> combatPointer;  // VisitWorld::combatPointer
    std::function<void()> combatAdventurePointer;  // VisitWorld::combatAdventurePointer
    std::function<void(bool computerTurn, bool remoteOn)> combatEnd;  // VisitWorld::combatEnd
    std::function<void()> combatShowPointer;                          // VisitWorld::combatShowPointer
    std::function<void()> turnPause, turnResume;                      // VisitWorld::turnPause / turnResume
    std::function<void(adv::VisitWorld::ScreenCall)> screen;          // VisitWorld::screen
    // VisitWorld::netBattle: doCombat's network arms over the session (a network game; null otherwise).
    const adv::VisitWorld::NetBattle* netBattle = nullptr;
    // VisitWorld::blackoutPlayer / numHumanPlayers / waitForPlayer: doCombat's "under attack" message of the hot seat
    // (g_blackoutPlayer, g_numHumanPlayers; the host's screen around it).
    bool blackoutPlayer = false;
    int32_t numHumanPlayers = 1;
    std::function<void(const std::string& text, int32_t player)> waitForPlayer;
    // Observers: before a ported visit, before an adjacent monster's fight; after startTurn, getTurnAIVars and endTurn
    // (step: their names); before endTurn.
    std::function<void(int32_t hero, map::MapCell* cell, uint32_t point)> onVisit;
    std::function<void(int32_t hero, map::MapCell* cell, uint32_t point, bool interactive)> onMonster;
    std::function<void(const char* step)> afterStep;
    std::function<void()> beforeEndTurn;
    // After each step of a computer's hero (AdvStepWorld::computerStepped). Unset: nothing.
    std::function<void(int32_t hero)> onHeroStep;
    // The screen of a computer's step that is shown (g_completeDrawEnabled; AdvStepWorld::animateMove): advManager::
    // animateMove's frames - the view scrolled towards the hero's new cell at g_config's walk speed of the player,
    // completeDraw, updateScreen, delayTil. Unset: nothing drawn.
    std::function<void(int32_t direction, int32_t dx, int32_t dy)> animateMove;
    // advManager::completeDraw(0) and updateScreen(0, 0) in the computer's context (HeroContextWorld::completeDraw:
    // demobilizeCurrHero's with drawChanges, the end of a shown step). Unset: nothing drawn.
    std::function<void()> completeDraw;
    // The ownership screens in the computer's turn (adv::OwnershipContext; ADV-F44): heroLoses' heroLostShown
    // (updateRadar, updateHeroLocators(-1, 1, 1)), heroLosingShown (completeDraw, updateScreen) and fizzleDraw (the
    // inlined fizzleCenter's), town::deallocate's townLostShown (updateTownLocators(0, 1, 1)), hero::deallocate's
    // heroDeallocatedShown (updateHeroLocators(0, 1, 1)): a local human's hero or town lost to a computer, or a
    // computer's hero beaten in view. Unset: nothing drawn.
    std::function<void()> heroLostShown, heroLosingShown, fizzleDraw, townLostShown, heroDeallocatedShown;
    // doAI's advManager::updBottomView(0, 1, 1) GOG 0x415de0 at its start (AiTurnSteps::bottomView). Unset: none.
    std::function<void()> updateBottomView;
    // doAI's first call, pollSound GOG 0x4ed490 (AiTurnSteps::pollSound). Unset: none.
    std::function<void()> pollSound;
    // TAdventureMapWindow::animateBottomView(0) GOG 0x402b90 inside the AI's searches (adv::DestinationWorld::
    // animateBottomView: the enemy turn's hourglass). Unset: none.
    std::function<void()> animateBottomView;
    // The computer's context's setElevationToggleImage (HeroContextWorld::elevationImage). Unset: none.
    std::function<void(int32_t level, bool redraw)> elevationImage;
    // soundManager::switchAmbientMusic of g_terrainMusicIds[terrain] (HeroContextWorld::terrainMusic). Unset: none.
    std::function<void(int32_t terrain)> terrainMusic;
    // inputManager::forceMouseMove GOG 0x4ecc00 at the end of setHeroContext / setTownContext when drawn
    // (HeroContextWorld::forceMouseMove): doNewTurn's context of a local human queues the mouse move that the
    // adventure manager's next main takes (its checkScreenScroll). Unset: none.
    std::function<void()> forceMouseMove;
    // teleportTo's screen at its end (HeroContextWorld::teleportShown: updateRadar, completeDraw). Unset: none.
    std::function<void()> teleportShown;
    // HeroContextWorld::teleportStart / areaFizzle (teleportTo's first view, the teleport's and the boats' fizzles).
    std::function<void()> teleportStart;
    std::function<void(const adv::HeroContextWorld::FizzleArea& area)> areaFizzle;
    // advManager::updateRadar(1, 1, 0, 0, 0) GOG 0x413790 of a computer's or a remote player's step
    // (AdvStepWorld::radarUpdated: endMoveHero's at GOG 0x4800a5, moveHero's team-mask arm of a remote move at GOG
    // 0x4810e6; L1-05). Unset: none.
    std::function<void()> radarUpdated;
    // The contexts' screens for a local human (HeroContextWorld::heroContextShown / townContextShown): doNewTurn's
    // setHeroContext / setTownContext run in this turn's context. Unset: nothing drawn.
    std::function<void(int32_t hero, bool routeShown)> heroContextShown;
    std::function<void(int32_t slot, bool update)> townContextShown;
    // setHeroContext's other screens (HeroContextWorld::contextScreen: a computer's hero in view). Unset: nothing drawn.
    std::function<void(int32_t hero, const adv::HeroContextWorld::ContextScreen& s)> contextScreen;
    // advManager::setEnvironmentOrigin (HeroContextWorld::environmentOrigin; nothing while m_playSounds is 0, as in
    // the computers' turns). Unset: none.
    std::function<void(uint32_t center, int32_t reset)> environmentOrigin;
    // The hero's step sample (HeroContextWorld::walkSampleStart / walkSampleStop): the computers' shown and hidden
    // steps request it too (silently while m_playSounds is 0). Unset: none.
    std::function<void(int32_t set, bool stopOld)> walkSampleStart;
    std::function<void()> walkSampleStop;
};

// One player's turn. Built for the state as it is; Run() once. Not copyable (the worlds point into each other).
class AiTurn {
public:
    AiTurn(GameState& st, const AiData& data, AiSession& session, AiTurnHooks& hooks, int32_t player);
    ~AiTurn();
    AiTurn(const AiTurn&) = delete;
    AiTurn& operator=(const AiTurn&) = delete;

    // philAI::doAI: 0, or kNotReproduced with failed() naming the step. The session takes the turn's AI bookkeeping,
    // context, hourglass and attack bonuses.
    int Run();
    const char* failed() const { return failed_; }
    int battles() const;
    int checkEndGameCalls() const;
    void ResetCheckEndGameCalls();

    // game::playRecordedEvents GOG 0x49d7a0 (h3/adv/event_replay.h) in the turn's worlds (the turn's player is the
    // local one): rw's host fields (walkSpeed, screen, getEvent, processMessage, playerDefeated) are the caller's,
    // the worlds are the turn's. st.currentPlayer follows g_currentPlayer. 0 or kNotReproduced (rw.failed).
    int PlayRecordedEvents(adv::ReplayWorld& rw);

    // HD.Af's repair of the map (h3/adv/hd_map_repair.h) with the turn's worlds. 0 or kNotReproduced.
    int HdRepairMap();
    // The same while no turn's worlds are open: the drawings at the start of the player's turn.
    friend int HdRepairMapBetweenTurns(GameState& st, const AiData& data, AiSession& session, AiTurnHooks& hooks);

    // The worlds' copies of the game, again (the valuations, the search and the visit flags).
    void Refresh();

    // advManager::processSearch(x, y, z) GOG 0x40ec90: the dig of the current player's current hero, a human's
    // (HumanTurn::Dig: x -1, its messages) or a computer's (aiAttemptMove at its grail guess: no messages; where a
    // human gets one the computer's guess is set to the invalid point). message: normalDialog of a human's text.
    // localPlayer: getLocalPlayerGamePos for giveArtifact. 0, or kNotReproduced with *failed naming the step.
    struct SearchHooks {
        std::function<void(const std::string&)> message;
        int32_t localPlayer = 0;
        const char* failed = nullptr;
        int digs = 0;  // the digs that made a hole
        // checkDimHero's screen for an immobile current hero (L2B-B02): the adventure window's
        // updateHeroLocators(-1, 1, 1) and advManager::checkDimNextHeroBut GOG 0x419450 (inline there), after
        // showRoute; `hc` for playerData::hasMobileHero. Set by a local human's search. Unset: nothing.
        std::function<void(adv::HeroContextWorld& hc)> heroDimmed;
        // processSearch's updBottomView(1, 1, 1) GOG 0x415de0 after the search, before checkDimHero (the screen: the
        // bottom view only, no map redraw). Unset: nothing.
        std::function<void()> bottomView;
        // soundManager::switchAmbientMusic GOG 0x59a1e0 (g_terrainMusicIds[m_lastTerrain]) after a human's Grail
        // messages. Unset: nothing.
        std::function<void()> ambientMusic;
    };
    int ProcessSearch(int32_t x, int32_t y, int32_t z, SearchHooks& hooks);

    // The turn's worlds (h3/play/turn_worlds.h): the turn's start and the human player's commands use them too.
    struct Worlds;
    Worlds& worlds() { return *w_; }
    // getLocalPlayerGamePos's globals (g_mpNetProtocol, g_localGamePos) for the turn (default 0, 0).
    void SetLocalGamePos(int32_t mpProtocol, int32_t localGamePos);
    // h3_game: doAI's uninitialized danger map read as zeros instead of refusing (adv::MoveWorld).
    void SetZeroUninitializedDanger(bool on);
    // ADV-F43: doAI's new long[] contents from the host (adv::MoveWorld::uninitializedDanger); empty: unset.
    void SetUninitializedDanger(std::function<bool(std::vector<int32_t>&)> fill);
    int32_t player() const { return player_; }

private:
    void SyncQuests();  // the quests' run-time fields (defeatedBy, killer) into aiValueOfEvent's copy
    GameState& st_;
    const AiData& data_;
    AiSession& session_;
    AiTurnHooks& hooks_;
    int32_t player_;
    const char* failed_ = nullptr;
    std::unique_ptr<Worlds> w_;
};

// HD.Af's repair (AiTurn::HdRepairMap) outside a turn. 0 or kNotReproduced.
int HdRepairMapBetweenTurns(GameState& st, const AiData& data, AiSession& session, AiTurnHooks& hooks);

// The players' turns of RunDays as the AI's (every living player a computer player): the hook for LoopHooks::turn.
std::function<int(int32_t, int32_t)> AiTurns(GameState& st, const AiData& data, AiSession& session, AiTurnHooks& hooks);

}  // namespace h3::play
