#pragma once
// A human player's commands on the adventure map, on the shared state (the human turn block, 2026-10-29; the human
// commands block, 2026-10-30): what advManager::doAdvCommand 0x407b80 (0x407ae0) and the handlers that call it
// (processDeSelect 0x409a70 (0x4099d0), processKeyPress 0x408c40 (0x408ba0), processMapSelect) do once the main loop
// has chosen a command. Reference is the original English GOG exe (ENG HD addresses in parentheses); ported from
// homm3-decomp's source (src/advmgr.cpp, events.cpp), checked against the end-to-end test with human players
// (Diff_E2E_HumanDays, which runs the image's own doAdvCommand and processDeSelect):
//  - ADV_COMMAND_MOVE_HERO / WALK_ROUTE: the hero's destination (MOVE_HERO only), seedTo, searchArray::buildPath
//    (limited to the hero's movement when it flies or walks on water), the hero awake, the path's length, mobilizeCurrHero
//    (1, 0, 0), showRoute(1, 0, 1) when g_config.m_showRoute or a route was shown (else hideRoute(1, 0, 1) for
//    MOVE_HERO), the steps (advManager::moveHero, h3/adv/adv_step.h) from the last of the path until an event cell, no
//    move, a battle, a triggered event or an input that interrupts the walk (a key, a button, a widget: polled after a
//    step unless the hero flies or walks over water it cannot land on); reseed; the route hidden with the destination
//    dropped when the hero arrived, met an event or was interrupted without the show-route option, else shown again
//    for WALK_ROUTE or with the option; stopCursor(1); the event's visit (advManager::doEvent 0x4aaaa0 (0x4aa710):
//    dispatchEvent for a human player, then the "creatures" and "resources" victories with checkEndGame);
//    checkDimHero (an immobile current hero's route shown again);
//  - processMapSelect's first click on a reachable cell: the destination and showRoute(1, 1, 1);
//  - ADV_COMMAND_SELECT_HERO and SELECT_TOWN: setHeroContext / setTownContext;
//  - processKeyPress's KEYCODE_D: advManager::processSearch(-1, -1, -1) 0x40ec90 (0x40ebf0) for a human: the hero's
//    full movement and a backpack below 64 (else a message), the hero mobilized, water and undiggable cells refused
//    (a message), a hole (game::insertObject 0x4c9890 (0x4c9550), h3/adv/new_week.h's PlaceObjectOnMap), the Grail
//    found at the grail's cell when present (g_grailOwner, the two messages, hero::giveArtifact(grail, 1, 1), the grail
//    gone; with a full backpack a message), else "nothing here"; every living player's grail guess (computeUALoc
//    0x4baed0); no movement left; checkDimHero; reseed;
//  - processDeSelect's CAST_SPELL_ID: advManager::checkCastSpell 0x41c2f0 (0x41c470): the hero mobilized, the
//    spellbook's choice (TSpellbookWindow: the script's), refused on cursed ground above level 1 and in a garrison
//    (messages), else castSpell 0x41c490 (0x41c610): View Earth / View Air (viewWorld's window after
//    demobilizeCurrHero(0, 1), the mana), Dimension Door (advManager::dimensionDoor 0x41d090 (0x41d210): movement left,
//    the casts of the day below the mastery's limit, TDimensionDoorWindow's cell (the view's hovered cell, allowed when
//    neither blocked nor an entrance), water for a hero in a boat and land otherwise, teleportTo, 300 movement (200
//    at expert), the mana, the casts counted), Town Portal (advManager::townGate 0x41d360 (0x41d4e0): the movement
//    (300, 200 at expert), a town of the team, not from a boat, TTownGateWindow's town at advanced mastery and above,
//    else the nearest town (squared distance without z), not occupied; teleportTo, town::giveSpells, the movement and
//    the mana, checkForArtifactTransportWin with checkEndGame) and the others through h3/adv/adv_spells.h (their
//    messages);
//  - the town screen (town::view 0x5be210 (0x5be610): the visit of an own town, or ADV_COMMAND_VIEW_TOWN): townManager::
//    open's special building effects on the garrison hero and the visitor (h3/adv/town_buy.h), then the human's actions
//    through h3/town/town_services.h: a building bought from the hall (townManager::buyBuild's payment, buildObj),
//    a dwelling's recruit dialog (recruitUnit: the creature, the slider or the maximum, accept), the tavern's hire
//    (doTownTavern: town::hire and the visitor's special building effects), the mage guild's
//    spellbook (handleMageGuildClick with its messages, then giveSpells), the blacksmith's war machine (doBlacksmith),
//    the strips (townManager::doCommand's merge, swap, split and hero buttons, h3/town/strips.h), the shipyard
//    (townManager::main's DOCK_ID arm), the hall's Grail (handleHallClick), the Portal of Summoning
//    (doPortalOfSummoning), Inferno's Castle Gate (doTownGate 0x5d8480 (0x5d8880): the visitor teleported, the new town
//    viewed), the marketplace family (doMarketplace, doArtifactMerchants, doFreelancersGuild(town) and doMarket's five
//    windows, h3/town/market.h); townManager::open's setupExtraStuff 0x5c33f0 (0x5c37f0) and setupTown's state
//    (updateShipyard, newStrips' giveSpells for a visitor with the mage guild); at the end the visitor of the watched
//    player becomes the context;
//  - ADV_COMMAND_VIEW_HERO: heroView 0x4e1800 (0x4e1a70) of the local player's current hero (demobilized when it is the
//    current player's and not on a hero entrance), the hero screen's artifact moves (handleArtifactClick and
//    handleBackpackClick: a worn artifact or a backpack entry taken; put on a slot that takes it, the slot's artifact
//    taken in its place, the combination's assembly offered; put in the backpack), the dismiss button (its question;
//    accepted, hero::deallocate(1, 0)), the dragged artifact given back by the window's destructor, the maximum
//    movement recomputed (getMobility);
//  - processDeSelect's SLEEP_ID (the local player's current hero asleep or awake; asleep: the route hidden, the next
//    mobile hero the context) and END_TURN_ID ("heroes can still move", genrltxt row 56, when the player has a mobile
//    hero, the reminder is on and the map is not a tutorial; the turn ends unless the answer is not "accept").
// The screen (the walk samples and the music, the pointer, the route arrows, the locators and buttons, the radar, the
// hover) and network play are not modelled.
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "h3/adv/menu_cheat.h"
#include "h3/adv/object_visit.h"
#include "h3/play/next_player.h"
#include "h3/town/market.h"
#include "h3/town/recruit.h"
#include "h3/town/town_services.h"

