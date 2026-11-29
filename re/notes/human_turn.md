# The human player's turn in the game loop (2026-10-29, round `affectionate-mahavira`)

## What the loop is now

`play::RunGame` (`src/h3/play/next_player.*`) is the original's loop: the current player's turn, then
`game::nextPlayer` (GOG 0x4c6fe0), until the day limit or the end of the game. `RunDays` (the AI-only loop of the
integration) stays for `Diff_E2E_AiDays`.

- **The order** (nextPlayer): the humans in order, then the computers in order, `game::perDay` after the last computer
  (`g_netLocalGamePos` stands at the player count during perDay: its shroud records carry player 8). With computers
  only it is 0..7 then perDay, as before. Disabled players (isDead) are skipped; a player with nothing left still gets
  a turn (checkEndGame kills it at the end of a turn).
- **The end of a turn**: the victory sweep and checkEndGame (`game::EndOfTurnChecks`, run for real), the tavern heroes'
  reservation (flag 0x20000) cleared, the death countdown, an autosave for a local human (a hook), deactivateCurrTown /
  deactivateCurrHero.
- **The start of a turn**: clearEventRecords(player) (the records up to the end of that player's first run; newMap's
  shroud and show-hero records and the play records are one list), every hero, tavern hero and garrison hero at full
  movement (getMobility; garrison heroes wake up), a computer's AI theme draws `random(1, 3)` (startAITheme — the only
  game-visible effect of the music), `g_completeDrawEnabled` 0 for a computer and 1 for a human (cancelComputerScreen),
  `g_mapVisibilityBit` the human's bit; then `game::doNewTurn`: a computer's timed and town events; a local human's
  checks (`NewTurnChecks`), events, the death countdown's message, the first mobile hero (`playerData::nextHero`) or the
  first town as the context, the new week's / month's message (arraytxt's g_newTurn, g_weekNames, g_monthNames).
- **setupFirstPlayer**: the first human; `g_mapVisibilityBit` is getLocalPlayerGamePos's (hot seat: that player, else
  `g_localGamePos`).
- **Events**: `checkForTimeEvent` / `checkForTownEvent` (the day is getCurrentTurn; the human/computer flag by the
  current player's kind; the colour mask), `giveTimeEventReward` (resources not below 0; a local human's window shows a
  loss as what was there, −100000 more; campaign 8 scenario 0 day 36 halves the towns' dwellings 0..3),
  `town::giveEventReward` (the .h3m building bits through g_eventBuildingIds read with 44 columns of a 41-column
  table — row 8's columns 41..43 are the words after the table, `TurnData::eventBuildingsTail`; the buildings allowed
  and not built, no shipyard without a dock site; buildBuilding(b, 0, 1); the dwelling bonuses to the upgraded
  dwelling when built, else the dwelling; the windows in batches of 8).

## The human's commands (`src/h3/play/human_turn.*`)

`play::HumanTurn` holds the turn's worlds (the AI turn's, `turn_worlds.h`) and ports what `advManager::doAdvCommand`
(0x407b80) does for the commands the main loop's handlers choose:
- MOVE_HERO / WALK_ROUTE: the destination; `seedTo` (now ported, `adv::SeedTo`: a type-0 search, limit 59999, resumed
  while the last search is valid and not complete); buildPath (the hero's movement as the limit when it flies or walks
  on water, else 59999); the hero awake; mobilizeCurrHero(1, 0, 0); the steps (`adv::AdvMoveHero`, computerMove 0) from
  the first until an event cell, no move, a battle or a triggered event; reseed; hideRoute(0, 1, 1) — the destination
  dropped — when the hero arrived or met an event; stopCursor(1); `advManager::doEvent` (0x4aaaa0: dispatchEvent for a
  human, then the creatures / resources victories with checkEndGame); the command's tail (`m_lastHoverX` −1).
