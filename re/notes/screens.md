# The town and hero screens on the UI base (`src/h3/ui/screens/`)

Reference: the original English GOG exe (GOG addresses). Read first: homm3-decomp's `townmgr.cpp`, `hero.cpp`,
`spellbookwindow.cpp`, `advmgr.cpp` (CAdvPopup), `resourcedisplay.cpp`, `window.cpp` (setWinText); every window is
checked by a diff test that builds it with the image's code and with ours over the same game.

| File | What |
|---|---|
| `screen.*` | ScreenWorld (the game, tables, texts, session globals the screens read), ScreenHost (the message box, the pointer, the windows of other parts: creature window, morale/luck boxes, quest log, quick hero, split, video, thieves' guild, heroView), text helpers (genrltxt, Arraytxt blocks, Help.txt blocks, building names), hero luck/morale on the game's towns |
| `adv_popup.*` | CAdvPopup (0x41b040 .. 0x41b1c0) and TResourceDisplay (0x558ba0 .. 0x559020) |
| `mage_guild.*` | TMageGuildWindow (0x5cc980, 0x5ce1c0, 0x5ce370), townManager::setupMage 0x5d6ef0, the window part of handleMageGuildClick |
| `hero_screen.*` | THeroScreenWindow (constructor 0x4de710, setupHeroView 0x4e1a50, windowHandler 0x4dd2d0, status bar 0x4db660, slots, backpack, armies, artifacts dragged between the body and the backpack, combination prompts), setWinText 0x5ffa30, the window part of heroView |
| `spellbook.*` | TSpellbookWindow (0x59bdf0 .. 0x59d040): pages, schools, contexts, costs, descriptions |
| `tavern.*` | TTavernWindow (0x5d70b0 .. 0x5d7e70) and doTavern 0x5d7ec0 |
| `hero_meeting.*` | TSwapWindow 0x5aaa80, swapManager (0x5ae500 .. 0x5b10d0: open, close, main, the selector, slots, backpacks, armies, artifacts, rollovers), CGameChatEdit (inactive), executive::doDialog 0x4b0a10 with mainLoop 0x4b0e40, the dialog part of advManager::heroSwap 0x4aadf0 |
| `hall.*` | THallWindow 0x5c9be0 with its handler 0x461ab0, setupCastle 0x461190 (over h3/town's SetupHall), the window part of doHall 0x5d27b0 |
| `blacksmith.*` | TBlacksmithWindow (0x5d1360 .. 0x5d1c60) with doBlacksmith 0x5d1d30; TShipWindow (0x5d1ef0 .. 0x5d25a0) with doShipyard 0x5d2720 |
| `thieves_guild.*` | TThievesGuildWindow (0x5c8190 .. 0x5c9930), setupThievesGuild 0x5dda10, getCategoryStats 0x5dee70, sortStats 0x5df160, getNumThievesGuilds 0x4cce30, getNumObelisks 0x4baba0, aiApproximateStrength 0x427650 / 0x427690 |
| `town_screen.*` | the town screen: townObject (0x5c2ea0, 0x5c2ff0, Bitmap816::zBufferDraw 0x44fba0), strip (0x5a9d20 .. 0x5aa230), TTownScreenWindow (0x5c34d0 .. 0x5c5b40), townManager (constructor 0x5c3310, setupExtraStuff, open, updateTownInfo, setupTown, newStrips, unloadTown, close, setHeroCommand, setArmyCommand, setCommandAndText, selectArmy, main 0x5d3240, doCommand, moveHeroTo/FromGarrison, redrawTownScreen, resetStrips, cycleOutline, buildObj, doHall, handleHallClick, handleMageGuildClick's purchase, doPortalOfSummoning, doSkeletonTransformer and doUniversity around the host's windows, doTownTavern, getBuildingInfo 0x5d2a40); its tables (`town_screen_data.inc`) come from `tools/scripts/gen_town_screen_data.py` |

## Design
- The screens draw and change a `map::NewMapGame` (heroes, towns, players) with the tables of `game::GameDatabase`;
  the session's globals (local, watched, current player; g_castleOpen; the players' local flags) are fields of
  ScreenWorld. What a screen cannot reproduce sets `ScreenWorld::refused` (with the source line in `refusedAt`).
- The screens' own globals are structs the caller keeps: HeroScreenState (g_currentHero, the dragged artifact, the
  selected army slot, ...), SpellbookMemory (the spellbook's remembered page, school, context, hero, hover latch).
- Windows of other blocks go through ScreenHost; the hero screen's spellbook is ours.
- g_text (0x6973d8) is mirrored in ScreenWorld (`G`, `gTextKnown`): a few rollovers show it unchanged (the meeting's
  skill slots past a hero's skills, the hall's slots of buildings 20 and 26..29); host windows make it unknown.
- The meeting is not a modal window but a manager in executive::doDialog's loop: the window manager gets every
  message but mouse moves, then swapManager::main; it ends with the executive's return command.

## Findings (ported as the original has them)
- The town screen (asm against homm3-decomp's source): townManager::main drops the outline (g_outlinedTownObjectId
  -1) on every click before its switch, and the fort's arm clears g_castleOpen after the fort's doModal; neither is
  in homm3-decomp's townmgr.cpp. The status line (m_statusText) is 80 bytes: a longer line would overwrite the
  manager's hover fields (refused). setCommandAndText's DIVIDE arm without a selection copies TCommand line 3, a
  format, unformatted. The build cheat's eligibility test shifts an int (1 << building, mod 32) and sign-extends it
  to the 64-bit mask. The town locators' quick view uses the CURRENT player's town list, the clicks the local one's.
- A hero placed on the map by the town (swapHeroes, moveHeroFromGarrison) gets a type_point built on the stack:
  the bits outside x, y, z (0x3c0f03ff) are old stack bytes (Diff_TownScreen takes them from the image and counts).
- The thieves' guild sets each column's flag picture with SET_IMAGE (homm3-decomp writes SET_ICON_NAME) and builds
  the best creature's portrait with sequence 2 of twcrport.def. g_blacksmithArtifacts is a CRT initializer's table:
  stands must write it (zero records show the spellbook's description).
- The hero screen with the castle open (g_castleOpen) leaves the hero locators alone: one past the local player's
  heroes still takes clicks and selects hero -1 (the record before the hero array). Not reproduced (refused).
- getBiography returns the hero's NAME as the biography when the hero was renamed (the name differs from the default)
  and has no custom biography.
- doTavern reuses one message record: with the first tavern slot empty the second portrait gets the last command; for
  a current player other than the local human that is SET_PLAYER_PALETTE_COLORS with the portrait name's address as
  the player: setPlayerPaletteColors reads far outside the palettes and faults. Refused (the test avoids it).
- doTavern sets the price text only through the rumour's SET_TEXT: for a current player other than the local human
  the price message is a SET_PLAYER_PALETTE_COLORS to the text widget (no price shown).
- TTavernWindow's constructor leaves its hover latch (+0x64, +0x68) uninitialized; the port starts it at -1 (the test
  fills doTavern's allocations with 0xff). The
  hire button's rollover for a current player other than the local human shows whatever g_text held (refused).
- The tavern summary's singular fix rewrites the last two characters of the formatted line in place.
- The English exe's DrawBoundedString reads a line's first character margin with a signed index: with the installed
  Russian texts (every spellbook entry's third line starts with a Cyrillic letter) it reads before the font object
  and draws garbage or faults. The UI base now counts such stopped drawings (`Ui::textNotReproduced`); the screens'
  tests run both sides with the unsigned index (the image patched as HD.SoD's #67/#68 do).

- The meeting's skill rollover past a hero's skills leaves the status line with whatever g_text held (often the last
  count update() printed).
- TSwapWindow's chat line (CGameChatEdit) takes every key while drawn: Escape does not close the meeting (only the OK
  button's Enter does); the line activates on the key whose character equals KEYCODE_TAB's value.
- The meeting's middle primary-skill icons (115..118) show the RIGHT hero's stat boxes.
- The hall's rollover for a slot of building 20, 26..29 shows g_text unchanged; townAlreadyBuiltOn indexes the towns
  by the town's id byte (signed).
- A town without an owner in the hall reads playerData[-1] through hasCapitol (the test keeps owners).

- The recruit dialog (recruitUnit on executive::doDialog): every recruitUnit constructor sets g_timers[0] (the
  creatures' animation) to now + 100; m_updateNeeded is never set, so close()'s town-screen refresh (resetStrips,
  the town's resource bar) is dead code. Its creature view is TViewArmyWindow(type, 0x77, 0x20, buttons) with
  doModal, or quickView, which the linker folded into TQuickTownWindow::quickWindowWait 0x530d30.
- The market's five windows leave their last hovered widget uninitialized (heap bytes; the port starts at -1).
  doMarket keeps g_giveQuantity, g_ratioInverted and g_maxTradeUnits from the last market. The sell-artifact
  arrows recompute the rate even without a selection (slot -1 reads the hero's bytes before the worn artifacts,
  resource -1 divides by the zero market value); nothing reads the result before the next selection rewrites it.
  A creature without a gold cost (rate infinite, rounded to 0) and an artifact whose price rounds to 0 units are
  divisions by zero (refused; the test avoids them). The buy window's title for other sources keeps g_text.
- The fort (TCastleWindow): the constructor reads townManager's dwelling rows (+0x1cc) before setupWell sets them
  (the sprites show the previous rows); setupWell sets g_castleOpen. The rows' left and right clicks both recruit.

## Tests (`tests/difftest/screen_stand.*`, `diff_town_screens.cpp`, `diff_hero_screen.cpp`)
The screen stand runs the image's earlySetup chain for each test (texts and traits; purged after), loads ours once,
keeps a game object made by the image's constructor with the fields the windows read written from ours, a fake
townManager, normalDialog and the other parts' windows recorded on both sides, the input fed through
process1WindowsMessage on both sides (the dialog loops flush the queue at start), mouseManager::mouseCoords trapped
(GetCursorPos), hero::getSpecialTerrain answered by the test.
- `Diff_TownMageGuild`: random towns (types, legal levels, known spells, library, Conflux Grail), the small resource
  bar; hovers and clicks.
- `Diff_HeroScreen`: random heroes of the local player (map kinds, castle open, current player), status line, boxes,
  formations, backpack scrolling and dragging, combinations, army select/merge/swap/split, locators, dismissal, the
  spellbook; the heroes and the screen's globals after the run and after the destructors.
- `Diff_HeroSpellbook`: random spell sets, school skills, contexts, enemy armies, magic ground; pages, tabs, keys,
  casting, right clicks; the remembered state between books.
- `Diff_TownTavern`: doTavern with random offers, gold, hero counts, visitors, the map's tavern, rumours.
- `Diff_HeroMeeting`: advManager::heroSwap's doDialog on both sides (the image's executive::doDialog with a scratch
  executive and adventure manager; its button calls, reseed and kbChangeMenu trapped): armies, artifacts, backpacks,
  boxes, the split mode carried between meetings.
- `Diff_TownHall`: setupCastle and the hall's handler over random towns, owners and resources; the purchase window
  (townManager::buyBuild) recorded.
- `Diff_TownRecruitWindow`: recruitUnit(town, dwelling, 1) on executive::doDialog: stocks, garrisons, garrison
  heroes, owners (view only); the slider, quantity line, maximum, accepting.
- `Diff_TownMarketWindows`: doMarket for every source and window, tabs, deals, backpack arrows, right clicks; the
  market's globals, resources, merchant and black market after.
- `Diff_TownCastle`: the fort with setupWell, the recruit dialogs from its rows and the Dungeon's portal, the
  animation on the game's rand.
- `Diff_TownBlacksmith`, `Diff_TownShipyard`: doBlacksmith / doShipyard of the image and ours: every machine, gold
  around the price, the hero with or without the machine, buying or leaving (`tests/difftest/diff_town_screen.cpp`).
- `Diff_TownThievesGuild`: the guild over random games of eight players (dead players, ties, best heroes and
  creatures, every guild count); hovers and right clicks. The stand's fake guild constructor is undone for it.
- `Diff_TownScreen`: townManager on executive::doDialog on both sides (g_executive holds the mouse and window
  managers as in the game: a nested doDialog restores only the links of its own list), with the nested windows
  (hall, mage guild, fort, recruit dialogs, tavern, blacksmith) run for real; the mouse thread, the music, the
  samples and quickViewRecruit recorded; the build cheat's latch for buildObj. Left out of the towns: the markets,
  the shipyard, the university, the town gate, the transformer and the visitors' special buildings (other blocks).
  `H3_FROM=<case>` skips the cases before (debugging), `H3_MINE_ONLY=1` runs only our side.
- Since the market, every blit carries a checksum of the screen it shows (`Stand::SumBlits`): the final screens miss
  windows that closed. `H3_BLIT_SHOTS=1` keeps the screens to report where a checksum differs.
  `Screens::FillNewFrom` fills the allocations of a given image function with 0xff (uninitialized window fields).