namespace h3::play {

// g_config's options the commands read: m_showRoute 0x698774 (ENG 0x6987c4), m_moveReminder (+4).
struct HumanConfig {
    bool showRoute = false;
    bool moveReminder = true;
};

class HumanTurn {
public:
    // The turn's worlds for st.currentPlayer (a local human). windows: the human's visit windows (null: a visit that
    // opens one refuses).
    HumanTurn(GameState& st, const TurnData& data, AiSession& session, AiTurnHooks& hooks, adv::VisitWindows* windows,
              const HumanConfig& config = {});
    ~HumanTurn();
    HumanTurn(const HumanTurn&) = delete;
    HumanTurn& operator=(const HumanTurn&) = delete;

    // The walk's input poll (process1WindowsMessage and inputManager::getEvent after a step): true when a key, a mouse
    // button or a widget message arrived (the walk stops). Unset: no input.
    std::function<bool()> interrupt;
    // The screen after each step of a walk (moveHero's drawing: h3_game shows the hero step by step). Unset: nothing.
    std::function<void()> stepShown;
    // demobilizeCurrHero's completeDraw(0) and updateScreen(0, 0) (the map redrawn, e.g. before a battle). Unset: nothing.
    std::function<void()> mapDrawn;
    // setHeroContext's screen (adv::HeroContextWorld::heroContextShown) for the logic's own context changes.
    std::function<void(int32_t hero, bool routeShown)> heroContextShown;
    // doEvent's advManager::eventSound GOG 0x4ab410: launchSample(name, -1, 3) of the visit's sample (adv::EventSoundName)
    // before the visit. Unset: nothing.
    std::function<void(const char* name)> eventSample;
    // advManager::setEnvironmentOrigin (adv::HeroContextWorld::environmentOrigin): the environment sounds.
    std::function<void(uint32_t center, int32_t reset)> environmentOrigin;
    // The walk's start (doAdvCommand): showRoute(1, 0, 1) or hideRoute(1, 0, 1) - routeDrawn: their completeDraw(0)
    // and updateScreen(0, 0) ran -, then hidePointer and inputManager::flush. Unset: nothing.
    std::function<void(bool routeDrawn)> walkStarting;
    // The walk's end before its event: hideRoute(0, 1, 1) or showRoute(0, 1, 1) as decided (the move button). Unset:
    // nothing.
    std::function<void()> routeEnded;
    // advManager::heroLoses' screen after the hero is gone: updateRadar(1, 1, 0, 0, 0) and the adventure window's
    // updateHeroLocators(-1, 1, 1) (adv::OwnershipContext::heroLost). Unset: nothing.
    std::function<void()> heroLostShown;

