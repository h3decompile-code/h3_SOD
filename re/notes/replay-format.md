# The recording's file (format 3)

One binary file for each game started: `<user>\H3SOD_Data\Replays\<date>_<time>_<map>.h3r`. Wishes: `re/tasks/replay-viewer-feedback.md`,
"Recordings and saves". Code: `src/app/replay/store.*` (blocks, tree, cleaning), `steps_codec.*` (lines packed), `snapshot.*` (states and
their differences). Tool: `h3_replay_file` (below). The older folder of text files ("h3rec 2", `paragon-replay.md`) is what the tool unpacks to.

## Blocks

The file is `H3REPLAY`, u16 version (3), u16 the oldest reader's version that can read it, 16 bytes the game's id (random, made at the start), then blocks
to the end. Little-endian. A block:

| Bytes | Field |
|---|---|
| 4 | `H3Bk` |
| 1 | type |
| 1 | how the contents are packed: 0 as is, 1 deflate |
| 2 | flags (steps: 1 a cheat in it, 2 a battle in it, 4 an option changed in it) |
| 4 | id: 1, 2, 3 ... never used twice in the file |
| 4 | after: the id of the block of steps it follows; 0 the start |
| 4 | base: a snapshot's, the one it is the difference to; 0 none |
| 4, 4 | steps: how many, and the day; a snapshot: 0, and the day (it stands right after the block `after`) |
| 4, 4 | the contents' size packed and unpacked |
| 4 | CRC-32 of the header before it and of the packed contents |

- **Only appended.** The index is the headers read one after another (contents skipped), so it can always be made again; a crash costs the last block. What
  is broken at the end is cut off when the file is next written to; in the middle it is skipped (the next `H3Bk` whose sum is right), and
  what follows it plays from the next snapshot.
- A block is unpacked alone.
- One program writes a file at a time (it is open with writing denied to others). A second copy of the game that loads a save of it begins a file of its own there.
- A reader passes over types it does not know.

## Types

| Type | Contents |
|---|---|
| 1 game | text lines: `map`, `name`, `file` and `hash` of the map, `kind` (single, hotseat, campaign), `started`, `difficulty`, `players` (colour, human or computer, name) |
| 2 steps | the inputs and what is told between them (below); `after` is the block before it on its way |
| 3 snapshot | a state: of the turn or step it stands before |
| 4 save | `hash size name time`: a .GM1 written after the steps of `after` |
| 5 comment | `block step author text`: the last one about a step stands; an empty text takes it away |
| 6 rules | `after` which it holds: exe, the mods that count (id, version, hash), data files' hashes. Options are in the steps |
| 7 mod state | mod id, then its own bytes; belongs to the snapshot `base` |
| 8 end | how the game ended, the day |
| 9 view | what the viewer worked out (the rows of the list); may be thrown away |

## The tree

Every block of steps points to the one before it. A save stands after a block. **A save's replay is the way back from its block to 0**, turned round: pieces
between saves are in the file once, however many ways go through them.

- A save is found by the FNV-1a and the size of its bytes, in every file of the folder. Its name is only shown. Renamed, copied, moved: the same; overwritten by
  another game's save: another hash, so nothing is mixed. Of several with one hash the latest is taken.
- Loading a save: the next steps go after its block. What was played since the last save and dropped stays without a save and is taken by the cleaning.
- A save no file knows: a new file with its state as the first snapshot (`kind` as the save says, `from save`), the way begins there.
- A save made in a game whose recording was off is not in the tree: loaded, it is such a save again.
- **Cleaning** keeps what lies on the way to some save (and the whole file of a game that ended, or that has no saves, until it is deleted by hand). The .GM1 files are not
  asked: the command "keep only the way to this save" names the saves that stay. Snapshots whose base goes are packed again. It writes `<file>.new` and
  puts it in the file's place. The way of one save to a file of its own (export) is the same with one save.
  Saves in the middle of a kept way stay, named or not: a save is a step (its name goes into the game, the hero is put down on the map).

## Another screen size

A recording may be watched at any size; the segment's `size` says what it was made at.

