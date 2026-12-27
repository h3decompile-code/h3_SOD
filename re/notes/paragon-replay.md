# Recording a live game and repeating it on the original with its mods

The infrastructure of `docs/paragon-plan.md`. The comparison itself waits until the mods are complete; the differences below are a trial
of the tools, not a verdict on the mods.

## Tools

| What | How |
|---|---|
| The original's folder (a copy: exe, HD Mod, SoD_SP, ExchangeHeroesCastle, MegaPack_Rus) | `python -I tools/scripts/replay_stand.py <hd copy> <game folder> <out>` |
| Turns passed on saves, both sides, compared | `python -I tools/scripts/turn_pass.py <save>... --turns N --seed N --quick 0\|1` |
| A live game recorded | `h3_game --record <folder>` (any game, by hand or by the control API) |
| A recording repeated | `python -I tools/scripts/repeat_game.py repeat <recording> --sides original,original,ours --ms 1,17,1 --stand A,B` |
| A start from a computer's turn of a recording (ours) | `python -I tools/scripts/repeat_game.py jump <recording> --first N --count N` |
| The test of the comparison: one value of ours made wrong at a time | `python -I tools/scripts/repeat_game.py wrong <recording> --segment N --stand A,B` |
| The test of the traces' comparison: every value of a recorded trace changed | `h3_turnpass tracetest <a side's folder>` |
| The test of a file with several ways | `python -I tools/scripts/repeat_game.py tree --settings <h3_mod.ini> --stand A,B` |
| The test of the whole chain | `python -I tools/scripts/repeat_game.py chain --settings <h3_mod.ini> --stand A,B` |

- `--settings`: an `h3_mod.ini` with both mods' shipped options; `turn_pass.py` leaves one in `<out>/<save>/ours/user/H3SOD_Data`.
- `--stand A,B`: two folders let two originals run at once (one folder is one game's). Each run starts from the folder's `sod.ini.start`:
  HD saves what a run changed (quick combat), and without this every second repeat started otherwise.
- **SoD_SP's options**: the stand's copy came from an installation whose owner had changed seven of them (CloneBug, BerserkAI, EnchantersFix,
  AdmiralBugFix, FixPrimaryOverflow, HeroFusion, BattleQueueText). `repeat` writes the recording's into the stand's `SoD_SP.ini`, `turn_pass.py` and
  `jump` the shipped ones (from the untouched pack beside it). HD's own quick combat option (`hd.quickCombat`) goes to both sides too.
- **SoD_SP's own writes into the exe** (`re/patchmap/sodsp_direct_writes.csv`) need PAGE_EXECUTE_WRITECOPY, refused in the stand's private memory, and run
  while the DLL is loaded. The host leads kernel32's VirtualProtect to its own; until 2026-12-26 they were all missing. It says so when they are.
- `h3_turnpass save <saved game> <checkpoint>` compares a save with a run's state.
- `--join` plays through the saves inside a recording instead of loading them (see "Limits").
- Environment: `H3_ORIGINAL_DIR`, `H3_GOG_EXE`; `H3_REPLAY_MINUTES` ends a stuck original; `H3_RECORD_STATES=1` keeps the bytes of every
  recorded state; `H3_REPLAY_NO_SPLIT=1` is the counter-test of the second generator.
- `turn_pass.py --quick 1` (default) fights quick; `--quick 0` shows the battles that have a human side, fights them by auto combat and compares
  at every round. Results are in `compare.txt`, the bytes of every checkpoint in `NNNN.bin`, pictures with `--shots`.

### The night beside the player's own next save

`turn_pass.py` also sets the first night beside the first save of the player's next day (`--next auto`: by the names `<month><week><day>.GM1`), a computer
after another: resources, heroes (place, army, growth), towns (garrison, buildings, recruits). It is information and never a failure. `--seeds 1,2,777`
passes the turn from each seed and counts what differs between them in the original. The whole list is in `next_save.txt`.

Result for nine evenings, three seeds each (`113_7`, `117_2`, `147_4`, `224_5`, `327_5`, `443_5`, `515_10`, `634_4`, `725_4`):

- **The seed changed nothing** in any of them, on the original. The reason, read in the draws of `515_10`: the seed reaches only the first draw of the night; the first computer then
  seeds the generator itself (`sRand` at ENG 0x4bad32) with a number that is the same whatever the seed was, and all that follows comes from it.
- Six evenings give the recorded game's next save in everything compared, on both sides, or miss it by one thing.
- `224_5` (player 4, 6 things) and `327_5` (player 6, 11 things: a hero and a town) differ from the save, both sides in the same way. What
  the player still did after the last save is not in it and may be the reason; not looked into.
- **The heroes' aggressiveness does change a night** (hero +0x47a; found by the replay viewer). No save holds it: every load draws it anew from
  the generator the program started with, before the seed is set, so the seeds above did not cover it, and the two sides had different values.
  Now `--tempers N` (default: the seed) draws one set for both sides (`tempers.txt`: each side's own values and those set). Three sets on
  the nine evenings: only `224_5` changes. 21 sets there: 17 give 6 things unlike the save, 4 give 9, **and in all 21 both sides play the same**.
  `327_5` stays at 11 in all 21 sets. No set gave the recorded night, so the aggressiveness is not shown to be the reason in either.
- `515_10`: **ours has the recorded number and the original on the stand has not** (hero 155, slot 2: 1197 in the save and in ours, 1196 on the stand).
  The same with one set of the aggressiveness on both sides (three sets), so that is not the reason.
  So the stand's original differs from the recorded game somewhere; to be looked at before it is taken for a defect of ours.
- A computer's state outside the save (`re/notes/ai-20.md` on master) is no matter between the two sides: both start from a fresh load.

## The recording

Format 2, in ASCII lines but for the names and remarks (cp1251). A reader skips what it does not know.

A folder per line of play: `line.txt` (the segments that stand), `seg_NNNN.txt`, the saves `NNNN_<name>`, `attempts.txt` (what a load
dropped). A segment goes from a save to the next save by the save window. An autosave inside the end of a turn does not cut: it is noted
as `saved ...`. Two lines a step:

    at M1 1 0 rng 6b20efa9 state 1e18b1e8daea475e
    in click 456 275

- The head of a segment: `save FILE`; `loaded` when the player loaded it (without it the segment goes straight on from the one before, and a player of
  recordings may go on without a load); `size`; `config` (configStruct's words); `options FILE` (every option of every mod, `mod.key=value`, and
  `mod=on|off`; segments with the same options share the file).
- `heroes X X ...`: the aggressiveness of every hero in order, the floats' bits; `set hero N=X` when one changes. The repeat sets the head's values on both
  sides before the first step (not the later `set hero` lines); `jump` sets those of the turn it starts from. A recording without them leaves each side its own.
- `turn DAY PLAYER human|computer rng X state H [file turn_DDDD_P.GM1]`: a player's turn begins. For a computer the file is the state there.
- `battle quick|shown rng X HERO HERO` (-1: none) and `battle_end WINNER rng X`: a battle's first round is about to run; it is over.
- `set config N=V`, `set option KEY=VALUE`: a setting changed; told before the next input or turn.
- `# do ...`, `# why ...`, `# plan ...` (`Recorder::Note`): what the next inputs are for, and the reason, in the player's words.
- `state` is the check sum of the state without the noise that SoD_SP writes into its own event at every load (`StripSodSpNoise`).
- The place the game waits at: `M` map (day, player), `T` town, `B` a player's move in a battle (round, side, stack), `S` the target of its
  spell (the same numbers; the original: `m_nextAction` is a cast and `g_inDialog` ENG 0x698a1c is set with no window over the battle), `A` an auto combat
  that runs, `W` a window; the number after the letter counts the open windows.