    // ADV_COMMAND_SELECT_HERO / SELECT_TOWN (a click on one's own hero or town): the context. 0 or kNotReproduced.
    int SelectHero(int32_t hero);
    int SelectTown(int32_t town);
    // doAdvCommand's arms through the cell under the pointer (get_mouse_map_point: `point`): SELECT_HERO (4) /
    // SELECT_TOWN (5) set the context of the cell's hero / town (its extra info) with wait = !isLocalHuman(the current
    // player) (processWaitingHover sets them: another player's turn); SHIPYARD (8) runs doEventShipyard on the cell
    // (processHover with no current hero over a shipyard of the local player's team). 0, kStop or kNotReproduced.
    int SelectCommand(int32_t command, uint32_t point);
    int ShipyardCommand(uint32_t point);
    // ADV_COMMAND_MOVE_HERO: the current hero towards the target cell. moved: at least one step was taken. 0, kStop
    // (the game is over) or kNotReproduced (failed()).
    int MoveHero(uint32_t target, bool& moved);
    // processDeSelect's MOVE_ID: ADV_COMMAND_WALK_ROUTE, the current hero towards its destination.
    int WalkRoute(bool& moved);
    // processMapSelect's click on a reachable cell other than the destination: the destination set, showRoute(1, 1, 1).
    int ShowRouteTo(uint32_t target);
    // processDeSelect's SLEEP_ID. 0 or kNotReproduced.
    int Sleep();
    // CAST_SPELL_ID's windows: the spellbook's m_dialogReturn (a spell, or 0x7801 cancel); TDimensionDoorWindow's last
    // hovered cell of the view (none: the window left at once) and whether it was clicked; TTownGateWindow's choice
    // (an index into GateTowns, -1 cancel).
    struct SpellWindows {
        int32_t spell = 0x7801;
        bool hovered = false, click = false;
        int32_t hoverX = 0, hoverY = 0;
        int32_t townIndex = -1;
        // The windows themselves when set (h3_game): advManager::viewWorld's window for View Earth / View Air (after
        // demobilizeCurrHero, before the mana); TDimensionDoorWindow / TSkuttleBoatWindow (spell 8 / 1) run where the
        // original runs them, filling hovered / hoverX / hoverY (the last hovered cell) and click (m_dialogReturn 1);
        // TTownGateWindow over the given towns, returning an index into them (-1 cancel). Unset: the fields above.
        std::function<void(int32_t spell, int32_t level)> viewWorld;
        std::function<void(int32_t spell, SpellWindows& out)> pickCell;
        std::function<int32_t(const std::vector<int32_t>& towns)> pickTown;
    };
    // advManager::checkCastSpell. 0, kStop or kNotReproduced.
    int CastSpell(const SpellWindows& c);
    // The adventure spells (0..9) the spellbook lets the current hero cast: available and within its mana at its magic
    // ground (the spellbook's own check). nullopt: not reproduced.
    std::optional<std::vector<int32_t>> CastableSpells() const;
    // TTownGateWindow's list: the towns of the current hero's team without a visitor, in order.
    std::vector<int32_t> GateTowns() const;
    // ADV_COMMAND_VIEW_TOWN: the local player's current town viewed (recorded as the visits record town::view, then
    // windows->TownScreen). 0 or kNotReproduced.
    int ViewTown(adv::VisitWindows* windows);
    // The town screen's session (called by VisitWindows::TownScreen): TownOpen, the actions, TownClose. Each 0 or
    // kNotReproduced (TownSpellbook: nullopt).
    int TownOpen(int32_t town);
    int TownClose(int32_t town);
    // The buildings the hall lets the local player buy now (buildable, affordable, not built). nullopt: not reproduced.
    std::optional<std::vector<int32_t>> TownBuildable(int32_t town) const;
    int TownBuild(int32_t town, int32_t building);
    int TownHire(int32_t town, int32_t hero);  // after doTavern chose `hero`
    std::optional<town::SpellbookOffer> TownSpellbook(int32_t town);  // the prompt answered through hooks.answer
    int TownBlacksmith(int32_t town, bool buy);  // the visitor (the caller checks there is one)
    // A dwelling's recruit dialog (recruitUnit(town, dwelling, 1) and update(1, -1)), its creature choice, the slider
    // (n) or the maximum button (n < 0), the accept button. nullopt / kNotReproduced: not reproduced.
    std::optional<town::RecruitUnit> TownRecruitOpen(int32_t town, int32_t dwelling);
    int TownRecruitSelect(town::RecruitUnit& u, int32_t slot);
    int TownRecruitAmount(town::RecruitUnit& u, int32_t n);
    std::optional<town::AcceptResult> TownRecruitAccept(town::RecruitUnit& u);
    // TBlacksmithWindow's buy button (town::BlacksmithCanBuy). nullopt: not reproduced.
    std::optional<bool> TownBlacksmithCanBuy(int32_t town);
    // The strips (townManager::setArmyCommand and doCommand 2, 3, 5): a stack of the garrison strip (town::getArmy) or
    // the visitor's (hero) clicked onto a slot; split: the split window's choice (the shift key), its destination
    // amount and whether it was accepted. TownStripCommand: the command the click gives (town::StripCommand; -2: the
    // selection moves, -1: none, 1: the creature's window). nullopt / kNotReproduced: not reproduced.
    struct StripMove {
        bool srcHero = false, destHero = false;
        int32_t srcIndex = 0, destIndex = 0;
        bool split = false, splitAccept = true;
        int32_t splitAmount = 0;
    };
    std::optional<int32_t> TownStripCommand(int32_t town, const StripMove& m) const;
    int TownStrip(int32_t town, const StripMove& m, int32_t command);
    // doCommand 7 (the visitor into the garrison), 8 (out of it), 9 (the heroes swapped): the refusals' messages,
    // newStrips' giveSpells for the new visitor. 0 or kNotReproduced.
    int TownHeroCommand(int32_t town, int32_t command);
    // The shipyard (DOCK_ID): game::getBoatsBuilt below 64 opens TShipWindow (else a message); buy: its buy button
    // (town::ShipyardCanBuy, the caller checks). 0 or kNotReproduced.
    int TownShipyard(int32_t town, bool buy);
    std::optional<bool> TownShipyardOpens() const;
    bool TownShipyardCanBuy();
    // The hall (townManager::handleHallClick): the Grail's prompt or message (answered through hooks.answer), then the
    // hall. nullopt: not reproduced; else whether the hall opens.
    std::optional<bool> TownHall(int32_t town);
    // The Portal of Summoning (doPortalOfSummoning): its recruit dialog, or none (the message shown). nullopt: not
    // reproduced (failed() set) or none (failed() unset).
    std::optional<town::RecruitUnit> TownPortalOpen(int32_t town);
    // Inferno's Castle Gate (townManager::doTownGate, the visitor's): TTownGateWindow over the local player's other
    // Inferno towns with the gate and no visitor (TownGateTowns), the choice an index (-1 cancel): the visitor
    // teleported, town::giveSpells(0) there, the new town viewed (changeTown: setupExtraStuff, updateShipyard,
    // newStrips) with the visitor's special building effects. Returns the town viewed afterwards (kNotReproduced:
    // not reproduced). Without a visitor: the message.
    std::vector<int32_t> TownGateTowns(int32_t town) const;
    int32_t TownCastleGate(int32_t town, int32_t index);
    // The marketplace family (h3/town/market.h) in the town screen: the entry (kTownMarketplace: doMarketplace, the
    // marketplace of a local human owner; kTownMerchants: doArtifactMerchants; kTownFreelancers:
    // doFreelancersGuild(town); the last two need a visitor) with doMarket's first window; a tab (another window,
    // doMarket's reset); the window's messages: what is given (a resource, an artifact slot, a stack), what is
    // received (a resource, a recipient's slot, a merchant's slot), the slider, the maximum, the trade, the backpack's
    // arrows (value 1: right). TownMarketOpen: nullopt not reproduced, false not opened (the message). The others: 0
    // or kNotReproduced.
    enum TownMarketEntry : int32_t { kTownMarketplace = 0, kTownMerchants = 1, kTownFreelancers = 2 };
    enum MarketClick : int32_t { kMarketGiven = 0, kMarketReceived, kMarketSlider, kMarketMaximum, kMarketExecute,
                                 kMarketArrow };
    std::optional<bool> TownMarketOpen(int32_t town, int32_t entry, town::Market& m);
    int TownMarketTab(town::Market& m, int32_t window);
    int TownMarketClick(town::Market& m, int32_t click, int32_t value);
    // The creature's window (game::viewArmy 0x4c6c50 (0x4c6910) with h3/town/upgrade.h): what it offers (the upgrade,
    // -1 none; whether the current player can pay it; the dismiss button) and its button (dialogReturn: 0x7803 dismiss,
    // 0x12c upgrade, else nothing). In the town (doCommand 1): a stack of the garrison strip or the visitor's, with the
    // strip's hero and the town (dismiss unless the strip's hero keeps a single stack). On the hero screen: the hero's
    // stack without a town (dismiss with more than one stack). nullopt / kNotReproduced: not reproduced.
    struct ArmyWindow {
        int32_t upgrade = -1;
        bool canPay = false, dismiss = false;
    };
    std::optional<ArmyWindow> TownArmyWindow(int32_t town, bool heroStrip, int32_t slot);
    int TownArmyChoice(int32_t town, bool heroStrip, int32_t slot, int32_t choice);
    std::optional<ArmyWindow> HeroArmyWindow(int32_t slot);
    int HeroArmyChoice(int32_t slot, int32_t choice);
    // The hero screen's army strip: the stack selected before (selected) clicked onto another slot: with the shift
    // key and an empty slot or the same creature the split window (armyGroup::splitArmy unrestricted: its amount and
    // accept), else the same creature merged, else the two swapped (armyGroup::swap(slot, army, selected)). kind:
    // 5 split, 2 merge, 3 swap. 0 or kNotReproduced.
    int HeroArmyMove(int32_t selected, int32_t slot, bool shift, int32_t splitAmount, bool splitAccept, int32_t& kind);
    // The formation buttons (0x7a loose: tight cleared; 0x7c tight: set; 0x7e grouped toggled), the backpack's arrows
    // (rotateBackpackLeft 0x4dbdb0 (0x4dc020), rotateBackpackRight 0x4dbe10 (0x4dc080)).
    int HeroFormation(int32_t button);
    int HeroBackpackRotate(bool right);
    // A right click on a worn artifact in SoD: a combination's disassembly (showDisassembleArtifactDialog's question,
    // disassembleCombinationArtifact) or, with every part worn, the assembly (showAssembleArtifactDialog,
    // assembleCombinationArtifact); answered through hooks.answer. nullopt: not reproduced; else whether it asked.
    std::optional<bool> HeroArtifactRightClick(int32_t slot);
    int townScreens() const { return townScreens_; }
    // The hero screen (ADV_COMMAND_VIEW_HERO): HeroScreenOpen (the hero shown; -1: no current hero, nothing happens;
    // nullopt: not reproduced), the clicks, HeroScreenClose (with doAdvCommand's tail). Slots and indexes as the
    // window's (body 0..18, backpack 0..63); the caller picks what the window allows.
    std::optional<int32_t> HeroScreenOpen();
    std::optional<bool> HeroCanDismiss();
    std::optional<bool> HeroCanPutBody(int32_t slot);
    int HeroTakeBody(int32_t slot);
    int HeroTakeBackpack(int32_t index);
    int HeroPutBody(int32_t slot);
    int HeroPutBackpack(int32_t index);
    bool HeroDismissClick();  // the question asked (hooks.answer); true: accepted, the window ends
    int HeroScreenClose();
    const game::HeroArtifact& dragged() const { return dragged_; }
    int heroScreens() const { return heroScreens_; }
    int dismissals() const { return dismissals_; }
    // TDimensionDoorWindow's m_dialogReturn after the last CastSpell (1: a cell chosen).
    int32_t doorReturn() const { return doorReturn_; }
    // The turn's worlds (the hero context's: the diff tests call the context functions with other arguments).
    AiTurn::Worlds& worlds() { return turn_->worlds(); }
    // processKeyPress's KEYCODE_D (the local human with a current hero): processSearch(-1, -1, -1). 0 or
    // kNotReproduced.
    int Dig();
    // advManager::processSearch(x, y, z) with the point given, the computer's call (aiAttemptMove at its grail
    // guess): AiTurn::ProcessSearch for the current player as it is (human or not), no messages.
    int Search(int32_t x, int32_t y, int32_t z);
    // processKeyPress's KEYCODE_P: advManager::viewPuzzle 0x41a7f0 (0x41a750): demobilizeCurrHero(0, 1),
    // game::setupPuzzlePieces(the local player, 0) (sRand), the puzzle window (windows->Puzzle). 0 or kNotReproduced.
    int ViewPuzzle(adv::VisitWindows* windows);
    // processDeSelect's KINGDOM_OVERVIEW_ID: game::overview's window; when the player leaves it through a town's
    // button (g_overviewReturnAction 2, town: g_overviewReturnActionExtra; -1: closed), demobilizeCurrHero(0, 1) and
    // that town viewed (town::view: the record, windows->TownScreen). What the overview's own buttons open (the hero
    // screens) is not modelled. 0 or kNotReproduced.
    int KingdomOverview(int32_t town, adv::VisitWindows* windows);
    // Not modelled because they change no game state: the quest log (doQuestLog: the window over the active quests),
    // the scenario info (game::showScenInfo; its restart button leaves the game), the spellbook of the hero screen
    // (TSpellbookWindow in the context "neither": no cast).
    // The adventure options' Replay (advManager::doAdventureOptions' arm): game::playRecordedEvents GOG 0x49d7a0
    // (h3/adv/event_replay.h) in the turn's worlds - the other players' recorded events undone and replayed, drawn
    // through mapDrawn, the input after each record through replayInput (a message id; unset: none) and
    // replayDefeat (a player-death record's dialog). walkSpeed: g_config.m_walkSpeed[0] (at most 4 while replaying,
    // then restored). 0 or kNotReproduced.
    std::function<int32_t()> replayInput;
    std::function<void(int32_t player, const std::string& text)> replayDefeat;
    int ReplayEvents(int32_t& walkSpeed);
    // game::replayAvailable GOG 0x49da70: a recorded event of another player than the local one.
    bool ReplayAvailable() const;
    // processDeSelect's END_TURN_ID: whether the "heroes can still move" question is asked (nullopt: not reproduced).
    std::optional<bool> EndTurnAsks();
    // The question recorded (hooks.dialogs) and answered: whether the turn ends (the answer 0x7805, accept). Without
    // the question the turn ends. nullopt: not reproduced.
    std::optional<bool> EndTurn(int32_t answer);