- The computers' guess of the grail goes by the view's centre (HD Mod writes it into ENG 0x4ce744, 0x4ce762, 0x52d882, 0x52d89f), so their moves
  depend on the size: `h3::ui::RulesLayout` is the recording's while it is watched.
- A message box with a long text and HD's quest log are higher on a higher screen: `Window::played`, `Window::PlacePlayed`.
- Not covered: the size changed in the middle of a recorded game; only a segment's head says it.

## Steps

The text lines of "h3rec 2" (`at`, `in`, `turn`, `battle`, `battle_end`, `set`, `#`), each packed by its kind; a line that does not come back letter for letter is
kept as text, so nothing is lost and a new kind of line needs no new version. New lines:

- `at ... ms N`: milliseconds since the step before (left out when not known).
- `at M1 ... view X Y Z`: the map had scrolled under a pointer resting at the screen's edge since the input before (or that input was given there): the
  view's origin and level. The hero was put on its cell by it. A repeat scrolls there before it gives the input.
- `load`: a save was loaded here (the game selects its first hero then, unlike after a save). First line of a block.
- `size`, `config`, `heroes`, `set option`: as before; at the start all of them, later only what is new, also after a load.
- `in key 0xNN [QUALIFIERS] char 0xCC`: the character the key typed by the keyboard's layout then (the game's code page; `0x00`: none). Without it the player's own
  layout decides, as in older files. A reader that does not know the word may stop at it.
- `in click ... double`, `in drag ... double` (since 2026-12-28, the last word): the game took the click for the second of a double one, by the time between the two. Only HD Mod's
  level-up window does so (two clicks on a skill within 300 ms take it). A repeat gives its clicks at a pace of its own and goes by the word. Without it, as in older files, the
  repeat's own time decides, and that keeps clicks 500 ms apart: never a double one. A reader that does not know the word plays a plain click, and the window stays open.
  HD's double click in a box with a choice (a chest's reward) is Enter's key there, and is recorded as that key, `in key 0x1c`; older builds did not record it at all.
- `in ... own`: on a row or in a window only our version has (the check box "Record the replay", "Graphics", "Mods", all windows opened from there and their keys). The
  original has nothing to do there: a reader for it leaves out the step, its `at` line too. After a change of the resolution our options window closes by itself, the original's
  stays open: a reader has to close it.
- `in click X Y [QUALIFIERS] plain`: the window stands otherwise in ours; X Y is the place in the original's window, to be given to it as it is. Ours finds its own (`Window::OriginalPlace`,
  `PlaceHere`). Without the word X Y are the place in ours, as in older files.
