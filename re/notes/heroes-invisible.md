# Other players' heroes invisible (2026-11-30)

A bug from a hand playtest of release-1 (h3_original, a random map, two humans in a hot seat and five computers):
the other players' heroes were not seen on the adventure map.

## Cause

The ported adventure context (`h3::adv::AdvContext`, `src/h3/adv/hero_context.h`) keeps its own copy of
`g_config.m_blackoutComputer`, `blackoutComputer`, with a default of **1**. The original reads the global itself
in four places:
- getMoveShowIt (`adv_step.cpp`);
- setHeroContext (`hero_context.cpp`);
- the AI's move loop (`ai_move.cpp`);
- the AI's spell casts (`adv_spells.cpp`).

The diff stands set the field from the image's g_config. h3_game never set it, so every computer move was taken as
blacked out (the preference's default is 0). Then:
- g_completeDrawEnabled stayed 0 for a computer's step;
- moveHero's `mobilizeCurrHero` still lifted the walking hero off its cell;
- `m_drawCursor` was never set, so the walking hero was not drawn at all.

h3_game's own approximation of the computers' moves (`Game::ComputerStep`: the view centred on the hero, a redraw,
the origin put back) showed the map around the hero, but with the hero missing.

The game logic diverged too. The end-to-end case below, without the fix, has the image's and ours' rand and the
fourth player's heroes and resources different after the first computer turn. The blackout changes what the
computers do where the human sees them (setHeroContext's origin, the spells' arms).

## Fix (h3_game, both lines)

- `Game::SyncBlackout` copies g_config's value into the context:
  - at the game's setup;
  - at the start of every player's turn;
  - after the system options window.
- The computers' shown steps are drawn as the original draws them inside moveHero, replacing ComputerStep:
  - `AiTurnHooks::animateMove` gives `AdvStepWorld::animateMove`: h3_game's `Game::AnimateMove`, now at
    `g_config.m_walkSpeed[isLocalHuman]`;
  - `AiTurnHooks::completeDraw` gives the computer context's `HeroContextWorld::completeDraw`;
  - `AdvMoveHero` gains moveHero's `computerMove && standEnd && g_completeDrawEnabled` completeDraw.

  The view now follows a computer's hero and stays where its last shown step left it, as in the original. This was
  the hot-seat case's open item: the next day's handover showed another part of the map.

## Test

`Diff_E2EMenu` records every `advManager::animateMove` on both sides:
- the image: a trap at GOG 0x480380, through a trampoline;
- ours: the observer `h3::adv::g_animateMoveObserver`.

Each record is the hero, g_completeDrawEnabled and m_drawCursor at the entry. The sequences are compared at every
step.

Case 33 (30 before combat-result's cases) is A Hard Journey's journey on a map revealed by `nwcwhatisthematrix`,
so the computers walk in sight.
Without the fix its first difference is `image hero 78 shown 1 cursor 1 / ours hero 78 shown 0 cursor 0`.

## The own hero at a random place: the scroll

The playtest also showed their own hero "at some random place", after ending the turn and after minimising and restoring
the window during their own turn.

Cause: `advManager::screenScroll` (GOG 0x4195c0) calls `demobilizeCurrHero(0, 0)` before it moves the origin. The
current hero of a local human is mobile at the turn's start (setInitialMapOrigin's mobilizeCurrHero when the player
has no current town, and after every hero selection): it is lifted off its cell and drawn as the cursor at the view's
centre (view columns 8..10, rows 7..8). demobilizeCurrHero puts it back on its cell and turns the cursor off. h3_game
gave `AdvMapHost::demobilizeCurrHero` an empty function, so after any scroll (the pointer at the screen's edge, or
Ctrl+keypad) the hero stayed mobile and was drawn at the centre of the scrolled view, away from its cell; its cell
stayed without the hero (`isVisible` 0, the cell's object the town under it).

Reproduced in h3_game on a test RMG map (random_map_2, hero 131 at the town's gate): two cells of edge scroll
left the hero at the screen's centre. The pointer at a screen edge is likely what happened around the window's
minimise and restore (the taskbar is at the edge).

Fix: the hook calls `adv::DemobilizeCurrHero(context, false, false)` and syncs the view's cursor fields.

Test: case 0 (and 33) of `Diff_E2EMenu` end with H (the hero mobile again after the hero screen), Ctrl+Right,
Ctrl+Down and a hover. Without the fix: 2371 pixels differ, `heroes[27].isVisible` image 01 ours 00, the hero's
cell's object image 0x22 ours 00.

## Minimise and restore

Posting WM_SIZE (minimised, restored), WM_ACTIVATEAPP and WM_ACTIVATE (off, on) and WM_PAINT to h3_game's hidden
window changes neither the model nor the frame beyond the animation frames: WM_PAINT only presents the kept primary
surface. A real minimise of a shown window (the OS's own messages, the focus and the pointer's position on restore)
was not driven; that belongs to the real-app layer (P3).

## Allies

`getMoveShowIt` (GOG 0x480000) has no team arm: an ally's moves are shown and drawn like an enemy's (the local human,
or blackout off, and the vision). Invisible allies were the same blackoutComputer bug; the view following an ally's
hero is the original's.

- Case 35 (opt-in, `H3_E2E_MENU_ONLY=35`): Ina the mage, the human (player 1) allied with the computer player 2, the map
  revealed, two days. The hero steps and the pixels match. Open: after the computers' turns some underground heroes'
  `destZ` is 1 in the image and 0 in ours. aiMakeMove's `HeroDestination destination` is a `type_point() {}` with only
  x set to -1; when no destination is chosen, its z is the stack's leftover and goes to `m_pathTargetZ` (then x and y
  are reset to -1). Ours starts it at 0x3ff (z 0). Not a drawing matter; it needs the leftover's source (an
  uninitialized-read emulation).
- Case 36: Arrogance Allied as a hot seat (humans 0 and 1, computer allies 5 and 6), two days. It found the elevation
  button: setHeroContext, with the hero seen, calls `setElevationToggleImage(z)` and `redrawAdvScreen(0, 0)` when the
  image changed; setTownContext calls it always. Ours left it to the screen and never did it in a computer's context
  (reached only since the computers' moves are shown). Fix: `HeroContextWorld::elevationImage`, h3_game's
  `Game::ElevationImage`, for the computers' and the human's contexts.
- Case 37 (opt-in, `H3_E2E_MENU_ONLY=37`): the same with nwcwhatisthematrix in the chat.
  `CAdventurMapChatEdit::sendChat` (GOG 0x4022e0)
  runs `checkAdvCheatCode` only when `!g_game->isMultiplayer()` (g_remoteOn or the hot seat). Ours never set the
  window world's `multiplayer`, so the cheats worked in a hot seat; the input host's `IsMultiplayer` was always false
  too (the N and L keys asked to leave a hot seat). Fixed: `Game::Multiplayer()`. Open: after the chat line is sent in
  a hot seat, the computer's screen's sky is at another frame than the image's.

## Other notes

The hot-seat handover (E2E case 11) matches the original after the computers' moves are drawn.
Their log also ends with a battle that was refused (`combatManager::main`, `doCombat: the combat screen`). That is a
separate bug.