    // The town services' world over the turn's worlds (oc and hw are filled for it; h3_game's town screen uses it).
    town::ServicesWorld Services(map::OwnedArtifactContext& oc, game::HeroWorld& hw);

    // The adventure manager's input (h3/adv/adv_manager.h, h3_game) reaches the turn's context and step worlds and
    // advManager::doEvent (a visit of the cell, as SPACE and the keypad's step call it) through these.
    adv::HeroContextWorld& ContextWorld();
    // A test aid (not the game's): advManager::teleportTo of a hero of the turn's player to a cell, as a spell's
    // teleport does it. 0 or kNotReproduced.
    int TeleportForTest(int32_t hero, uint32_t point);
    // advManager::doNetCombat GOG 0x4acd70's battle at the defender's machine (adv::NetDefenderCombat over this
    // turn's visit world).
    int NetDefenderCombat(int32_t leftHero, uint32_t point, int32_t rightPlayer, int32_t rightTown, int32_t rightHero,
                          combat::AiArmy& rightArmy, int32_t seed, int& winner,
                          adv::VisitWorld::HumanBattleResult* result);
    adv::AdvStepWorld& StepWorld();
    // The turn's level world: sRand's last seed as hero::checkLevel left it (the game's copy is synced after a command).
    uint32_t LevelSeed();
    int Visit(map::MapCell* cell, uint32_t point) { return DoEvent(cell, point); }
    // The chat line's cheat codes of the local human (checkAdvCheatCode GOG 0x402450: adv::CheckAdvCheatCode, in
    // human_cheat.cpp) in the turn's worlds: getCurrHero of the turn's player, the level world (nwcneo's level-ups:
    // hooks.levelUp), giveArtifact's context, the visibility, viewPuzzle (ViewPuzzle with `windows`), checkEndGame
    // (CheckEndGame unless the hooks give one), the reseed; the screen through the hooks. 0, kStop (a pill ended the
    // game) or kNotReproduced.
    struct CheatHooks {
        std::function<void()> updateBottomView, redrawAdvScreen, updateResourceDisplay;
        std::function<void(bool saturated)> graphics;
        std::function<void(const std::string& text)> limitDialog;
        std::function<int(int32_t forceWin)> checkEndGame;  // unset: CheckEndGame (a game ended gives kStop)
        adv::VisitWindows* windows = nullptr;               // nwcoracle's puzzle window
        uint8_t* buildAllBuildings = nullptr;               // g_buildAllBuildings
        uint8_t* saturated = nullptr;                       // ResourceManager::SaturatedGraphicsEasterEgg
        uint8_t* campaignCheater = nullptr;  // also set when the game's campaign record was marked (h3_game's copy)
    };
    int CheatCode(std::string& line, const CheatHooks& hooks);
    // The Windows menu bar's game commands (handleAppSpecificMenuCommands GOG 0x4f4350: adv::HandleAppSpecificMenuCommands,
    // in human_cheat.cpp) in the turn's worlds: the game, the turn's player, the reveal's visibility, giveArtifact's
    // context, the tables, the cheater marks, the reseed, checkEndGame (CheckEndGame unless `outside` gives one). The
    // rest - the screen, m_debugViewAll (the adventure view's), the menu's check marks, the window's close, the combat
    // manager's part - is the caller's, in
    // `outside`. *result: what appCommand returns. 0, kStop (a forced victory or defeat ended the game) or
    // kNotReproduced.
    int MenuCommand(int32_t id, adv::MenuCheatWorld outside, int32_t* result);
    // g_buildAllBuildings 0x6aaa5c as the game holds it (nwczion toggles it): the town screen's setupExtraStuff then
    // builds every eligible building (SetupTown). Unset: the flag is off.
    const uint8_t* buildAllBuildings = nullptr;
    // checkEndGame(forceWin) in the turn's worlds (game::CheckEndGame; the adventure's cheat codes force a victory, 1,
    // or a defeat, 2). 0, kStop when the game ended, or kNotReproduced.
    int CheckEndGame(int32_t forceWin);
    // The turn's victory checks ended the game (g_gameOver in the turn's worlds).
    bool GameOver();

