# The replay viewer

Watching a recorded game (`paragon-replay.md` has the format) in the game's own window: `src/app/replay/`.

## For the viewer

- Main menu, "Load game", the tab "Replays" over the list of saves (`src/h3/ui/menu/lobby_replays.cpp`): the chosen save's recording is played from its start to that
  save. A save is found by its contents (`<user>\H3SOD_Data\Replays\*.h3r`); one without a recording is grey and says why. Or `h3_game --replay FOLDER`.
- The list names a recording by its `about.txt` (below) and shows its words under the list; main lines first. What a load dropped (`attempts.txt`) is not listed.
- **Two things of dark glass lie over the game's picture** (stage 1 of `re/tasks/replay-viewer-feedback.md`). The small panel at the top left: the month, the
  week and the day with arrows (a click on the words opens a calendar of the month, swords on the days with battles), the step of the day, the timeline (a battle is one step, small swords; another player's turn a thin band in the
  colour), the play's buttons, and whole map, play from here, close. The list in its own column at the right: one line per step, folds; in its heading the
  comments' count (a click goes to the next one) and the agent's questions ("# why" beginning with "Вопрос:"). The details stand under it with the plan
  of that part of the day. Once the viewer scrolls, the list stays; a sign at its edge (or Backspace) leads back to the current row. In a battle both are the battle's: rounds, actions, losses.
- The panel's picture is drawn when something changes; at every picture of the game it is laid over the board (`Lay`): pixels of the colour `kGlass` let
  the board through, darkened. This must stay cheap: a slow one made the other players' turns 20 times longer.
- **A rewinding** that takes over 0.4 s shows a plate with its progress and "stop here"; "play from here" asks first, by the game's own box (`Player::Ask`).
- **The game is shown at the size of the viewer's own game** (`h3_game.ini`) or the one asked (`--resolution WxH`), whatever size it was recorded at:
  `Player::Placed` moves each recorded click to where the same thing is now. Not yet: the settings, dragging the panel and its place remembered.
- **A row speaks in pictures** (2026-12-26): the portrait, the horse when a way was taken, what stands at its end (the enemy and how many, EVENT, the object), what it
  brought with the numbers; at the right the points left and spent; a battle's door is green when won, red when lost. Words only for names of places and for what no picture
  says; a town goes without its name, which its row's hint and the details tell (options, cheats, a hired hero). `Entry::got` holds all that came (more than 0) and went. A row tells everything in words in its hint, beside the list; the details show
  the same in pictures, the losses and the costs too. A town entered and what is built and hired in it is one row (`DayRow::more`), taken: a flag of the colour.