- X Y are places of the screen on the map; in a window, a town or a battle those of its 800x600 in the middle, whatever the screen's size.
  HD's hero meeting too: its taller window (a screen of 664 lines or more) is recorded with the places of its 800x600 one, always `plain`
  (`SwapWindow::OriginalPlace`); in a file from before 2026-12-27 a click there without the word is a place of the screen.
  The few other windows with the whole screen (`Window::fullScreen`: HD's backpack, quest log, puzzle) have places of the screen, moved with its middle.
  Marked so, also when the two places are the same: the lower rows of the town, its pages and the overview (the resource bar and the status line change
  places on a larger screen, the bar's numbers stand otherwise), the mage guild, the thieves' guild, the puzzle and the world's view. A file made at 800x600
  without the word is read as if it had it there.
- `worths N=a,b,c,d,e,f` at the start (`set worth N=...` later): what the computers think of a hero's skills (hero +0x109, +0x47e..+0x48e), kept in no save and left
  in the memory by the game played before. Told for the heroes that no computer owns, those not all 0. A repeat clears all and sets these.
- A sum `state ?`: not written by the builds of 26.12.2026 (one in each full block of 256 steps); read as no sum.
- `cheat TEXT` after the step that did it: the code as it was typed on the map or in a battle, `menu N` for a command of the cheat menu.

Packed: numbers as variable-length integers; the numbers of a place, coordinates and turns as differences to the last ones of their kind; the held keys as bits; a generator or
a state that is still the same as a bit. The generators and states, which nothing can compress, stand apart from the rest. A block ends before a step on the map
when it has 256 steps, at a turn's beginning, at a save, before and after a battle.

## Snapshots

- Contents: u32 length, the unpacked bytes of a .GM1 of that moment (whose current player is the human, as in the turn files before), then the lines that hold there:
  `at`-like `turn ... rng ... state ...`, `config`, `heroes`, options. So a reader can start here without having read the way.
- Taken at every player's turn beginning, at every save, at the step a battle begins with, and every 200 steps in between. The same state twice is one.
- Packed as a difference: `copy from, length` and new bytes against the base, then deflate. A base is a full one or a difference to a full one: two at most are to be undone. A
  snapshot is made against the last one of the second kind; when that gives over 16 KB, a new one of the second kind is made against the full; when that
  gives over a quarter of a full, a new full.
- Measured on Paragon (3.05 MB unpacked, 1.25 MB as a .GM1): 0.3 to 1.5 KB a computer's turn to the next, 3 to 8 KB within a day, 7 to 30 KB
  against a full one 100 days earlier. A full one more than once in a game is rare.

## The tool

`h3_replay_file`:

| Command | Does |
|---|---|
| `list FILE` | the tree: saves with their hashes, days, steps; sizes |
| `print FILE [SAVE]` | the way to that save (default the last one) as text |
| `unpack FILE FOLDER [SAVE]` | that way as a folder of "h3rec 2": `line.txt`, `seg_NNNN.txt`, the snapshots as .GM1. `repeat_game.py` works on it |
| `pack FOLDER FILE` | such a folder as a file |
| `keep FILE SAVE... ` / `export FILE SAVE OUT` / `clean FILE` | above |
| `check FILE` | every sum, every snapshot unpacked, every way whole |
| `compare GAME GAME` | two saved games field by field: what differs of the game itself ("hero 27, cell 33051"), without the event records, the save's name and the mods' blocks |

SAVE is a hash, a name or a number from `list`.

## What the game writes (`src/app/recorder.cpp`)

- A new game: the file begins with its first turn, whose state is the first snapshot. A game already running when the recording is switched
  on: from its next wait at the map.
- A state at every turn (computers' and humans'), save and shown battle of a human, and after 200 steps at the map without any of them.
  In the text a state that is no turn's and no save's is a line `state FILE` before its step.
- A load of a save some file knows writes `load` and the settings that differ from those of that place; the way goes on from there. A save
  no file knows, or one of a file that another copy of the game is writing, begins a file of its own.
- Play after the last save stays in the file but is on no save's way: `h3_replay_file print FILE tip`.
- The block "rules" at the file's start: `mod ID VERSION` for each mod that counts. The viewer refuses a recording whose mods are not here in that
  version (HD Mod's and SoD_SP's groups are ours: their options are in the steps). A mod that is not client-only and whose manifest has no
  `recordings` is not recorded at all; the game says so.
- Not written: the blocks "mod states" (no mod has a state of its own yet).
- Old attempts go by themselves (`clean_old.*`): only out of the recording played last, in the main menu's background, at most once a day. A save
  is alive when a file anywhere under `Games` has its bytes, whatever its name; one that no file has for a week is dead, and the attempts that lead
  only to dead saves go (with the steps no save needs). The newest save, what was played last and an attempt with a comment stay; a finished game is
  never touched; when a saved game cannot be read nothing goes. What was found: `H3SOD_Data\replay_saves.txt`.
- Attempts are taken out while the game runs by the control API: `replay.branches` (the ends of the tree), `replay.clean` (a dry run unless
  told otherwise; what is being played stays, saved games are not touched). `bytes` of a branch is what only its save needs; `frees` of a cleaning
  counts the steps no save needs too, which go with any cleaning.
- Two saves can hold the same bytes (a turn ended right after a save: its autosave). A load goes on from the one with the file's name, else from the latest.

- `# not recorded: WHAT, day N, hero N`: the player did what no input repeats. The game's log has the same line; the viewer shows a row and says that
  the replay may differ from there. Now: `wheel` (the mouse wheel, once between two inputs), `menu N` (a command of the window's cheat menu).
- The states compared (`state`) leave out what two equal games can differ in (`save::DropNoState`): SoD_SP's own entry of the map's events, which a new
  game has not before its first save, and the last cell of a hero that is off its cell. Files made before the evening of 2026-12-26 count both; the viewer knows them by
  the first state that agrees that way only.
- Files older than that evening are played with two more allowances: leaving a town does not select its visitor once more, and the results window of a battle is not
  compared (the guards' army changed on the map after it). What other changes of the game did since shows as a difference: in the first recorded day of Paragon step 1906, a
  window of the morning of day 2, differs and so does the state as day 2 begins. The cause: the recording is of a build before 728e8c2b, which ran HD Mod's repair of
  the map (HD.Af) only at the player's first command; since then it runs before the morning's boxes, as in HD. Two bytes differ, both of hero 90 (player 0): `armyCounts[6]`, 1
  without a type, is 0 now, and `secSkillPosition[24]`, 0 with a skill of level 7 places, is 7. With that change taken back the build of 26.12. 03:07 comes to the recorded sums at
  1906 to 1909 and at the turn (c867793bc1f02cc8, a11e613d00b99d8a). The game is right now, the file has the old states: see "Old files".
- A state in the middle of a turn holds the current hero down on its cell, as a saved game does. The game itself is not changed by it.
- `h3_replay_file unpack FILE FOLDER [SAVE] --cut states|turns`: a segment at every state, or at every human's turn, each with all its settings at its head
  (size, config, heroes, options) and a saved game `NNNN_state_ID.GM1` / `NNNN_turn_ID.GM1`. The selected hero or town and the view are not in it yet.
- What it costs: the game's log tells it when the recording ends, as the player feels it and as the game's own thread works. The game stands still only while the state is
  copied; its sum, its packing and the writing go on beside it. Paragon's map
  (30015 objects, both levels), x64, 2026-12-26, in the game's own thread: 3.9 ms for an input at the map (9.8 at most), 11.7 ms for a player's turn, 55 ms for a
  save, 232 ms for a save loaded that has no recording yet (65 ms when it has one). Before: 63, 86, 67 and 263 ms. With the recording off there is no recorder at all: 0.
- That a recording changes nothing in the game: `Diff_E2ERecorded` plays the end-to-end cases against the original with our side recorded. It runs without the one thing the recorder
  changes on purpose in battles: the shown draws come from their own numbers there, and a counted part of the generator's is skipped at each decision (`skip`).
  One thing more stays: each press is preceded by a move of the pointer to its place, as every reader of the format plays it, so a press where the pointer stands
  already costs the game one loop more. Found by the full set (`H3_FULL=1`) and repaired: a press behind a waiting move came one loop late; a campaign's
  scenario was not told to the recorder (its game was not recorded, or went on in the file of the game before).
- A state of a save is the last one before the save's block: other states can follow at the same place.

- In the text form a turn's snapshot is `turn_DDDD_P.GM1`; when the same turn began more than once in the way (a load of its autosave), the later ones are
  `turn_DDDD_P_BLOCK.GM1`. Read the name from the `turn` line, do not build it.

## Who made it: the sums of another build

- The head of every snapshot, and what follows a `load` when it changed, has the line `made sums N build ID [old-town-end]`. N is the rule the sums are counted by
  (`kStateSums` in `src/app/recorder.h`): **it is raised whenever other bytes are taken for the same game.** ID is the link time of the program. A piece without the
  line is of a build before it: its sums follow rule 1 or 2, both are tried. A reader that does not know the line passes it over.
- A piece of the same build is held to every sum: a difference stops the play and is told.
- A piece of another build is held to the random numbers, the places and the recorded states. A sum alone that differs is not told: where the recording has the state itself, both
  are compared field by field (`src/app/replay/states.h`), and the same game goes on.
- When the game itself, the random numbers or the place differ there, a repair has changed the game: the viewer goes on from the next recorded state (at this
  place or behind it) and says so in one line. Where no state follows, it stops as before.
- The list of actions and its checkpoints (`viewer/index.txt`) are of one build too: another one makes them anew (re/notes/replay-viewer.md, "One list for a recording").

The viewer goes on past another build's difference, so it counts them: `say` tells `went N` (the way was left for the next recorded state) and
`others N` (state sums this build does not have), and the log names the first step of each. In every check of ours that plays a recording by the
same rules both have to be 0, not only `trouble`: a save's name lost on 2026-12-26 made every sum of Paragon's week another one, and `trouble 0` hid it.

## Old files

`h3_game --hidden --replay FILE.h3r [--replay-save HASH] --replay-remake NEW.h3r` goes the way to that save once more by its steps and writes a new file with what this build comes
to: the sums in `at` and `turn`, the snapshots of the way. The steps, the saves' marks, the comments and the other ways of the tree stay, with their
numbers; so several ways are made one after another, each from the file before. It never writes over a file. The log says how many sums are others; when the generator at a step is another one than
recorded, or the game waits elsewhere, the steps do not lead the same way in this build and nothing is written. A way that was only gone because the viewer treats a town's end as the
old builds did gets the word `old-town-end` in its `made` line, for the new sums no longer tell the file's age (files made anew before that: the line `old town end` in a block "rules").

## The kinds of steps

Everything a player does is an input (`in`), so an action nobody thought of is played back too. The table is of what is told about them; a word a
reader does not know is passed over, and the lengths of the lines let it.

A reader that does not know a word: `cheat TEXT` is only told (the typed keys are the input), so it can be passed over; `cheat menu N`, `# not recorded` and `set option` mean that
the game went where the inputs alone do not lead.

| Kind | Recorded | The viewer | The original's player (`tests/replay`) | Test |
|---|---|---|---|---|
| input at a place: click, right click, drag, key | `at`, `in` | rows by what changed (`watcher.cpp`) | plays it | smoke "whole", "file"; `repeat_game.py` |
| two clicks taken for a double one | `double`; in a box with a choice `in key 0x1c` | plays it | the original has none | `h3_replay_clicks_smoke`, unit `ReplayRecording_DoubleClick` |
| turn begins | `turn` | the day; a row for another player's turn | compares state and generator | smoke "saves" |
| input in a window we made larger or gave rows of our own (the system options, HD's hero meeting; HD's windows, above) | `plain`, `own` | at the same thing's place in ours | `plain` as it is, `own` left out | smoke "options", `MapSystemOptions_OwnCheck` |
| battle | `battle`, `battle_end` | one row, its rounds and actions inside | compares after every action | smoke "whole" |
| load | `load` | - | starts anew from the saved game | smoke "tree" |
| cheat code, cheat menu | `cheat` | row "cheat: ..." with what it brought | plays the typed keys; does not read the line | smoke "cheat" |
| game option changed | `set option` | one row for one visit to the windows, only options that change the game | needs the original with HD Mod: not played | smoke "settings" |
| the original's own settings | `set config` | applied, no row | applied | smoke "whole" |
| computers' aggressiveness | `heroes`, `set hero` | applied, no row | applied | smoke "saves" |
| mouse wheel | noted as not recorded | row "not recorded" | - | unit `ReplayStore_NotRecorded`, smoke "not recorded" |
| the window's cheat menu | `cheat menu N`, noted as not recorded | both rows; not repeated | - | - |
| note of the player | `#` | the comment, the plan | - | unit `ReplayRecording_Notes` |

The commands of a player gone through one by one (map, town, hero, meeting, battle, dialogs, lists, spell book, split, puzzle, kingdom): all are clicks, right
clicks, drags or keys with the modifiers held, so all are `in`. What is not: the mouse wheel and the commands of the window's cheat menu (both noted), the view moved by
the pointer at the screen's edge (the view alone; `at` can hold it, the recorder does not write it yet), and the mods' own windows opened outside the game (their result
is `set option`).

Checked by `h3_replay_viewer_smoke`: one save, two ways from it and a third going on, all under one name in separate runs of the game, each
played from the start with the saved games deleted; a start from every state of a recording.
