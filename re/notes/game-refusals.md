# h3_game: refusals a normal game can reach (2026-11-30)

Started from a user report: a won battle in `h3_original.exe` (the freeze; ENG HD exe tables, a random map, a hot
seat with two humans, day 3, a Conflux hero with Pixies and Advanced Tactics) ended in the message "The
reimplementation does not reproduce this yet: doCombat: the combat screen", with no results window. Diff tests
compare state and RNG, not what the h3_game shell does, so this survey lists what the shell itself can refuse.

## How a refusal reaches the player

- `Game::ReportFailure` (`src/app/adventure.cpp`, ~350) writes `not reproduced: <what>` to `h3_game.log` and shows
  `game.notReproduced`. Callers: the local human's commands (`Report()` and a few direct calls), `input.refused`
  (out-of-range indexes: hacked maps or saves), the start events, and the turn loop (`tt.failed`, which also **ends
  the game**).
- A computer's turn never shows it: a failed `AiTurn::Run()` is only logged (`a computer's turn not reproduced`)
  and the turn stops early.
- `App::Stub` only logs.

## The bug that was reported (fixed)

`doCombat: the combat screen` = `VisitWorld::humanCombat` returned nothing (`src/h3/adv/object_visit_combat.cpp`).
The host's `RunHumanBattle` (`src/app/combat.cpp`) returns nothing when the exe tables, the site, `setupCombat` or
`combatManager::open` fail, or when the combat manager `Fail`s before the battle is over (`the battle did not end`).
The log: `combat refused: combatManager::main` (no deeper reason: a refusal of the screen's drawing, which
`CombatView` turns into a refused logic step) and `winner 3` (the battle not decided yet).

Cause: `ui::FlyFrames` (army::fly GOG 0x4b4a40's flap loop, `src/h3/ui/combat/combat_sequences.cpp`) refused when the
loop count is 0. CRANIM.TXT gives every flier a flight distance of 1.00, i.e. 115 pixels, and the loop count is
`(distance + 57) / 115`: **any flight to a neighbouring hex (44 or 47 pixels) has 0 loops.** The original then divides
by zero in floats (x87 exceptions masked: infinities nobody reads), runs no loop and lands the stack. Ours refused,
so every visible battle in which a flier moved one hex stopped there. Pixies are fliers.

Why the tests did not see it: `Diff_CombatSequence_Move` counted refused moves and went on (a refusal on the random
data is usually the original's own fault); the E2E battles (Knee Deep in the Dead) have no fliers.

Fix: no refusal; with 0 loops nothing is drawn (with flap frames 0 only the frame index is reset, as the original's
inner `for` does). Tests: `Diff_CombatSequence_Move` sends every third flight to the next hex and fails on any refusal
of those; `Diff_E2EMenu` cases 30-32 play battles to their end through the real host (`Case::battleKind`: a one-hex flight of Pixies, a necromancer, the placement phase).

The same commit applies to `original-freeze` (the function is identical there).

What the refusal left in the reported game (the monster stayed on the map): `doCombat` stopped before
`combatFinished`, and `RunHumanBattle` writes the armies back only when the battle is over. So the game is as if the
battle had not been fought - the monster stands, the hero keeps his army as it was before the battle, no experience -
except what the battle changed directly: the hero's movement for the walk, the RNG, and spell points spent on casts in
that battle (the battle works on the hero's own record). The state is consistent, so no reload is needed: with the
fixed build the same monster can be attacked again. With the old build any one-hex move of a flier (by hand or by
auto combat) stops the battle again.

After a won battle the E2E cases 30-32 require, besides the whole-game comparison every step does: the monster's cell
emptied, the hero's experience grown, and the whole game (object layer, heroes, armies, experience, positions) equal to
the image's after the battle's last message. All three pass (experience 4500 -> 4920 on both sides).

## Other refusals in the combat and visit path

- Every `VisitWorld` callback the visits need is set by h3_game (`th.humanCombat`, `levelUp`, `extendedDialog`,
  `answer`, `waitForPlayer`, `netBattle` in network games; the rest in `play/ai_turn.cpp`). The "callback unset"
  refusals (`... a dialog without an answer`, `doCombat: a battle with a human side`, `waitForPlayer: the message`,
  `checkLevel` without a level-up window, the tavern / university / hill fort windows, `seer hut: getValue`,
  `aiEquipArtifacts`, `checkAdjacentMon: doEventWanderingMonster`) cannot fire in h3_game.
- `doCombat: the combat screen` remains reachable through the combat manager's own `Fail` sites
  (`src/h3/ui/combat/combat_manager.cpp`, ~45: getControl, viewSpells, the spell target checks and hints, the hero and
  creature panels, combatManager::main, `checkWin: doVictory`, a target dialog ended without a target) and the
  screen's `Refuse` sites (`combat_screen.cpp`, `combat_sequences.cpp`, `combat_missiles.cpp`, `combat_bolts.cpp`:
  a missing sprite frame, an obstacle or wall past the tables, a creature row outside the table). These are the
  original's null reads or reads past tables on hacked data, except where a port is wrong as FlyFrames was. Not
  audited one by one here; the screen's refusals should now be named in the log (see "Follow-ups").
- Who sees it: a battle a human hero started shows the message; a computer's attack on a human only logs it and the
  computer's turn stops.

## Elsewhere in the shell (not fixed here; how common)

| What | Where | How common |
|---|---|---|
| A visit window's own refusal (`ScreenWorld::Refuse(__LINE__)`) becomes `<object>: the window` / `heroSwap: the window`. Sites: market 30, hero meeting 19, sacrifice 16, thieves' guild 8, university 7, recruit 6, hill fort 6, garrison 5, tavern 3, puzzle 2. Example: in the hero meeting, hovering an empty secondary-skill slot when `world.gTextKnown` was cleared by `Other()`/`Unknown()` (hero_meeting.cpp ~886) | `src/h3/ui/screens/*`, shown through MoveHero's `Report` | occasional (the hero meeting is used a lot) |
| Hero meeting: a key typed into the chat line refuses (hero_meeting.cpp ~60) | | occasional in hot seat / network |
| Thieves' Guild from the town's tavern: `App::ThievesGuild` is a stub, the window does not open (log only) | `src/app/app.cpp` ~721, `town/tavern.cpp` ~129 | common (any town tavern) |
| Conflux Magic University from the town screen: `App::University` is a stub (log only) | `src/app/app.cpp` ~739 | occasional |
| No autosave: `TurnHooks::autosave` is never set (silent) | `play/next_player.cpp` | every game |
| `AiTurnHooks::checkEndGame` unset: a no-op during computer turns (the town hall swaps in a real check) | `play/ai_turn.cpp` ~164, `adventure.cpp` ~630 | every game; needs a check against the original's end-of-game timing |
| A visit type `DispatchEventPorted` rejects: the computer's visit is skipped (`a visit not ported`, log), a human's is refused (`a human visit not ported`) | `adv/object_visit.cpp` ~1030 | rare |
| The hero screen: `HeroScreenOpen` returning nothing is reported | `adventure.cpp` ~1570 | rare |
| The town screen, kingdom overview, quest log, scenario info, viewArmy: refusals only logged | `adventure.cpp`, `app.cpp` | rare, invisible |
| `HumanTurn::Refuse` sites (spells, Dimension Door, Town Portal, market buttons, castle gate, puzzle, equip/backpack, moveHero, buildPath) | `play/human_turn.cpp` | mostly guards on bad indexes; not traced |
| The turn loop's `tt.failed` (overlaid players, unknown memory, perDay, getMobility, nextHero, ...) ends the game | `play/next_player.cpp` | hacked maps only, apart from plain port failures |
| Cheats and debug menu items | `adv_cheat.cpp`, `menu_cheat.cpp` | only with cheats |

## Follow-ups

- Name the reason in the log when the combat screen refuses: `CombatScreen::refusedAt` holds the first line, but
  `RunHumanBattle` logs only `combatManager::main`. A line `combat: the screen refused at <file>:<line>` would have
  pointed straight at FlyFrames.
- Audit the screen's other refusals against the original as FlyFrames was (each is "the original reads past a table";
  check that the table really ends there for the real data, not only for random test data).
- `Diff_CombatSequence_*` count refused cases without failing; a refusal on real data (the stand's real creatures and
  DEFs) should fail the test unless the image faults in the same case.
- The E2E stand has no hero battle, siege or retreat played to the end (the computer hero's auto combat diverges:
  `re/notes/cov24-logic.md`, "Open").