- SELECT_HERO / SELECT_TOWN: setHeroContext / setTownContext (drawChanges).
- `EndTurnAsks`: processDeSelect's END_TURN_ID question (hasMobileHero, the move reminder, not a tutorial).
- A local human hero's level-up (hero::checkLevel's TLevelUpWindow): `AiTurnHooks::levelUp`.
- The AI's gifts to a local human ally (makeGift's two extendedDialog windows: the gift, then the giver's request for
  the resources it is short of — the surplus of a resource with supply below demand stays negative):
  `AiTurnContext::giftDialog`.

Found on the way:
- `g_searchArray` persists for the whole game: a human's seedTo goes on with the last search while the advManager's
  flags say it is valid and complete — also a search the AI made. `AiSession::search` replaces the AI turn's own
  array (the AI's searches always start afresh, so the AI test is unchanged).
- setHeroContext seeds the route to the hero's destination for a local human (seedTo after reseed): the advManager's
  seeding flags are part of the state compared.
- The level world keeps sRand's seed during a visit: the human's steps and visits write it back to the game.

## The test (`Diff_E2E_HumanDays`, `tests/difftest/diff_object_visit.cpp` + `e2e_human.*`)

Diff_E2E_AiDays' games (`E2eGames(bool humans)`) with each living player human and local one time in three (at least
one). The image runs its own setupFirstPlayer, doNewTurn, nextPlayer and doAdvCommand (their screen calls entry-patched:
the rollover text, the pointer, the music, the computer screen, the input, the map's origin, the buttons; stand-ins for
the sound manager, the adventure window with a vtable and the walk samples; autosave and the blackout off); the
level-up window's constructor and doModal recorded and answered from the scripted stream. The human's turn: up to five
scripted commands (a hero of the player selected, the current hero moved to a cell within 6 — half the time an
object's entrance), ours first (what ours refuses the image is not asked to run: its visible battle would load the
combat screen). Compared after every command and every nextPlayer: the dialogs (normalDialog, extendedDialog, the
level-up windows), the visit flags, the model calls, the advManager's context fields, the visibility bit, the current
player, the end of the game, the whole game (MapRun::Compare); saved and compared after every day.

## Numbers

Sample (every 4th sampled map, 9 days): 115 human turns (54 moves, 31 visits), 287 hand-overs alike, 67 timed events,
3 town events, 128 new turn messages, every game alike to its end or refusal. Refusals met: human battles (5; the
human battles block), the mine guards' window of a human (1), the AI's own crashes as before.

H3_FULL (all 398 maps, 7 days): 6006 AI turns, 3394 human turns (1962 moves, 1090 visits), 9196 hand-overs alike,
1761 days saved alike, 1590 timed events, 365 town events, 3742 new turn messages; no difference. Stops: human battles
(136 + 9 AI attacks on humans + 6 creature banks), the human visits not ported (28), the guards' prompts and windows
(16), the AI's known crashes, perDay's rumour (11), town events whose buildBuilding refuses (4).