    const char* failed() const { return failed_; }
    int visits() const { return visits_; }
    int steps() const { return steps_; }
    int interruptions() const { return interruptions_; }
    int digs() const { return digs_; }
    int casts() const { return casts_; }
    int teleports() const { return teleports_; }
    int scuttled() const { return scuttled_; }

private:
    int Walk(bool walkRoute, bool& moved);
    int DoEvent(map::MapCell* cell, uint32_t point);
    int Done(int v);
    int Refuse(const char* why);
    void Message(const std::string& text);
    int32_t Dialog(const game::EndGameDialog& d);  // recorded and answered (hooks.answer)
    int CheckDimHero();
    int Cast(const SpellWindows& c);
    int DimensionDoor(const SpellWindows& c, int32_t level);
    int TownGate(const SpellWindows& c, int32_t level);
    std::optional<bool> DoorAllowed(int32_t hoverX, int32_t hoverY) const;
    map::MapCell* HoverCell(int32_t hoverX, int32_t hoverY) const;
    int ScuttleBoat(const SpellWindows& c, int32_t level);
    bool LocalHuman(int32_t p) const;
    game::HeroState& ScreenHero();
    town::RecruitWorld Recruits(map::OwnedArtifactContext& oc, game::HeroWorld& hw);
    int SetupTown(int32_t town);   // setupExtraStuff, setupTown's updateShipyard, newStrips' giveSpells
    int NewStrips(int32_t town);   // newStrips' giveSpells(0) for a visitor with the mage guild
    int GiveSpells(int32_t town);  // town::giveSpells(0)
    std::string GeneralText(size_t row) const;
    town::MarketWorld Markets(map::OwnedArtifactContext& oc, game::HeroWorld& hw);
    int32_t LocalPlayer() const;
    GameState& st_;
    const TurnData& data_;
    AiTurnHooks& hooks_;
    AiSession& session_;
    HumanConfig config_;
    std::unique_ptr<AiTurn> turn_;
    const char* failed_ = nullptr;
    int visits_ = 0, steps_ = 0, interruptions_ = 0, digs_ = 0, casts_ = 0, teleports_ = 0, townScreens_ = 0,
        scuttled_ = 0;
    int32_t doorReturn_ = 0, lastHoverY_ = -1;
    int32_t heroScreenHero_ = -1;
    game::HeroArtifact dragged_;
    bool dismissed_ = false;
    int heroScreens_ = 0, dismissals_ = 0;
};

// townManager::doTownGate GOG 0x5d8480's list for TTownGateWindow::addTown: the local player's towns (getLocalPlayer's
// list) other than `town` that are Inferno with the Castle Gate (building 22, included) and no visitor, in the list's
// order. nullopt where the original reads through a hacked list: an id -1 (getTown's NULL) or past the towns, a count
// past the 48 slots.
std::optional<std::vector<int32_t>> CastleGateTowns(const map::NewMapGame& g, int32_t localPlayer, int32_t town);

}  // namespace h3::play