- **A way with several things on it** is split where the hero stopped: each row has its own stretch, the points are those of the state at that stop. Things at the same cell have
  neither horse nor points after the first. (Naelik's click to the town of day 1: 141 + 100 + 141 + 141 = 523 points without a stop, both events and the gates are on the last cell.)
- In a battle the list is the narrow one where the wide one would lie over HD's card of the right hero.
- The tab "Replays": a long name takes two lines of the small font, the save's day stands in the last column. A recording without a save is played to its end.
- **A step** is what a player would call one: a walk with the movement points spent (however many orders it took), an object visited, an exchange (0 points in a
  town, its points on the map), a hero hired, a building built, all troops bought in one town, a battle (open: its rounds), the end of the turn. An enemy's
  turn is one row (the flag), a battle it attacks in its own with the attacker's flag, and what it does after the battle one more ("goes on"): each is
  played by itself (`EntryPlace`: the things told at one turn are counted). A walk and what it leads to are one row (`DayRows`), with the object's own
  picture from the map (`Pictures::Object`; the command `objects HEIGHT FILE` draws all kinds in one picture). The agent's reasons stand under the step, its raw "do" commands do not.
- **A click on a step** goes to its beginning (to the end of an exchange or of a hero's preparing, its window open); in play it plays on from there. On pause the step is shown: a walk as green arrows, bought troops with
  their pictures framed green; other kinds in words so far.
- **On pause the viewer looks and changes nothing**: the map is dragged, scrolled at its edges and with the arrows, the radar clicked; own heroes and towns open by a
  click (in the lists by a second one), a town's hall, fort, dwellings, tavern and mage guild too, with buying disabled; a right click tells what it tells in
  the game, also in a recorded town, window or battle. The marketplace, the shipyard, the blacksmith and the towns' trading buildings only describe themselves.
- Keys: Space, Left / Right (one step; on a paused map the arrows scroll), R B T D (round, battle, turn, day), + and -, Tab the size, M the whole map
  or what the player saw, U the other level, C a comment, Esc.
- The camera returns to the action as the play goes on.
- **When a game is recorded** (2026-12-27, `src/app/recording_switch.cpp`): there is no setting, the switch is of the game being played (the system options
  and the page of Extended Logic; dimmed in the main menu). A new game and a scenario begun anew: off. A loaded one: on when a recording knows the save, and
  goes on in it, else off. A replay played on: on. By hand: on after a question that tells the facts, off after one that keeps the recording or puts it into the
  recycle bin with its `replay_index` folder. Switched on again where it was switched off with nothing done since: on in the same file.
- **The file comes late**: what is told is kept in memory (`Store::Hold`) until the player saves, the player's turn is ended or the game ends. Left before that, nothing
  stays. Left for the menu with the game's own save before a battle among it, it stays in memory until another game: loading that save goes on in it.
  HD Mod holds that save in memory and writes it later: the recorder gets its bytes when they are made (`Recorder::Saved`, `held`).
- The question when switched off has one height whatever it tells: its clicks may be in a recording and must meet the same buttons.

## Files

| File | What |
|---|---|
| `recording.*` | the reader of a recording |
| `player.*`, `player_files.cpp` | plays the steps, checks the state, goals and jumps; the index, checkpoints, comments, the tests' commands |
| `watcher.*` | the steps in words, told from the change of the state |
| `entries.*` | what the list is made of, the lines of the index, the entry the play stands in, a day's list |
| `look.cpp` | the look on a pause: windows, the camera, the way ahead |
| `index_file.*` | `index.txt`: its lines, what of it is valid for a way, where it is cut |
| `panel.*`, `panel_parts.h`, `panel_rows.cpp`, `panel_draw.cpp` | the panel: its input, its rows, its drawing |
| `pictures.*` | the panel's icons: the game's pictures made small, and drawn signs |
| `next_copy.*`, `viewer_start.cpp`, `replay_menu.cpp` | the processes, the start, what the tab "Replays" asks for |

Beside a recording the viewer writes `comments.txt` (below) and `viewer\` (`index.txt`, `step_N_HASH.sav`; may be deleted; of a `.h3r` it is `replay_index\NAME_way` in the viewer's data folder). The recording's own files do not change.

    == step 31 | seg_0001.txt, line 72 | at M1 1 0 | day 1
    action: ...
    comment: ...

`about.txt` in a recording's folder (UTF-8), lines of `key: words`; a line without a key goes on with the one before, at the start it is the result:

    title: shown as the name
    result: what came of it
    why: why it was lost
    ask: a question to the viewer
    main: yes

## How it works

- The viewer is a process of its own with a work folder of its own, so the viewer's settings and saves are not touched. The mods' options are the recording's alone;
  the viewer's `h3_mod.ini` counts only for a recording that names none.
- The recorded inputs are given to the game where it waits at the recorded place. Before each the generator and the state's check sum are compared;
  the first difference stops the play and is told with its place. "Play" goes on past it.
- A second, hidden copy at Idle priority plays everything ahead at once and writes the list of actions and checkpoints (every so many
  steps, every day, the step before a battle). A jump back starts a new process at the nearest one that proves right; else at the segment's save.
- **One list for a recording**, whichever save is chosen, and it grows with the recording (`index_file.h`, `Player::TakeIndex`, `BeginIndex`):
  - `index.txt` is appended to as the things are told, each with the step the game stood at. Its head has a hash for every step of the way it was made
    for, each over all the steps before it, their settings, states and remarks; so the longest common part with another way is known at once.
  - The viewer shows the common part, jumps included. The hidden copy cuts the list at the last checkpoint in it and plays on from there.
  - A checkpoint's line has the watcher's memory (`Watcher::Memory`: the row that more of the same may join, the reasons that wait, ...), so the rows are
    those of a list made in one go. Where the watcher is in the middle of something the memory is empty and the list is not gone on with from there.
    A new member of `Watcher::Parts` that lives from one step to another belongs there, or in the test for "in the middle".
  - Another way of the game (a day played anew) keeps the common part only: going back to the first way makes its rest again.
  - Another build's list is shown (`index_older.txt`) until this build's own is whole, and is made anew from the first step. So is one in another language, not shown.
  - The recording renamed or copied has another folder: its list is made anew.
- **The look** (`Player::Look`): the game's state is copied, the windows run inside the pause, and the check sum and the generator are compared after: a
  difference is put back and logged ("put back"). The windows refuse by the original's own tests of whose turn it is (the current player is set to a computer's),
  by `App::lookOnly` for a hero and by `ScreenWorld::lookOnly` where the original has no test; HD+'s rule for another player's turn is left out then.
- A right click on a recorded town, window or battle is given to the game itself (`passing_`), which comes back to the same place.
- One hidden copy per recording (`viewer\indexer.txt` has its process number): a copy that takes over waits for the running one.
- The game cannot be saved inside a battle, so a jump to a round plays the battle from its beginning, unseen.
- "Play on from here": the window becomes a normal game, saved as "replay N" in the viewer's `games`. From the map a save is made at once; from a battle
  the viewer plays on, but nothing is saved before the map. It works at the recording's end as at any stop, and in a computer's turn, which the game then
  finishes itself; only a recording whose game was over there (`Player::Over`) has nothing to go on with. The end is told 0.3 s after the last step, or it
  would be a pause before the window of the day's event opens, at a pump where the game asks for nothing.
- **From a stop to the next one** (`Until::kSelected`): the recorded player may have to select the row's hero first. That is played unseen, and the pause's
  picture stays till then (`Platform::Hold`), or the hero selected before would flash up. A stop's view is centred on the row's hero. Between two rows of one
  step nothing arrives: the time to settle begins with the pause's own game (`BeginTrial`), or the picture would be let go half way.
- **What is drawn on a stop is what is** (2026-12-28, `Player::ChooseComing`): the hero or town of the coming row is really selected, by the game's own
  way, inside the trial. The game and its map from before are kept and put back (`PutRecorded`) before the recording goes on; "play on from here" keeps
  the new selection. The sounds of the selected one's place are held till the viewer first touches the game (`App::soundHeld`, `HearChosen`), or every
  arrow would start them. Modifier keys and the focus are no touch; another size of the window keeps the selection.
- **A computer's flag** (`Player::ShowTurn`): the game stands before that player's turn begins, so the lower window is still the one before. The new turn's
  banner and hourglass are drawn as `philAI::doAI` does a moment later.
- **The green way ends at the thing** (`TargetOf`, `OrderedCell`): the hero does not enter the cell of a battle, a meeting, monsters that join. The target is
  the town's or the other hero's place, else the order's own: `go x= y= z=`, or the last click on the map, read with the view it was made in. A walk and its
  thing both have the step the deed began at, so the orders are looked for up to the walk's `end`.

## Rows by their cause

- The engine's functions say what the player does where they do it: `h3::game::Doing` (`src/h3/game/player_did.h`) stands in the function and tells
  `g_didObserver` before and after. With no observer it does nothing; it never changes the game. The watcher is the observer: all that changed between
  the two is that thing's row (a thing inside another belongs to the outer one). A new thing the player can do needs a `Did`, a line in `kDeeds`
  (`watcher.cpp`), a sign (`Pictures::Deed`), words in both languages and a deed in `tests/replay_rows_smoke.cpp`.
- Kinds: a stack dismissed; preparing a hero (below); troops upgraded, recruited outside a town; a machine, boat, spell book; resources traded or given;
  an artifact bought, sold; troops sold; a sacrifice; a skill learned; troops transformed; a hero hired,
  dismissed, freed, sent to sleep, woken, into the garrison or out of it; digging; a spell on the map; a level; the castle gate; the gift of a town's building
  and the guild's spells; monsters that join; the day's income; an event of the map, the day or a town. The game has no way to throw an artifact away
  or to sell a building, so there is no such row.
- "Event" is only what the game ran as one, with the beginning of its message. One that said nothing and gave nothing has no row.
- The events of a day run before the player's turn begins: they are kept and told after the income, which is counted without them.
- A row "Изменение: ..." (`kChanged`) is a change nothing named: a gap. It is also written to the log ("a change without a cause before step N").
- Saves, loads, looks and windows closed without a change have no rows.

- **Preparing the hero** (`kPrepared`, `Watcher::Parts::Prepare`): what is done to one hero in a row with nothing gained or lost is one row, told by what is
  changed in the end, not deed by deed: what the hero held before the first of them (`base`) against now (`OrderOf`, holding.cpp). So a stack split and joined, an
  artifact taken off and put on, put together and taken apart, or moved within the backpack is not told; with nothing left the row goes (`Undone`: told again
  without a text, which `Entry::Listed` leaves out) and its remark is the next one's. It ends with anything that is a row of its own; windows opened and closed do
  not count. The row has the creatures touched and up to three artifacts as pictures, else signs with their numbers (`PreparedPieces`); the box has a line for the
  stacks ("4 + 1") and one each for what was put on and taken off (`kWorn`, a green arrow up, a red one down). A garrison: the same with the town.
- **An exchange** (`TellExchange`) is the sum of it: `got` is what the row's hero has more (or less) of, and the other one less (or more) (`PassedOver`); one put together
  meanwhile is compared by its parts. The box has a line for each of the two with what they received. What was only put on or off stands in the box alone.
- **Both have their place at their end** (`Entry::AtItsEnd`): the game waits for the step after the last change with the window open and all in its new place
  (`EntryPlace::kBegins`: the game waits for the step, what was told before it is meant). The walk to an exchange has that place too. The box says "Result:" there. A
  garrison put in order within a town's row does not move that row's place: a town is entered at its beginning.
- **Rows that said nothing are gone** (2026-12-27): the others' turns in which nothing is told are one row of flags (each flag leads to its turn, its colour is
  its word); what is left of a turn after its battle with us belongs to the battle's row; troops hired in a dwelling, a hero hired in a tavern or freed,
  a boat bought are in the row of the place. A place that gives movement points says how many ("ход +400"); a siege shows its town; one stack split
  again and again is one line ("20 + 1 x6", `Chained`).
- **A saved game loaded where the last step led** (`Watcher::GoesOn`): what that step did is told by the loaded game. Before, the last deed before each
  load lost what it brought or was not told at all (eight things of the seven days: stables, two fountains, a prison and its hero, a lake, a level, a walk).
- **A loaded save against the recorded sum** (2026-12-27, `AsRecordedAfterLoad`): a save writes the current hero as if put down, looking where its pointer on
  the map does (`DemobilizeHero`). In the game that goes on it may look elsewhere, after a step into a boat: one byte, and the sum was another one (step
  2437 of the Paragon week). The eight facings are tried, the sum tells which.
- **A kept state that is not its line's** (2026-12-27, `TrustsSums`): older `--replay-remake` mixed up the states of turns with one name (`turn_0002_1` of two pieces of a
  day): in Paragon's day7_new.h3r 22 states of a turn begun by a load are of the old build, turn_0001_1 is of a later step. The viewer took them, the file being another
  build's (state ee18711419902a19 at step 1930 turn 1). Now, while the recording's sums are this build's, such a state is refused and an earlier one taken. Today's remake
  writes them right.
- **One number for two places** (`PieceEndingWith`): a piece ends with the others' turns, the new day's save is loaded: its first step has their step number. A jump to
  the red player's turn of day 4 landed at day 5.
- While the viewer stands the map may be scrolled (the trial); the hero is down then and the sum another one. It is put back before the replay goes on.
- **No state inside a line typed into the chat**: the recorder writes none there, `Checkpoints` leaves out those of older recordings (found by Tab ... Enter).
- `tests/replay_ways_smoke.cpp`: a game goes on in three runs, a save moved into a folder and renamed, an option and cheats on both ways; one file, each way to
  the recorded sums (one before every step), by the hidden pass, shown, and from jumps.
- **No two rows of a day have one place** (`DayRows`, `Unreachable`): a jump goes to a place (step, turn, part), so a second row there could not be chosen. What
  one step brings is one row, the leading thing first: a town won, another object, a battle, what was got; the rest is in `DayRow::more` and in the text. A level has a place
  of its own, its window, and so a row. What the day begins with (income, events, on day 1 the settings) has the place of the day's first step and the part
  `EntryPlace::kBegins`: the game waits for that step and that row is marked (`Player::beginsAt_`).
- **Things of two heroes never share a row by place alone** (`Apart`, 2026-12-27): a visit that came as a battle's results were closed is told at the step at which another
  hero's walk may begin (day 1 of the 8-day recording, step 87: a swan pond, then Naelik's walk). The one that was over has that step with the part `kBegins`, the walk the step
  itself. One row still: a hired or freed hero with its place, an exchange, what was done in one town, the others' turns. A row's points are its own hero's (`PointsOf`).
- Words: a walk, a battle, a thing taken from the map are what their pictures show; every other row says what was done.

## State that no saved game holds (found here)

- **The heroes' aggressiveness** (hero +0x47a): drawn at every load from the program's own seed, weighed by `aiValueOfCombat`. With the same save
  and generator a computer's hero chose another target in about one run of four. The recording has it now (`heroes`, `set hero N=`). An
  older recording is played with a fixed seed: always the same, but perhaps not as it was.
- **The current hero on its cell**: a save puts it down (`demobilizeCurrHero`), a load takes it off, and hero +0x07 to +0x14 keep what it stood on last
  (`Player::SameAsRecorded`).
- **The selected hero or town**: opening the map selects the player's first hero (the original's `advManager::open`). A recording that goes on from its save
  without a load has the one selected before, which is in the save: `Player::SelectAsSaved` selects it again. Without it the first step after a jump to
  such a save "differed" (one byte of 3 MB), while play from the start passes these places without a load and showed nothing.
- **Whose turn it is** in a night save (`turn_NNNN_P.GM1`): `App::startTurnOf`, set by `Player::TurnToLoad`; the human's hero is put down first.
- A piece that begins with a load of the player's begins as a load leaves the game: the first hero selected, off its cell. Only a piece that goes on from a save has the
  one selected before.
- A save that is still not the recorded state is given up for an earlier one, except where the player loaded it in the recording or another build made it.
- Whatever is shown only to the viewer (`kShownToViewer`, the whole map) draws no number from the game's generator.

## Checks

- `h3_replay_viewer_smoke` (ctest `replay_viewer_smoke`): records a short game, then whole, places (action, jump on, jump back, camera, comment),
  play on, a falsified state. `H3_REPLAY_SAMPLE=<folder>` takes another recording. `ReplayRecording_*` in h3_unit: the reader.
- `h3_replay_play_on_smoke` (ctest `replay_play_on_smoke`): short games left on the map, in a day's event, a town, a battle and by a victory, gone on with from the
  end, from a computer's turn and from the middle; then the game must be the one the same orders make without a replay. After a battle the taverns and
  the others' turns are left out: they hang on the time the animations took, in two plain games as well.
- `h3_replay_rows_smoke` (ctest `replay_rows_smoke`): a game of three days on our own map (`tests/deeds_map.h`) is played by clicks through the control
  pipe and recorded, every kind of thing done once; the list made from it must be exactly the expected rows, none unnamed. The first day's save is then played on another way: the list looked at
  at day 1, day 3, on the other way and at day 3 again must be the ones made in one go. `ReplayIndex_Way` in h3_unit: the common part and the cut.
  In every list each row of each day must have a place of its own that marks it. The same for a real recording's list, in a moment:
  `H3_REPLAY_INDEX=<index.txt> h3_unit ReplayEntries_IndexGiven`.
- `h3_replay_pictures_smoke` (ctest `replay_pictures_smoke`): the pictures. A game with HD Mod at 1355x1067 against the viewer at 1707x1067: a town after
  jumps and a folded list, pixel by pixel round its window; the small map with "show the whole map". `app.redrawMapView` draws the map under what is open:
  after it an open window's HD look (frame, shadow, darkened screen) must be made again (`WindowManager::LookAgain`), over a fresh adventure screen.
  The heroes' shield over the radar stays while the game shows it (`Diff_E2EMenu` compares it). Between two hot-seat players' turns the game's map is
  black under "player X"; the viewer's redraw shows the map there.
- `h3_replay_film_smoke <game> <recording> [step [size]]` (by hand): the film of a battle's results while the screen is made anew under it. The film keeps the memory and the
  row length it was opened with; `Av::ScreenRebuilt` gives it the new ones (`videoRealignBuffers`), at its place on the canvas it was opened on. Before 2026-12-28 it went on
  in the old memory, given back already: a second, shifted film, or a crash. Only the viewer remakes the screen under open windows (`App::resizeOpen`); the ordinary
  game does it with none open, so no film of its (results, tavern, menu) met this.
- `h3_replay_stops_smoke <game> <recording> [<row>...]`, by hand: the ways that do not end at their target, the hero really selected (keys, focus, size, mouse,
  a click, then on with the same sum), the computers' banners and hourglasses. Commands for it: `way WORD`, `focus 0|1`.

- `h3_replay_music_smoke <game> <recording> [seven steps]` (by hand): which music plays where the viewer stops. `App::asked` is what the game asked for last, heard or
  not; on the way ahead the player itself is left alone, and once the game is shown it plays that (`SoundAgain`). Three things went wrong before 2026-12-28: a request for
  the tune that is just fading out is lost in the sound manager (silence); with HD's "Do not wait for sounds" a battle's theme waits for the end of its opening sound,
  which nobody noticed while paused; and `resumeStream` (another program came to the front and went) plays the last tune even if it was stopped: the map's, in a battle.
  `App::KeepMusic` at the viewer's pumps mends what else plays for 1.5 s, by the real clock: `App::Time` stands on a pause. The theme goes on from place to place of one battle.
  The ordinary game keeps `resumeStream` as the original has it. Script: `music <name>` says what plays, `front 0|1` another program and back.
- `--replay-commands FILE` drives a viewer, `--viewer-commands FILE` one opened from the menu (`Player::RunCommands`).

- `saves` in the smoke: the viewer started at every saved game of the recording (the player's, the night's, `step_N.sav`) in a small and a large
  window, then 30 steps: no difference and no save given up. By hand: `--replay-from STEP --replay-from-turn N`.
- `H3_REPLAY_STATES=<folder>`: the state's bytes at every stop, to compare a jump with the play from the start.
- The pause: `pause` in the smoke (panel, camera, hero, glance: the same state after each). `ReplayEntries_*` in h3_unit: the steps' lines and lists.

## The box under the list, levels, how a battle ends (2026-12-27)

- `Panel::Parts::BoxPieces` makes a thing's pictures: who, the sign of what was done, to whom or where, what came of it and what it took. Lines after
  `Entry::kLine` are what no picture says (an event's words, a new place) or things put in order, whose names `LinePieces` turns back into pictures. In
  words only: a round, the end of a turn, another player's turn, an event that gives nothing, the rules, the options, a cheat, "changed, nobody knows why".
  The viewer's command `boxes FILE` lists what every thing has; look there after a new kind is added.
- A level is never a part of another row: it has a window of its own, so its place is that window (`OwnPlace`), in another player's turn too.
- How a battle was left is in `Entry::sub` of the battle (`EndOf`), taken from the game's own marks when the order was carried out: shackles may forbid it.
  A quick battle tells it for the enemy; our own hero is never led to flee there.
- `Entry::results` is the step that waits with the results open. "To the end of the battle" goes there, and to the map where the game showed none.
  `h3_replay_ends_smoke` plays each end of a battle and looks at the windows that are open then.
- Known and not mended: with HD on, two clicks on a level's skill within 0.3 s are a double one (`LevelUpWindow::WindowHandler`), told by the clock. The
  viewer keeps clicks at one place apart, so such a recording goes another way from there.

## Pauses, rounds, gifts, the still list, the closing (2026-12-28)

- **A pause stays a pause.** What follows a jump is what the viewer had before the first click (`Player::GoesOn`), never what the jump itself is doing. While a
  state is being put there the last place asked for waits (`nextJump_`). Asked to go where it stands: no jump; the picture held for it must be let go
  (`IsThere`): once it was not, and after a double click on the row that was being played the picture stood still to the end of the recording.
- Nothing may leave the game's loop before the map's screen is open (`Player::InLoop`): `LeaveGame` thrown while a save is being loaded has nobody to catch it.
- **A round's beginning** is the moment when its first creature is about to act: the round's number is set, nothing of it is done. In the list the head has the
  place of the first thing told in it (`OwnPlace`); "the battle begins" after a placing belongs to the placing and stands before the head of round 1. The head of a
  placing is its own beginning. Whoever acts first counts: the computer, a tower, a creature that waits by its own.
  Of the 430 rounds of the 8-day recording, gone to in seven ways (3010 presses), 2994 were wrong before: 2648 at another moment, 346 with another row lit.
- **What a guarded place gave** is a row of its own (`Entry::Found`) after the battle and after the level: a box, a bank, a crypt, an event, an artifact, monsters
  with a treasure. Its place is the game's message. The battle's row keeps what the battle gave: experience, necromancy, the beaten hero's things. A dwelling whose
  guards are beaten first is told by its own visit. What the hero stood on at once after the message (a gate) is a part of that row: it has no moment of its own.
- A boat boarded and a shore are a picture alone, the words are in the hint and in the box.
- **The list stands still** within a day and within a battle: it is as high as with all the rounds unfolded, the wide button takes its place from the box, the scroll
  bar's place is kept.
- The door (`Sign::kExit`, drawn in `pictures.cpp` only) leaves a battle; the cross in the corner closes the viewer.
- **The closing** is asked by the panel itself over whatever is there (`Player::AskClosing`), at the next look at the input: the game stands meanwhile and nothing else
  can be pressed. It was a box of the game before: a row pressed under it closed the box and jumped, and a second closing during the jump left without a question.
- Checks: `h3_replay_boxes_smoke` (ctest `replay_boxes_smoke`), the closing at every kind of moment in `h3_replay_leave_smoke`, `h3_replay_walk_smoke` with the parts
  `quick` (two and five clicks at 20 to 400 ms) and `rounds`; the commands `quick`, `walk round`, `walk part`, `close`.

## For the next one: a recording of actions, and what follows it (2026-12-27)

A recording is to keep the player's actions, not clicks. Then, on the new format: the recording switch, the cleaning, a small cache, from the running
game into its own replay and back. The removal of useless clicks is not needed any more.

Traps met here:

- The size. The game's surface may change with anything open. `App::resizeOpen` makes the adventure window anew under the open windows, puts their old
  pictures and does not redraw them in the middle of an animation. `Player::MayResize` (trial.cpp) says when: in `ui.delaying` only over a battle; during
  a hero's walk it crashed. HD's pictures of the old size must be dropped before the new ones are made, or the cache gives the old width.
- `AddWindow` at the head leaves the old head's `prevWindow` unset, as the original does. A window put under others (`Window::Replaced`) has to set it.
- Pictures. Between two whole pictures none may be presented (`Platform::Hold`). One that is owed is paid by the message loop, not by the next message.
  After a redraw of the map under a window the line of hints has to be drawn again: the chat's line goes over it.
- A redraw must take nothing from the game's generator and change no state: compare `GameStateHash` and `rng.State()` before and after, as `Detach` does.
- What no save holds: "State that no saved game holds" above. A step told as an action still needs the settings, the heroes' tempers and worths and the
  generator at its place.
- What the clicks carry now and an action must carry itself: the view when the click is by pixels, the hero or town chosen last, the drawn route, the keys
  held, `skip N` before a battle's decision (`Recorder::Release`), windows of our own (`kOwnInput`), windows laid out otherwise (`kPlainPlace`).
- The rows, the comments, the ways and `h3_replay_walk_smoke` count steps, and the index keeps their numbers: another count makes every old index wrong,
  so its version has to change. Old recordings are to be read still.

What touches which file:

| Wish | Files |
|---|---|
| Actions | `recorder.*` (`Hold`, `Service`, `Release`), `replay/recording.*`, `replay/packing.*` (`PackLines`), `replay/folder.*`, `player.cpp` (gives the inputs), `replay/entries.*`, `replay/remake.*`, `replay/file_tool.cpp`, `tests/replay`, `tests/oracle` |
| Cleaning | `replay/clean_old.*`, `replay/replay_menu.cpp` |
| Small cache | `player_files.cpp`, `replay/states.*`, `replay/packing.*` |
| From the game into its replay | `recorder.*`, `replay/viewer_start.cpp`, `replay/player.cpp`, `replay/trial.cpp`, `replay/watcher.*`, `replay/next_copy.*`, `adventure.cpp`, `combat.cpp` |

The recording switch is done ("When a game is recorded" above); its check is `tests/replay_switch_smoke.cpp`.

Measured on a recording of 7 days with many loads: 6.2 MB; only the way to its last save: 3.0 MB. The viewer's cache of it: 45 MB.

Joints of saves take 0.15-0.26 s.

The crash in `DrawCharacter` (a town of day 7, 1707x1067): a jump leaves an open window by an exception (`LeaveGame`), so what stands after `RunNormalDialog`
is not run. The place of the map's right-click text (`App::popupAt`) stayed, and the next box, a building's in the town, opened there: 320x256 at y 891 of
1067, its text written past the picture's memory. A crash or damage elsewhere, by what lies behind it. Now the place is taken by the one box it is for. Anything
set before a window and put back after it needs the same care: a scope, or `WindowManager::KeepOnly` (there now: the pointer hidden under a quick view).
"To the end of the battle" pressed in play stops at the results; the play goes on from the map after them (`Panel::Parts::stoppedAt`).

## Missing

- The kingdom overview, the view world, the puzzle and the marketplace are not opened by a look.
- Branching a save off by the list (later, a wish); "play on from here" exists.
- How far the hero and town lists were scrolled is in no save and not in the recording: with more heroes than the list shows a click in it after a jump may
  take another hero. Not seen so far (four heroes, five places).
- A recording of another build whose game goes another way is shown on from the next recorded state; what lies between is not shown.
- Network games and campaigns were not tried.
- The literal audit counts `app/replay` as a new module; the baseline is not updated.

Tried on Paragon's first day (1931 steps, a siege of over 200 rounds): no difference to its end; a jump takes 2 to 25 s, the longest inside the siege.