- `rng`: the generator; `skip N` (battle moves): so many numbers are skipped there on both sides, the recorded stand-in for what the
  animations draw in a normal game; `state`: FNV-1a of the saved-game bytes.
- `in click|rclick x y [held]`, `in drag x1 y1 x2 y2 [held]`, `in key scan [held]`: `held` is the sum of the keys held down, Shift 1, Ctrl 4, Alt 32, the letter
  A 256 (SoD_SP's upgrade by a click in a town); left out when it is 0, as in every recording before 2026-12-26 (their clicks had none even when a key was held).
  - The keys are down from the input until the game waits again with nothing left to take, live and in the repeat alike, for both ways the game reads them (the message's
    qualifier and the keyboard's state): `Platform::recordedKeys`, `Engine::ReleaseKeys`. So it is no matter when the player lets the key go.
  - The press of Shift, Ctrl or Alt itself is an `in key` line (it can end an auto combat); what the held key repeats is dropped and does not reach the game either.
- The repeat sets the `config` words and the generator once, at the first step of a segment, and only checks them later. Nothing else of the
  rules is written to the original.

### For the viewer

- **A step's name** is its segment's file and the number of the `in` line in it, from 1. A dropped segment's number is never given again and a cut segment never grows,
  so a comment keyed by it can not slip to another step. The viewer's comments belong in a file of the viewer's own beside the recording
  (proposed: `comments.txt`, `seg_0003 17 text`); the recorder does not touch it.
- **Jumps**: to a human's turn or an action, from the segment's save and its steps; to a computer's turn, from its `file`: set `App::startTurnOf` to the player of
  the line, load the file, set the generator to `rng` as the turn begins. The file names the human as the current player, because a load
  makes the saved current player the human. To a battle: from the turn before it.
- `jump` tested this for all five computers of a day: each start gives the same states as the recording for itself and every computer after it. Not tested on a big map.
- A turn's file is as big as a save (Paragon: about 1.1 MB, up to seven a day at the start).
- **Only the final line**: a load of a save on the line cuts it, in the same run or in a new one (the recorder finds the line that
  holds the save by its content, in the folder given to `--record`). What was cut is in `attempts.txt`; its turn files are deleted.
- Recording begins at the first save by the window or by SoD_SP's quick save, or at a load. Switched by `--record` or by "Record the game" in the Mods
  window (`replay-viewer.md`).

## Draws made only for show or sound

They come from a second generator while recording and repeating, on both sides (`Random::shown`; `kShownSites` in
`tests/replay/original_host.cpp`). A normal game has none: `Random::shown` is null there. A site that is not listed counts as a rule.

| ENG call | Where | What the number sets | Met in the runs |
|---|---|---|---|
| 0x50b3df | `safeRandom`, called by `cycleCombatScreen` | which idle animation a stack shows | yes |
| 0x4798ac | `resetCycleTimers` | when a stack fidgets next | yes |
| 0x47847d, 0x478b4f | its copies in the move loops | same | yes |
| 0x4789db, 0x478c59, 0x478d2b, 0x478e77, 0x478feb, 0x4794a6 | more copies | same | no |
| 0x462c3a | `combatManager::open` | the battle's music | yes |
| 0x5998f8 | `setMusicVolume` | the music track | no |
| 0x4eb256, 0x4eb3cc | `iconWidget::nextRandomFrame`, `nextRandomSiegeEngineFrame` | the creature's animation in a window | no |
| 0x5a570c, 0x5a5788, 0x5a61f2, 0x5a6262, 0x5a6283, 0x5a62aa | the bolts | the lightning's shape | no |

The proof is by reading: the number ends in a frame, a time, a track or a line's shape. For the rows marked "yes" the runs support it too: the
original agrees with itself at 1 and at 17 ms a frame, and with `H3_REPLAY_NO_SPLIT=1` it does not (from the first battle move on). For the
rows marked "no" there is only the reading. `HD+` separates most of these sites itself; two copies (0x478e77, 0x478feb) it leaves.

Show draws made exactly once per event (pickup sounds, the battle's opening sound, `fizzleCenter`, the puzzle) stay in the game's generator:
their number does not depend on the frame rate.

## Checked (2026-12-25)

- **The chain** on `Elbow Room` (`tests/replay/elbow_room_day.txt`; its `until` steps wait for the game, not the clock): options, town, recruiting, stacks moved between town and hero, tavern, a walk, HD's
  exchange window, a stack split with Shift in the town, on the hero's screen and in the exchange window, a visible battle by hand (an aimed spell, the magic arrow; a round with SoD_SP's Ctrl + Z)
  and by auto combat, the turn's end. (Until 2026-12-26 the script missed the tavern in this town, and no heroes met.) 73 checkpoints: ours repeats the live game's hashes, the
  original agrees with itself at 1 and 17 ms. The town's hall and building were played by hand but are not in the script.
- A load that drops a branch, a save by the window, two segments repeated one by one and joined.
- Two recordings on Paragon saves (`717`, `111`): the end of the turn, both frame rates.
- Counter-test for a silent pass: the chain fails when the recording has no battle move, no town or no second day.

| Run | Time |
|---|---|
| turn passing, 1-7 turns, both sides at once | 6-116 s a save |
| a repeat of the small map's day | 8-16 s the original, 2-5 s ours |
| the chain | about 2 min (playing is in real time) |

- **The AI player's commands**: select, go, key, end_turn, answer and the quick save were recorded with their
  reasons and repeated on both sides. Its driver plays without MegaPack_Rus, which the stand has on, so the computers' turns
  went apart. `repeat` now prints a NOTE with the options that are not the stand's: **play with the stand's options**, or give the stand the recording's.
- A recording that goes on after the game was closed and started again: cut at the loaded save, went on in the same folder, repeated.

## Day 1 and the first night of the AI player's game (2026-12-26)

Recording `20261225_203717`, 11 segments, 1910 steps, repeated on the original with the mods and on ours, compared at every step:
the original plays all of it to the end. The siege of the first night (232 rounds, 1500 steps): every stack's record the same after every action.
- Found and repaired: HD's repair of the map (HD.Af) ran in ours only once the player could act; in HD with the first drawing of the map in the
  player's turn, before the morning's boxes (`Game::BindScreen`, `play::HdRepairMapBetweenTurns`). Seen on hero 90: a count without a type and a skill
  without its place stayed for five boxes. The old difference 4 below was this.
- Not real: tower shots and a clone's place, which came from the stand (its options and SoD_SP's missing writes, above); so did the old differences 5 and 6 and a part of 7.
- Left, without effect on what follows: the seed of a battle set twice (2), the replay's records (3), and a moment's difference: the
  countdown to the defeat without a town goes back to -1 at the end of the command in ours and at once in the original (visible while the
  town's window is open).
- Repaired after it: the selection after a town (1), and the guards of an object fought by the human. The original's battle holds the
  object's own army (`combatManager::m_armyGroups[1]`), so `updateArmyGroup` changes it before the results window; ours changed a copy and
  wrote it back after the window. In the recording: `Treasure::guards.types` of the First Aid Tent at (118, 72, 0), six Dendroid Guards.
  Now `VisitWorld::HumanBattle::rightPlace` names the army on the map (artifacts, resources, boxes, mines, garrisons, banks, towns).
- `turn_0001_6.GM1` equals the recorded state field by field, like the other seven. A load alone changes one byte (what a hero that stands off its
  cell stood on, hero +0x07), so the state's hash after the load differs; nothing reads it there.
- A checkpoint at a battle's start can fall two draws or one window later on one side: the comparison tells it ("in another order").

## The recording's file on the original (2026-12-26)

The one file for each game (`replay-format.md`) is read through `h3_replay_file unpack`: `repeat_game.py repeat FILE.h3r --save-of SAVE`
repeats the way to that save (its number, name or hash in `h3_replay_file list`; `tip`: what was played last), each piece between two saves from its save.
- **By kind**: `ReadSegment` (tests/replay/turnpass_main.cpp) names every kind of line, word of an `at` line and input it knows. Any other ends the
  repeat with the segment, the line and the kind, as do `set option` (but `hd.quickCombat`, which the game's own option changes) and `set hero` on
  the way, and a window that is not the stand's 800x600: the original has no window of ours to change them in. So a cheat is refused, not lost.
- **Day 1 from the file**: packed from the old folder (47 MB, now 1.3 MB) and repeated: the same result in every segment as from the folder. New: each of the
  10 saves the player's game made was compared with the original's state at that place, field by field: the same, but for the number of the
  replay's records after the night (3).
- **Several ways**: `repeat_game.py tree --settings <h3_mod.ini> --stand A,B` makes one file with the game (a new game saved, a walk, saved; the first save
  loaded in the same run, the town, saved, the end of the day, saved; the game started again, the second save loaded, the town, saved) and repeats all
  four ways: the original and ours the same at every step, the game's saves the same as the original's state.
- **A recorded sum that is another one** before the first load of a new game: SoD_SP's own entry in the map's events is missing there and counted in the sum.
  `tree` says it in a NOTE when every field of the save agrees. To be repaired in the recorder.

## Inside a battle (2026-12-26)

Both sides tell the same events (`tests/oracle/trace.h`), written to `trace.bin` in each side's folder. `h3_turnpass compare`
(called by `repeat`) goes through them one by one and names the first difference: battle, round, stack, value in both.

| Event | What is compared |
|---|---|
| before and after every action of a battle, by the player, the computer or auto combat | who acts, the action, its target cell and spell; the generator's state and the count of its draws; round, winner; walls, towers, drawbridge, gate; obstacles; the grid; both heroes (spell points, experience, level, primary skills, artifacts, backpack, known spells); both armies; the record of every stack, war machines too |
| every blow (`army::damage`) | the target, the damage, the count and the lost |
| the end of a battle (`doVictory`) | the same as after an action |
| a hero's step, an object's visit | the hero's movement and the generator; at a visit all players, heroes, towns and the map |
| a level | primary skill, the two skills offered, window or computer's choice |

- A stack's record holds count, lost health, cell, shots, retaliations, morale, luck, every spell with its rounds, the magic mirror, clones and binds
  (`kFields`, tests/replay/trace_file.cpp). Left out: padding, resource pointers, the animation's state, the cell it walks to.
- **Draws**: every one of the game's generator in one row: value, state and bounds. The bounds and the original's calling address tell what a roll
  is for (morale 1..24, bad morale 1..12, luck in `doAttack`, resistance in `spellCastWorks`, `checkSpecialAttack`, damage).
- **Verdict** of each segment: `AGREES`, with the number of explained differences, or `DIFFERS` with the first unexplained one. Explained are only: the
  countdown without a town until the command's end, and SoD_SP's seed set twice (2).
- **Fields left by the battle before**: the original never clears its `combatManager`, ours starts each battle with a new `Battle`. A field the original
  does not set for a new stack (`MayBeLeft`: how strong a spell's effect is, the computer's scratch values, the walls), that holds the earlier battle's
  value at the stack's first sight, is listed on a line of its own ("left in the original") and not counted until either side's value changes.
  Morale, luck, counts, health, shots and the spells' rounds are never excused.
- **Not comparable from the inside**: a battle of two computers goes by `aiQuickCombat`, one formula without actions; its draws and its result are compared.
  Not read: the combat log's texts. Eagle Eye's learned spells are only seen in the hero's spells at the end.

Day 1 and the first night: 8 battles, 2613 actions in them, 1152 blows, 12940 draws in battles, 13603 in all; 151 steps of heroes, 79 visits,
33 levels. All 11 segments agree. `wrong` on segment 5: 19 kinds of value, each named; a wrong morale in the third battle of the night too. `tracetest` on segment 10: 1475 values, each named.

## Days 1 to 7 of the AI player's game (2026-12-26)

Every day up to the morning of day 8 agrees with the original with the mods (`day7.h3r`, the way to save 971, 52 segments; the 51 saves on the way are the
same on both sides field by field; the states before all 49 computers' turns are the recorded ones).

| Day | Battles | Actions | Blows | Draws in battles | Draws in all | Steps | Visits | Levels |
|---|---|---|---|---|---|---|---|---|
| 1 and 2 | 9 | 2741 | 1171 | 13397 | 14351 | 267 | 119 | 35 |
| 3 | 7 | 539 | 245 | 2250 | 2809 | 124 | 46 | 2 |
| 4 | 1 | 1 | 0 | 0 | 211 | 89 | 37 | 0 |
| 5 | 0 | 0 | 0 | 0 | 259 | 111 | 37 | 0 |
| 6 | 2 | 91 | 50 | 426 | 711 | 105 | 15 | 1 |
| 7 | 1 | 20 | 12 | 101 | 355 | 60 | 10 | 0 |

Repeated once more (days 2 to 5) after the replay's records were repaired: original and ours have the same records too; only the saves recorded by the builds
before that repair (after segments 14 and 28) hold more of them than both sides.

New in days 3 to 5: a hero hired in a tavern, a battle surrendered in the tactics phase, a town's recruit window, the shipyard, ships boarded, the split
window with a typed number, the lighthouse. One of day 3's battles is a computer's.

## The change of the week and the taverns (2026-12-26)

`turn_pass.py` with no moves of the player. No saved game holds the kinds of the week and the month (g_weekType, g_monthType and their
creatures), so the trace tells them at every turn's start and every visit (part `calendar`); `wrong` has `tavern`, `week` and `month` too.

- **Paragon from the end of day 1, seven days**: 50 checkpoints, 1065 draws, 358 steps, 113 visits, nothing differs but the replay's records (3). Week 2's new
  heroes in the taverns, growth, neutral towns' troops, summoning portals and rumour are drawn alike.
- **28 more changes of week and month** on the player's own Paragon saves, months 1 to 9: all agree.
- **Paragon has no special weeks**: the map's author locked SoD_SP's `disablePlague`, `disableDoubleGrowth` and `disableWeeklyGrowth` on; the
  saved game carries the locks and they beat the settings of both sides.
- `--seed` does not change the week: `setupPuzzlePieces` seeds the generator from the map in every computer's turn.
- **Other maps**, with those options off (`--sodsp disablePlague=0,disableWeeklyGrowth=0,disableDoubleGrowth=0`): 52 saves at a week's end, half of them at
  a month's: creature weeks, the imp's weeks, creature months, the plague. All agree but one rumour (below) and the hire (repaired).
  After the repairs all 147 unlocked saves of a week's end (33 of a month's), two turns each: 143 agree, three differ in that rumour's text only, one in
  a place of the boats' list that never held a boat (the original leaves its stack there; no longer compared).

Two faults of the game found by it, both repaired:
- **A computer that ended the game walked on**: `moveAllHeroes` and `moveHero` stop at g_gameOver; ours never handed the flag of the turn's own
  checkEndGame to them (`MoveWorld::endedByCheck`). Seen on Elbow Room, the human's last hero beaten on day 12: 15 draws more.
- **A computer with an empty second place in its tavern**: `hireHeroes` compares with an unset variable that holds the address of the
  player's record, a big number, and hires nobody. Ours had the rule but the address was never given (0), so the first hero was weighed and
  could be hired (`AiData::gameAddress`). Seen as a tavern hero's changed position.

Left: a rumour of category 9 names a player by the original's uninitialized stack (7 below): its text may differ; the draws too when that name makes a tie, which the original
draws for once more (Xiedu/746). The hero's magic mirror, like the other strengths of a spell, is left by the battle before and is not counted.

## Differences found, not fixed

1. **Leaving a town with a hero at its gate**: repaired 2026-12-26. It is the original's own code, not HD's: the end of `town::view`
   (GOG 0x5be210) selects the visiting hero of the town left last (`m_townToView`, so also after another town was chosen inside the screen).
   Ours had the port (`HumanTurn::TownClose`) and a diff test of it, but the app never called it. `h3_control_smoke` checks it in the running game,
   with HD off and on (`--hd`). Recordings made before hold a line for the click that selected the hero; repeated now,
   the state differs from the recorded one from the town to that line.
2. **SoD_SP's seed of a battle is set twice** in ours (`sRand` with the same seed, one draw line more). No effect on the numbers that follow.
3. **The event records of the replay**: repaired 2026-12-26. A loaded shroud record (type 11) kept its player only inside the shroud
   (`FromRecord`, src/h3/play/game_state.cpp), so its owner counted as player 0. `game::clearEventRecords(player)` drops the first run of the
   player's records; in ours the run ended at the first shroud record, and the turns before the save stayed in the list, in the enemy's
   turn shown again and in every later save. `h3_turnpass records <checkpoint>` prints the runs.
4. to 6. were the stand's or HD's repair (above); the same saves are the same now.
7. **Draws in a computer's turn**: the stand put right, `734_1`, `433_1`, `717` were the same at once. The comparison now also looks at the
   bounds (both sides draw from one sequence, so equal values say little), and two real differences came out. Both changed the state after the
   turn and are repaired (2026-12-26):
   - `647_5`, the change of the week: a special rumour of category 9 sorts an array the original never fills (integration.md, Part 5). Ours gave
     zeros, so the two leaders were always equal and another category was drawn, which the original's pointers never make: every draw after it was
     another one (the neutral towns' troops, the ponds). Now different values (`uninitializedStats`, src/app/new_game.cpp). Which player is named stays the original's chance.
   - `726_5`, a quick battle of a computer hero: `aiCheckRetreat` judged the attacker by the gold and the towns of the player whose stack had
     acted before (`prepareSide` ran before the step, `nextArmy` changes the side inside it). It said "no tavern" and did not simulate the battle:
     other draws, and other decisions to retreat. Now read at the check (`RetreatWorld::prepare`). Every battle with a computer hero is concerned.
   - AIMagicMirror's roll comes from SoD_SP's own generator, seeded from the clock: chance in the original. Ours took a state that depends on the
     saves made since the program started, so a recording could not repeat it either. Now the roll starts from the game generator's state, in ours always,
     in the original on the stand (`RedirectMirrorRand`).
   After these repairs: every 50th save of the player's Paragon folder, 41 saves of three days each, the same but for the replay's records (3).
   `H3_REPLAY_STACK_AT=<state>` prints the original's callers of a draw; that is how the second one was found.
8. `re/replays`: `h3_replay check` fails on all four fixtures, with the same hashes in master's own build made before this branch. They date from
   2026-11-27 and need recording again.

The sample: every 60th of the 2032 Paragon saves, 34 in all, three turns each with quick combat; 9 were the same on both sides.

## Limits

- **The system options** stand otherwise in ours. A recording says so at the click: `plain` is the original's place (given to it as it is, on ours through
  `Window::PlaceHere`), `own` is a row or a window only ours has and is left out on both sides. An older recording has no word there: a setting changed in that window
  ends its repeat with the line's number (`ReadSegment`). What our own windows change (the mods' options) ends it too. Quick combat changed in a battle is played.
- **The settings** the recording lists (`config`, configStruct's words) are compared at every checkpoint but the first (`settings.txt` of each side).
- **Typed letters**: a key's `char 0xCC` is what HD's text box gets on both sides (`HookToAscii` on the original's, `App::typedCharacter` on ours). Older
  files hold keys only: for them the Latin layout is used (`UseLatinLayout`). Tried on day 5's split window: with `char 0x32` at the key "1" both sides move two
  creatures, with a letter none is taken. A code that was used (`cheat TEXT`) goes by its keys: `nwctrinity` compared on both sides.
  A command of the cheat menu ends the repeat (the stand runs without `/cheats`).
- A repeat that does not play to the end is `DIFFERS`, also when both sides stop at the same step.
- In a recorded game an input waits until the game waits for the player: a walk cannot be interrupted.
- Not recorded: the wheel, the middle button, double clicks as such, hovering. The screen must be 800x600, as the stand's.
- A new game is recorded from its first save on.
- A save is not transparent: after a load both sides select the hero the game likes, where the player may have had another or a town. A segment the player went on with without a load, that loses its way or ends in another state than the next save, is played again from the player's last load (`NOTE: after a load ...`); `--join` does it for the whole line. `--since N` skips the segments repeated before.
- An autosave that is loaded starts inside the end of a turn; HD's own battle replay (`BATTLE.GM1`) is not a load. Neither was tried.
- Not covered: spells with two targets (teleport, sacrifice) and the creatures' spells, sieges, level-up choices, HD's "fight again", a network game, more than one human.
- Campaigns are not covered.
- `--seeds` compares what is listed above, not every byte.

## The stand and the recording's options (2026-12-26)

- The side of the stand that is ours turns HD's pack MegaPack_Rus on only when the stand's own `sod.ini` has it. The pack's fonts change the size of
  the dialogs, so a recording made without it needs a stand without it (`<Packs>` in `sod.ini.start`): with the other one a click beside a button goes astray.
- With HD in the stand the pointer at x 785 of 800 does not scroll the map, at 786 it does; ours and, by its code, the original without HD scroll from 785 (`x > 784`; not run).
  One column of pixels, the cause was not looked for: keep recorded clicks off it.
- A free boat record that never had a cell (`active` 0, x and y 0xffff) holds the stack's leftovers in the original; it is not compared.
- The map scrolled at the screen's edge is no input. The next input at the map now tells the view (`at ... view X Y Z`), and both sides scroll there
  first, as screenScroll does (the hero put on its cell, the origin). Recordings made before 2026-12-26's evening have no such word: after a scroll
  their clicks may meet other cells.