Fixed on the way: showCreatureRewards gives the count only to the creatures after the first (the format carries the
first count; homm3-decomp's source has it for every one); the test stand's getBuildingName in showBuildingRewards
(the image's text tables are not loaded: our texts); a show-boat record over a boat slot that getNewBoatId appended and
nothing placed since (a summon-boat search's) carries that caller's stack bytes (the record comparisons accept them).

## The human's other commands (2026-10-30, round `human-commands`)

`play::HumanTurn` now ports the rest of what a human does on the adventure map, each driven by
`Diff_E2E_HumanDays`' script and run by the image's own code (its windows replaced by stand-ins that replay the
choices ours made):
- **WALK_ROUTE and shown routes.** `advManager::showRoute` (0x418dd0) is ported without the drawing
  (`adv::ShowRoute`: seedTo, buildPath(59999), the route shown or hidden with the destination dropped) and is called
  where the original calls it: setHeroContext's showRoute(0, 0, 1) for a local human, doAdvCommand's
  showRoute(1, 0, 1) when g_config.m_showRoute is on or a route was shown, the walk's end (shown again for WALK_ROUTE
  or with the option), checkDimHero (an immobile current hero). The image's showRoute now runs for real in the human
  E2E (a route array; `AddScreenEntries`' seedTo flag also keeps showRoute). processMapSelect's route click is
  `ShowRouteTo`; processDeSelect's MOVE_ID is `WalkRoute`. setTownContext's hideRoute(0, 0, 1) was missing.
  showRoute rebuilds the path with 59999 before the walk: the steps follow the search as it is after it.
- **The keys that interrupt a walk.** After each step (unless the hero flies or walks over water it cannot land on:
  isFlying(1) / canWalkOnWater(1) with hero::canLand) the original polls the input; a key, a button or a widget stops
  the walk (stopCursor; the destination dropped unless the show-route option is on). `HumanTurn::interrupt` is the
  poll; the stand's getEvent returns a key at the scripted poll.
- **Sleep and the end turn's question** (processDeSelect's SLEEP_ID and END_TURN_ID, the image's own
  processDeSelect): the local player's current hero asleep (hideRoute, the next mobile hero) or awake; the "heroes
  can still move" question (genrltxt 56) with the script's answer — declined, the turn goes on with more commands.
  The image's nextPlayer inside processDeSelect is recorded; the loop runs the real one after the turn.
- **Digging** (processKeyPress's KEYCODE_D: processSearch(-1, -1, -1) for a human): the messages (full movement, a
  full backpack, water, not diggable, nothing found), insertObject's hole (= `adv::PlaceObjectOnMap`), the Grail
  (g_grailOwner = `GameState::g69955c`, the two messages, giveArtifact), every living player's grail guess
  (computeUALoc), the movement spent, checkDimHero.
- **Adventure spells** (CAST_SPELL_ID: checkCastSpell with the spellbook's choice among the castable spells): cursed
  ground above level 1 and garrisons refuse (messages); View Earth / View Air (viewWorld's window: only
  demobilizeCurrHero(0, 1) changes the game; the mana); Dimension Door (TDimensionDoorWindow: the hovered cell of the
  view — m_lastHoverX/Y stay as the window left them —, allowed when neither blocked nor an entrance; water for a
  hero in a boat and land otherwise; teleportTo; 300 movement, 200 at expert; the casts counted against the
  mastery's limit); Town Portal (TTownGateWindow's choice at advanced mastery and above, else the nearest team town by
  squared distance without z; not occupied; giveSpells; checkForArtifactTransportWin with checkEndGame); Summon Boat,
  Visions and Fly now record a local human's messages (`AdvSpellWorld::message`). Scuttle Boat's window is still
  refused (no human chooses a boat yet).
- **The town screen.** `VisitWindows::TownScreen(town)` runs after the visit's town::view record, and
  ADV_COMMAND_VIEW_TOWN (`HumanTurn::ViewTown`) records and runs it too: townManager::open's special building effects
  on the garrison hero and the visitor; then the actions (h3/town): a building the hall offers (canBuild and canBuy
  of setupCastle; buyBuild's payment, buildObj), the tavern's hire (doTavern's window = the map tavern's records;
  doTownTavern: town::hire and the visitor's special buildings), the mage guild's spellbook (handleMageGuildClick's
  messages and question, giveSpells), the blacksmith (TBlacksmithWindow's buy button); at the end the visitor of
  g_curWatchPlayer becomes the context. **g_curWatchPlayer** is game-loop state (setupFirstPlayer: the local player;
  nextPlayer: a local human whose turn begins): `AiSession::curWatchPlayer`, compared after each hand-over. The image
  replays the session in its town::view stand-in with its own town::applySpecialBuildingEffect, getBuildCost and
  buildBuilding, doTavern + town::hire, handleMageGuildClick (a stand-in townManager), doBlacksmith.
- **The hero screen** (ADV_COMMAND_VIEW_HERO, heroView): the current hero demobilized when off a hero entrance; the
  clicks of handleArtifactClick / handleBackpackClick (a worn artifact or a backpack entry taken; put on a slot that
  takes it, the slot's artifact taken in its place, the combination's assembly offered in SoD; put in the backpack);
  the dismiss button (enabled unless the hero stands in a town or its loss loses the game, and the player keeps a town
  or another hero) with its question; the window's destructor gives a dragged artifact back (giveArtifact(art, 0, 0));
  hero::deallocate(1, 0) or the maximum movement recomputed. The image's heroView runs with a window stand-in whose
  doModal replays the clicks.

Found on the way:
- Every normalDialog the image shows takes an answer from the scripted stream: ours must too (`HumanTurn::Dialog`),
  even for a message, or the streams drift (a later level-up's choice differed).
- hero::removeArtifact has two overloads: by slot (0x4e2bd0) and by artifact (0x4e2dd0).
- A player killed by the death countdown releases its mines: the image recolours the flags through g_playerPalette
  (the stand gives it a zero palette).

Not compared: the blacksmith's bought-machine message (g_townCommand is a stand-in in the stand; dropped on the
image's side), the screens themselves.

Not done (see the next section for what the following block added):
- The image's processMapSelect / processKeyPress themselves: the script calls the handlers' arms directly.
- Human battles and the windows the visits still refuse (garrison / join window, the mine guards' prompt) belong to
  their own blocks.

## The rest of the human's commands (2026-10-30, round `hungry-banach`)

Every command below is chosen on our side (`play::HumanTurn`) by `Diff_E2E_HumanDays`' script and replayed by the
image's own functions (`tests/difftest/e2e_human.cpp`); the game, the dialogs and the records are compared after each
command as before.
- **The town screen's session** now also runs townManager::open's `setupExtraStuff` (Castle and Fortress create
  building 23, Stronghold 27, Conflux 22; the build-everything cheat is not modelled) and the state `setupTown` changes
  (town::updateShipyard; newStrips' town::giveSpells(0) for a visitor with the mage guild). The image runs its own
  setupExtraStuff and updateShipyard.
- **The strips** (townManager::doCommand on a stand-in townManager whose strips carry +0x24 position, +0x28 owner,
  +0x6c army, +0x74 hero): setArmyCommand's command (`town::StripCommand`) for a click of the garrison's or the
  visitor's stack onto a slot; merge, swap and split (TSplitWindow's amount and accept; the split's restricted sides:
  the visitor's strip and a garrison with a garrison hero); the creature's window (doCommand 1: game::viewArmy with
  the strip's hero and the town: dismiss, the dwelling's or the specialty's upgrade paid by g_currentPlayer); the hero
  buttons 7, 8, 9 with their refusals (genrltxt 276; 19 with the hero count; 20) and newStrips' giveSpells.
- **The shipyard** (DOCK_ID, a dock without a boat): getBoatsBuilt below 64 (else genrltxt 52 at 208, 40), the buy
  button (local human, 1000 gold and 10 wood of the local player): createBoat at the dock site, buildObj(20), the
  payment. The image replays the arm with its own getBoatsBuilt, createBoat and buildBuilding.
- **The hall** (handleHallClick, the image's own with doHall and buildObj stubbed): the Grail's prompt (genrltxt 598)
  or the "lacks faith" message once (674); accepted: the Grail taken, the grail building, checkForGrailBuildingWin and
  checkEndGame.
- **The Portal of Summoning** (doPortalOfSummoning, the image's own; its recruitUnit driven as a dwelling's): the
  creature rolled when none (setSummoningGenerator), or TCommand.txt line 30.
- **The Castle Gate** (doTownGate, the image's own; changeTown's setupTown stubbed to its state): the local player's
  other Inferno towns with the gate and no visitor, the choice; the visitor teleported (teleportTo(…, 0, 0, 0, 0)),
  giveSpells(0) there, setupExtraStuff and setupTown of the new town, the visitor's special building effects; the
  session goes on in the new town and town::view's end takes its visitor.
- **The marketplace family** (doMarketplace for the local human owner, doArtifactMerchants and
  doFreelancersGuild(town) with a visitor): doMarket's windows are stand-ins whose doModal sends the session's
  messages to the window's own handler (selections, the slider callbacks, the maximum, the trade, the backpack arrows)
  and its tab buttons (each window's: trade 1, 2, 4; give 0, 2; buy 0, 1, 3; sell artifacts 0, 1, 2; sell creatures 0,
  1 — the target is codeY − 16). The script gives the slider, the maximum and the trade only with a whole selection
  (the original would trade resource −1: the window greys them out).
- **The hero screen**: the army strip (split with the shift key and an empty slot or the same creature: armyGroup
  ::splitArmy unrestricted; merge; swap(slot, army, selected)), the creature's window (viewArmy without a town:
  dismiss with more than one stack, the specialty's upgrade), the formation buttons (+0x48: 0x7a clears bit 0, 0x7c
  sets it, 0x7e toggles bit 1), the backpack's arrows (rotateBackpackLeft / Right), a right click on a worn artifact in
  SoD (showDisassembleArtifactDialog / showAssembleArtifactDialog — the description of the clicked artifact — then
  disassembleCombinationArtifact / assembleCombinationArtifact).
- **Scuttle Boat** (advManager::skuttleBoat 0x41cdf0 (0x41cf70)): TSkuttleBoatWindow as Dimension Door's (the view's
  last hovered cell; a click on a boat's trigger cell returns 1), else genrltxt 732; sRandom(1, 100) within the
  mastery's chance: the boat's restoreCell, unallocated, reseed; else genrltxt 338 for a local human; the mana.
- **The puzzle key** (viewPuzzle: demobilizeCurrHero, setupPuzzlePieces of the local player, the window) and **the
  kingdom overview** (processDeSelect's KINGDOM_OVERVIEW_ID with game::overview stubbed: a town's button
  (g_overviewReturnAction 2) demobilizes the current hero and views the town — the town screen's session).
- No game state, not modelled: the quest log (doQuestLog), the scenario info (showScenInfo; its restart button ends
  the game), the hero screen's spellbook (the context "neither": no cast), the overview's own hero screens.
- `H3_E2E_OFFSET` (0..3) runs another quarter of the sampled maps.

Numbers (H3_FULL, 398 maps, 7 days, 13 min): 4296 human turns, no difference; 982 town screens (136 buildings, 97
recruits, 78 swaps, 36 splits, 2 merges, 49 creature windows with 8 stacks dismissed and 1 upgraded, 80 heroes into
the garrison, 12 out, 1 swap, 193 halls, 38 marketplaces and 1 Freelancer's Guild with 29 trades, 3 portal recruits and
1 empty portal, 2 castle gates cancelled, 40 war machines, 23 spellbooks, 48 hires), 219 hero screens (42 swaps, 14
splits, 2 merges, 53 creature windows with 12 stacks dismissed, 74 formation clicks, 54 backpack arrows, 12 heroes
dismissed), 166 puzzles, 146 kingdom overviews. Not met on the 398 maps: a castle gate taken, a boat bought, the
Grail at a hall, Scuttle Boat cast on a boat (2 casts without a target), a combination disassembled or assembled, the
artifact merchants. One town screen refusal on our side (C-_Shadows_of_the_Forest_POL.h3m day 5; `H3_MAP_TRACE` now
prints its reason).
Found on the way: the stand leaves g_townCommand's line 30 (the Portal of Summoning's "nothing to summon") unloaded;
the stand now points the unloaded lines at our TCommand.txt texts.
